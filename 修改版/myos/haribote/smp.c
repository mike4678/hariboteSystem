/* smp.c : 32-bit SMP foundation
 *
 * ACPI MADT -> LAPIC -> AP trampoline bring-up -> per-CPU TSS -> IPI ->
 * kernel threads (per-CPU run queues, work stealing, preemptive slices,
 * priorities, migration, balancing) -> global kernel lock -> job queue.
 *
 * Every self test reports through the diagnostic dword array at 0x8000 so
 * the result can be read with the QEMU monitor (xp /128xw 0x8000) instead
 * of the lossy serial line.
 *
 * Memory layout used here:
 *   0x7000..0x7FFF  AP trampoline blob (smp.bin, 4KB)
 *   0x6E00..0x6EFF  temporary GDT built for the APs
 *   0x6EF0..0x6F0F  trampoline parameter block
 *   0x6F30..0x6F37  gdtr used by the trampoline
 *   0x8000..0x81FF  diagnostic dwords (128 slots)
 */
#include "bootpack.h"

#define SMP_MAX_CPU		256
#define SMP_VEC_RESCHED		0x80
#define SMP_VEC_TLB		0x81
#define SMP_VEC_CALL		0x82
#define SMP_VEC_TIMER		0x83
#define SMP_VEC_SPURIOUS	0xFF

#define SMP_TRAMPOLINE		0x7000
#define SMP_TRAMP_SIZE		0x1000
#define SMP_TEMP_GDT		0x6E00
#define SMP_GDTR		0x6F30
#define SMP_PARAM		0x6EF0
#define SMP_PARAM_ACK		0x5a5a1234	/* written by the ap once it owns the block */
/* 0x1000..0x9eff is handed to the allocator at boot, so 0x8000 was not a
 * safe place for the diagnostic array: one allocation landing there turned
 * the slots into a display descriptor.  the page block below 0x8000 is
 * pinned by smp_trampoline_reserve(), so 0x6800 stays ours. */
#define SMP_DIAG		0xA000	/* own pinned page: never shares the trampoline code page */
#define SMP_DIAG_SLOTS		128

#define SMP_STACK_SIZE		(16 * 1024)
#define SMP_TSS_GDT0		700
#define SMP_MAX_JOBS		32
#define SMP_MAX_THREADS		8
#define SMP_THR_STACK		(32 * 1024)

#define LAPIC_REG_ID		0x020
#define LAPIC_REG_VER		0x030
#define LAPIC_REG_TPR		0x080
#define LAPIC_REG_EOI		0x0B0
#define LAPIC_REG_SVR		0x0F0
#define LAPIC_REG_ESR		0x280
#define LAPIC_REG_ICR_LO	0x300
#define LAPIC_REG_ICR_HI	0x310
#define LAPIC_REG_LVT_TIMER	0x320
#define LAPIC_REG_LVT_LINT0	0x350
#define LAPIC_REG_LVT_LINT1	0x360
#define LAPIC_REG_TICR		0x380
#define LAPIC_REG_TDCR		0x3E0
#define LAPIC_REG_TCCR		0x390

/* diagnostic slot numbers */
#define D_RSDP		0
#define D_MADT		1
#define D_LAPIC		2
#define D_NCPU		3
#define D_BSP		4
#define D_VER		5
#define D_SVR		6
#define D_ICR_INIT	7
#define D_ICR_SIPI	8
#define D_ESR		9
#define D_M_REAL	10
#define D_M_PM		11
#define D_M_C		12
#define D_AP_ON		13
#define D_ONLINE	14
#define D_STACK		15
#define D_ID		16
#define D_ENTRY		17
#define D_GDTR		18
#define D_IPI_OK	19
#define D_TLB_OK	20
#define D_TSS		21
#define D_CALL_OK	22
#define D_CALL_SUM	23
#define D_CALL_EXP	24
#define D_SEQ_SUM	25
#define D_PAR_SUM	26
#define D_SEQ_CYC	27
#define D_PAR_CYC	28
#define D_THR_OK	29
#define D_THR_SUM	30
#define D_THR_EXP	31
#define D_TOP_SMT	64
#define D_TOP_CORE	65
#define D_TOP_PKG	66
#define D_TOP_MAXLEAF	67
#define D_TOP_LOGICAL	68
#define D_JOB_OK	69
#define D_JOB_SUM	70
#define D_JOB_EXP	71
#define D_JOB_MASK	72
#define D_BSP_LEAF0	73
#define D_BSP_VENDOR	74
#define D_BSP_LEAF1	75
#define D_BSP_FEAT	76
#define D_LOCK_OK	96
#define D_LOCK_VAL	97
#define D_LOCK_EXP	98
#define D_BKL_CONTEND	99
#define D_BKL_BAD	100
#define D_ANY_OK	101
#define D_ANY_SUM	102
#define D_ANY_EXP	103
#define D_STEAL		104
#define D_ANY_MASK	105
#define D_HYBRID	106
#define D_CORETYPE	107
#define D_HETERO	108
#define D_PR_OK		109
#define D_PR_C0		110
#define D_PR_C1		111
#define D_PR_TICKS	112
#define D_PR_SLICES	113
#define D_PRIO_OK	114
#define D_PRIO_HI	115
#define D_PRIO_LO	116
#define D_MIG_OK	117
#define D_MIG_FROM	118
#define D_MIG_TO	119
#define D_MIG_CNT	120
#define D_BAL_MOVED	121
#define D_BAL_MAXB	122
#define D_BAL_MAXA	123
#define D_MIG_AT	124
#define D_MIG_TRY	125
#define D_CAL_TICR	34
#define D_CAL_CNT	35
#define D_CAL_HZ_K	36
#define D_PAR_OUT	37
#define D_PAR_SEQ	38
#define D_TSC0		32
#define D_TSC1		33
#define D_FPU_OK	46
#define D_FPU_A		47
#define D_FPU_B		48

/* lock classes, acquired in this order (core -> gui -> fs -> net) */
#define KLC_NET		0
#define KLC_FS		1
#define KLC_GUI		2
#define KLC_CORE	3

struct SMPCPU {
	int apic_id;
	int present;
	int online;
	int ipi_count;
	int tlb_count;
	unsigned int shoot_vaddr;
	unsigned int stack_base;
	unsigned int stack_top;
	unsigned int tss_sel;
	unsigned int call_arg;
	unsigned int call_arg2;
	unsigned int call_ret;
	unsigned int work_cyc;
	int cur_thread;
	unsigned int idle_esp;
	int thr_done;
	int job_done;
	unsigned int topo_smt;
	unsigned int topo_core;
	unsigned int topo_pkg;
	unsigned int topo_maxleaf;
	unsigned int topo_logical;
	unsigned int topo_hybrid;
	unsigned int topo_ctype;
	unsigned int timer_ticks;
	int in_task;		/* 1 = a TASK owns this cpu right now */
	int pg_on;		/* 1 = this cpu already runs paged */
	volatile int call_pending;
	volatile int call_ack;
	unsigned int (*call_fn)(unsigned int, unsigned int);
};

struct SMPJOB {
	unsigned int (*fn)(unsigned int, unsigned int);
	unsigned int a, b, ret;
	int cpu;
	volatile int state;		/* 0 free, 1 ready, 2 running, 3 done */
};

struct SMPTHREAD {
	int used;
	int state;			/* 1 ready, 2 running, 3 done, 4 preempted+queued */
	int cpu;			/* affinity / home cpu */
	int run_cpu;
	int slice;
	int prio;			/* 0 background, 1 normal, 2 high */
	unsigned int quota;
	unsigned int ticks;
	unsigned int esp;
	unsigned int stack_base;
	unsigned int fpu;		/* 512-byte fxsave image, 16-byte aligned */
	unsigned int (*entry)(unsigned int, unsigned int);
	unsigned int arg, arg2;
	unsigned int ret;
};

extern char smpblob[];

/* per-cpu descriptors are sized from the MADT at boot (any core count up to
 * the sanity ceiling 256).  the apic id table is filled by the early MADT
 * scan, which runs before the heap exists, and copied into smp_cpu[] once
 * smp_init() can allocate.  nothing is statically sized per cpu any more. */
static struct SMPCPU *smp_cpu;
static int smp_cap;
static int smp_apid[SMP_MAX_CPU];
static unsigned char smp_apfl[SMP_MAX_CPU];
static int smp_ncpu;
static int smp_online;
static int smp_bsp_index = -1;
static unsigned int smp_lapic_base;
static unsigned int smp_rsdp_addr;
static unsigned int smp_madt_addr;
static int smp_state;			/* 1 = ACPI done, 2 = started */

/* per-CPU TSS parked far above the task TSS/LDT range (TASK_GDT0 = 3,
 * MAX_TASKS = 100) so the hardware task switcher can never collide */
static struct TSS32 *smp_tss;

static struct SMPJOB smp_job[SMP_MAX_JOBS];
static struct SMPTHREAD smp_thr[SMP_MAX_THREADS];

/* one fxsave image per thread.  the pool is over-allocated by 16 bytes per
 * slot so every image can be 16-byte aligned, which fxsave/fxrstor require */
static unsigned char smp_fpu_pool[SMP_MAX_THREADS][528];

/* per-cpu run queue: any cpu may push (cross core wake), the owner pops
 * the head, an idle cpu steals the tail of the busiest other queue */
static int (*smp_runq)[SMP_MAX_THREADS];
static volatile int *smp_runq_head;
static volatile int *smp_runq_len;
static volatile int *smp_runq_lock;
static volatile int smp_runq_steal;
static volatile int smp_push_quiet;
static volatile int smp_steal_off;
static volatile int smp_bal_moved;

/* lapic tick period, calibrated against the pit at boot: the initial
 * count that yields a 10 ms local tick on this machine (qemu and real hw
 * differ by orders of magnitude here) */
static unsigned int smp_timer_ticr = 0x00100000;

static volatile int smp_preempt_on;
static volatile unsigned int smp_preempt_slices;

static volatile int smp_bkl_lock;
static volatile int smp_bkl_owner = -1;
static volatile int smp_bkl_cls = -1;
static volatile int smp_bkl_contend;
static volatile int smp_bkl_order_bad;
static int *smp_bkl_efl;
static int *smp_bkl_last_cls;
static volatile unsigned int smp_bkl_hold_max;

static void smp_ap_idle(void);
static void smp_timer_tick(int idx);
static void smp_thread_test(struct MEMMAN *memman, unsigned int blk, unsigned int len, unsigned int seq);
static void smp_lock_test(struct MEMMAN *memman, unsigned int iters);
static void smp_steal_test(struct MEMMAN *memman, unsigned int blk, unsigned int len, unsigned int seq);
static void smp_preempt_test(struct MEMMAN *memman);
static void smp_prio_test(struct MEMMAN *memman);
static void smp_bal_test(struct MEMMAN *memman);
static void smp_migrate_test(struct MEMMAN *memman);
static void smp_topo_collect(void);
static void smp_job_test(unsigned int blk, unsigned int len, unsigned int seq);
static int smp_pick_cpu(int prio);
static int smp_balance(void);

/* ---------------------------------------------------------------- utils */

static unsigned int smp_dr(int slot)
{
	return *(volatile unsigned int *)(SMP_DIAG + slot * 4);
}

static void smp_dw(int slot, unsigned int v)
{
	*(volatile unsigned int *)(SMP_DIAG + slot * 4) = v;
	return;
}

/* bring-up breadcrumb trail: 0xA800..0xA8ff (same pinned page, no code there) */
#define SMP_TRACE	0xA800

static void smp_tw(int slot, unsigned int v)
{
	*(volatile unsigned int *)(SMP_TRACE + slot * 4) = v;
	return;
}

/* serial log: QEMU is started with -serial file:..., so the BSP can leave a
 * readable timeline.  only the bsp logs by default; a few bytes per line are
 * safe even if an ap joins in */
static void smp_putc(int c)
{
	int spin;

	for (spin = 0; spin < 100000; spin++) {
		if ((io_in8(0x3fd) & 0x20) != 0) {
			break;
		}
	}
	io_out8(0x3f8, c & 0xff);
	return;
}

static void smp_logval(char *s, int v)
{
	int i, sh;
	unsigned int u = (unsigned int) v;

	for (i = 0; s[i] != 0; i++) {
		smp_putc(s[i]);
	}
	smp_putc('=');
	for (sh = 28; sh >= 0; sh -= 4) {
		int d = (int) ((u >> sh) & 0xf);

		smp_putc((d < 10) ? ('0' + d) : ('a' + d - 10));
	}
	smp_putc('\n');
	return;
}

/* microsecond delay on pit channel 2, which this kernel does not use for
 * anything else (there is no speaker driver).  channel 2 is programmed once
 * as a free running rate generator with divisor 65536, so it wraps every
 * 54.9 ms, and it is only ever read through the latch command.
 *
 * what went wrong before, kept here so it is not repeated:
 *   - tsc based: rdtsc is frozen on this target (qemu32 answers a
 *     constant), so the wait never ended and ap bring-up hung inside it;
 *   - channel 2 one shot with the output pin: qemu never drops that pin
 *     the way mode 0 describes, so every call burned its guard and took
 *     about 10x too long;
 *   - latching channel 0: the system tick owns that counter, its divisor
 *     is unknown here, and a reload between two samples looked like a
 *     56000 count jump, which ended some delays 3-4x early.
 *
 * a known divisor makes the reload unambiguous, and the loop is bounded so
 * a dead counter can shorten a wait but can never wedge the cpu. */
static int smp_pit2_ready;

static void smp_pit2_init(void)
{
	io_out8(0x61, (io_in8(0x61) & 0xfc) | 0x01);	/* gate 2 on, speaker off */
	io_out8(0x43, 0xb4);				/* ch2, mode 2, lo/hi, binary */
	io_out8(0x42, 0x00);
	io_out8(0x42, 0x00);				/* divisor 65536 */
	smp_pit2_ready = 1;
	return;
}

static unsigned int smp_pit2_read(void)
{
	unsigned int v;

	io_out8(0x43, 0x80);				/* latch channel 2 */
	v = (unsigned int) io_in8(0x42);
	v |= (unsigned int) io_in8(0x42) << 8;
	return v;
}

static void smp_udelay(int us)
{
	unsigned int want, got, prev, cur, d, n;

	if (us <= 0) {
		return;
	}
	if (smp_pit2_ready == 0) {
		smp_pit2_init();
	}
	want = (unsigned int) us * 1193 / 1000;		/* 1.19318 MHz */
	if (want < 2) {
		want = 2;
	}
	prev = smp_pit2_read();
	got = 0;
	for (n = 0; n < 4000000U; n++) {
		cur = smp_pit2_read();
		if (cur <= prev) {
			d = prev - cur;
		} else {
			d = prev + 0x10000 - cur;	/* counter wrapped */
		}
		got += d;
		prev = cur;
		if (got >= want) {
			break;
		}
	}
	return;
}

static unsigned int smp_sum_bytes(unsigned int base, unsigned int len)
{
	unsigned int i, s = 0;
	unsigned char *p = (unsigned char *) base;

	for (i = 0; i < len; i++) {
		s += p[i];
	}
	return s;
}

static int smp_fill_block(unsigned int base, unsigned int len, unsigned int seed)
{
	unsigned int i;
	unsigned char *p = (unsigned char *) base;

	for (i = 0; i < len; i++) {
		p[i] = (unsigned char)((i * 7 + seed) & 0xff);
	}
	return 0;
}

/* ---------------------------------------------------------------- ACPI */

static int smp_checksum(unsigned char *p, int len)
{
	unsigned char s = 0;
	int i;

	for (i = 0; i < len; i++) {
		s = (unsigned char)(s + p[i]);
	}
	return s == 0;
}

static unsigned int smp_find_rsdp(void)
{
	unsigned char *p;
	unsigned int base, i, ebda;

	/* first kilobyte of the EBDA, then the BIOS read only area */
	ebda = (unsigned int)(*(unsigned short *)0x040e) << 4;
	if (ebda >= 0x40000 && ebda < 0xa0000) {
		for (i = 0; i < 1024; i += 16) {
			p = (unsigned char *)(ebda + i);
			if (p[0] == 'R' && p[1] == 'S' && p[2] == 'D' && p[3] == ' '
				&& p[4] == 'P' && p[5] == 'T' && p[6] == 'R' && p[7] == ' '
				&& smp_checksum(p, 20) != 0) {
				return ebda + i;
			}
		}
	}
	for (base = 0xe0000; base < 0x100000; base += 16) {
		p = (unsigned char *) base;
		if (p[0] == 'R' && p[1] == 'S' && p[2] == 'D' && p[3] == ' '
			&& p[4] == 'P' && p[5] == 'T' && p[6] == 'R' && p[7] == ' '
			&& smp_checksum(p, 20) != 0) {
			return base;
		}
	}
	return 0;
}

/* walk RSDT/XSDT looking for the MADT; also reads the LAPIC base and the
 * processor list out of it.  tried first thing at boot, and again from
 * smp_init if that first attempt came back empty: the early call runs
 * before the machine is fully set up for wide memory access, and then a
 * read of the firmware area can come back blank.  by smp_init time the
 * same reads are reliable. */
static int smp_acpi_scan(void)
{
	unsigned char *rsdp, *rsdt, *madt, *e, *end;
	unsigned int rsdt_addr, madt_addr, i, cnt = 0, n;
	unsigned int laps;

	smp_ncpu = 0;
	smp_rsdp_addr = smp_find_rsdp();
	smp_dw(126, smp_rsdp_addr);
	smp_dw(D_RSDP, smp_rsdp_addr);
	smp_state = 0;
	if (smp_rsdp_addr == 0) {
		return -1;
	}
	rsdp = (unsigned char *) smp_rsdp_addr;
	if (rsdp[15] >= 2) {
		rsdt_addr = *(unsigned int *)(rsdp + 24);	/* XSDT is 64-bit, low half */
		if (rsdt_addr == 0) {
			rsdt_addr = *(unsigned int *)(rsdp + 16);
		}
	} else {
		rsdt_addr = *(unsigned int *)(rsdp + 16);
	}
	if (rsdt_addr == 0 || rsdt_addr > 0x20000000) {
		return -2;
	}
	rsdt = (unsigned char *) rsdt_addr;
	if (rsdt[0] != 'R' || rsdt[1] != 'S' || rsdt[2] != 'D' || rsdt[3] != 'T') {
		return -3;
	}
	n = *(unsigned int *)(rsdt + 4);
	if (n < 36 || n > 0x4000) {
		return -4;
	}
	madt_addr = 0;
	{
		unsigned int entries = (n - 36) / 4;
		unsigned int *tbl = (unsigned int *)(rsdt + 36);
		for (i = 0; i < entries; i++) {
			e = (unsigned char *) tbl[i];
			if (e == 0) {
				continue;
			}
			if (e[0] == 'A' && e[1] == 'P' && e[2] == 'I' && e[3] == 'C') {
				madt_addr = tbl[i];
				break;
			}
		}
	}
	smp_madt_addr = madt_addr;
	smp_dw(D_MADT, madt_addr);
	if (madt_addr == 0) {
		return -5;
	}
	madt = (unsigned char *) madt_addr;
	laps = *(unsigned int *)(madt + 36);
	smp_lapic_base = laps;
	smp_dw(D_LAPIC, laps);
	n = *(unsigned int *)(madt + 4);
	if (n < 44 || n > 0x4000) {
		return -6;
	}
	e = madt + 44;
	end = madt + n;
	while (e + 2 <= end) {
		unsigned int elen = e[1];
		if (elen < 2) {
			break;
		}
		if (e[0] == 0) {			/* processor local APIC */
			unsigned int apic = e[3];
			unsigned int flags = *(unsigned int *)(e + 4);
			if (cnt < SMP_MAX_CPU) {
				smp_apid[cnt] = (int) apic;
				smp_apfl[cnt] = (unsigned char) ((flags & 1) ? 1 : 0);
				cnt++;
			}
		}
		e += elen;
	}
	if (cnt == 0 || laps == 0) {
		return -7;
	}
	smp_ncpu = (int) cnt;
	smp_state = 1;
	smp_dw(D_NCPU, (unsigned int) cnt);
	return 0;
}

int smp_early(void)
{
	return smp_acpi_scan();
}

/* --------------------------------------------------------------- LAPIC */

static unsigned int lapic_read(unsigned int reg)
{
	return *(volatile unsigned int *)(smp_lapic_base + reg);
}

static void lapic_write(unsigned int reg, unsigned int v)
{
	*(volatile unsigned int *)(smp_lapic_base + reg) = v;
	return;
}

static void lapic_eoi(void)
{
	lapic_write(LAPIC_REG_EOI, 0);
	return;
}

static void lapic_enable(void)
{
	lapic_write(LAPIC_REG_SVR, 0x00000100 | SMP_VEC_SPURIOUS);
	lapic_write(LAPIC_REG_TPR, 0);
	lapic_write(LAPIC_REG_EOI, 0);
	return;
}

static void lapic_send_ipi(int apic_id, int vec)
{
	lapic_write(LAPIC_REG_ICR_HI, (unsigned int) apic_id << 24);
	lapic_write(LAPIC_REG_ICR_LO, 0x00004000 | (unsigned int)(vec & 0xff));
	return;
}

/* work out how many lapic counts a 10 ms tick needs.  the counter is left
 * masked and free running at 0xffffffff, then sampled across a pit measured
 * window; no interrupt is involved, so this is safe before sti.  the value
 * differs hugely between qemu and real silicon, which is why it is measured
 * instead of guessed. */
static void smp_timer_calibrate(void)
{
	unsigned int c0, c1, d, delta, usec = 20000, hz, i;

	lapic_write(LAPIC_REG_TDCR, 0x0000000B);		/* divide by 1 */
	lapic_write(LAPIC_REG_LVT_TIMER, SMP_VEC_TIMER | 0x00020000 | 0x00010000);
	lapic_write(LAPIC_REG_TICR, 0xffffffff);		/* masked, free running */
	d = 0xffffffff;
	for (i = 0; i < 3; i++) {
		c0 = lapic_read(LAPIC_REG_TCCR);
		smp_udelay((int) usec);
		c1 = lapic_read(LAPIC_REG_TCCR);
		delta = c0 - c1;			/* counts in the window */
		if (c0 < c1) {
			delta += 0xffffffff;		/* wrapped once */
		}
		if (delta < d) {
			d = delta;			/* an early return can only
							 * inflate, so the smallest wins */
		}
	}
	if (d < 1000) {
		smp_timer_ticr = 0x00100000;		/* measurement useless: old default */
		smp_dw(D_CAL_CNT, d);
		smp_dw(D_CAL_TICR, smp_timer_ticr);
		smp_dw(D_CAL_HZ_K, 0);
		return;
	}
	/* the window is exactly 20 ms, so a 10 ms reload is half of it.
	 * (gas2nask has no 64 bit types: keep the arithmetic in 32 bit) */
	smp_timer_ticr = d / 2;
	if (smp_timer_ticr < 1000) {
		smp_timer_ticr = 1000;
	}
	hz = (unsigned int)((d / (usec / 1000)) / 1000);	/* counts/ms/1000 = MHz */
	smp_dw(D_CAL_CNT, d);
	smp_dw(D_CAL_TICR, smp_timer_ticr);
	smp_dw(D_CAL_HZ_K, hz);
	return;
}

/* per-cpu lapic timer: periodic, vector 0x83.  it is the local tick of an
 * ap and, with preemption on, the thing that ends a thread's turn. */
void smp_lapic_timer_start(unsigned int count)
{
	lapic_write(LAPIC_REG_TDCR, 0x0000000B);		/* divide by 1 */
	lapic_write(LAPIC_REG_LVT_TIMER, SMP_VEC_TIMER | 0x00020000);	/* periodic */
	lapic_write(LAPIC_REG_TICR, count);
	return;
}

int smp_preempt_enable(int on)
{
	int old;

	old = smp_preempt_on;
	smp_preempt_on = (on != 0) ? 1 : 0;
	return old;
}

/* ----------------------------------------------------------- cpu lookup */

int smp_this_cpu(void)
{
	unsigned int id = lapic_read(LAPIC_REG_ID) >> 24;
	int i;

	if (smp_cpu == 0) {		/* madt scanned, heap not up yet */
		for (i = 0; i < smp_ncpu; i++) {
			if (smp_apid[i] == (int) id) {
				return i;
			}
		}
		return -1;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (smp_cpu[i].apic_id == (int) id) {
			return i;
		}
	}
	return -1;
}

int smp_cpu_count(void)
{
	return smp_ncpu;
}

int smp_online_count(void)
{
	return smp_online;
}

int smp_cpu_apic(int idx)
{
	if (idx < 0 || idx >= smp_ncpu) {
		return -1;
	}
	return smp_cpu[idx].apic_id;
}

int smp_is_bsp(void)
{
	return smp_this_cpu() == smp_bsp_index;
}

/* smp_tsc, smp_invlpg, smp_cpuid and smp_ctx_switch live in naskfunc.nas */

/* ------------------------------------------------------- per-cpu TSS */

static int smp_tss_setup(int idx)
{
	struct SEGMENT_DESCRIPTOR *gdt = (struct SEGMENT_DESCRIPTOR *) ADR_GDT;
	struct TSS32 *tss;
	unsigned int stk;

	if (idx < 0 || idx >= smp_cap) {
		return -1;
	}
	stk = smp_cpu[idx].stack_top;
	if (stk == 0) {
		return -2;
	}
	tss = &smp_tss[idx];
	tss->esp0 = (int) stk;
	tss->ss0 = 0x08;
	tss->iomap = 0x40000000;
	tss->cr3 = (int) pg_kernel_cr3();	/* hardware task switch reloads this */
	set_segmdesc(gdt + SMP_TSS_GDT0 + idx, 103, (int) tss, AR_TSS32);
	smp_cpu[idx].tss_sel = (unsigned int)(SMP_TSS_GDT0 + idx) * 8;
	return 0;
}

unsigned int smp_cpu_tss_sel(int idx)
{
	if (idx < 0 || idx >= smp_cap) {
		return 0;
	}
	return smp_cpu[idx].tss_sel;
}

void smp_cpu_set_task(int idx, int on)
{
	if (idx < 0 || idx >= smp_cap) {
		return;
	}
	smp_cpu[idx].in_task = (on != 0) ? 1 : 0;
	return;
}

int smp_cpu_in_task(int idx)
{
	if (idx < 0 || idx >= smp_cap) {
		return 0;
	}
	return smp_cpu[idx].in_task;
}

int smp_tss_load(int idx)
{
	if (idx < 0 || idx >= smp_ncpu) {
		return -1;
	}
	if (smp_cpu[idx].tss_sel == 0) {
		return -2;
	}
	load_tr(smp_cpu[idx].tss_sel);
	if (idx == smp_this_cpu()) {
		smp_dw(D_TSS, smp_cpu[idx].tss_sel);
	}
	return 0;
}

/* ---------------------------------------------------- AP trampoline */

static void smp_tramp_param(unsigned int off, unsigned int v)
{
	*(volatile unsigned int *)(SMP_PARAM + off) = v;
	return;
}

static void smp_build_temp_gdt(void)
{
	struct SEGMENT_DESCRIPTOR *g = (struct SEGMENT_DESCRIPTOR *) SMP_TEMP_GDT;

	set_segmdesc(g + 0, 0, 0, 0);
	set_segmdesc(g + 1, 0xffffffff, 0x00000000, AR_DATA32_RW);	/* 0x08 flat data */
	set_segmdesc(g + 2, 0xffffffff, 0x00280000, AR_CODE32_ER);	/* 0x10 kernel code */
	set_segmdesc(g + 3, 0xffffffff, 0x00000000, AR_CODE32_ER);	/* 0x18 flat code */
	/* lgdt layout is exactly 6 bytes: u16 limit then u32 base */
	*(volatile unsigned short *)(SMP_GDTR + 0) = 0x002f;
	*(volatile unsigned int *)(SMP_GDTR + 2) = SMP_TEMP_GDT;
	return;
}

/* pin everything below 0x8000: the trampoline page (0x7000), the temporary
 * GDT (0x7e00), the parameter block and the diagnostic array (0x6800).
 * the allocator hands memory out from the front, so allocating one page at
 * a time until the cursor passes 0x8000 reserves the whole block whatever
 * the earlier allocations were */
void smp_trampoline_reserve(struct MEMMAN *memman)
{
	unsigned int a;
	int guard;

	/* keep allocating 4k pages from the front until the allocator has
	 * passed 0xb000, and keep them all: that pins 0x1000..0xafff, i.e. the
	 * trampoline page, its GDT/parameter block, and the diagnostic page at
	 * 0xa000.  no page is freed, so the front cursor always moves forward
	 * and the loop terminates */
	for (guard = 0; guard < 160; guard++) {
		a = memman_alloc_4k(memman, 0x1000);
		if (a == 0) {
			break;
		}
		if (a >= 0xf000) {
			memman_free_4k(memman, a, 0x1000);
			break;			/* allocator was already past us: fine */
		}
	}
	return;
}

static void smp_copy_tramp(void)
{
	unsigned char *d = (unsigned char *) SMP_TRAMPOLINE;
	unsigned char *s = (unsigned char *) smpblob;
	int i;

	for (i = 0; i < SMP_TRAMP_SIZE; i++) {
		d[i] = s[i];
	}
	return;
}

/* level triggered INIT has to be deasserted before the next delivery,
 * otherwise the second and later APs never see their INIT at all */
static void smp_wake_deassert(int idx)
{
	lapic_write(LAPIC_REG_ESR, 0);
	lapic_write(LAPIC_REG_ICR_HI, (unsigned int) smp_cpu[idx].apic_id << 24);
	lapic_write(LAPIC_REG_ICR_LO, 0x00008500);		/* INIT deassert */
	smp_udelay(200);
	return;
}

static void smp_wake_ap(int idx)
{
	unsigned int top = smp_cpu[idx].stack_top;
	int spin, tries;

	*(volatile unsigned int *)(SMP_PARAM + 0x20) = 0;
	*(volatile unsigned int *)(SMP_PARAM + 0x00) = (unsigned int) &smp_ap_enter;
	*(volatile unsigned short *)(SMP_PARAM + 0x04) = 0x0010;
	smp_tramp_param(0x14, top);
	smp_tramp_param(0x18, (unsigned int) idx);
	smp_tramp_param(0x1c, (unsigned int) smp_cpu[idx].apic_id);

	lapic_write(LAPIC_REG_ESR, 0);
	lapic_write(LAPIC_REG_ICR_HI, (unsigned int) smp_cpu[idx].apic_id << 24);
	lapic_write(LAPIC_REG_ICR_LO, 0x0000C500);		/* INIT assert, level */
	smp_dw(D_ICR_INIT, lapic_read(LAPIC_REG_ICR_LO));
	smp_logval("W init", idx);
	smp_udelay(10000);
	smp_wake_deassert(idx);				/* INIT deassert, intel ordering */
	for (tries = 0; tries < 2; tries++) {
		lapic_write(LAPIC_REG_ESR, 0);
		lapic_write(LAPIC_REG_ICR_HI, (unsigned int) smp_cpu[idx].apic_id << 24);
		lapic_write(LAPIC_REG_ICR_LO, 0x00004607);	/* SIPI vector 0x07 */
		smp_dw(D_ICR_SIPI, lapic_read(LAPIC_REG_ICR_LO));
		smp_logval("W sipi", idx);
		/* the parameter block is shared: hold the next ap back until this
		 * one has taken a copy of it (it acks on entry to C code) */
		for (spin = 0; spin < 600; spin++) {
			if (*(volatile unsigned int *)(SMP_PARAM + 0x20) == SMP_PARAM_ACK) {
				smp_dw(D_MIG_TRY, (unsigned int) idx);
				smp_logval("W ack", idx);
				return;
			}
			smp_udelay(50);
		}
	}
	return;
}

/* ---------------------------------------------------- CPUID topology */

static void smp_cpu_info(int idx)
{
	unsigned int r[4];
	unsigned int maxleaf, logical, smt = 1, core = 1, pkg = 1;
	unsigned int ctype;

	smp_cpuid(0, 0, r);
	maxleaf = r[0];
	smp_cpu[idx].topo_maxleaf = maxleaf;
	smp_cpuid(1, 0, r);
	logical = (r[1] >> 16) & 0xff;
	smp_cpu[idx].topo_logical = logical;
	if (idx == smp_bsp_index) {
		smp_dw(D_BSP_LEAF0, maxleaf);
		smp_dw(D_BSP_VENDOR, r[1]);
	}
	if (maxleaf >= 0x0b) {
		unsigned int level;
		unsigned int smtshift = 0, coreshift = 0;

		smp_cpuid(0x0b, 0, r);
		level = (r[1] >> 8) & 0xff;
		if (level != 0) {
			smtshift = r[0] & 0x1f;
		}
		smp_cpuid(0x0b, 1, r);
		level = (r[1] >> 8) & 0xff;
		if (level != 0) {
			coreshift = r[0] & 0x1f;
		}
		smp_cpuid(0x0b, 2, r);
		if ((r[1] >> 8) & 0xff) {
			level = (r[0] >> 8) & 0xff;
			if (level > 0) {
				pkg = level;
			}
		}
		if (smtshift != 0 && coreshift > smtshift) {
			smt = 1u << (coreshift - smtshift);
		} else {
			smt = 1;
		}
		if (coreshift != 0) {
			core = logical >> coreshift;
			if (core == 0) {
				core = 1;
			}
		} else {
			core = 1;
		}
	} else if (maxleaf >= 4) {
		smp_cpuid(4, 0, r);
		core = ((r[0] >> 26) & 0x3f) + 1;
		if (core == 0 || core > 64) {
			core = 1;
		}
	} else {
		unsigned int e[4];

		smp_cpuid(0x80000000u, 0, e);
		if (e[0] >= 0x80000008u) {
			smp_cpuid(0x80000008u, 0, e);
			smt = 1;
			core = e[2] & 0xff;
			if (core == 0) {
				core = 1;
			}
		}
	}
	smp_cpu[idx].topo_smt = smt;
	smp_cpu[idx].topo_core = core;
	smp_cpu[idx].topo_pkg = pkg;

	/* hybrid package: cpuid.7.0:edx[15] flag + cpuid.1a eax[31:24] kind */
	if (maxleaf >= 7) {
		smp_cpuid(7, 0, r);
		smp_cpu[idx].topo_hybrid = (r[3] >> 15) & 1;
	} else {
		smp_cpu[idx].topo_hybrid = 0;
	}
	smp_cpuid(0x1a, 0, r);
	ctype = (r[0] >> 24) & 0xff;
	smp_cpu[idx].topo_ctype = ctype;
	return;
}

static void smp_topo_collect(void)
{
	unsigned int smt = 0, core = 0, pkg = 0, maxleaf = 0, logical = 0;
	unsigned int hybrid = 0, ctype = 0, hetero = 0;
	int i;

	for (i = 0; i < smp_ncpu; i++) {
		smp_cpu_info(i);
		if (smp_cpu[i].topo_smt > smt) smt = smp_cpu[i].topo_smt;
		if (smp_cpu[i].topo_core > core) core = smp_cpu[i].topo_core;
		if (smp_cpu[i].topo_pkg > pkg) pkg = smp_cpu[i].topo_pkg;
		if (smp_cpu[i].topo_maxleaf > maxleaf) maxleaf = smp_cpu[i].topo_maxleaf;
		if (smp_cpu[i].topo_logical > logical) logical = smp_cpu[i].topo_logical;
		if (smp_cpu[i].topo_hybrid != 0) hybrid = 1;
		if (smp_cpu[i].topo_ctype != 0) {
			if (ctype == 0) {
				ctype = smp_cpu[i].topo_ctype;
			} else if (ctype != smp_cpu[i].topo_ctype) {
				hetero = 1;
			}
		}
	}
	smp_dw(D_TOP_SMT, smt);
	smp_dw(D_TOP_CORE, core);
	smp_dw(D_TOP_PKG, pkg);
	smp_dw(D_TOP_MAXLEAF, maxleaf);
	smp_dw(D_TOP_LOGICAL, logical);
	smp_dw(D_HYBRID, hybrid);
	smp_dw(D_CORETYPE, ctype);
	smp_dw(D_HETERO, hetero);
	return;
}

/* ------------------------------------------------------------ IPI core */

void smp_ipi_handler(int vec)
{
	int idx;

	idx = smp_this_cpu();
	if (idx < 0) {
		smp_tw(50, 0xBAD0);
		lapic_eoi();
		return;
	}
	smp_tw(51 + idx, (unsigned int) vec);
	if (vec == SMP_VEC_RESCHED) {
		smp_cpu[idx].ipi_count++;
	} else if (vec == SMP_VEC_TLB) {
		smp_invlpg(smp_cpu[idx].shoot_vaddr);
		smp_cpu[idx].tlb_count++;
	} else if (vec == SMP_VEC_CALL) {
		if (smp_cpu[idx].call_pending != 0) {
			unsigned int (*fn)(unsigned int, unsigned int) = smp_cpu[idx].call_fn;
			unsigned int a = smp_cpu[idx].call_arg, b = smp_cpu[idx].call_arg2;
			unsigned int t0 = smp_tsc(), rv;

			smp_cpu[idx].call_pending = 0;
			rv = fn(a, b);
			smp_cpu[idx].call_ret = rv;
			smp_cpu[idx].work_cyc = smp_tsc() - t0;
			smp_cpu[idx].call_ack = 1;
		}
	} else if (vec == SMP_VEC_TIMER) {
		smp_cpu[idx].timer_ticks++;
		lapic_eoi();
		if (smp_cpu[idx].in_task != 0) {
			cpustat_tick_ap(idx, 1);
			task_switch_cpu(idx);	/* this frame stays parked on the
						 * preempted task's own stack */
			return;
		}
		smp_timer_tick(idx);
		return;
	} else {
		smp_cpu[idx].ipi_count++;
	}
	lapic_eoi();
	return;
}

int smp_call(int idx, unsigned int (*fn)(unsigned int, unsigned int), unsigned int a, unsigned int b, unsigned int *ret)
{
	int spin;

	if (idx < 0 || idx >= smp_ncpu) {
		return -1;
	}
	if (idx == smp_this_cpu() || smp_cpu[idx].online == 0) {
		return -2;
	}
	smp_cpu[idx].call_fn = fn;
	smp_cpu[idx].call_arg = a;
	smp_cpu[idx].call_arg2 = b;
	smp_cpu[idx].call_ret = 0;
	smp_cpu[idx].call_ack = 0;
	smp_cpu[idx].call_pending = 1;
	lapic_send_ipi(smp_cpu[idx].apic_id, SMP_VEC_CALL);
	for (spin = 0; spin < 100000; spin++) {
		if (smp_cpu[idx].call_ack != 0) {
			if (ret != 0) {
				*ret = smp_cpu[idx].call_ret;
			}
			return 0;
		}
		smp_udelay(10);
	}
	smp_cpu[idx].call_pending = 0;
	return -3;
}

/* every AP takes an equal slice of the block and reduces it; the bsp takes
 * slice 0 and adds everything up.  used as both a correctness and a speed
 * check of the cross core path. */
int smp_parallel(unsigned int (*fn)(unsigned int, unsigned int), unsigned int base, unsigned int len, unsigned int *out)
{
	unsigned int slice, off, sum, seq, t0, seq_cyc = 0, par_cyc = 0;
	int i, nth = 0;

	if (smp_online <= 1) {
		t0 = smp_tsc();
		*out = fn(base, len);
		smp_dw(D_SEQ_CYC, smp_tsc() - t0);
		return 0;
	}
	seq = fn(base, len);		/* sequential reference */
	slice = (len / (unsigned int) smp_online) & 0xfffffffc;
	if (slice == 0) {
		*out = seq;
		return 0;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		off = (unsigned int)(nth + 1) * slice;
		if (off >= len) {
			break;
		}
		if (smp_call(i, fn, base + off, (len - off > slice) ? slice : (len - off), 0) == 0) {
			nth++;
			if (smp_cpu[i].work_cyc > par_cyc) {
				par_cyc = smp_cpu[i].work_cyc;
			}
		}
	}
	t0 = smp_tsc();
	sum = fn(base, slice);
	seq_cyc = smp_tsc() - t0;
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		if (smp_cpu[i].call_ret != 0) {
			sum += smp_cpu[i].call_ret;
			smp_cpu[i].call_ret = 0;
		}
	}
	off = (unsigned int)(nth + 1) * slice;
	if (off < len) {
		sum += fn(base + off, len - off);
	}
	*out = sum;
	smp_dw(D_SEQ_SUM, seq);
	smp_dw(D_PAR_SUM, sum);
	smp_dw(D_SEQ_CYC, seq_cyc * (unsigned int) smp_online);
	smp_dw(D_PAR_CYC, par_cyc);
	return 0;
}

/* ------------------------------------------------------------ job queue */

int smp_job_submit(unsigned int (*fn)(unsigned int, unsigned int), unsigned int a, unsigned int b)
{
	int i, flags, slot = -1;

	flags = smp_lock(&smp_bkl_lock);
	for (i = 0; i < SMP_MAX_JOBS; i++) {
		if (smp_job[i].state == 0) {
			slot = i;
			break;
		}
	}
	if (slot >= 0) {
		smp_job[slot].fn = fn;
		smp_job[slot].a = a;
		smp_job[slot].b = b;
		smp_job[slot].ret = 0;
		smp_job[slot].cpu = -1;
		smp_job[slot].state = 1;
	}
	smp_unlock(&smp_bkl_lock, flags);
	if (slot < 0) {
		return -1;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		lapic_send_ipi(smp_cpu[i].apic_id, SMP_VEC_RESCHED);
	}
	return slot;
}

static int smp_job_claim(void)
{
	int i;

	for (i = 0; i < SMP_MAX_JOBS; i++) {
		if (smp_job[i].state == 1) {
			if (xchg32((int *) &smp_job[i].state, 2) == 1) {
				return i;
			}
		}
	}
	return -1;
}
/* ------------------------------------------------------- kernel threads */

static void smp_thread_boot(void);
static void smp_thread_exit(void);

/* locked per cpu run queue: producers on any cpu, consumer on the owner */
static int smp_thread_push(int cpu, int ti)
{
	int flags, len, h, i;

	if (cpu < 0 || cpu >= smp_cap) {
		return -1;
	}
	flags = smp_lock(&smp_runq_lock[cpu]);
	len = smp_runq_len[cpu];
	if (len >= SMP_MAX_THREADS) {
		smp_unlock(&smp_runq_lock[cpu], flags);
		return -1;
	}
	h = smp_runq_head[cpu];
	smp_runq[cpu][(h + len) % SMP_MAX_THREADS] = ti;
	smp_runq_len[cpu] = len + 1;
	smp_unlock(&smp_runq_lock[cpu], flags);
	/* wake every online ap, not just the owner: a sleeping core has to
	 * run its idle loop to notice a queue it could steal from */
	if (smp_push_quiet != 0) {
		return 0;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		lapic_send_ipi(smp_cpu[i].apic_id, SMP_VEC_RESCHED);
	}
	return 0;
}

static int smp_thread_pop(int cpu)
{
	int flags, len, h, ti;

	if (cpu < 0 || cpu >= smp_cap) {
		return -1;
	}
	flags = smp_lock(&smp_runq_lock[cpu]);
	len = smp_runq_len[cpu];
	if (len == 0) {
		smp_unlock(&smp_runq_lock[cpu], flags);
		return -1;
	}
	h = smp_runq_head[cpu];
	ti = smp_runq[cpu][h];
	smp_runq_head[cpu] = (h + 1) % SMP_MAX_THREADS;
	smp_runq_len[cpu] = len - 1;
	smp_unlock(&smp_runq_lock[cpu], flags);
	return ti;
}

/* enqueue on the local queue without waking anybody: the caller is the
 * owner cpu itself (timer preemption), so no ipi is needed */
static int smp_thread_enqueue_local(int cpu, int ti)
{
	int flags, len, h;

	if (cpu < 0 || cpu >= smp_cap) {
		return -1;
	}
	flags = smp_lock(&smp_runq_lock[cpu]);
	len = smp_runq_len[cpu];
	if (len >= SMP_MAX_THREADS) {
		smp_unlock(&smp_runq_lock[cpu], flags);
		return -1;
	}
	h = smp_runq_head[cpu];
	smp_runq[cpu][(h + len) % SMP_MAX_THREADS] = ti;
	smp_runq_len[cpu] = len + 1;
	smp_unlock(&smp_runq_lock[cpu], flags);
	return 0;
}

/* steal the tail of the busiest other queue: the tail keeps the owner's
 * head-of-line thread where it is, so locality suffers less */
static int smp_thread_steal(int cpu)
{
	int i, best = -1, bestlen = 0, flags, len, ti;

	if (cpu < 0 || cpu >= smp_cap || smp_steal_off != 0) {
		return -1;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (i == cpu || i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		if (smp_runq_len[i] > bestlen) {
			bestlen = smp_runq_len[i];
			best = i;
		}
	}
	if (best < 0) {
		return -1;
	}
	flags = smp_lock(&smp_runq_lock[best]);
	len = smp_runq_len[best];
	if (len == 0) {
		smp_unlock(&smp_runq_lock[best], flags);
		return -1;
	}
	ti = smp_runq[best][(smp_runq_head[best] + len - 1) % SMP_MAX_THREADS];
	smp_runq_len[best] = len - 1;
	smp_unlock(&smp_runq_lock[best], flags);
	smp_runq_steal++;
	return ti;
}

/* a fresh image must hold a legal default state, not zeros: mxcsr=0 would
 * leave every sse exception unmasked */
static void smp_fpu_area_init(unsigned int a)
{
	int i;
	unsigned char *p = (unsigned char *) a;

	for (i = 0; i < 512; i++) {
		p[i] = 0;
	}
	*(unsigned short *) (p + 0) = 0x037f;		/* fcw: default, all masked */
	*(unsigned int *) (p + 24) = 0x00001f80;	/* mxcsr: default */
	return;
}

/* cooperative hand-back: the idle loop re-queues a state==1 thread and
 * fxrestors its image right before dispatching it again */
static void smp_thread_yield(void)
{
	int idx;
	struct SMPTHREAD *t;

	idx = smp_this_cpu();
	if (idx < 0 || idx >= smp_cap) {
		return;
	}
	if (smp_cpu[idx].cur_thread < 0) {
		return;
	}
	t = &smp_thr[smp_cpu[idx].cur_thread];
	asm_fxsave((void *) t->fpu);
	t->state = 1;
	smp_ctx_switch(&t->esp, smp_cpu[idx].idle_esp);
	return;
}

/* build the initial frame so the first ctx_switch lands in
 * smp_thread_boot() with a clean 5 dword frame */
static int smp_thread_create_p(int cpu, unsigned int (*entry)(unsigned int, unsigned int),
	unsigned int a, unsigned int b, struct MEMMAN *memman, int prio)
{
	int i, ti = -1;
	unsigned int stk, sp;
	struct SMPTHREAD *t;
	unsigned int *p;

	if (cpu < 0) {
		cpu = smp_pick_cpu(prio);		/* let the scheduler place it */
	}
	if (cpu < 0 || cpu >= smp_ncpu || cpu == smp_this_cpu()) {
		return -1;
	}
	for (i = 0; i < SMP_MAX_THREADS; i++) {
		if (smp_thr[i].used == 0) {
			ti = i;
			break;
		}
	}
	if (ti < 0) {
		return -2;
	}
	stk = memman_alloc_4k(memman, SMP_THR_STACK);
	if (stk == 0) {
		return -3;
	}
	t = &smp_thr[ti];
	t->used = 1;
	t->state = 1;
	t->cpu = cpu;
	t->run_cpu = -1;
	t->prio = prio;
	t->quota = (prio >= 2) ? 4 : ((prio == 1) ? 2 : 1);
	t->ticks = 0;
	t->slice = 0;
	t->stack_base = stk;
	t->fpu = (((unsigned int) &smp_fpu_pool[ti][0]) + 15) & 0xfffffff0;
	smp_fpu_area_init(t->fpu);
	t->entry = entry;
	t->arg = a;
	t->arg2 = b;
	t->ret = 0;
	sp = (stk + SMP_THR_STACK - 16) & 0xfffffff0;
	sp -= 20;
	p = (unsigned int *) sp;
	p[0] = 0;			/* edi */
	p[1] = 0;			/* esi */
	p[2] = 0;			/* ebx */
	p[3] = 0;			/* ebp */
	p[4] = (unsigned int) &smp_thread_boot;
	t->esp = sp;
	if (smp_thread_push(cpu, ti) != 0) {
		t->used = 0;
		memman_free_4k(memman, stk, SMP_THR_STACK);
		return -4;
	}
	return ti;
}

static int smp_thread_create(int cpu, unsigned int (*entry)(unsigned int, unsigned int),
	unsigned int a, unsigned int b, struct MEMMAN *memman)
{
	return smp_thread_create_p(cpu, entry, a, b, memman, 1);
}

static void smp_thread_boot(void)
{
	int idx;
	struct SMPTHREAD *t;

	idx = smp_this_cpu();
	if (idx < 0) {
		for (;;) {
			io_hlt();
		}
	}
	t = &smp_thr[smp_cpu[idx].cur_thread];
	t->ret = t->entry(t->arg, t->arg2);
	smp_thread_exit();
	return;
}

/* switch from the thread stack back to the idle stack of this cpu */
static void smp_thread_exit(void)
{
	int idx;
	struct SMPTHREAD *t;

	idx = smp_this_cpu();
	if (idx < 0) {
		for (;;) {
			io_hlt();
		}
	}
	t = &smp_thr[smp_cpu[idx].cur_thread];
	t->state = 3;
	smp_ctx_switch(&t->esp, smp_cpu[idx].idle_esp);
	for (;;) {
		io_hlt();
	}
	return;
}

/* AP main loop: park in hlt, run whatever thread or job is queued here */
static void smp_ap_idle(void)
{
	int idx, ti, ji;
	struct SMPTHREAD *t;
	struct SMPJOB *j;
	struct TASK *tk;

	for (;;) {
		idx = smp_this_cpu();
		if (idx < 0) {
			io_sti();
			io_hlt();
			continue;
		}
		/* the bsp turns paging on after the ap bring-up; every ap joins
		 * the same identity map the first time it passes through here */
		if (smp_cpu[idx].pg_on == 0 && pg_is_on() != 0) {
			asm_paging_on((int) pg_kernel_cr3());
			smp_cpu[idx].pg_on = 1;
		}
		/* a user level TASK pinned here (or stolen from a busier ap)
		 * takes precedence: the threads below are kernel helpers */
#ifndef TASK_AP_OFF
		tk = task_cpu_take(idx);
		if (tk != 0) {
			smp_cpu_set_task(idx, 1);
			asm_fpu_enable();
			if (tk->fpu != 0) {
				asm_fxrstor((void *) tk->fpu);
			}
			farjmp(0, tk->sel);
			/* resumed here when this cpu ran dry and handed itself
			 * back through the per cpu tss */
			smp_cpu_set_task(idx, 0);
			asm_fpu_enable();
			continue;
		}
#endif
		ti = smp_thread_pop(idx);
		if (ti < 0) {
			ti = smp_thread_steal(idx);
		}
		if (ti >= 0) {
			t = &smp_thr[ti];
			t->state = 2;
			t->run_cpu = idx;
			smp_cpu[idx].cur_thread = ti;
			asm_fxrstor((void *) t->fpu);
			smp_ctx_switch(&smp_cpu[idx].idle_esp, t->esp);
			/* a preemptive switch happens inside the timer gate, where the
			 * cpu is running with IF=0.  the idle context we come back to is
			 * the one that was saved then, so interrupts have to be opened
			 * here or every thread dispatched after a preemption would run
			 * with the timer masked (its ticks stayed 0 and it never gave
			 * the cpu back) */
			io_sti();
			smp_cpu[idx].cur_thread = -1;
			if (t->state == 3) {
				smp_cpu[idx].thr_done++;
			} else if (t->state == 1) {
				/* cooperative yield: it gave the cpu up itself */
				smp_thread_push(idx, ti);
			}
			/* state 4 = preempted by the timer, already requeued */
			continue;
		}
		ji = smp_job_claim();
		if (ji >= 0) {
			j = &smp_job[ji];
			j->cpu = idx;
			j->ret = j->fn(j->a, j->b);
			smp_cpu[idx].job_done++;
			j->state = 3;
			continue;
		}
		io_sti();
		io_hlt();
	}
	return;
}

/* timer tick on cpu idx: end the current thread's turn once its weighted
 * slice is used up.  called from the interrupt handler, so the switch
 * leaves the rest of that handler suspended on the thread's own stack;
 * when the thread is scheduled again it resumes here and unwinds to iret */
static void smp_timer_tick(int idx)
{
	struct SMPTHREAD *t;
	int ti;

	cpustat_tick_ap(idx, smp_cpu[idx].cur_thread >= 0);
	if (smp_preempt_on == 0) {
		return;
	}
	ti = smp_cpu[idx].cur_thread;
	if (ti < 0 || ti >= SMP_MAX_THREADS) {
		return;
	}
	t = &smp_thr[ti];
	t->slice++;
	t->ticks++;
	if ((unsigned int) t->slice < t->quota) {
		return;
	}
	t->slice = 0;
	smp_preempt_slices++;
	t->state = 4;
	if (smp_thread_enqueue_local(idx, ti) != 0) {
		t->state = 2;
		return;
	}
	asm_fxsave((void *) t->fpu);
	smp_ctx_switch(&t->esp, smp_cpu[idx].idle_esp);
	return;
}

/* ---------------------------------- placement, migration, balancing */

/* least loaded ap for a new thread.  with a hybrid package the background
 * class is confined to the E cores and normal/high work to the P cores; a
 * symmetric machine just takes the shortest queue.  the bsp is never a
 * target: it owns the gui, the shell and the compositor */
static int smp_pick_cpu(int prio)
{
	int pass, i, best, bestlen, hetero, want;

	hetero = (smp_dr(D_HETERO) != 0) ? 1 : 0;
	want = (hetero != 0) ? ((prio <= 0) ? 0x40 : 0x20) : 0;
	for (pass = 0; pass < 2; pass++) {
		best = -1;
		bestlen = 0x7fffffff;
		for (i = 0; i < smp_ncpu; i++) {
			if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
				continue;
			}
			if (pass == 0 && want != 0 && (int) smp_cpu[i].topo_ctype != want) {
				continue;
			}
			if (smp_runq_len[i] < bestlen) {
				bestlen = smp_runq_len[i];
				best = i;
			}
		}
		if (best >= 0) {
			return best;
		}
	}
	return -1;
}

/* take a thread out of whichever run queue holds it: the old cpu, or -1
 * when it is not queued at all (it is executing right now) */
static int smp_runq_unlink(int ti)
{
	int i, k, len, flags, h, from = -1;

	for (i = 0; i < smp_ncpu; i++) {
		flags = smp_lock(&smp_runq_lock[i]);
		len = smp_runq_len[i];
		h = smp_runq_head[i];
		for (k = 0; k < len; k++) {
			if (smp_runq[i][(h + k) % SMP_MAX_THREADS] == ti) {
				from = i;
				break;
			}
		}
		if (from >= 0) {
			for (; k < len - 1; k++) {
				smp_runq[i][(h + k) % SMP_MAX_THREADS] =
					smp_runq[i][(h + k + 1) % SMP_MAX_THREADS];
			}
			smp_runq_len[i] = len - 1;
		}
		smp_unlock(&smp_runq_lock[i], flags);
		if (from >= 0) {
			return from;
		}
	}
	return -1;
}

/* move a queued thread to another cpu.  a thread that is executing right
 * now owns no queue slot, so it is refused and the caller retries: nothing
 * ever touches a live stack */
int smp_thread_migrate(int ti, int cpu)
{
	int from;

	if (ti < 0 || ti >= SMP_MAX_THREADS || smp_thr[ti].used == 0) {
		return -1;
	}
	if (cpu < 0 || cpu >= smp_ncpu || cpu == smp_this_cpu()) {
		return -2;
	}
	if (smp_cpu[cpu].online == 0) {
		return -3;
	}
	from = smp_runq_unlink(ti);
	if (from < 0) {
		return -4;
	}
	if (from == cpu) {
		smp_thread_push(from, ti);
		return from;
	}
	smp_thr[ti].cpu = cpu;
	if (smp_thread_push(cpu, ti) != 0) {
		smp_thr[ti].cpu = from;
		smp_thread_push(from, ti);
		return -5;
	}
	return from;
}

/* take the tail: the head-of-line thread of the owner stays put */
static int smp_thread_pop_tail(int cpu)
{
	int flags, len, ti;

	if (cpu < 0 || cpu >= smp_cap) {
		return -1;
	}
	flags = smp_lock(&smp_runq_lock[cpu]);
	len = smp_runq_len[cpu];
	if (len == 0) {
		smp_unlock(&smp_runq_lock[cpu], flags);
		return -1;
	}
	ti = smp_runq[cpu][(smp_runq_head[cpu] + len - 1) % SMP_MAX_THREADS];
	smp_runq_len[cpu] = len - 1;
	smp_unlock(&smp_runq_lock[cpu], flags);
	return ti;
}

/* pull the tail off the longest ap queue and hand it to the shortest one;
 * only worth doing when the gap is two threads or more */
static int smp_balance(void)
{
	int i, maxc = -1, minc = -1, maxl = 0, minl = 0x7fffffff, len, ti;

	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		len = smp_runq_len[i];
		if (len > maxl) {
			maxl = len;
			maxc = i;
		}
		if (len < minl) {
			minl = len;
			minc = i;
		}
	}
	if (maxc < 0 || minc < 0 || maxc == minc || maxl - minl < 2) {
		return 0;
	}
	ti = smp_thread_pop_tail(maxc);
	if (ti < 0) {
		return 0;
	}
	if (smp_thread_push(minc, ti) != 0) {
		smp_thread_push(maxc, ti);
		return 0;
	}
	smp_thr[ti].cpu = minc;
	smp_bal_moved++;
	return 1;
}

int smp_balance_pass(void)
{
	return smp_balance();
}
/* ------------------------------------------------ global kernel lock */

void smp_bkl_enter(int cls)
{
	int idx, flags;
	unsigned int t0;

	idx = smp_this_cpu();
	flags = io_load_eflags();
	io_cli();
	if (xchg32((int *) &smp_bkl_lock, 1) != 0) {
		smp_bkl_contend++;
		t0 = smp_tsc();
		while (xchg32((int *) &smp_bkl_lock, 1) != 0) {
			/* spin */
		}
		t0 = smp_tsc() - t0;
		if (t0 > smp_bkl_hold_max) {
			smp_bkl_hold_max = t0;
		}
	}
	smp_bkl_owner = idx;
	smp_bkl_cls = cls;
	if (idx >= 0 && idx < smp_cap) {
		smp_bkl_efl[idx] = flags;
		smp_bkl_last_cls[idx] = cls;
	}
	return;
}

void smp_bkl_leave(void)
{
	int idx;

	idx = smp_this_cpu();
	smp_bkl_owner = -1;
	smp_bkl_cls = -1;
	smp_bkl_lock = 0;
	if (idx >= 0 && idx < smp_cap && (smp_bkl_efl[idx] & 0x200) != 0) {
		io_sti();
	}
	return;
}

/* layered acquire: order must go core -> gui -> fs -> net.  a violation is
 * counted, never deadlocked on */
void smp_bkl_enter_cls(int cls)
{
	int idx, prev;

	idx = smp_this_cpu();
	prev = (idx >= 0 && idx < smp_cap) ? smp_bkl_last_cls[idx] : cls;
	if (prev >= 0 && cls > prev) {
		smp_bkl_order_bad++;
	}
	smp_bkl_enter(cls);
	return;
}

int smp_bkl_contend_count(void)
{
	return smp_bkl_contend;
}

int smp_bkl_order_bad_count(void)
{
	return smp_bkl_order_bad;
}

/* ------------------------------------------------------------ spinlock */

int smp_lock(volatile int *lk)
{
	int flags;

	flags = io_load_eflags();
	io_cli();
	while (xchg32((int *) lk, 1) != 0) {
		/* spin */
	}
	return flags & 0x00000200;
}

void smp_unlock(volatile int *lk, int flags)
{
	*lk = 0;
	if (flags != 0) {
		io_sti();
	}
	return;
}

/* ------------------------------------------------------------- self tests */

/* two threads on one ap, each owning a different x87 control word.  without
 * per-thread fpu state the second thread's fcw survives the first one's
 * resume and the mismatch count comes back non-zero */
static unsigned int smp_fpu_worker(unsigned int a, unsigned int b)
{
	unsigned int want = a & 0x0f3f, got, i, bad = 0;

	(void) b;
	asm_fpu_setcw(a);
	for (i = 0; i < 1200; i++) {
		got = asm_fpu_getcw() & 0x0f3f;
		if (got != want) {
			bad++;
		}
		smp_thread_yield();
	}
	got = asm_fpu_getcw() & 0x0f3f;
	if (got != want) {
		bad++;
	}
	return (bad << 16) | (got & 0xffff);
}

static void smp_fpu_test(struct MEMMAN *memman)
{
	int cpu = -1, i, a, b, ok = 0, spin;
	unsigned int ra = 0, rb = 0;

	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && smp_cpu[i].online != 0) {
			cpu = i;
			break;
		}
	}
	if (cpu < 0) {
		smp_dw(D_FPU_OK, 0xffffffff);	/* single cpu: not applicable */
		return;
	}
	a = smp_thread_create_p(cpu, smp_fpu_worker, 0x037f, 0, memman, 1);
	b = smp_thread_create_p(cpu, smp_fpu_worker, 0x077f, 0, memman, 1);
	if (a < 0 || b < 0) {
		if (a >= 0) {
			smp_thr[a].used = 0;
		}
		if (b >= 0) {
			smp_thr[b].used = 0;
		}
		smp_dw(D_FPU_OK, 0xfffffffe);
		return;
	}
	for (spin = 0; spin < 40000; spin++) {
		if (smp_thr[a].state == 3 && smp_thr[b].state == 3) {
			break;
		}
		smp_udelay(50);
	}
	ra = smp_thr[a].ret;
	rb = smp_thr[b].ret;
	if (smp_thr[a].state == 3 && (ra >> 16) == 0) {
		ok++;
	}
	if (smp_thr[b].state == 3 && (rb >> 16) == 0) {
		ok++;
	}
	smp_dw(D_FPU_OK, (unsigned int) ok);
	smp_dw(D_FPU_A, ra);
	smp_dw(D_FPU_B, rb);
	smp_logval("SMP: fpu ok=", ok);
	memman_free_4k(memman, smp_thr[a].stack_base, SMP_THR_STACK);
	memman_free_4k(memman, smp_thr[b].stack_base, SMP_THR_STACK);
	smp_thr[a].used = 0;
	smp_thr[b].used = 0;
	return;
}

/* one thread per ap, each reducing its own slice; the sum over all cpus
 * must equal the sequential total */
static void smp_thread_test(struct MEMMAN *memman, unsigned int blk, unsigned int len, unsigned int seq)
{
	int i, spin, nth = 0, ti[SMP_MAX_THREADS], done;
	unsigned int slice, off, sum = 0, left;

	slice = (len + (unsigned int) smp_online - 1) / (unsigned int) smp_online;
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		off = (unsigned int)(nth + 1) * slice;
		if (off >= len) {
			break;
		}
		ti[nth] = smp_thread_create(i, smp_sum_bytes, blk + off,
			(len - off > slice) ? slice : (len - off), memman);
		if (ti[nth] < 0) {
			break;
		}
		nth++;
	}
	if (nth == 0) {
		return;
	}
	done = 0;
	for (spin = 0; spin < 20000; spin++) {
		done = 0;
		for (i = 0; i < nth; i++) {
			if (smp_thr[ti[i]].state == 3) {
				done++;
			}
		}
		if (done == nth) {
			break;
		}
		smp_udelay(50);
	}
	sum = smp_sum_bytes(blk, (len > slice) ? slice : len);
	left = (unsigned int)(nth + 1) * slice;
	if (left < len) {
		sum += smp_sum_bytes(blk + left, len - left);
	}
	for (i = 0; i < nth; i++) {
		sum += smp_thr[ti[i]].ret;
		memman_free_4k(memman, smp_thr[ti[i]].stack_base, SMP_THR_STACK);
		smp_thr[ti[i]].used = 0;
	}
	smp_dw(D_THR_OK, (unsigned int) done);
	smp_dw(D_THR_SUM, sum);
	smp_dw(D_THR_EXP, seq);
	smp_logval("SMP: thr done=", done);
	return;
}

/* shared counter guarded by the global kernel lock: with a working lock
 * the total is exact, a broken lock loses updates under contention */
static volatile int smp_lock_cnt;

static unsigned int smp_lock_worker(unsigned int a, unsigned int b)
{
	int i, n = (int) a;

	(void) b;
	for (i = 0; i < n; i++) {
		smp_bkl_enter(KLC_CORE);
		smp_lock_cnt = smp_lock_cnt + 1;
		smp_bkl_leave();
	}
	return (unsigned int) i;
}

static void smp_lock_test(struct MEMMAN *memman, unsigned int iters)
{
	int i, nth = 0, ti[SMP_MAX_THREADS], spin, done = 0;

	smp_lock_cnt = 0;
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		ti[nth] = smp_thread_create(i, smp_lock_worker, iters, 0, memman);
		if (ti[nth] < 0) {
			break;
		}
		nth++;
	}
	for (i = 0; i < (int) iters; i++) {
		smp_bkl_enter(KLC_CORE);
		smp_lock_cnt = smp_lock_cnt + 1;
		smp_bkl_leave();
	}
	for (spin = 0; spin < 40000; spin++) {
		done = 0;
		for (i = 0; i < nth; i++) {
			if (smp_thr[ti[i]].state == 3) {
				done++;
			}
		}
		if (done == nth) {
			break;
		}
		smp_udelay(50);
	}
	smp_dw(D_LOCK_OK, (unsigned int) done);
	smp_dw(D_LOCK_VAL, (unsigned int) smp_lock_cnt);
	smp_dw(D_LOCK_EXP, (unsigned int)((nth + 1) * (int) iters));
	smp_dw(D_BKL_CONTEND, (unsigned int) smp_bkl_contend);
	smp_dw(D_BKL_BAD, (unsigned int) smp_bkl_order_bad);
	smp_logval("SMP: lock val=", smp_lock_cnt);
	for (i = 0; i < nth; i++) {
		memman_free_4k(memman, smp_thr[ti[i]].stack_base, SMP_THR_STACK);
		smp_thr[ti[i]].used = 0;
	}
	return;
}

/* every thread is pushed onto one ap on purpose; the other aps have to
 * steal them, so the run mask must cover more than the home cpu */
static void smp_steal_test(struct MEMMAN *memman, unsigned int blk, unsigned int len, unsigned int seq)
{
	int i, nth = 0, th[SMP_MAX_THREADS], spin, done = 0, home = -1;
	unsigned int slice, off, sum = 0, mask = 0;

	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && smp_cpu[i].online != 0) {
			home = i;
			break;
		}
	}
	if (home < 0) {
		return;
	}
	slice = (len / 4) & 0xfffffffc;
	if (slice == 0) {
		return;
	}
	for (i = 0; i < 4; i++) {
		off = (unsigned int) i * slice;
		th[nth] = smp_thread_create(home, smp_sum_bytes, blk + off,
			(i == 3) ? (len - off) : slice, memman);
		if (th[nth] < 0) {
			break;
		}
		nth++;
	}
	for (spin = 0; spin < 20000 && done < nth; spin++) {
		done = 0;
		for (i = 0; i < nth; i++) {
			if (smp_thr[th[i]].state == 3) {
				done++;
			}
		}
		if (done < nth) {
			smp_udelay(50);
		}
	}
	for (i = 0; i < nth; i++) {
		sum += smp_thr[th[i]].ret;
		if (smp_thr[th[i]].run_cpu >= 0 && smp_thr[th[i]].run_cpu < 31) {
			mask |= 1u << smp_thr[th[i]].run_cpu;
		}
		memman_free_4k(memman, smp_thr[th[i]].stack_base, SMP_THR_STACK);
		smp_thr[th[i]].used = 0;
	}
	smp_dw(D_ANY_OK, (unsigned int) done);
	smp_dw(D_ANY_SUM, sum);
	smp_dw(D_ANY_EXP, seq);
	smp_dw(D_STEAL, (unsigned int) smp_runq_steal);
	smp_dw(D_ANY_MASK, mask);
	return;
}

/* preemption proof: two pure cpu loops on the same ap.  without a timer
 * the first one would never give the cpu up, so cnt[1] would stay 0 */
static volatile int smp_pr_cnt[2];
static volatile int smp_pr_stop;

static unsigned int smp_pr_worker(unsigned int a, unsigned int b)
{
	int slot = (int) a;

	(void) b;
	while (smp_pr_stop == 0) {
		smp_pr_cnt[slot]++;
	}
	return (unsigned int) smp_pr_cnt[slot];
}

static void smp_preempt_test(struct MEMMAN *memman)
{
	int i, home = -1, th[2], spin, ok = 0;
	unsigned int c0 = 0, c1 = 0, ticks = 0;

	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && smp_cpu[i].online != 0) {
			home = i;
			break;
		}
	}
	if (home < 0) {
		return;
	}
	smp_pr_cnt[0] = 0;
	smp_pr_cnt[1] = 0;
	smp_pr_stop = 0;
	th[0] = smp_thread_create(home, smp_pr_worker, 0, 0, memman);
	th[1] = smp_thread_create(home, smp_pr_worker, 1, 0, memman);
	if (th[0] < 0 || th[1] < 0) {
		return;
	}
	smp_preempt_on = 1;
	for (spin = 0; spin < 4000; spin++) {
		c0 = (unsigned int) smp_pr_cnt[0];
		c1 = (unsigned int) smp_pr_cnt[1];
		/* both loops must progress and the timer must have taken the
		 * cpu away several times, else it is not preemption */
		if (c0 > 2000 && c1 > 2000 && smp_preempt_slices >= 3) {
			ok = 1;
			break;
		}
		smp_udelay(50);
	}
	ticks = smp_cpu[home].timer_ticks;
	smp_pr_stop = 1;
	for (spin = 0; spin < 20000; spin++) {
		if (smp_thr[th[0]].state == 3 && smp_thr[th[1]].state == 3) {
			break;
		}
		smp_udelay(50);
	}
	smp_preempt_on = 0;
	smp_dw(D_PR_OK, (unsigned int) ok);
	smp_dw(D_PR_C0, c0);
	smp_dw(D_PR_C1, c1);
	smp_dw(D_PR_TICKS, ticks);
	smp_dw(D_PR_SLICES, (unsigned int) smp_preempt_slices);
	for (i = 0; i < 2; i++) {
		if (smp_thr[th[i]].state == 3) {
			memman_free_4k(memman, smp_thr[th[i]].stack_base, SMP_THR_STACK);
			smp_thr[th[i]].used = 0;
		}
	}
	return;
}

/* priority proof: one low and one high thread pinned to one ap, both pure
 * cpu loops.  the weighted slice must give the high one clearly more
 * timer ticks than the low one (4:1 quota) */
static volatile int smp_pio_cnt[2];
static volatile int smp_pio_stop;

static unsigned int smp_pio_worker(unsigned int a, unsigned int b)
{
	int slot = (int) a;

	(void) b;
	while (smp_pio_stop == 0) {
		smp_pio_cnt[slot]++;
	}
	return (unsigned int) smp_pio_cnt[slot];
}

static void smp_prio_test(struct MEMMAN *memman)
{
	int i, home = -1, lo, hi, spin, ok = 0;
	unsigned int tlo = 0, thi = 0;

	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && smp_cpu[i].online != 0) {
			home = i;
			break;
		}
	}
	if (home < 0) {
		return;
	}
	smp_pio_cnt[0] = 0;
	smp_pio_cnt[1] = 0;
	smp_pio_stop = 0;
	/* pin both loops to one cpu: a stealing core would give one of them
	 * its own full rate and both tick counts would look equal */
	smp_steal_off = 1;
	lo = smp_thread_create_p(home, smp_pio_worker, 0, 0, memman, 0);
	hi = smp_thread_create_p(home, smp_pio_worker, 1, 0, memman, 2);
	if (lo < 0 || hi < 0) {
		smp_pio_stop = 1;
		smp_steal_off = 0;
		return;
	}
	smp_preempt_on = 1;
	for (spin = 0; spin < 8000; spin++) {
		tlo = smp_thr[lo].ticks;
		thi = smp_thr[hi].ticks;
		if (tlo + thi >= 12 && tlo >= 3) {
			break;
		}
		smp_udelay(50);
	}
	smp_pio_stop = 1;
	for (spin = 0; spin < 20000; spin++) {
		if (smp_thr[lo].state == 3 && smp_thr[hi].state == 3) {
			break;
		}
		smp_udelay(50);
	}
	smp_preempt_on = 0;
	smp_steal_off = 0;
	tlo = smp_thr[lo].ticks;
	thi = smp_thr[hi].ticks;
	if (tlo >= 2 && thi >= tlo * 2) {
		ok = 1;
	}
	if (smp_pio_cnt[1] >= 2 && smp_pio_cnt[1] >= smp_pio_cnt[0] * 2) {
		ok = 1;				/* counters agree: high prio got the cpu */
	}
	smp_dw(D_PRIO_OK, (unsigned int) ok);
	smp_dw(D_PRIO_HI, thi);
	smp_dw(D_PRIO_LO, tlo);
	smp_dw(39, (unsigned int) smp_pio_cnt[0]);
	smp_dw(40, (unsigned int) smp_pio_cnt[1]);
	smp_dw(41, (unsigned int) smp_thr[lo].run_cpu);
	smp_dw(42, (unsigned int) smp_thr[hi].run_cpu);
	smp_dw(43, (unsigned int) smp_thr[hi].state);
	smp_dw(44, (unsigned int) smp_thr[lo].state);
	smp_dw(45, (unsigned int) home);
	for (i = 0; i < 2; i++) {
		if (smp_thr[lo].state == 3 && i == 0) {
			memman_free_4k(memman, smp_thr[lo].stack_base, SMP_THR_STACK);
			smp_thr[lo].used = 0;
		}
		if (smp_thr[hi].state == 3 && i == 1) {
			memman_free_4k(memman, smp_thr[hi].stack_base, SMP_THR_STACK);
			smp_thr[hi].used = 0;
		}
	}
	return;
}

/* balance proof: park four threads on one ap queue with the wake ipi held
 * back, so the queues stay exactly as built.  one balance pass must hand a
 * thread to the shortest queue and shorten the longest one */
static volatile int smp_bal_cnt[4];
static volatile int smp_bal_stop;

static unsigned int smp_bal_worker(unsigned int a, unsigned int b)
{
	int slot = (int) a;

	(void) b;
	while (smp_bal_stop == 0) {
		smp_bal_cnt[slot]++;
	}
	return (unsigned int) smp_bal_cnt[slot];
}

static int smp_runq_max(void)
{
	int i, m = 0, len;

	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		len = smp_runq_len[i];
		if (len > m) {
			m = len;
		}
	}
	return m;
}

static void smp_bal_test(struct MEMMAN *memman)
{
	int i, home = -1, th[4], nth = 0, spin, b0, b1, moved, done;

	smp_bal_moved = 0;
	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && smp_cpu[i].online != 0) {
			home = i;
			break;
		}
	}
	if (home < 0) {
		smp_dw(D_BAL_MOVED, 0xffffffff);	/* no ap: not tested */
		return;
	}
	for (i = 0; i < smp_ncpu; i++) {
		if (i != smp_this_cpu() && i != home && smp_cpu[i].online != 0) {
			break;
		}
	}
	if (i >= smp_ncpu) {
		smp_dw(D_BAL_MOVED, 0xffffffff);	/* single ap: nowhere to hand work */
		return;
	}
	for (i = 0; i < 4; i++) {
		smp_bal_cnt[i] = 0;
	}
	smp_bal_stop = 0;
	smp_push_quiet = 1;
	for (i = 0; i < 4; i++) {
		th[nth] = smp_thread_create_p(home, smp_bal_worker, (unsigned int) i, 0, memman, 1);
		if (th[nth] < 0) {
			break;
		}
		nth++;
	}
	smp_push_quiet = 0;
	b0 = smp_runq_max();
	moved = smp_balance();
	b1 = smp_runq_max();
	smp_bal_stop = 1;
	for (spin = 0; spin < 20000; spin++) {
		done = 0;
		for (i = 0; i < nth; i++) {
			if (smp_thr[th[i]].state == 3) {
				done++;
			}
		}
		if (done == nth) {
			break;
		}
		smp_udelay(50);
	}
	smp_dw(D_BAL_MOVED, (unsigned int) moved);
	smp_dw(D_BAL_MAXB, (unsigned int) b0);
	smp_dw(D_BAL_MAXA, (unsigned int) b1);
	for (i = 0; i < nth; i++) {
		if (smp_thr[th[i]].state == 3) {
			memman_free_4k(memman, smp_thr[th[i]].stack_base, SMP_THR_STACK);
			smp_thr[th[i]].used = 0;
		}
	}
	return;
}

/* migration proof: build a thread on ap A with the wake ipi held back so it
 * is a ready entry with no live stack, then move it to ap B.  it must start
 * and run on B */
static volatile int smp_mig_cnt;
static volatile int smp_mig_stop;

static unsigned int smp_mig_worker(unsigned int a, unsigned int b)
{
	(void) a;
	(void) b;
	while (smp_mig_stop == 0) {
		smp_mig_cnt++;
	}
	return (unsigned int) smp_mig_cnt;
}

static void smp_migrate_test(struct MEMMAN *memman)
{
	int i, home = -1, dst = -1, ti, spin, from = -1, to = -1, ok = 0;
	unsigned int c0, c1;

	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_this_cpu() || smp_cpu[i].online == 0) {
			continue;
		}
		if (home < 0) {
			home = i;
		} else if (dst < 0) {
			dst = i;
		}
	}
	if (home < 0 || dst < 0) {
		smp_dw(D_MIG_OK, 0xffffffff);		/* needs two aps: mark not tested */
		smp_dw(D_MIG_FROM, 0xffffffff);
		smp_dw(D_MIG_TO, 0xffffffff);
		return;
	}
	smp_mig_cnt = 0;
	smp_mig_stop = 0;
	/* stealing has to stay off here: the wake broadcast would let the third
	 * ap take the thread off the destination queue before it starts, and
	 * then the proof would read a cpu nobody asked for */
	smp_steal_off = 1;
	smp_push_quiet = 1;
	ti = smp_thread_create_p(home, smp_mig_worker, 0, 0, memman, 1);
	smp_push_quiet = 0;
	if (ti < 0) {
		smp_steal_off = 0;
		return;
	}
	from = smp_thread_migrate(ti, dst);		/* this broadcasts the wake */
	if (from < 0) {
		smp_thread_push(home, ti);
	}
	c0 = (unsigned int) smp_mig_cnt;
	for (spin = 0; spin < 20000; spin++) {
		if ((unsigned int) smp_mig_cnt > 1000) {
			break;
		}
		smp_udelay(50);
	}
	to = smp_thr[ti].run_cpu;
	c1 = (unsigned int) smp_mig_cnt;
	smp_mig_stop = 1;
	smp_steal_off = 0;
	for (spin = 0; spin < 20000; spin++) {
		if (smp_thr[ti].state == 3) {
			break;
		}
		smp_udelay(50);
	}
	if (from == home && to == dst && c1 > c0) {
		ok = 1;
	}
	smp_dw(D_MIG_OK, (unsigned int) ok);
	smp_dw(D_MIG_FROM, (unsigned int) from);
	smp_dw(D_MIG_TO, (unsigned int) to);
	smp_dw(D_MIG_CNT, c1);
	smp_dw(D_MIG_AT, (unsigned int) dst);
	if (smp_thr[ti].state == 3) {
		memman_free_4k(memman, smp_thr[ti].stack_base, SMP_THR_STACK);
		smp_thr[ti].used = 0;
	}
	return;
}

static void smp_job_test(unsigned int blk, unsigned int len, unsigned int seq)
{
	int i, spin, n = 0, done = 0;
	unsigned int slice, sum = 0, mask = 0;

	slice = (len / 8) & 0xfffffffc;
	if (slice == 0) {
		return;
	}
	for (i = 0; i < 8; i++) {
		unsigned int off = (unsigned int) i * slice;

		if (smp_job_submit(smp_sum_bytes, blk + off,
			(i == 7) ? (len - off) : slice) >= 0) {
			n++;
		}
	}
	for (spin = 0; spin < 40000; spin++) {
		done = 0;
		sum = 0;
		mask = 0;
		for (i = 0; i < SMP_MAX_JOBS; i++) {
			if (smp_job[i].state == 3) {
				done++;
				sum += smp_job[i].ret;
				if (smp_job[i].cpu >= 0 && smp_job[i].cpu < 31) {
					mask |= 1u << smp_job[i].cpu;
				}
			}
		}
		if (done == n && n > 0) {
			break;
		}
		smp_udelay(50);
	}
	smp_dw(D_JOB_OK, (unsigned int) done);
	smp_dw(D_JOB_SUM, sum);
	smp_dw(D_JOB_EXP, seq);
	smp_dw(D_JOB_MASK, mask);
	for (i = 0; i < SMP_MAX_JOBS; i++) {
		smp_job[i].state = 0;
	}
	return;
}
/* ----------------------------------------------------------- AP entry */

/* first C code on an application processor.  the trampoline already put us
 * in 32-bit protected mode with the temp GDT (selectors 0x08 data, 0x10
 * kernel code), so all that is left is the real GDT/IDT, the per-cpu TSS,
 * the local APIC and then the idle loop */
void smp_ap_enter(void)
{
	int idx;
	unsigned int id;

	idx = (int) *(volatile unsigned int *)(SMP_PARAM + 0x18);
	*(volatile unsigned int *)(SMP_PARAM + 0x20) = SMP_PARAM_ACK;
	smp_dw(D_M_C, 0xA3);
	smp_tw(40, 0xA3);
	load_gdtr(0xffff, ADR_GDT);
	load_idtr(LIMIT_IDT, ADR_IDT);
	asm_fpu_enable();
	if (idx < 0 || idx >= smp_cap) {
		for (;;) {
			io_hlt();
		}
	}
	id = lapic_read(LAPIC_REG_ID) >> 24;
	smp_cpu[idx].apic_id = (int) id;
	smp_cpu[idx].online = 1;
	smp_online++;
	smp_dw(D_ID, id);
	smp_dw(D_STACK, smp_cpu[idx].stack_top);
	smp_dw(D_ENTRY, (unsigned int) &smp_ap_enter);
	lapic_enable();
	lapic_write(LAPIC_REG_LVT_LINT0, 0x00010000);	/* AP 不放行 PIC ExtINT，中断只留在 BSP */
	lapic_write(LAPIC_REG_LVT_LINT1, 0x00010000);
	smp_tss_setup(idx);
	smp_tss_load(idx);
	smp_tw(41, (unsigned int) idx);
	smp_lapic_timer_start(smp_timer_ticr);
	smp_tw(42, 0x4242);
	smp_dw(D_AP_ON, (unsigned int) smp_online);
	smp_dw(D_ONLINE, (unsigned int) smp_online);
	smp_tw(43, 0x4343);
	smp_logval("A", idx);
	io_sti();
	smp_ap_idle();
	return;
}

/* ------------------------------------------------------------ bring-up */

/* ------------------------------------------------- per-cpu allocation
 * Every per-cpu table is sized from the MADT count at boot, so the kernel
 * supports any number of cores (no 32-core ceiling any more) and pays only
 * for what the machine has.  Blocks come from the *highest* free memory so
 * the 636 KB low heap stays available for the UI layers.
 */
static void *smp_zalloc(struct MEMMAN *man, unsigned int size)
{
	unsigned int a;

	size = (size + 0xfff) & 0xfffff000u;
	a = memman_alloc_high_4k(man, size);
	if (a == 0) {
		a = memman_alloc_4k(man, size);
	}
	if (a == 0) {
		return 0;
	}
	{
		unsigned char *q = (unsigned char *) a;
		unsigned int i;
		for (i = 0; i < size; i++) {
			q[i] = 0;
		}
	}
	return (void *) a;
}

static int smp_alloc_cpu(struct MEMMAN *man, int n)
{
	int i;

	if (n < 1) {
		n = 1;
	}
	if (n > SMP_MAX_CPU) {
		n = SMP_MAX_CPU;
	}
	smp_cap = n;
	smp_cpu = (struct SMPCPU *) smp_zalloc(man, sizeof (struct SMPCPU) * (unsigned int) n);
	smp_tss = (struct TSS32 *) smp_zalloc(man, sizeof (struct TSS32) * (unsigned int) n);
	smp_runq = (int (*)[SMP_MAX_THREADS]) smp_zalloc(man,
			(unsigned int) sizeof (int) * SMP_MAX_THREADS * (unsigned int) n);
	smp_runq_head = (volatile int *) smp_zalloc(man, (unsigned int) sizeof (int) * (unsigned int) n);
	smp_runq_len = (volatile int *) smp_zalloc(man, (unsigned int) sizeof (int) * (unsigned int) n);
	smp_runq_lock = (volatile int *) smp_zalloc(man, (unsigned int) sizeof (int) * (unsigned int) n);
	smp_bkl_efl = (int *) smp_zalloc(man, (unsigned int) sizeof (int) * (unsigned int) n);
	smp_bkl_last_cls = (int *) smp_zalloc(man, (unsigned int) sizeof (int) * (unsigned int) n);
	if (smp_cpu == 0 || smp_tss == 0 || smp_runq == 0 || smp_runq_head == 0 ||
	    smp_runq_len == 0 || smp_runq_lock == 0 || smp_bkl_efl == 0 || smp_bkl_last_cls == 0) {
		smp_cap = 0;
		return -1;
	}
	for (i = 0; i < n; i++) {
		smp_cpu[i].apic_id = smp_apid[i];
		smp_cpu[i].present = (smp_apfl[i] != 0) ? 1 : 0;
		smp_cpu[i].online = 0;
		smp_cpu[i].cur_thread = -1;
		smp_bkl_efl[i] = 0;
		smp_bkl_last_cls[i] = -1;
	}
	return 0;
}

int smp_max_cpu(void)
{
	return smp_cap;
}

void smp_init(struct MEMMAN *memman)
{
	int i, spin, present = 0, ping;
	unsigned int a, blk, len = 0, seq = 0;
	unsigned int m126, m127;

	/* copy the trampoline first: the blob owns 0x7000..0x7fff and the
	 * diagnostic page sits in its unused tail */
	smp_copy_tramp();
	smp_tw(99, 0x1A1A0001);
	asm_fpu_enable();
	m126 = smp_dr(126);
	m127 = smp_dr(127);
	for (i = 0; i < SMP_DIAG_SLOTS; i++) {
		smp_dw(i, 0);
	}
	smp_dw(126, m126);
	smp_dw(127, m127);
	/* probe the cycle counter: two reads with a busy gap in between.
	 * slots 32/33 stay equal on a frozen tsc (the qemu qemu32 model does
	 * that here), which is exactly why no delay may depend on it */
	{
		unsigned int k, t0, t1;

		t0 = smp_tsc();
		for (k = 0; k < 200000U; k++) {
			t1 = smp_tsc();
		}
		t1 = smp_tsc();
		smp_dw(32, t0);
		smp_dw(33, t1);
	}
	if (smp_state != 1) {
		smp_acpi_scan();		/* second try, now that memory is usable */
	}
	smp_dw(D_RSDP, smp_rsdp_addr);
	smp_dw(D_MADT, smp_madt_addr);
	smp_dw(D_LAPIC, smp_lapic_base);
	smp_dw(D_NCPU, (unsigned int) smp_ncpu);
	if (smp_state != 1 || smp_lapic_base == 0) {
		smp_dw(D_VER, 0xdead0001);
		return;
	}
	/* every per-cpu table is sized from the detected core count */
	if (smp_alloc_cpu(memman, smp_ncpu) != 0) {
		smp_dw(D_VER, 0xdead0002);
		smp_logval("SMP: no per-cpu memory", 0);
		return;
	}
	smp_logval("SMP: per-cpu tables", smp_cap);
	smp_bsp_index = smp_this_cpu();
	if (smp_bsp_index < 0) {
		smp_bsp_index = 0;
	}
	smp_dw(D_BSP, (unsigned int)(smp_bsp_index + 1));
	lapic_enable();
	lapic_write(LAPIC_REG_LVT_LINT1, 0x00010000);	/* BSP 独占 PIC 中断：LINT0=ExtINT */
	lapic_write(LAPIC_REG_LVT_LINT0, 0x00000700);
	smp_dw(D_VER, lapic_read(LAPIC_REG_VER));
	smp_dw(D_SVR, lapic_read(LAPIC_REG_SVR));
	smp_dw(D_ESR, lapic_read(LAPIC_REG_ESR));
	smp_timer_calibrate();

	/* bsp stack + tss: the tss is what ring3 code uses on entry */
	a = memman_alloc_4k(memman, SMP_STACK_SIZE);
	smp_cpu[smp_bsp_index].stack_base = a;
	smp_cpu[smp_bsp_index].stack_top = a + SMP_STACK_SIZE;
	smp_cpu[smp_bsp_index].online = 1;
	smp_cpu[smp_bsp_index].cur_thread = -1;
	smp_online = 1;
	smp_tss_setup(smp_bsp_index);
	smp_tss_load(smp_bsp_index);

	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_bsp_index) {
			continue;
		}
		if (smp_cpu[i].present == 0) {
			continue;
		}
		present++;
		a = memman_alloc_4k(memman, SMP_STACK_SIZE);
		smp_cpu[i].stack_base = a;
		smp_cpu[i].stack_top = a + SMP_STACK_SIZE;
		smp_cpu[i].cur_thread = -1;
		smp_tss_setup(i);
	}
	smp_logval("S3 stacks", (int) smp_online);
	smp_build_temp_gdt();
	smp_dw(D_GDTR, SMP_GDTR);
	smp_logval("S4 wakes", (int) present);
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_bsp_index || smp_cpu[i].present == 0) {
			continue;
		}
		smp_wake_ap(i);
	}
	smp_logval("S4w sent", (int) i);
	for (spin = 0; spin < 300; spin++) {
		if (smp_online >= present + 1) {
			break;
		}
		smp_udelay(10000);
	}
	smp_dw(D_AP_ON, (unsigned int)(smp_online - 1));
	smp_dw(D_ONLINE, (unsigned int) smp_online);
	smp_dw(D_M_REAL, *(volatile unsigned int *)0xA020);
	smp_dw(D_M_PM, *(volatile unsigned int *)0xA024);
	smp_dw(D_M_C, *(volatile unsigned int *)0xA028);
	smp_dw(D_ESR, lapic_read(LAPIC_REG_ESR));
	smp_state = 2;
	smp_tw(0, 0x5000);
	smp_logval("S5 woke", (int) smp_online);
	smp_logval("SMP: online=", smp_online);
	if (smp_online <= 1) {
		return;
	}

	/* the cross core paths: a plain reschedule ipi and a tlb shootdown */
	ping = 0;
	smp_logval("S6 ipi", 1);
	smp_tw(1, 0x5101);
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_bsp_index || smp_cpu[i].online == 0) {
			continue;
		}
		smp_tw(20 + i, smp_cpu[i].apic_id);
		lapic_send_ipi(smp_cpu[i].apic_id, SMP_VEC_RESCHED);
	}
	smp_tw(2, 0x5102);
	smp_udelay(20000);
	smp_tw(3, 0x5103);
	for (i = 0; i < smp_ncpu; i++) {
		if (smp_cpu[i].ipi_count > 0) {
			ping++;
		}
	}
	smp_dw(D_IPI_OK, (unsigned int) ping);
	smp_logval("S7 ipi done", ping);
	for (i = 0; i < smp_ncpu && i < 4; i++) {
		smp_logval("Pi", i);
		smp_logval(" id", smp_cpu[i].apic_id);
		smp_logval(" ipi", (int) smp_cpu[i].ipi_count);
		smp_logval(" tlb", (int) smp_cpu[i].tlb_count);
		smp_logval(" onl", smp_cpu[i].online);
	}
	ping = 0;
	for (i = 0; i < smp_ncpu; i++) {
		if (i == smp_bsp_index || smp_cpu[i].online == 0) {
			continue;
		}
		smp_cpu[i].shoot_vaddr = 0;
		lapic_send_ipi(smp_cpu[i].apic_id, SMP_VEC_TLB);
	}
	smp_udelay(20000);
	for (i = 0; i < smp_ncpu; i++) {
		if (smp_cpu[i].tlb_count > 0) {
			ping++;
		}
	}
	smp_dw(D_TLB_OK, (unsigned int) ping);
	smp_logval("S8 tlb done", ping);

	smp_tw(4, 0x5104);
	smp_topo_collect();
	smp_tw(5, 0x5105);
	smp_logval("S9 topo", 1);

	/* working block for the reduction tests */
	blk = memman_alloc_4k(memman, 0x100000);
	if (blk == 0) {
		blk = memman_alloc_4k(memman, 0x40000);
		len = 0x40000;
	} else {
		len = 0x100000;
	}
	smp_tw(6, blk);
	if (blk != 0) {
		smp_fill_block(blk, len, 7);
		seq = smp_sum_bytes(blk, len);
	}
	smp_tw(7, 0x5107);
	smp_logval("SA sum", (int) seq);

	/* cross core call channel */
	{
		unsigned int sum = 0, exp = 0, rv = 0, out = 0;
		int ok = 0;

		for (i = 0; i < smp_ncpu; i++) {
			if (i == smp_bsp_index || smp_cpu[i].online == 0) {
				continue;
			}
			if (smp_call(i, smp_sum_bytes, blk, len, &rv) == 0) {
				sum += rv;
				exp += seq;
				ok++;
			}
		}
		(void) out;
		smp_dw(D_CALL_OK, (unsigned int) ok);
		smp_dw(D_CALL_SUM, sum);
		smp_dw(D_CALL_EXP, exp);
		smp_parallel(smp_sum_bytes, blk, len, &out);
		smp_dw(D_PAR_OUT, out);
		smp_dw(D_PAR_SEQ, seq);
	}

	if (blk == 0) {
		return;
	}
	smp_tw(8, 0x5108);
	smp_job_test(blk, len, seq);
	smp_tw(9, 0x5109);
	smp_logval("SB jobs", 1);
	smp_tw(10, 0x5110);
	smp_thread_test(memman, blk, len, seq);
	smp_tw(11, 0x5111);
	smp_fpu_test(memman);
	smp_tw(18, 0x5118);
	smp_lock_test(memman, 2000);
	smp_tw(12, 0x5112);
	smp_steal_test(memman, blk, len, seq);
	smp_tw(13, 0x5113);
	smp_preempt_test(memman);
	smp_tw(14, 0x5114);
	smp_prio_test(memman);
	smp_tw(15, 0x5115);
	smp_bal_test(memman);
	smp_tw(16, 0x5116);
	smp_migrate_test(memman);
	smp_tw(17, 0x5117);
	memman_free_4k(memman, blk, len);
	smp_logval("SMP: bring-up done, online=", smp_online);
	return;
}

/* 1.76: refresh CR3 in every per-cpu TSS (task_to_idle() farjmps through
 * them, and that reloads CR3 from here). */
void smp_tss_set_cr3_all(unsigned int cr3)
{
	int i;

	for (i = 0; i < smp_cap; i++) {
		smp_tss[i].cr3 = (int) cr3;
	}
	return;
}

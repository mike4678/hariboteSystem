#include "smp.h"
#include "lapic.h"
#include "acpi.h"
#include "mm.h"
#include "kstring.h"
#include "console.h"
#include "asm64.h"
#include "idt.h"
#include "sched.h"
#include "trampoline_data.h"

/* Trampoline is copied to physical 0x8000 (4KB aligned, SIPI vector = page #). */
#define TRAMP_BASE   0x8000u
#define STACK_SIZE   0x4000u    /* 16 KiB per AP, carved from the kernel heap */
#define FAULT_STACK  0x4000u    /* 16 KiB dedicated IST1 fault stack per core */
#define PERCPU_MAX   256

/* Bring-up timeouts. A core that misses one is reported and skipped: a boot
   that hangs waiting for a broken CPU is worse than a boot with one core less. */
#define AP_BOOT_TRIES      3
#define AP_ACK_WAIT_US     50000u
#define AP_ONLINE_WAIT_US  150000u
#define PROBE_WAIT_US      50000u

/* Scheduler tick rate, shared by every core. */
#define SMP_TIMER_HZ       100u

/* IA32_GS_BASE MSR: ring0 GS base for the current core's private area. */
#define MSR_GS_BASE  0xC0000101

/* GDT layout shared with head.asm; the C-side GDT keeps the same code/data
   selectors and appends one 16-byte 64-bit TSS descriptor pair per core. */
#define GDT_NULL    0
#define GDT_32CODE  1
#define GDT_DATA    2
#define GDT_64CODE  3
#define GDT_64DATA  4
/* Ring-3 segments sit at the low fixed indices so the selectors stay the
   familiar 0x28/0x30 (+RPL3 = 0x2B/0x33). The TSS region starts after them;
   every TSS index is derived from GDT_TSS_OFF, so nothing else shifts. */
#define GDT_USER_CODE 5
#define GDT_USER_DATA 6
#define GDT_TSS_OFF   7

#define GDT_32CODE_Q  0x00CF9A000000FFFFULL
#define GDT_DATA_Q    0x00CF92000000FFFFULL
#define GDT_64CODE_Q  0x00AF9A000000FFFFULL
#define GDT_64DATA_Q  0x00AF92000000FFFFULL
/* DPL=3: access 0xFA (P|DPL3|S|code|read) / 0xF2 (P|DPL3|S|data|write). */
#define GDT_UCODE_Q   0x00AFFA000000FFFFULL
#define GDT_UDATA_Q   0x00AFF2000000FFFFULL

static struct percpu percpu[PERCPU_MAX];
static volatile u32 ap_ready = 0;

/* C-side GDT: 5 flat descriptors + 2 ring-3 descriptors + TSS pair per core. */
static u64 gdt_tab[GDT_TSS_OFF + PERCPU_MAX * 2];

#pragma pack(push, 1)
static struct {
    u16 limit;
    u64 base;
} gdtr;
#pragma pack(pop)

static void udelay(u32 us)
{
    u64 t0 = rdtsc64();
    u64 per_us = lapic_timer_tsc_per_us();
    u64 ticks;

    if (per_us == 0) {
        per_us = 2000;              /* pre-calibration guess: ~2 GHz */
    }
    ticks = (u64) us * per_us;
    while (rdtsc64() - t0 < ticks) {
        /* spin */
    }
}

/* Shared busy-wait used by bring-up and scheduler probes. */
void udelay_us(u32 us)
{
    udelay(us);
}

/* Wait until a per-core counter reaches `want`, or `us` microseconds pass.
   Returns 1 on success. Polling in 100 us steps keeps one time base (the TSC)
   for every wait in the kernel. */
static int wait_ge(volatile u32 *p, u32 want, u32 us)
{
    u32 step;

    for (step = 0; step <= us / 100; step++) {
        if (*p >= want) {
            return 1;
        }
        udelay(100);
    }
    return (*p >= want) ? 1 : 0;
}

struct percpu *this_cpu(void)
{
    return (struct percpu *)(u64)msr_read(MSR_GS_BASE);
}

/* Build a 64-bit TSS descriptor (two 8-byte entries) at GDT index `idx`. */
static void gdt_set_tss(u32 idx, u64 base, u32 limit)
{
    u64 lo = 0, hi = 0;
    lo |= (u64)(limit & 0xFFFF);
    lo |= (u64)((base & 0xFFFFFF) << 16);
    lo |= (u64)0x89ULL << 40;              /* P=1 S=0(system) type=0x9 avail 64 TSS */
    lo |= (u64)((limit >> 16) & 0xF) << 48;
    lo |= (u64)((base >> 24) & 0xFF) << 56;
    hi |= (base >> 32);
    gdt_tab[idx]     = lo;
    gdt_tab[idx + 1] = hi;
}

u16 tss_selector(u32 id)
{
    return (u16)((GDT_TSS_OFF + id * 2) * 8);
}

/* Ring-3 selectors without RPL bits; callers OR in 3. */
u16 user_code_selector(void)
{
    return (u16)(GDT_USER_CODE * 8);
}

u16 user_data_selector(void)
{
    return (u16)(GDT_USER_DATA * 8);
}

/* Diagnostic accessors for the exception path. */
u64 smp_gdt_desc(u32 idx)
{
    return (idx < GDT_TSS_OFF + PERCPU_MAX * 2) ? gdt_tab[idx] : 0;
}

u32 smp_gdt_limit(void)
{
    return gdtr.limit;
}

u64 smp_gdt_base(void)
{
    return gdtr.base;
}

void gdt_reload(void)
{
    gdtr.limit = (u16)(sizeof(gdt_tab) - 1);
    gdtr.base  = (u64)gdt_tab;
    gdt_load(&gdtr);
}

static void gdt_build_flat(void)
{
    gdt_tab[GDT_NULL]   = 0;
    gdt_tab[GDT_32CODE]  = GDT_32CODE_Q;
    gdt_tab[GDT_DATA]   = GDT_DATA_Q;
    gdt_tab[GDT_64CODE] = GDT_64CODE_Q;
    gdt_tab[GDT_64DATA]  = GDT_64DATA_Q;
    gdt_tab[GDT_USER_CODE] = GDT_UCODE_Q;
    gdt_tab[GDT_USER_DATA] = GDT_UDATA_Q;
}

void ap_entry(void)
{
    u32 id = lapic_self_id();
    u64 rsp = read_rsp();
    struct percpu *pc = 0;

    lapic_init();   /* enable this AP's own LAPIC SVR / TPR */

    /* load the C-side GDT, then this AP's TSS */
    gdt_reload();

    if (id < PERCPU_MAX) {
        pc = &percpu[id];
        pc->apic_id = id;
        msr_write(MSR_GS_BASE, (u64)pc);
        gdt_set_tss(GDT_TSS_OFF + id * 2, (u64)&pc->tss,
                    (u32)sizeof(pc->tss) - 1);
        tss_load(tss_selector(id));
    }

    /* The AP starts from a reset IDTR (base 0) and does not inherit the BSP's
       IDTR: reload the shared IDT before enabling interrupts. The ISR stub
       saves/restores all registers and keeps the stack 16-byte aligned; the
       per-core TSS/IST1 fault stack and %gs percpu slot are set above. */
    idt_reload();

    /* Stack ownership self-check. The trampoline page is a single shared slot,
       so two APs handed the same stack would interleave their interrupt
       frames and die in the first IPI's iretq. Detect it here, before any
       interrupt can fire, and park this core only. */
    if (pc != 0) {
        u64 lo = pc->stack_base;
        u64 hi = pc->stack_base + pc->stack_size;
        if (rsp <= lo || rsp > hi) {
            pc->stack_bad = 1;
            pc->online = 0;
            kprintf("AP%u: stack %p not in [%p,%p) -- core parked\n",
                    id, (void *)rsp, (void *)lo, (void *)hi);
            for (;;) {
                cpu_halt();
            }
        }
    }

    /* Bind this core's bootstrap context as the "current task" so the context
       switcher has a valid prev when it first switches to a real task. The
       descriptor lives in a static per-CPU slot: no heap use on APs. */
    sched_bind_boot(id);

    /* Give this core its own periodic LAPIC timer, so it keeps ticking (and
       re-entering the run loop) without anyone sending it an IPI. */
    if (lapic_timer_hz() != 0) {
        lapic_timer_start(lapic_timer_hz());
    }

    if (pc != 0) {
        pc->online = 1;
    }
    ap_ready++;

    /* Idle with interrupts enabled: cpu_halt() parks with cli/hlt, which would
       leave interrupts masked on this AP. cpu_idle() does sti/hlt so a pending
       IPI wakes the core; after each wake run the local run queue. */
    for (;;) {
        sched_cpu_run(id);
        cpu_idle();
    }
}

/* APIC interrupt dispatch: fixed-vector IPIs land here, not in the exception
   halt path. Per-CPU accounting, then EOI. `frame` is the register frame base
   built by the shared ISR stub (RIP at +136). */
/* The 0x80/0x81 IPI vectors are serviced in asm64.asm (isr_ipi_resched /
   isr_ipi_tlb) without entering C. Those stubs address struct percpu fields
   by fixed %gs offsets, so the layout below is a hard contract: break it and
   the IPI path writes into the wrong fields. */
#define PC_OFF(f) ((u32)(u64)&(((struct percpu *)0)->f))
typedef char percpu_off_ipi_count [(PC_OFF(ipi_count)      == 12) ? 1 : -1];
typedef char percpu_off_tlb_count [(PC_OFF(tlb_shootdowns) == 16) ? 1 : -1];
typedef char percpu_off_need_rs   [(PC_OFF(need_resched)   == 20) ? 1 : -1];
typedef char percpu_off_shoot_n   [(PC_OFF(shoot_n)        == 24) ? 1 : -1];
typedef char percpu_off_shoot_l   [(PC_OFF(shoot_list)     == 32) ? 1 : -1];
typedef char percpu_off_ticks     [(PC_OFF(ticks)          == 104) ? 1 : -1];

/* Send a reschedule IPI to every online AP except the BSP self. */
void smp_broadcast_resched(void)
{
    u32 self = lapic_self_id();
    u32 i;

    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 id = acpi_cpu_apic_id(i);
        if (id == self || id == 0xFF) {
            continue;
        }
        lapic_send_ipi(id, LAPIC_VEC_RESCHED, LAPIC_IPI_FIXED);
    }
}

/* Send a 0x81 TLB shootdown IPI to one APIC id, carrying the target vaddr in
   that core's pending shootdown slot. The remote handler invalidates the page
   and counts it. Primitive for later per-process address-space isolation. */
void smp_shootdown_ipi(u32 apic_id, u64 vaddr)
{
    if (apic_id < PERCPU_MAX) {
        percpu[apic_id].shoot_n    = 1;
        percpu[apic_id].shoot_list[0] = vaddr;
        percpu[apic_id].shootdown_vaddr = vaddr;
    }
    lapic_send_ipi(apic_id, LAPIC_VEC_TLB, LAPIC_IPI_FIXED);
}

u32 smp_self_id(void)
{
    return lapic_self_id();
}

u32 smp_cpu_online(u32 apic_id)
{
    if (apic_id < PERCPU_MAX) {
        return percpu[apic_id].online;
    }
    return 0;
}

void smp_send_resched(u32 apic_id)
{
    if (apic_id >= PERCPU_MAX || apic_id == lapic_self_id()) {
        return;
    }
    if (!percpu[apic_id].online) {
        return;
    }
    lapic_send_ipi(apic_id, LAPIC_VEC_RESCHED, LAPIC_IPI_FIXED);
}

/* Batch shootdown: one IPI invalidates up to SHTD_BATCH_MAX pages on the
   target core. The publisher writes the list before raising the IPI (x86
   stores are ordered w.r.t. the APIC write on the same core). */
int smp_shootdown_batch(u32 apic_id, const u64 *vaddrs, u32 n)
{
    struct percpu *pc;
    u32 i;

    if (vaddrs == 0 || n == 0) {
        return -1;
    }
    if (n > SHTD_BATCH_MAX) {
        n = SHTD_BATCH_MAX;
    }
    if (apic_id >= PERCPU_MAX || !percpu[apic_id].online) {
        return -1;
    }
    pc = &percpu[apic_id];
    for (i = 0; i < n; i++) {
        pc->shoot_list[i] = vaddrs[i];
    }
    pc->shoot_n = n;
    lapic_send_ipi(apic_id, LAPIC_VEC_TLB, LAPIC_IPI_FIXED);
    return 0;
}

u32 smp_shootdown_all(const u64 *vaddrs, u32 n)
{
    u32 i, sent = 0;
    u32 self = lapic_self_id();
    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 id = acpi_cpu_apic_id(i);
        if (id == 0xFF || id == self) {
            continue;
        }
        if (smp_shootdown_batch(id, vaddrs, n) == 0) {
            sent++;
        }
    }
    return sent;
}

u32 smp_ipi_count(u32 apic_id)
{
    return (apic_id < PERCPU_MAX) ? percpu[apic_id].ipi_count : 0;
}

u32 smp_tlb_batches(u32 apic_id)
{
    return (apic_id < PERCPU_MAX) ? percpu[apic_id].tlb_shootdowns : 0;
}

u32 smp_need_resched(u32 apic_id)
{
    return (apic_id < PERCPU_MAX) ? percpu[apic_id].need_resched : 0;
}

u64 smp_ticks(u32 apic_id)
{
    return (apic_id < PERCPU_MAX) ? percpu[apic_id].ticks : 0;
}

u32 smp_timer_hz(void)
{
    return lapic_timer_hz();
}

/* Post-mortem: raw qwords around the last suspicious IPI frame. */
void smp_dump_irq_frame(void)
{
    extern u64 irq_dbg_rsp, irq_dbg_q[10];
    extern u32 irq_dbg_bad;
    u32 k;

    if (irq_dbg_bad == 0) {
        return;
    }
    kprintf("IRQ frame check failed %u time(s), last rsp=%p\n",
            irq_dbg_bad, (void *)irq_dbg_rsp);
    kprintf("  words:");
    for (k = 0; k < 10; k++) {
        kprintf(" %p", (void *)irq_dbg_q[k]);
    }
    kprintf("\n");
}

void smp_init(void)
{
    u32 i, expect = 0;
    u32 self = lapic_self_id();
    u64 *stack_slot = (u64 *) (u64) (TRAMP_BASE + trampoline_len - 16);
    u64 *entry_slot = (u64 *) (u64) (TRAMP_BASE + trampoline_len - 8);
    volatile u32 *ack_slot = (volatile u32 *) (u64) (TRAMP_BASE + trampoline_len - 24);

    lapic_init();

    /* Calibrate the LAPIC timer against the PIT before any core starts
       ticking: the APs copy the resulting period when they come up. */
    {
        int ok = lapic_timer_calibrate();
        kprintf("LAPIC timer : %s rate=%u counts/ms\n",
                ok ? "calibrated" : "UNCALIBRATED (fallback clock)",
                (u32) lapic_timer_rate());
    }

    /* Start the BSP tick before the APs come up: each AP copies the period
       from lapic_timer_hz() when it initialises, so it must be live by then. */
    lapic_timer_start(SMP_TIMER_HZ);

    /* register BSP private slot and point %gs at it */
    if (self < PERCPU_MAX) {
        struct percpu *pc;
        percpu[self].apic_id = self;
        percpu[self].online  = 1;
        msr_write(MSR_GS_BASE, (u64)&percpu[self]);
        pc = this_cpu();
        kprintf("  bsp percpu=%p gs_apic=%u\n", (void *)pc, pc->apic_id);
    }

    /* C-side flat GDT + BSP TSS descriptor, then reload and load BSP TSS. */
    gdt_build_flat();
    if (self < PERCPU_MAX) {
        struct percpu *pc = &percpu[self];
        void *fault = kmalloc(FAULT_STACK);
        pc->tss.rsp0  = 0x200000;         /* BSP boot stack top */
        pc->tss.ist1  = (u64)fault + FAULT_STACK;
        gdt_set_tss(GDT_TSS_OFF + self * 2, (u64)&pc->tss,
                    (u32)sizeof(pc->tss) - 1);
    }
    gdt_reload();
    if (self < PERCPU_MAX) {
        tss_load(tss_selector(self));
    }

    kprintf("SMP: self=%u, present=%u, skipped=%u\n", self, acpi_cpu_count(),
            acpi_cpu_skipped());

    /* wipe the low-memory trampoline page, then drop our stub in */
    kmemset((void *) TRAMP_BASE, 0, 0x1000);
    kmemcpy((void *) TRAMP_BASE, trampoline_bin, trampoline_len);

    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 id = acpi_cpu_apic_id(i);
        void *stk, *fault;
        u32 attempt, started = 0;

        if (id == self || id == 0xFF || id >= PERCPU_MAX) {
            continue;
        }

        /* Per-AP kernel stack + IST1 fault stack, published in the AP's percpu
           slot before it can possibly run kernel C code. */
        stk   = kmalloc(STACK_SIZE);
        fault = kmalloc(FAULT_STACK);
        if (stk == 0 || fault == 0) {
            kprintf("  apic=%u: out of memory, skipped\n", id);
            continue;
        }
        percpu[id].apic_id    = id;
        percpu[id].online     = 0;
        percpu[id].stack_bad  = 0;
        percpu[id].stack_base = (u64) stk;
        percpu[id].stack_size = STACK_SIZE;
        percpu[id].tss.rsp0   = (u64) stk + STACK_SIZE;
        percpu[id].tss.ist1   = (u64) fault + FAULT_STACK;

        /* Hand-off through the one shared 4K trampoline page. The page only
           has a single set of slots, so it must not be rewritten until the AP
           has acknowledged that it copied both pointers into registers -- that
           ack is what keeps two APs from ending up on the same stack. */
        *ack_slot   = 0;
        *stack_slot = (u64) stk + STACK_SIZE;
        *entry_slot = (u64) ap_entry;

        kprintf("  wake apic=%u stk=%p entry=%p\n",
                id, (void *) *stack_slot, (void *) *entry_slot);

        /* INIT asserted level-triggered, held 10 ms, then deasserted. */
        lapic_send_ipi_raw(id, LAPIC_ICR_INIT_ASSERT);
        udelay(10000);
        lapic_send_ipi_raw(id, LAPIC_ICR_INIT_DEASSERT);

        /* One SIPI, then wait for the trampoline to consume the slots. A
           second SIPI issued "just in case" would restart an AP that already
           made it to long mode, so retries only happen when the ack is
           missing. */
        for (attempt = 0; attempt < AP_BOOT_TRIES; attempt++) {
            lapic_send_ipi_raw(id, LAPIC_ICR_SIPI(TRAMP_BASE / 0x1000));
            if (wait_ge(ack_slot, 1, AP_ACK_WAIT_US)) {
                started = 1;
                break;
            }
            kprintf("  apic=%u: no trampoline ack, SIPI retry %u\n",
                    id, attempt + 1);
        }
        if (!started) {
            kprintf("  apic=%u: never left real mode, core skipped\n", id);
            continue;
        }
        if (!wait_ge(&percpu[id].online, 1, AP_ONLINE_WAIT_US)) {
            kprintf("  apic=%u: acks but never reaches ap_entry, skipped\n", id);
            continue;
        }
        expect++;
    }

    kprintf("SMP: %u AP online (expected %u)\n", ap_ready, expect);

    /* ---- bring-up self test ------------------------------------------------
       Everything below proves the per-core path end to end on the hardware in
       the box: ICR -> LAPIC -> IDT -> asm stub -> EOI -> iretq. Every wait is
       bounded, and a core that stops answering is reported and dropped from
       the online set instead of hanging the boot. */
    {
        u32 i, k, online = 0, ipi_ok = 0, tlb_ok = 0, batch_ok = 0, stress_ok = 0;
        const u64 probe_vaddr = 0xdead0000ULL;
        const u64 batch[3] = { 0xdead0000ULL, 0xbeef0000ULL, 0x1000ULL };
        u32 ipi0[PERCPU_MAX], tlb0[PERCPU_MAX];

        udelay(1000);                       /* let the APs settle into idle */

        /* 1) 0x80 reschedule IPI, one per core */
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            online++;
            ipi0[id] = percpu[id].ipi_count;
            smp_send_resched(id);
        }
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            if (wait_ge(&percpu[id].ipi_count, ipi0[id] + 1, PROBE_WAIT_US)) {
                ipi_ok++;
            } else {
                kprintf("  apic=%u: 0x80 never serviced\n", id);
            }
        }

        /* 2) 0x81 single-page shootdown, one per core */
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            tlb0[id] = percpu[id].tlb_shootdowns;
            smp_shootdown_ipi(id, probe_vaddr);
        }
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            if (wait_ge(&percpu[id].tlb_shootdowns, tlb0[id] + 1, PROBE_WAIT_US)) {
                tlb_ok++;
            } else {
                kprintf("  apic=%u: 0x81 never serviced\n", id);
            }
        }

        /* 3) 0x81 batch: one interrupt invalidates three pages */
        for (i = 0; i < PERCPU_MAX; i++) {
            tlb0[i] = percpu[i].tlb_shootdowns;
        }
        smp_shootdown_all(batch, 3);
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            if (wait_ge(&percpu[id].tlb_shootdowns, tlb0[id] + 1, PROBE_WAIT_US)) {
                batch_ok++;
            } else {
                kprintf("  apic=%u: batch shootdown never serviced\n", id);
            }
        }

        /* 4) stress: eight sequential reschedule round trips per core. IPIs of
           the same vector coalesce while one is in service, so the loop waits
           for each service before firing the next; what it really checks is
           that the return path survives repetition on every core. */
        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            u32 rt = 0;

            if (id == 0xFF || id == self || !percpu[id].online) {
                continue;
            }
            for (k = 0; k < 8; k++) {
                u32 want = percpu[id].ipi_count + 1;
                smp_send_resched(id);
                if (wait_ge(&percpu[id].ipi_count, want, PROBE_WAIT_US)) {
                    rt++;
                } else {
                    break;
                }
            }
            if (rt == 8) {
                stress_ok++;
            } else {
                kprintf("  apic=%u: stress round trips %u/8\n", id, rt);
            }
        }

        kprintf("SMP: self-test online=%u/%u ipi=%u tlb=%u batch=%u stress=%u\n",
                online, expect, ipi_ok, tlb_ok, batch_ok, stress_ok);
        if (online == expect && ipi_ok == expect && tlb_ok == expect &&
            batch_ok == expect && stress_ok == expect) {
            kprintf("SMP: self-test PASS\n");
        } else {
            kprintf("SMP: self-test FAILED\n");
        }
    }

    /* The BSP already ticks; the loop above started it before the APs came
       up so they could copy the period. Report the shared setting. */
    kprintf("Timer       : %u Hz periodic on every core\n", lapic_timer_hz());
}

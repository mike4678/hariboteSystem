/* pg.c : 32-bit paging base (Alpha 1.76)
 *
 * The kernel runs with a flat segment model, so the first page map is a
 * pure identity map: virtual == physical everywhere.  That keeps every
 * existing driver, the scheduler and the ring3 loader working unchanged
 * while giving us a real page table hierarchy to build on (per-task
 * address spaces, guard pages, COW later).
 *
 * Layout of the initial map:
 *   0x00000000 - 64 MB   : 4 KB pages, present/rw/user, cached
 *   64 MB      - ram_top : 4 MB pages (PSE), present/rw/user, cached
 *   ram_top    - 3 GB    : not present (nothing backs it)
 *   3 GB       - 4 GB    : 4 MB pages (PSE), present/rw, uncached (PWT|PCD)
 *
 * The 3 GB..4 GB window is the PCI hole: LFB, LAPIC, IOAPIC and any BAR
 * live there, and mapping it uncached from the start means a display mode
 * change that moves the LFB cannot fault.  RAM above ram_top is left
 * unmapped on purpose so a wild pointer outside physical memory now
 * raises #PF instead of silently touching nothing.
 *
 * Page tables are taken from the *highest* free block (see
 * memman_alloc_high_4k) because the low heap is only 636 KB and the UI
 * layer needs all of it; the 1.75 task queue bug was exactly this.
 */
#include "bootpack.h"

#define PG_4K_LIMIT	0x04000000u	/* 64 MB: 4 KB granularity below this */
#define PG_MMIO_BASE	0xC0000000u	/* PCI hole / MMIO window */

#define PG_A_P		0x001u
#define PG_A_RW		0x002u
#define PG_A_US		0x004u
#define PG_A_PWT	0x008u
#define PG_A_PCD	0x010u
#define PG_A_PS		0x080u

#define PG_A_KERN	(PG_A_P | PG_A_RW | PG_A_US)	/* user bit needed by ring3 */
#define PG_A_MMIO	(PG_A_P | PG_A_RW | PG_A_PWT | PG_A_PCD)

static struct MEMMAN *pg_man = 0;
static unsigned int pg_pd_phys = 0;
static unsigned int *pg_pd = 0;
static unsigned int pg_ram_top = 0;
static int pg_on = 0;

static unsigned int pg_n_4k = 0;	/* bytes mapped with 4 KB pages */
static unsigned int pg_n_4m = 0;	/* bytes mapped with 4 MB pages */
static unsigned int pg_n_pt = 0;	/* page tables allocated */
static unsigned int pg_faults = 0;

static void pg_zero(void *p, unsigned int n)
{
	unsigned char *q = (unsigned char *) p;
	while (n-- > 0) {
		*q++ = 0;
	}
	return;
}

/* diagnostic slots 80..87 live at 0xA140..0xA15C */
static void pg_slot(int i, unsigned int v)
{
	*(volatile unsigned int *) (0x00A000 + i * 4) = v;
	return;
}

static unsigned int *pg_pt_of(unsigned int pd_i, int make)
{
	unsigned int ptp;

	if ((pg_pd[pd_i] & PG_A_P) != 0) {
		if ((pg_pd[pd_i] & PG_A_PS) != 0) {
			return 0;	/* a 4 MB page already owns this range */
		}
		return (unsigned int *) (pg_pd[pd_i] & 0xfffff000);
	}
	if (make == 0) {
		return 0;
	}
	ptp = memman_alloc_high_4k(pg_man, 0x1000);
	if (ptp == 0) {
		return 0;
	}
	pg_zero((void *) ptp, 0x1000);
	pg_pd[pd_i] = (ptp & 0xfffff000) | PG_A_KERN;
	pg_n_pt++;
	return (unsigned int *) ptp;
}

/* identity map [va, va+size) with 4 KB pages */
static int pg_map_4k(unsigned int va, unsigned int size)
{
	unsigned int a, v, pd_i, pt_i;
	unsigned int *pt;

	for (a = 0; a < size; a += 0x1000) {
		v = va + a;
		pd_i = v >> 22;
		pt_i = (v >> 12) & 0x3ff;
		pt = pg_pt_of(pd_i, 1);
		if (pt == 0) {
			return -1;
		}
		pt[pt_i] = (v & 0xfffff000) | PG_A_KERN;
		pg_n_4k += 0x1000;
	}
	return 0;
}

/* identity map [va, va+size) with 4 MB pages (PSE) */
static int pg_map_4m(unsigned int va, unsigned int size, unsigned int attr)
{
	unsigned int a;

	for (a = 0; a < size; a += 0x400000) {
		pg_pd[(va + a) >> 22] = ((va + a) & 0xffc00000) | attr | PG_A_PS;
		pg_n_4m += 0x400000;
	}
	return 0;
}

/* build the page directory; does not enable paging yet */
int pg_init(struct MEMMAN *man, struct BOOTINFO *binfo, unsigned int ram_top)
{
	unsigned int top4k, top4m;

	if (pg_pd != 0) {
		return 1;		/* already built */
	}
	if (man == 0 || ram_top < 0x00100000) {
		return -1;
	}
	pg_man = man;
	pg_ram_top = ram_top;

	pg_pd_phys = memman_alloc_high_4k(man, 0x1000);
	if (pg_pd_phys == 0) {
		return -2;
	}
	pg_pd = (unsigned int *) pg_pd_phys;
	pg_zero(pg_pd, 0x1000);

	/* low 64 MB: 4 KB pages so guard pages and per-task maps can come later */
	top4k = ram_top;
	if (top4k > PG_4K_LIMIT) {
		top4k = PG_4K_LIMIT;
	}
	top4k = (top4k + 0xfff) & 0xfffff000;
	if (pg_map_4k(0, top4k) != 0) {
		return -3;
	}
	pg_n_4k = top4k;

	/* the rest of RAM: 4 MB pages, cached */
	top4m = ram_top;
	if (top4m > PG_MMIO_BASE) {
		top4m = PG_MMIO_BASE;
	}
	top4m = (top4m + 0x3fffff) & 0xffc00000;
	if (top4m > top4k) {
		pg_map_4m(top4k, top4m - top4k, PG_A_KERN);
	}

	/* PCI hole / MMIO: LFB, LAPIC, IOAPIC.  Uncached. */
	pg_map_4m(PG_MMIO_BASE, (0u - PG_MMIO_BASE), PG_A_MMIO);

	/* if the current display buffer fell into the hole above the RAM map we
	 * already covered it; this covers the odd case of a LFB placed between
	 * ram_top and 3 GB (some BIOSes do), where nothing else is mapped */
	if (binfo != 0 && binfo->vram != 0) {
		unsigned int v = (unsigned int) binfo->vram;
		unsigned int sz = (unsigned int) binfo->scrnx * (unsigned int) binfo->scrny * 4;
		if (v >= top4k && v < PG_MMIO_BASE) {
			unsigned int base = v & 0xffc00000;
			unsigned int end = (v + sz + 0x3fffff) & 0xffc00000;
			pg_map_4m(base, end - base, PG_A_MMIO);
		}
	}

	dbg_str("PG: dir=");
	dbg_hex(pg_pd_phys);
	dbg_str(" pt=");
	dbg_dec((int) pg_n_pt);
	dbg_str(" 4k=");
	dbg_dec((int) (pg_n_4k >> 20));
	dbg_str("M 4m=");
	dbg_dec((int) (pg_n_4m >> 20));
	dbg_str("M ram_top=");
	dbg_hex(ram_top);
	dbg_str("\r\n");

	pg_slot(80, 0);			/* 1 once paging is really on */
	pg_slot(81, pg_pd_phys);
	pg_slot(82, pg_n_4k);
	pg_slot(83, pg_n_4m);
	pg_slot(84, pg_n_pt);
	pg_slot(87, 0);			/* #PF count */
	return 0;
}

/* switch this cpu to the identity map */
int pg_enable(void)
{
	unsigned int pd_before;

	if (pg_pd_phys == 0) {
		return -1;
	}
	if (pg_on != 0) {
		return 0;
	}
	io_cli();
	pd_before = load_cr3();
	asm_paging_on(pg_pd_phys);
	pg_on = ((load_cr0() & 0x80000000u) != 0) ? 1 : 0;
	/* every TSS carries a CR3 that a hardware task switch will load */
	if (pg_on != 0) {
		task_set_cr3_all(pg_pd_phys);
		smp_tss_set_cr3_all(pg_pd_phys);
	}
	io_sti();
	if (pg_on == 0) {
		store_cr3(pd_before);
		return -2;
	}
	return 0;
}

int pg_is_on(void)
{
	return pg_on;
}

unsigned int pg_kernel_cr3(void)
{
	return pg_pd_phys;
}

/* walk the tables: returns pa for va, or 0 when the page is not present */
unsigned int pg_probe(unsigned int va)
{
	unsigned int pde, pte;

	if (pg_pd == 0) {
		return 0;
	}
	pde = pg_pd[va >> 22];
	if ((pde & PG_A_P) == 0) {
		return 0;
	}
	if ((pde & PG_A_PS) != 0) {
		return (pde & 0xffc00000) | (va & 0x003fffff);
	}
	pte = ((unsigned int *) (pde & 0xfffff000))[(va >> 12) & 0x3ff];
	if ((pte & PG_A_P) == 0) {
		return 0;
	}
	return (pte & 0xfffff000) | (va & 0xfff);
}

/* map one 4 KB page of user memory at va (used by the coming ring3 model) */
int pg_map_user(unsigned int va, unsigned int pa, unsigned int attr)
{
	unsigned int *pt;

	pt = pg_pt_of(va >> 22, 1);
	if (pt == 0) {
		return -1;
	}
	pt[(va >> 12) & 0x3ff] = (pa & 0xfffff000) | PG_A_P | PG_A_RW | PG_A_US | (attr & 0xfff);
	return 0;
}

/* drop a 4 KB page out of the map (guard page); returns old entry */
unsigned int pg_unmap_4k(unsigned int va)
{
	unsigned int *pt, old;

	pt = pg_pt_of(va >> 22, 0);
	if (pt == 0) {
		return 0;
	}
	old = pt[(va >> 12) & 0x3ff];
	pt[(va >> 12) & 0x3ff] = 0;
	smp_invlpg(va);
	return old;
}

/* put a saved entry back (see pg_unmap_4k) */
void pg_restore_4k(unsigned int va, unsigned int ent)
{
	unsigned int *pt;

	pt = pg_pt_of(va >> 22, 0);
	if (pt == 0) {
		return;
	}
	pt[(va >> 12) & 0x3ff] = ent;
	smp_invlpg(va);
	return;
}

/* called from the #PF path; keeps the last fault visible after a task kill */
void pg_fault(unsigned int cr2, unsigned int err)
{
	pg_faults++;
	pg_slot(85, cr2);
	pg_slot(86, err);
	pg_slot(87, pg_faults);
	return;
}

unsigned int pg_fault_count(void)
{
	return pg_faults;
}

/* start-up report: proves the walker agrees with what we think we mapped */
void pg_selftest(void)
{
	unsigned int a, b, c;

	a = pg_probe(0x00000000);
	b = pg_probe(0x00280000);		/* kernel image */
	c = pg_probe((unsigned int) pg_pd_phys);
	dbg_str("PG: on=");
	dbg_dec(pg_on);
	dbg_str(" cr3=");
	dbg_hex(load_cr3());
	dbg_str(" cr0=");
	dbg_hex(load_cr0());
	dbg_str("\r\n");
	dbg_str("PG: probe 0=");
	dbg_hex(a);
	dbg_str(" kern=");
	dbg_hex(b);
	dbg_str(" pdir=");
	dbg_hex(c);
	dbg_str(" lapic=");
	dbg_hex(pg_probe(0xFEE00000));
	dbg_str(" heap4m=");
	dbg_hex(pg_probe(0x08000000));
	dbg_str("\r\n");
	pg_slot(80, (pg_on != 0) ? 1 : 0);
	pg_slot(81, pg_pd_phys);
	return;
}
/* ================= per-task address spaces (Alpha 1.77) =================
 *
 * Every hardware TASK already has its own CR3 slot inside its TSS
 * (offset 0x1C) and a far jmp task switch loads it, so "one page directory
 * per task" needs no new switching code at all - it is enough to write a
 * different directory into tss.cr3.
 *
 * A private directory starts as a *copy of the kernel directory*, so all
 * kernel code/stack/heap/MMIO keeps working unchanged.  The one range a
 * private directory deliberately leaves empty is the user window
 * 0x20000000..0x203FFFFF (above RAM, below the PCI hole, nothing else maps
 * there), where each task builds its own 4 KB mappings to physical pages of
 * its choosing.  Two tasks can therefore use the same virtual address and
 * reach two different physical pages, which is exactly the isolation the
 * coming ring3 task model needs.
 */
#define PG_WIN_VA	0x20000000u	/* per-task user window (512 MB) */
#define PG_AS_MAX	32

static unsigned int pg_as_tab[PG_AS_MAX];
static int pg_as_n = 0;
static unsigned int pg_as_sw = 0;	/* times we loaded a private directory */
static unsigned int pg_as_mf = 0;	/* private page table alloc failures */

static unsigned int *pg_as_pt(unsigned int pd, unsigned int va, int make)
{
	unsigned int *dir = (unsigned int *) pd;
	unsigned int i = va >> 22, ptp;

	if ((dir[i] & PG_A_P) != 0) {
		if ((dir[i] & PG_A_PS) != 0) {
			return 0;	/* a 4 MB page owns this range */
		}
		return (unsigned int *) (dir[i] & 0xfffff000);
	}
	if (make == 0) {
		return 0;
	}
	ptp = memman_alloc_high_4k(pg_man, 0x1000);
	if (ptp == 0) {
		pg_as_mf++;
		return 0;
	}
	pg_zero((void *) ptp, 0x1000);
	dir[i] = (ptp & 0xfffff000) | PG_A_KERN;
	pg_n_pt++;
	return (unsigned int *) ptp;
}

/* create a private directory: copy of the kernel one, user window empty */
unsigned int pg_as_new(void)
{
	unsigned int pd, i;
	unsigned int *q;

	if (pg_man == 0 || pg_pd == 0) {
		return 0;
	}
	if (pg_as_n >= PG_AS_MAX) {
		return 0;
	}
	pd = memman_alloc_high_4k(pg_man, 0x1000);
	if (pd == 0) {
		return 0;
	}
	q = (unsigned int *) pd;
	for (i = 0; i < 1024; i++) {
		q[i] = pg_pd[i];
	}
	q[PG_WIN_VA >> 22] = 0;		/* this task owns the window alone */
	pg_as_tab[pg_as_n++] = pd;
	pg_slot(88, (unsigned int) pg_as_n);
	return pd;
}

/* map one 4 KB page of "user" memory into a private directory */
int pg_as_map4k(unsigned int pd, unsigned int va, unsigned int pa)
{
	unsigned int *pt;

	if (pd == 0 || (va >> 22) != (PG_WIN_VA >> 22)) {
		return -1;		/* only the window may be remapped */
	}
	pt = pg_as_pt(pd, va, 1);
	if (pt == 0) {
		return -2;
	}
	pt[(va >> 12) & 0x3ff] = (pa & 0xfffff000) | PG_A_KERN;
	return 0;
}

int pg_as_unmap4k(unsigned int pd, unsigned int va)
{
	unsigned int *pt;

	pt = pg_as_pt(pd, va, 0);
	if (pt == 0) {
		return -1;
	}
	pt[(va >> 12) & 0x3ff] = 0;
	return 0;
}

/* walk a *given* directory (used by tests and by the task manager) */
unsigned int pg_as_probe(unsigned int pd, unsigned int va)
{
	unsigned int *dir = (unsigned int *) pd;
	unsigned int pde, pte;

	if (pd == 0) {
		return 0;
	}
	pde = dir[va >> 22];
	if ((pde & PG_A_P) == 0) {
		return 0;
	}
	if ((pde & PG_A_PS) != 0) {
		return (pde & 0xffc00000) | (va & 0x003fffff);
	}
	pte = ((unsigned int *) (pde & 0xfffff000))[(va >> 12) & 0x3ff];
	if ((pte & PG_A_P) == 0) {
		return 0;
	}
	return (pte & 0xfffff000) | (va & 0xfff);
}

/* give the directory back (page tables of the window included) */
void pg_as_free(unsigned int pd)
{
	unsigned int *dir, ptp;
	int i, k;

	if (pd == 0 || pd == pg_pd_phys) {
		return;
	}
	dir = (unsigned int *) pd;
	ptp = dir[PG_WIN_VA >> 22];
	if ((ptp & PG_A_P) != 0 && (ptp & PG_A_PS) == 0) {
		memman_free_4k(pg_man, ptp & 0xfffff000, 0x1000);
		dir[PG_WIN_VA >> 22] = 0;
	}
	for (i = 0; i < pg_as_n; i++) {
		if (pg_as_tab[i] == pd) {
			for (k = i; k < pg_as_n - 1; k++) {
				pg_as_tab[k] = pg_as_tab[k + 1];
			}
			pg_as_n--;
			break;
		}
	}
	memman_free_4k(pg_man, pd, 0x1000);
	pg_slot(88, (unsigned int) pg_as_n);
	return;
}

unsigned int pg_as_count(void)
{
	return (unsigned int) pg_as_n;
}

unsigned int pg_as_switches(void)
{
	return pg_as_sw;
}

/* load a private directory on this cpu (task switches do this by TSS) */
void pg_as_use(unsigned int pd)
{
	if (pd == 0) {
		return;
	}
	store_cr3(pd);
	pg_as_sw++;
	return;
}

/* boot-time proof: same virtual address, two directories, two physical pages */
void pg_as_selftest(void)
{
	unsigned int pa1, pa2, pdA, pdB, save;
	unsigned int a1, b1, k0, prA, prB, iso;

	if (pg_on == 0 || pg_man == 0) {
		dbg_str("PGAS: skip (paging off)\r\n");
		return;
	}
	pa1 = memman_alloc_high_4k(pg_man, 0x1000);
	pa2 = memman_alloc_high_4k(pg_man, 0x1000);
	if (pa1 == 0 || pa2 == 0) {
		dbg_str("PGAS: no memory\r\n");
		return;
	}
	pg_zero((void *) pa1, 0x1000);
	pg_zero((void *) pa2, 0x1000);
	pdA = pg_as_new();
	pdB = pg_as_new();
	if (pdA == 0 || pdB == 0) {
		dbg_str("PGAS: no directory\r\n");
		goto out;
	}
	if (pg_as_map4k(pdA, PG_WIN_VA, pa1) != 0 || pg_as_map4k(pdB, PG_WIN_VA, pa2) != 0) {
		dbg_str("PGAS: map failed\r\n");
		goto out;
	}

	io_cli();
	save = load_cr3();
	pg_as_use(pdA);
	*(volatile unsigned int *) PG_WIN_VA = 0xA5A55A5Au;
	a1 = *(volatile unsigned int *) PG_WIN_VA;
	pg_as_use(pdB);
	b1 = *(volatile unsigned int *) PG_WIN_VA;
	*(volatile unsigned int *) PG_WIN_VA = 0x5A5AA5A5u;
	b1 = *(volatile unsigned int *) PG_WIN_VA;
	store_cr3(save);
	io_sti();

	k0 = pg_probe(PG_WIN_VA);		/* kernel map: window not present */
	prA = pg_as_probe(pdA, PG_WIN_VA);
	prB = pg_as_probe(pdB, PG_WIN_VA);
	iso = (a1 == 0xA5A55A5Au && b1 == 0x5A5AA5A5u && k0 == 0 &&
	       (prA & 0xfffff000) == (pa1 & 0xfffff000) &&
	       (prB & 0xfffff000) == (pa2 & 0xfffff000) &&
	       *(volatile unsigned int *) pa1 == 0xA5A55A5Au &&
	       *(volatile unsigned int *) pa2 == 0x5A5AA5A5u) ? 1u : 0u;

	dbg_str("PGAS: pdA=");
	dbg_hex(pdA);
	dbg_str(" pdB=");
	dbg_hex(pdB);
	dbg_str(" va=");
	dbg_hex(PG_WIN_VA);
	dbg_str("\r\n");
	dbg_str("PGAS: a=");
	dbg_hex(a1);
	dbg_str(" b=");
	dbg_hex(b1);
	dbg_str(" pa1=");
	dbg_hex(*(volatile unsigned int *) pa1);
	dbg_str(" pa2=");
	dbg_hex(*(volatile unsigned int *) pa2);
	dbg_str("\r\n");
	dbg_str("PGAS: kernel=");
	dbg_hex(k0);
	dbg_str(" probeA=");
	dbg_hex(prA);
	dbg_str(" probeB=");
	dbg_hex(prB);
	dbg_str(" iso=");
	dbg_dec((int) iso);
	dbg_str("\r\n");

	pg_slot(89, iso);
	pg_slot(90, PG_WIN_VA);
	pg_slot(91, a1);
	pg_slot(92, b1);
	pg_slot(93, pg_as_sw);
	pg_slot(94, pg_as_mf);
	pg_slot(95, pg_faults);

out:
	if (pdA != 0) {
		pg_as_free(pdA);
	}
	if (pdB != 0) {
		pg_as_free(pdB);
	}
	memman_free_4k(pg_man, pa1, 0x1000);
	memman_free_4k(pg_man, pa2, 0x1000);
	return;
}

#include "paging.h"
#include "mm.h"
#include "kstring.h"
#include "asm64.h"
#include "smp.h"
#include "lapic.h"
#include "console.h"

/* ============================================================
 *  4-level page tables on top of the boot baseline
 *
 *  Baseline (boot/head.asm): PML4@0x1000 -> PDPT@0x2000, four 1 GiB
 *  identity entries covering 0-4 GiB. That is enough to run, but a 1 GiB
 *  page cannot be protected, shared or freed per process, and an unmapped
 *  page is not possible at all. Everything below turns those entries into
 *  real page-table trees on demand and adds an isolated user address space.
 *
 *  Physical frames come from mm_alloc_frame() and are reached through the
 *  identity map, so PTE physical addresses can be used directly as pointers.
 * ============================================================ */

static u64 *g_kernel_pml4;                 /* CR3 at boot: 0x1000 */
static struct addrspace g_kernel_as;
static struct addrspace *g_as_cur[256];    /* per-core current space (by APIC id) */
static u32 g_as_seq;

/* live counters (diagnostics + boot self-test) */
static u32 st_tables;      /* page-table frames in use */
static u32 st_4k;          /* present 4 KiB mappings */
static u32 st_split1g;     /* 1 GiB pages split into 2 MiB entries */
static u32 st_split2m;     /* 2 MiB pages split into 4 KiB entries */
static u32 st_maps;
static u32 st_unmaps;
static u32 st_faults;      /* #PF recovered by the probe path */

/* Defined with the copy-on-write block below; used by the teardown walk. */
static void pg_release_frame(u64 pa);

static u64 *pg_table(u64 entry)
{
    return (u64 *)(uptr)(entry & PG_ADDR);
}

void pg_stats(u32 *tables, u32 *maps4k, u32 *splits1g, u32 *splits2m,
              u32 *maps, u32 *unmaps, u32 *faults)
{
    if (tables)   { *tables   = st_tables; }
    if (maps4k)   { *maps4k   = st_4k; }
    if (splits1g) { *splits1g = st_split1g; }
    if (splits2m) { *splits2m = st_split2m; }
    if (maps)     { *maps     = st_maps; }
    if (unmaps)   { *unmaps   = st_unmaps; }
    if (faults)   { *faults   = st_faults; }
}

u64 *pg_current_pml4(void)
{
    return (u64 *)(uptr)(read_cr3() & PG_ADDR);
}

u64 *pg_kernel_pml4(void)
{
    return g_kernel_pml4;
}

/* Flush one VA on this core and, when the kernel (shared) tables changed, on
 * every other online core as well. Remote invalidate is a batch IPI. */
static void pg_flush(u64 *pml4, u64 va)
{
    if (pml4 == pg_current_pml4()) {
        invlpg_page(va);
    }
    if (pml4 == g_kernel_pml4) {
        u64 v = va;
        smp_shootdown_all(&v, 1);
    }
}

static void pg_flush_all(void)
{
    write_cr3(read_cr3());
}

/* Allocate (or fetch) the next-level table behind *entry. */
static int pg_new_table(u64 *entry, u64 flags, u64 **out)
{
    void *f;

    if (*entry & PG_P) {
        if (*entry & PG_PS) {
            return -2;                       /* caller must split first */
        }
        *out = pg_table(*entry);
        return 0;
    }
    f = mm_alloc_frame();
    if (f == 0) {
        return -1;
    }
    kmemset(f, 0, MM_PAGE_SIZE);
    *entry = (u64)(uptr)f | (flags & (PG_W | PG_U | PG_PWT | PG_PCD)) | PG_P;
    st_tables++;
    *out = (u64 *)f;
    return 0;
}

/* Split a 1 GiB PDPT entry into a PD of 512 x 2 MiB entries. Identity stays
 * identity: every child maps the same physical range with the same flags. */
static int pg_split_1g(u64 *pdpte)
{
    u64 e = *pdpte, base, fl;
    u64 *pd;
    void *f;
    u32 i;

    if ((e & PG_P) == 0 || (e & PG_PS) == 0) {
        return 0;
    }
    f = mm_alloc_frame();
    if (f == 0) {
        return -1;
    }
    kmemset(f, 0, MM_PAGE_SIZE);
    pd = (u64 *)f;
    base = e & PG_ADDR;
    fl = (e & (PG_W | PG_U | PG_PWT | PG_PCD | PG_A | PG_D | PG_G)) | PG_P;
    if (e & PG_NX) {
        fl |= PG_NX;
    }
    for (i = 0; i < 512; i++) {
        /* PS is mandatory here: these are 2 MiB pages, not pointers to a PT.
           Without it the CPU treats base+i*2M as a page table and the next
           instruction fetch triple-faults. */
        pd[i] = (base + ((u64)i << 21)) | fl | PG_PS;
    }
    *pdpte = (u64)(uptr)pd | fl;
    st_split1g++;
    st_tables++;
    return 1;
}

/* Split a 2 MiB PD entry into a PT of 512 x 4 KiB entries. */
static int pg_split_2m(u64 *pde)
{
    u64 e = *pde, base, fl;
    u64 *pt;
    void *f;
    u32 i;

    if ((e & PG_P) == 0 || (e & PG_PS) == 0) {
        return 0;
    }
    f = mm_alloc_frame();
    if (f == 0) {
        return -1;
    }
    kmemset(f, 0, MM_PAGE_SIZE);
    pt = (u64 *)f;
    base = e & PG_ADDR;
    fl = (e & (PG_W | PG_U | PG_PWT | PG_PCD | PG_A | PG_D | PG_G)) | PG_P;
    if (e & PG_NX) {
        fl |= PG_NX;
    }
    for (i = 0; i < 512; i++) {
        pt[i] = (base + ((u64)i << 12)) | fl;
    }
    *pde = (u64)(uptr)pt | fl;
    st_split2m++;
    st_tables++;
    return 1;
}

/* Walk down to the 4 KiB PTE covering va, creating tables and splitting huge
 * pages as needed. Returns 0 with *pt_out/*idx_out set, or a negative error. */
static int pg_ensure_leaf(u64 *pml4, u64 va, u64 tabflags,
                          u64 **pt_out, u32 *idx_out)
{
    u32 i4 = (u32)((va >> 39) & 511);
    u32 i3 = (u32)((va >> 30) & 511);
    u32 i2 = (u32)((va >> 21) & 511);
    u32 i1 = (u32)((va >> 12) & 511);
    u64 *pdpt, *pd, *pt;

    if (pg_new_table(&pml4[i4], tabflags, &pdpt) != 0) {
        return -1;
    }
    if (pdpt[i3] & PG_PS) {
        if (pg_split_1g(&pdpt[i3]) < 0) {
            return -2;
        }
        pg_flush_all();
    }
    if (pg_new_table(&pdpt[i3], tabflags, &pd) != 0) {
        return -3;
    }
    if (pd[i2] & PG_PS) {
        if (pg_split_2m(&pd[i2]) < 0) {
            return -4;
        }
        pg_flush_all();
    }
    if (pg_new_table(&pd[i2], tabflags, &pt) != 0) {
        return -5;
    }
    *pt_out  = pt;
    *idx_out = i1;
    return 0;
}

int pg_map(u64 *pml4, u64 va, u64 pa, u64 flags)
{
    u64 tabflags, *pt;
    u32 idx;
    int rc;

    if (pml4 == 0 || (va & 0xFFF) != 0 || (pa & 0xFFF) != 0) {
        return -1;
    }
    tabflags = PG_W | ((flags & PG_U) ? PG_U : 0);
    rc = pg_ensure_leaf(pml4, va, tabflags, &pt, &idx);
    if (rc != 0) {
        return rc;
    }
    if ((pt[idx] & PG_P) == 0) {
        st_4k++;
    }
    pt[idx] = (pa & PG_ADDR) | (flags & ~PG_PS) | PG_P;
    st_maps++;
    pg_flush(pml4, va);
    return 0;
}

int pg_unmap(u64 *pml4, u64 va, u64 *old_pa)
{
    u64 tabflags, *pt, e;
    u32 idx;
    int rc;

    if (pml4 == 0 || (va & 0xFFF) != 0) {
        return -1;
    }
    tabflags = PG_W | ((va >= VA_USER_BASE && va < VA_USER_LIMIT) ? PG_U : 0);
    rc = pg_ensure_leaf(pml4, va, tabflags, &pt, &idx);
    if (rc != 0) {
        return rc;
    }
    e = pt[idx];
    if ((e & PG_P) == 0) {
        return -1;
    }
    if (old_pa != 0) {
        *old_pa = e & PG_ADDR;
    }
    pt[idx] = 0;
    if (st_4k != 0) {
        st_4k--;
    }
    st_unmaps++;
    pg_flush(pml4, va);
    return 0;
}

int pg_protect(u64 *pml4, u64 va, u64 flags)
{
    u64 tabflags, *pt;
    u32 idx;
    int rc;

    if (pml4 == 0 || (va & 0xFFF) != 0) {
        return -1;
    }
    tabflags = PG_W | ((flags & PG_U) ? PG_U : 0);
    rc = pg_ensure_leaf(pml4, va, tabflags, &pt, &idx);
    if (rc != 0) {
        return rc;
    }
    if ((pt[idx] & PG_P) == 0) {
        return -1;
    }
    pt[idx] = (pt[idx] & PG_ADDR) | (flags & ~PG_PS) | PG_P;
    pg_flush(pml4, va);
    return 0;
}

u64 pg_translate(u64 *pml4, u64 va)
{
    u64 e;
    u64 *pdpt, *pd, *pt;

    if (pml4 == 0) {
        return 0;
    }
    e = pml4[(va >> 39) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    pdpt = pg_table(e);
    e = pdpt[(va >> 30) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    if (e & PG_PS) {
        return (e & PG_ADDR) | (va & 0x3FFFFFFFULL);
    }
    pd = pg_table(e);
    e = pd[(va >> 21) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    if (e & PG_PS) {
        return (e & PG_ADDR) | (va & 0x1FFFFFULL);
    }
    pt = pg_table(e);
    e = pt[(va >> 12) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    return (e & PG_ADDR) | (va & 0xFFFULL);
}

/* ---------------- address spaces ---------------- */
/* CR3 is per core, so "which space am I in" must be per core too. Keeping a
 * single global here silently pins user tasks to the BSP: a second core would
 * read the BSP's idea of the current space and skip or take the wrong CR3
 * switch. Indexed by the initial APIC id (CPUID.1.EBX[31:24]), which is valid
 * even before the LAPIC is mapped. */
#define AS_MAXCPU 256

static u32 as_cpu_slot(void)
{
    u32 id = lapic_self_id();

    return (id < AS_MAXCPU) ? id : 0;
}

struct addrspace *as_kernel(void)
{
    return &g_kernel_as;
}

struct addrspace *as_current(void)
{
    struct addrspace *as = g_as_cur[as_cpu_slot()];

    return (as != 0) ? as : &g_kernel_as;
}

struct addrspace *as_create(void)
{
    void *f;
    struct addrspace *as;
    u32 i, user_slot = (u32)((VA_USER_BASE >> 39) & 511);

    f = mm_alloc_frame();
    if (f == 0) {
        return 0;
    }
    kmemset(f, 0, MM_PAGE_SIZE);
    as = kmalloc(sizeof(struct addrspace));
    if (as == 0) {
        mm_free_frame((u64)(uptr)f);
        return 0;
    }
    kmemset(as, 0, sizeof(struct addrspace));
    as->pml4    = (u64 *)f;
    as->pml4_pa = (u64)(uptr)f;
    as->id      = ++g_as_seq;
    as->refs    = 1;              /* the owning task */

    /* Share the kernel half. Slot 1 belongs to user space and stays empty. */
    for (i = 0; i < 256; i++) {
        if (i == user_slot) {
            continue;
        }
        as->pml4[i] = g_kernel_pml4[i];
    }
    st_tables++;
    return as;
}

/* Free table frames and PG_OWNED leaf frames below one entry.
 * level: 3 = PDPT, 2 = PD, 1 = PT. Returns the number of present 4 KiB
 * leaves that went away. */
static u32 pg_free_subtree(u64 entry, u32 level)
{
    u64 *t;
    u32 i, n = 0;

    if ((entry & PG_P) == 0) {
        return 0;
    }
    if (entry & PG_PS) {
        if (entry & PG_OWNED) {
            pg_release_frame(entry & PG_ADDR);
        }
        return (level == 2) ? 1 : 0;
    }
    t = pg_table(entry);
    if (level > 1) {
        for (i = 0; i < 512; i++) {
            n += pg_free_subtree(t[i], level - 1);
        }
    } else {
        for (i = 0; i < 512; i++) {
            if (t[i] & PG_P) {
                if (t[i] & PG_OWNED) {
                    pg_release_frame(t[i] & PG_ADDR);
                }
                n++;
            }
        }
    }
    mm_free_frame((u64)(uptr)t);
    if (st_tables != 0) {
        st_tables--;
    }
    return n;
}

void as_destroy(struct addrspace *as)
{
    u32 slot;
    u32 gone;

    if (as == 0 || as == &g_kernel_as || as->pml4 == 0) {
        return;
    }
    /* Release, not force-free: another core may still have this space in CR3
       (a task migrated mid-life). The last reference does the real teardown. */
    if (as->refs > 1) {
        as->refs--;
        return;
    }
    as->refs = 0;
    /* Leave the space before its tables go away: freeing the PML4 that CR3 is
       still pointing at would fault on the next instruction fetch. */
    if (as_current() == as) {
        as_switch(&g_kernel_as);
    }
    slot = (u32)((VA_USER_BASE >> 39) & 511);
    gone = pg_free_subtree(as->pml4[slot], 3);
    if (gone < st_4k) {
        st_4k -= gone;
    } else {
        st_4k = 0;
    }
    mm_free_frame(as->pml4_pa);
    if (st_tables != 0) {
        st_tables--;
    }
    kfree(as);
}

int as_switch(struct addrspace *as)
{
    struct addrspace *old;
    u32 slot;

    if (as == 0 || as->pml4_pa == 0) {
        return -1;
    }
    slot = as_cpu_slot();
    old  = g_as_cur[slot];

    /* Same-space switches are the common case (task -> task inside the kernel),
       and reloading CR3 there would flush the TLB for nothing. */
    if (old == as) {
        if ((read_cr3() & PG_ADDR) != as->pml4_pa) {
            write_cr3(as->pml4_pa);
        }
        return 0;
    }
    /* Per-core use count: a space may not be torn down while another core is
       still running in it (the exit path drops its own reference first). */
    if (old != 0 && old != &g_kernel_as && old->refs > 1) {
        old->refs--;
    }
    if (as != &g_kernel_as) {
        as->refs++;
    }
    g_as_cur[slot] = as;
    if ((read_cr3() & PG_ADDR) != as->pml4_pa) {
        write_cr3(as->pml4_pa);
    }
    return 0;
}

/* Is [va, va+len) fully backed by present, user-accessible pages? Used by the
   syscall layer before touching a ring-3 pointer: a bad pointer must fail the
   call, never fault the kernel. Ranges crossing unmapped holes are rejected. */
int pg_user_range(u64 *pml4, u64 va, u64 len)
{
    u64 e;
    u64 *pdpt, *pd, *pt;
    u64 page;

    if (pml4 == 0 || len == 0) {
        return 0;
    }
    if (va + len < va) {
        return 0;                      /* wrap */
    }
    if (va < VA_USER_BASE || va + len > VA_USER_LIMIT) {
        return 0;                      /* not user space at all */
    }
    for (page = va & ~0xFFFULL; page <= ((va + len - 1) & ~0xFFFULL); page += 0x1000) {
        e = pml4[(page >> 39) & 511];
        if ((e & (PG_P | PG_U)) != (PG_P | PG_U)) {
            return 0;
        }
        pdpt = pg_table(e);
        e = pdpt[(page >> 30) & 511];
        if ((e & (PG_P | PG_U)) != (PG_P | PG_U)) {
            return 0;
        }
        if (e & PG_PS) {
            continue;                  /* 1 GiB user page covers the range */
        }
        pd = pg_table(e);
        e = pd[(page >> 21) & 511];
        if ((e & (PG_P | PG_U)) != (PG_P | PG_U)) {
            return 0;
        }
        if (e & PG_PS) {
            continue;                  /* 2 MiB user page */
        }
        pt = pg_table(e);
        e = pt[(page >> 12) & 511];
        if ((e & (PG_P | PG_U)) != (PG_P | PG_U)) {
            return 0;
        }
    }
    return 1;
}

static void as_note_map(struct addrspace *as, u64 va, u64 pages, u64 flags);

u64 as_map_alloc(struct addrspace *as, u64 va, u64 flags)
{
    void *f;

    if (as == 0) {
        return 0;
    }
    f = mm_alloc_frame();
    if (f == 0) {
        return 0;
    }
    kmemset(f, 0, MM_PAGE_SIZE);
    if (pg_map(as->pml4, va, (u64)(uptr)f, flags | PG_OWNED) != 0) {
        mm_free_frame((u64)(uptr)f);
        return 0;
    }
    as->maps++;
    as_note_map(as, va, 1, flags | PG_OWNED);
    return (u64)(uptr)f;
}

/* ---------------- user VA allocator + region bookkeeping ---------------- */

/* Bump allocator. Regions are page aligned and separated by one guard page, so
   an overrun in one region cannot silently reach the next. */
u64 as_va_alloc(struct addrspace *as, u64 size)
{
    u64 va;

    if (as == 0 || size == 0) {
        return 0;
    }
    if (as->va_next == 0) {
        as->va_next = VA_USER_BASE + 0x10000;     /* keep the null page hole */
    }
    size = (size + 0xFFF) & ~0xFFFULL;
    va = as->va_next;
    if (va + size + 0x1000 > VA_USER_LIMIT) {
        return 0;
    }
    as->va_next = va + size + 0x1000;
    return va;
}

void as_region_flags(struct addrspace *as, u64 va, u64 pages, u64 flags)
{
    u32 i;

    if (as == 0) {
        return;
    }
    for (i = 0; i < as->nregion; i++) {
        if (as->reg[i].va == va && as->reg[i].pages == pages) {
            as->reg[i].flags = flags;
        }
    }
}

/* Record a mapped range, merging with neighbours so the table stays small
   (a stack grown one fault at a time would otherwise eat 8 entries). */
static void as_note_map(struct addrspace *as, u64 va, u64 pages, u64 flags)
{
    u32 i;

    if (as == 0) {
        return;
    }
    for (i = 0; i < as->nregion; i++) {
        struct as_region *r = &as->reg[i];
        if (r->va == va && r->pages == pages) {
            r->flags = flags;
            return;
        }
        if (r->flags != flags) {
            continue;
        }
        if (r->va + r->pages * 4096 == va) {          /* extend upward */
            r->pages += pages;
            return;
        }
        if (va + pages * 4096 == r->va) {             /* extend downward */
            r->va = va;
            r->pages += pages;
            return;
        }
    }
    if (as->nregion >= AS_MAX_REGION) {
        return;                                       /* fork will skip it */
    }
    as->reg[as->nregion].va    = va;
    as->reg[as->nregion].pages = pages;
    as->reg[as->nregion].flags = flags;
    as->nregion++;
}

/* ---------------- copy-on-write bookkeeping ---------------- */

/* Refcount per physical frame, allocated on first use (paging init runs before
   the heap is guaranteed, a fork never does). 0 = not shared. */
static u16 *cow_ref;
static u64  cow_n;
static u32  cow_copies;

u32 pg_cow_copies(void)
{
    return cow_copies;
}

static int cow_table(void)
{
    if (cow_ref != 0) {
        return 0;
    }
    cow_n = mm_total_frames();
    if (cow_n == 0) {
        return -1;
    }
    cow_ref = (u16 *)kmalloc(cow_n * 2);
    if (cow_ref == 0) {
        return -1;
    }
    kmemset(cow_ref, 0, cow_n * 2);
    return 0;
}

/* One more mapping starts pointing at this frame: 0 -> 2 (the frame was
   private), otherwise increment. */
static int cow_share(u64 pa)
{
    u64 i = pa >> 12;

    if (cow_table() != 0 || i >= cow_n) {
        return -1;
    }
    if (cow_ref[i] == 0) {
        cow_ref[i] = 2;
    } else if (cow_ref[i] != 0xFFFF) {
        cow_ref[i]++;
    }
    return 0;
}

/* Drop one reference; free the frame only when nobody else maps it. */
static void pg_release_frame(u64 pa)
{
    u64 i = pa >> 12;

    if (cow_ref != 0 && i < cow_n && cow_ref[i] != 0) {
        if (cow_ref[i] > 1) {
            cow_ref[i]--;
            return;
        }
        cow_ref[i] = 0;
    }
    mm_free_frame(pa);
}

int pg_query(u64 *pml4, u64 va, u64 *flags)
{
    u64 *pdpt, *pd, *pt, e;

    if (pml4 == 0 || (va & 0xFFF) != 0) {
        return 0;
    }
    e = pml4[(va >> 39) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    if (e & PG_PS) {
        return 0;                         /* never a user 4K page */
    }
    pdpt = pg_table(e);
    e = pdpt[(va >> 30) & 511];
    if ((e & (PG_P | PG_PS)) != PG_P) {
        return 0;
    }
    pd = pg_table(e);
    e = pd[(va >> 21) & 511];
    if ((e & (PG_P | PG_PS)) != PG_P) {
        return 0;
    }
    pt = pg_table(e);
    e = pt[(va >> 12) & 511];
    if ((e & PG_P) == 0) {
        return 0;
    }
    if (flags != 0) {
        *flags = e & ~PG_ADDR;
    }
    return 1;
}

int pg_cow_break(u64 *pml4, u64 va)
{
    u64 fl = 0, pa, nf;

    if (!pg_query(pml4, va, &fl) || (fl & PG_COW) == 0) {
        return 0;
    }
    pa = pg_translate(pml4, va);
    if (pa == 0) {
        return 0;
    }
    nf = (u64)(uptr)mm_alloc_frame();
    if (nf == 0) {
        return -1;
    }
    kmemcpy((void *)(uptr)nf, (void *)(uptr)pa, MM_PAGE_SIZE);
    if (pg_map(pml4, va, nf, (fl & PG_U) | PG_W | PG_OWNED) != 0) {
        mm_free_frame(nf);
        return -1;
    }
    pg_release_frame(pa);
    cow_copies++;
    return 1;
}

/* fork(): share every present page copy-on-write instead of copying it. Both
   sides lose write permission and gain PG_COW; the first write on either side
   faults into pg_cow_break() above. */
struct addrspace *as_clone(struct addrspace *as)
{
    struct addrspace *c;
    u32 i, p;

    if (as == 0) {
        return 0;
    }
    c = as_create();
    if (c == 0) {
        return 0;
    }
    for (i = 0; i < as->nregion; i++) {
        struct as_region *r = &as->reg[i];
        for (p = 0; p < r->pages; p++) {
            u64 va = r->va + (u64)p * 4096;
            u64 pa = pg_translate(as->pml4, va);
            u64 fl = 0;

            if (pa == 0) {
                continue;                             /* hole stays a hole */
            }
            pg_query(as->pml4, va, &fl);
            fl &= (PG_U | PG_NX);
            if (cow_share(pa) != 0) {
                as_destroy(c);
                return 0;
            }
            if (pg_map(c->pml4, va, pa, fl | PG_OWNED | PG_COW) != 0) {
                pg_release_frame(pa);
                as_destroy(c);
                return 0;
            }
            /* Write-protect the parent's mapping too. */
            pg_protect(as->pml4, va, fl | PG_OWNED | PG_COW);
            c->maps++;
            as_note_map(c, va, 1, fl | PG_OWNED | PG_COW);
        }
    }
    c->va_next = as->va_next;
    return c;
}

/* ---------------- fault recovery probe ---------------- */
int pg_probe_write(u64 va, u64 val)
{
    u64 gs = msr_read(0xC0000101);
    struct percpu *pc;
    u64 fl;
    int rc;

    if (gs < 0x20000 || gs >= 0x40000000ULL) {
        return -2;                            /* %gs not set up yet */
    }
    pc = (struct percpu *)gs;
    if (pc->pf_guard != 0) {
        return -3;                            /* no nesting */
    }
    fl = read_eflags();
    cpu_cli();
    pc->pf_guard    = 1;
    pc->pf_expect_lo = va & ~0xFFFULL;
    pc->pf_expect_hi = (va & ~0xFFFULL) + 0xFFFULL;

    if (pg_try_begin(&pc->pf_jmp) == 0) {
        *(volatile u64 *)va = val;
        rc = 0;
    } else {
        rc = -1;                              /* resumed by the #PF handler */
    }

    pc->pf_guard = 0;
    if ((fl & 0x200) != 0) {
        cpu_sti();
    }
    return rc;
}

/* Called first thing from isr_handler for vector 14. Returns 0 when the fault
 * is not ours (normal dump path); never returns when it resumed a probe. */
int pg_fault_recover(u32 vector, u64 errcode)
{
    u64 gs = msr_read(0xC0000101);
    struct percpu *pc;
    u64 cr2;

    if (vector != 14 || gs < 0x20000 || gs >= 0x40000000ULL) {
        return 0;
    }
    pc = (struct percpu *)gs;
    if (pc->pf_guard == 0) {
        return 0;
    }
    cr2 = read_cr2();
    if (cr2 < pc->pf_expect_lo || cr2 > pc->pf_expect_hi) {
        return 0;                             /* not the page we guarded */
    }
    pc->pf_count++;
    st_faults++;
    pc->pf_last_cr2 = cr2;
    pc->pf_last_err = errcode;
    /* No kprintf/serial here on purpose: this path runs on the faulting stack
       with interrupts off, so it only records and unwinds. The probe reports. */
    pg_try_resume(&pc->pf_jmp);
    return 1;                                 /* unreachable */
}

/* ---------------- init ---------------- */
void pg_init(void)
{
    u32 o[4];

    g_kernel_pml4 = pg_current_pml4();
    kmemset(&g_kernel_as, 0, sizeof(g_kernel_as));
    g_kernel_as.pml4    = g_kernel_pml4;
    g_kernel_as.pml4_pa = (u64)(uptr)g_kernel_pml4;
    g_kernel_as.id      = 0;
    for (o[0] = 0; o[0] < AS_MAXCPU; o[0]++) {
        g_as_cur[o[0]] = &g_kernel_as;
    }

    /* NX is only usable once EFER.NXE is on; without it bit 63 in a PTE is a
       reserved bit and would fault instead of protecting. */
    cpu_cpuid_s(0x80000001u, 0, o);
    if ((o[3] & (1u << 20)) != 0) {
        u64 efer = msr_read(0xC0000080);
        if ((efer & (1ULL << 11)) == 0) {
            msr_write(0xC0000080, efer | (1ULL << 11));
        }
    }
}

/* ---------------- boot self-test ---------------- */
void pg_selftest(void)
{
    u64 *kp = g_kernel_pml4;
    u64 huge_va = 0x38000000ULL;      /* 896 MiB: inside PDPT[0]'s 1 GiB page */
    u64 frame = 0;
    u64 got = 0;
    u32 t0, m0, s0, s1, f0;
    int ok = 1;

    pg_stats(&t0, &m0, 0, 0, 0, 0, 0);
    kprintf("Paging          : 4K tables online  pml4=%p tables=%u maps4k=%u\n",
            (void *)kp, t0, m0);

    /* 1) split a live 1 GiB page down to 4 KiB, then use the page */
    frame = (u64)(uptr)mm_alloc_frame();
    if (frame == 0) {
        kprintf("Paging test     : FAILED (out of frames)\n");
        return;
    }
    if (pg_map(kp, huge_va, frame, PG_W | PG_OWNED) == 0 &&
        pg_translate(kp, huge_va) == frame) {
        volatile u64 *p = (volatile u64 *)huge_va;
        *p = 0x1122334455667788ULL;
        if (*p != 0x1122334455667788ULL) {
            ok = 0;
        }
    } else {
        ok = 0;
    }
    kprintf("  split 1G->2M->4K : %s  va=%p -> pa=%p\n",
            ok ? "PASS" : "FAILED", (void *)huge_va,
            (void *)pg_translate(kp, huge_va));

    /* 2) everything else must still be identity mapped */
    {
        u64 c1 = pg_translate(kp, 0x20000ULL);
        u64 c2 = pg_translate(kp, 0x4000000ULL);
        u64 c3 = pg_translate(kp, 0xFEE00000ULL);
        if (c1 != 0x20000ULL || c2 != 0x4000000ULL || c3 != 0xFEE00000ULL) {
            ok = 0;
        }
        kprintf("  identity intact : %s  code=%p heap=%p lapic=%p\n",
                (c1 == 0x20000ULL && c2 == 0x4000000ULL && c3 == 0xFEE00000ULL)
                    ? "PASS" : "FAILED",
                (void *)c1, (void *)c2, (void *)c3);
    }

    /* 3) unmap -> guarded write must raise #PF and be recovered */
    {
        struct percpu *pc = this_cpu();
        int u = pg_unmap(kp, huge_va, &got);
        int pr = pg_probe_write(huge_va, 0xA5A5A5A5A5A5A5A5ULL);
        int good = (u == 0 && got == frame && pr == -1 &&
                    pc->pf_last_cr2 == huge_va && pc->pf_count >= 1);
        if (!good) {
            ok = 0;
        }
        kprintf("  unmap + #PF     : %s  old=%p probe=%d cr2=%p err=%x\n",
                good ? "PASS" : "FAILED", (void *)got, pr,
                (void *)pc->pf_last_cr2, (u32)pc->pf_last_err);
        mm_free_frame(frame);
    }

    /* 4) isolated address space: map, write, alias, unmap, destroy */
    {
        struct addrspace *as = as_create();
        u64 va0 = VA_USER_BASE;
        u64 f0 = 0, f1 = 0, f2 = 0;
        int a_ok = 0;

        if (as != 0) {
            as_switch(as);
            f0 = as_map_alloc(as, va0 + 0x0000, PG_W | PG_U | PG_OWNED);
            f1 = as_map_alloc(as, va0 + 0x1000, PG_W | PG_U | PG_OWNED);
            f2 = as_map_alloc(as, va0 + 0x2000, PG_W | PG_U | PG_OWNED);
            if (f0 && f1 && f2) {
                *(volatile u64 *)(va0 + 0x0000) = 0x1111111111111111ULL;
                *(volatile u64 *)(va0 + 0x1000) = 0x2222222222222222ULL;
                *(volatile u64 *)(va0 + 0x2000) = 0x3333333333333333ULL;
                /* same frame at a second VA: proof of 4 KiB granularity */
                if (pg_map(as->pml4, va0 + 0x5000, f0, PG_W | PG_U) == 0) {
                    *(volatile u64 *)(va0 + 0x5000) = 0xFEEDFACECAFEBEEFULL;
                }
                a_ok = (*(volatile u64 *)(va0 + 0x0000) == 0xFEEDFACECAFEBEEFULL) &&
                       (*(volatile u64 *)(va0 + 0x1000) == 0x2222222222222222ULL) &&
                       (*(volatile u64 *)(va0 + 0x2000) == 0x3333333333333333ULL) &&
                       (pg_translate(as->pml4, va0 + 0x1000) == f1) &&
                       (pg_translate(as->pml4, va0 + 0x5000) == f0);
                /* unmap the middle page, then fault it on purpose */
                pg_unmap(as->pml4, va0 + 0x1000, 0);
                if (pg_probe_write(va0 + 0x1000, 0xDEADBEEFULL) != -1) {
                    a_ok = 0;
                }
                if (this_cpu()->pf_last_cr2 != va0 + 0x1000) {
                    a_ok = 0;
                }
                mm_free_frame(f1);   /* the PTE is gone, so destroy cannot see it */
            } else {
                a_ok = 0;
            }
            as_switch(&g_kernel_as);
            as_destroy(as);
        }
        if (!a_ok) {
            ok = 0;
        }
        kprintf("  addrspace+alias : %s  pml4=%p frames=%p/%p/%p\n",
                a_ok ? "PASS" : "FAILED", (void *)as,
                (void *)f0, (void *)f1, (void *)f2);
    }

    pg_stats(&t0, &m0, &s0, &s1, 0, 0, &f0);
    kprintf("Paging test     : %s  tables=%u maps4k=%u split1G=%u split2M=%u pf=%u\n",
            ok ? "PASS" : "FAILED", t0, m0, s0, s1, f0);
}

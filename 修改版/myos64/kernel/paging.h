#ifndef MYOS_PAGING_H
#define MYOS_PAGING_H
#include "types.h"

/* 4-level x86-64 paging (Intel SDM Vol3 4.5).
 * Until now the kernel only had four 1 GiB PDPT entries: identity 0-4 GiB,
 * no 4 KiB granularity, no per-process address space, no fault recovery.
 * This layer adds the real thing on top of the same PML4@0x1000 baseline. */
#define PG_P      0x001ULL   /* present */
#define PG_W      0x002ULL   /* writable */
#define PG_U      0x004ULL   /* user accessible */
#define PG_PWT    0x008ULL
#define PG_PCD    0x010ULL
#define PG_A      0x020ULL   /* accessed */
#define PG_D      0x040ULL   /* dirty */
#define PG_PS     0x080ULL   /* huge page (1 GiB at PDPT, 2 MiB at PD) */
#define PG_G      0x100ULL   /* global */
#define PG_OWNED  0x200ULL   /* software bit 9: this mapping owns its frame */
#define PG_COW    0x400ULL   /* software bit 10: write-copy (fork sharing) */
#define PG_NX     (1ULL << 63)
#define PG_ADDR   0x000FFFFFFFFFF000ULL

/* User address space lives in PML4 slot 1 (512 GiB .. 1 TiB). Slot 0 keeps the
 * kernel's 0-4 GiB identity map and is shared by every address space, so a CR3
 * switch never unmaps kernel text, the heap or the LAPIC/IOAPIC window. */
#define VA_USER_BASE  0x0000008000000000ULL
#define VA_USER_LIMIT 0x000000C000000000ULL   /* 768 GiB of user VA, exclusive */

/* Stack frame captured by pg_try_begin (asm64.asm): 9 callee-saved qwords plus
 * an explicit copy of the return address. The return-address slot itself is
 * rewritten on resume, so nothing that happens while the fault handler runs can
 * redirect the unwind. */
struct fault_jmp {
    u64 rsp, rbp, rbx, rsi, rdi, r12, r13, r14, r15;
    u64 ret;
};

/* One isolated address space: its own PML4 + the shared kernel half. */
#define AS_MAX_REGION 48

/* A mapped user range. Kept so fork()/exec() know which VAs to copy without
   walking 768 GiB of address space. Adjacent ranges are merged on insert. */
struct as_region {
    u64 va;
    u64 pages;
    u64 flags;
};

struct addrspace {
    u64 *pml4;
    u64  pml4_pa;
    u32  id;
    u32  refs;      /* 1 = owning task, +1 per core currently running in it */
    u32  maps;      /* 4 KiB user mappings owned by this space */
    u32  fault;     /* recovered faults attributed to this space (later: kill) */
    u64  va_next;   /* bump pointer for user-VA allocation */
    u32  nregion;
    struct as_region reg[AS_MAX_REGION];
};

/* Read back the leaf flags of a mapped page: 1 = present, 0 = hole. */
int   pg_query(u64 *pml4, u64 va, u64 *flags);

/* Write-copy break for a PG_COW page: private copy, writable, refcount dropped
   on the shared frame. 1 = broken, 0 = not a COW page, -1 = out of frames. */
int   pg_cow_break(u64 *pml4, u64 va);
u32   pg_cow_copies(void);      /* how many COW pages were actually copied */

/* User VA allocator: bump upward from VA_USER_BASE, page aligned, one guard
   page between regions. 0 = out of VA (or no room left in the region table). */
u64  as_va_alloc(struct addrspace *as, u64 size);
void as_region_flags(struct addrspace *as, u64 va, u64 pages, u64 flags);
struct addrspace *as_clone(struct addrspace *as);   /* fork: COW sharing */

void pg_init(void);
void pg_selftest(void);          /* boot self-test: split / map / #PF recovery */

u64 *pg_kernel_pml4(void);
u64 *pg_current_pml4(void);

/* 4 KiB mapping primitives. `flags` uses PG_* above; PG_P is implied.
 * Huge pages on the way are split on demand (1 GiB -> 2 MiB -> 4 KiB). */
int  pg_map(u64 *pml4, u64 va, u64 pa, u64 flags);
int  pg_unmap(u64 *pml4, u64 va, u64 *old_pa);
u64  pg_translate(u64 *pml4, u64 va);        /* 0 = not mapped */
int  pg_protect(u64 *pml4, u64 va, u64 flags);

/* Address spaces. as_create() copies the kernel half (slot 0) and starts with
 * an empty user half; as_destroy() tears the user half down and frees the
 * frames marked PG_OWNED. */
struct addrspace *as_create(void);
void  as_destroy(struct addrspace *as);
int   as_switch(struct addrspace *as);
struct addrspace *as_current(void);
struct addrspace *as_kernel(void);
u64   as_map_alloc(struct addrspace *as, u64 va, u64 flags);  /* fresh frame */

/* 1 = [va, va+len) lies entirely in user space and every page is present with
   the U bit set. 0 = unmapped hole / not a user address. */
int   pg_user_range(u64 *pml4, u64 va, u64 len);

/* Guarded kernel write: returns 0 on success, -1 if a #PF was raised and the
 * fault handler unwound back into this function. Used by the self-test to
 * prove that a fault is recoverable instead of halting the machine. */
int  pg_probe_write(u64 va, u64 val);
int  pg_fault_recover(u32 vector, u64 errcode);   /* called from isr_handler */

void pg_stats(u32 *tables, u32 *maps4k, u32 *splits1g, u32 *splits2m,
              u32 *maps, u32 *unmaps, u32 *faults);

#endif

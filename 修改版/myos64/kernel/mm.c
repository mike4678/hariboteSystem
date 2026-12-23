#include "mm.h"
#include "kstring.h"
#include "smp.h"

/* Physical frame allocator + heap for the 64-bit kernel.
 * Identity mapping covers the whole 256 MiB guest RAM, so physical == virtual.
 *
 * Heap layout per block:
 *   [ header 32B ][ payload (16-aligned) ]
 * header: size(payload), prev_size(prev payload size for backward merge),
 *         flags(BLKT_USED/BLKT_FREE), next(free list).
 * Free blocks are kept on a singly linked free_list; kfree merges with
 * physically adjacent free blocks on both the next and previous side.
 */

#define MAX_PHYS   (256ULL * 1024 * 1024)
#define NFRAMES    (MAX_PHYS / MM_PAGE_SIZE)

static u8 bitmap[NFRAMES / 8];

/* One lock for both allocators (see the note above mm_alloc_frame). Declared
   up here so the boot-time reserve path can take it too. */
static volatile u32 mm_lock;

#define HEAP_BASE  0x4000000ULL            /* 64 MiB, above kernel + stack */
#define HEAP_SIZE  (64ULL * 1024 * 1024)
#define BLK_HDR    32ULL
#define BLKT_FREE  0
#define BLKT_USED  1

struct block {
    u64 size;          /* payload bytes, 16-aligned */
    u64 prev_size;     /* previous block payload size (backward merge) */
    u32 flags;         /* BLKT_USED / BLKT_FREE */
    u32 _pad;
    struct block *next;
};

static u8 *heap_cur = (u8 *) HEAP_BASE;
static u8 *heap_end = (u8 *) (HEAP_BASE + HEAP_SIZE);
static struct block *free_list = 0;

/* Payload size of the block that ends exactly at heap_cur, so a freshly bumped
   block can record a correct prev_size. Without this the boundary tag of the
   block after it is never initialised and kfree merges the wrong neighbour,
   which hands out overlapping memory. */
static u64 bump_prev = 0;

/* live heap statistics */
static u64 st_alloc_bytes  = 0;
static u32 st_used_blocks  = 0;
static u32 st_free_blocks  = 0;

static struct block *blk_from_payload(void *p)
{
    return (struct block *) ((u8 *) p - BLK_HDR);
}

static struct block *blk_next(struct block *b)
{
    return (struct block *) ((u8 *) b + BLK_HDR + b->size);
}

static int  blk_plausible(const struct block *b);
static void free_list_trim(struct block **link);

static void mark_range(u64 start, u64 end, int used)
{
    u64 f0 = start / MM_PAGE_SIZE;
    u64 f1 = (end + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE;
    u64 f;
    for (f = f0; f < f1 && f < NFRAMES; f++) {
        if (used) {
            bitmap[f >> 3] |= (u8)(1 << (f & 7));
        } else {
            bitmap[f >> 3] &= (u8) ~(1 << (f & 7));
        }
    }
}

void mm_init(void)
{
    kmemset(bitmap, 0, sizeof(bitmap));
    mark_range(0, 0x100000, 1);          /* low 1 MiB: real mode / BIOS / kernel / page tables / VGA */
    mark_range(0x200000, 0x300000, 1);   /* kernel stack guard */
    /* The heap is bump-allocated from this physical range, so no frame from it
       may ever be handed out to the paging layer. Without this, the first page
       table allocation could land inside a live heap block. */
    mark_range(HEAP_BASE, HEAP_BASE + HEAP_SIZE, 1);
}

void mm_reserve_range(u64 start, u64 end)
{
    if (end > start) {
        mark_range(start, end, 1);
    }
}

/* Both allocators are global (one frame bitmap, one heap free list) and are
 * entered from every core: threads, the timer, and the CPL3 #PF handler that
 * backs stack pages. Without the mm_lock above, two cores can hand out the
 * same frame or splice the free list twice, which shows up as random rip
 * corruption rather than a clean failure. IRQ-safe flavour because ISRs
 * allocate too. */
void *mm_alloc_frame(void)
{
    u64 f, flags = spin_irqsave(&mm_lock);

    for (f = 0; f < NFRAMES; f++) {
        if ((bitmap[f >> 3] & (1 << (f & 7))) == 0) {
            bitmap[f >> 3] |= (u8)(1 << (f & 7));
            spin_irqrestore(&mm_lock, flags);
            return (void *) (f * MM_PAGE_SIZE);
        }
    }
    spin_irqrestore(&mm_lock, flags);
    return 0;
}

void mm_free_frame(u64 paddr)
{
    u64 f = paddr / MM_PAGE_SIZE;
    u64 flags;

    if (f < NFRAMES) {
        flags = spin_irqsave(&mm_lock);
        bitmap[f >> 3] &= (u8) ~(1 << (f & 7));
        spin_irqrestore(&mm_lock, flags);
    }
}

void *kmalloc(u64 size)
{
    struct block *b, **prev;
    u8 *p;
    u64 flags;

    if (size == 0) {
        return 0;
    }
    size = (size + 15) & ~15ULL;
    flags = spin_irqsave(&mm_lock);

    /* first fit on the free list */
    prev = &free_list;
    for (b = free_list; b != 0; prev = &b->next, b = b->next) {
        if (!blk_plausible(b)) {
            free_list_trim(prev);
            break;
        }
        if (b->size >= size) {
            /* split only if the remainder can hold a header + min 16B payload */
            if (b->size - size >= BLK_HDR + 16) {
                struct block *split = blk_next(b);
                split->size      = b->size - size - BLK_HDR;
                split->prev_size = size;
                split->flags     = BLKT_FREE;
                split->next      = b->next;
                b->size          = size;
                b->flags         = BLKT_USED;
                *prev            = split;
                st_free_blocks--;
                /* split's physical successor must point back at split now */
                {
                    struct block *after = blk_next(split);
                    if ((u8 *) after < heap_cur) {
                        after->prev_size = split->size;
                    } else {
                        bump_prev = split->size;    /* split still ends at the tail */
                    }
                }
            } else {
                b->flags = BLKT_USED;
                *prev    = b->next;
            }
            kmemset((u8 *) b + BLK_HDR, 0, (u32) b->size);
            st_alloc_bytes += b->size;
            st_used_blocks++;
            spin_irqrestore(&mm_lock, flags);
            return (u8 *) b + BLK_HDR;
        }
    }

    /* free list exhausted: bump the heap tail */
    if (heap_cur + BLK_HDR + size > heap_end) {
        spin_irqrestore(&mm_lock, flags);
        return 0;
    }
    b = (struct block *) heap_cur;
    heap_cur += BLK_HDR + size;
    b->size      = size;
    b->prev_size = bump_prev;      /* real size of the block below us, or 0 */
    bump_prev    = size;
    b->flags     = BLKT_USED;
    b->next      = 0;
    p = (u8 *) b + BLK_HDR;
    kmemset(p, 0, (u32) size);
    st_alloc_bytes += size;
    st_used_blocks++;
    spin_irqrestore(&mm_lock, flags);
    return p;
}

/* A heap block header must live inside the arena, 16-aligned. Anything else on
   the free list means the list has been corrupted by a bad merge or a stray
   kfree; walking it would take a non-canonical pointer straight into a #GP. */
static int blk_plausible(const struct block *b)
{
    u8 *p = (u8 *) b;
    if (p < (u8 *) HEAP_BASE || p >= heap_cur) {
        return 0;
    }
    if (((uptr) p & 15) != 0) {
        return 0;
    }
    if (b->size == 0 || (b->size & 15) != 0 || b->size > HEAP_SIZE) {
        return 0;
    }
    if (p + BLK_HDR + b->size > heap_cur) {
        return 0;
    }
    return 1;
}

/* Unlink every node past `cut` (the first implausible link) so a single bad
   pointer cannot take the whole allocator down. Counted for the boot report. */
u32 mm_list_repairs;

static void free_list_trim(struct block **link)
{
    if (link == 0) {
        return;
    }
    *link = 0;
    mm_list_repairs++;
    kprintf("Heap: free-list cut after a bad link (repairs=%u)\n", mm_list_repairs);
}

/* unlink a free block from free_list (caller holds it as free). */
static void free_list_unlink(struct block *victim)
{
    struct block **prev = &free_list;
    struct block *q;

    for (q = free_list; q != 0; prev = &q->next, q = q->next) {
        if (q == victim) {
            *prev = q->next;
            st_free_blocks--;
            return;
        }
        if (!blk_plausible(q)) {
            free_list_trim(prev);
            return;
        }
    }
}

void kfree(void *p)
{
    struct block *b, *nxt, *prv;
    u64 flags;

    if (p == 0) {
        return;
    }
    flags = spin_irqsave(&mm_lock);
    b = blk_from_payload(p);
    if (b->flags != BLKT_USED) {
        spin_irqrestore(&mm_lock, flags);
        return;                 /* double free / corrupt guard */
    }

    /* merge with physically adjacent next free block */
    nxt = blk_next(b);
    if ((u8 *) nxt < heap_cur && nxt->flags == BLKT_FREE) {
        free_list_unlink(nxt);
        b->size += BLK_HDR + nxt->size;
    }

    /* merge with physically adjacent previous free block */
    if (b->prev_size > 0) {
        prv = (struct block *) ((u8 *) b - BLK_HDR - b->prev_size);
        if ((u8 *) prv >= (u8 *) HEAP_BASE && ((uptr) prv & 15) == 0
            && blk_plausible(prv) && prv->flags == BLKT_FREE) {
            free_list_unlink(prv);
            prv->size += BLK_HDR + b->size;
            b = prv;
        }
    }

    b->flags = BLKT_FREE;
    /* keep the following block's backward tag in step with our new size */
    {
        struct block *after = blk_next(b);
        if ((u8 *) after < heap_cur) {
            after->prev_size = b->size;
        } else if ((u8 *) after == heap_cur) {
            bump_prev = b->size;    /* we are the block that ends the arena */
        }
    }
    b->next  = free_list;
    free_list = b;
    st_free_blocks++;
    st_alloc_bytes -= b->size;
    st_used_blocks--;
    spin_irqrestore(&mm_lock, flags);
}

u8 *mm_heap_top(void)
{
    return heap_cur;
}

void mm_heap_stats(u64 *alloc_bytes, u32 *used_blocks, u32 *free_blocks)
{
    if (alloc_bytes)  { *alloc_bytes  = st_alloc_bytes; }
    if (used_blocks)  { *used_blocks  = st_used_blocks; }
    if (free_blocks)  { *free_blocks  = st_free_blocks; }
}

u64 mm_total_frames(void)
{
    return NFRAMES;
}

u64 mm_used_frames(void)
{
    u64 n = 0, f;
    for (f = 0; f < NFRAMES; f++) {
        if (bitmap[f >> 3] & (1 << (f & 7))) {
            n++;
        }
    }
    return n;
}

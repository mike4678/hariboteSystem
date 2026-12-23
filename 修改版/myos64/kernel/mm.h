#ifndef MYOS_MM_H
#define MYOS_MM_H
#include "types.h"

#define MM_PAGE_SIZE 4096

void  mm_init(void);
void *mm_alloc_frame(void);   /* allocate one 4 KiB frame; physical addr, 0 = OOM */
void  mm_free_frame(u64 paddr);
void  mm_reserve_range(u64 start, u64 end);  /* mark [start,end) as used */
void *kmalloc(u64 size);       /* heap alloc, 16-byte aligned */
void  kfree(void *p);

void  mm_heap_stats(u64 *alloc_bytes, u32 *used_blocks, u32 *free_blocks);
u8   *mm_heap_top(void);         /* bump pointer: end of the heap in use */

u64   mm_total_frames(void);
u64   mm_used_frames(void);

#endif

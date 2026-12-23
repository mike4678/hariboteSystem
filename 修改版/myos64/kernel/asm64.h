#ifndef MYOS_ASM64_H
#define MYOS_ASM64_H
#include "types.h"

void io_outb(u16 port, u8 val);
u8   io_inb(u16 port);
void io_outw(u16 port, u16 val);
u16  io_inw(u16 port);
void io_outl(u16 port, u32 val);
u32  io_inl(u16 port);
void io_wait(void);

void gdt_load(void *pseudo);
void idt_load(void *pseudo);
void tss_load(u16 sel);
u16  read_cs(void);
u64  read_eflags(void);
u64  read_cr2(void);
u64  read_rsp(void);           /* current RSP: per-core stack ownership check */
u64  read_cr3(void);
void write_cr3(u64 pml4_pa);   /* switch address space (flushes non-global TLB) */
void invlpg_page(u64 vaddr);   /* invalidate TLB entry for one page */

/* Fault-recovery setjmp pair (layout: struct fault_jmp in paging.h).
   pg_try_begin returns 0 on the first pass and 1 when the #PF handler resumed
   the caller: the stack and callee-saved registers are exactly as they were. */
int  pg_try_begin(void *jmp);
void pg_try_resume(void *jmp);
void task_switch(void *prev, void *next); /* save/restore callee-saved + stack */

/* Ring-3 transition: iretq into CPL3 with the given entry/stack/selectors.
   Never returns. */
void enter_user(u64 rip, u64 rsp, u16 cs, u16 ss);
void enter_user_rax(u64 rip, u64 rsp, u16 cs, u16 ss, u64 rax);
void isr_syscall(void);        /* int 0x40 stub, DPL3 gate */
extern u64 syscall_frame_rip[256];   /* per-core: ring-3 RIP at int 0x40 */
extern u64 syscall_frame_rsp[256];   /* per-core: ring-3 RSP at int 0x40 */

void cpu_cpuid_s(u32 leaf, u32 subleaf, u32 out[4]);
void con_lock(volatile u32 *lock);   /* console spinlock, never touches IF */
void con_unlock(volatile u32 *lock);

u64  cpu_irq_save(void);             /* RFLAGS snapshot, then cli */
void cpu_irq_restore(u64 flags);     /* put RFLAGS back, IF included */

u64  msr_read(u32 idx);
void msr_write(u32 idx, u64 val);
u64  rdtsc64(void);

void cpu_halt(void);
void cpu_idle(void);
void cpu_cli(void);
void cpu_sti(void);
void cpu_pause(void);
void fpu_init(void);

extern void *isr_table[256];

#endif

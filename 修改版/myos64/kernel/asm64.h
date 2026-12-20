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

u64  msr_read(u32 idx);
void msr_write(u32 idx, u64 val);

void cpu_halt(void);
void cpu_idle(void);
void cpu_cli(void);
void cpu_sti(void);
void fpu_init(void);

extern void *isr_table[256];

#endif

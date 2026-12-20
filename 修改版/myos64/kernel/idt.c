#include "idt.h"
#include "asm64.h"
#include "console.h"
#include "serial.h"
#include "kstring.h"

#pragma pack(push, 1)
struct idt_entry {
    u16 off_low;
    u16 sel;
    u8  ist;
    u8  type_attr;
    u16 off_mid;
    u32 off_high;
    u32 zero;
};

struct idt_ptr {
    u16 limit;
    u64 base;
};
#pragma pack(pop)

static struct idt_entry idt[256];
static struct idt_ptr   idtp;

static const char *exc_name(u32 v)
{
    switch (v) {
    case 0:  return "Divide Error";
    case 1:  return "Debug";
    case 3:  return "Breakpoint";
    case 4:  return "Overflow";
    case 6:  return "Invalid Opcode";
    case 7:  return "Device Not Available";
    case 8:  return "Double Fault";
    case 10: return "Invalid TSS";
    case 11: return "Segment Not Present";
    case 12: return "Stack Fault";
    case 13: return "General Protection";
    case 14: return "Page Fault";
    case 17: return "Alignment Check";
    case 18: return "Machine Check";
    case 19: return "SIMD FP";
    default: return "Exception";
    }
}

void isr_handler(u64 vector, u64 errcode)
{
    kprintf("\n*** CPU EXCEPTION %u : %s (err=%x) ***\n",
            (u32)vector, exc_name((u32)vector), (u32)errcode);
    kprintf("system halted. 64-bit kernel, no recovery yet.\n");
    serial_puts("EXCEPTION - halted\n");
    for (;;) { cpu_halt(); }
}

void idt_init(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        u64 addr = (u64)isr_table[i];
        idt[i].off_low   = (u16)(addr & 0xFFFF);
        idt[i].sel       = 0x18;          /* 64-bit code selector */
        idt[i].ist       = 0;
        idt[i].type_attr = 0x8E;          /* present, DPL0, interrupt gate */
        idt[i].off_mid   = (u16)((addr >> 16) & 0xFFFF);
        idt[i].off_high  = (u32)(addr >> 32);
        idt[i].zero      = 0;
    }
    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (u64)&idt[0];
    idt_load(&idtp);
}

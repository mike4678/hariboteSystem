#include "idt.h"
#include "asm64.h"
#include "console.h"
#include "serial.h"
#include "kstring.h"
#include "smp.h"
#include "paging.h"
#include "user.h"
#include "irq.h"

/* APIC fixed-vector IPIs (0x80/0x81) are serviced entirely in asm64.asm and
   never reach this C handler; anything that does arrive here is a CPU
   exception and parks the core. */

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

void isr_handler(u64 vector, u64 errcode, u64 frame)
{
    /* Hardware interrupts (0x20..0x2F) are not exceptions: acknowledge, run the
       device handler, and return to whatever the core was doing. Dispatch
       happens first so a stray spurious IRQ can never be mistaken for a CPU
       fault and park the machine. */
    if (vector >= 0x20 && vector < 0x30) {
        irq_dispatch((u32) vector);
        return;
    }
    /* A fault taken in ring 3 is a process bug, not a kernel bug: kill that one
       task and keep the core -- and the rest of the system -- alive. This runs
       before the probe unwinder because a user task never arms the guard. */
    if ((u32)vector < 32) {
        u64 ucs = *(u64 *)(frame + 144);
        if ((ucs & 3) == 3) {
            /* Not every CPL3 page fault is a crash: a stack page inside the
               task's lazily-backed window is mapped here and the faulting
               instruction is simply retried. */
            if (vector == 14 && user_demand_fault(read_cr2(), errcode)) {
                return;
            }
            user_fault_exit((u32)vector, errcode);   /* never returns */
        }
    }
    /* A page fault inside a guarded probe (pg_probe_write) unwinds straight
       back into the probe instead of killing the core. This is the primitive
       that later separates "my process crashed" from "the kernel crashed". */
    if (vector == 14) {
        if (pg_fault_recover((u32)vector, errcode)) {
            /* resumed inside the probe: control never comes back here */
        }
    }
    {
        u64 rip = *(u64 *)(frame + 136);
        u64 cs  = *(u64 *)(frame + 144);
        u64 flg = *(u64 *)(frame + 152);
        u64 gs  = msr_read(0xC0000101);
        u32 core = 0xFFFF;

        if (gs > 0x20000 && gs < 0x40000000ULL) {
            core = ((volatile struct percpu *)(u64)gs)->apic_id;
        }

        /* Lock-free serial copy first: if the fault happened while a core held
           the console lock, kprintf could block and hide the crash. */
        serial_put_hex("EXC v=", vector);
        serial_put_hex(" err=", errcode);
        serial_put_hex(" core=", core);
        serial_put_hex(" rip=", rip);
        serial_put_hex(" cs=", cs);
        serial_put_hex(" fl=", flg);
        serial_put_hex(" cr2=", read_cr2());
        serial_puts("\n");

        kprintf("\n*** CPU EXCEPTION %u : %s (err=%x) core=%u ***\n",
                (u32)vector, exc_name((u32)vector), (u32)errcode, core);
        kprintf("RIP=%p CS=%x RFLAGS=%x CR2=%p GS=%p CPL=%u\n",
                (void *)rip, (u32)cs, (u32)flg, read_cr2(), (void *)gs,
                (u32)(cs & 3));
        if (vector == 14) {
            kprintf("PF detail       : %s %s %s%s%s\n",
                    (errcode & 1) ? "protection" : "not-present",
                    (errcode & 2) ? "write" : "read",
                    (errcode & 4) ? "user" : "kernel",
                    (errcode & 8) ? " reserved-bit" : "",
                    (errcode & 16) ? " instruction-fetch" : "");
        }
        kprintf("system halted on core %u.\n", core);
    }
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
        /* Double Fault (#DF, vector 8) switches to the dedicated IST1 fault
           stack so the handler survives a corrupt/overflown current stack. */
        idt[i].ist       = (i == 8) ? 1 : 0;
        /* Vector 0x40 is the syscall gate and must be reachable from CPL3
           (DPL=3, type 0xE); everything else stays a DPL0 interrupt gate. */
        idt[i].type_attr = (i == 64) ? 0xEE : 0x8E;
        idt[i].off_mid   = (u16)((addr >> 16) & 0xFFFF);
        idt[i].off_high  = (u32)(addr >> 32);
        idt[i].zero      = 0;
    }
    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (u64)&idt[0];
    idt_load(&idtp);
}

/* Reload the shared IDT on an AP. APs start from a reset IDTR (base 0) and do
   not inherit the BSP's IDTR, so each core must explicitly lidt this table
   before enabling interrupts. */
void idt_reload(void)
{
    idt_load(&idtp);
}

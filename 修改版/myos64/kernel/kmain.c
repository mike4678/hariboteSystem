#include "types.h"
#include "console.h"
#include "vga.h"
#include "serial.h"
#include "idt.h"
#include "asm64.h"

void cpu_cpuid(u32 leaf, u32 out[4]);

static void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
    u32 o[4];
    cpu_cpuid(leaf, o);
    *a = o[0];
    *b = o[1];
    *c = o[2];
    *d = o[3];
}

/* Remap the 8259 PIC away from 0x08-0x0F (where CPU exceptions live),
   then mask everything until drivers start using IRQs. */
static void pic_init(void)
{
    io_outb(0x20, 0x11); io_wait();
    io_outb(0xA0, 0x11); io_wait();
    io_outb(0x21, 0x20); io_wait();
    io_outb(0xA1, 0x28); io_wait();
    io_outb(0x21, 0x04); io_wait();
    io_outb(0xA1, 0x02); io_wait();
    io_outb(0x21, 0x01); io_wait();
    io_outb(0xA1, 0x01); io_wait();
    io_outb(0x21, 0xFF);
    io_outb(0xA1, 0xFF);
}

void kmain(void)
{
    serial_init();
    vga_init();
    vga_clear();
    vga_setcolor(0x0F);

    kprintf("=============================================\n");
    kprintf("   MyOS 64   --   true x86-64 kernel\n");
    kprintf("   long mode / 64-bit paging / 64-bit IDT\n");
    kprintf("=============================================\n\n");

    /* --- long mode proof --- */
    u64 efer = msr_read(0xC0000080);
    kprintf("EFER            : 0x%x   LMA=%u LME=%u NXE=%u\n",
            (u32)efer,
            (u32)((efer >> 10) & 1),
            (u32)((efer >> 8) & 1),
            (u32)((efer >> 11) & 1));
    kprintf("CS selector     : 0x%x\n", (u32)read_cs());
    kprintf("RFLAGS          : 0x%x\n", (u32)read_eflags());

    /* --- cpu identity --- */
    u32 a, b, c, d;
    cpuid(0, &a, &b, &c, &d);
    char vendor[13];
    *(u32 *)&vendor[0] = b;
    *(u32 *)&vendor[4] = d;
    *(u32 *)&vendor[8] = c;
    vendor[12] = 0;
    kprintf("CPU vendor      : %s\n", vendor);
    kprintf("CPUID max leaf  : 0x%x\n", a);

    u32 maxext = 0;
    cpuid(0x80000000, &maxext, &b, &c, &d);
    if (maxext >= 0x80000004) {
        static char brand[49];
        u32 *bp = (u32 *)brand;
        for (int i = 0; i < 3; i++) {
            cpuid(0x80000002 + (u32)i, &a, &b, &c, &d);
            bp[i * 4 + 0] = a;
            bp[i * 4 + 1] = b;
            bp[i * 4 + 2] = c;
            bp[i * 4 + 3] = d;
        }
        brand[48] = 0;
        char *p = brand;
        while (*p == ' ') { p++; }
        kprintf("CPU brand       : %s\n", p);
    }

    cpuid(0x80000001, &a, &b, &c, &d);
    kprintf("Long mode       : %u   NX bit=%u\n",
            (u32)((d >> 29) & 1), (u32)((d >> 20) & 1));

    /* --- subsystems --- */
    fpu_init();
    kprintf("FPU / SSE       : initialized (CR0.MP/NE, CR4.OSFXSR)\n");

    idt_init();
    kprintf("IDT             : 256 vectors, 64-bit interrupt gates\n");

    pic_init();
    kprintf("PIC             : remapped to 0x20-0x2F, all IRQs masked\n");

    kprintf("Kernel base     : 0x20000 (loaded by our own MBR)\n");
    kprintf("Stack           : 0x200000\n");
    kprintf("Page tables     : PML4@0x1000 PDPT@0x2000 PD@0x3000, 1GB identity\n\n");

    vga_setcolor(0x0A);
    kprintf("kernel alive.\n");
    vga_setcolor(0x0F);

    for (;;) {
        cpu_idle();
    }
}

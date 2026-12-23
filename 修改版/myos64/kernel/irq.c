#include "irq.h"
#include "ioapic.h"
#include "lapic.h"
#include "ps2.h"
#include "asm64.h"
#include "acpi.h"
#include "smp.h"

/* 8259 PIC, remapped by the boot path to 0x20..0x2F. Kept only as a fallback:
   once an IOAPIC is programmed the 8259 must be fully masked, otherwise the
   same key press is delivered twice. */
#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1

#define IRQ_KBD    1
#define IRQ_MOUSE  12

static volatile u32 counts[16];
static volatile u32 source;      /* 1 = IOAPIC, 2 = 8259 */

static void pic_mask_all(void)
{
    io_outb(PIC1_DATA, 0xFF);
    io_outb(PIC2_DATA, 0xFF);
}

static void pic_eoi(u32 irq)
{
    if (irq >= 8) {
        io_outb(PIC2_CMD, 0x20);
    }
    io_outb(PIC1_CMD, 0x20);
}

/* Program the two legacy IRQs we actually use. The destination is this core:
   both devices hang off one pin pair and the handlers are tiny, so a single
   target keeps the decode state machines single-writer. */
static void route(u32 irq)
{
    if (source == 1) {
        ioapic_route_irq(irq, (u8) IRQ_VEC(irq), lapic_self_id());
    } else {
        /* 8259: unmask the line, everything else stays masked */
        u16 port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
        u32 bit  = 1u << (irq & 7);
        u8  cur  = io_inb(port);
        io_outb(port, (u8) (cur & ~bit));
    }
}

void irq_init(void)
{
    u32 i;

    for (i = 0; i < 16; i++) {
        counts[i] = 0;
    }

    if (ioapic_present()) {
        source = 1;
        ioapic_mask_all();
        pic_mask_all();          /* virtual wire mode off: 8259 stays quiet */
        route(IRQ_KBD);
        route(IRQ_MOUSE);
    } else {
        source = 2;
        route(IRQ_KBD);
        route(IRQ_MOUSE);
    }
}

void irq_dispatch(u32 vector)
{
    u32 irq = vector - IRQ_VEC_BASE;

    if (irq < 16) {
        counts[irq]++;
    }

    if (irq == IRQ_KBD) {
        ps2_irq_kbd();
    } else if (irq == IRQ_MOUSE) {
        ps2_irq_mouse();
    }

    /* IOAPIC-delivered interrupts are acknowledged through the local APIC;
       the 8259 needs its own EOI. Both are cheap and idempotent for the other
       controller (a masked 8259 ignores an OCW2 write). */
    if (source == 1) {
        lapic_eoi();
    } else {
        pic_eoi(irq);
    }
}

u32 irq_count(u32 irq)
{
    return (irq < 16) ? counts[irq] : 0;
}

u32 irq_source(void)
{
    return source;
}

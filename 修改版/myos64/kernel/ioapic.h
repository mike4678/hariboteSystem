#ifndef MYOS_IOAPIC_H
#define MYOS_IOAPIC_H
#include "types.h"

/* Legacy IRQs are delivered as vectors 0x20..0x2F (PIC convention kept so the
   same dispatch table works whether the source is an IOAPIC pin or the 8259). */
#define IRQ_VEC_BASE  0x20
#define IRQ_VEC(irq)  (IRQ_VEC_BASE + ((irq) & 0x0F))
#define IRQ_VEC_MAX   0x30

/* 1 once an IOAPIC was found and programmed; 0 = the platform has none and the
   caller must fall back to the 8259 (see irq.c). */
u32 ioapic_present(void);
u32 ioapic_count(void);

/* Mask every redirection entry on every IOAPIC. Safe to call twice. */
void ioapic_mask_all(void);

/* Program the pin behind legacy `irq` to deliver `vector` to `dest_apic`, and
   unmask it. Polarity/trigger come from the MADT override when one exists,
   otherwise bus defaults (active high, edge). Returns 0 on success. */
int ioapic_route_irq(u32 irq, u8 vector, u32 dest_apic);

/* Mask/unmask a legacy IRQ's pin without changing its target. */
void ioapic_mask_irq(u32 irq, int masked);

#endif

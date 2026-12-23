#ifndef MYOS_IRQ_H
#define MYOS_IRQ_H
#include "types.h"

/* Legacy IRQ layer. Everything arrives on vectors 0x20..0x2F; the source is
   either an IOAPIC pin (preferred) or the 8259 in legacy mode. */
void irq_init(void);

/* Called from the exception dispatcher for vectors 0x20..0x2F. Acknowledges at
   the interrupt controller and runs the handler. Never switches tasks. */
void irq_dispatch(u32 vector);

u32  irq_count(u32 irq);
u32  irq_source(void);      /* 1 = IOAPIC, 2 = 8259 */

#endif

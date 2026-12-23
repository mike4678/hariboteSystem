#ifndef MYOS_IDT_H
#define MYOS_IDT_H
#include "types.h"

void idt_init(void);
void idt_reload(void);   /* lidt the shared IDT on this core (AP bring-up) */

#endif

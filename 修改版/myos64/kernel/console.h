#ifndef MYOS_CONSOLE_H
#define MYOS_CONSOLE_H
#include "types.h"

void kprintf(const char *fmt, ...);
void kputs(const char *s);
void kclear(void);
void kcolor(u8 attr);

#endif

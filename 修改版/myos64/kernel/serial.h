#ifndef MYOS_SERIAL_H
#define MYOS_SERIAL_H
#include "types.h"

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char *s);

#endif

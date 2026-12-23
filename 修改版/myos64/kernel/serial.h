#ifndef MYOS_SERIAL_H
#define MYOS_SERIAL_H
#include "types.h"

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char *s);
void serial_put_hex(const char *tag, u64 v);   /* "tag0x...." hex, no locks */

#endif

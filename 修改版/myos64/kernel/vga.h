#ifndef MYOS_VGA_H
#define MYOS_VGA_H
#include "types.h"

#define VGA_ATTR(fg, bg) ((u8)(((bg) << 4) | ((fg) & 0x0F)))

void vga_init(void);
void vga_clear(void);
void vga_setcolor(u8 attr);
void vga_putc(char c);
void vga_puts(const char *s);
void vga_gotoxy(int x, int y);
void vga_getpos(int *x, int *y);
void vga_cursor(int visible);
u8   vga_attr(void);

#endif

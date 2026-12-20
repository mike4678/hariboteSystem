#include "serial.h"
#include "asm64.h"

#define COM1 0x3F8

void serial_init(void)
{
    io_outb(COM1 + 1, 0x00);    /* disable interrupts */
    io_outb(COM1 + 3, 0x80);    /* DLAB */
    io_outb(COM1 + 0, 0x01);    /* divisor 1 = 115200 */
    io_outb(COM1 + 1, 0x00);
    io_outb(COM1 + 3, 0x03);    /* 8N1 */
    io_outb(COM1 + 2, 0xC7);    /* FIFO */
    io_outb(COM1 + 4, 0x0B);    /* IRQs off, RTS/DSR */
}

void serial_putc(char c)
{
    int guard = 0;
    while (((io_inb(COM1 + 5) & 0x20) == 0) && guard < 1000000) {
        guard++;
    }
    io_outb(COM1, (u8)c);
}

void serial_puts(const char *s)
{
    while (*s) { serial_putc(*s++); }
}

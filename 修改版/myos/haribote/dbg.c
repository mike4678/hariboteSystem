/* dbg.c : ???????COM1 0x3F8?115200 8N1?
 * ???QEMU ? -serial file:COM1.log??????????????????
 */
#include "bootpack.h"

#define COM1 0x3F8

/* ?????0 = ??????????????????1 = ??? */
int dbg_on = 1;

static int dbg_inited = 0;

static void dbg_init(void)
{
	io_out8(COM1 + 1, 0x00);	/* ??? */
	io_out8(COM1 + 3, 0x80);	/* DLAB */
	io_out8(COM1 + 0, 0x01);	/* 115200 */
	io_out8(COM1 + 1, 0x00);
	io_out8(COM1 + 3, 0x03);	/* 8N1 */
	io_out8(COM1 + 2, 0xC7);	/* FIFO */
	io_out8(COM1 + 4, 0x0B);
	dbg_inited = 1;
	return;
}

void dbg_putc(int c)
{
	int i;

	if (dbg_on == 0) {
		return;
	}
	if (dbg_inited == 0) {
		dbg_init();
	}
	for (i = 0; i < 20000; i++) {
		if ((io_in8(COM1 + 5) & 0x20) != 0) {
			break;
		}
	}
	io_out8(COM1, c & 0xff);
	return;
}

void dbg_str(char *s)
{
	if (dbg_on == 0) {
		return;
	}
	while (*s != 0) {
		dbg_putc(*s);
		s++;
	}
	return;
}

void dbg_hex(unsigned int v)
{
	int i, d;

	dbg_str("0x");
	for (i = 28; i >= 0; i -= 4) {
		d = (v >> i) & 15;
		dbg_putc(d < 10 ? '0' + d : 'a' + d - 10);
	}
	return;
}

void dbg_dec(int v)
{
	char b[12];
	int n = 0, i;

	if (v < 0) {
		dbg_putc('-');
		v = -v;
	}
	do {
		b[n++] = '0' + (v % 10);
		v /= 10;
	} while (v != 0 && n < 11);
	for (i = n - 1; i >= 0; i--) {
		dbg_putc(b[i]);
	}
	return;
}

/* ????? + ?????? */
void dbg_num(char *tag, int v)
{
	dbg_str("[");
	dbg_str(tag);
	dbg_str("] ");
	dbg_dec(v);
	dbg_str("\r\n");
	return;
}


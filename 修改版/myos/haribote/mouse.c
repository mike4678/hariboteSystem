/* �}�E�X�֌W */

#include "bootpack.h"

struct FIFO32 *mousefifo;
int mousedata0;

void inthandler2c(int *esp)
/* PS/2�}�E�X����̊��荞�� */
{
	int data;
	io_out8(PIC1_OCW2, 0x64);	/* IRQ-12��t������PIC1�ɒʒm */
	io_out8(PIC0_OCW2, 0x62);	/* IRQ-02��t������PIC0�ɒʒm */
	data = io_in8(PORT_KEYDAT);
	fifo32_put(mousefifo, data + mousedata0);
	return;
}

#define KEYCMD_SENDTO_MOUSE		0xd4
#define MOUSECMD_ENABLE			0xf4

static void kbc_wait_in(void)
{
	int t;
	for (t = 0; t < 100000; t++) {
		if ((io_in8(0x64) & 0x02) == 0) {
			return;
		}
	}
	return;
}

static int kbc_read_out(void)
{
	int t;

	for (t = 0; t < 100000; t++) {
		if ((io_in8(0x64) & 0x01) != 0) {
			return io_in8(0x60);
		}
	}
	return -1;
}

static void kbc_flush_out(void)
{
	int t;
	for (t = 0; t < 64; t++) {
		if ((io_in8(0x64) & 0x01) == 0) {
			return;
		}
		(void) io_in8(0x60);
	}
	return;
}

void enable_mouse(struct FIFO32 *fifo, int data0, struct MOUSE_DEC *mdec)
{
	int cb;
	(void) cb;
	/* 记录 FIFO 缓冲 */
	mousefifo = fifo;
	mousedata0 = data0;
	/* Re-open the auxiliary (mouse) port.  The controller was reset during
	 * boot (0xFE pulse), which restores its default state: aux interface
	 * off, aux clock disabled, config byte bit 1 clear.  Without re-enabling
	 * it no mouse byte ever reaches the output buffer, so the poll loop in
	 * the main loop stays silent on most machines (and on qemu).  IRQ12
	 * itself stays masked in the PIC on purpose: the main loop already
	 * drains 0x60 in batches, and an interrupt handler sharing the same byte
	 * stream made the pointer jump and dropped button packets. */
	kbc_flush_out();
	wait_KBC_sendready();
	io_out8(PORT_KEYCMD, 0xa8);
	wait_KBC_sendready();
	io_out8(PORT_KEYCMD, 0x20);
	cb = kbc_read_out();
	if (cb >= 0) {
		cb |= 0x02;
		cb &= ~0x20;
		wait_KBC_sendready();
		io_out8(PORT_KEYCMD, 0x60);
		wait_KBC_sendready();
		io_out8(PORT_KEYDAT, cb & 0xff);
	}
	/* 鼠标启用 */
	wait_KBC_sendready();
	io_out8(PORT_KEYCMD, KEYCMD_SENDTO_MOUSE);
	wait_KBC_sendready();
	io_out8(PORT_KEYDAT, MOUSECMD_ENABLE);
	/* 稍后应当收到 ACK(0xfa) */
	mdec->phase = 0; /* 鼠标等待 0xfa 的阶段 */
	return;
}

int mouse_decode(struct MOUSE_DEC *mdec, unsigned char dat)
{
	if (mdec->phase == 0) {
		/* �}�E�X��0xfa��҂��Ă���i�K */
		if (dat == 0xfa) {
			mdec->phase = 1;
		} else if ((dat & 0xc8) == 0x08) {
			mdec->buf[0] = dat;
			mdec->phase = 2;
		}
		return 0;
	}
	if (mdec->phase == 1) {
		/* �}�E�X��1�o�C�g�ڂ�҂��Ă���i�K */
		if ((dat & 0xc8) == 0x08) {
			/* ������1�o�C�g�ڂ����� */
			mdec->buf[0] = dat;
			mdec->phase = 2;
		}
		return 0;
	}
	if (mdec->phase == 2) {
		/* �}�E�X��2�o�C�g�ڂ�҂��Ă���i�K */
		mdec->buf[1] = dat;
		mdec->phase = 3;
		return 0;
	}
	if (mdec->phase == 3) {
		/* �}�E�X��3�o�C�g�ڂ�҂��Ă���i�K */
		mdec->buf[2] = dat;
		mdec->phase = 1;
		mdec->btn = mdec->buf[0] & 0x07;
		mdec->x = mdec->buf[1];
		mdec->y = mdec->buf[2];
		mdec->wheel = 0;
		if ((mdec->buf[0] & 0x10) != 0) {
			mdec->x |= 0xffffff00;
		}
		if ((mdec->buf[0] & 0x20) != 0) {
			mdec->y |= 0xffffff00;
		}
		mdec->y = - mdec->y; /* �}�E�X�ł�y�����̕�������ʂƔ��� */
		return 1;
	}
	return -1; /* �����ɗ��邱�Ƃ͂Ȃ��͂� */
}

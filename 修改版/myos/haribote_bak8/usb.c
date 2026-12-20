/* usb.c : UHCI 主机控制器探测 + 端口状态 / 热插拔轮询
 *
 * 说明：这里实现的是 UHCI（Intel PIIX3/PIIX4 兼容）控制器的寄存器层与端口层：
 *   - 通过 PCI 找到 UHCI（vid/did = 8086:7020，或 class 0c:03 prog-if 00）
 *   - 读 BAR4 拿 I/O 基址，读 PORTSC1/PORTSC2 判断端口上有没有设备、是否已 enable
 *   - 每 500ms 轮询一次 PORTSC，插拔时更新状态并写系统日志（即插即用的"事件"部分）
 * 设备级枚举（GET_DESCRIPTOR / 类驱动 / U 盘文件系统）还没做，见 README 的说明。
 */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define USB_MAXPORT	8

static int usb_iobase = 0;
static int usb_ok = 0;
static int usb_nports = 0;
static unsigned int usb_portsc[USB_MAXPORT];	/* 上次读到的 PORTSC */
static unsigned int usb_prev[USB_MAXPORT];
static int usb_attach[USB_MAXPORT];			/* 0 空 / 1 有设备 / 2 已 enable */
static int usb_events = 0;					/* 插拔事件计数 */

static unsigned int usb_in16(int reg)
{
	return (unsigned int) io_in16(usb_iobase + reg);
}

static void usb_port_reset(int i);

/* 在 PCI 总线上找 UHCI，返回 I/O 基址（找不到返回 0） */
static int usb_find(void)
{
	unsigned int i, dev, fn, id, cls, bar4;

	for (dev = 0; dev < 32; dev++) {
		for (fn = 0; fn < 8; fn++) {
			id = pci_cfg_read(dev, fn, 0x00);
			if ((id & 0xffff) == 0xffff || (id & 0xffff) == 0) {
				continue;
			}
			i = id & 0xffff;					/* vendor */
			id = id >> 16;						/* device */
			/* 8086:7020 = PIIX3 UHCI；8086:7112 = PIIX4 UHCI */
			if (i == 0x8086 && (id == 0x7020 || id == 0x7112 || id == 0x2934 || id == 0x2938)) {
				bar4 = pci_cfg_read(dev, fn, 0x20);
				return (int) (bar4 & 0xffffe0);
			}
			/* 通用：class 0x0c / subclass 0x03 / prog-if 0x00 就是 UHCI */
			cls = pci_cfg_read(dev, fn, 0x08);
			if (((cls >> 24) & 0xff) == 0x0c && ((cls >> 16) & 0xff) == 0x03 &&
					((cls >> 8) & 0xff) == 0x00) {
				bar4 = pci_cfg_read(dev, fn, 0x20);
				if ((bar4 & 0x1) != 0) {
					return (int) (bar4 & 0xffffe0);
				}
			}
		}
	}
	return 0;
}

int usb_init(void)
{
	int i;

	usb_iobase = usb_find();
	if (usb_iobase == 0) {
		usb_ok = 0;
		dbg_str("usb: no UHCI controller\r\n");
		return -1;
	}
	usb_ok = 1;
	/* PIIX3/PIIX4 都是 2 个端口；PORTSC1=0x10, PORTSC2=0x12 */
	usb_nports = 2;
	if (usb_nports > USB_MAXPORT) {
		usb_nports = USB_MAXPORT;
	}
	for (i = 0; i < usb_nports; i++) {
		usb_portsc[i] = usb_in16(0x10 + i * 2);
		usb_port_reset(i);					/* 插着但没使能的端口，复位拉起来 */
		usb_portsc[i] = usb_in16(0x10 + i * 2);
		usb_prev[i] = usb_portsc[i];
		usb_attach[i] = (usb_portsc[i] & 0x01) ? ((usb_portsc[i] & 0x04) ? 2 : 1) : 0;
	}
	dbg_str("usb: UHCI io=");
	dbg_hex((unsigned int) usb_iobase);
	dbg_str(" ports=");
	dbg_dec(usb_nports);
	dbg_str("\r\n");
	for (i = 0; i < usb_nports; i++) {
		dbg_str("usb: port");
		dbg_dec(i + 1);
		dbg_str(" init PORTSC=");
		dbg_hex(usb_portsc[i]);
		dbg_str(usb_attach[i] ? " device attached\r\n" : " empty\r\n");
	}
	return 0;
}

int usb_ready(void)
{
	return usb_ok;
}

int usb_io(void)
{
	return usb_iobase;
}

int usb_ports(void)
{
	return usb_nports;
}

/* 端口状态：0 空 / 1 有设备未使能 / 2 已使能 */
int usb_port_state(int i)
{
	if (i < 0 || i >= usb_nports) {
		return -1;
	}
	return usb_attach[i];
}

unsigned int usb_port_reg(int i)
{
	if (i < 0 || i >= usb_nports) {
		return 0;
	}
	return usb_portsc[i];
}

int usb_event_count(void)
{
	return usb_events;
}

/* 端口复位 + 使能：把"插上了但没 enable"的端口拉起来（UHCI 标准流程） */
static void usb_port_reset(int i)
{
	int reg = 0x10 + i * 2;
	unsigned int v;
	long k;

	v = usb_in16(reg);
	if ((v & 0x01) == 0) {
		return;						/* 空口 */
	}
	if ((v & 0x04) != 0) {
		return;						/* 已经 enable */
	}
	io_out16(usb_iobase + reg, (v & 0x0ffe) | 0x0200);	/* 置 PR 开始复位 */
	for (k = 0; k < 400000; k++) {				/* 等 PR 自动清零（约 10ms） */
		v = usb_in16(reg);
		if ((v & 0x0200) == 0) {
			break;
		}
	}
	io_out16(usb_iobase + reg, (v & 0x0ffe) & ~0x0200);
	v = usb_in16(reg);
	if ((v & 0x0001) != 0 && (v & 0x0100) == 0 && (v & 0x0004) == 0) {
		/* UHCI 复位后要软件自己置 PED 才算 enable（低速设备靠 LSDA，不置 PED） */
		io_out16(usb_iobase + reg, (v & 0x0ffe) | 0x0004);
		v = usb_in16(reg);
	}
	usb_portsc[i] = v;
	return;
}

/* 轮询（主循环里每 500ms 调一次）：发现插拔就更新状态 + 写日志 */
void usb_poll(void)
{
	char s[80];
	int i;
	unsigned int v;

	if (usb_ok == 0) {
		return;
	}
	for (i = 0; i < usb_nports; i++) {
		v = usb_in16(0x10 + i * 2);
		if ((v & 0x01) != 0 && (v & 0x04) == 0) {
			usb_port_reset(i);			/* 新插上的设备：复位 + 使能 */
			v = usb_in16(0x10 + i * 2);
		}
		usb_portsc[i] = v;
		if ((v & 0x01) != 0) {
			usb_attach[i] = (v & 0x04) ? 2 : 1;
		} else {
			usb_attach[i] = 0;
		}
		if ((v & 0x01) != (usb_prev[i] & 0x01)) {
			usb_events++;
			if ((v & 0x01) != 0) {
				sprintf(s, "usb: port%d device attached (%s)", i + 1,
						(v & 0x04) ? "enabled" : "not enabled");
			} else {
				sprintf(s, "usb: port%d device removed", i + 1);
			}
			log_put(s);
			dbg_str(s);
			dbg_str("\r\n");
		}
		usb_prev[i] = v;
	}
	return;
}

void cmd_usb(struct CONSOLE *cons)
{
	char s[110];
	int i;

	if (usb_ok == 0) {
		cons_putstr0(cons, "usb: no UHCI host controller found on PCI bus.\n");
		cons_newline(cons);
		return;
	}
	sprintf(s, "UHCI host controller @ io %x, %d port(s), %d hotplug event(s)\n",
			usb_iobase, usb_nports, usb_events);
	cons_putstr0(cons, s);
	for (i = 0; i < usb_nports; i++) {
		sprintf(s, "  port%d: PORTSC=%04x  %s\n", i + 1, usb_portsc[i],
				usb_attach[i] == 2 ? "device enabled" :
				usb_attach[i] == 1 ? "device attached" : "empty");
		cons_putstr0(cons, s);
	}
	cons_newline(cons);
	return;
}

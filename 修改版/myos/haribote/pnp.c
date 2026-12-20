/* pnp.c : PCI 总线枚举 + 驱动匹配（即插即用的探测部分） */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

struct PCIDEV {
	unsigned int bus, dev, fn;
	unsigned int vid, did;
	unsigned int cls, sub, prg;
	unsigned int bar0;
};

struct PCINAME {
	unsigned int vid, did;
	char *name;
	char *drv;
};

static struct PCINAME pnp_names[] = {
	{ 0x8086, 0x1237, "i440FX host bridge",     "chipset" },
	{ 0x8086, 0x7000, "PIIX3 ISA bridge",       "chipset" },
	{ 0x8086, 0x7010, "PIIX3 IDE controller",   "ata"     },
	{ 0x8086, 0x7020, "PIIX3 USB (UHCI)",       "-"       },
	{ 0x8086, 0x7111, "PIIX4 ACPI PM",          "acpi"    },
	{ 0x8086, 0x7113, "PIIX4 power mgmt",       "acpi"    },
	{ 0x1234, 0x1111, "Bochs VBE VGA",          "vga"     },
	{ 0x15ad, 0x0405, "VMware SVGA II",         "vga"     },
	{ 0x15ad, 0x0710, "VMware SVGA (legacy)",   "vga"     },
	{ 0x10ec, 0x8139, "Realtek RTL8139 NIC",    "net"     },
	{ 0x8086, 0x100e, "Intel 82540EM NIC",      "net"     },
	{ 0x8086, 0x2415, "Intel AC97 audio",       "sound"   },
	{ 0x8086, 0x2668, "Intel HDA audio",        "sound"   },
	{ 0x1af4, 0x1000, "virtio-net",             "net"     },
	{ 0x1af4, 0x1001, "virtio-block",           "ata"     },
	{ 0x8086, 0x29c0, "Q35 host bridge",        "chipset" },
	{ 0x8086, 0x2918, "ICH9 LPC bridge",        "chipset" },
	{ 0x8086, 0x2922, "ICH9 AHCI SATA",         "ata"     },
	{ 0x8086, 0x2930, "ICH9 SMBus",             "-"       },
	{ 0x8086, 0x2934, "ICH9 USB (UHCI)",        "-"       },
	{ 0x8086, 0x293a, "ICH9 USB2 (EHCI)",       "-"       },
	{ 0x8086, 0x293e, "ICH9 HDA audio",         "sound"   },
	{ 0x1b36, 0x000d, "QXL VGA",                "vga"     },
	{ 0x1b36, 0x0001, "QEMU PCI-PCI bridge",    "bridge"  }
};
#define PNP_NN		(int) (sizeof(pnp_names) / sizeof(pnp_names[0]))

static struct PCIDEV pnp_dev[48];
static int pnp_ndev = 0;

static unsigned int pci_rd(unsigned int bus, unsigned int dev,
		unsigned int fn, unsigned int off)
{
	io_out32(0x0cf8, 0x80000000U | (bus << 16) | (dev << 11) | (fn << 8) | (off & 0xfc));
	return (unsigned int) io_in32(0x0cfc);
}

/* 给别的驱动（如 usb.c）用的总线 0 配置空间读 */
unsigned int pci_cfg_read(int dev, int fn, int off)
{
	return pci_rd(0, (unsigned int) dev, (unsigned int) fn, (unsigned int) off);
}

static void pnp_name(struct PCIDEV *d, char **pname, char **pdrv)
{
	int i;

	for (i = 0; i < PNP_NN; i++) {
		if (pnp_names[i].vid == d->vid && pnp_names[i].did == d->did) {
			*pname = pnp_names[i].name;
			*pdrv = pnp_names[i].drv;
			return;
		}
	}
	*pname = "unknown device";
	*pdrv = "-";
	return;
}

/* 扫描 bus0，填 pnp_dev[]，返回设备数 */
int pnp_scan(void)
{
	unsigned int dev, fn, id;
	struct PCIDEV *d;

	pnp_ndev = 0;
	for (dev = 0; dev < 32; dev++) {
		for (fn = 0; fn < 8; fn++) {
			id = pci_rd(0, dev, fn, 0x00);
			if ((id & 0xffff) == 0xffff || (id & 0xffff) == 0) {
				continue;
			}
			if (pnp_ndev >= 48) {
				return pnp_ndev;
			}
			d = &pnp_dev[pnp_ndev++];
			d->bus = 0;
			d->dev = dev;
			d->fn = fn;
			d->vid = id & 0xffff;
			d->did = (id >> 16) & 0xffff;
			id = pci_rd(0, dev, fn, 0x08);
			d->prg = (id >> 8) & 0xff;
			d->sub = (id >> 16) & 0xff;
			d->cls = (id >> 24) & 0xff;
			d->bar0 = pci_rd(0, dev, fn, 0x10);
			if (fn == 0) {
				id = pci_rd(0, dev, fn, 0x0c);
				if ((id & 0x00800000) == 0) {
					break;				/* 单功能设备 */
				}
			}
		}
	}
	return pnp_ndev;
}

int pnp_count(void)
{
	return pnp_ndev;
}

/* 串口诊断：枚举 class 0x03 显示控制器，打印 VID:DID / BAR0（排查 VMware 花屏用） */
void pnp_diag_gpu(void)
{
	char s[96];
	int i;

	pnp_scan();
	for (i = 0; i < pnp_ndev; i++) {
		struct PCIDEV *d = &pnp_dev[i];
		if (d->cls == 0x03) {
			sprintf(s, "GPU %04x:%04x cls=%02x bar0=%08x\r\n",
					d->vid, d->did, d->cls, d->bar0);
			ndbg(s);
		}
	}
	return;
}

void cmd_lspci(struct CONSOLE *cons)
{	char s[110], *nm, *drv;
	int i, bound = 0;

	pnp_scan();
	cons_putstr0(cons, "PCI devices (plug and play enumeration):\n");
	cons_putstr0(cons, "ADDR    VEND:DEV  CLASS  DRIVER   NAME\n");
	for (i = 0; i < pnp_ndev; i++) {
		pnp_name(&pnp_dev[i], &nm, &drv);
		if (drv[0] != '-') {
			bound++;
		}
		sprintf(s, "%02x:%02x.%x  %04x:%04x %02x:%02x  %-8s %s\n",
				pnp_dev[i].bus, pnp_dev[i].dev, pnp_dev[i].fn,
				pnp_dev[i].vid, pnp_dev[i].did,
				pnp_dev[i].cls, pnp_dev[i].sub, drv, nm);
		cons_putstr0(cons, s);
	}
	sprintf(s, "total %d device(s), %d with a driver bound\n", pnp_ndev, bound);
	cons_putstr0(cons, s);
	cons_newline(cons);
	return;
}

import io

src = r'''
#include "bootpack.h"

/* 驱动注册表：PCI 设备 ID -> 内置驱动名 */
struct DRVREG {
	unsigned int id;
	char *name;
	int kind;
	int state;
};

static struct DRVREG drvreg_tab[] = {
	{0x813910ec, "rtl8139", 1, 0},
	{0x100e8086, "e1000",   1, 0},
	{0x11111234, "vga-std", 2, 0},
	{0x70108086, "ata-piix", 3, 0},
	{0x12378086, "hda",     4, 0},
	{0x24158086, "ac97",    4, 0},
	{0x70208086, "uhci",    5, 0},
	{0x1e318086, "ehci",    5, 0},
	{0x29348086, "ich9-smb", 6, 0},
	{0, 0, 0, 0}
};

static int drvreg_ok = 0, drvreg_bound = 0;

void drvreg_scan(void)
{
	int i, n = pci_count();
	unsigned int id, cls, bsf;
	struct DRVREG *d;
	drvreg_bound = 0;
	for (i = 0; drvreg_tab[i].id != 0; i++) drvreg_tab[i].state = 0;
	for (i = 0; i < n; i++) {
		pci_get(i, &id, &cls, &bsf);
		for (d = drvreg_tab; d->id != 0; d++) {
			if (d->id == id) {
				d->state = 1;
				drvreg_bound++;
				break;
			}
		}
	}
	drvreg_ok = 1;
}

int drvreg_count(void)
{
	int i;
	if (!drvreg_ok) drvreg_scan();
	for (i = 0; drvreg_tab[i].id != 0; i++) ;
	return i;
}

char *drvreg_name(int i, int *state)
{
	if (!drvreg_ok) drvreg_scan();
	*state = drvreg_tab[i].state;
	return drvreg_tab[i].name;
}

void drvreg_hex(char *d, unsigned int v)
{
	static char *hx = "0123456789ABCDEF";
	int i;
	for (i = 0; i < 8; i++) d[i] = hx[(v >> ((7 - i) * 4)) & 15];
	d[8] = 0;
}

int drvreg_bound_count(void)
{
	if (!drvreg_ok) drvreg_scan();
	return drvreg_bound;
}
'''
io.open(r'E:\OSDev\myos\haribote\drvreg.c', 'w', encoding='gbk', newline='\r\n').write(src)

p = r'E:\OSDev\myos\haribote\Makefile'
b = io.open(p, 'rb').read()
b = b.replace(b'dispset.obj drv.obj pci.obj', b'dispset.obj drv.obj pci.obj drvreg.obj', 1)
io.open(p, 'wb').write(b)

p = r'E:\OSDev\myos\haribote\bootpack.h'
b = io.open(p, 'rb').read()
if b'drvreg_scan' not in b:
    b += (b'\r\nvoid drvreg_scan(void);\r\nint drvreg_count(void);\r\n'
          b'char *drvreg_name(int i, int *state);\r\n'
          b'void drvreg_hex(char *d, unsigned int v);\r\nint drvreg_bound_count(void);\r\n')
io.open(p, 'wb').write(b)

p = r'E:\OSDev\myos\haribote\console.c'
b = io.open(p, 'rb').read()
anchor = b'} else if (strcmp(cmdline, "pci") == 0 || strcmp(cmdline, "lspci") == 0) {'
new = (b'} else if (strcmp(cmdline, "drvlist") == 0 || strcmp(cmdline, "drivers") == 0) {\r\n'
       b'\t\tint di, dn = drvreg_count(), dst;\r\n'
       b'\t\tchar dh[16];\r\n'
       b'\t\tcons_putstr0(cons, "Driver registry:");\r\n'
       b'\t\tcons_newline(cons);\r\n'
       b'\t\tfor (di = 0; di < dn; di++) {\r\n'
       b'\t\t\tcons_putstr0(cons, "  ");\r\n'
       b'\t\t\tcons_putstr0(cons, drvreg_name(di, &dst));\r\n'
       b'\t\t\tcons_putstr0(cons, dst ? "  [bound]" : "  [-     ]");\r\n'
       b'\t\t\tcons_newline(cons);\r\n'
       b'\t\t}\r\n')
assert anchor in b, 'anchor'
b = b.replace(anchor, new + anchor, 1)
io.open(p, 'wb').write(b)
print('drvreg ok')

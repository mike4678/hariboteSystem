
#include "bootpack.h"

#define PCI_ADDR 0x0cf8
#define PCI_DATA 0x0cfc

static unsigned int pci_base[64];
static unsigned int pci_id[64];
static unsigned int pci_cls[64];
static int pci_n = 0, pci_done = 0;

static unsigned int pci_cfg(unsigned int bsf, int off)
{
	unsigned int a = 0x80000000 | (bsf & 0xffff00) | ((bsf & 0xff) << 8) | (off & 0xfc);
	io_out32(PCI_ADDR, a);
	return io_in32(PCI_DATA);
}

void pci_scan(void)
{
	int bus, slot, fun, hdr;
	unsigned int v, bsf;
	pci_n = 0;
	for (bus = 0; bus < 8 && pci_n < 64; bus++) {
		for (slot = 0; slot < 32 && pci_n < 64; slot++) {
			bsf = ((unsigned int) bus << 16) | ((unsigned int) slot << 11);
			v = pci_cfg(bsf, 0);
			if ((v & 0xffff) == 0xffff) continue;
			for (fun = 0; fun < 8 && pci_n < 64; fun++) {
				bsf = ((unsigned int) bus << 16) | ((unsigned int) slot << 11) | ((unsigned int) fun << 8);
				v = pci_cfg(bsf, 0);
				if ((v & 0xffff) == 0xffff) continue;
				pci_id[pci_n] = v;
				pci_cls[pci_n] = pci_cfg(bsf, 8);
				pci_base[pci_n] = bsf;
				pci_n++;
				hdr = (pci_cfg(bsf, 0x0c) >> 16) & 0xff;
				if ((hdr & 0x80) == 0) break;
			}
		}
	}
	pci_done = 1;
}

int pci_count(void)
{
	if (!pci_done) pci_scan();
	return pci_n;
}

int pci_get(int i, unsigned int *id, unsigned int *cls, unsigned int *bsf)
{
	if (!pci_done) pci_scan();
	if (i < 0 || i >= pci_n) return -1;
	*id = pci_id[i];
	*cls = pci_cls[i];
	*bsf = pci_base[i];
	return 0;
}

void pci_cfg_write(int i, int off, unsigned int v)
{
	unsigned int bsf;

	if (!pci_done) pci_scan();
	if (i < 0 || i >= pci_n) return;
	bsf = pci_base[i];
	io_out32(PCI_ADDR, 0x80000000 | (bsf & 0xffff00) | ((bsf & 0xff) << 8) | (off & 0xfc));
	io_out32(PCI_DATA, v);
	return;
}

unsigned int pci_cfg_reg(int i, int off)
{
	if (!pci_done) pci_scan();
	if (i < 0 || i >= pci_n) return 0;
	return pci_cfg(pci_base[i], off);
}

void pci_hex(char *d, unsigned int v, int n)
{
	int i;
	static char *hx = "0123456789ABCDEF";
	for (i = 0; i < n; i++) d[i] = hx[(v >> ((n - 1 - i) * 4)) & 15];
	d[n] = 0;
}

char *pci_classname(unsigned int cls)
{
	int c = (int) ((cls >> 24) & 0xff);
	int s = (int) ((cls >> 16) & 0xff);
	if (c == 0x01) {
		if (s == 0x01) return "IDE controller";
		if (s == 0x06) return "SATA/AHCI controller";
		if (s == 0x08) return "NVMe controller";
		return "Storage controller";
	}
	if (c == 0x02) return "Network controller";
	if (c == 0x03) return "Display controller";
	if (c == 0x04) return "Multimedia audio";
	if (c == 0x06) return "Bridge";
	if (c == 0x0c) {
		if (s == 0x03) return "USB controller";
		return "Serial bus controller";
	}
	if (c == 0x0d) return "Wireless controller";
	return "Unknown device";
}

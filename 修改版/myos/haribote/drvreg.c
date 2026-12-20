/* drvreg.c : 内核驱动模块登记 / 绑定 / 动态装载框架（#11 前置）
 *
 *  - 内置模块表：PCI Vendor:Device ID 与模块名、类别、probe 钩子。
 *  - 启动扫描时枚举 PCI，按 ID 绑定模块（state=1），必要时回调 probe。
 *  - 动态槽位：留给从磁盘 `.sys` 映像装载的外部模块（见 drvreg_load_sys）。
 */
#include "bootpack.h"
#include <string.h>

enum { DRV_NET = 1, DRV_VIDEO = 2, DRV_STORAGE = 3, DRV_AUDIO = 4, DRV_USB = 5, DRV_BUS = 6 };

#define DRVMOD_MAX 16

struct DRVMOD {
	unsigned int id;		/* PCI VID:DID；0 = 空闲槽 */
	char name[16];
	int kind;
	int state;			/* 0 未绑定 / 1 已绑定 */
	int (*probe)(unsigned int bsf, unsigned int cls);
};

static struct DRVMOD drvmod[DRVMOD_MAX];
static int drvmod_n = 0;
static int drvreg_ok = 0, drvreg_bound = 0;

/* 内置模块（probe 钩子当前留空：真实初始化已在 net.c / ata.c / sound.c 等硬件层完成） */
static const struct DRVMOD builtin[] = {
	{0x813910ec, "rtl8139",  DRV_NET,     0, 0},
	{0x100e8086, "e1000",    DRV_NET,     0, 0},
	{0x11111234, "vga-std",  DRV_VIDEO,   0, 0},
	{0x70108086, "ata-piix", DRV_STORAGE, 0, 0},
	{0x12378086, "hda",      DRV_AUDIO,   0, 0},
	{0x24158086, "ac97",     DRV_AUDIO,   0, 0},
	{0x70208086, "uhci",     DRV_USB,     0, 0},
	{0x1e318086, "ehci",     DRV_USB,     0, 0},
	{0x29348086, "ich9-smb", DRV_BUS,     0, 0},
	{0, "", 0, 0, 0}
};

/* .sys 磁盘映像模块头（内存布局）：
 *   u32 magic; u32 size; char name[16]; u32 kind; u32 entry;
 */
#define DRVSYS_MAGIC	0x53595344	/* "DSYS" */
struct DRVSYS_HDR {
	unsigned int magic;
	unsigned int size;
	char name[16];
	unsigned int kind;
	unsigned int entry;
};

static void drvmod_init(void)
{
	int i;
	if (drvreg_ok) {
		return;
	}
	drvmod_n = 0;
	for (i = 0; builtin[i].id != 0 && drvmod_n < DRVMOD_MAX; i++) {
		drvmod[drvmod_n] = builtin[i];
		drvmod_n++;
	}
	drvreg_ok = 1;
}

void drvreg_scan(void)
{
	int i, n = pci_count();
	unsigned int id, cls, bsf;
	struct DRVMOD *d;

	drvmod_init();
	drvreg_bound = 0;
	for (i = 0; i < drvmod_n; i++) {
		drvmod[i].state = 0;
	}
	for (i = 0; i < n; i++) {
		pci_get(i, &id, &cls, &bsf);
		for (d = drvmod; d < drvmod + drvmod_n; d++) {
			if (d->id == id) {
				d->state = 1;
				if (d->probe != 0) {
					d->probe(bsf, cls);
				}
				drvreg_bound++;
				break;
			}
		}
	}
}

int drvreg_count(void)
{
	drvmod_init();
	return drvmod_n;
}

char *drvreg_name(int i, int *state)
{
	drvmod_init();
	*state = drvmod[i].state;
	return drvmod[i].name;
}

int drvreg_kind(int i)
{
	drvmod_init();
	return drvmod[i].kind;
}

char *drvreg_kind_name(int kind)
{
	switch (kind) {
	case DRV_NET:		return "Network";
	case DRV_VIDEO:		return "Display";
	case DRV_STORAGE:	return "Storage";
	case DRV_AUDIO:		return "Audio";
	case DRV_USB:		return "USB";
	case DRV_BUS:		return "Bus";
	}
	return "Other";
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

/* 从磁盘 .sys 映像装载一个外部模块到空槽位。
 * 返回槽位索引（>=0）；-1 映像非法 / 无空槽。 */
int drvreg_load_sys(char *img, int size)
{
	struct DRVSYS_HDR *h;
	int i;

	drvmod_init();
	if (img == 0 || size < (int) sizeof(struct DRVSYS_HDR)) {
		return -1;
	}
	h = (struct DRVSYS_HDR *) img;
	if (h->magic != DRVSYS_MAGIC) {
		return -1;
	}
	for (i = 0; i < drvmod_n; i++) {
		if (drvmod[i].id == 0) {
			break;
		}
	}
	if (i >= DRVMOD_MAX) {
		return -1;
	}
	drvmod[i].id = 0;			/* 外部模块不按 PCI ID 绑定 */
	strncpy(drvmod[i].name, h->name, 15);
	drvmod[i].name[15] = 0;
	drvmod[i].kind = (int) h->kind;
	drvmod[i].state = 1;
	drvmod[i].probe = 0;
	if (i == drvmod_n) {
		drvmod_n++;
	}
	return i;
}

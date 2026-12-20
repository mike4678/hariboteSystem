/* MyOS 弹出菜单（右键菜单）
 *  - 桌面右键、文件管理器列表区右键都用这一套
 *  - 自己占一个 sheet，点外面就消失
 *  - owner == 0 ：内核（桌面）自己处理
 *    owner != 0 ：把 0x2005 + id 两条消息送进该窗口的任务
 */

#include "bootpack.h"

#define MN_MAX		10
#define MN_IH		22
#define MN_WMAX		240
#define MN_HMAX		(MN_MAX * MN_IH + 8)

static struct SHEET *mn_sht = 0;
static unsigned char *mn_buf = 0;
static int mn_vis = 0;
static int mn_n = 0;
static char *mn_item[MN_MAX];
static int mn_id[MN_MAX];
static struct SHEET *mn_owner = 0;
static int mn_w = 120, mn_h = 40;

static void mn_draw(void)
{
	int i, y;
	unsigned char *b = mn_buf;

	boxfill8(b, mn_w, COL8_ffffff, 0, 0, mn_w - 1, mn_h - 1);
	boxfill8(b, mn_w, COL8_848484, 0, 0, mn_w - 1, 0);
	boxfill8(b, mn_w, COL8_848484, 0, 0, 0, mn_h - 1);
	boxfill8(b, mn_w, COL8_000000, mn_w - 1, 0, mn_w - 1, mn_h - 1);
	boxfill8(b, mn_w, COL8_000000, 0, mn_h - 1, mn_w - 1, mn_h - 1);
	for (i = 0; i < mn_n; i++) {
		y = 4 + i * MN_IH;
		/* 左侧小方块图示 */
		boxfill8(b, mn_w, COL8_c6c6c6, 6, y + 4, 17, y + 15);
		boxfill8(b, mn_w, COL8_ffffff, 7, y + 5, 16, y + 14);
		boxfill8(b, mn_w, COL8_0080ff, 9, y + 7, 14, y + 12);
		putcn8_asc(b, mn_w, 24, y + 2, COL8_000000, mn_item[i]);
		if (i != mn_n - 1) {
			boxfill8(b, mn_w, COL8_c6c6c6, 6, y + MN_IH - 2, mn_w - 7, y + MN_IH - 2);
		}
	}
	return;
}

void menu_pop(int x, int y, char **items, int *ids, int n, struct SHEET *owner)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int i, w = 110, tw;

	if (mn_sht == 0) {
		mn_sht = sheet_alloc(shtctl);
		if (mn_sht == 0) {
			return;
		}
		mn_buf = (unsigned char *) memman_alloc_4k(memman, MN_WMAX * MN_HMAX * 4);
		if (mn_buf == 0) {
			return;
		}
	}
	mn_n = (n > MN_MAX) ? MN_MAX : n;
	for (i = 0; i < mn_n; i++) {
		mn_item[i] = items[i];
		mn_id[i] = ids[i];
		tw = cn_strwidth(items[i]) + 46;
		if (tw > w) {
			w = tw;
		}
	}
	if (w > MN_WMAX) {
		w = MN_WMAX;
	}
	mn_w = w;
	mn_h = mn_n * MN_IH + 8;
	mn_owner = owner;

	/* 保证整个菜单在屏幕内 */
	if (x + mn_w > binfo->scrnx) {
		x = binfo->scrnx - mn_w;
	}
	if (y + mn_h > binfo->scrny) {
		y = binfo->scrny - mn_h;
	}
	if (x < 0) x = 0;
	if (y < 0) y = 0;

	if (mn_vis != 0) {
		sheet_updown(mn_sht, -1);
	}
	sheet_setbuf(mn_sht, mn_buf, mn_w, mn_h, -1);
	mn_draw();
	sheet_slide(mn_sht, x, y);
	sheet_updown(mn_sht, shtctl->top);	/* always above every window */
	mn_vis = 1;
	return;
}

void menu_close(void)
{
	if (mn_vis == 0) {
		return;
	}
	sheet_updown(mn_sht, -1);
	mn_vis = 0;
	return;
}

int menu_visible(void)
{
	return mn_vis;
}

/* 点在菜单上就执行并返回 1；点在菜单外关闭菜单并返回 0 */
int menu_pick(int mx, int my)
{
	int x, y, i, id;
	struct SHEET *owner;

	if (mn_vis == 0) {
		return 0;
	}
	x = mx - mn_sht->vx0;
	y = my - mn_sht->vy0;
	if (x < 0 || x >= mn_w || y < 0 || y >= mn_h) {
		menu_close();
		return 0;
	}
	i = (y - 4) / MN_IH;
	id = 0;
	if (i >= 0 && i < mn_n) {
		id = mn_id[i];
	}
	owner = mn_owner;
	menu_close();
	if (id == 0) {
		return 1;
	}
	if (owner == 0) {
		desktop_menu_action(id);
	} else if (owner->flags != 0 && owner->task != 0) {
		io_cli();
		fifo32_put(&owner->task->fifo, 0x2005);
		fifo32_put(&owner->task->fifo, id);
		io_sti();
	}
	return 1;
}

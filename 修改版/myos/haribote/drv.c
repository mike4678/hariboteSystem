/* drv.c : 盘符管理（给分区绑定 C:/D:/... 并写入注册表） */
#include "bootpack.h"

#define DV_W	430
#define DV_H	320
#define DV_RH	22
#define DV_ROWS	7
#define DV_TOP	64

#define U2_CLICK	0x2000
#define U2_UP		0x1048
#define U2_DOWN		0x1050
#define U2_CLOSE	4
#define U2_LANG		0x3000
#define WG_REDRAW	0x2003

/* 第 i 个分区的盘符：注册表 DRV<i> 里存字母，没有就默认 C/D/E... */
int drv_letter(int i, char *buf)
{
	char key[8], v[4];
	char *p;

	key[0] = 'D';
	key[1] = 'R';
	key[2] = 'V';
	key[3] = (char) ('0' + (i % 10));
	key[4] = 0;
	v[0] = 0;
	p = reg_get(key);
	if (p != 0) {
		v[0] = p[0];
	}
	if (v[0] < 'A' || v[0] > 'Z') {
		v[0] = (char) ('C' + i);
	}
	buf[0] = v[0];
	buf[1] = ':';
	buf[2] = 0;
	return (int) v[0];
}

/* optical drive letter: registry "CDL" (default E:) */
int drv_cd_letter(char *buf)
{
	char *p = reg_get("CDL");
	char v = 'E';

	if (p != 0 && p[0] >= 'A' && p[0] <= 'Z') {
		v = p[0];
	} else if (p != 0 && p[0] >= 'a' && p[0] <= 'z') {
		v = (char) (p[0] - 'a' + 'A');
	}
	buf[0] = v;
	buf[1] = ':';
	buf[2] = 0;
	return (int) v;
}

int drv_set(int i, int ch)
{
	char key[8], v[3];

	if (ch >= 'a' && ch <= 'z') {
		ch = ch - 'a' + 'A';
	}
	if (ch < 'A' || ch > 'Z') {
		return -1;
	}
	key[0] = 'D';
	key[1] = 'R';
	key[2] = 'V';
	key[3] = (char) ('0' + (i % 10));
	key[4] = 0;
	v[0] = (char) ch;
	v[1] = 0;
	reg_set(key, v);
	reg_save();
	return 0;
}

static void dv_tx(struct SHEET *sht, int x, int y, int fg, int bg, char *s)
{
	putcn8_asc_sht(sht, x, y, fg, bg, s, cn_strwidth(s));
	return;
}

static char *dv_num(unsigned int v, char *b)
{
	int i = 0, j, t;
	if (v == 0) { b[0] = '0'; b[1] = 0; return b; }
	while (v > 0 && i < 10) { b[i] = (char) ('0' + v % 10); v = v / 10; i++; }
	b[i] = 0;
	for (j = 0; j < i / 2; j++) { t = b[j]; b[j] = b[i - 1 - j]; b[i - 1 - j] = (char) t; }
	return b;
}

struct DVDATA {
	struct SHEET *sht;
	int sel;
	int edit;
	int err;
};

static void dv_draw(struct DVDATA *d)
{
	struct SHEET *sht = d->sht;
	struct PART *p;
	char s[96], t[16], lt[4];
	int i, y, n;

	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 24, DV_W - 1, DV_H - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, DV_W - 9, DV_H - 60);
	dv_tx(sht, 14, 30, COL8_000000, COL8_ffffff, "给分区分配盘符（和 Windows 一样 C:/D:/E:…）");
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, 50, DV_W - 9, 51);

	n = part_count();
	for (i = 0; i < DV_ROWS; i++) {
		if (i >= n) {
			break;
		}
		p = part_get(i);
		y = DV_TOP + i * DV_RH;
		drv_letter(i, lt);
		s[0] = 0;
		uicat(s, lt);
		uicat(s, "   分区 ");
		t[0] = (char) ('0' + (i + 1));
		t[1] = 0;
		uicat(s, t);
		uicat(s, "   ");
		uicat(s, part_typename(i));
		uicat(s, "   ");
		uicat(s, dv_num((unsigned int) ((p->sectors / 2048) > 0 ? (p->sectors / 2048) : 1), t));
		uicat(s, " MB");
		if (i == d->sel) {
			boxfill8(sht->buf, sht->bxsize, COL8_000080, 9, y - 2, DV_W - 10, y + DV_RH - 4);
			dv_tx(sht, 18, y, COL8_ffffff, COL8_000080, s);
		} else {
			dv_tx(sht, 18, y, COL8_000000, COL8_ffffff, s);
		}
	}

	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, DV_H - 58, DV_W - 9, DV_H - 30);
	if (d->edit != 0) {
		dv_tx(sht, 14, DV_H - 52, COL8_000000, COL8_c6c6c6, "输入新盘符字母（A-Z）后回车：_");
	} else if (d->err != 0) {
		dv_tx(sht, 14, DV_H - 52, 0xFFC00000, COL8_c6c6c6, "盘符无效，请输入 A-Z 的字母");
	} else {
		dv_tx(sht, 14, DV_H - 52, COL8_3c3c3c, COL8_c6c6c6, "↑↓ 选择分区   L 或回车 改盘符   Esc 关闭");
	}
	dv_tx(sht, 14, DV_H - 26, COL8_3c3c3c, COL8_c6c6c6,
			"盘符保存在 REG.DAT，重启后仍然有效");
	sheet_refresh(sht, 0, 24, DV_W, DV_H);
	return;
}

void drv_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct DVDATA d;
	int msg, x, y, i;

	(void) dummy; (void) arg;
	d.sht = sht;
	d.sel = 0;
	d.edit = 0;
	d.err = 0;
	task->cons = 0;
	if (part_count() == 0) {
		part_scan();
	}
	dv_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == U2_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (y >= DV_TOP - 2 && y < DV_TOP + DV_ROWS * DV_RH) {
					i = (y - DV_TOP + 2) / DV_RH;
					if (i >= 0 && i < part_count()) {
						d.sel = i;
						d.edit = 0;
						d.err = 0;
						dv_draw(&d);
					}
				}
			} else if (msg == U2_DOWN) {
				if (d.sel < part_count() - 1) {
					d.sel++;
					dv_draw(&d);
				}
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					dv_draw(&d);
				}
			} else if (msg == U2_CLOSE) {
				gui_close_self(sht);
			} else if (msg == WG_REDRAW) {
				dv_draw(&d);
			} else if (msg == U2_LANG) {
				dv_draw(&d);
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (d.edit != 0) {
					if (i == 0x0a) {
						d.edit = 0;
						dv_draw(&d);
					} else if (i == 0x1b) {
						d.edit = 0;
						dv_draw(&d);
					} else if ((i >= 'a' && i <= 'z') || (i >= 'A' && i <= 'Z')) {
						if (drv_set(d.sel, i) == 0) {
							d.err = 0;
							d.edit = 0;
						} else {
							d.err = 1;
							d.edit = 0;
						}
						dv_draw(&d);
					}
					continue;
				}
				if (i == 0x1b) {
					gui_close_self(sht);
				} else if (i == 0x0a || i == 'l' || i == 'L') {
					d.edit = 1;
					d.err = 0;
					dv_draw(&d);
				}
			}
		}
	}
	return;
}

void ui_open_drv(void)
{
	struct TASK *task;
	gui_open((int) &drv_task, "磁盘盘符", DV_W, DV_H, 0, 0, &task);
	return;
}

/* MyOS 3.0 新增窗口：磁盘管理 / 日期和时间 / 控制面板 / 设备管理器 */

#include "bootpack.h"

#define U2_CLICK	0x2000
#define U2_MOVE		0x2001
#define U2_RELEASE	0x2002
#define U2_UP		0x1048
#define U2_DOWN		0x1050
#define U2_CLOSE	4
#define U2_LANG		0x3000

extern int sprintf(char *s, char *fmt, ...);

/* ---------- 通用绘制 ---------- */
static char nw_hex(int v);
static void tx(struct SHEET *s, int x, int y, int c, int b, char *str)
{
	int w = cn_strwidth(str);
	if (w <= 0) {
		w = 8;
	}
	boxfill8(s->buf, s->bxsize, b, x, y, x + w - 1, y + 15);
	putcn8_asc(s->buf, s->bxsize, x, y, c, str);
	return;
}

static void bigtx(unsigned char *v, int w, int x, int y, int col, int scale, char *str)
{
	extern char hankaku[4096];
	int i, px, py, bx, by, bits;

	for (i = 0; str[i] != 0; i++) {
		unsigned char *f = (unsigned char *) hankaku + ((unsigned char) str[i]) * 16;
		for (py = 0; py < 16; py++) {
			bits = f[py];
			for (px = 0; px < 8; px++) {
				if ((bits & (0x80 >> px)) != 0) {
					for (by = 0; by < scale; by++) {
						for (bx = 0; bx < scale; bx++) {
							v[(y + py * scale + by) * w + x + px * scale + bx] = col;
						}
					}
				}
			}
		}
		x += 8 * scale;
	}
	return;
}

/* 十进制转字符串（无前导零），返回长度 */
static int uistr(char *d, unsigned int v)
{
	char tmp[12];
	int n = 0, i = 0;

	if (v == 0) {
		d[0] = '0';
		d[1] = 0;
		return 1;
	}
	while (v > 0 && n < 11) {
		tmp[n++] = '0' + (v % 10);
		v /= 10;
	}
	while (n > 0) {
		d[i++] = tmp[--n];
	}
	d[i] = 0;
	return i;
}

/* 容量："128 MB" / "1.2 GB" */
static void szstr(char *d, unsigned int bytes)
{
	unsigned int mb = bytes / 1048576;
	int i;

	if (mb >= 10240) {					/* 10GB 以上显示整数 GB */
		i = uistr(d, mb / 1024);
		d[i++] = ' ';
		d[i++] = 'G';
		d[i++] = 'B';
		d[i] = 0;
		return;
	}
	if (mb >= 1000) {					/* 1GB~10GB 显示 x.xGB */
		i = uistr(d, mb / 1024);
		d[i++] = '.';
		d[i++] = '0' + (mb / 100) % 10;
		d[i++] = ' ';
		d[i++] = 'G';
		d[i++] = 'B';
		d[i] = 0;
		return;
	}
	i = uistr(d, mb);
	if (mb < 100 && mb > 0) {			/* 小于 100MB 顺带显示小数 */
		unsigned int frac = (bytes / 104857) % 10;
		if (frac != 0) {
			d[i++] = '.';
			d[i++] = '0' + frac;
		}
	}
	d[i++] = ' ';
	d[i++] = 'M';
	d[i++] = 'B';
	d[i] = 0;
	return;
}

static void btn3d(struct SHEET *s, int x0, int y0, int w, int h, char *label, int hot)
{
	int bg = hot ? RGB6(5, 3, 3) : COL8_c6c6c6;
	boxfill8(s->buf, s->bxsize, bg, x0, y0, x0 + w - 1, y0 + h - 1);
	boxfill8(s->buf, s->bxsize, hot ? RGB6(5, 4, 4) : COL8_ffffff, x0, y0, x0 + w - 1, y0);
	boxfill8(s->buf, s->bxsize, hot ? RGB6(5, 4, 4) : COL8_ffffff, x0, y0, x0, y0 + h - 1);
	boxfill8(s->buf, s->bxsize, hot ? RGB6(3, 1, 1) : COL8_848484, x0 + 1, y0 + h - 1, x0 + w - 1, y0 + h - 1);
	boxfill8(s->buf, s->bxsize, hot ? RGB6(3, 1, 1) : COL8_848484, x0 + w - 1, y0 + 1, x0 + w - 1, y0 + h - 1);
	tx(s, x0 + (w - cn_strwidth(label)) / 2, y0 + (h - 16) / 2, COL8_000000, bg, label);
	return;
}

/* 进度条 */
static void bar8(struct SHEET *s, int x0, int y0, int w, int h, int permille, int cf, int cb)
{
	int fw;
	boxfill8(s->buf, s->bxsize, COL8_848484, x0 - 1, y0 - 1, x0 + w, y0 + h);
	boxfill8(s->buf, s->bxsize, cb, x0, y0, x0 + w - 1, y0 + h - 1);
	fw = w * permille / 1000;
	if (fw > w) {
		fw = w;
	}
	if (fw > 0) {
		boxfill8(s->buf, s->bxsize, cf, x0, y0, x0 + fw - 1, y0 + h - 1);
	}
	return;
}

static int u2_dbl(int id, int *last, int *tick)
{
	int t = tick10_get();
	if (*last == id && t - *tick <= 35) {
		*last = -1;
		return 1;
	}
	*last = id;
	*tick = t;
	return 0;
}

/* ================= 磁盘管理 ================= */
#define DK_W	520
#define DK_H	384
#define DK_BAR_Y	46
#define DK_BAR_H	18
#define DK_HEAD_Y	92
#define DK_ROW_Y	108
#define DK_ROW_H	18
#define DK_DET_Y	192
#define DK_BT_Y		250
#define DK_BT_H		24
#define DK_ST_Y		288

struct DKDATA {
	struct SHEET *sht;
	int sel;
	int confirm;
	int ctick;
	char msg[96];
};

static void dk_msg(struct DKDATA *d, char *m)
{
	int i = 0;
	while (m[i] != 0 && i < 90) {
		d->msg[i] = m[i];
		i++;
	}
	d->msg[i] = 0;
	return;
}

static void dk_draw(struct DKDATA *d)
{
	struct SHEET *sht = d->sht;
	struct PART *p;
	unsigned int cap = disk_sectors();
	unsigned int st[4];
	int i, n, x, y, w, sw, col, mounted;
	char s[80], t[16];

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, DK_W - 9, DK_H - 26);
	n = part_count();

	/* 总容量 + 分区表类型 */
	tx(sht, 12, 28, COL8_000000, COL8_ffffff, L_DK_TOTAL);
	f32_stat(st);
	szstr(s, cap * 512);
	tx(sht, 22 + cn_strwidth(L_DK_TOTAL), 28, COL8_3c3c3c, COL8_ffffff, s);
	if (part_scheme() == 1) {
		tx(sht, DK_W - 96, 28, COL8_000080, COL8_ffffff, "GPT");
		if (part_gpt_ok()) {
			tx(sht, DK_W - 66, 28, RGB6(0, 4, 0), COL8_ffffff, "CRC OK");
		} else {
			tx(sht, DK_W - 66, 28, RGB6(5, 0, 0), COL8_ffffff, "CRC BAD");
		}
	} else {
		tx(sht, DK_W - 60, 28, COL8_000080, COL8_ffffff, "MBR");
	}

	/* 分区图 */
	x = 12;
	w = DK_W - 24;
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, x, DK_BAR_Y, x + w - 1, DK_BAR_Y + DK_BAR_H - 1);
	for (i = 0; i < n; i++) {
		p = part_get(i);
		sw = (int) (((unsigned int) p->sectors) * (unsigned int) (w - 2) / cap);
		if (sw < 2) {
			sw = 2;
		}
		if (p->type == 0x0c || p->type == 0x0b) {
			col = COL8_0080ff;
		} else if (p->type == 0x07) {
			col = COL8_ffff00;
		} else {
			col = COL8_00ffff;
		}
		if (i == d->sel) {
			col = COL8_0080ff;
		}
		boxfill8(sht->buf, sht->bxsize, col, x + 1, DK_BAR_Y + 1, x + sw, DK_BAR_Y + DK_BAR_H - 2);
		boxfill8(sht->buf, sht->bxsize, COL8_000000, x + sw + 1, DK_BAR_Y + 1, x + sw + 1, DK_BAR_Y + DK_BAR_H - 2);
		x += sw + 1;
	}
	if (x < 12 + w - 1) {
		boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, x, DK_BAR_Y + 1, 12 + w - 2, DK_BAR_Y + DK_BAR_H - 2);
	}

	/* 分区图例：色块 + 序号 + 类型 + 容量 */
	x = 12;
	for (i = 0; i < n && i < 4; i++) {
		p = part_get(i);
		if (p->type == 0x0c || p->type == 0x0b) {
			col = COL8_0080ff;
		} else if (p->type == 0x07) {
			col = COL8_ffff00;
		} else {
			col = COL8_00ffff;
		}
		boxfill8(sht->buf, sht->bxsize, COL8_848484, x, DK_BAR_Y + DK_BAR_H + 6, x + 11, DK_BAR_Y + DK_BAR_H + 15);
		boxfill8(sht->buf, sht->bxsize, col, x + 1, DK_BAR_Y + DK_BAR_H + 7, x + 10, DK_BAR_Y + DK_BAR_H + 14);
		s[0] = 0;
		t[0] = '0' + (i + 1);
		t[1] = 0;
		uicat(s, t);
		uicat(s, " ");
		{
			char lt2[4];
			drv_letter(i, lt2);
			uicat(s, lt2);
			uicat(s, " ");
		}
		if (p->gpt) {
			uicat(s, part_typename(i));
		} else if (p->type == 0x0c || p->type == 0x0b) {
			uicat(s, L_DK_T_FAT);
		} else if (p->type == 0x07) {
			uicat(s, L_DK_T_NTFS);
		} else {
			uicat(s, L_DK_T_OTHER);
		}
		uicat(s, "  ");
		szstr(t, p->sectors * 512);
		uicat(s, t);
		tx(sht, x + 16, DK_BAR_Y + DK_BAR_H + 5, COL8_3c3c3c, COL8_ffffff, s);
		x += 16 + cn_strwidth(s) + 14;
		if (x > DK_W - 110) {
			break;
		}
	}

	/* 列表表头 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, DK_HEAD_Y, DK_W - 9, DK_HEAD_Y + 15);
	tx(sht, 14, DK_HEAD_Y, COL8_000000, COL8_c6c6c6, L_TM_ID);
	tx(sht, 46, DK_HEAD_Y, COL8_000000, COL8_c6c6c6, L_FM_TYPE);
	tx(sht, 140, DK_HEAD_Y, COL8_000000, COL8_c6c6c6, L_FM_SIZE);
	tx(sht, 232, DK_HEAD_Y, COL8_000000, COL8_c6c6c6, "LBA");
	tx(sht, 340, DK_HEAD_Y, COL8_000000, COL8_c6c6c6, L_TM_STATE);

	for (i = 0; i < 4; i++) {
		int bg = (i == d->sel) ? COL8_000080 : COL8_ffffff;
		int fg = (i == d->sel) ? COL8_ffffff : COL8_000000;
		y = DK_ROW_Y + i * DK_ROW_H;
		boxfill8(sht->buf, sht->bxsize, bg, 8, y, DK_W - 9, y + DK_ROW_H - 1);
		t[0] = '1' + i;
		t[1] = 0;
		putfonts8_asc(sht->buf, sht->bxsize, 22, y + 1, fg, t);
		if (i < n) {
			p = part_get(i);
			if (p->gpt) {
				tx(sht, 46, y + 1, fg, bg, part_typename(i));
			} else if (p->type == 0x0c || p->type == 0x0b) {
				tx(sht, 46, y + 1, fg, bg, L_DK_T_FAT);
			} else if (p->type == 0x07) {
				tx(sht, 46, y + 1, fg, bg, L_DK_T_NTFS);
			} else {
				tx(sht, 46, y + 1, fg, bg, L_DK_T_OTHER);
			}
			szstr(s, p->sectors * 512);
			tx(sht, 140, y + 1, fg, bg, s);
			uinum(t, p->lba);
			putfonts8_asc(sht->buf, sht->bxsize, 232, y + 1, fg, t);
			if (p->lba == st[3]) {
				tx(sht, 340, y + 1, fg, bg, L_DK_MNT);
			} else if (p->type == 0x07) {
				tx(sht, 340, y + 1, fg, bg, L_DK_T_NTFS);
			} else {
				tx(sht, 340, y + 1, COL8_848484, bg, "-");
			}
		} else {
			tx(sht, 46, y + 1, COL8_848484, bg, L_DK_T_EMPTY);
			if (i == n) {
				/* 第一行"未分配"显示真实剩余容量 */
				unsigned int used = 0, tot = disk_sectors(), fre;
				int k;
				for (k = 0; k < n; k++) {
					used += part_get(k)->sectors;
				}
				fre = (tot > used + 68) ? (tot - used - 68) : 0;
				szstr(s, fre * 512);
				tx(sht, 140, y + 1, COL8_848484, bg, s);
			} else {
				tx(sht, 140, y + 1, COL8_848484, bg, "-");
			}
			tx(sht, 232, y + 1, COL8_848484, bg, "-");
			tx(sht, 340, y + 1, COL8_848484, bg, "-");
		}
	}

	/* 选中分区容量条 */
	if (d->sel >= 0 && d->sel < n) {
		unsigned int total, freec, usedp;
		p = part_get(d->sel);
		t[0] = '0' + (d->sel + 1);
		t[1] = 0;
		s[0] = 0;
		uicat(s, L_DK_PART);
		uicat(s, " ");
		uicat(s, t);
		szstr(t, p->sectors * 512);
		uicat(s, "   ");
		uicat(s, t);
		if (p->gpt) {
			uicat(s, "  [");
			uicat(s, p->name);
			uicat(s, "] ");
			uicat(s, part_typename(d->sel));
		}
		tx(sht, 12, DK_DET_Y, COL8_000000, COL8_ffffff, s);

		mounted = (p->lba == st[3] && st[2] > 0);
		if (mounted != 0) {
			unsigned int clu = st[0];
			total = st[2] * clu;
			freec = st[1] * clu;
			usedp = (total > 0) ? ((total - freec) * 1000 / total) : 0;
			bar8(sht, 12, DK_DET_Y + 22, DK_W - 24, 14, (int) usedp, COL8_0080ff, COL8_c6c6c6);
			s[0] = 0;
			uicat(s, L_DK_USED);
			uicat(s, " ");
			uinum(t, usedp / 10);
			uicat(s, t);
			uicat(s, ".");
			t[0] = '0' + usedp % 10;
			t[1] = 0;
			uicat(s, t);
			uicat(s, "%   ");
			uicat(s, L_DK_FREE);
			uicat(s, " ");
			szstr(t, freec);
			uicat(s, t);
			tx(sht, 12, DK_DET_Y + 40, COL8_3c3c3c, COL8_ffffff, s);
		} else {
			bar8(sht, 12, DK_DET_Y + 22, DK_W - 24, 14, 0, COL8_0080ff, COL8_c6c6c6);
			tx(sht, 12, DK_DET_Y + 40, COL8_848484, COL8_ffffff, L_DK_UNFMT);
		}
	} else {
		tx(sht, 12, DK_DET_Y, COL8_848484, COL8_ffffff, L_DK_NOPART);
	}

	/* 按钮：6 个，每个 78 宽 */
	btn3d(sht, 8, DK_BT_Y, 78, DK_BT_H, L_DK_NEW, 0);
	btn3d(sht, 90, DK_BT_Y, 78, DK_BT_H, L_DK_DEL, d->confirm == 1);
	btn3d(sht, 172, DK_BT_Y, 78, DK_BT_H, L_DK_FMT, d->confirm == 2);
	btn3d(sht, 254, DK_BT_Y, 78, DK_BT_H, L_DK_MNT, 0);
	btn3d(sht, 336, DK_BT_Y, 78, DK_BT_H, L_DK_REF, 0);
	btn3d(sht, 418, DK_BT_Y, 78, DK_BT_H, L_DK_TOGPT, d->confirm == 6);

	if (d->confirm != 0) {
		tx(sht, 12, DK_ST_Y, RGB6(5, 0, 0), COL8_ffffff, L_DK_CONFIRM);
	} else if (d->msg[0] != 0) {
		tx(sht, 12, DK_ST_Y, COL8_000000, COL8_ffffff, d->msg);
	}
	sheet_refresh(sht, 3, 24, DK_W - 3, DK_H - 4);
	return;
}

static void dk_open_sel(struct DKDATA *d)
{
	struct PART *p;
	part_scan();
	if (d->sel < 0 || d->sel >= part_count()) {
		return;
	}
	p = part_get(d->sel);
	if (part_mount(d->sel) == 0) {
		dk_msg(d, L_DK_MNTOK);
		(void) p;
	} else {
		dk_msg(d, L_DK_MNTBAD);
	}
	dk_draw(d);
	return;
}

void disk_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct DKDATA d;
	int msg, x, y, i, act;

	d.sht = sht;
	d.sel = 0;
	d.confirm = 0;
	d.ctick = -1000;
	d.msg[0] = 0;
	task->cons = 0;
	(void) dummy; (void) arg;

	part_scan();
	dk_draw(&d);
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
				if (DK_BT_Y <= y && y < DK_BT_Y + DK_BT_H) {
					act = -1;
					if (x >= 8 && x < 86) {
						act = 3;		/* 新建 */
					} else if (x >= 90 && x < 168) {
						act = 1;		/* 删除 */
					} else if (x >= 172 && x < 250) {
						act = 2;		/* 格式化 */
					} else if (x >= 254 && x < 332) {
						act = 4;		/* 挂载 */
					} else if (x >= 336 && x < 414) {
						act = 5;		/* 刷新 */
					} else if (x >= 418 && x < 496) {
						act = 6;		/* 转 GPT */
					}
					if (act == 3) {
						d.msg[0] = 0;
						if (part_create() == 0) {
							dk_msg(&d, L_DK_MBR);
						} else {
							dk_msg(&d, L_DK_NOFREE);
						}
						d.confirm = 0;
						dk_draw(&d);
					} else if (act == 4) {
						d.confirm = 0;
						dk_open_sel(&d);
					} else if (act == 5) {
						d.confirm = 0;
						d.msg[0] = 0;
						part_scan();
						dk_draw(&d);
					} else if (act == 1 || act == 2 || act == 6) {
						if (d.confirm != act) {
							d.confirm = act;
							d.ctick = tick10_get();
							dk_draw(&d);
						} else if (tick10_get() - d.ctick <= 300) {
							d.confirm = 0;
							if (act == 1) {
								if (part_delete(d.sel) == 0) {
									dk_msg(&d, L_DK_MBR);
								} else {
									dk_msg(&d, L_DK_FMTBAD);
								}
							} else if (act == 2) {
								if (part_format(d.sel) == 0) {
									dk_msg(&d, L_DK_FMTOK);
								} else {
									dk_msg(&d, L_DK_FMTBAD);
								}
							} else {
								int r = part_togpt();
								if (r == 0) {
									dk_msg(&d, L_DK_GPTTOK);
								} else if (r == 1) {
									dk_msg(&d, L_DK_GPTALR);
								} else {
									dk_msg(&d, L_DK_GPTBAD);
								}
							}
							dk_draw(&d);
						} else {
							d.confirm = act;
							d.ctick = tick10_get();
							dk_draw(&d);
						}
					}
					continue;
				}
				if (DK_ROW_Y <= y && y < DK_ROW_Y + 4 * DK_ROW_H) {
					i = (y - DK_ROW_Y) / DK_ROW_H;
					if (i >= 0 && i < 4) {
						d.sel = i;
						d.confirm = 0;
						d.msg[0] = 0;
						dk_draw(&d);
					}
				}
			} else if (msg == U2_LANG) {
				window_set_title(sht, L_WIN_DISK);
				dk_draw(&d);
			} else if (msg == 0x2003) {
					dk_draw(&d);
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					dk_draw(&d);
				}
			} else if (msg == U2_DOWN) {
				if (d.sel < 3) {
					d.sel++;
					dk_draw(&d);
				}
			} else if (msg == U2_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_disks(void)
{
	struct TASK *task;
	gui_open((int) &disk_task, L_WIN_DISK, DK_W, DK_H, 0, 0, &task);
	return;
}

/* ================= 日期和时间 ================= */
#define DT_W	440
#define DT_H	344
#define DT_LIST_Y	132
#define DT_ROW_H	18

struct DTDATA {
	struct SHEET *sht;
	int sel;
	int tab;
	int ltick;
	int lrow;
	char msg[80];
	char tbuf[16];		/* 手动录入的 HH:MM:SS */
	int tedit;		/* 1=时间输入框聚焦 */
	char dbuf[16];		/* 手动录入的 YYYY-MM-DD */
	int dedit;		/* 1=日期输入框聚焦 */
};

static void dt_draw(struct DTDATA *d)
{
	struct SHEET *sht = d->sht;
	struct DATETIME dt;
	int i, y, bg, fg;
	char s[40];

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, DT_W - 9, DT_H - 26);

	/* 选项卡标签：0=日期时间  1=互联网时间 */
	if (d->tab == 0) {
		boxfill8(sht->buf, sht->bxsize, COL8_000080, 12, 26, 118, 44);
		tx(sht, 18, 28, COL8_ffffff, COL8_000080, L_CP_DATETIME);
		boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 128, 26, 250, 44);
		tx(sht, 134, 28, COL8_000000, COL8_c6c6c6, "Internet Time");
	} else {
		boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 12, 26, 118, 44);
		tx(sht, 18, 28, COL8_000000, COL8_c6c6c6, L_CP_DATETIME);
		boxfill8(sht->buf, sht->bxsize, COL8_000080, 128, 26, 250, 44);
		tx(sht, 134, 28, COL8_ffffff, COL8_000080, "Internet Time");
	}
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 12, 50, DT_W - 13, 50);

	if (d->tab == 0) {
		time_now(&dt);
		dt_time_str(&dt, s);
		bigtx(sht->buf, sht->bxsize, (DT_W - 8 * 3 * 8) / 2, 58, COL8_000080, 3, s);
		dt_date_str(&dt, s);
		{
			int l = 0;
			while (s[l] != 0) {
				l++;
			}
			s[l++] = ' ';
			s[l++] = ' ';
			{
				char *w = weekday_name(dt.wd);
				int k = 0;
				while (w[k] != 0) {
					s[l++] = w[k];
					k++;
				}
			}
			s[l] = 0;
			tx(sht, (DT_W - cn_strwidth(s)) / 2, 116, COL8_000000, COL8_ffffff, s);
		}

		/* 手动时间录入：时/分/秒输入框 + Apply */
		tx(sht, 12, 136, COL8_000000, COL8_ffffff, "Time:");
		{
			int ibg = d->tedit ? COL8_000080 : COL8_ffffff;
			boxfill8(sht->buf, sht->bxsize, ibg, 56, 132, 200, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 56, 132, 200, 132);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 56, 150, 200, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 56, 132, 56, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 200, 132, 200, 150);
			tx(sht, 62, 136, d->tedit ? COL8_ffffff : COL8_000000, ibg, d->tbuf);
		}
		btn3d(sht, 210, 132, 76, 20, "Apply", 0);

		/* 手动日期录入：年/月/日输入框（右侧） */
		tx(sht, 290, 136, COL8_000000, COL8_ffffff, "Date:");
		{
			int ibg2 = d->dedit ? COL8_000080 : COL8_ffffff;
			boxfill8(sht->buf, sht->bxsize, ibg2, 330, 132, 420, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 330, 132, 420, 132);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 330, 150, 420, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 330, 132, 330, 150);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, 420, 132, 420, 150);
			tx(sht, 336, 136, d->dedit ? COL8_ffffff : COL8_000000, ibg2, d->dbuf);
		}

		tx(sht, 12, 160, COL8_000000, COL8_ffffff, L_DT_TZ);
		for (i = 0; i < TZ_N; i++) {
			y = 178 + i * DT_ROW_H;
			bg = (i == d->sel) ? COL8_000080 : COL8_ffffff;
			fg = (i == d->sel) ? COL8_ffffff : COL8_000000;
			boxfill8(sht->buf, sht->bxsize, bg, 8, y, DT_W - 9, y + DT_ROW_H - 1);
			tx(sht, 14, y + 1, fg, bg, tz_name(i));
			if (i == tz_get()) {
				/* 当前时区：右侧绿色标记 */
				boxfill8(sht->buf, sht->bxsize, COL8_00ff00,
					DT_W - 18, y + 5, DT_W - 11, y + DT_ROW_H - 6);
			}
		}
	} else {
		/* 互联网时间：NTP 同步页 */
		tx(sht, 12, 68, COL8_000000, COL8_ffffff, "Sync system clock with an NTP server");
		tx(sht, 12, 98, COL8_3c3c3c, COL8_ffffff, "Server: default gateway (123/UDP)");
		boxfill8(sht->buf, sht->bxsize, COL8_000080, 12, 140, 132, 164);
		tx(sht, 24, 145, COL8_ffffff, COL8_000080, "Sync Now");
		if (d->msg[0] != 0) {
			tx(sht, 12, 200, COL8_000000, COL8_ffffff, d->msg);
		}
	}
	sheet_refresh(sht, 3, 24, DT_W - 3, DT_H - 4);
	return;
}

/* 互联网时间：向默认网关发起一次 NTP 同步，结果写入 d->msg */
static void dt_do_sync(struct DTDATA *d)
{
	struct DATETIME dt;
	char s[24], t[12];
	int rc;

	if (net_ready == 0) {
		sprintf(d->msg, "Network not ready (run dhcp first)");
		return;
	}
	rc = ntp_sync(net_gw, 0, 4000, &dt);
	if (rc != 0) {
		if (rc == -1) {
			sprintf(d->msg, "Sync failed: NIC not ready");
		} else if (rc == -2) {
			sprintf(d->msg, "Sync failed: no ARP reply");
		} else {
			sprintf(d->msg, "Sync failed: NTP timeout");
		}
		return;
	}
	dt_date_str(&dt, s);
	dt_time_str(&dt, t);
	sprintf(d->msg, "OK: %s %s (UTC+8)", s, t);
	timebar_draw();
	return;
}

/* 手动录入时间：解析 HH:MM:SS（缺省段补 0），保留当前日期写入 RTC */
static void dt_apply_time(struct DTDATA *d)
{
	struct DATETIME dt;
	int f = 0, v = 0, hh[3] = {0, 0, 0};
	int i, ch;

	for (i = 0; d->tbuf[i] != 0 && f < 3; i++) {
		ch = d->tbuf[i];
		if (ch == ':') { hh[f++] = v; v = 0; continue; }
		if (ch >= '0' && ch <= '9') {
			v = v * 10 + (ch - '0');
		}
	}
	hh[f] = v;
	if (hh[0] > 23) hh[0] = 23;
	if (hh[1] > 59) hh[1] = 59;
	if (hh[2] > 59) hh[2] = 59;
	time_now(&dt);
	dt.h = hh[0];
	dt.mi = hh[1];
	dt.s = hh[2];
	rtc_write(&dt);
	sprintf(d->msg, "Time set: %02d:%02d:%02d", hh[0], hh[1], hh[2]);
	timebar_draw();
	return;
}

/* 年月日 -> 星期（0=周日，与 dt.wd 约定一致；Tomohiko Sakamoto 算法） */
static int dt_wday(int y, int m, int d)
{
	static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
	y -= (m < 3);
	return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

/* 手动录入日期：解析 YYYY-MM-DD（缺省段补 0，越界钳制），保留当前时间写入 RTC */
static void dt_apply_date(struct DTDATA *d)
{
	struct DATETIME dt;
	int arr[3] = { 0, 0, 0 }, f = 0, v = 0, i, ch;
	int y, mo, dy, dim, leap;

	for (i = 0; d->dbuf[i] != 0 && f < 3; i++) {
		ch = d->dbuf[i];
		if (ch == '-') { arr[f++] = v; v = 0; continue; }
		if (ch >= '0' && ch <= '9') {
			v = v * 10 + (ch - '0');
		}
	}
	arr[f] = v;
	if (f < 2) {
		sprintf(d->msg, "Date invalid, use YYYY-MM-DD");
		return;
	}
	y = arr[0]; mo = arr[1]; dy = arr[2];
	if (y < 1970) { y = 1970; }
	if (y > 2099) { y = 2099; }
	if (mo < 1) { mo = 1; }
	if (mo > 12) { mo = 12; }
	leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
	dim = (mo == 2) ? (leap ? 29 : 28) :
		((mo == 4 || mo == 6 || mo == 9 || mo == 11) ? 30 : 31);
	if (dy < 1) { dy = 1; }
	if (dy > dim) { dy = dim; }

	time_now(&dt);
	dt.y = y;
	dt.mo = mo;
	dt.d = dy;
	dt.wd = dt_wday(y, mo, dy);
	rtc_write(&dt);
	sprintf(d->msg, "Date set: %04d-%02d-%02d", y, mo, dy);
	timebar_draw();
	return;
}

void dt_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct DTDATA d;
	struct TIMER *timer;
	int msg, x, y, i;

	d.sht = sht;
	d.sel = tz_get();
	d.tab = 0;
	d.ltick = -1000;
	d.lrow = -1;
	d.msg[0] = 0;
	d.tedit = 0;
	d.dedit = 0;
	{
		struct DATETIME now;
		time_now(&now);
		dt_time_str(&now, d.tbuf);
		sprintf(d.dbuf, "%04d-%02d-%02d", now.y, now.mo, now.d);
	}
	task->cons = 0;
	(void) dummy; (void) arg;

	timer = timer_alloc();
	timer_init(timer, &task->fifo, 1);
	timer_settime(timer, 100);

	dt_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == 1) {
				dt_draw(&d);
				timer_settime(timer, 100);
			} else if (msg == U2_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (y >= 26 && y < 46) {
					/* 选项卡切换 */
					d.tab = (x < 124) ? 0 : 1;
					d.msg[0] = 0;
					d.tedit = 0;
					d.dedit = 0;
					dt_draw(&d);
				} else if (d.tab == 0 && x >= 210 && x < 286 && y >= 132 && y < 152) {
					/* Apply：提交当前聚焦字段 */
					if (d.dedit) { dt_apply_date(&d); } else { dt_apply_time(&d); }
					dt_draw(&d);
				} else if (d.tab == 0 && x >= 56 && x < 200 && y >= 132 && y < 150) {
					/* 时间输入框聚焦 */
					d.tedit = 1;
					d.dedit = 0;
					dt_draw(&d);
				} else if (d.tab == 0 && x >= 330 && x < 420 && y >= 132 && y < 150) {
					/* 日期输入框聚焦 */
					d.dedit = 1;
					d.tedit = 0;
					dt_draw(&d);
				} else if (d.tab == 0 && y >= 178 && y < 178 + TZ_N * DT_ROW_H) {
					i = (y - 178) / DT_ROW_H;
					if (i >= 0 && i < TZ_N) {
						d.sel = i;
						tz_set(i);
						timebar_draw();
						dt_draw(&d);
					}
				} else if (d.tab == 1 && x >= 12 && x < 132 && y >= 140 && y < 164) {
					dt_do_sync(&d);
					dt_draw(&d);
				}
			} else if (msg == U2_LANG) {
				window_set_title(sht, L_WIN_TIME);
				dt_draw(&d);
			} else if (msg == 0x2003) {
					dt_draw(&d);
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					dt_draw(&d);
				}
			} else if (msg == U2_DOWN) {
				if (d.sel < TZ_N - 1) {
					d.sel++;
					dt_draw(&d);
				}
			} else if (256 <= msg && msg <= 511) {
				int c = msg - 256;
				if (d.tedit || d.dedit) {
					char *buf = d.tedit ? d.tbuf : d.dbuf;
					int n = 0, allow;
					while (buf[n] != 0) { n++; }
					if (c == 0x0e) {
						if (n > 0) { buf[n - 1] = 0; dt_draw(&d); }
					} else if (c == 0x1c) {
						if (d.dedit) { dt_apply_date(&d); } else { dt_apply_time(&d); }
						dt_draw(&d);
					} else if (c == 0x1b) {
						d.tedit = 0;
						d.dedit = 0;
						dt_draw(&d);
					} else {
						allow = (c >= '0' && c <= '9') || (d.tedit ? c == ':' : c == '-');
						if (allow && n < 11) {
							buf[n] = (char) c;
							buf[n + 1] = 0;
							dt_draw(&d);
						}
					}
				} else if (c == 0x1b) {
					timer_cancel(timer);
					timebar_draw();
					gui_close_self(sht);
				}
			} else if (msg == U2_CLOSE) {
				timer_cancel(timer);
				timebar_draw();
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_time(void)
{
	struct TASK *task;
	gui_open((int) &dt_task, L_WIN_TIME, DT_W, DT_H, 0, 0, &task);
	return;
}

/* ================= 控制面板 ================= */
#define CP_W	460
#define CP_H	500
#define CP_TW	136
#define CP_TH	108
#define CP_X0	18
#define CP_Y0	40

struct CPDATA {
	struct SHEET *sht;
	int sel;
	int ltick, lrow;
	char msg[80];
};

static void cp_icon(unsigned char *v, int w, int id, int x, int y)
{
	int i;
	/* 底板 */
	boxfill8(v, w, COL8_000000, x + 2, y + 2, x + 33, y + 31);
	boxfill8(v, w, COL8_ffffff, x + 3, y + 3, x + 32, y + 30);
	if (id == 0) {				/* 显示 */
		boxfill8(v, w, COL8_000000, x + 6, y + 8, x + 29, y + 24);
		boxfill8(v, w, COL8_0080ff, x + 7, y + 9, x + 28, y + 22);
		boxfill8(v, w, COL8_ffffff, x + 9, y + 11, x + 14, y + 12);
		boxfill8(v, w, COL8_848484, x + 14, y + 24, x + 21, y + 26);
		boxfill8(v, w, COL8_000000, x + 10, y + 27, x + 25, y + 27);
	} else if (id == 1) {		/* 日期时间 */
		boxfill8(v, w, COL8_000000, x + 7, y + 7, x + 28, y + 28);
		boxfill8(v, w, COL8_ffffff, x + 8, y + 8, x + 27, y + 27);
		for (i = 0; i < 12; i++) {
			boxfill8(v, w, COL8_848484, x + 17, y + 9, x + 18, y + 12);
			boxfill8(v, w, COL8_848484, x + 17, y + 23, x + 18, y + 26);
		}
		boxfill8(v, w, COL8_000080, x + 17, y + 14, x + 18, y + 18);
		boxfill8(v, w, COL8_000080, x + 17, y + 17, x + 22, y + 18);
	} else if (id == 2) {		/* 语言 */
		boxfill8(v, w, COL8_000080, x + 7, y + 8, x + 28, y + 13);
		boxfill8(v, w, COL8_0080ff, x + 7, y + 14, x + 28, y + 19);
		boxfill8(v, w, COL8_00ffff, x + 7, y + 20, x + 28, y + 25);
		boxfill8(v, w, COL8_ffffff, x + 10, y + 9, x + 13, y + 12);
	} else if (id == 3) {		/* 磁盘 */
		boxfill8(v, w, COL8_000000, x + 6, y + 6, x + 29, y + 29);
		boxfill8(v, w, COL8_c6c6c6, x + 7, y + 7, x + 28, y + 28);
		boxfill8(v, w, COL8_ffffff, x + 9, y + 9, x + 26, y + 12);
		boxfill8(v, w, COL8_848484, x + 9, y + 13, x + 26, y + 13);
		boxfill8(v, w, COL8_ffffff, x + 9, y + 15, x + 26, y + 18);
		boxfill8(v, w, COL8_848484, x + 9, y + 19, x + 26, y + 19);
		boxfill8(v, w, COL8_00ff00, x + 24, y + 24, x + 26, y + 26);
	} else if (id == 4) {		/* 设备 */
		boxfill8(v, w, COL8_000000, x + 10, y + 10, x + 25, y + 25);
		boxfill8(v, w, COL8_0080ff, x + 11, y + 11, x + 24, y + 24);
		for (i = 0; i < 3; i++) {
			boxfill8(v, w, COL8_000000, x + 6, y + 12 + i * 5, x + 9, y + 13 + i * 5);
			boxfill8(v, w, COL8_000000, x + 26, y + 12 + i * 5, x + 29, y + 13 + i * 5);
			boxfill8(v, w, COL8_000000, x + 12 + i * 5, y + 6, x + 13 + i * 5, y + 9);
			boxfill8(v, w, COL8_000000, x + 12 + i * 5, y + 26, x + 13 + i * 5, y + 29);
		}
	} else if (id == 5) {		/* 网络 */
		boxfill8(v, w, COL8_000000, x + 5, y + 9, x + 18, y + 22);
		boxfill8(v, w, COL8_0080ff, x + 6, y + 10, x + 17, y + 21);
		boxfill8(v, w, COL8_ffffff, x + 8, y + 12, x + 12, y + 14);
		boxfill8(v, w, COL8_000000, x + 21, y + 15, x + 31, y + 25);
		boxfill8(v, w, COL8_00ff00, x + 22, y + 16, x + 30, y + 24);
		boxfill8(v, w, COL8_00ff00, x + 17, y + 15, x + 21, y + 16);
		boxfill8(v, w, COL8_00ff00, x + 17, y + 19, x + 21, y + 20);
	} else if (id == 6) {		/* 系统信息 */
		boxfill8(v, w, COL8_000080, x + 12, y + 7, x + 23, y + 17);
		boxfill8(v, w, COL8_ffffff, x + 16, y + 9, x + 18, y + 14);
		boxfill8(v, w, COL8_ffffff, x + 16, y + 15, x + 18, y + 16);
		boxfill8(v, w, COL8_000080, x + 9, y + 20, x + 26, y + 28);
		boxfill8(v, w, COL8_ffffff, x + 13, y + 22, x + 22, y + 22);
		boxfill8(v, w, COL8_ffffff, x + 15, y + 25, x + 20, y + 25);
	} else if (id == 7) {		/* 注册表：几行键值 */
		boxfill8(v, w, COL8_000080, x + 5, y + 7, x + 30, y + 10);
		boxfill8(v, w, COL8_ffffff, x + 7, y + 8, x + 14, y + 9);
		boxfill8(v, w, COL8_0080ff, x + 5, y + 13, x + 30, y + 16);
		boxfill8(v, w, COL8_ffffff, x + 7, y + 14, x + 12, y + 15);
		boxfill8(v, w, COL8_0080ff, x + 5, y + 19, x + 30, y + 22);
		boxfill8(v, w, COL8_ffffff, x + 7, y + 20, x + 16, y + 21);
		boxfill8(v, w, COL8_00ff00, x + 5, y + 25, x + 30, y + 28);
		boxfill8(v, w, COL8_ffffff, x + 7, y + 26, x + 10, y + 27);
	} else if (id == 9) {		/* 用户账户 */
		boxfill8(v, w, COL8_000000, x + 6, y + 2, x + 19, y + 15);
		boxfill8(v, w, COL8_ffff00, x + 7, y + 3, x + 18, y + 14);
		boxfill8(v, w, COL8_000080, x + 3, y + 17, x + 22, y + 30);
		boxfill8(v, w, COL8_000000, x + 22, y + 6, x + 31, y + 15);
		boxfill8(v, w, COL8_ffff00, x + 23, y + 7, x + 30, y + 14);
		boxfill8(v, w, COL8_0080ff, x + 20, y + 19, x + 33, y + 30);
	} else if (id == 10) {		/* 服务 */
		boxfill8(v, w, COL8_000000, x + 5, y + 5, x + 30, y + 30);
		boxfill8(v, w, COL8_c6c6c6, x + 6, y + 6, x + 29, y + 29);
		boxfill8(v, w, COL8_000080, x + 16, y + 6, x + 19, y + 12);
		boxfill8(v, w, COL8_000080, x + 16, y + 23, x + 19, y + 29);
		boxfill8(v, w, COL8_000080, x + 6, y + 16, x + 12, y + 19);
		boxfill8(v, w, COL8_000080, x + 23, y + 16, x + 29, y + 19);
		boxfill8(v, w, COL8_000080, x + 12, y + 12, x + 23, y + 23);
		boxfill8(v, w, COL8_ffffff, x + 16, y + 16, x + 19, y + 19);
	} else if (id == 11) {		/* 组策略 */
		boxfill8(v, w, COL8_000000, x + 8, y + 5, x + 27, y + 31);
		boxfill8(v, w, COL8_000080, x + 9, y + 6, x + 26, y + 22);
		boxfill8(v, w, COL8_0080ff, x + 12, y + 23, x + 23, y + 25);
		boxfill8(v, w, COL8_0080ff, x + 15, y + 26, x + 20, y + 29);
		boxfill8(v, w, COL8_ffffff, x + 16, y + 10, x + 19, y + 20);
		boxfill8(v, w, COL8_ffff00, x + 15, y + 20, x + 20, y + 22);
	} else {					/* 关于：MyOS 四个方块 */
		boxfill8(v, w, COL8_0080ff, x + 8, y + 9, x + 17, y + 18);
		boxfill8(v, w, COL8_00ffff, x + 19, y + 9, x + 28, y + 18);
		boxfill8(v, w, COL8_00ff00, x + 8, y + 20, x + 17, y + 29);
		boxfill8(v, w, COL8_ffff00, x + 19, y + 20, x + 28, y + 29);
	}
	return;
}

static char *cp_label(int id)
{
	if (id == 0) return L_CP_DISPLAY;
	if (id == 1) return L_CP_DATETIME;
	if (id == 2) return L_CP_LANG;
	if (id == 3) return L_CP_DISK;
	if (id == 4) return L_CP_DEV;
	if (id == 5) return L_CP_NET;
	if (id == 7) return L_CP_REG;
	if (id == 8) return L_CP_ABOUT;
	if (id == 9) return L_MENU_USERS;
	if (id == 10) return L_MENU_SVC;
	if (id == 11) return L_MENU_GP;
	return L_CP_SYS;
}

static void cp_draw(struct CPDATA *d)
{
	struct SHEET *sht = d->sht;
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int i, col, row, x, y, id;
	char s[96], t[16];

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, CP_W - 9, CP_H - 30);
	for (i = 0; i < 12; i++) {
		col = i % 3;
		row = i / 3;
		x = CP_X0 + col * CP_TW;
		y = CP_Y0 + row * CP_TH;
		if (i == d->sel) {
			boxfill8(sht->buf, sht->bxsize, RGB6(3, 4, 5), x - 4, y - 4, x + 96, y + 86);
		}
		cp_icon(sht->buf, sht->bxsize, i, x + 32, y + 8);
		tx(sht, x + 48 - cn_strwidth(cp_label(i)) / 2, y + 50, COL8_000000, COL8_ffffff, cp_label(i));
		if (i == 0) {
			/* 当前分辨率 */
			int l = uistr(s, (unsigned int) binfo->scrnx);
			s[l++] = 'x';
			uistr(s + l, (unsigned int) binfo->scrny);
			tx(sht, x + 48 - cn_strwidth(s) / 2, y + 68, COL8_3c3c3c, COL8_ffffff, s);
		} else if (i == 1) {
			struct DATETIME dt;
			time_now(&dt);
			dt_time_str(&dt, t);
			tx(sht, x + 48 - cn_strwidth(t) / 2, y + 68, COL8_3c3c3c, COL8_ffffff, t);
		} else if (i == 2) {
			tx(sht, x + 48 - cn_strwidth(lang_get() == 0 ? L_LANG_ZH : L_LANG_EN) / 2, y + 68,
				COL8_3c3c3c, COL8_ffffff, (lang_get() == 0) ? L_LANG_ZH : L_LANG_EN);
		}
	}

	/* 底部系统信息 */
	s[0] = 0;
	uicat(s, L_SYS_VER);
	uicat(s, " Alpha 1.79   ");
	uicat(s, L_SYS_MEM);
	uicat(s, " ");
	uinum(t, memtotal_get() / (1024 * 1024));
	uicat(s, t);
	uicat(s, "MB   ");
	uicat(s, L_DK_FREE);
	uicat(s, " ");
	uinum(t, (unsigned int) (memman_total(memman) / 1024));
	uicat(s, t);
	uicat(s, "KB");
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 3, CP_H - 26, CP_W - 4, CP_H - 4);
	tx(sht, 10, CP_H - 22, COL8_000000, COL8_c6c6c6, (d->msg[0] != 0) ? d->msg : s);

	tx(sht, CP_W - 12 - cn_strwidth(L_CP_HINT), 28, COL8_848484, COL8_ffffff, L_CP_HINT);
	sheet_refresh(sht, 3, 24, CP_W - 3, CP_H - 3);
	return;
}

static void cp_act(struct CPDATA *d, int i)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	if (i == 0) {				/* 分辨率：800x600 → … → 4K 循环 */
		kernel_cycle_mode();
	} else if (i == 1) {
		ui_open_time();
	} else if (i == 2) {
		lang_apply(1 - lang_get());
	} else if (i == 3) {
		ui_open_disks();
	} else if (i == 4) {
		ui_open_devices();
	} else if (i == 5) {
		ui_open_net();
	} else if (i == 7) {
		ui_open_registry();
	} else if (i == 8) {
		ui_open_about();
	} else if (i == 9) {
		ui_open_users();
	} else if (i == 10) {
		ui_open_services();
	} else if (i == 11) {
		ui_open_gpedit();
	} else {
		/* 系统信息：写到底部状态栏 */
		char *m = "Alpha 1.79  i386  32bpp  FAT32 + NTFS(ro)  PE32 + DLL";
		int k = 0;
		while (m[k] != 0 && k < 76) {
			d->msg[k] = m[k];
			k++;
		}
		d->msg[k] = 0;
	}
	cp_draw(d);
	return;
}

void cp_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct CPDATA d;
	int msg, x, y, i;

	d.sht = sht;
	d.sel = -1;
	d.ltick = -1000;
	d.lrow = -1;
	d.msg[0] = 0;
	task->cons = 0;
	(void) dummy; (void) arg;

	cp_draw(&d);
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
				if (CP_Y0 - 4 <= y && y < CP_Y0 + 4 * CP_TH) {
					if (CP_X0 - 4 <= x && x < CP_X0 + 3 * CP_TW) {
						int col = (x - CP_X0 + 4) / CP_TW;
						int row = (y - CP_Y0 + 4) / CP_TH;
						if (col >= 0 && col < 3 && row >= 0 && row < 4) {
							i = row * 3 + col;
							if (i == d.sel) {
								d.sel = -1;
								cp_act(&d, i);
							} else {
								d.sel = i;
								d.msg[0] = 0;
								cp_draw(&d);
							}
						}
					}
				}
			} else if (msg == U2_LANG) {
				window_set_title(sht, L_WIN_CP);
				cp_draw(&d);
			} else if (msg == 0x2003) {
					cp_draw(&d);
			} else if (msg == U2_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_panel(void)
{
	struct TASK *task;
	gui_open((int) &cp_task, L_WIN_CP, CP_W, CP_H, 0, 0, &task);
	return;
}

/* ================= 设备管理器 ================= */
#define DV_W	520
#define DV_H	360
#define DV_ROW_H	18
#define DV_TOP		46
#define DV_PANEL_X	316

struct DEVROW {
	int level;
	int kind;			/* 0=计算机 1=处理器 2=内存 3=显示 4=键盘 5=鼠标 6=磁盘 7=卷 8=定时器 9=中断 10=字库 */
	char *name;
	char *detail;
	int ok;
};

struct DVDATA {
	struct SHEET *sht;
	int sel;
	int n;
	struct DEVROW row[16];
};

static char dev_pc[24] = "MyOS-PC";
static char dev_cpu[96] = "i386 compatible, 32bit";
static char dev_mem[96] = "";
static char dev_disp[64] = "";
static char dev_disk[64] = "";
static char dev_vol[4][40];
static char dev_volname[4][8];
static char dev_net[80] = "";

static int u2_len(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static void dv_cpu_info(char *out, int omax)
{
	unsigned int r[4], maxleaf;
	char brand[48];
	int base_mhz, l1d, l1i, l2, l3, sub, type, level, line, ways, parts, sets;
	unsigned int sz;
	brand[0] = 0;
	cpu_brand(brand);
	if (brand[0] == 0) { cpu_vendor(brand); }
	if (brand[0] != 0) { sprintf(out, "%s", brand); }
	else { sprintf(out, "i386 compatible, 32bit"); }
	cpu_id32(0, r);
	maxleaf = r[0];
	base_mhz = 0;
	if (maxleaf >= 0x16) {
		cpu_id32(0x16, r);
		base_mhz = r[0] & 0xffff;
	}
	l1d = l1i = l2 = l3 = 0;
	if (maxleaf >= 4) {
		for (sub = 0; sub < 4; sub++) {
			cpu_id32_sub(4, sub, r);
			type = r[0] & 0xF;
			if (type == 0) break;
			level = (r[0] >> 24) & 0xFF;
			line = r[0] & 0xFFF;
			ways = (r[1] >> 22) & 0x3FF;
			parts = (r[1] >> 12) & 0x3FF;
			sets = r[2];
			sz = (ways + 1) * (parts + 1) * (line + 1) * (sets + 1);
			if (level == 1) {
				if (type == 1) l1d = sz / 1024;
				else if (type == 2) l1i = sz / 1024;
			} else if (level == 2) { l2 = sz / 1024; }
			else if (level == 3) { l3 = sz / 1024; }
		}
	}
	if (base_mhz != 0) {
		sprintf(out + u2_len(out), " @ %dMHz", base_mhz);
	}
	if (l1d != 0 || l1i != 0 || l2 != 0 || l3 != 0) {
		sprintf(out + u2_len(out), " L1 %dK/%dK", l1d, l1i);
		if (l2 != 0) { sprintf(out + u2_len(out), " L2 %dK", l2); }
		if (l3 != 0) { sprintf(out + u2_len(out), " L3 %dK", l3); }
	}
	(void) omax;
	return;
}

static void dv_disp_info(char *out, int omax)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned int id, cls, bsf;
	int i, found = 0;
	out[0] = 0;
	for (i = 0; i < pci_count(); i++) {
		pci_get(i, &id, &cls, &bsf);
		if (((cls >> 24) & 0xFF) == 0x03) {
			sprintf(out, "PCI VGA %04X:%04X", id >> 16, id & 0xffff);
			found = 1;
			break;
		}
	}
	if (found == 0) {
		sprintf(out, "Bochs VBE 8bpp %dx%d", (unsigned int) binfo->scrnx, (unsigned int) binfo->scrny);
	}
	(void) omax;
	return;
}

static void dv_disk_info(char *out, int omax)
{
	char model[41];
	unsigned int mb;
	ata_model(model);
	mb = disk_sectors() * 512 / (1024 * 1024);
	if (model[0] != 0) {
		sprintf(out, "%s, %dMB", model, mb);
	} else {
		sprintf(out, "ATA PIO, LBA28, %dMB", mb);
	}
	(void) omax;
	return;
}

static void dv_build(struct DVDATA *d)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct PART *p;
	int i, n;
	char t[12];

	d->n = 0;
	d->row[d->n].level = 0; d->row[d->n].kind = 0; d->row[d->n].name = dev_pc; d->row[d->n].detail = L_DEV_OK; d->row[d->n].ok = 1; d->n++;

	dv_cpu_info(dev_cpu, 96);
	d->row[d->n].level = 1; d->row[d->n].kind = 1; d->row[d->n].name = L_DEV_CPU; d->row[d->n].detail = dev_cpu; d->row[d->n].ok = 1; d->n++;

	uinum(t, memtotal_get() / (1024 * 1024));
	{
		int k = 0, j = 0;
		char spd[64];
		while (t[k] != 0) { dev_mem[j++] = t[k++]; }
		dev_mem[j++] = ' '; dev_mem[j++] = 'M'; dev_mem[j++] = 'B'; dev_mem[j] = 0;
		spd_mem_info(spd, sizeof(spd));
		if (spd[0] != 0) {
			sprintf(dev_mem + u2_len(dev_mem), ", %s", spd);
		}
	}
	d->row[d->n].level = 1; d->row[d->n].kind = 2; d->row[d->n].name = L_DEV_MEM; d->row[d->n].detail = dev_mem; d->row[d->n].ok = 1; d->n++;

	dv_disp_info(dev_disp, 64);
	d->row[d->n].level = 1; d->row[d->n].kind = 3; d->row[d->n].name = L_DEV_DISP; d->row[d->n].detail = dev_disp; d->row[d->n].ok = 1; d->n++;

	d->row[d->n].level = 1; d->row[d->n].kind = 4; d->row[d->n].name = L_DEV_KBD; d->row[d->n].detail = "PS/2 keyboard"; d->row[d->n].ok = 1; d->n++;
	d->row[d->n].level = 1; d->row[d->n].kind = 5; d->row[d->n].name = L_DEV_MOUSE; d->row[d->n].detail = "PS/2 mouse"; d->row[d->n].ok = 1; d->n++;

	dv_disk_info(dev_disk, 64);
	d->row[d->n].level = 1; d->row[d->n].kind = 6; d->row[d->n].name = L_DEV_DISK; d->row[d->n].detail = dev_disk; d->row[d->n].ok = (f32_ready() != 0); d->n++;

	part_scan();
	n = part_count();
	for (i = 0; i < n && i < 4; i++) {
		int k = 0, j = 0;
		unsigned int st[4];
		p = part_get(i);
		dev_volname[i][0] = '0' + (i + 1);
		dev_volname[i][1] = 0;
		{
			char *m = (p->type == 0x07) ? "NTFS " : ((p->type == 0x0c || p->type == 0x0b) ? "FAT32 " : "RAW ");
			while (m[k] != 0) { dev_vol[i][j++] = m[k++]; }
		}
		szstr(t, p->sectors * 512);
		k = 0; while (t[k] != 0) { dev_vol[i][j++] = t[k++]; }
		dev_vol[i][j] = 0;
		f32_stat(st);
		d->row[d->n].level = 2;
		d->row[d->n].kind = 7;
		d->row[d->n].name = dev_volname[i];
		d->row[d->n].detail = dev_vol[i];
		d->row[d->n].ok = (p->lba == st[3]) ? 1 : (p->type == 0x07 ? 1 : 0);
		d->n++;
	}

	d->row[d->n].level = 1; d->row[d->n].kind = 8; d->row[d->n].name = L_DEV_TIMER; d->row[d->n].detail = "PIT 100Hz"; d->row[d->n].ok = 1; d->n++;
	d->row[d->n].level = 1; d->row[d->n].kind = 9; d->row[d->n].name = L_DEV_PIC; d->row[d->n].detail = "8259A x2"; d->row[d->n].ok = 1; d->n++;
	d->row[d->n].level = 1; d->row[d->n].kind = 10; d->row[d->n].name = L_DEV_FONT; d->row[d->n].detail = "HZK16 7445"; d->row[d->n].ok = (cn_ready() != 0); d->n++;

	/* 网卡（v5） */
	{
		int k = 0, j = 0;
		char *m = "RTL8139 PCI, ";
		while (m[k] != 0) { dev_net[j++] = m[k++]; }
		if (net_ready != 0) {
			char *a = "MAC ";
			k = 0; while (a[k] != 0) { dev_net[j++] = a[k++]; }
			for (k = 0; k < 6; k++) {
				dev_net[j++] = nw_hex(net_mac[k] >> 4);
				dev_net[j++] = nw_hex(net_mac[k] & 15);
				if (k != 5) { dev_net[j++] = ':'; }
			}
			if (net_ip != 0) {
				char *b = "  IP ";
				k = 0; while (b[k] != 0) { dev_net[j++] = b[k++]; }
				net_ip_str(t, net_ip);
				k = 0; while (t[k] != 0 && j < 60) { dev_net[j++] = t[k++]; }
			}
		} else {
			char *a = "not detected";
			k = 0; while (a[k] != 0) { dev_net[j++] = a[k++]; }
		}
		dev_net[j] = 0;
	}
	d->row[d->n].level = 1; d->row[d->n].kind = 11; d->row[d->n].name = L_DEV_NET; d->row[d->n].detail = dev_net; d->row[d->n].ok = (net_ready != 0); d->n++;
	return;
}

static void dv_icon(unsigned char *v, int w, int kind, int x, int y)
{
	if (kind == 0) {
		boxfill8(v, w, COL8_000000, x, y, x + 15, y + 11);
		boxfill8(v, w, COL8_0080ff, x + 1, y + 1, x + 14, y + 10);
		boxfill8(v, w, COL8_848484, x + 5, y + 12, x + 10, y + 13);
		boxfill8(v, w, COL8_000000, x + 3, y + 14, x + 12, y + 14);
	} else if (kind == 1) {
		boxfill8(v, w, COL8_000000, x + 4, y + 2, x + 11, y + 13);
		boxfill8(v, w, COL8_c6c6c6, x + 5, y + 3, x + 10, y + 12);
		boxfill8(v, w, COL8_000000, x + 6, y + 5, x + 9, y + 6);
	} else if (kind == 2) {
		boxfill8(v, w, COL8_000000, x + 2, y + 5, x + 13, y + 10);
		boxfill8(v, w, COL8_00ff00, x + 3, y + 6, x + 12, y + 9);
	} else if (kind == 3) {
		boxfill8(v, w, COL8_000000, x + 1, y + 2, x + 14, y + 10);
		boxfill8(v, w, COL8_0080ff, x + 2, y + 3, x + 13, y + 9);
		boxfill8(v, w, COL8_848484, x + 6, y + 11, x + 9, y + 12);
		boxfill8(v, w, COL8_000000, x + 3, y + 13, x + 12, y + 13);
	} else if (kind == 4) {
		boxfill8(v, w, COL8_000000, x + 1, y + 4, x + 14, y + 11);
		boxfill8(v, w, COL8_c6c6c6, x + 2, y + 5, x + 13, y + 10);
		boxfill8(v, w, COL8_000000, x + 3, y + 7, x + 12, y + 8);
	} else if (kind == 5) {
		boxfill8(v, w, COL8_000000, x + 4, y + 2, x + 11, y + 13);
		boxfill8(v, w, COL8_c6c6c6, x + 5, y + 3, x + 10, y + 12);
		boxfill8(v, w, COL8_000000, x + 7, y + 3, x + 8, y + 6);
	} else if (kind == 6) {
		boxfill8(v, w, COL8_000000, x + 2, y + 3, x + 13, y + 12);
		boxfill8(v, w, COL8_c6c6c6, x + 3, y + 4, x + 12, y + 11);
		boxfill8(v, w, COL8_ffffff, x + 4, y + 5, x + 11, y + 6);
		boxfill8(v, w, COL8_00ff00, x + 11, y + 10, x + 12, y + 11);
	} else if (kind == 7) {
		boxfill8(v, w, COL8_000000, x + 3, y + 2, x + 12, y + 13);
		boxfill8(v, w, COL8_ffffff, x + 4, y + 3, x + 11, y + 12);
		boxfill8(v, w, COL8_000080, x + 5, y + 5, x + 10, y + 6);
	} else if (kind == 8) {
		boxfill8(v, w, COL8_000000, x + 2, y + 4, x + 13, y + 11);
		boxfill8(v, w, COL8_ffffff, x + 3, y + 5, x + 12, y + 10);
		boxfill8(v, w, COL8_000080, x + 7, y + 6, x + 8, y + 8);
	} else if (kind == 9) {
		boxfill8(v, w, COL8_000000, x + 3, y + 3, x + 12, y + 12);
		boxfill8(v, w, COL8_ffff00, x + 4, y + 4, x + 11, y + 11);
	} else {
		boxfill8(v, w, COL8_000000, x + 3, y + 2, x + 12, y + 13);
		boxfill8(v, w, COL8_ffffff, x + 4, y + 3, x + 11, y + 12);
		boxfill8(v, w, COL8_000080, x + 5, y + 5, x + 7, y + 6);
		boxfill8(v, w, COL8_000080, x + 5, y + 6, x + 6, y + 10);
	}
	return;
}

static void dv_draw(struct DVDATA *d)
{
	struct SHEET *sht = d->sht;
	int i, x, y, row, bg, fg;
	char s[96], t[16];

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, DV_PANEL_X - 6, DV_H - 26);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, 26, DV_PANEL_X - 6, 42);
	tx(sht, 12, 27, COL8_000000, COL8_c6c6c6, L_DEV_TREE);

	for (i = 0; i < d->n; i++) {
		row = DV_TOP + i * DV_ROW_H;
		if (row > DV_H - 40) {
			break;
		}
		bg = (i == d->sel) ? COL8_000080 : COL8_ffffff;
		fg = (i == d->sel) ? COL8_ffffff : COL8_000000;
		boxfill8(sht->buf, sht->bxsize, bg, 8, row, DV_PANEL_X - 7, row + DV_ROW_H - 1);
		x = 14 + d->row[i].level * 16;
		dv_icon(sht->buf, sht->bxsize, d->row[i].kind, x, row + 1);
		tx(sht, x + 22, row + 1, fg, bg, d->row[i].name);
		/* 状态点 */
		if (d->row[i].ok != 0) {
			boxfill8(sht->buf, sht->bxsize, RGB6(0, 4, 0), DV_PANEL_X - 22, row + 6, DV_PANEL_X - 18, row + 10);
		} else {
			boxfill8(sht->buf, sht->bxsize, COL8_ff0000, DV_PANEL_X - 22, row + 6, DV_PANEL_X - 18, row + 10);
		}
	}

	/* 右侧属性 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, DV_PANEL_X, 26, DV_W - 9, DV_H - 26);
	tx(sht, DV_PANEL_X + 8, 27, COL8_000000, COL8_c6c6c6, L_DEV_PROP);
	if (d->sel >= 0 && d->sel < d->n) {
		struct DEVROW *r = &d->row[d->sel];
		boxfill8(sht->buf, sht->bxsize, COL8_ffffff, DV_PANEL_X + 6, 44, DV_W - 13, DV_H - 34);
		tx(sht, DV_PANEL_X + 12, 50, COL8_000000, COL8_ffffff, L_DEV_NAME);
		tx(sht, DV_PANEL_X + 12, 70, COL8_000000, COL8_ffffff, r->name);
		tx(sht, DV_PANEL_X + 12, 96, COL8_000000, COL8_ffffff, L_DEV_STAT);
		tx(sht, DV_PANEL_X + 12, 116, r->ok ? RGB6(0, 4, 0) : COL8_ff0000, COL8_ffffff,
			r->ok ? L_DEV_OK : L_DEV_NA);
		tx(sht, DV_PANEL_X + 12, 142, COL8_000000, COL8_ffffff, L_DEV_INFO);
		/* 详情按宽度折行（简单按 20 字符切） */
		{
			int k = 0, j = 0, line = 0;
			while (r->detail[k] != 0 && line < 6) {
				s[j++] = r->detail[k++];
				if (j >= 20) {
					s[j] = 0;
					tx(sht, DV_PANEL_X + 12, 162 + line * 16, COL8_3c3c3c, COL8_ffffff, s);
					line++;
					j = 0;
				}
			}
			if (j > 0 && line < 6) {
				s[j] = 0;
				tx(sht, DV_PANEL_X + 12, 162 + line * 16, COL8_3c3c3c, COL8_ffffff, s);
			}
		}
	} else {
		tx(sht, DV_PANEL_X + 12, 50, COL8_848484, COL8_c6c6c6, L_DEV_NAME);
	}
	(void) t;
	sheet_refresh(sht, 3, 24, DV_W - 3, DV_H - 4);
	return;
}

void dev_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct DVDATA d;
	int msg, x, y, i;

	d.sht = sht;
	d.sel = 0;
	task->cons = 0;
	(void) dummy; (void) arg;

	dv_build(&d);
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
				if (x < DV_PANEL_X && y >= DV_TOP) {
					i = (y - DV_TOP) / DV_ROW_H;
					if (i >= 0 && i < d.n) {
						d.sel = i;
						dv_draw(&d);
					}
				}
			} else if (msg == U2_LANG) {
				window_set_title(sht, L_WIN_DEV);
				dv_build(&d);
				dv_draw(&d);
			} else if (msg == 0x2003) {
					dv_draw(&d);
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					dv_draw(&d);
				}
			} else if (msg == U2_DOWN) {
				if (d.sel < d.n - 1) {
					d.sel++;
					dv_draw(&d);
				}
			} else if (msg == U2_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_devices(void)
{
	struct TASK *task;
	gui_open((int) &dev_task, L_WIN_DEV, DV_W, DV_H, 0, 0, &task);
	return;
}

/* ================= ?????v5? ================= */
#define NW_W	480
#define NW_H	368
#define NW_BT_Y	(NW_H - 62)
#define NW_BT_H	26
#define NW_BT_W	146
#define NW_BT1_X	12
#define NW_BT2_X	167
#define NW_BT3_X	322

struct NWDATA {
	struct SHEET *sht;
	char msg[120];
};

static char nw_hex(int v)
{
	if (v < 10) {
		return '0' + v;
	}
	return 'a' + (v - 10);
}

static void nw_macstr(char *d)
{
	int i, k = 0;
	for (i = 0; i < 6; i++) {
		d[k++] = nw_hex(net_mac[i] >> 4);
		d[k++] = nw_hex(net_mac[i] & 15);
		if (i != 5) {
			d[k++] = ':';
		}
	}
	d[k] = 0;
	return;
}

static void nw_kb(char *d, unsigned int bytes)
{
	unsigned int kb = bytes / 1024;
	int i, j;
	char t[12];

	i = uistr(t, kb);
	for (j = 0; j < i; j++) {
		d[j] = t[j];
	}
	d[i++] = ' ';
	d[i++] = 'K';
	d[i++] = 'B';
	d[i] = 0;
	return;
}

static void nw_draw(struct NWDATA *d)
{
	struct SHEET *sht = d->sht;
	char s[160], v[64];
	int y = 34;

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, NW_W - 9, NW_H - 8);
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_ADAPTER);
	tx(sht, 120, y, COL8_000080, COL8_ffffff, "RTL8139 10/100 Mbps Ethernet");
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_STATE);
	tx(sht, 120, y, net_ready ? RGB6(0, 4, 0) : COL8_ff0000, COL8_ffffff,
		net_ready ? L_NET_UP : L_NET_DOWN);
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_MAC);
	nw_macstr(v);
	tx(sht, 120, y, COL8_3c3c3c, COL8_ffffff, v);
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_IP);
	if (net_ip == 0) {
		tx(sht, 120, y, COL8_ff0000, COL8_ffffff, L_NET_NOIP);
	} else {
		net_ip_str(v, net_ip);
		tx(sht, 120, y, COL8_3c3c3c, COL8_ffffff, v);
	}
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_MASK);
	net_ip_str(v, net_mask);
	tx(sht, 120, y, COL8_3c3c3c, COL8_ffffff, v);
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_GW);
	net_ip_str(v, net_gw);
	tx(sht, 120, y, COL8_3c3c3c, COL8_ffffff, v);
	y += 22;
	tx(sht, 14, y, COL8_000000, COL8_ffffff, L_NET_DNS);
	net_ip_str(v, net_dns);
	tx(sht, 120, y, COL8_3c3c3c, COL8_ffffff, v);
	y += 26;

	/* ?? */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 12, y - 4, NW_W - 13, y + 42);
	tx(sht, 14, y, COL8_000000, COL8_c6c6c6, L_NET_TRAFFIC);
	sprintf(s, "%s %d / ", L_NET_TX, net_tx_pk);
	nw_kb(v, net_tx_by);
	{
		int i = 0, k;
		while (s[i] != 0) {
			i++;
		}
		for (k = 0; v[k] != 0 && i < 100; k++) {
			s[i++] = v[k];
		}
		s[i] = 0;
	}
	tx(sht, 14, y + 20, COL8_3c3c3c, COL8_c6c6c6, s);

	sprintf(s, "%s %d / ", L_NET_RX, net_rx_pk);
	nw_kb(v, net_rx_by);
	{
		int i = 0, k;
		while (s[i] != 0) {
			i++;
		}
		for (k = 0; v[k] != 0 && i < 100; k++) {
			s[i++] = v[k];
		}
		s[i] = 0;
	}
	tx(sht, 246, y + 20, COL8_3c3c3c, COL8_c6c6c6, s);

	/* ?? */
	btn3d(sht, NW_BT1_X, NW_BT_Y, NW_BT_W, NW_BT_H, L_NET_DHCP, 0);
	btn3d(sht, NW_BT2_X, NW_BT_Y, NW_BT_W, NW_BT_H, L_NET_PING, 0);
	btn3d(sht, NW_BT3_X, NW_BT_Y, NW_BT_W, NW_BT_H, L_NET_DNSQ, 0);

	/* ??? */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, NW_H - 26, NW_W - 9, NW_H - 9);
	if (d->msg[0] != 0) {
		tx(sht, 12, NW_H - 24, COL8_000000, COL8_ffffff, d->msg);
	} else {
		tx(sht, 12, NW_H - 24, COL8_848484, COL8_ffffff, L_NET_TIP);
	}
	sheet_refresh(sht, 3, 24, NW_W - 3, NW_H - 4);
	return;
}

static void nw_setmsg(struct NWDATA *d, char *a, char *b)
{
	int i = 0, k;
	while (d->msg[i] != 0 && i < 100) {
		i++;
	}
	for (k = 0; a[k] != 0 && i < 100; k++) {
		d->msg[i++] = a[k];
	}
	for (k = 0; b[k] != 0 && i < 116; k++) {
		d->msg[i++] = b[k];
	}
	d->msg[i] = 0;
	return;
}

void netw_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct NWDATA d;
	struct TIMER *timer;
	int msg, x, y, msec;
	unsigned int ip;
	char s[120], v[48];

	d.sht = sht;
	d.msg[0] = 0;
	task->cons = 0;
	(void) dummy; (void) arg;

	timer = timer_alloc();
	timer_init(timer, &task->fifo, 2);
	/* 不启动定时器：改成点击时刷新，避免 100ms 重绘 */

	nw_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == 2) {
				/* 定时刷新已停用 */
			} else if (msg == U2_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (NW_BT_Y <= y && y < NW_BT_Y + NW_BT_H) {
					if (x >= NW_BT1_X && x < NW_BT1_X + NW_BT_W) {
						d.msg[0] = 0;
						nw_setmsg(&d, L_NET_DHCP, " ...");
						nw_draw(&d);
						if (net_dhcp() != 0) {
							nw_setmsg(&d, L_NET_OK, " : ");
							net_ip_str(v, net_ip);
							nw_setmsg(&d, v, "");
						} else {
							nw_setmsg(&d, L_NET_FAIL, "");
						}
						nw_draw(&d);
					} else if (x >= NW_BT2_X && x < NW_BT2_X + NW_BT_W) {
						d.msg[0] = 0;
						if (net_ping(net_gw ? net_gw : 0x0a000202, 1000, (unsigned int *) &msec) != 0) {
							net_ip_str(v, net_gw);
							nw_setmsg(&d, L_NET_PING, " ");
							nw_setmsg(&d, v, " ");
							sprintf(s, "%d ms", msec);
							nw_setmsg(&d, s, "");
						} else {
							nw_setmsg(&d, L_NET_PING, " timeout");
						}
						nw_draw(&d);
					} else if (x >= NW_BT3_X && x < NW_BT3_X + NW_BT_W) {
						d.msg[0] = 0;
						nw_setmsg(&d, L_NET_DNSQ, " ...");
						nw_draw(&d);
						ip = 0;
						if (net_resolve("example.com", &ip) != 0) {
							net_ip_str(v, ip);
							d.msg[0] = 0;
							nw_setmsg(&d, "example.com = ", v);
						} else {
							nw_setmsg(&d, L_NET_FAIL, "");
						}
						nw_draw(&d);
					}
				}
				} else if (msg == U2_LANG) {
					window_set_title(sht, L_WIN_NET);
					nw_draw(&d);
				} else if (msg == 0x2003) {
						nw_draw(&d);
				} else if (msg == U2_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
				timer_cancel(timer);
				gui_close_self(sht);
			}
		}
	}
	return;
}

/* ===================================================================
 *  画图 —— 用内核 GDI 实现的简易画板（画笔 / 直线 / 矩形 / 圆 / 演示图）
 * =================================================================== */

#define PW_W	640
#define PW_H	500
#define PW_TB_Y	28
#define PW_TB_H	22
#define PW_CX	8
#define PW_CY	56
#define PW_CW	(PW_W - 17)
#define PW_CH	(PW_H - 65)

#define PT_PEN		0
#define PT_LINE		1
#define PT_RECT		2
#define PT_CIRC		3

static int pcol[8] = {
	COL8_000000, COL8_FF0000, COL8_00FF00, COL8_0000FF,
	COL8_FFFF00, COL8_FF00FF, COL8_00FFFF, COL8_FFFFFF
};

struct PAINT {
	struct SHEET *sht;
	struct GDIDC dc;
	int tool;
	int color;
	int penw;
	int drawing;
	int x0, y0, x1, y1;
	int prevok;
};

/* sin 的抛物線近似：a 单位 0.1 度，返回 -1000..1000（无浮点） */
static int psin(int a)
{
	int s, y;

	a = a % 3600;
	if (a < 0) {
		a += 3600;
	}
	if (a >= 1800) {
		s = -1;
		a -= 1800;
	} else {
		s = 1;
	}
	y = (4 * a * (1800 - a)) / 1800;	/* 0..1800 */
	return s * y * 1000 / 1800;
}

static int pcos(int a)
{
	return psin(a + 900);
}

static void paint_shape(struct PAINT *d, int x0, int y0, int x1, int y1)
{
	struct GDIDC *g;

	g = &d->dc;
	if (d->tool == PT_LINE) {
		gdi_line(g, x0, y0, x1, y1);
	} else if (d->tool == PT_RECT) {
		gdi_rect(g, x0, y0, x1, y1);
	} else if (d->tool == PT_CIRC) {
		int rx, ry;

		rx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
		ry = (y1 > y0) ? (y1 - y0) : (y0 - y1);
		if (rx < 2 || ry < 2) {
			return;
		}
		gdi_ellipse(g, (x0 + x1) / 2, (y0 + y1) / 2, rx / 2, ry / 2, 0);
	}
	return;
}

static void paint_fillbg(struct PAINT *d)
{
	struct SHEET *s;
	int x, i;

	s = d->sht;
	/* 只填工具栏带与四周边缘：画布区不动，避免把画作擦成灰底 */
	boxfill8(s->buf, s->bxsize, COL8_c6c6c6, 0, 24, PW_W - 1, PW_CY - 2);
	boxfill8(s->buf, s->bxsize, COL8_c6c6c6, 0, PW_CY + PW_CH + 2, PW_W - 1, PW_H - 2);
	boxfill8(s->buf, s->bxsize, COL8_c6c6c6, 0, PW_CY - 2, PW_CX - 2, PW_CY + PW_CH + 1);
	boxfill8(s->buf, s->bxsize, COL8_c6c6c6, PW_CX + PW_CW + 2, PW_CY - 2, PW_W - 1, PW_CY + PW_CH + 1);
	/* 工具栏色块 */
	for (i = 0; i < 8; i++) {
		x = 8 + i * 22;
		boxfill8(s->buf, s->bxsize, pcol[i], x, PW_TB_Y + 3, x + 17, PW_TB_Y + 19);
		boxfill8(s->buf, s->bxsize, (i == d->color) ? COL8_000000 : COL8_848484,
			x, PW_TB_Y + 3, x + 17, PW_TB_Y + 4);
		boxfill8(s->buf, s->bxsize, (i == d->color) ? COL8_000000 : COL8_848484,
			x, PW_TB_Y + 18, x + 17, PW_TB_Y + 19);
	}
	return;
}

static void paint_toolbar(struct PAINT *d)
{
	struct SHEET *s;
	static char *labs[4] = {0, 0, 0, 0};
	int i, x;
	char *names[4];

	names[0] = L_PT_PEN;
	names[1] = L_PT_LINE;
	names[2] = L_PT_RECT;
	names[3] = L_PT_CIRC;
	(void) labs;
	s = d->sht;
	for (i = 0; i < 4; i++) {
		x = 196 + i * 58;
		btn3d(s, x, PW_TB_Y, 54, PW_TB_H, names[i], (d->tool == i) ? 1 : 0);
	}
	for (i = 0; i < 3; i++) {
		x = 436 + i * 26;
		btn3d(s, x, PW_TB_Y, 22, PW_TB_H, (i == 0) ? "1" : ((i == 1) ? "2" : "3"),
			(d->penw == i + 1) ? 1 : 0);
	}
	btn3d(s, 522, PW_TB_Y, 52, PW_TB_H, L_PT_CLR, 0);
	btn3d(s, 580, PW_TB_Y, 52, PW_TB_H, L_PT_DEMO, 0);
	return;
}

static void paint_canvas(struct PAINT *d)
{
	struct SHEET *s;

	s = d->sht;
	/* 画布边框 + 白底 */
	boxfill8(s->buf, s->bxsize, COL8_848484, PW_CX - 2, PW_CY - 2, PW_CX + PW_CW + 1, PW_CY + PW_CH + 1);
	boxfill8(s->buf, s->bxsize, COL8_ffffff, PW_CX - 1, PW_CY - 1, PW_CX + PW_CW, PW_CY + PW_CH);
	sheet_refresh(s, PW_CX - 2, PW_CY - 2, PW_CX + PW_CW + 2, PW_CY + PW_CH + 2);
	return;
}

/* 演示图：网格 / 坐标轴 / 三条正弦 / 圆 / 渐变 / 五角星 / 圆角矩形 / 文字 */
static void paint_demo(struct PAINT *d)
{
	struct GDIDC *g;
	int i, x, y, k, pts[20], cx, cy, r, a;
	int cs[3];

	g = &d->dc;
	gdi_xor(g, 0);
	gdi_penw(g, 1);
	gdi_pen(g, COL8_ffffff);
	gdi_brush(g, COL8_ffffff);
	gdi_clear(g);

	/* 网格 */
	gdi_pen(g, RGB6(5, 5, 5));
	for (x = 0; x < PW_CW; x += 32) {
		gdi_line(g, x, 0, x, PW_CH - 1);
	}
	for (y = 0; y < PW_CH; y += 32) {
		gdi_line(g, 0, y, PW_CW - 1, y);
	}

	/* 坐标轴 */
	gdi_pen(g, COL8_000000);
	gdi_line(g, 0, PW_CH / 2, PW_CW - 1, PW_CH / 2);
	gdi_line(g, PW_CW / 2, 0, PW_CW / 2, PW_CH - 1);

	/* 三条正弦曲线（红 / 绿 / 蓝） */
	cs[0] = COL8_FF0000;
	cs[1] = COL8_008400;
	cs[2] = COL8_0000FF;
	for (k = 0; k < 3; k++) {
		gdi_pen(g, cs[k]);
		gdi_moveto(g, 0, PW_CH / 2);
		for (x = 0; x < PW_CW; x++) {
			y = PW_CH / 2 - psin(x * 8 + k * 600) * 60 / 1000;
			gdi_lineto(g, x, y);
		}
	}

	/* 左：填充圆 + 同心圆 */
	gdi_pen(g, COL8_000000);
	gdi_brush(g, COL8_FFFF00);
	gdi_circle(g, 110, PW_CH - 130, 62, 1);
	gdi_circle(g, 110, PW_CH - 130, 62, 0);
	gdi_circle(g, 110, PW_CH - 130, 40, 0);
	gdi_circle(g, 110, PW_CH - 130, 20, 0);

	/* 右上：渐变矩形 */
	gdi_gradv(g, 400, 30, 600, 150, COL8_0000FF, gdi_rgb(255, 255, 255));
	gdi_pen(g, COL8_000000);
	gdi_rect(g, 400, 30, 600, 150);

	/* 右下：圆角矩形 + 椭圆 */
	gdi_pen(g, COL8_000000);
	gdi_brush(g, RGB6(0, 5, 5));
	gdi_fillrect(g, 400, PW_CH - 140, 600, PW_CH - 60);
	gdi_gradv(g, 401, PW_CH - 139, 599, PW_CH - 61, RGB6(0, 3, 5), RGB6(5, 5, 5));
	gdi_roundrect(g, 400, PW_CH - 140, 600, PW_CH - 60, 12);
	gdi_brush(g, COL8_FF00FF);
	gdi_ellipse(g, 500, PW_CH - 100, 60, 24, 1);
	gdi_ellipse(g, 500, PW_CH - 100, 60, 24, 0);

	/* 左中：五角星（多边形填充） */
	cx = 110;
	cy = 60;
	r = 58;
	for (i = 0; i < 10; i++) {
		a = -900 + i * 360;
		if ((i % 2) == 0) {
			pts[i * 2 + 0] = cx + pcos(a) * r / 1000;
			pts[i * 2 + 1] = cy + psin(a) * r / 1000;
		} else {
			pts[i * 2 + 0] = cx + pcos(a) * 24 / 1000;
			pts[i * 2 + 1] = cy + psin(a) * 24 / 1000;
		}
	}
	gdi_pen(g, COL8_840000);
	gdi_brush(g, COL8_FF0000);
	gdi_poly(g, pts, 10, 1);

	/* 文字（中英混排） */
	gdi_text(g, 8, PW_CH - 26, COL8_000000, -1, L_PT_GDI);

	gdi_flush(g);
	return;
}

void paint_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task;
	struct PAINT d;
	int msg, x, y, oldx, oldy;

	task = task_now();
	d.sht = sht;
	d.tool = PT_PEN;
	d.color = 0;
	d.penw = 2;
	d.drawing = 0;
	d.prevok = 0;
	d.x0 = 0;
	d.y0 = 0;
	(void) dummy;
	(void) arg;

	gdi_init(&d.dc, sht, PW_CX, PW_CY, PW_CW, PW_CH);

	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 24, PW_W - 1, PW_H - 2);
	paint_fillbg(&d);
	paint_toolbar(&d);
	paint_canvas(&d);
	sheet_refresh(sht, 0, 24, PW_W, PW_H);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();

		if (msg == U2_CLICK || msg == U2_MOVE || msg == U2_RELEASE) {
			if (msg == U2_RELEASE) {
				if (d.drawing != 0) {
					if (d.tool != PT_PEN && d.prevok != 0) {	/* 擦掉预览 */
						gdi_xor(&d.dc, 1);
						gdi_pen(&d.dc, pcol[d.color]);
						paint_shape(&d, d.x0, d.y0, d.x1, d.y1);
						gdi_flush(&d.dc);
					}
					if (d.tool != PT_PEN) {
						gdi_xor(&d.dc, 0);
						gdi_pen(&d.dc, pcol[d.color]);
						gdi_penw(&d.dc, d.penw);
						paint_shape(&d, d.x0, d.y0, d.x1, d.y1);
						gdi_flush(&d.dc);
					}
					d.drawing = 0;
					d.prevok = 0;
				}
				continue;
			}
			io_cli();
			x = fifo32_get(&task->fifo);
			y = fifo32_get(&task->fifo);
			io_sti();

			if (msg == U2_CLICK) {
				/* 工具栏 */
				if (PW_TB_Y - 4 <= y && y < PW_TB_Y + PW_TB_H + 4) {
					if (8 <= x && x < 8 + 8 * 22 && PW_TB_Y <= y && y < PW_TB_Y + PW_TB_H) {
						d.color = (x - 8) / 22;
						if (d.color > 7) {
							d.color = 7;
						}
					} else if (196 <= x && x < 196 + 4 * 58) {
						d.tool = (x - 196) / 58;
						if (d.tool > 3) {
							d.tool = 3;
						}
					} else if (436 <= x && x < 436 + 3 * 26) {
						d.penw = (x - 436) / 26 + 1;
					} else if (522 <= x && x < 574) {
						gdi_xor(&d.dc, 0);
						gdi_brush(&d.dc, COL8_ffffff);
						gdi_clear(&d.dc);
						gdi_flush(&d.dc);
					} else if (580 <= x && x < 632) {
						paint_demo(&d);
					}
					paint_fillbg(&d);
					paint_toolbar(&d);
					sheet_refresh(sht, 0, PW_TB_Y - 4, PW_W, PW_TB_Y + PW_TB_H + 4);
					continue;
				}
				/* 画布内：开始绘制 */
				x -= PW_CX;
				y -= PW_CY;
				if (0 <= x && x < PW_CW && 0 <= y && y < PW_CH) {
					d.drawing = 1;
					d.prevok = 0;
					d.x0 = x;
					d.y0 = y;
					d.x1 = x;
					d.y1 = y;
					if (d.tool == PT_PEN) {
						gdi_xor(&d.dc, 0);
						gdi_pen(&d.dc, pcol[d.color]);
						gdi_penw(&d.dc, d.penw);
						gdi_pset(&d.dc, x, y);
						gdi_flush(&d.dc);
					}
				}
				continue;
			}

			/* U2_MOVE */
			if (d.drawing == 0) {
				continue;
			}
			x -= PW_CX;
			y -= PW_CY;
			if (x < 0) { x = 0; }
			if (y < 0) { y = 0; }
			if (x > PW_CW - 1) { x = PW_CW - 1; }
			if (y > PW_CH - 1) { y = PW_CH - 1; }
			if (d.tool == PT_PEN) {
				gdi_xor(&d.dc, 0);
				gdi_pen(&d.dc, pcol[d.color]);
				gdi_penw(&d.dc, d.penw);
				gdi_line(&d.dc, d.x1, d.y1, x, y);
				gdi_flush(&d.dc);
				d.x1 = x;
				d.y1 = y;
			} else {
				oldx = d.x1;
				oldy = d.y1;
				if (d.prevok != 0) {					/* 擦掉上一帧预览 */
					gdi_xor(&d.dc, 1);
					gdi_pen(&d.dc, pcol[d.color]);
					gdi_penw(&d.dc, 1);
					paint_shape(&d, d.x0, d.y0, oldx, oldy);
				}
				d.x1 = x;
				d.y1 = y;
				gdi_xor(&d.dc, 1);
				gdi_pen(&d.dc, pcol[d.color]);
				gdi_penw(&d.dc, 1);
				paint_shape(&d, d.x0, d.y0, x, y);
				gdi_flush(&d.dc);
				d.prevok = 1;
			}
			continue;
		}

		if (msg == U2_LANG) {
			window_set_title(sht, L_WIN_PAINT);
			boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 24, PW_W - 1, PW_H - 2);
			paint_fillbg(&d);
			paint_toolbar(&d);
			paint_canvas(&d);
			sheet_refresh(sht, 0, 24, PW_W, PW_H);
		} else if (msg == U2_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
			gui_close_self(sht);
		}
	}
	return;
}

void ui_open_paint(void)
{
	struct TASK *task;
	struct SHEET *sht;

	sht = gui_open((int) &paint_task, L_WIN_PAINT, PW_W, PW_H, 0, 0, &task);
	sht->flags |= 0x400;		/* paint window is not maximizable */
	return;
}

void ui_open_net(void)
{
	struct TASK *task;
	gui_open((int) &netw_task, L_WIN_NET, NW_W, NW_H, 0, 0, &task);
	return;
}

/* ================= 关于 MyOS ================= */
#define AB_W	452
#define AB_H	316




/* ================= 注册表编辑器 ================= */
#define RG_W	492
#define RG_H	384
#define RG_ROWS	11
#define RG_RH	20
#define RG_TOP	86

struct RGDATA {
	struct SHEET *sht;
	int sel, top;
	int edit;
	char buf[52];
	int blen;
};

static void rg_draw(struct RGDATA *d)
{
	struct SHEET *sht = d->sht;
	char s[80], t[12];
	int i, y, n, xv;

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, RG_W - 9, RG_H - 30);
	/* 表头 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, 26, RG_W - 9, RG_TOP - 2);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, RG_W - 9, 26);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 8, RG_TOP - 2, RG_W - 9, RG_TOP - 2);
	tx(sht, 16, 30, COL8_000000, COL8_c6c6c6, L_REG_NAME);
	tx(sht, 210, 30, COL8_000000, COL8_c6c6c6, L_REG_VAL);

	/* 说明 + 路径 */
	s[0] = 0;
	uicat(s, "HKEY_LOCAL_MACHINE\\SYS      ");
	n = reg_count();
	uinum(t, (unsigned int) n);
	uicat(s, t);
	uicat(s, " keys   REG.DAT");
	tx(sht, 16, 52, COL8_3c3c3c, COL8_c6c6c6, s);

	/* 列表 */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, RG_TOP, RG_W - 9, RG_H - 30);
	xv = 210;
	for (i = 0; i < RG_ROWS; i++) {
		n = d->top + i;
		if (n >= reg_count()) {
			break;
		}
		y = RG_TOP + i * RG_RH;
		if (n == d->sel) {
			boxfill8(sht->buf, sht->bxsize, COL8_000080, 9, y, RG_W - 10, y + RG_RH - 1);
			tx(sht, 16, y + 2, COL8_ffffff, COL8_000080, reg_key(n));
			tx(sht, xv, y + 2, COL8_ffffff, COL8_000080, reg_val(n));
		} else {
			tx(sht, 16, y + 2, COL8_000000, COL8_ffffff, reg_key(n));
			tx(sht, xv, y + 2, COL8_3c3c3c, COL8_ffffff, reg_val(n));
		}
	}

	/* 底部输入行 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 3, RG_H - 30, RG_W - 4, RG_H - 4);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 3, RG_H - 30, RG_W - 4, RG_H - 30);
	if (d->edit != 0) {
		int x = 10;
		y = RG_H - 25;
		for (i = 0; i < d->blen; i++) {
			char c[2];
			c[0] = d->buf[i];
			c[1] = 0;
			putfonts8_asc(sht->buf, sht->bxsize, x, y, COL8_000000, c);
			x += 8;
		}
		boxfill8(sht->buf, sht->bxsize, COL8_000000, x, y, x, y + 14);
	} else {
		tx(sht, 10, RG_H - 25, COL8_3c3c3c, COL8_c6c6c6, L_REG_HINT);
	}
	sheet_refresh(sht, 3, 24, RG_W - 3, RG_H - 3);
	(void) s;
	return;
}

static void rg_commit(struct RGDATA *d)
{
	char k[20], v[48];
	int i = 0, j = 0, ok = 0;

	d->buf[d->blen] = 0;
	/* 解析 键=值 */
	while (d->buf[i] != 0 && d->buf[i] != '=' && j < 19) {
		k[j++] = d->buf[i++];
	}
	k[j] = 0;
	if (d->buf[i] == '=') {
		i++;
		j = 0;
		while (d->buf[i] != 0 && j < 47) {
			v[j++] = d->buf[i++];
		}
		v[j] = 0;
		if (k[0] != 0) {
			reg_set(k, v);
			ok = 1;
		}
	}
	d->edit = 0;
	d->blen = 0;
	d->buf[0] = 0;
	if (ok != 0) {
		reg_save();
		/* 顺便按新值生效语言/时区 */
	}
	rg_draw(d);
	return;
}

void reg_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct RGDATA d;
	int msg, x, y, i;
	(void) dummy; (void) arg;

	d.sht = sht;
	d.sel = 0;
	d.top = 0;
	d.edit = 0;
	d.blen = 0;
	d.buf[0] = 0;
	task->cons = 0;

	rg_draw(&d);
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
				if (y >= RG_TOP && y < RG_TOP + RG_ROWS * RG_RH) {
					i = d.top + (y - RG_TOP) / RG_RH;
					if (i >= 0 && i < reg_count()) {
						d.sel = i;
						rg_draw(&d);
					}
				} else if (y >= RG_H - 30) {
					d.edit = 1;
					d.blen = 0;
					d.buf[0] = 0;
					rg_draw(&d);
				}
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					if (d.sel < d.top) {
						d.top = d.sel;
					}
					rg_draw(&d);
				}
			} else if (msg == U2_DOWN) {
				if (d.sel < reg_count() - 1) {
					d.sel++;
					if (d.sel >= d.top + RG_ROWS) {
						d.top = d.sel - RG_ROWS + 1;
					}
					rg_draw(&d);
				}
			} else if (msg == U2_LANG) {
				window_set_title(sht, L_WIN_REG);
				rg_draw(&d);
			} else if (msg == 0x2003) {
					rg_draw(&d);
			} else if (msg == U2_CLOSE) {
				gui_close_self(sht);
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (d.edit != 0) {
					if (i == 0x0a) {
						rg_commit(&d);
					} else if (i == 0x1b) {
						d.edit = 0;
						d.blen = 0;
						rg_draw(&d);
					} else if (i == 0x08) {
						if (d.blen > 0) {
							d.blen--;
							rg_draw(&d);
						}
					} else if (0x20 <= i && i <= 0x7e && d.blen < 50) {
						d.buf[d.blen] = (char) i;
						d.blen++;
						d.buf[d.blen] = 0;
						rg_draw(&d);
					}
					continue;
				}
				if (i == 0x1b) {
					gui_close_self(sht);
				} else if (i == 0x0a) {
					d.edit = 1;
					d.blen = 0;
					d.buf[0] = 0;
					rg_draw(&d);
				}
			}
		}
	}
	return;
}

void ui_open_registry(void)
{
	struct TASK *task;
	gui_open((int) &reg_task, L_WIN_REG, RG_W, RG_H, 0, 0, &task);
	return;
}


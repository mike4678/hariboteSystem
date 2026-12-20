/* dispset.c : 「显示设置」窗口（分辨率硬件枚举 + 壁纸选择） */
#include "bootpack.h"

#define DS_W		470
#define DS_H		392
#define DS_LIST_Y	56
#define DS_RH		20
#define DS_ROWS		10
#define DS_MAXM		26

#define U2_CLICK	0x2000
#define U2_UP		0x1048
#define U2_DOWN		0x1050
#define U2_CLOSE	4
#define U2_LANG		0x3000
#define WG_REDRAW	0x2003

static int ds_mw[DS_MAXM];
static int ds_mh[DS_MAXM];
static int ds_nm = -1;

static char *ds_itoa(int v, char *b)
{
	int i = 0, j, t;
	if (v == 0) { b[0] = '0'; b[1] = 0; return b; }
	while (v > 0 && i < 10) { b[i] = (char) ('0' + v % 10); v = v / 10; i++; }
	b[i] = 0;
	for (j = 0; j < i / 2; j++) { t = b[j]; b[j] = b[i - 1 - j]; b[i - 1 - j] = (char) t; }
	return b;
}

static int ds_vbe_rd(int idx)
{
	io_out16(0x1ce, idx);
	return io_in16(0x1cf);
}

/* 枚举硬件可支持的显示模式：读 VBE 显存容量按 32bpp 帧缓冲需求筛选（不实际切模式，避免破坏当前画面） */
static void ds_probe(void)
{
	static int cand[][2] = {
		{ 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 },
		{ 1280, 720 }, { 1280, 800 }, { 1280, 1024 }, { 1360, 768 },
		{ 1366, 768 }, { 1440, 900 }, { 1600, 900 }, { 1600, 1200 },
		{ 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2048, 1152 },
		{ 2560, 1080 }, { 2560, 1440 }, { 2560, 1600 }, { 3440, 1440 },
		{ 3840, 2160 }, { 4096, 2160 }, { 0, 0 }
	};
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned int vram;
	int i, w, h, ow, oh;

	ow = binfo->scrnx;
	oh = binfo->scrny;
	vram = (unsigned int) ds_vbe_rd(0x0a);	/* 显存，单位 64KB */
	if (vram == 0 || vram > 0xffff) {
		vram = 2048;			/* 读不到就当 128MB */
	}
	vram = (vram << 16) / 4;		/* 换算成 32bpp 可容纳的像素数 */
	ds_nm = 0;
	for (i = 0; cand[i][0] != 0 && ds_nm < DS_MAXM; i++) {
		w = cand[i][0];
		h = cand[i][1];
		if ((unsigned int) w * h > vram) {
			continue;
		}
		ds_mw[ds_nm] = w;
		ds_mh[ds_nm] = h;
		ds_nm++;
	}
	if (ds_nm == 0) {
		ds_mw[0] = ow;
		ds_mh[0] = oh;
		ds_nm = 1;
	}
	return;
}

/* ---- 壁纸列表 ---- */
#define WP_MAX	14
static char wp_name[WP_MAX][16];
static int wp_kind[WP_MAX];		/* 0..3 内置，10 = 磁盘上的图片 */
static int wp_n = 0;

static void ds_scan_wall(void)
{
	static char *bi = "系统壁纸A";
	struct FAT32ENT list[64];
	int i, n, k;

	wp_n = 0;
	for (i = 0; i < 4 && wp_n < WP_MAX; i++) {
		setname(wp_name[wp_n], "系统壁纸");
		wp_kind[wp_n] = i;
		wp_n++;
	}
	(void) bi;
	n = f32_list(list, 64);
	if (n < 0) {
		n = 0;
	}
	for (k = 0; k < n && wp_n < WP_MAX; k++) {
		char *p = list[k].name;
		int len = 0;
		while (p[len] != 0) {
			len++;
		}
		if (len < 5 || len > 13) {
			continue;
		}
		if (list[k].attr & 0x10) {
			continue;
		}
		if (!((p[len - 4] == '.' && (p[len - 3] == 'B' || p[len - 3] == 'b')
				&& (p[len - 2] == 'M' || p[len - 2] == 'm') && (p[len - 1] == 'P' || p[len - 1] == 'p'))
			|| (p[len - 4] == '.' && (p[len - 3] == 'J' || p[len - 3] == 'j')
				&& (p[len - 2] == 'P' || p[len - 2] == 'p') && (p[len - 1] == 'G' || p[len - 1] == 'g')))) {
			continue;
		}
		for (i = 0; i < 15 && p[i] != 0; i++) {
			wp_name[wp_n][i] = p[i];
		}
		wp_name[wp_n][i] = 0;
		wp_kind[wp_n] = 10;
		wp_n++;
	}
	if (wp_n == 0) {
		wp_name[0][0] = 0;
	}
	return;
}

/* ---- 绘制 ---- */
struct DSDATA {
	struct SHEET *sht;
	int tab;		/* 0 = 分辨率，1 = 壁纸 */
	int sel, top;
	int done;
	int err;
};

static void ds_tx(struct SHEET *sht, int x, int y, int fg, int bg, char *s)
{
	putcn8_asc_sht(sht, x, y, fg, bg, s, cn_strwidth(s));
	return;
}

static void ds_draw(struct DSDATA *d)
{
	struct SHEET *sht = d->sht;
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	char s[96], t[16];
	int i, y, n, x, w;

	/* 选项卡 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 24, DS_W - 1, DS_H - 1);
	boxfill8(sht->buf, sht->bxsize, d->tab == 0 ? COL8_ffffff : COL8_848484,
			10, 26, 118, 47);
	boxfill8(sht->buf, sht->bxsize, d->tab == 1 ? COL8_ffffff : COL8_848484,
			124, 26, 232, 47);
	ds_tx(sht, 26, 31, COL8_000000, d->tab == 0 ? COL8_ffffff : COL8_848484, "分辨率");
	ds_tx(sht, 148, 31, COL8_000000, d->tab == 1 ? COL8_ffffff : COL8_848484, "壁纸");

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 50, DS_W - 9, DS_H - 92);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 8, 50, DS_W - 9, 50);

	if (d->tab == 0) {
		n = ds_nm;
		if (n < 0) {
			n = 0;
		}
		for (i = 0; i < DS_ROWS; i++) {
			int k = d->top + i;
			char ws[12], hs[12];
			if (k >= n) {
				break;
			}
			ds_itoa(ds_mw[k], ws);
			ds_itoa(ds_mh[k], hs);
			y = DS_LIST_Y + i * DS_RH;
			if (k == d->sel) {
				boxfill8(sht->buf, sht->bxsize, COL8_000080, 9, y, DS_W - 10, y + DS_RH - 1);
				ds_tx(sht, 18, y + 2, COL8_ffffff, COL8_000080, ws);
			} else {
				ds_tx(sht, 18, y + 2, COL8_000000, COL8_ffffff, ws);
			}
			x = 18 + cn_strwidth(ws);
			s[0] = 'x';
			s[1] = 0;
			ds_tx(sht, x, y + 2, k == d->sel ? COL8_ffffff : COL8_000000,
					k == d->sel ? COL8_000080 : COL8_ffffff, s);
			ds_tx(sht, x + 10, y + 2, k == d->sel ? COL8_ffffff : COL8_000000,
					k == d->sel ? COL8_000080 : COL8_ffffff, hs);
			/* 当前分辨率标记 */
			if (ds_mw[k] == binfo->scrnx && ds_mh[k] == binfo->scrny) {
				ds_tx(sht, 220, y + 2, k == d->sel ? COL8_ffffff : COL8_000080,
						k == d->sel ? COL8_000080 : COL8_ffffff, "（当前）");
			}
		}
		if (n == 0) {
			ds_tx(sht, 18, DS_LIST_Y + 2, COL8_3c3c3c, COL8_ffffff, "正在探测硬件分辨率…");
		}
		s[0] = 0;
		uicat(s, "共 ");
		uinum(t, (unsigned int) n);
		uicat(s, t);
		uicat(s, " 个显存可承载的模式，应用时逐个校验");
		ds_tx(sht, 12, DS_H - 84, COL8_3c3c3c, COL8_ffffff, s);
	} else {
		for (i = 0; i < DS_ROWS; i++) {
			int k = d->top + i;
			if (k >= wp_n) {
				break;
			}
			y = DS_LIST_Y + i * DS_RH;
			if (wp_kind[k] < 4) {
				s[0] = 0;
				uicat(s, "系统壁纸 ");
				t[0] = (char) ('1' + wp_kind[k]);
				t[1] = 0;
				uicat(s, t);
				uicat(s, "  （内置渐变）");
			} else {
				s[0] = 0;
				uicat(s, wp_name[k]);
				uicat(s, "   （磁盘图片）");
			}
			if (k == d->sel) {
				boxfill8(sht->buf, sht->bxsize, COL8_000080, 9, y, DS_W - 10, y + DS_RH - 1);
				ds_tx(sht, 18, y + 2, COL8_ffffff, COL8_000080, s);
			} else {
				ds_tx(sht, 18, y + 2, COL8_000000, COL8_ffffff, s);
			}
		}
		ds_tx(sht, 12, DS_H - 84, COL8_3c3c3c, COL8_ffffff,
				"把 BMP / JPG 放到磁盘根目录，这里会自动列出");
	}

	/* 底部按钮 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, DS_H - 76, DS_W - 9, DS_H - 30);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 12, DS_H - 70, 96, DS_H - 42);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 12, DS_H - 42, 96, DS_H - 42);
	ds_tx(sht, 34, DS_H - 64, COL8_000000, COL8_ffffff, "应用");
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 108, DS_H - 70, 192, DS_H - 42);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 108, DS_H - 42, 192, DS_H - 42);
	ds_tx(sht, 130, DS_H - 64, COL8_000000, COL8_ffffff, "关闭");

	if (d->err != 0) {
		ds_tx(sht, 210, DS_H - 64, 0xFFC00000, COL8_c6c6c6, "壁纸加载失败（需 BMP/JPG）");
	} else {
		ds_tx(sht, 210, DS_H - 64, COL8_3c3c3c, COL8_c6c6c6, "↑↓ 选择，回车/应用 生效");
	}
	(void) w;
	sheet_refresh(sht, 0, 24, DS_W, DS_H);
	return;
}

static char *ds_itoa2(int v, char *b);

static void ds_apply(struct DSDATA *d)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	char s[64];

	d->err = 0;
	if (d->tab == 0) {
		if (d->sel < 0 || d->sel >= ds_nm) {
			return;
		}
		if (ds_mw[d->sel] == binfo->scrnx && ds_mh[d->sel] == binfo->scrny) {
			return;
		}
		if (kernel_set_mode(ds_mw[d->sel], ds_mh[d->sel]) != 0) {
			d->err = 1;
		} else {
			reg_set("SCRW", ds_itoa2(ds_mw[d->sel], s));
			reg_set("SCRH", ds_itoa2(ds_mh[d->sel], s));
			reg_save();
		}
		/* 换完分辨率整屏重画（含本窗口） */
		desktop_refresh_all();
	} else {
		if (d->sel < 0 || d->sel >= wp_n) {
			return;
		}
		if (wp_kind[d->sel] < 4) {
			g_wall = wp_kind[d->sel];
			reg_set("WALL", ds_itoa2(g_wall, s));
			reg_save();
			desktop_refresh_all();
		} else {
			if (wall_load_bmp(wp_name[d->sel]) == 0) {
				g_wall = 4;
				reg_set("WALL", "4");
				reg_set("WPATH", wp_name[d->sel]);
				reg_save();
				desktop_refresh_all();
			} else {
				d->err = 1;
			}
		}
	}
	ds_draw(d);
	return;
}

void disp_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct DSDATA d;
	int msg, x, y, i;

	(void) dummy; (void) arg;
	d.sht = sht;
	d.tab = 0;
	d.sel = 0;
	d.top = 0;
	d.err = 0;
	task->cons = 0;
	if (ds_nm < 0) {
		ds_probe();
	}
	ds_scan_wall();
	ds_draw(&d);
	/* 记住当前分辨率在列表里的位置 */
	for (i = 0; i < ds_nm; i++) {
		if (ds_mw[i] == ((struct BOOTINFO *) ADR_BOOTINFO)->scrnx
			&& ds_mh[i] == ((struct BOOTINFO *) ADR_BOOTINFO)->scrny) {
			d.sel = i;
			break;
		}
	}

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
				if (y >= 26 && y <= 47 && x >= 10 && x <= 118) {
					d.tab = 0;
					d.sel = 0;
					d.top = 0;
					ds_draw(&d);
				} else if (y >= 26 && y <= 47 && x >= 124 && x <= 232) {
					d.tab = 1;
					d.sel = 0;
					d.top = 0;
					ds_draw(&d);
				} else if (y >= DS_LIST_Y && y < DS_LIST_Y + DS_ROWS * DS_RH) {
					if (d.tab == 0) {
						i = d.top + (y - DS_LIST_Y) / DS_RH;
						if (i >= 0 && i < ds_nm) {
							d.sel = i;
							ds_draw(&d);
						}
					} else {
						i = d.top + (y - DS_LIST_Y) / DS_RH;
						if (i >= 0 && i < wp_n) {
							d.sel = i;
							ds_draw(&d);
						}
					}
				} else if (y >= DS_H - 70 && y <= DS_H - 42 && x >= 12 && x <= 96) {
					ds_apply(&d);
				} else if (y >= DS_H - 70 && y <= DS_H - 42 && x >= 108 && x <= 192) {
					gui_close_self(sht);
				}
			} else if (msg == U2_DOWN) {
				if (d.tab == 0) {
					if (d.sel < ds_nm - 1) {
						d.sel++;
						if (d.sel >= d.top + DS_ROWS) {
							d.top = d.sel - DS_ROWS + 1;
						}
						ds_draw(&d);
					}
				} else {
					if (d.sel < wp_n - 1) {
						d.sel++;
						if (d.sel >= d.top + DS_ROWS) {
							d.top = d.sel - DS_ROWS + 1;
						}
						ds_draw(&d);
					}
				}
			} else if (msg == U2_UP) {
				if (d.sel > 0) {
					d.sel--;
					if (d.sel < d.top) {
						d.top = d.sel;
					}
					ds_draw(&d);
				}
			} else if (msg == U2_CLOSE) {
				gui_close_self(sht);
			} else if (msg == WG_REDRAW) {
				ds_draw(&d);
			} else if (msg == U2_LANG) {
				window_set_title(sht, "显示设置");
				ds_draw(&d);
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (i == 0x0a) {
					ds_apply(&d);
				} else if (i == 0x1b) {
					gui_close_self(sht);
				}
			}
		}
	}
	return;
}

void ui_open_disp(void)
{
	struct TASK *task;
	gui_open((int) &disp_task, "显示设置", DS_W, DS_H, 0, 0, &task);
	return;
}

static char *ds_itoa2(int v, char *b)
{
	return ds_itoa(v, b);
}

/* 开机恢复上次的分辨率与壁纸（登录进桌面后调用一次） */
void disp_boot_apply(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	char w[16], h[16];
	char *p;
	char name[16];
	int i;

	p = reg_get("SCRW");
	if (p == 0) {
		/* 首次启动：默认 1280x720（显存放得下才切） */
		if (binfo->scrnx < 1280) {
			kernel_set_mode(1280, 720);
		}
		return;
	}
	if (p != 0) {
		for (i = 0; i < 15 && p[i] != 0; i++) { w[i] = p[i]; }
		w[i] = 0;
		p = reg_get("SCRH");
		if (p != 0) {
			for (i = 0; i < 15 && p[i] != 0; i++) { h[i] = p[i]; }
			h[i] = 0;
			i = 0;
			{
				int v = 0;
				while (w[i] >= '0' && w[i] <= '9') { v = v * 10 + (w[i] - '0'); i++; }
				name[0] = 0;
				i = 0;
				{
					int hh = 0;
					while (h[i] >= '0' && h[i] <= '9') { hh = hh * 10 + (h[i] - '0'); i++; }
					if (v >= 640 && hh >= 400 && (v != binfo->scrnx || hh != binfo->scrny)) {
						kernel_set_mode(v, hh);
					}
				}
			}
		}
	}
	i = reg_geti("WALL", -1);
	if (i >= 0 && i <= 3) {
		g_wall = i;
		desktop_refresh_all();
	} else if (i == 4) {
		p = reg_get("WPATH");
		if (p != 0) {
			for (i = 0; i < 15 && p[i] != 0; i++) { name[i] = p[i]; }
			name[i] = 0;
			if (wall_load_bmp(name) == 0) {
				g_wall = 4;
				desktop_refresh_all();
			}
		}
	}
	return;
}

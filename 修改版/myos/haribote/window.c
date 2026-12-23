/* �E�B���h�E�֌W */

#include "bootpack.h"

void make_window8(unsigned char *buf, int xsize, int ysize, char *title, char act)
{
	boxfill8(buf, xsize, COL8_C6C6C6, 0,         0,         xsize - 1, 0        );
	boxfill8(buf, xsize, COL8_FFFFFF, 1,         1,         xsize - 2, 1        );
	boxfill8(buf, xsize, COL8_C6C6C6, 0,         0,         0,         ysize - 1);
	boxfill8(buf, xsize, COL8_FFFFFF, 1,         1,         1,         ysize - 2);
	boxfill8(buf, xsize, COL8_848484, xsize - 2, 1,         xsize - 2, ysize - 2);
	boxfill8(buf, xsize, COL8_000000, xsize - 1, 0,         xsize - 1, ysize - 1);
	boxfill8(buf, xsize, COL8_C6C6C6, 2,         2,         xsize - 3, ysize - 3);
	boxfill8(buf, xsize, COL8_848484, 1,         ysize - 2, xsize - 2, ysize - 2);
	boxfill8(buf, xsize, COL8_000000, 0,         ysize - 1, xsize - 1, ysize - 1);
	make_wtitle8(buf, xsize, title, act);
	{
		int cx, cy, d2, r = 6, r2 = 36;
		unsigned int *bb = (unsigned int *) buf;
		for (cy = 0; cy < r; cy++) {
			for (cx = 0; cx < r; cx++) {
				d2 = (r - cx) * (r - cx) + (r - cy) * (r - cy);
				if (d2 > r2) {
					bb[cy * xsize + cx] = 0xFFFFFFFF;
					bb[cy * xsize + (xsize - 1 - cx)] = 0xFFFFFFFF;
					bb[(ysize - 1 - cy) * xsize + cx] = 0xFFFFFFFF;
					bb[(ysize - 1 - cy) * xsize + (xsize - 1 - cx)] = 0xFFFFFFFF;
				}
			}
		}
	}
	make_grip8(buf, xsize, ysize);
	return;
}

/* 右下角拉伸把手：三条斜线（白 + 灰阴影） */
void make_grip8(unsigned char *buf, int xsize, int ysize)
{
	int k, t, x1, y1;

	if (xsize < 48 || ysize < 48) {
		return;
	}
	for (k = 0; k < 3; k++) {
		x1 = xsize - 7 - k * 4;
		y1 = ysize - 7;
		for (t = 0; t < 4; t++) {
			((unsigned int *) buf)[(y1 - t) * xsize + (x1 - t)] = COL8_FFFFFF;
			((unsigned int *) buf)[(y1 - t + 1) * xsize + (x1 - t)] = COL8_848484;
		}
	}
	return;
}

/* 标题栏按钮图案：14 行 x 16 列。@=黑 $=阴影 Q=灰 其它=白 */
static char btn_close[14][17] = {
	"OOOOOOOOOOOOOOO@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQ@@QQQQ@@QQ$@",
	"OQQQQ@@QQ@@QQQ$@",
	"OQQQQQ@@@@QQQQ$@",
	"OQQQQQQ@@QQQQQ$@",
	"OQQQQQ@@@@QQQQ$@",
	"OQQQQ@@QQ@@QQQ$@",
	"OQQQ@@QQQQ@@QQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"O$$$$$$$$$$$$$$@",
	"@@@@@@@@@@@@@@@@"
};

static char btn_max[14][17] = {
	"OOOOOOOOOOOOOOO@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQ@@@@@@@QQQ$@",
	"OQQQ@QQQQQ@QQQ$@",
	"OQQQ@QQQQQ@QQQ$@",
	"OQQQ@QQQQQ@QQQ$@",
	"OQQQ@QQQQQ@QQQ$@",
	"OQQQ@@@@@@@QQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"O$$$$$$$$$$$$$$@",
	"@@@@@@@@@@@@@@@@"
};

static char btn_min[14][17] = {
	"OOOOOOOOOOOOOOO@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQ@@@@@@@QQQ$@",
	"OQQQ@@@@@@@QQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"OQQQQQQQQQQQQQ$@",
	"O$$$$$$$$$$$$$$@",
	"@@@@@@@@@@@@@@@@"
};

static void wbtn_draw(unsigned char *buf, int xsize, int x0, int y0, char pat[14][17])
{
	int x, y;
	int c;
	for (y = 0; y < 14; y++) {
		for (x = 0; x < 16; x++) {
			c = pat[y][x];
			if (c == '@') {
				c = COL8_000000;
			} else if (c == '$') {
				c = COL8_848484;
			} else if (c == 'Q') {
				c = COL8_C6C6C6;
			} else {
				c = COL8_FFFFFF;
			}
			((unsigned int *) buf)[(y0 + y) * xsize + (x0 + x)] = (unsigned int) c;
		}
	}
	return;
}

void make_wtitle8(unsigned char *buf, int xsize, char *title, char act)
{
	int tc, tbc;

	/* DWM 模式：标题栏由 dwm.exe 统一绘制，这里只下发标题文本与激活状态 */
	if (dwm_sid_of(buf) >= 0) {
		if (title[0] != 0) {
			dwm_set_title(buf, title, act);
		}
		return;
	}
	if (act != 0) {
		tc = COL8_FFFFFF;
		tbc = COL8_000084;
	} else {
		tc = COL8_C6C6C6;
		tbc = COL8_848484;
	}
	if (act != 0) {
		int yy, rr, gg, bb, cc, tt;
		for (yy = 3; yy <= 20; yy++) {
			tt = (yy - 3) * 100 / 17;
			rr = 126 - tt * 66 / 100;
			gg = 176 - tt * 76 / 100;
			bb = 238 - tt * 90 / 100;
			cc = 0xFF000000 | (rr << 16) | (gg << 8) | bb;
			boxfill8(buf, xsize, cc, 3, yy, xsize - 4, yy);
		}
		tc = COL8_ffffff;
	} else {
		boxfill8(buf, xsize, tbc, 3, 3, xsize - 4, 20);
	}
	/* 标题栏左侧应用图标 */
	boxfill8(buf, xsize, COL8_000000, 6, 5, 17, 16);
	boxfill8(buf, xsize, COL8_ffffff, 7, 6, 16, 15);
	boxfill8(buf, xsize, tbc, 7, 6, 16, 8);
	boxfill8(buf, xsize, COL8_3c3c3c, 8, 11, 15, 12);
	putcn8_asc(buf, xsize, 24, 4, tc, title);
	/* 右上角三个按钮：最小化 / 最大化 / 关闭 */
	wbtn_draw(buf, xsize, xsize - 51, 5, btn_min);
	wbtn_draw(buf, xsize, xsize - 36, 5, btn_max);
	wbtn_draw(buf, xsize, xsize - 21, 5, btn_close);
	return;
}

void putfonts8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l)
{
	struct TASK *task = task_now();
	boxfill8(sht->buf, sht->bxsize, b, x, y, x + l * 8 - 1, y + 15);
	if (task->langmode != 0 && task->langbyte1 != 0) {
		putfonts8_asc(sht->buf, sht->bxsize, x, y, c, s);
		sheet_refresh(sht, x - 8, y, x + l * 8, y + 16);
	} else {
		putfonts8_asc(sht->buf, sht->bxsize, x, y, c, s);
		sheet_refresh(sht, x, y, x + l * 8, y + 16);
	}
	return;
}

void make_textbox8(struct SHEET *sht, int x0, int y0, int sx, int sy, int c)
{
	int x1 = x0 + sx, y1 = y0 + sy;
	boxfill8(sht->buf, sht->bxsize, COL8_848484, x0 - 2, y0 - 3, x1 + 1, y0 - 3);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, x0 - 3, y0 - 3, x0 - 3, y1 + 1);
	boxfill8(sht->buf, sht->bxsize, COL8_FFFFFF, x0 - 3, y1 + 2, x1 + 1, y1 + 2);
	boxfill8(sht->buf, sht->bxsize, COL8_FFFFFF, x1 + 2, y0 - 3, x1 + 2, y1 + 2);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, x0 - 1, y0 - 2, x1 + 0, y0 - 2);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, x0 - 2, y0 - 2, x0 - 2, y1 + 0);
	boxfill8(sht->buf, sht->bxsize, COL8_C6C6C6, x0 - 2, y1 + 1, x1 + 0, y1 + 1);
	boxfill8(sht->buf, sht->bxsize, COL8_C6C6C6, x1 + 1, y0 - 2, x1 + 1, y1 + 1);
	boxfill8(sht->buf, sht->bxsize, c,           x0 - 1, y0 - 1, x1 + 0, y1 + 0);
	return;
}

void change_wtitle8(struct SHEET *sht, char act)
{
	int x, y, xsize = sht->bxsize;
	int c, tc_new, tbc_new, tc_old, tbc_old;
	char *buf = sht->buf;
	if ((sht->flags & SHTF_NOCHROME) != 0) {
		return;
	}
	if (dwm_sid_of(buf) >= 0) {
		dwm_set_title(buf, sht->title, act);
		return;
	}
	if (act != 0) {
		tc_new  = COL8_FFFFFF;
		tbc_new = COL8_000084;
		tc_old  = COL8_C6C6C6;
		tbc_old = COL8_848484;
	} else {
		tc_new  = COL8_C6C6C6;
		tbc_new = COL8_848484;
		tc_old  = COL8_FFFFFF;
		tbc_old = COL8_000084;
	}
	for (y = 3; y <= 20; y++) {
		for (x = 3; x <= xsize - 4; x++) {
			/* 右上角三个按钮区不参与换色，保持图案原样 */
			if (5 <= y && y <= 18 && xsize - 52 <= x && x <= xsize - 6) {
				continue;
			}
			c = buf[y * xsize + x];
			if (c == tc_old && x <= xsize - 22) {
				c = tc_new;
			} else if (c == tbc_old) {
				c = tbc_new;
			}
			((unsigned int *) buf)[y * xsize + x] = (unsigned int) c;
		}
	}
	sheet_refresh(sht, 3, 3, xsize, 21);
	return;
}

/* 语言切换 / 重命名：用当前语言的标题重画标题栏 */
void window_set_title(struct SHEET *sht, char *title)
{
	int act = ((sht->flags & 0x200) != 0) ? 1 : 0;
	int i;
	make_wtitle8(sht->buf, sht->bxsize, title, act);
	for (i = 0; i < 27 && title[i] != 0; i++) {
		sht->title[i] = title[i];
	}
	sht->title[i] = 0;
	sheet_refresh(sht, 3, 3, sht->bxsize, 21);
	return;
}

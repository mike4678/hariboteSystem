/*
 * logview.c - Log viewer (built-in internal app, ledger #70).
 * Lists root text/log files, shows the selected log read-only; scrollable.
 * Task-fifo pattern follows note.c / search.c.
 */

#include "bootpack.h"

#define LV_W        620
#define LV_H        420
#define LV_LISTW    150
#define LV_MAXF     24
#define LV_MAXLINE  200
#define LV_ROWS     22

/* GBK labels */
#define TITLE     "\xC8\xD5\xD6\xBE\xB2\xE9\xBF\xB4\xC6\xF7"  /* 日志查看器 */
#define BTN_REF   "\xCB\xA2\xD0\xC2"                          /* 刷新 */
#define LIST_HDR  "\xC8\xD5\xD6\xBE"                          /* 日志 */
#define NONE      "\xCE\xDE\xD5\xD2\xB5\xBD\xCE\xC4\xBC\xFE"  /* 无日志文件 */

static char lv_files[LV_MAXF][40];
static int lv_n = 0;
static int lv_sel = 0;
static unsigned char *lv_data = 0;
static int lv_size = 0;
static int lv_top = 0;
static int lv_lines = 0;
static unsigned char *lv_lp[LV_MAXLINE];
static int lv_ll[LV_MAXLINE];

/* case-insensitive extension match against a 4-char ".XXX" ext */
static int ext_eq(char *name, const char *ext)
{
	int i = 0, k;
	char x, y;
	while (name[i] != 0) { i++; }
	if (i < 4) { return 0; }
	for (k = 0; k < 4; k++) {
		x = name[i - 4 + k];
		y = ext[k];
		if (x >= 'a' && x <= 'z') { x = (char) (x - 'a' + 'A'); }
		if (y >= 'a' && y <= 'z') { y = (char) (y - 'a' + 'A'); }
		if (x != y) { return 0; }
	}
	return 1;
}

static void lv_enum(void)
{
	static struct FAT32ENT e[64];
	int n, i, k;
	lv_n = 0;
	if (f32_ready() != 1) { return; }
	n = f32_list_at(f32_root(), e, 64);
	for (i = 0; i < n && lv_n < LV_MAXF; i++) {
		if ((e[i].attr & 0x10) != 0) { continue; }	/* skip dirs */
		if (!ext_eq(e[i].name, ".TXT") && !ext_eq(e[i].name, ".LOG")) { continue; }
		k = 0;
		while (e[i].name[k] != 0 && k < 39) {
			lv_files[lv_n][k] = e[i].name[k];
			k++;
		}
		lv_files[lv_n][k] = 0;
		lv_n++;
	}
	return;
}

static void lv_parse(void)
{
	int i, l = 0, start = 0;
	lv_lines = 0;
	if (lv_data == 0 || lv_size <= 0) { return; }
	for (i = 0; i < lv_size; i++) {
		if (lv_data[i] == '\n') {
			if (l < LV_MAXLINE) {
				lv_lp[l] = lv_data + start;
				lv_ll[l] = i - start;
				l++;
			}
			start = i + 1;
		}
	}
	if (start < lv_size && l < LV_MAXLINE) {
		lv_lp[l] = lv_data + start;
		lv_ll[l] = lv_size - start;
		l++;
	}
	lv_lines = l;
	return;
}

static void lv_free_data(void)
{
	if (lv_data != 0) {
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) lv_data,
				(unsigned int) ((lv_size + 4095) & ~4095));
		lv_data = 0;
		lv_size = 0;
	}
	return;
}

static void lv_load(void)
{
	lv_free_data();
	if (lv_sel < 0 || lv_sel >= lv_n) { return; }
	lv_data = f32_readname(lv_files[lv_sel], &lv_size);
	lv_top = 0;
	lv_parse();
	return;
}

static void lv_draw(struct SHEET *sht)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize, H = sht->bysize;
	int i, y, r, len, k;
	char tmp[40];

	/* top bar + refresh button */
	boxfill8(buf, W, COL8_c6c6c6, 0, 0, W - 1, 24);
	boxfill8(buf, W, COL8_c6c6c6, 8, 4, 84, 20);
	boxfill8(buf, W, COL8_ffffff, 8, 4, 84, 4);
	boxfill8(buf, W, COL8_ffffff, 8, 4, 8, 20);
	boxfill8(buf, W, COL8_848484, 9, 19, 83, 19);
	boxfill8(buf, W, COL8_848484, 83, 5, 83, 19);
	putcn8_asc(buf, W, 20, 8, COL8_000000, BTN_REF);

	/* left list panel */
	boxfill8(buf, W, COL8_ffffff, 6, 30, LV_LISTW - 4, H - 30);
	putcn8_asc(buf, W, 12, 34, COL8_000000, LIST_HDR);
	if (lv_n == 0) {
		putcn8_asc(buf, W, 14, 60, COL8_848484, NONE);
	} else {
		for (i = 0; i < lv_n && i < LV_ROWS; i++) {
			y = 56 + i * 18;
			if (i == lv_sel) {
				boxfill8(buf, W, COL8_000080, 8, y, LV_LISTW - 6, y + 16);
			}
			k = 0;
			while (lv_files[i][k] != 0 && k < 30) {
				tmp[k] = lv_files[i][k];
				k++;
			}
			tmp[k] = 0;
			putcn8_asc(buf, W, 14, y + 3,
					i == lv_sel ? COL8_ffffff : COL8_000000, tmp);
		}
	}

	/* right content panel */
	boxfill8(buf, W, COL8_ffffff, LV_LISTW + 6, 30, W - 8, H - 30);
	if (lv_data != 0) {
		for (r = 0; r < LV_ROWS && lv_top + r < lv_lines; r++) {
			y = 34 + r * 16;
			len = lv_ll[lv_top + r];
			if (len > 36) { len = 36; }
			for (i = 0; i < len; i++) { tmp[i] = lv_lp[lv_top + r][i]; }
			tmp[len] = 0;
			putcn8_asc(buf, W, LV_LISTW + 14, y, COL8_000000, tmp);
		}
	} else {
		putcn8_asc(buf, W, LV_LISTW + 14, 60, COL8_848484, NONE);
	}

	/* status bar: filename + size */
	boxfill8(buf, W, COL8_c6c6c6, 0, H - 24, W - 1, H - 1);
	{
		char s[48], num[12];
		int k2 = 0, v = lv_size, n2 = 0, j;
		if (lv_sel >= 0 && lv_sel < lv_n) {
			j = 0;
			while (lv_files[lv_sel][j] != 0 && j < 24) {
				s[k2++] = lv_files[lv_sel][j];
				j++;
			}
		}
		s[k2++] = ' ';
		s[k2++] = '(';
		if (v == 0) {
			num[n2++] = '0';
		} else {
			while (v > 0) { num[n2++] = (char) ('0' + v % 10); v /= 10; }
		}
		for (i = n2 - 1; i >= 0; i--) { s[k2++] = num[i]; }
		s[k2++] = ')';
		s[k2] = 0;
		putcn8_asc(buf, W, 10, H - 18, COL8_000000, s);
	}

	sheet_refresh(sht, 0, 0, W, H);
	return;
}

static void lv_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	int H = sht->bysize;

	(void) dummy;
	(void) arg;
	task->cons = 0;

	lv_enum();
	lv_sel = 0;
	lv_load();
	lv_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (y >= 4 && y <= 20 && x >= 8 && x <= 84) {
					lv_enum();
					if (lv_sel >= lv_n) { lv_sel = 0; }
					lv_load();
					lv_draw(sht);
					continue;
				}
				if (x >= 6 && x < LV_LISTW - 4 && y >= 56 && y < H - 30) {
					int i = (y - 56) / 18;
					if (i >= 0 && i < lv_n) {
						lv_sel = i;
						lv_load();
						lv_draw(sht);
					}
				}
			} else if (msg == 0x1048) {	/* up */
				if (lv_top > 0) { lv_top--; }
				lv_draw(sht);
			} else if (msg == 0x1050) {	/* down */
				if (lv_top < lv_lines - LV_ROWS) { lv_top++; }
				lv_draw(sht);
			} else if (msg == MSG_CLOSE) {
				lv_free_data();
				gui_close_self(sht);
				return;
			}
		}
	}
}

void ui_open_logview(void)
{
	struct TASK *task;
	gui_open((int) &lv_task, TITLE, LV_W, LV_H, 0, 0, &task);
	return;
}

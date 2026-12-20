/* search.c : 文件搜索窗口（按名字匹配，遍历根目录与一级子目录） */
#include "bootpack.h"

#define SR_MAX	128
#define SR_KEYLEN 24

struct SR {
	struct SHEET *sht;
	char key[SR_KEYLEN];
	int klen;
	int n;
	struct {
		char name[13];
		char path[40];
		unsigned int cluster;
		unsigned int size;
	} r[SR_MAX];
	int sel;
	int top;
	int busy;
};

static int sr_slen(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

/* 不区分大小写的包含匹配 */
static int sr_match(char *name, char *key, int klen)
{
	int i, j, n = sr_slen(name);
	char a, b;

	if (klen == 0 || klen > n) {
		return 0;
	}
	for (i = 0; i + klen <= n; i++) {
		for (j = 0; j < klen; j++) {
			a = name[i + j];
			b = key[j];
			if (a >= 'a' && a <= 'z') {
				a = a - 'a' + 'A';
			}
			if (b >= 'a' && b <= 'z') {
				b = b - 'a' + 'A';
			}
			if (a != b) {
				break;
			}
		}
		if (j == klen) {
			return 1;
		}
	}
	return 0;
}

static void sr_add(struct SR *d, char *name, char *path, unsigned int cl, unsigned int sz)
{
	int k;
	if (d->n >= SR_MAX) {
		return;
	}
	for (k = 0; k < 13; k++) {
		d->r[d->n].name[k] = name[k];
		if (name[k] == 0) {
			break;
		}
	}
	for (k = 0; k < 40; k++) {
		d->r[d->n].path[k] = path[k];
		if (path[k] == 0) {
			break;
		}
	}
	d->r[d->n].cluster = cl;
	d->r[d->n].size = sz;
	d->n++;
	return;
}

static void sr_scan(struct SR *d)
{
	static struct FAT32ENT e[96], sub[64];
	int n, m, i, j;
	unsigned int rc = f32_root();

	d->n = 0;
	d->sel = 0;
	d->top = 0;
	if (d->klen == 0 || f32_ready() != 1) {
		return;
	}
	/* 根目录 */
	n = f32_list_at(rc, e, 96);
	for (i = 0; i < n; i++) {
		if (e[i].name[0] == '.') {
			continue;
		}
		if ((e[i].attr & 0x10) == 0 && sr_match(e[i].name, d->key, d->klen) != 0) {
			sr_add(d, e[i].name, "\\", e[i].cluster, e[i].size);
		}
	}
	/* 一级子目录 */
	for (i = 0; i < n; i++) {
		char p[40];
		int k;
		if ((e[i].attr & 0x10) == 0 || e[i].name[0] == '.') {
			continue;
		}
		p[0] = '\\';
		for (k = 0; k < 12; k++) {
			p[1 + k] = e[i].name[k];
			if (e[i].name[k] == 0) {
				break;
			}
		}
		m = f32_list_at(e[i].cluster, sub, 64);
		for (j = 0; j < m; j++) {
			if (sub[j].name[0] == '.') {
				continue;
			}
			if ((sub[j].attr & 0x10) == 0 && sr_match(sub[j].name, d->key, d->klen) != 0) {
				sr_add(d, sub[j].name, p, sub[j].cluster, sub[j].size);
			}
		}
	}
	return;
}

static void sr_size(char *buf, unsigned int sz)
{
	char t[12];
	int n = 0, v = (int) sz, k;
	if (v < 1024) {
		t[n++] = '0' + (v % 10);
		if (v >= 10) { t[n++] = '0' + (v / 10) % 10; }
		t[n++] = 'B';
	} else {
		k = v / 1024;
		if (k >= 1024) {
			k /= 1024;
			t[n++] = '0' + (k % 10);
			if (k >= 10) { t[n++] = '0' + (k / 10) % 10; }
			t[n++] = 'M';
		} else {
			t[n++] = '0' + (k % 10);
			if (k >= 10) { t[n++] = '0' + (k / 10) % 10; }
			t[n++] = 'K';
		}
	}
	for (k = 0; k < n; k++) {
		buf[k] = t[n - 1 - k];
	}
	buf[n] = 0;
	return;
}

static void sr_draw(struct SR *d)
{
	struct SHEET *sht = d->sht;
	int i, y, x0 = 8, x1 = sht->bxsize - 8;
	int ytop = 62;

	/* 输入框 */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 10, 30, sht->bxsize - 80, 50);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, 10, 30, sht->bxsize - 80, 30);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, 10, 50, sht->bxsize - 80, 50);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, 10, 30, 10, 50);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, sht->bxsize - 80, 30, sht->bxsize - 80, 50);
	putfonts8_asc_sht(sht, 14, 34, COL8_000000, COL8_ffffff, d->key, d->klen);
	/* 光标 */
	if (((g_loop_cnt / 20) & 1) == 0) {
		boxfill8(sht->buf, sht->bxsize, COL8_000000, 14 + d->klen * 8, 34, 15 + d->klen * 8, 46);
	}
	/* 搜索按钮 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, sht->bxsize - 72, 30, sht->bxsize - 12, 50);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, sht->bxsize - 72, 30, sht->bxsize - 12, 30);
	putcn8_asc_sht(sht, sht->bxsize - 62, 34, COL8_000000, COL8_c6c6c6, L_SR_FIND, 0);

	/* 结果区 */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 6, 56, sht->bxsize - 7, sht->bysize - 26);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 6, 56, sht->bxsize - 7, 56);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 7, 57, sht->bxsize - 8, 72);
	putfonts8_asc_sht(sht, 14, 60, COL8_000000, COL8_c6c6c6, "Name", 4);
	putfonts8_asc_sht(sht, 180, 60, COL8_000000, COL8_c6c6c6, "Path", 4);
	putfonts8_asc_sht(sht, sht->bxsize - 80, 60, COL8_000000, COL8_c6c6c6, "Size", 4);

	if (d->n == 0) {
		putcn8_asc_sht(sht, 20, ytop + 26, COL8_848484, COL8_ffffff,
				d->klen == 0 ? L_SR_HINT : L_SR_NONE, 0);
	} else {
		for (i = d->top; i < d->n && i < d->top + 14; i++) {
			char sb[16];
			y = ytop + (i - d->top) * 18 + 4;
			if (i == d->sel) {
				boxfill8(sht->buf, sht->bxsize, COL8_000080, x0, y - 2, x1, y + 15);
			}
			putfonts8_asc_sht(sht, 14, y, i == d->sel ? COL8_ffffff : COL8_000000,
					i == d->sel ? COL8_000080 : COL8_ffffff, d->r[i].name, sr_slen(d->r[i].name));
			putfonts8_asc_sht(sht, 180, y, i == d->sel ? COL8_ffffff : COL8_000000,
					i == d->sel ? COL8_000080 : COL8_ffffff, d->r[i].path, sr_slen(d->r[i].path));
			sr_size(sb, d->r[i].size);
			putfonts8_asc_sht(sht, sht->bxsize - 74, y, i == d->sel ? COL8_ffffff : COL8_000000,
					i == d->sel ? COL8_000080 : COL8_ffffff, sb, sr_slen(sb));
		}
	}
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 22, sht->bxsize - 1, 24);
	/* 底部统计 */
	{
		char s[40];
		int k = 0, v = d->n;
		s[k++] = '0' + (v / 100 % 10);
		s[k++] = '0' + (v / 10 % 10);
		s[k++] = '0' + (v % 10);
		s[k++] = ' ';
		s[k++] = 'h';
		s[k++] = 'i';
		s[k++] = 't';
		s[k] = 0;
		putfonts8_asc_sht(sht, 10, sht->bysize - 18, COL8_3c3c3c, COL8_c6c6c6, s, k);
	}
	sheet_refresh(sht, 0, 0, sht->bxsize, sht->bysize);
	return;
}

void search_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	static struct SR d;
	int msg, x, y;

	(void) dummy; (void) arg;
	d.sht = sht;
	d.klen = 0;
	d.key[0] = 0;
	d.n = 0;
	d.sel = 0;
	d.top = 0;
	task->cons = 0;

	sr_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			io_sti();
			io_hlt();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();
		if (msg == MSG_CLOSE) {
			gui_close_self(sht);
			return;
		} else if (msg == MSG_CLICK) {
			io_cli();
			x = fifo32_get(&task->fifo);
			y = fifo32_get(&task->fifo);
			io_sti();
			if (y >= 30 && y <= 50 && x >= sht->bxsize - 72) {
				sr_scan(&d);
				sr_draw(&d);
				continue;
			}
			if (y >= 74 && y < sht->bysize - 26) {
				int i = d.top + (y - 66) / 18;
				if (i >= 0 && i < d.n) {
					d.sel = i;
					sr_draw(&d);
				}
			}
		} else if (msg == 0x1048) {
			if (d.sel > 0) {
				d.sel--;
				if (d.sel < d.top) {
					d.top = d.sel;
				}
				sr_draw(&d);
			}
		} else if (msg == 0x1050) {
			if (d.sel < d.n - 1) {
				d.sel++;
				if (d.sel >= d.top + 14) {
					d.top = d.sel - 13;
				}
				sr_draw(&d);
			}
		} else if (msg == 256 + 8) {
			if (d.klen > 0) {
				d.klen--;
				d.key[d.klen] = 0;
				sr_draw(&d);
			}
		} else if (msg == 256 + 13 || msg == 256 + 0x1c) {
			sr_scan(&d);
			sr_draw(&d);
		} else if (256 <= msg && msg <= 511) {
			int c = msg - 256;
			if (d.klen < SR_KEYLEN - 1 && c >= 0x20 && c < 0x80) {
				d.key[d.klen++] = (char) c;
				d.key[d.klen] = 0;
				sr_draw(&d);
			}
		} else if (msg == MSG_LANG) {
			window_set_title(sht, L_SR_TITLE);
			sr_draw(&d);
		}
	}
	return;
}

void ui_open_search(void)
{
	struct TASK *task;
	struct SHEET *s;

	s = gui_open((int) &search_task, L_SR_TITLE, 560, 420, 0, 0, &task);
	if (s != 0) {
		sheet_slide(s, 200, 100);
		sheet_updown(s, ((struct SHTCTL *) *((int *) 0x0fe4))->top);
		keywin_on(s);
	}
	return;
}

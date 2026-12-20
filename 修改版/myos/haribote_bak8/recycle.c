/* recycle.c : 回收站
 *  - 删除文件时先复制到根目录 RECYCLE\ 下，再删原文件
 *  - 回收站窗口：列出条目，支持还原 / 彻底删除 / 清空
 */
#include "bootpack.h"

#define RC_NAME		"RECYCLE"
#define RC_MAXSZ	(1024 * 1024)

static unsigned int rc_cl = 0;

static int slen(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static int rc_ready(void)
{
	struct FAT32ENT e;

	if (rc_cl != 0) {
		return 0;
	}
	if (f32_find_at(f32_root(), RC_NAME, &e) != 0) {
		if ((e.attr & 0x10) == 0) {
			return -1;
		}
		rc_cl = e.cluster;
		return 0;
	}
	if (f32_mkdir_at(f32_root(), RC_NAME) != 0) {
		return -1;
	}
	if (f32_find_at(f32_root(), RC_NAME, &e) != 0) {
		return -1;
	}
	if ((e.attr & 0x10) == 0) {
		return -1;
	}
	rc_cl = f32_root();		/* 占位，下面重新取 */
	rc_cl = e.cluster;
	return 0;
}

unsigned int recycle_dir(void)
{
	if (rc_ready() != 0) {
		return 0;
	}
	return rc_cl;
}

int recycle_count(void)
{
	struct FAT32ENT e[64];
	int n, i, c = 0;

	if (rc_ready() != 0) {
		return 0;
	}
	n = f32_list_at(rc_cl, e, 64);
	for (i = 0; i < n; i++) {
		if (e[i].name[0] == '.') {
			continue;
		}
		c++;
	}
	return c;
}

/* 0 已入回收站；-1 一般失败；-2 是目录；-3 太大（已直接删除） */
int recycle_put(unsigned int dircl, char *name)
{
	struct FAT32ENT e;
	unsigned char *p;
	int sz = 0;
	unsigned int need;

	if (f32_find_at(dircl, name, &e) != 0) {
		return -1;
	}
	if ((e.attr & 0x10) != 0) {
		return -2;
	}
	if (rc_ready() != 0) {
		return -1;
	}
	if (e.size > RC_MAXSZ) {
		f32_delete_at(dircl, name);
		return -3;
	}
	p = f32_read_at(dircl, name, &sz);
	if (p == 0) {
		return -1;
	}
	f32_delete_at(rc_cl, name);			/* 同名旧条目先清掉 */
	if (f32_create_at(rc_cl, name, (char *) p, sz) != 0) {
		return -1;
	}
	need = (unsigned int) ((sz + 4095) & ~4095);
	if (need == 0) {
		need = 4096;
	}
	memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) p, need);
	return f32_delete_at(dircl, name);
}

/* ---- 回收站窗口 ---- */
struct RB {
	struct SHEET *sht;
	struct FAT32ENT e[64];
	int n;
	int sel;
	int top;
	char msg[64];
	int msg_tick;
};

static int rb_list(struct RB *d)
{
	int i, n = 0;
	struct FAT32ENT raw[96];

	if (rc_ready() != 0) {
		d->n = 0;
		return 0;
	}
	n = f32_list_at(rc_cl, raw, 96);
	d->n = 0;
	for (i = 0; i < n && d->n < 64; i++) {
		if (raw[i].name[0] == '.') {
			continue;
		}
		d->e[d->n++] = raw[i];
	}
	return d->n;
}

static void rb_size(char *buf, unsigned int sz)
{
	int n = 0, v = (int) sz, k;
	char t[12];

	if (v < 1024) {
		t[n++] = '0' + (v % 10);
		if (v >= 10) {
			t[n++] = '0' + (v / 10) % 10;
		}
		t[n++] = 'B';
	} else {
		k = v / 1024;
		if (k >= 1024) {
			k = k / 1024;
			t[n++] = '0' + (k % 10);
			if (k >= 10) {
				t[n++] = '0' + (k / 10) % 10;
			}
			t[n++] = 'M';
		} else {
			t[n++] = '0' + (k % 10);
			if (k >= 10) {
				t[n++] = '0' + (k / 10) % 10;
			}
			t[n++] = 'K';
		}
	}
	for (k = 0; k < n; k++) {
		buf[k] = t[n - 1 - k];
	}
	buf[n] = 0;
	return;
}

static void rb_draw(struct RB *d)
{
	struct SHEET *sht = d->sht;
	int i, y, x0 = 8, x1 = sht->bxsize - 8;
	int ytop = 26;

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 6, 22, sht->bxsize - 7, sht->bysize - 34);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 6, 22, sht->bxsize - 7, 22);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 7, 23, sht->bxsize - 8, 38);
	putfonts8_asc_sht(sht, 14, 26, COL8_000000, COL8_c6c6c6, "Name", 4);
	putfonts8_asc_sht(sht, sht->bxsize - 90, 26, COL8_000000, COL8_c6c6c6, "Size", 4);

	if (d->n == 0) {
		putcn8_asc_sht(sht, 20, ytop + 8, COL8_848484, COL8_ffffff, L_RB_EMPTY, 0);
	} else {
		for (i = d->top; i < d->n && i < d->top + 20; i++) {
			y = ytop + (i - d->top) * 18;
			if (i == d->sel) {
				boxfill8(sht->buf, sht->bxsize, COL8_000080, x0, y - 2, x1, y + 15);
			}
			putfonts8_asc_sht(sht, 14, y, i == d->sel ? COL8_ffffff : COL8_000000,
					i == d->sel ? COL8_000080 : COL8_ffffff, d->e[i].name, slen(d->e[i].name));
			{
				char sb[16];
				rb_size(sb, d->e[i].size);
				putfonts8_asc_sht(sht, sht->bxsize - 80, y, i == d->sel ? COL8_ffffff : COL8_000000,
						i == d->sel ? COL8_000080 : COL8_ffffff, sb, slen(sb));
			}
		}
	}
	/* 按钮 */
	{
		char *b[3];
		int bx;
		b[0] = L_RB_RESTORE;
		b[1] = L_RB_DELETE;
		b[2] = L_RB_EMPTYALL;
		bx = 10;
		for (i = 0; i < 3; i++) {
			int w = cn_strwidth(b[i]) + 22;
			boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, bx, sht->bysize - 30, bx + w, sht->bysize - 10);
			boxfill8(sht->buf, sht->bxsize, COL8_000000, bx, sht->bysize - 30, bx + w, sht->bysize - 30);
			putcn8_asc_sht(sht, bx + 11, sht->bysize - 27, COL8_000000, COL8_c6c6c6, b[i], 0);
			bx += w + 8;
		}
	}
	putcn8_asc_sht(sht, 10, sht->bysize - 48, COL8_3c3c3c, COL8_c6c6c6, L_RB_HINT, 0);
	if (d->msg[0] != 0) {
		putcn8_asc_sht(sht, 10, sht->bysize - 62, COL8_000084, COL8_c6c6c6, d->msg, 0);
	}
	sheet_refresh(sht, 0, 0, sht->bxsize, sht->bysize);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 0, 0, sht->bxsize - 1, 21);
	return;
}

static void rb_restore(struct RB *d)
{
	if (d->sel < 0 || d->sel >= d->n) {
		return;
	}
	f32_delete_at(f32_root(), d->e[d->sel].name);
	if (f32_create_at(f32_root(), d->e[d->sel].name, "", 0) != 0) {
		return;
	}
	/* 真正的内容还在 RECYCLE 里，这里用移动语义：复制回根目录再删 */
	{
		unsigned char *p;
		int sz = 0;
		p = f32_read_at(rc_cl, d->e[d->sel].name, &sz);
		if (p != 0) {
			f32_create_at(f32_root(), d->e[d->sel].name, (char *) p, sz);
			memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) p, (unsigned int) ((sz + 4095) & ~4095));
			f32_delete_at(rc_cl, d->e[d->sel].name);
		}
	}
	uipad(d->msg, (char *) L_RB_DONE, 63);
	d->msg_tick = 30;
	rb_list(d);
	if (d->sel >= d->n) {
		d->sel = d->n - 1;
	}
	rb_draw(d);
	return;
}

static void rb_purge(struct RB *d)
{
	if (d->sel < 0 || d->sel >= d->n) {
		return;
	}
	f32_delete_at(rc_cl, d->e[d->sel].name);
	uipad(d->msg, (char *) L_RB_GONE, 63);
	d->msg_tick = 30;
	rb_list(d);
	if (d->sel >= d->n) {
		d->sel = d->n - 1;
	}
	rb_draw(d);
	return;
}

static void rb_empty(struct RB *d)
{
	int i;
	for (i = 0; i < d->n; i++) {
		f32_delete_at(rc_cl, d->e[i].name);
	}
	d->sel = 0;
	d->top = 0;
	rb_list(d);
	d->msg[0] = 0;
	rb_draw(d);
	return;
}

void recycle_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct RB d;
	int msg, x, y, i;

	(void) dummy; (void) arg;
	d.sht = sht;
	d.sel = 0;
	d.top = 0;
	d.msg[0] = 0;
	d.msg_tick = 0;
	task->cons = 0;

	rb_list(&d);
	rb_draw(&d);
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
			/* 点列表选中 */
			if (y >= 24 && y < sht->bysize - 70) {
				i = d.top + (y - 26) / 18;
				if (i >= 0 && i < d.n) {
					d.sel = i;
					rb_draw(&d);
				}
				continue;
			}
			/* 点按钮 */
			if (y >= sht->bysize - 30 && y < sht->bysize - 10) {
				int bx = 10, k;
				for (k = 0; k < 3; k++) {
					int w = cn_strwidth(k == 0 ? L_RB_RESTORE : (k == 1 ? L_RB_DELETE : L_RB_EMPTYALL)) + 22;
					if (x >= bx && x < bx + w) {
						if (k == 0) {
							rb_restore(&d);
						} else if (k == 1) {
							rb_purge(&d);
						} else {
							rb_empty(&d);
						}
						break;
					}
					bx += w + 8;
				}
			}
		} else if (msg == 0x1048) {
			if (d.sel > 0) {
				d.sel--;
				if (d.sel < d.top) {
					d.top = d.sel;
				}
				rb_draw(&d);
			}
		} else if (msg == 0x1050) {
			if (d.sel < d.n - 1) {
				d.sel++;
				if (d.sel >= d.top + 20) {
					d.top = d.sel - 19;
				}
				rb_draw(&d);
			}
		} else if (msg == 256 + 13 || msg == 256 + 0x1c) {
			rb_restore(&d);
		} else if (msg == 256 + 0x53 || msg == 256 + 'c') {	/* Delete / C */
			if (msg == 256 + 'c') {
				rb_empty(&d);
			} else {
				rb_purge(&d);
			}
		} else if (msg == MSG_LANG) {
			window_set_title(sht, L_RB_TITLE);
			rb_draw(&d);
		}
	}
	return;
}

void ui_open_recycle(void)
{
	struct TASK *task;
	struct SHEET *s;

	s = gui_open((int) &recycle_task, L_RB_TITLE, 460, 380, 0, 0, &task);
	if (s != 0) {
		sheet_slide(s, 240, 120);
		sheet_updown(s, ((struct SHTCTL *) *((int *) 0x0fe4))->top);
	}
	return;
}

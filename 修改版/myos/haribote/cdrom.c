/*
 * cdrom.c - CD-ROM / ATAPI optical disc browser (built-in internal app).
 * Left: folder listing of the mounted ISO9660 volume, navigable.
 * Right: preview of the selected file (read through the ATAPI PIO driver).
 * Task-fifo pattern follows logview.c.
 */

#include "bootpack.h"

#define CD_W        640
#define CD_H        420
#define CD_LISTW    220
#define CD_ROWS     18
#define CD_MAXENT   32
#define CD_PREVBUF  2048

#define TITLE     "\xB9\xE2\xC5\xCC"                          /* 光盘 */
#define NO_DISC   "\xC7\xEB\xB2\xE5\xC8\xEB\xB9\xE2\xC5\xCC"  /* 请插入光盘 */
#define NO_FILE   "\xD1\xA1\xD4\xF1\xD2\xBB\xB8\xF6\xCE\xC4\xBC\xFE"   /* 选择一个文件 */
#define PARENT    ".."

/* the listing buffer and the preview buffer are taken from the kernel heap
   when the window opens: static arrays of this size live in the kernel image,
   and the image has no room to spare (it is streamed in below 0x9FC00) */
#if CD_MAXENT != 32
#error keep CD_MAXENT at 32 to stay inside the image budget
#endif
#define CD_PREVBUF	2048

static struct ISOENT *cd_ent = 0;
static char *cd_prev = 0;
static int cd_n = 0;
static int cd_sel = 0;
static int cd_top = 0;
static char cd_path[64];		/* "" = volume root */
static int cd_prevlen = 0;

static void cd_free_mem(void)
{
	if (cd_ent != 0) {
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) cd_ent,
				(unsigned int) ((CD_MAXENT * sizeof(struct ISOENT) + 4095) & ~4095));
		cd_ent = 0;
	}
	if (cd_prev != 0) {
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) cd_prev,
				(unsigned int) ((CD_PREVBUF + 4095) & ~4095));
		cd_prev = 0;
	}
	return;
}

static int cd_alloc_mem(void)
{
	if (cd_ent == 0) {
		cd_ent = (struct ISOENT *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR,
				(unsigned int) ((CD_MAXENT * sizeof(struct ISOENT) + 4095) & ~4095));
	}
	if (cd_prev == 0) {
		cd_prev = (char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR,
				(unsigned int) ((CD_PREVBUF + 4095) & ~4095));
	}
	return (cd_ent != 0 && cd_prev != 0) ? 0 : -1;
}

static void cd_num(char *dst, unsigned int v)
{
	char t[12];
	int i = 0, k;
	if (v == 0) {
		t[i++] = '0';
	}
	while (v > 0 && i < 11) {
		t[i++] = (char) ('0' + (v % 10));
		v /= 10;
	}
	for (k = 0; k < i; k++) {
		dst[k] = t[i - 1 - k];
	}
	dst[i] = 0;
	return;
}

static void cd_cat(char *dst, char *s, int max)
{
	int i = 0;
	while (dst[i] != 0 && i < max - 1) { i++; }
	while (s[0] != 0 && i < max - 1) { dst[i++] = *s++; }
	dst[i] = 0;
	return;
}

/* build "a/b" style path for iso_resolve / iso_list */
static void cd_join(char *out, char *dir, char *name)
{
	out[0] = 0;
	if (dir[0] != 0) {
		cd_cat(out, dir, 64);
		if (name[0] != 0) { cd_cat(out, "/", 64); }
	}
	if (name[0] != 0) { cd_cat(out, name, 64); }
	return;
}

static void cd_load_prev(void)
{
	char p[80];
	int got = 0, sz = 0, i;

	cd_prevlen = 0;
	if (cd_sel < 0 || cd_sel >= cd_n) { return; }
	if (cd_ent[cd_sel].dir != 0) { return; }
	cd_join(p, cd_path, cd_ent[cd_sel].name);
	got = iso_read(p, (unsigned char *) cd_prev, CD_PREVBUF - 1, &sz);
	if (got <= 0) { return; }
	for (i = 0; i < got; i++) {
		unsigned char c = (unsigned char) cd_prev[i];
		if (c == '\r' || c == '\t') { cd_prev[i] = ' '; }
		else if (c < 0x20 && c != '\n') { cd_prev[i] = '.'; }
		else if (c > 0x7e) { cd_prev[i] = '.'; }
	}
	cd_prevlen = got;
	return;
}

static void cd_list(char *path)
{
	int n, i, k;

	cd_n = 0;
	cd_sel = 0;
	cd_top = 0;
	cd_prevlen = 0;
	k = 0;
	while (path[k] != 0 && k < 63) { cd_path[k] = path[k]; k++; }
	cd_path[k] = 0;
	if (iso_ready() != 1 || cd_ent == 0) { return; }
	n = iso_list(cd_path, cd_ent, CD_MAXENT);
	for (i = 0; i < n && i < CD_MAXENT; i++) {
		cd_n++;
	}
	if (cd_n > 0) { cd_load_prev(); }
	return;
}

static void cd_line(struct SHEET *sht, int x, int y, int col, char *s)
{
	putcn8_asc(sht->buf, sht->bxsize, x, y, col, s);
	return;
}

void cd_draw(struct SHEET *sht)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize, H = sht->bysize;
	int i, y, r, x;
	char s[80], num[12], m[41];

	boxfill8(buf, W, COL8_c6c6c6, 0, 0, W - 1, H - 1);

	/* header */
	boxfill8(buf, W, COL8_ffffff, 6, 28, W - 8, 54);
	if (iso_ready() != 1) {
		cd_line(sht, 12, 34, COL8_848484, NO_DISC);
	} else {
		blk_cd_model(m);
		iso_volume_id(num);
		s[0] = 0;
		cd_cat(s, m, 40);
		cd_cat(s, "  ", 80);
		cd_cat(s, num, 80);
		cd_cat(s, "  /", 80);
		cd_cat(s, cd_path, 80);
		cd_line(sht, 12, 34, COL8_000000, s);
		s[0] = 0;
		cd_cat(s, "2048B x ", 80);
		{
			char n2[12];
			cd_num(n2, iso_total_blocks());
			cd_cat(s, n2, 80);
			cd_cat(s, " = ", 80);
			cd_num(n2, iso_total_blocks() / 512);
			cd_cat(s, n2, 80);
			cd_cat(s, " MB", 80);
		}
		cd_line(sht, 12, 44, COL8_848484, s);
	}

	/* left list */
	boxfill8(buf, W, COL8_ffffff, 6, 58, CD_LISTW, H - 30);
	cd_line(sht, 12, 62, COL8_000080, PARENT);
	for (i = 0; i < CD_ROWS; i++) {
		int idx = cd_top + i;
		y = 80 + i * 17;
		if (idx >= cd_n) { break; }
		if (idx == cd_sel) {
			boxfill8(buf, W, COL8_000080, 8, y - 2, CD_LISTW - 2, y + 14);
		}
		x = 12;
		if (cd_ent[idx].dir != 0) {
			boxfill8(buf, W, COL8_c6c6c6, 12, y + 1, 22, y + 11);
			x = 28;
		}
		s[0] = 0;
		{
			int k = 0;
			while (cd_ent[idx].name[k] != 0 && k < 30) { s[k] = cd_ent[idx].name[k]; k++; }
			s[k] = 0;
		}
		cd_line(sht, x, y, idx == cd_sel ? COL8_ffffff : COL8_000000, s);
	}

	/* right preview */
	boxfill8(buf, W, COL8_ffffff, CD_LISTW + 8, 58, W - 8, H - 30);
	if (cd_prevlen == 0) {
		cd_line(sht, CD_LISTW + 16, 64, COL8_848484, NO_FILE);
	} else {
		r = 0;
		i = 0;
		while (i < cd_prevlen && r < CD_ROWS + 2) {
			int st = i, len;
			while (i < cd_prevlen && cd_prev[i] != '\n') { i++; }
			len = i - st;
			if (i < cd_prevlen) { i++; }
			if (len > 44) { len = 44; }
			{
				int k;
				for (k = 0; k < len; k++) { s[k] = cd_prev[st + k]; }
				s[len] = 0;
			}
			cd_line(sht, CD_LISTW + 16, 64 + r * 15, COL8_000000, s);
			r++;
		}
	}

	/* status bar */
	boxfill8(buf, W, COL8_c6c6c6, 0, H - 26, W - 1, H - 1);
	s[0] = 0;
	cd_cat(s, cd_path[0] == 0 ? "/" : cd_path, 40);
	cd_cat(s, "   ", 80);
	if (cd_sel >= 0 && cd_sel < cd_n) {
		cd_cat(s, cd_ent[cd_sel].name, 80);
		cd_cat(s, "  ", 80);
		cd_num(num, cd_ent[cd_sel].size);
		cd_cat(s, num, 80);
		cd_cat(s, " B", 80);
	}
	cd_line(sht, 10, H - 20, COL8_000000, s);
	cd_line(sht, W - 210, H - 20, COL8_848484, "R: rescan  Enter: run exe");

	sheet_refresh(sht, 0, 0, W, H);
	return;
}

static void cd_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	int H = sht->bysize;

	(void) dummy;
	(void) arg;
	task->cons = 0;

	if (cd_alloc_mem() != 0) {
		gui_close_self(sht);
		return;
	}
	iso_sync();			/* disc may have been swapped since boot */
	cd_list("");
	cd_draw(sht);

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
				if (iso_ready() != 1) {
					/* empty drive: any click retries the medium */
					iso_sync();
					cd_list(cd_path);
					cd_draw(sht);
					continue;
				}
				if (y >= 58 && y <= 74) {		/* click on ".." */
					int k = 0;
					char up[64];
					while (cd_path[k] != 0) { k++; }
					while (k > 0 && cd_path[k - 1] != '/') { k--; }
					if (k > 0) { k--; }
					up[0] = 0;
					{
						int j;
						for (j = 0; j < k; j++) { up[j] = cd_path[j]; }
						up[k] = 0;
					}
					cd_list(up);
					cd_draw(sht);
					continue;
				}
				if (x >= 8 && x <= CD_LISTW - 2 && y >= 78 && y < H - 30) {
					int i = (y - 78) / 17;
					int idx = cd_top + i;
					if (i >= 0 && idx >= 0 && idx < cd_n) {
						if (cd_ent[idx].dir != 0) {
							char np[80];
							cd_join(np, cd_path, cd_ent[idx].name);
							cd_list(np);
						} else {
							cd_sel = idx;
							cd_load_prev();
						}
						cd_draw(sht);
					}
				}
			} else if (256 <= msg && msg <= 511) {
				int key = msg - 256;
				if (key == 'r' || key == 'R') {
					/* rescan: insert / swap a disc, then press R */
					iso_sync();
					cd_list(cd_path);
					cd_draw(sht);
				} else if (key == 0x1c && cd_sel >= 0 && cd_sel < cd_n &&
						cd_ent[cd_sel].dir == 0 && uiext(cd_ent[cd_sel].name, ".exe") != 0) {
					/* Enter runs a program straight off the disc */
					char rp[80], fp[96], cl[4];
					int i = 0, j = 0;
					while (cd_path[i] != 0 && i < 60) {
						rp[j++] = (cd_path[i] == '/') ? 0x5c : cd_path[i];
						i++;
					}
					if (j > 0) { rp[j++] = 0x5c; }
					i = 0;
					while (cd_ent[cd_sel].name[i] != 0 && j < 78) {
						rp[j++] = cd_ent[cd_sel].name[i++];
					}
					rp[j] = 0;
					drv_cd_letter(cl);
					fp[0] = cl[0];
					fp[1] = ':';
					fp[2] = 0x5c;
					i = 0;
					j = 3;
					while (rp[i] != 0 && j < 94) { fp[j++] = rp[i++]; }
					fp[j] = 0;
					open_console_exec(fp);
				}
			} else if (msg == 0x1048) {		/* up */
				if (cd_sel > 0) {
					cd_sel--;
					if (cd_sel < cd_top) { cd_top = cd_sel; }
					cd_load_prev();
					cd_draw(sht);
				}
			} else if (msg == 0x1050) {		/* down */
				if (cd_sel + 1 < cd_n) {
					cd_sel++;
					if (cd_sel >= cd_top + CD_ROWS) { cd_top = cd_sel - CD_ROWS + 1; }
					cd_load_prev();
					cd_draw(sht);
				}
			} else if (msg == MSG_CLOSE) {
				cd_free_mem();
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_cdrom(void)
{
	struct TASK *task;
	gui_open((int) &cd_task, TITLE, CD_W, CD_H, 0, 0, &task);
	return;
}

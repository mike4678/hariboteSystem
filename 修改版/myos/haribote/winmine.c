/*
 * winmine.c - Minesweeper (built-in internal app, ledger #66).
 *
 * Three difficulties: 9x9/10, 16x16/40, 30x16/99.
 * Left click: reveal / chord on an opened number.
 * Right click: toggle flag. First click is never a mine.
 *
 * Rendering and input follow the same task-fifo pattern as about.c.
 */

#include "bootpack.h"
#include "string.h"

#define WM_CELL		16
#define WM_MAXC		30
#define WM_MAXR		16
#define WM_OX		10
#define WM_OY		48
#define WM_W		(WM_OX + WM_MAXC * WM_CELL + 10)
#define WM_H		(WM_OY + WM_MAXR * WM_CELL + 10)

struct WM_DIFF {
	int cols, rows, mines;
	const char *name;
};

/* GBK labels: 初级 / 中级 / 高级 */
static struct WM_DIFF g_diff[3] = {
	{ 9,  9,  10, "\xB3\xF5\xBC\xB6" },
	{ 16, 16, 40, "\xD6\xD0\xBC\xB6" },
	{ 30, 16, 99, "\xB8\xDF\xBC\xB6" }
};

static int g_sel = 1;
static int g_cols, g_rows, g_mines;
static int g_mine[WM_MAXC * WM_MAXR];
static int g_open[WM_MAXC * WM_MAXR];
static int g_flag[WM_MAXC * WM_MAXR];
static int g_near[WM_MAXC * WM_MAXR];
static int g_over = 0;		/* 0 playing / 1 lose / 2 win */
static int g_started = 0;
static int g_t0 = 0;
static unsigned int g_rng = 1;

static int wm_abs(int v) { return (v < 0) ? -v : v; }

static unsigned int wm_rand(void)
{
	g_rng ^= g_rng << 13;
	g_rng ^= g_rng >> 17;
	g_rng ^= g_rng << 5;
	return g_rng;
}

static void wm_new_game(int d)
{
	int i;
	g_sel = d;
	g_cols = g_diff[d].cols;
	g_rows = g_diff[d].rows;
	g_mines = g_diff[d].mines;
	for (i = 0; i < WM_MAXC * WM_MAXR; i++) {
		g_mine[i] = 0;
		g_open[i] = 0;
		g_flag[i] = 0;
		g_near[i] = 0;
	}
	g_over = 0;
	g_started = 0;
	g_t0 = 0;
	g_rng = (unsigned int)(tick10_get() ^ (int)(&g_rng));
	if (g_rng == 0) {
		g_rng = 2463534242u;
	}
	return;
}

static void wm_place(int safe)
{
	int sc = safe % g_cols, sr = safe / g_cols;
	int total = g_cols * g_rows;
	int placed = 0;
	int c, r, idx;

	while (placed < g_mines) {
		idx = (int)(wm_rand() % (unsigned int) total);
		c = idx % g_cols;
		r = idx / g_cols;
		if (g_mine[idx] != 0) { continue; }
		if (wm_abs(c - sc) <= 1 && wm_abs(r - sr) <= 1) { continue; }
		g_mine[idx] = 1;
		placed++;
	}

	for (r = 0; r < g_rows; r++) {
		for (c = 0; c < g_cols; c++) {
			idx = r * g_cols + c;
			if (g_mine[idx] != 0) { continue; }
			{
				int dr, dc, n = 0;
				for (dr = -1; dr <= 1; dr++) {
					for (dc = -1; dc <= 1; dc++) {
						int nr = r + dr, nc = c + dc;
						if (nr < 0 || nr >= g_rows || nc < 0 || nc >= g_cols) { continue; }
						if (g_mine[nr * g_cols + nc] != 0) { n++; }
					}
				}
				g_near[idx] = n;
			}
		}
	}
	return;
}

static void wm_reveal(int idx)
{
	int c, r, dr, dc;
	if (g_open[idx] != 0 || g_flag[idx] != 0) { return; }
	g_open[idx] = 1;
	if (g_mine[idx] != 0) { g_over = 1; return; }
	if (g_near[idx] != 0) { return; }

	c = idx % g_cols;
	r = idx / g_cols;
	for (dr = -1; dr <= 1; dr++) {
		for (dc = -1; dc <= 1; dc++) {
			int nr = r + dr, nc = c + dc;
			int nidx;
			if (nr < 0 || nr >= g_rows || nc < 0 || nc >= g_cols) { continue; }
			nidx = nr * g_cols + nc;
			wm_reveal(nidx);
		}
	}
	return;
}

static void wm_chord(int idx)
{
	int c, r, dr, dc, flags = 0;
	if (g_open[idx] == 0 || g_near[idx] == 0) { return; }
	c = idx % g_cols;
	r = idx / g_cols;
	for (dr = -1; dr <= 1; dr++) {
		for (dc = -1; dc <= 1; dc++) {
			int nr = r + dr, nc = c + dc;
			if (nr < 0 || nr >= g_rows || nc < 0 || nc >= g_cols) { continue; }
			if (g_flag[nr * g_cols + nc] != 0) { flags++; }
		}
	}
	if (flags != g_near[idx]) { return; }
	for (dr = -1; dr <= 1; dr++) {
		for (dc = -1; dc <= 1; dc++) {
			int nr = r + dr, nc = c + dc;
			int nidx;
			if (nr < 0 || nr >= g_rows || nc < 0 || nc >= g_cols) { continue; }
			nidx = nr * g_cols + nc;
			if (g_flag[nidx] == 0) { wm_reveal(nidx); }
			if (g_over == 1) { return; }
		}
	}
	return;
}

static void wm_check_win(void)
{
	int i, open_nonmine = 0;
	for (i = 0; i < g_cols * g_rows; i++) {
		if (g_mine[i] == 0 && g_open[i] != 0) { open_nonmine++; }
	}
	if (open_nonmine == g_cols * g_rows - g_mines) { g_over = 2; }
	return;
}

static int wm_numcol(int n)
{
	switch (n) {
	case 1: return COL8_0000FF;
	case 2: return COL8_008400;
	case 3: return COL8_ff0000;
	case 4: return COL8_000084;
	case 5: return COL8_840084;
	case 6: return COL8_008484;
	case 7: return COL8_000000;
	default: return COL8_848484;
	}
}

static void wm_draw_cell(struct SHEET *sht, int c, int r)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize;
	int cx = WM_OX + c * WM_CELL;
	int cy = WM_OY + r * WM_CELL;
	int idx = r * g_cols + c;
	char dig[2];
	int show_mine, wrong_flag;

	if (g_open[idx] == 0) {
		show_mine = (g_over == 1 && g_mine[idx] != 0);
		wrong_flag = (g_over == 1 && g_flag[idx] != 0 && g_mine[idx] == 0);
		if (show_mine || wrong_flag) {
			boxfill8(buf, W, COL8_ffffff, cx, cy, cx + 15, cy + 15);
			boxfill8(buf, W, COL8_848484, cx, cy, cx + 15, cy);
			boxfill8(buf, W, COL8_848484, cx, cy, cx, cy + 15);
		} else {
			/* closed, raised */
			boxfill8(buf, W, COL8_c6c6c6, cx, cy, cx + 15, cy + 15);
			boxfill8(buf, W, COL8_ffffff, cx, cy, cx + 15, cy);
			boxfill8(buf, W, COL8_ffffff, cx, cy, cx, cy + 15);
			boxfill8(buf, W, COL8_848484, cx, cy + 15, cx + 15, cy + 15);
			boxfill8(buf, W, COL8_848484, cx + 15, cy, cx + 15, cy + 15);
		}
		if (show_mine) {
			boxfill8(buf, W, COL8_000000, cx + 5, cy + 5, cx + 10, cy + 10);
			boxfill8(buf, W, COL8_000000, cx + 6, cy + 4, cx + 9, cy + 11);
			boxfill8(buf, W, COL8_000000, cx + 4, cy + 6, cx + 11, cy + 9);
			boxfill8(buf, W, COL8_ffffff, cx + 6, cy + 6, cx + 7, cy + 7);
		} else if (wrong_flag) {
			boxfill8(buf, W, COL8_000000, cx + 7, cy + 3, cx + 8, cy + 11);
			boxfill8(buf, W, COL8_ff0000, cx + 3, cy + 3, cx + 7, cy + 7);
			boxfill8(buf, W, COL8_ff0000, cx + 4, cy + 4, cx + 7, cy + 7);
			boxfill8(buf, W, COL8_ff0000, cx + 5, cy + 5, cx + 7, cy + 7);
			/* cross-out the wrong flag */
			boxfill8(buf, W, COL8_ff0000, cx + 3, cy + 3, cx + 12, cy + 4);
			boxfill8(buf, W, COL8_ff0000, cx + 3, cy + 12, cx + 12, cy + 13);
		} else if (g_flag[idx] != 0) {
			/* flag: pole + red triangle */
			boxfill8(buf, W, COL8_000000, cx + 7, cy + 3, cx + 8, cy + 11);
			boxfill8(buf, W, COL8_ff0000, cx + 3, cy + 3, cx + 7, cy + 7);
			boxfill8(buf, W, COL8_ff0000, cx + 4, cy + 4, cx + 7, cy + 7);
			boxfill8(buf, W, COL8_ff0000, cx + 5, cy + 5, cx + 7, cy + 7);
			boxfill8(buf, W, COL8_848484, cx + 4, cy + 12, cx + 11, cy + 13);
		}
		return;
	}

	/* opened, sunken */
	boxfill8(buf, W, COL8_ffffff, cx, cy, cx + 15, cy + 15);
	boxfill8(buf, W, COL8_848484, cx, cy, cx + 15, cy);
	boxfill8(buf, W, COL8_848484, cx, cy, cx, cy + 15);

	if (g_mine[idx] != 0) {
		/* exploded mine: red background */
		boxfill8(buf, W, COL8_ff0000, cx, cy, cx + 15, cy + 15);
		boxfill8(buf, W, COL8_000000, cx + 5, cy + 5, cx + 10, cy + 10);
		boxfill8(buf, W, COL8_000000, cx + 6, cy + 4, cx + 9, cy + 11);
		boxfill8(buf, W, COL8_000000, cx + 4, cy + 6, cx + 11, cy + 9);
		boxfill8(buf, W, COL8_ffffff, cx + 6, cy + 6, cx + 7, cy + 7);
	} else if (g_near[idx] != 0) {
		dig[0] = (char)('0' + g_near[idx]);
		dig[1] = 0;
		putcn8_asc(buf, W, cx + 5, cy + 3, wm_numcol(g_near[idx]), dig);
	}
	return;
}

static void wm_draw_face(struct SHEET *sht, int cx, int cy)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize;
	int skin = COL8_ffff00;
	/* face background */
	boxfill8(buf, W, COL8_c6c6c6, cx, cy, cx + 23, cy + 23);
	boxfill8(buf, W, skin, cx + 2, cy + 2, cx + 21, cy + 21);
	if (g_over == 1) {
		/* dead: X eyes */
		boxfill8(buf, W, COL8_000000, cx + 6, cy + 8, cx + 9, cy + 11);
		boxfill8(buf, W, COL8_000000, cx + 14, cy + 8, cx + 17, cy + 11);
		boxfill8(buf, W, COL8_000000, cx + 8, cy + 15, cx + 15, cy + 16);
	} else if (g_over == 2) {
		/* win: sunglasses + smile */
		boxfill8(buf, W, COL8_000000, cx + 5, cy + 8, cx + 18, cy + 11);
		boxfill8(buf, W, COL8_000000, cx + 8, cy + 15, cx + 15, cy + 16);
	} else {
		/* smiling */
		boxfill8(buf, W, COL8_000000, cx + 7, cy + 8, cx + 8, cy + 10);
		boxfill8(buf, W, COL8_000000, cx + 15, cy + 8, cx + 16, cy + 10);
		boxfill8(buf, W, COL8_000000, cx + 9, cy + 15, cx + 14, cy + 16);
	}
	return;
}

static void wm_draw_counter(struct SHEET *sht, int x, int value)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize;
	char v[4];
	int k, n = 0;
	if (value < 0) { value = 0; }
	if (value > 999) { value = 999; }
	v[0] = (char)('0' + value / 100);
	v[1] = (char)('0' + (value / 10) % 10);
	v[2] = (char)('0' + value % 10);
	v[3] = 0;
	boxfill8(buf, W, COL8_000000, x, 26, x + 46, 42);
	for (k = 0; k < 3; k++) {
		if (v[k] != '0' || k == 2) { n = k; break; }
	}
	putcn8_asc(buf, W, x + 6 + n * 0, 29, COL8_ff0000, v);
	return;
}

static void wm_draw(struct SHEET *sht)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize, H = sht->bysize;
	int c, r, flags = 0, sec, d;
	int smile_x = WM_W / 2 - 12;

	boxfill8(buf, W, COL8_c6c6c6, 0, 22, W - 1, H - 1);

	/* header counters */
	for (r = 0; r < g_rows; r++) {
		for (c = 0; c < g_cols; c++) {
			if (g_flag[r * g_cols + c] != 0) { flags++; }
		}
	}
	wm_draw_counter(sht, 12, g_mines - flags);
	wm_draw_face(sht, smile_x, 25);
	sec = 0;
	if (g_started != 0 && g_over == 0) {
		sec = (tick10_get() - g_t0) / 100;
	} else if (g_started != 0) {
		sec = (g_t0 != 0) ? (g_t0 / 100) : 0;
	}
	wm_draw_counter(sht, WM_W - 58, sec);

	/* cells */
	for (r = 0; r < g_rows; r++) {
		for (c = 0; c < g_cols; c++) {
			wm_draw_cell(sht, c, r);
		}
	}

	/* difficulty buttons */
	for (d = 0; d < 3; d++) {
		int bx = 12 + d * 76;
		int by = H - 28;
		boxfill8(buf, W, COL8_c6c6c6, bx, by, bx + 70, by + 22);
		boxfill8(buf, W, COL8_ffffff, bx, by, bx + 70, by);
		boxfill8(buf, W, COL8_ffffff, bx, by, bx, by + 22);
		boxfill8(buf, W, COL8_848484, bx + 1, by + 21, bx + 69, by + 21);
		boxfill8(buf, W, COL8_848484, bx + 69, by + 1, bx + 69, by + 21);
		putcn8_asc(buf, W, bx + 18, by + 4,
				(d == g_sel) ? COL8_000080 : COL8_000000,
				(char *)g_diff[d].name);
	}

	sheet_refresh(sht, 0, 22, W, H - 1);
	return;
}

static void wm_on_left(struct SHEET *sht, int x, int y)
{
	int d, c, r, idx;

	/* difficulty buttons */
	if (y >= WM_H - 28 && y < WM_H - 6) {
		for (d = 0; d < 3; d++) {
			int bx = 12 + d * 76;
			if (x >= bx && x < bx + 70) {
				wm_new_game(d);
				wm_draw(sht);
				return;
			}
		}
	}
	/* smiley / reset */
	if (x >= WM_W / 2 - 12 && x < WM_W / 2 + 12 && y >= 25 && y < 47) {
		wm_new_game(g_sel);
		wm_draw(sht);
		return;
	}
	if (x < WM_OX || y < WM_OY) { return; }
	c = (x - WM_OX) / WM_CELL;
	r = (y - WM_OY) / WM_CELL;
	if (c < 0 || c >= g_cols || r < 0 || r >= g_rows) { return; }
	idx = r * g_cols + c;
	if (g_over != 0) { return; }
	if (g_started == 0) {
		g_started = 1;
		g_t0 = tick10_get();
		wm_place(idx);
	}
	if (g_open[idx] != 0) {
		wm_chord(idx);
	} else {
		wm_reveal(idx);
	}
	wm_check_win();
	wm_draw(sht);
	return;
}

static void wm_on_right(struct SHEET *sht, int x, int y)
{
	int c, r, idx;
	if (x < WM_OX || y < WM_OY) { return; }
	c = (x - WM_OX) / WM_CELL;
	r = (y - WM_OY) / WM_CELL;
	if (c < 0 || c >= g_cols || r < 0 || r >= g_rows) { return; }
	idx = r * g_cols + c;
	if (g_over != 0 || g_open[idx] != 0) { return; }
	g_flag[idx] ^= 1;
	wm_draw(sht);
	return;
}

static void wm_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	(void)dummy;
	(void)arg;
	task->cons = 0;

	wm_new_game(g_sel);
	wm_draw(sht);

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
				wm_on_left(sht, x, y);
			} else if (msg == MSG_RCLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				wm_on_right(sht, x, y);
			} else if (msg == 0x2003 || msg == MSG_LANG) {
				wm_draw(sht);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_mine(void)
{
	struct TASK *task;
	/* GBK title: 扫雷 */
	gui_open((int)&wm_task, "\xC9\xA8\xC0\xD7", WM_W, WM_H, 0, 0, &task);
	return;
}

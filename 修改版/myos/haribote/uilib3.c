/*
 * uilib3.c - view controls (third batch of the reusable widget library).
 *
 *   - list-view report (multi-column)
 *   - tree view (parent/child/sibling linked)
 *   - tab control
 *   - checked list box
 *   - splitter bar
 *
 * Coordinates are relative to the host sheet buffer. The host owns content,
 * repaint and message routing; each widget keeps only its geometry and state.
 */

#include "bootpack.h"

/* ------------------------------------------------------------------ */
/* list-view report (multi-column)                                     */
/* ------------------------------------------------------------------ */

void ui_lv_init(struct UI_LISTVIEW *v, int x, int y, int w, int h,
                struct UI_LVCOL *cols, int ncol, char ***rows, int nrow)
{
	if (v == 0) {
		return;
	}
	v->x = x;
	v->y = y;
	v->w = w;
	v->h = h;
	v->cols = cols;
	v->ncol = ncol;
	v->rows = rows;
	v->nrow = nrow;
	v->sel = -1;
	v->rowh = 18;
	v->headh = 20;
	return;
}

void ui_lv_set_sel(struct UI_LISTVIEW *v, int sel)
{
	if (v != 0) {
		v->sel = sel;
	}
	return;
}

int ui_lv_hit(const struct UI_LISTVIEW *v, int x, int y)
{
	int row;
	if (v == 0) {
		return -1;
	}
	if (x < v->x || x >= v->x + v->w || y < v->y + v->headh || y >= v->y + v->h) {
		return -1;
	}
	row = (y - (v->y + v->headh)) / v->rowh;
	if (row < 0 || row >= v->nrow) {
		return -1;
	}
	return row;
}

void ui_lv_draw(struct SHEET *sht, struct UI_LISTVIEW *v)
{
	int i, c, rx, ry, cx, colw;
	unsigned char *buf;
	int bx;

	if (sht == 0 || v == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;

	/* header */
	boxfill8(buf, bx, COL8_C6C6C6, v->x, v->y, v->x + v->w - 1, v->y + v->headh - 1);
	cx = v->x;
	for (c = 0; c < v->ncol; c++) {
		colw = v->cols[c].w;
		utxt(sht, cx + 4, v->y + 2, COL8_000000, COL8_C6C6C6, v->cols[c].title);
		if (c < v->ncol - 1) {
			boxfill8(buf, bx, COL8_848484, cx + colw - 1, v->y, cx + colw - 1, v->y + v->headh - 1);
		}
		cx += colw;
	}

	/* body */
	for (i = 0; i < v->nrow; i++) {
		ry = v->y + v->headh + i * v->rowh;
		if (ry + v->rowh > v->y + v->h) {
			break;
		}
		if (i == v->sel) {
			boxfill8(buf, bx, COL8_000080, v->x, ry, v->x + v->w - 1, ry + v->rowh - 1);
		} else {
			boxfill8(buf, bx, COL8_ffffff, v->x, ry, v->x + v->w - 1, ry + v->rowh - 1);
		}
		cx = v->x;
		for (c = 0; c < v->ncol; c++) {
			colw = v->cols[c].w;
			if (v->rows != 0 && v->rows[i] != 0 && v->rows[i][c] != 0) {
				if (i == v->sel) {
					utxt(sht, cx + 4, ry + 1, COL8_ffffff, COL8_000080, v->rows[i][c]);
				} else {
					utxt(sht, cx + 4, ry + 1, COL8_000000, COL8_ffffff, v->rows[i][c]);
				}
			}
			cx += colw;
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* tree view                                                           */
/* ------------------------------------------------------------------ */

void ui_tree_init(struct UI_TREE *t, int x, int y, int w, int h,
                  struct UI_TNODE *nodes, int n)
{
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	t->w = w;
	t->h = h;
	t->nodes = nodes;
	t->n = n;
	t->sel = -1;
	t->rowh = 18;
	return;
}

int ui_tree_depth(const struct UI_TREE *t, int idx)
{
	int d, p;
	if (t == 0 || idx < 0 || idx >= t->n) {
		return 0;
	}
	d = 0;
	p = t->nodes[idx].parent;
	while (p >= 0 && p < t->n) {
		d++;
		p = t->nodes[p].parent;
	}
	return d;
}

void ui_tree_toggle(struct UI_TREE *t, int idx)
{
	if (t == 0 || idx < 0 || idx >= t->n) {
		return;
	}
	if (t->nodes[idx].child >= 0) {
		t->nodes[idx].open = !t->nodes[idx].open;
	}
	return;
}

static void tree_collect(const struct UI_TREE *t, int idx, int *vis, int *cnt)
{
	int ch;
	if (*cnt >= 128) {
		return;
	}
	vis[(*cnt)++] = idx;
	if (t->nodes[idx].open) {
		ch = t->nodes[idx].child;
		while (ch >= 0 && ch < t->n) {
			tree_collect(t, ch, vis, cnt);
			ch = t->nodes[ch].sibling;
		}
	}
	return;
}

static int tree_visible(const struct UI_TREE *t, int *vis)
{
	int i, cnt;
	cnt = 0;
	for (i = 0; i < t->n; i++) {
		if (t->nodes[i].parent < 0) {
			tree_collect(t, i, vis, &cnt);
		}
	}
	return cnt;
}

int ui_tree_hit(const struct UI_TREE *t, int x, int y)
{
	int vis[128], n, row;
	if (t == 0) {
		return -1;
	}
	if (x < t->x || x >= t->x + t->w || y < t->y || y >= t->y + t->h) {
		return -1;
	}
	n = tree_visible(t, vis);
	row = (y - t->y) / t->rowh;
	if (row < 0 || row >= n) {
		return -1;
	}
	return vis[row];
}

void ui_tree_draw(struct SHEET *sht, struct UI_TREE *t)
{
	int vis[128], n, i, row, idx, dep, ix, ry, has_child;
	unsigned char *buf;
	int bx;

	if (sht == 0 || t == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	n = tree_visible(t, vis);

	for (i = 0; i < n; i++) {
		idx = vis[i];
		dep = ui_tree_depth(t, idx);
		ry = t->y + i * t->rowh;
		if (ry + t->rowh > t->y + t->h) {
			break;
		}
		ix = t->x + dep * 14;
		has_child = (t->nodes[idx].child >= 0);

		if (has_child) {
			boxfill8(buf, bx, COL8_ffffff, ix, ry + 3, ix + 10, ry + 11);
			boxfill8(buf, bx, COL8_848484, ix, ry + 3, ix + 10, ry + 11);
			if (t->nodes[idx].open) {
				putcn8_asc(buf, bx, ix + 3, ry + 4, COL8_000000, "-");
			} else {
				putcn8_asc(buf, bx, ix + 3, ry + 4, COL8_000000, "+");
			}
			ix += 16;
		}

		if (idx == t->sel) {
			boxfill8(buf, bx, COL8_000080, t->x, ry, t->x + t->w - 1, ry + t->rowh - 1);
			utxt(sht, ix, ry + 1, COL8_ffffff, COL8_000080, t->nodes[idx].text);
		} else {
			utxt(sht, ix, ry + 1, COL8_000000, COL8_ffffff, t->nodes[idx].text);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* tab control                                                         */
/* ------------------------------------------------------------------ */

void ui_tab_init(struct UI_TAB *t, int x, int y, int w, int h, char **titles, int n)
{
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	t->w = w;
	t->h = h;
	t->titles = titles;
	t->n = n;
	t->cur = 0;
	t->tabh = 22;
	return;
}

void ui_tab_set_cur(struct UI_TAB *t, int cur)
{
	if (t != 0 && cur >= 0 && cur < t->n) {
		t->cur = cur;
	}
	return;
}

int ui_tab_hit(const struct UI_TAB *t, int x, int y)
{
	int tw, col;
	if (t == 0 || t->n <= 0) {
		return -1;
	}
	if (x < t->x || x >= t->x + t->w || y < t->y || y >= t->y + t->tabh) {
		return -1;
	}
	tw = t->w / t->n;
	col = (x - t->x) / tw;
	if (col < 0) {
		col = 0;
	}
	if (col >= t->n) {
		col = t->n - 1;
	}
	return col;
}

void ui_tab_draw(struct SHEET *sht, struct UI_TAB *t)
{
	int i, tw, tx, ty, fg, bg, twd;
	unsigned char *buf;
	int bx;

	if (sht == 0 || t == 0 || t->n <= 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	tw = t->w / t->n;
	ty = t->y;

	for (i = 0; i < t->n; i++) {
		tx = t->x + i * tw;
		if (i == t->cur) {
			bg = COL8_ffffff;
			fg = COL8_000000;
		} else {
			bg = COL8_C6C6C6;
			fg = COL8_000000;
		}
		boxfill8(buf, bx, bg, tx, ty, tx + tw - 1, ty + t->tabh - 1);
		boxfill8(buf, bx, COL8_848484, tx, ty, tx + tw - 1, ty);
		twd = cn_strwidth(t->titles[i]);
		utxt(sht, tx + (tw - twd) / 2, ty + 3, fg, bg, t->titles[i]);
	}
	return;
}

/* ------------------------------------------------------------------ */
/* checked list box                                                    */
/* ------------------------------------------------------------------ */

void ui_cl_init(struct UI_CHECKLIST *c, int x, int y, int w, int h,
                char **items, int n, int *checked)
{
	if (c == 0) {
		return;
	}
	c->x = x;
	c->y = y;
	c->w = w;
	c->h = h;
	c->items = items;
	c->n = n;
	c->checked = checked;
	c->sel = -1;
	c->rowh = 18;
	return;
}

int ui_cl_hit(const struct UI_CHECKLIST *c, int x, int y)
{
	int row;
	if (c == 0) {
		return -1;
	}
	if (x < c->x || x >= c->x + c->w || y < c->y || y >= c->y + c->h) {
		return -1;
	}
	row = (y - c->y) / c->rowh;
	if (row < 0 || row >= c->n) {
		return -1;
	}
	return row;
}

void ui_cl_toggle(struct UI_CHECKLIST *c, int idx)
{
	if (c == 0 || idx < 0 || idx >= c->n || c->checked == 0) {
		return;
	}
	c->checked[idx] = !c->checked[idx];
	return;
}

void ui_cl_draw(struct SHEET *sht, struct UI_CHECKLIST *c)
{
	int i, ry, on;
	unsigned char *buf;
	int bx;

	if (sht == 0 || c == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	for (i = 0; i < c->n; i++) {
		ry = c->y + i * c->rowh;
		if (ry + c->rowh > c->y + c->h) {
			break;
		}
		if (i == c->sel) {
			boxfill8(buf, bx, COL8_000080, c->x, ry, c->x + c->w - 1, ry + c->rowh - 1);
		}
		on = (c->checked != 0) ? c->checked[i] : 0;
		boxfill8(buf, bx, COL8_ffffff, c->x + 2, ry + 3, c->x + 13, ry + 12);
		boxfill8(buf, bx, COL8_848484, c->x + 2, ry + 3, c->x + 13, ry + 12);
		if (on) {
			boxfill8(buf, bx, COL8_000080, c->x + 4, ry + 5, c->x + 11, ry + 10);
		}
		if (i == c->sel) {
			utxt(sht, c->x + 18, ry + 1, COL8_ffffff, COL8_000080, c->items[i]);
		} else {
			utxt(sht, c->x + 18, ry + 1, COL8_000000, COL8_ffffff, c->items[i]);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* splitter bar                                                        */
/* ------------------------------------------------------------------ */

void ui_split_init(struct UI_SPLIT *s, int x, int y, int w, int h, int horiz)
{
	if (s == 0) {
		return;
	}
	s->x = x;
	s->y = y;
	s->w = w;
	s->h = h;
	s->horiz = horiz;
	return;
}

int ui_split_hit(const struct UI_SPLIT *s, int x, int y)
{
	if (s == 0) {
		return 0;
	}
	if (s->horiz) {
		if (x < s->x || x > s->x + s->w - 1 || y < s->y - 2 || y > s->y + 2) {
			return 0;
		}
	} else {
		if (x < s->x - 2 || x > s->x + 2 || y < s->y || y > s->y + s->h - 1) {
			return 0;
		}
	}
	return 1;
}

void ui_split_draw(struct SHEET *sht, struct UI_SPLIT *s)
{
	unsigned char *buf;
	int bx;
	if (sht == 0 || s == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	if (s->horiz) {
		boxfill8(buf, bx, COL8_848484, s->x, s->y, s->x + s->w - 1, s->y);
	} else {
		boxfill8(buf, bx, COL8_848484, s->x, s->y, s->x, s->y + s->h - 1);
	}
	return;
}

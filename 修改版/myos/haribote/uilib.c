/*
 * uilib.c - reusable UI widget library.
 *
 * Purpose: central place for controls shared across the console/command line,
 * dialogs, regisry editor, log viewer, notepad, list/tree views, etc. Each
 * widget keeps only its own geomery and state; the host application owns the
 * content, repaint and message routing.
 *
 * First batch:
 *   - push button (init / draw / hit)
 *   - single-line text editor ui_edit (cursor, insert, backspace, delete,
 *     caret movement Home/End/Left/Right, pixel caret position)
 *
 * Coordinates are relative to the host sheet buffer, like the rest of the
 * MyOS graphics stack.
 */

#include "bootpack.h"

/* ------------------------------------------------------------------ */
/* push button                                                         */
/* ------------------------------------------------------------------ */

void ui_button_init(struct UI_BUTTON *b, int x, int y, int w, int h, const char *label)
{
	if (b == 0) {
		return;
	}
	b->x = x;
	b->y = y;
	b->w = w;
	b->h = h;
	b->hot = 0;
	b->disabled = 0;
	if (label != 0) {
		int k;
		for (k = 0; k < 31 && label[k] != 0; k++) {
			b->label[k] = label[k];
		}
		b->label[k] = 0;
	} else {
		b->label[0] = 0;
	}
	return;
}

void ui_button_draw(struct SHEET *sht, struct UI_BUTTON *b)
{
	struct GDIDC dc;
	int bg, fg, tw, tx, ty;
	char *lbl;

	if (sht == 0 || b == 0) {
		return;
	}
	lbl = b->label;
	if (b->disabled) {
		bg = gdi_rgb(235, 235, 235);
		fg = gdi_rgb(150, 150, 150);
	} else if (b->hot) {
		bg = gdi_rgb(216, 232, 248);
		fg = gdi_rgb(0, 0, 0);
	} else {
		bg = gdi_rgb(230, 230, 230);
		fg = gdi_rgb(0, 0, 0);
	}

	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, bg);
	gdi_fillrect(&dc, b->x, b->y, b->x + b->w - 1, b->y + b->h - 1);
	gdi_pen(&dc, gdi_rgb(255, 255, 255));
	gdi_line(&dc, b->x, b->y, b->x + b->w - 1, b->y);
	gdi_pen(&dc, gdi_rgb(144, 144, 144));
	gdi_line(&dc, b->x, b->y + b->h - 1, b->x + b->w - 1, b->y + b->h - 1);
	gdi_flush(&dc);

	tw = cn_strwidth(lbl);
	tx = b->x + (b->w - tw) / 2;
	ty = b->y + (b->h - 16) / 2;
	utxt(sht, tx, ty, fg, bg, lbl);
	return;
}

int ui_button_hit(const struct UI_BUTTON *b, int x, int y)
{
	if (b == 0) {
		return 0;
	}
	if (x < b->x || x > b->x + b->w - 1) {
		return 0;
	}
	if (y < b->y || y > b->y + b->h - 1) {
		return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* single-line text editor (state only)                                */
/* ------------------------------------------------------------------ */

void ui_edit_init(struct UI_EDIT *e, char *buf, int cap)
{
	if (e == 0) {
		return;
	}
	e->buf = buf;
	e->cap = cap;
	e->len = 0;
	e->cur = 0;
	e->changed = 0;
	if (buf != 0 && cap > 0) {
		buf[0] = 0;
	}
	return;
}

void ui_edit_insert_at(struct UI_EDIT *e, char c)
{
	int k;
	if (e == 0 || e->buf == 0) {
		return;
	}
	if (e->len >= e->cap - 1) {
		return;
	}
	for (k = e->len; k > e->cur; k--) {
		e->buf[k] = e->buf[k - 1];
	}
	e->buf[e->cur] = c;
	e->len++;
	e->cur++;
	e->buf[e->len] = 0;
	e->changed = 1;
	return;
}

void ui_edit_backspace(struct UI_EDIT *e)
{
	int k;
	if (e == 0 || e->buf == 0 || e->cur <= 0) {
		return;
	}
	for (k = e->cur - 1; k < e->len - 1; k++) {
		e->buf[k] = e->buf[k + 1];
	}
	e->len--;
	e->cur--;
	e->buf[e->len] = 0;
	e->changed = 1;
	return;
}

void ui_edit_del(struct UI_EDIT *e)
{
	int k;
	if (e == 0 || e->buf == 0 || e->cur >= e->len) {
		return;
	}
	for (k = e->cur; k < e->len - 1; k++) {
		e->buf[k] = e->buf[k + 1];
	}
	e->len--;
	e->buf[e->len] = 0;
	e->changed = 1;
	return;
}

void ui_edit_left(struct UI_EDIT *e)
{
	if (e != 0 && e->cur > 0) {
		e->cur--;
	}
	return;
}

void ui_edit_right(struct UI_EDIT *e)
{
	if (e != 0 && e->cur < e->len) {
		e->cur++;
	}
	return;
}

void ui_edit_home(struct UI_EDIT *e)
{
	if (e != 0) {
		e->cur = 0;
	}
	return;
}

void ui_edit_end(struct UI_EDIT *e)
{
	if (e != 0) {
		e->cur = e->len;
	}
	return;
}

/*
 * Dispatch one keyboard message.
 * key is the 256+code value placed on the task fifo.
 * Returns 1 if the editor consumed it, 0 otherwise (Enter/arrows/IME left to host).
 */
int ui_edit_key(struct UI_EDIT *e, int key)
{
	int c;

	if (e == 0) {
		return 0;
	}
	if (key == 256 + 8) {			/* Backspace */
		ui_edit_backspace(e);
		return 1;
	}
	if (key == 256 + 127) {			/* Del (ASCII DEL) */
		ui_edit_del(e);
		return 1;
	}
	c = key - 256;
	if (c >= 0x20 && c < 0x7f) {	/* printable ASCII */
		ui_edit_insert_at(e, (char) c);
		return 1;
	}
	return 0;
}

/* pixel width of the text from buf[0] up to buf[cur] (caret x offset) */
int ui_edit_cursor_x(struct UI_EDIT *e, int x0)
{
	unsigned char *p;
	int x;

	if (e == 0 || e->buf == 0) {
		return x0;
	}
	p = (unsigned char *) e->buf;
	x = x0;
	while ((int) (p - (unsigned char *) e->buf) < e->cur && *p != 0) {
		if (cn_is_lead(p[0]) && p[1] != 0) {
			x += 16;
			p += 2;
		} else {
			x += 8;
			p++;
		}
	}
	return x;
}

/* pixel width of the whole edited string */
int ui_edit_text_w(struct UI_EDIT *e)
{
	unsigned char *p;
	int w;

	if (e == 0 || e->buf == 0) {
		return 0;
	}
	p = (unsigned char *) e->buf;
	w = 0;
	while (*p != 0) {
		if (cn_is_lead(p[0]) && p[1] != 0) {
			w += 16;
			p += 2;
		} else {
			w += 8;
			p++;
		}
	}
	return w;
}

/* ------------------------------------------------------------------ */
/* checkbox                                                            */
/* ------------------------------------------------------------------ */

void ui_check_init(struct UI_CHECK *c, int x, int y, int w, int h, const char *label)
{
	int k;
	if (c == 0) { return; }
	c->x = x; c->y = y; c->w = w; c->h = h;
	c->checked = 0; c->hot = 0;
	if (label != 0) {
		for (k = 0; k < 31 && label[k] != 0; k++) { c->label[k] = label[k]; }
		c->label[k] = 0;
	} else {
		c->label[0] = 0;
	}
	return;
}

void ui_check_draw(struct SHEET *sht, struct UI_CHECK *c)
{
	int box = 12;
	if (sht == 0 || c == 0) { return; }
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, c->x, c->y, c->x + box - 1, c->y + box - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, c->x, c->y, c->x + box - 1, c->y + box - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, c->x + 1, c->y + 1, c->x + box - 2, c->y + box - 2);
	if (c->checked) {
		boxfill8(sht->buf, sht->bxsize, COL8_000080, c->x + 3, c->y + 3, c->x + box - 4, c->y + box - 4);
		putcn8_asc(sht->buf, sht->bxsize, c->x + 2, c->y + 1, COL8_ffffff, "*");
	}
	utxt(sht, c->x + box + 5, c->y - 2, COL8_000000, COL8_c6c6c6, c->label);
	return;
}

int ui_check_hit(const struct UI_CHECK *c, int x, int y)
{
	if (c == 0) { return 0; }
	if (x < c->x || x > c->x + c->w - 1) { return 0; }
	if (y < c->y || y > c->y + c->h - 1) { return 0; }
	return 1;
}

void ui_check_toggle(struct UI_CHECK *c)
{
	if (c != 0) { c->checked = !c->checked; }
	return;
}

/* ------------------------------------------------------------------ */
/* progress bar                                                        */
/* ------------------------------------------------------------------ */

void ui_prog_init(struct UI_PROG *p, int x, int y, int w, int h)
{
	if (p == 0) { return; }
	p->x = x; p->y = y; p->w = w; p->h = h;
	p->total = 1; p->cur = 0;
	return;
}

void ui_prog_set(struct UI_PROG *p, int cur, int total)
{
	if (p == 0) { return; }
	p->cur = cur;
	p->total = (total > 0) ? total : 1;
	return;
}

void ui_prog_draw(struct SHEET *sht, struct UI_PROG *p)
{
	int fw, k;
	if (sht == 0 || p == 0) { return; }
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, p->x, p->y, p->x + p->w - 1, p->y + p->h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, p->x, p->y, p->x + p->w - 1, p->y + p->h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, p->x + 1, p->y + 1, p->x + p->w - 2, p->y + p->h - 2);
	fw = p->w - 2;
	if (p->cur > 0) {
		k = p->cur * fw / p->total;
		if (k > fw) { k = fw; }
		if (k > 0) {
			boxfill8(sht->buf, sht->bxsize, COL8_0080ff, p->x + 1, p->y + 1, p->x + k, p->y + p->h - 2);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* single-select list                                                  */
/* ------------------------------------------------------------------ */

void ui_list_init(struct UI_LIST *l, int x, int y, int w, int h, char **items, int n)
{
	if (l == 0) { return; }
	l->x = x; l->y = y; l->w = w; l->h = h;
	l->items = items; l->n = n; l->sel = -1; l->rowh = 18;
	return;
}

void ui_list_sel(struct UI_LIST *l, int sel)
{
	if (l != 0) { l->sel = sel; }
	return;
}

int ui_list_hit(const struct UI_LIST *l, int x, int y)
{
	int row;
	if (l == 0) { return -1; }
	if (x < l->x || x >= l->x + l->w || y < l->y || y >= l->y + l->h) { return -1; }
	row = (y - l->y) / l->rowh;
	if (row < 0 || row >= l->n) { return -1; }
	return row;
}

void ui_list_draw(struct SHEET *sht, struct UI_LIST *l)
{
	int i, ry;
	if (sht == 0 || l == 0) { return; }
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, l->x, l->y, l->x + l->w - 1, l->y + l->h - 1);
	for (i = 0; i < l->n; i++) {
		ry = l->y + i * l->rowh;
		if (ry + l->rowh > l->y + l->h) { break; }
		if (i == l->sel) {
			boxfill8(sht->buf, sht->bxsize, COL8_000080, l->x, ry, l->x + l->w - 1, ry + l->rowh - 1);
			utxt(sht, l->x + 5, ry + 1, COL8_ffffff, COL8_000080, l->items[i]);
		} else {
			utxt(sht, l->x + 5, ry + 1, COL8_000000, COL8_ffffff, l->items[i]);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* clipboard                                                           */
/* ------------------------------------------------------------------ */

static char g_clip[256];

void ui_clip_set(const char *s)
{
	int k;
	g_clip[0] = 0;
	if (s == 0) { return; }
	for (k = 0; k < 255 && s[k] != 0; k++) { g_clip[k] = s[k]; }
	g_clip[k] = 0;
	return;
}

char *ui_clip_get(void)
{
	return g_clip;
}

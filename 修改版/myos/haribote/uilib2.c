/*
 * uilib2.c - form controls (second batch of the reusable widget library).
 *
 * Splits from uilib.c so the library does not grow into one big file:
 *   uilib.c  - button / single-line edit / checkbox / progress / listbox / clipboard
 *   uilib2.c - radio button / static label / group box (this file)
 *   uilib3.c - listview / treeview / tab / checked listbox / splitter (planned)
 *   uilib4.c - message box / file dialog / status bar / toolbar / tooltip (planned)
 *
 * Coordinates are relative to the host sheet buffer, same as the rest of the
 * MyOS graphics stack. The host application owns content, repaint and message
 * routing; each widget keeps only its own geometry and state.
 */

#include "bootpack.h"

/* ------------------------------------------------------------------ */
/* radio button (exclusive within a group)                            */
/* ------------------------------------------------------------------ */

void ui_radio_init(struct UI_RADIO *r, int x, int y, int w, int h, const char *label)
{
	int k;
	if (r == 0) {
		return;
	}
	r->x = x;
	r->y = y;
	r->w = w;
	r->h = h;
	r->checked = 0;
	r->hot = 0;
	if (label != 0) {
		for (k = 0; k < 31 && label[k] != 0; k++) {
			r->label[k] = label[k];
		}
		r->label[k] = 0;
	} else {
		r->label[0] = 0;
	}
	return;
}

void ui_radio_draw(struct SHEET *sht, struct UI_RADIO *r)
{
	struct GDIDC dc;
	int cx, cy;

	if (sht == 0 || r == 0) {
		return;
	}
	cx = r->x + 6;
	cy = r->y + 6;

	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, gdi_rgb(255, 255, 255));
	gdi_pen(&dc, gdi_rgb(120, 120, 120));
	gdi_circle(&dc, cx, cy, 6, 1);

	if (r->checked) {
		gdi_brush(&dc, gdi_rgb(0, 0, 128));
		gdi_pen(&dc, gdi_rgb(0, 0, 128));
		gdi_circle(&dc, cx, cy, 3, 1);
	}
	gdi_flush(&dc);

	utxt(sht, r->x + 16, r->y - 2, COL8_000000, COL8_ffffff, r->label);
	return;
}

int ui_radio_hit(const struct UI_RADIO *r, int x, int y)
{
	if (r == 0) {
		return 0;
	}
	if (x < r->x || x > r->x + r->w - 1) {
		return 0;
	}
	if (y < r->y || y > r->y + r->h - 1) {
		return 0;
	}
	return 1;
}

/* mark this radio checked; the host must clear the siblings in the group */
void ui_radio_select(struct UI_RADIO *r)
{
	if (r != 0) {
		r->checked = 1;
	}
	return;
}

/* ------------------------------------------------------------------ */
/* static label                                                        */
/* ------------------------------------------------------------------ */

void ui_static_init(struct UI_STATIC *s, int x, int y, int w, int h, const char *text, int align)
{
	int k;
	if (s == 0) {
		return;
	}
	s->x = x;
	s->y = y;
	s->w = w;
	s->h = h;
	s->align = align;
	s->frame = 0;
	if (text != 0) {
		for (k = 0; k < 63 && text[k] != 0; k++) {
			s->text[k] = text[k];
		}
		s->text[k] = 0;
	} else {
		s->text[0] = 0;
	}
	return;
}

void ui_static_draw(struct SHEET *sht, struct UI_STATIC *s)
{
	int tw, tx, ty;

	if (sht == 0 || s == 0) {
		return;
	}
	if (s->frame) {
		boxfill8(sht->buf, sht->bxsize, COL8_ffffff, s->x, s->y, s->x + s->w - 1, s->y + s->h - 1);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, s->x, s->y, s->x + s->w - 1, s->y);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, s->x, s->y, s->x, s->y + s->h - 1);
		boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, s->x + 1, s->y + 1, s->x + s->w - 2, s->y + s->h - 2);
	}

	tw = cn_strwidth(s->text);
	if (s->align == UI_ST_CENTER) {
		tx = s->x + (s->w - tw) / 2;
	} else if (s->align == UI_ST_RIGHT) {
		tx = s->x + s->w - 4 - tw;
	} else {
		tx = s->x + 4;
	}
	ty = s->y + (s->h - 16) / 2;
	utxt(sht, tx, ty, COL8_000000, COL8_ffffff, s->text);
	return;
}

/* ------------------------------------------------------------------ */
/* group box (caption border)                                          */
/* ------------------------------------------------------------------ */

void ui_group_init(struct UI_GROUP *g, int x, int y, int w, int h, const char *caption)
{
	int k;
	if (g == 0) {
		return;
	}
	g->x = x;
	g->y = y;
	g->w = w;
	g->h = h;
	if (caption != 0) {
		for (k = 0; k < 31 && caption[k] != 0; k++) {
			g->caption[k] = caption[k];
		}
		g->caption[k] = 0;
	} else {
		g->caption[0] = 0;
	}
	return;
}

void ui_group_draw(struct SHEET *sht, struct UI_GROUP *g)
{
	int capw, gx, gy, gw, gh;

	if (sht == 0 || g == 0) {
		return;
	}
	gx = g->x;
	gy = g->y + 8;
	gw = g->w;
	gh = g->h;

	/* border: light top/left, dark bottom/right */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, gx, gy, gx + gw - 1, gy);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, gx, gy, gx, gy + gh - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, gx, gy + gh - 1, gx + gw - 1, gy + gh - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, gx + gw - 1, gy, gx + gw - 1, gy + gh - 1);

	/* caption breaks the top edge */
	capw = cn_strwidth(g->caption);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, gx + 6, g->y, gx + 8 + capw, g->y + 12);
	utxt(sht, gx + 8, g->y + 1, COL8_000000, COL8_ffffff, g->caption);
	return;
}

/* ------------------------------------------------------------------ */
/* combo box (drop-down single-select)                                 */
/* ------------------------------------------------------------------ */

void ui_combo_init(struct UI_COMBO *c, int x, int y, int w, int h, char **items, int n)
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
	c->sel = -1;
	c->open = 0;
	c->rowh = 18;
	return;
}

void ui_combo_set_sel(struct UI_COMBO *c, int sel)
{
	if (c != 0) {
		c->sel = sel;
	}
	return;
}

int ui_combo_toggle_open(struct UI_COMBO *c)
{
	if (c == 0) {
		return 0;
	}
	c->open = !c->open;
	return c->open;
}

int ui_combo_hit_field(const struct UI_COMBO *c, int x, int y)
{
	if (c == 0) {
		return 0;
	}
	if (x < c->x || x > c->x + c->w - 1 || y < c->y || y > c->y + c->h - 1) {
		return 0;
	}
	return 1;
}

int ui_combo_hit_list(const struct UI_COMBO *c, int x, int y)
{
	int row;
	if (c == 0 || !c->open) {
		return -1;
	}
	if (x < c->x || x >= c->x + c->w) {
		return -1;
	}
	row = (y - (c->y + c->h)) / c->rowh;
	if (row < 0 || row >= c->n) {
		return -1;
	}
	return row;
}

void ui_combo_draw(struct SHEET *sht, struct UI_COMBO *c)
{
	int bx, by, bw, i, ry, arrow, vcx, vcy;
	char *txt;

	if (sht == 0 || c == 0) {
		return;
	}
	bx = c->x;
	by = c->y;
	bw = c->w;
	arrow = 18;

	/* field */
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, bx, by, bx + bw - 1, by + c->h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, bx, by, bx + bw - 1, by);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, bx, by, bx, by + c->h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, bx + 1, by + 1, bx + bw - 2, by + c->h - 2);

	txt = (c->sel >= 0 && c->sel < c->n) ? c->items[c->sel] : "";
	utxt(sht, bx + 5, by + 2, COL8_000000, COL8_ffffff, txt);

	/* drop-down button face */
	boxfill8(sht->buf, sht->bxsize, COL8_C6C6C6, bx + bw - arrow, by + 1, bx + bw - 2, by + c->h - 2);
	vcx = bx + bw - arrow / 2 - 1;
	vcy = by + c->h / 2;
	for (i = 0; i < 3; i++) {
		boxfill8(sht->buf, sht->bxsize, COL8_000000, vcx - i, vcy - 1 + i, vcx + i, vcy - 1 + i);
	}

	if (!c->open) {
		return;
	}
	/* drop list */
	by = c->y + c->h;
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, bx, by, bx + bw - 1, by + c->n * c->rowh - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, bx, by, bx + bw - 1, by);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, bx, by, bx, by + c->n * c->rowh - 1);
	for (i = 0; i < c->n; i++) {
		ry = by + i * c->rowh;
		if (i == c->sel) {
			boxfill8(sht->buf, sht->bxsize, COL8_000080, bx + 1, ry, bx + bw - 2, ry + c->rowh - 1);
			utxt(sht, bx + 5, ry + 1, COL8_ffffff, COL8_000080, c->items[i]);
		} else {
			utxt(sht, bx + 5, ry + 1, COL8_000000, COL8_ffffff, c->items[i]);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* multiline editor                                                    */
/* ------------------------------------------------------------------ */

static int medit_line_start(const struct UI_MEDIT *m, int idx)
{
	int i, line;
	if (m->buf == 0) {
		return 0;
	}
	line = 0;
	for (i = 0; i < m->len; i++) {
		if (line == idx) {
			return i;
		}
		if (m->buf[i] == '\n') {
			line++;
		}
	}
	return m->len;
}

static int medit_line_len(const struct UI_MEDIT *m, int start)
{
	int i = start;
	while (i < m->len && m->buf[i] != '\n') {
		i++;
	}
	return i - start;
}

static int medit_cur_line(const struct UI_MEDIT *m)
{
	int i, line;
	line = 0;
	for (i = 0; i < m->cur && i < m->len; i++) {
		if (m->buf[i] == '\n') {
			line++;
		}
	}
	return line;
}

static int medit_cur_col(const struct UI_MEDIT *m)
{
	return m->cur - medit_line_start(m, medit_cur_line(m));
}

void ui_medit_init(struct UI_MEDIT *m, char *buf, int cap, int rowh, int cols)
{
	if (m == 0) {
		return;
	}
	m->buf = buf;
	m->cap = cap;
	m->len = 0;
	m->cur = 0;
	m->topline = 0;
	m->rowh = rowh;
	m->cols = cols;
	if (buf != 0 && cap > 0) {
		buf[0] = 0;
	}
	return;
}

void ui_medit_insert_at(struct UI_MEDIT *m, char c)
{
	int k;
	if (m == 0 || m->buf == 0 || m->len >= m->cap - 1) {
		return;
	}
	for (k = m->len; k > m->cur; k--) {
		m->buf[k] = m->buf[k - 1];
	}
	m->buf[m->cur] = c;
	m->len++;
	m->cur++;
	m->buf[m->len] = 0;
	return;
}

void ui_medit_backspace(struct UI_MEDIT *m)
{
	int k;
	if (m == 0 || m->buf == 0 || m->cur <= 0) {
		return;
	}
	for (k = m->cur - 1; k < m->len - 1; k++) {
		m->buf[k] = m->buf[k + 1];
	}
	m->len--;
	m->cur--;
	m->buf[m->len] = 0;
	return;
}

void ui_medit_del(struct UI_MEDIT *m)
{
	int k;
	if (m == 0 || m->buf == 0 || m->cur >= m->len) {
		return;
	}
	for (k = m->cur; k < m->len - 1; k++) {
		m->buf[k] = m->buf[k + 1];
	}
	m->len--;
	m->buf[m->len] = 0;
	return;
}

void ui_medit_left(struct UI_MEDIT *m)
{
	if (m != 0 && m->cur > 0) {
		m->cur--;
	}
	return;
}

void ui_medit_right(struct UI_MEDIT *m)
{
	if (m != 0 && m->cur < m->len) {
		m->cur++;
	}
	return;
}

void ui_medit_home(struct UI_MEDIT *m)
{
	if (m != 0) {
		m->cur = medit_line_start(m, medit_cur_line(m));
	}
	return;
}

void ui_medit_end(struct UI_MEDIT *m)
{
	int ls;
	if (m == 0) {
		return;
	}
	ls = medit_line_start(m, medit_cur_line(m));
	m->cur = ls + medit_line_len(m, ls);
	return;
}

void ui_medit_up(struct UI_MEDIT *m)
{
	int cl, col, ls, ll;
	if (m == 0 || medit_cur_line(m) <= 0) {
		return;
	}
	cl = medit_cur_line(m) - 1;
	col = medit_cur_col(m);
	ls = medit_line_start(m, cl);
	ll = medit_line_len(m, ls);
	if (col > ll) {
		col = ll;
	}
	m->cur = ls + col;
	if (m->topline > cl) {
		m->topline = cl;
	}
	return;
}

void ui_medit_down(struct UI_MEDIT *m)
{
	int cl, col, ls, ll, lc;
	if (m == 0) {
		return;
	}
	lc = ui_medit_line_count(m);
	if (medit_cur_line(m) >= lc - 1) {
		return;
	}
	cl = medit_cur_line(m) + 1;
	col = medit_cur_col(m);
	ls = medit_line_start(m, cl);
	ll = medit_line_len(m, ls);
	if (col > ll) {
		col = ll;
	}
	m->cur = ls + col;
	return;
}

void ui_medit_enter(struct UI_MEDIT *m)
{
	if (m != 0) {
		ui_medit_insert_at(m, '\n');
	}
	return;
}

int ui_medit_key(struct UI_MEDIT *m, int key)
{
	int c;
	if (m == 0) {
		return 0;
	}
	if (key == 256 + 8) {
		ui_medit_backspace(m);
		return 1;
	}
	if (key == 256 + 127) {
		ui_medit_del(m);
		return 1;
	}
	if (key == 256 + 13) {
		ui_medit_enter(m);
		return 1;
	}
	c = key - 256;
	if (c >= 0x20 && c < 0x7f) {
		ui_medit_insert_at(m, (char) c);
		return 1;
	}
	return 0;
}

int ui_medit_line_count(const struct UI_MEDIT *m)
{
	int i, n;
	if (m == 0 || m->buf == 0) {
		return 1;
	}
	n = 1;
	for (i = 0; i < m->len; i++) {
		if (m->buf[i] == '\n') {
			n++;
		}
	}
	return n;
}

void ui_medit_draw(struct SHEET *sht, struct UI_MEDIT *m, int x, int y, int w, int h)
{
	int nlines, vis, i, ls, ll, ry, cx, cl, col, cc, k, px;
	char linebuf[64];

	if (sht == 0 || m == 0) {
		return;
	}
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, x, y, x + w - 1, y + h - 1);
	nlines = ui_medit_line_count(m);
	if (m->topline < 0) {
		m->topline = 0;
	}
	if (m->topline > nlines - 1) {
		m->topline = nlines - 1;
	}
	vis = h / m->rowh;

	for (i = 0; i < vis; i++) {
		ry = y + i * m->rowh;
		cl = m->topline + i;
		if (cl >= nlines) {
			break;
		}
		ls = medit_line_start(m, cl);
		ll = medit_line_len(m, ls);
		if (ll > 63) {
			ll = 63;
		}
		for (k = 0; k < ll; k++) {
			linebuf[k] = m->buf[ls + k];
		}
		linebuf[ll] = 0;
		utxt(sht, x + 4, ry + 1, COL8_000000, COL8_ffffff, linebuf);

		if (cl == medit_cur_line(m)) {
			col = medit_cur_col(m);
			px = x + 4;
			for (cc = 0; cc < col && cc < ll; cc++) {
				if (cn_is_lead((unsigned char) linebuf[cc]) && cc + 1 < ll) {
					px += 16;
					cc++;
				} else {
					px += 8;
				}
			}
			boxfill8(sht->buf, sht->bxsize, COL8_000000, px, ry + 2, px, ry + m->rowh - 4);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* horizontal scrollbar                                                */
/* ------------------------------------------------------------------ */

#define HSC_ARROW_W	12
#define HSC_MIN_THUMB	12

#define HSC_NONE	0
#define HSC_LEFT	1
#define HSC_LEFTTRK	2
#define HSC_THUMB	3
#define HSC_RIGHTTRK	4
#define HSC_RIGHT	5

void ui_hscrl_init(struct UI_HSCROLL *s, int x, int y, int w, int h)
{
	if (s == 0) {
		return;
	}
	s->x = x;
	s->y = y;
	s->w = w;
	s->h = h;
	s->total = 0;
	s->page = 0;
	s->pos = 0;
	return;
}

void ui_hscrl_set(struct UI_HSCROLL *s, int total, int page, int pos)
{
	if (s != 0) {
		s->total = total;
		s->page = page;
		s->pos = pos;
	}
	return;
}

int ui_hscrl_maxpos(struct UI_HSCROLL *s)
{
	int m = s->total - s->page;
	return (m < 0) ? 0 : m;
}

void ui_hscrl_thumb_rect(struct UI_HSCROLL *s, int *tx, int *ty, int *tw)
{
	int tl, tr, trackw, total, page, maxp, wdt, x, y;
	tl = s->x + HSC_ARROW_W;
	tr = s->x + s->w - HSC_ARROW_W - 1;
	trackw = tr - tl + 1;
	total = s->total;
	page = s->page;
	maxp = ui_hscrl_maxpos(s);
	y = s->y;
	if (total <= page || total <= 0) {
		wdt = trackw;
		x = tl;
	} else {
		wdt = trackw * page / total;
		if (wdt < HSC_MIN_THUMB) {
			wdt = HSC_MIN_THUMB;
		}
		if (maxp <= 0) {
			x = tl;
		} else {
			x = tl + (trackw - wdt) * s->pos / maxp;
		}
		if (x > tr - wdt + 1) {
			x = tr - wdt + 1;
		}
	}
	*tx = x;
	*ty = y;
	*tw = wdt;
	return;
}

int ui_hscrl_pos_from_x(struct UI_HSCROLL *s, int x)
{
	int tl, tr, span, tx, ty, tw, maxp, pos;
	tl = s->x + HSC_ARROW_W;
	tr = s->x + s->w - HSC_ARROW_W - 1;
	ui_hscrl_thumb_rect(s, &tx, &ty, &tw);
	span = tr - tl + 1 - tw;
	maxp = ui_hscrl_maxpos(s);
	if (span <= 0 || maxp <= 0) {
		return 0;
	}
	pos = x - tl - tw / 2;
	if (pos < 0) {
		pos = 0;
	}
	pos = pos * maxp / span;
	if (pos > maxp) {
		pos = maxp;
	}
	return pos;
}

void ui_hscrl_draw(struct SHEET *sht, struct UI_HSCROLL *s)
{
	unsigned char *buf;
	int bx, x0, x1, tl, tr, tx, ty, tw, cy, y;

	if (sht == 0 || s == 0 || s->w < HSC_ARROW_W * 2) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	x0 = s->x;
	x1 = s->x + s->w - 1;
	tl = x0 + HSC_ARROW_W;
	tr = x1 - HSC_ARROW_W;

	boxfill8(buf, bx, COL8_848484, tl, s->y, tr, s->y + s->h - 1);
	boxfill8(buf, bx, COL8_C6C6C6, x0, s->y, tl - 1, s->y + s->h - 1);
	boxfill8(buf, bx, COL8_C6C6C6, tr + 1, s->y, x1, s->y + s->h - 1);

	cy = s->y + s->h / 2;
	/* left caret */
	for (y = 0; y < 3; y++) {
		boxfill8(buf, bx, COL8_000000, x0 + 4 + y, cy - y, x0 + 4 + y, cy + y);
	}
	/* right caret */
	for (y = 0; y < 3; y++) {
		boxfill8(buf, bx, COL8_000000, x1 - 4 - y, cy - y, x1 - 4 - y, cy + y);
	}

	ui_hscrl_thumb_rect(s, &tx, &ty, &tw);
	boxfill8(buf, bx, COL8_C6C6C6, tx, ty, tx + tw - 1, ty + s->h - 1);
	boxfill8(buf, bx, COL8_FFFFFF, tx, ty, tx + tw - 1, ty);
	return;
}

int ui_hscrl_hit(struct UI_HSCROLL *s, int x, int y)
{
	int tl, tr, tx, ty, tw;
	if (s == 0 || y < s->y || y > s->y + s->h - 1) {
		return HSC_NONE;
	}
	if (x < s->x || x > s->x + s->w - 1) {
		return HSC_NONE;
	}
	tl = s->x + HSC_ARROW_W;
	tr = s->x + s->w - HSC_ARROW_W - 1;
	if (x < tl) {
		return HSC_LEFT;
	}
	if (x > tr) {
		return HSC_RIGHT;
	}
	ui_hscrl_thumb_rect(s, &tx, &ty, &tw);
	if (x >= tx && x <= tx + tw - 1) {
		return HSC_THUMB;
	}
	if (x < tx) {
		return HSC_LEFTTRK;
	}
	return HSC_RIGHTTRK;
}

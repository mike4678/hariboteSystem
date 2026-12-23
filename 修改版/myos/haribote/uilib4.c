/*
 * uilib4.c - frame / popup controls (fourth batch of the widget library).
 *
 *   - message box (layout + draw + hit; modal pump left to host)
 *   - status bar, toolbar, tooltip
 *   - trackbar, up-down spin, picture box, property grid, tray icon
 *   - application timer (host polls ui_timer_tick per system tick)
 *
 * Coordinates are relative to the host sheet buffer.
 */

#include "bootpack.h"

/* ------------------------------------------------------------------ */
/* message box                                                         */
/* ------------------------------------------------------------------ */

static int msgbox_button_count(const struct UI_MSGBOX *m)
{
	if (m->buttons == MB_OKCANCEL || m->buttons == MB_YESNO) {
		return 2;
	}
	return 1;
}

static void msgbox_button_rect(const struct UI_MSGBOX *m, int i,
                              int *rx, int *ry, int *rw, int *rh)
{
	int n, bw, bh, gap, total, sx;
	n = msgbox_button_count(m);
	bw = 80;
	bh = 24;
	gap = 10;
	total = n * bw + (n - 1) * gap;
	sx = m->x + (m->w - total) / 2;
	*rx = sx + i * (bw + gap);
	*ry = m->y + m->h - bh - 12;
	*rw = bw;
	*rh = bh;
	return;
}

void ui_msgbox_init(struct UI_MSGBOX *m, int x, int y, int w, int h,
                    const char *title, const char *text, int buttons)
{
	int k;
	if (m == 0) {
		return;
	}
	m->x = x;
	m->y = y;
	m->w = w;
	m->h = h;
	m->buttons = buttons;
	for (k = 0; k < 31 && title != 0 && title[k] != 0; k++) {
		m->title[k] = title[k];
	}
	m->title[k] = 0;
	for (k = 0; k < 127 && text != 0 && text[k] != 0; k++) {
		m->text[k] = text[k];
	}
	m->text[k] = 0;
	return;
}

void ui_msgbox_draw(struct SHEET *sht, struct UI_MSGBOX *m)
{
	unsigned char *buf;
	int bx, i, n, rx, ry, rw, rh, ly, k, line_start, line_len;
	char linebuf[64];
	char *lbl;

	if (sht == 0 || m == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;

	/* panel */
	boxfill8(buf, bx, COL8_C6C6C6, m->x, m->y, m->x + m->w - 1, m->y + m->h - 1);
	boxfill8(buf, bx, COL8_ffffff, m->x + 1, m->y + 1, m->x + m->w - 2, m->y + m->h - 2);
	/* title bar */
	boxfill8(buf, bx, COL8_000080, m->x + 1, m->y + 1, m->x + m->w - 2, m->y + 18);
	utxt(sht, m->x + 6, m->y + 3, COL8_ffffff, COL8_000080, m->title);

	/* body text (split on '\n') */
	ly = m->y + 28;
	line_start = 0;
	while (line_start < 127 && m->text[line_start] != 0) {
		line_len = 0;
		while (line_start + line_len < 127 && m->text[line_start + line_len] != 0 &&
		       m->text[line_start + line_len] != '\n') {
			line_len++;
		}
		if (line_len > 63) {
			line_len = 63;
		}
		for (k = 0; k < line_len; k++) {
			linebuf[k] = m->text[line_start + k];
		}
		linebuf[line_len] = 0;
		utxt(sht, m->x + 12, ly, COL8_000000, COL8_ffffff, linebuf);
		ly += 18;
		line_start += line_len;
		if (m->text[line_start] == '\n') {
			line_start++;
		}
	}

	/* buttons */
	n = msgbox_button_count(m);
	for (i = 0; i < n; i++) {
		msgbox_button_rect(m, i, &rx, &ry, &rw, &rh);
		boxfill8(buf, bx, COL8_C6C6C6, rx, ry, rx + rw - 1, ry + rh - 1);
		boxfill8(buf, bx, COL8_ffffff, rx, ry, rx + rw - 1, ry);
		boxfill8(buf, bx, COL8_848484, rx, ry + rh - 1, rx + rw - 1, ry + rh - 1);
		if (m->buttons == MB_YESNO) {
			lbl = (i == 0) ? "Yes" : "No";
		} else {
			lbl = (i == 0) ? "OK" : "Cancel";
		}
		{
			int tw = cn_strwidth(lbl);
			utxt(sht, rx + (rw - tw) / 2, ry + 4, COL8_000000, COL8_C6C6C6, lbl);
		}
	}
	return;
}

int ui_msgbox_hit(struct UI_MSGBOX *m, int x, int y)
{
	int i, n, rx, ry, rw, rh;
	if (m == 0) {
		return 0;
	}
	n = msgbox_button_count(m);
	for (i = 0; i < n; i++) {
		msgbox_button_rect(m, i, &rx, &ry, &rw, &rh);
		if (x >= rx && x <= rx + rw - 1 && y >= ry && y <= ry + rh - 1) {
			return (i == 0) ? 1 : 2;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* status bar                                                          */
/* ------------------------------------------------------------------ */

void ui_sb_init(struct UI_STATUSBAR *s, int x, int y, int w, int h, char **parts, int n)
{
	if (s == 0) {
		return;
	}
	s->x = x;
	s->y = y;
	s->w = w;
	s->h = h;
	s->parts = parts;
	s->n = n;
	return;
}

void ui_sb_draw(struct SHEET *sht, struct UI_STATUSBAR *s)
{
	unsigned char *buf;
	int bx, i, pw, px;
	if (sht == 0 || s == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	boxfill8(buf, bx, COL8_C6C6C6, s->x, s->y, s->x + s->w - 1, s->y + s->h - 1);
	if (s->n <= 0) {
		return;
	}
	pw = s->w / s->n;
	for (i = 0; i < s->n; i++) {
		px = s->x + i * pw;
		if (i > 0) {
			boxfill8(buf, bx, COL8_848484, px, s->y, px, s->y + s->h - 1);
		}
		if (s->parts != 0 && s->parts[i] != 0) {
			utxt(sht, px + 6, s->y + 3, COL8_000000, COL8_C6C6C6, s->parts[i]);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* toolbar                                                             */
/* ------------------------------------------------------------------ */

void ui_tb_init(struct UI_TOOLBAR *t, int x, int y, int w, int h, char **btns, int n)
{
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	t->w = w;
	t->h = h;
	t->btns = btns;
	t->n = n;
	t->hot = -1;
	t->rowh = 28;
	return;
}

int ui_tb_hit(const struct UI_TOOLBAR *t, int x, int y)
{
	int i, bx;
	if (t == 0) {
		return -1;
	}
	if (y < t->y || y > t->y + t->h - 1) {
		return -1;
	}
	bx = t->x;
	for (i = 0; i < t->n; i++) {
		if (x >= bx && x < bx + t->rowh) {
			return i;
		}
		bx += t->rowh;
	}
	return -1;
}

void ui_tb_draw(struct SHEET *sht, struct UI_TOOLBAR *t)
{
	unsigned char *buf;
	int bx, i, by;
	if (sht == 0 || t == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	boxfill8(buf, bx, COL8_C6C6C6, t->x, t->y, t->x + t->w - 1, t->y + t->h - 1);
	by = t->x;
	for (i = 0; i < t->n; i++) {
		if (i == t->hot) {
			boxfill8(buf, bx, COL8_ffffff, by, t->y + 2, by + t->rowh - 1, t->y + t->h - 2);
		}
		/* placeholder icon square; host may replace with bitmap */
		boxfill8(buf, bx, COL8_848484, by + 8, t->y + 5, by + 19, t->y + t->h - 7);
		if (t->btns != 0 && t->btns[i] != 0) {
			utxt(sht, by + 2, t->y + t->h - 11, COL8_000000, COL8_C6C6C6, t->btns[i]);
		}
		by += t->rowh;
	}
	return;
}

/* ------------------------------------------------------------------ */
/* tooltip                                                             */
/* ------------------------------------------------------------------ */

void ui_tip_init(struct UI_TOOLTIP *t, int x, int y, const char *text)
{
	int k;
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	for (k = 0; k < 63 && text != 0 && text[k] != 0; k++) {
		t->text[k] = text[k];
	}
	t->text[k] = 0;
	t->w = cn_strwidth(t->text) + 10;
	t->h = 18;
	return;
}

void ui_tip_draw(struct SHEET *sht, struct UI_TOOLTIP *t)
{
	unsigned char *buf;
	int bx;
	if (sht == 0 || t == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	boxfill8(buf, bx, COL8_ffff00, t->x, t->y, t->x + t->w - 1, t->y + t->h - 1);
	boxfill8(buf, bx, COL8_000000, t->x, t->y, t->x + t->w - 1, t->y);
	boxfill8(buf, bx, COL8_000000, t->x, t->y, t->x, t->y + t->h - 1);
	utxt(sht, t->x + 5, t->y + 1, COL8_000000, COL8_ffff00, t->text);
	return;
}

/* ------------------------------------------------------------------ */
/* trackbar                                                            */
/* ------------------------------------------------------------------ */

void ui_track_init(struct UI_TRACKBAR *t, int x, int y, int w, int h,
                   int min, int max, int horiz)
{
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	t->w = w;
	t->h = h;
	t->min = min;
	t->max = max;
	t->val = min;
	t->horiz = horiz;
	return;
}

void ui_track_setval(struct UI_TRACKBAR *t, int val)
{
	if (t == 0) {
		return;
	}
	if (val < t->min) {
		val = t->min;
	}
	if (val > t->max) {
		val = t->max;
	}
	t->val = val;
	return;
}

int ui_track_pos_from_x(struct UI_TRACKBAR *t, int x)
{
	int span, pos;
	if (t == 0 || t->max <= t->min) {
		return t->min;
	}
	span = t->w - 20;
	if (span <= 0) {
		return t->min;
	}
	pos = (x - t->x - 10) * (t->max - t->min) / span;
	if (pos < 0) {
		pos = 0;
	}
	if (pos > t->max - t->min) {
		pos = t->max - t->min;
	}
	return t->min + pos;
}

void ui_track_draw(struct SHEET *sht, struct UI_TRACKBAR *t)
{
	unsigned char *buf;
	int bx, cx, frac, tx;
	if (sht == 0 || t == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	cx = t->y + t->h / 2;
	boxfill8(buf, bx, COL8_848484, t->x + 4, cx, t->x + t->w - 5, cx);
	if (t->max > t->min) {
		frac = (t->val - t->min) * (t->w - 20) / (t->max - t->min);
	} else {
		frac = 0;
	}
	tx = t->x + 10 + frac;
	boxfill8(buf, bx, COL8_C6C6C6, tx - 4, cx - 6, tx + 4, cx + 6);
	boxfill8(buf, bx, COL8_ffffff, tx - 4, cx - 6, tx + 4, cx - 6);
	return;
}

/* ------------------------------------------------------------------ */
/* up-down spin                                                        */
/* ------------------------------------------------------------------ */

void ui_updown_init(struct UI_UPDOWN *u, int x, int y, int w, int h, int min, int max)
{
	if (u == 0) {
		return;
	}
	u->x = x;
	u->y = y;
	u->w = w;
	u->h = h;
	u->min = min;
	u->max = max;
	u->val = min;
	return;
}

void ui_updown_setval(struct UI_UPDOWN *u, int val)
{
	if (u == 0) {
		return;
	}
	if (val < u->min) {
		val = u->min;
	}
	if (val > u->max) {
		val = u->max;
	}
	u->val = val;
	return;
}

void ui_updown_step(struct UI_UPDOWN *u, int dir)
{
	if (u == 0) {
		return;
	}
	u->val += dir;
	if (u->val < u->min) {
		u->val = u->min;
	}
	if (u->val > u->max) {
		u->val = u->max;
	}
	return;
}

int ui_updown_hit(const struct UI_UPDOWN *u, int x, int y)
{
	int mid;
	if (u == 0) {
		return 0;
	}
	if (x < u->x || x > u->x + u->w - 1 || y < u->y || y > u->y + u->h - 1) {
		return 0;
	}
	mid = u->y + u->h / 2;
	return (y < mid) ? 1 : 2;
}

void ui_updown_draw(struct SHEET *sht, struct UI_UPDOWN *u)
{
	unsigned char *buf;
	int bx, cx, cy;
	if (sht == 0 || u == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	cx = u->x + u->w / 2;
	cy = u->y + u->h / 4;
	boxfill8(buf, bx, COL8_C6C6C6, u->x, u->y, u->x + u->w - 1, u->y + u->h - 1);
	/* up caret */
	boxfill8(buf, bx, COL8_000000, cx - 3, cy, cx + 3, cy);
	boxfill8(buf, bx, COL8_000000, cx - 2, cy + 1, cx + 2, cy + 1);
	boxfill8(buf, bx, COL8_000000, cx - 1, cy + 2, cx + 1, cy + 2);
	/* down caret */
	cy = u->y + u->h * 3 / 4;
	boxfill8(buf, bx, COL8_000000, cx - 1, cy - 2, cx + 1, cy - 2);
	boxfill8(buf, bx, COL8_000000, cx - 2, cy - 1, cx + 2, cy - 1);
	boxfill8(buf, bx, COL8_000000, cx - 3, cy, cx + 3, cy);
	return;
}

/* ------------------------------------------------------------------ */
/* picture box                                                         */
/* ------------------------------------------------------------------ */

void ui_pic_init(struct UI_PICTURE *p, int x, int y, int w, int h,
                 unsigned char *bmp, int sw, int sh, int transparent)
{
	if (p == 0) {
		return;
	}
	p->x = x;
	p->y = y;
	p->w = w;
	p->h = h;
	p->bmp = bmp;
	p->sw = sw;
	p->sh = sh;
	p->transparent = transparent;
	return;
}

void ui_pic_draw(struct SHEET *sht, struct UI_PICTURE *p)
{
	struct GDIDC dc;
	if (sht == 0 || p == 0) {
		return;
	}
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, p->x, p->y, p->x + p->w - 1, p->y + p->h - 1);
	if (p->bmp == 0 || p->sw <= 0 || p->sh <= 0) {
		return;
	}
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_blit(&dc, p->x, p->y, p->bmp, p->sw, p->sh, p->transparent);
	gdi_flush(&dc);
	return;
}

/* ------------------------------------------------------------------ */
/* property grid                                                       */
/* ------------------------------------------------------------------ */

void ui_pg_init(struct UI_PROPGRID *g, int x, int y, int w, int h,
                char **names, char **vals, int n)
{
	if (g == 0) {
		return;
	}
	g->x = x;
	g->y = y;
	g->w = w;
	g->h = h;
	g->names = names;
	g->vals = vals;
	g->n = n;
	g->sel = -1;
	g->rowh = 18;
	return;
}

int ui_pg_hit(const struct UI_PROPGRID *g, int x, int y)
{
	int row;
	if (g == 0) {
		return -1;
	}
	if (x < g->x || x >= g->x + g->w || y < g->y || y >= g->y + g->h) {
		return -1;
	}
	row = (y - g->y) / g->rowh;
	if (row < 0 || row >= g->n) {
		return -1;
	}
	return row;
}

void ui_pg_draw(struct SHEET *sht, struct UI_PROPGRID *g)
{
	unsigned char *buf;
	int bx, i, ry, namew;
	if (sht == 0 || g == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	namew = g->w * 2 / 5;
	for (i = 0; i < g->n; i++) {
		ry = g->y + i * g->rowh;
		if (ry + g->rowh > g->y + g->h) {
			break;
		}
		if (i == g->sel) {
			boxfill8(buf, bx, COL8_000080, g->x, ry, g->x + g->w - 1, ry + g->rowh - 1);
		} else {
			boxfill8(buf, bx, COL8_ffffff, g->x, ry, g->x + g->w - 1, ry + g->rowh - 1);
		}
		boxfill8(buf, bx, COL8_848484, g->x + namew, ry, g->x + namew, ry + g->rowh - 1);
		if (i == g->sel) {
			utxt(sht, g->x + 5, ry + 1, COL8_ffffff, COL8_000080, g->names[i]);
			utxt(sht, g->x + namew + 5, ry + 1, COL8_ffffff, COL8_000080, g->vals[i]);
		} else {
			utxt(sht, g->x + 5, ry + 1, COL8_000000, COL8_ffffff, g->names[i]);
			utxt(sht, g->x + namew + 5, ry + 1, COL8_000000, COL8_ffffff, g->vals[i]);
		}
	}
	return;
}

/* ------------------------------------------------------------------ */
/* tray icon placeholder                                               */
/* ------------------------------------------------------------------ */

void ui_tray_init(struct UI_TRAY *t, int x, int y, int w, int h, int icon, const char *tip)
{
	int k;
	if (t == 0) {
		return;
	}
	t->x = x;
	t->y = y;
	t->w = w;
	t->h = h;
	t->icon = icon;
	for (k = 0; k < 15 && tip != 0 && tip[k] != 0; k++) {
		t->tip[k] = tip[k];
	}
	t->tip[k] = 0;
	return;
}

int ui_tray_hit(const struct UI_TRAY *t, int x, int y)
{
	if (t == 0) {
		return 0;
	}
	if (x < t->x || x > t->x + t->w - 1 || y < t->y || y > t->y + t->h - 1) {
		return 0;
	}
	return 1;
}

void ui_tray_draw(struct SHEET *sht, struct UI_TRAY *t)
{
	unsigned char *buf;
	int bx;
	if (sht == 0 || t == 0) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	boxfill8(buf, bx, COL8_C6C6C6, t->x, t->y, t->x + t->w - 1, t->y + t->h - 1);
	boxfill8(buf, bx, COL8_848484, t->x + 3, t->y + 3, t->x + t->w - 4, t->y + t->h - 4);
	return;
}

/* ------------------------------------------------------------------ */
/* application timer                                                   */
/* ------------------------------------------------------------------ */

void ui_timer_register(struct UI_TIMER *t, int id, int period)
{
	if (t == 0) {
		return;
	}
	t->id = id;
	t->period = period;
	t->ticks = 0;
	t->expired = 0;
	return;
}

void ui_timer_tick(struct UI_TIMER *t)
{
	if (t == 0 || t->period <= 0) {
		return;
	}
	t->ticks++;
	if (t->ticks >= t->period) {
		t->expired = 1;
		t->ticks = 0;
	}
	return;
}

int ui_timer_expired(struct UI_TIMER *t)
{
	if (t == 0) {
		return 0;
	}
	if (t->expired) {
		t->expired = 0;
		return 1;
	}
	return 0;
}

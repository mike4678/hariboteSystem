/*
 * uiscroll.c - generic vertical scrollbar widget.
 *
 * Reusable widget intended for the future uilib: the control holds only its
 * own geometry and scroll state; the caller owns the content and decides what
 * repaint means. Geometry / hit-test / drawing are independent of the console
 * so the same widget can be reused by list views, text editors, log viewers,
 * etc.
 *
 * Coordinates are relative to the host sheet buffer.
 */

#include "bootpack.h"

#define SCRL_ARROW_H	12
#define SCRL_MIN_THUMB	12

/* region codes returned by scrl_hit() */
#define SCRL_HIT_NONE	0
#define SCRL_HIT_UP	1
#define SCRL_HIT_UPTRK	2
#define SCRL_HIT_THUMB	3
#define SCRL_HIT_DNTRK	4
#define SCRL_HIT_DOWN	5

void scrl_init(struct SCROLLBAR *sb, int x, int y, int w, int h)
{
	sb->x = x;
	sb->y = y;
	sb->w = w;
	sb->h = h;
	sb->total = 0;
	sb->page = 0;
	sb->pos = 0;
	return;
}

void scrl_set(struct SCROLLBAR *sb, int total, int page, int pos)
{
	sb->total = total;
	sb->page = page;
	sb->pos = pos;
	return;
}

int scrl_maxpos(struct SCROLLBAR *sb)
{
	int m = sb->total - sb->page;
	if (m < 0) {
		m = 0;
	}
	return m;
}

/* thumb pixel range inside the track (excluding arrows) */
static void scrl_track(struct SCROLLBAR *sb, int *top, int *bot)
{
	*top = sb->y + SCRL_ARROW_H;
	*bot = sb->y + sb->h - SCRL_ARROW_H - 1;
	return;
}

/* thumb rect: left/top/height in sheet coordinates */
void scrl_thumb_rect(struct SCROLLBAR *sb, int *tx, int *ty, int *th)
{
	int ttop, tbot, trackh, total, page, maxp, h, y;
	scrl_track(sb, &ttop, &tbot);
	trackh = tbot - ttop + 1;
	total = sb->total;
	page = sb->page;
	maxp = scrl_maxpos(sb);
	if (total <= page || total <= 0) {
		h = trackh;
		y = ttop;
	} else {
		h = trackh * page / total;
		if (h < SCRL_MIN_THUMB) {
			h = SCRL_MIN_THUMB;
		}
		if (maxp <= 0) {
			y = ttop;
		} else {
			y = ttop + (trackh - h) * sb->pos / maxp;
		}
		if (y > tbot - h + 1) {
			y = tbot - h + 1;
		}
	}
	*tx = sb->x;
	*ty = y;
	*th = h;
	return;
}

/* map a pointer y inside the track to a scroll position (for thumb drag) */
int scrl_pos_from_y(struct SCROLLBAR *sb, int y)
{
	int ttop, tbot, span, tx, ty, th, maxp, pos;
	scrl_track(sb, &ttop, &tbot);
	scrl_thumb_rect(sb, &tx, &ty, &th);
	span = tbot - ttop + 1 - th;
	maxp = scrl_maxpos(sb);
	if (span <= 0 || maxp <= 0) {
		return 0;
	}
	pos = y - ttop - th / 2;
	if (pos < 0) {
		pos = 0;
	}
	pos = pos * maxp / span;
	if (pos > maxp) {
		pos = maxp;
	}
	return pos;
}

void scrl_draw(struct SHEET *sht, struct SCROLLBAR *sb)
{
	unsigned char *buf;
	int bx, x0, x1, ttop, tbot, th, ty, tx, cx, y;

	if (sht == 0 || sb == 0 || sb->h < SCRL_ARROW_H * 2) {
		return;
	}
	buf = sht->buf;
	bx = sht->bxsize;
	x0 = sb->x;
	x1 = sb->x + sb->w - 1;
	scrl_track(sb, &ttop, &tbot);

	/* track background */
	boxfill8(buf, bx, COL8_848484, x0, ttop, x1, tbot);

	/* arrow button faces */
	boxfill8(buf, bx, COL8_C6C6C6, x0, sb->y, x1, sb->y + SCRL_ARROW_H - 1);
	boxfill8(buf, bx, COL8_C6C6C6, x0, tbot + 1, x1, sb->y + sb->h - 1);

	cx = (x0 + x1) / 2;

	/* up caret */
	for (y = 0; y < 3; y++) {
		int l = cx - y;
		int r = cx + y;
		boxfill8(buf, bx, COL8_000000, l, sb->y + 4 + y, r, sb->y + 4 + y);
	}
	/* down caret */
	for (y = 0; y < 3; y++) {
		int l = cx - y;
		int r = cx + y;
		boxfill8(buf, bx, COL8_000000, l, tbot + 4 + (2 - y), r, tbot + 4 + (2 - y));
	}

	scrl_thumb_rect(sb, &tx, &ty, &th);
	boxfill8(buf, bx, COL8_C6C6C6, x0, ty, x1, ty + th - 1);
	/* thumb edge highlight */
	boxfill8(buf, bx, COL8_FFFFFF, x0, ty, x1, ty);
	boxfill8(buf, bx, COL8_FFFFFF, x0, ty, x0, ty + th - 1);
	return;
}

int scrl_hit(struct SCROLLBAR *sb, int x, int y)
{
	int ttop, tbot, tx, ty, th;

	if (sb == 0 || x < sb->x || x > sb->x + sb->w - 1) {
		return SCRL_HIT_NONE;
	}
	if (y < sb->y || y > sb->y + sb->h - 1) {
		return SCRL_HIT_NONE;
	}
	scrl_track(sb, &ttop, &tbot);
	if (y < sb->y + SCRL_ARROW_H) {
		return SCRL_HIT_UP;
	}
	if (y > tbot) {
		return SCRL_HIT_DOWN;
	}
	scrl_thumb_rect(sb, &tx, &ty, &th);
	if (y >= ty && y <= ty + th - 1) {
		return SCRL_HIT_THUMB;
	}
	if (y < ty) {
		return SCRL_HIT_UPTRK;
	}
	return SCRL_HIT_DNTRK;
}

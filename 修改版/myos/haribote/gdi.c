/* gdi.c : MyOS 图形设备接口（GDI）
 *
 * 一个精简的 Windows 风格 GDI：
 *   DC（设备上下文） / 画笔（pen） / 画刷（brush） / 裁剪矩形 /
 *   线、矩形、椭圆、圆、多边形、文字、渐变、位块传送 / 脏矩形刷新
 *
 * 所有坐标都是"画布内坐标"，DC 里记录画布在窗口中的原点与裁剪范围，
 * 绘制完调用 gdi_flush() 一次性刷新屏幕（避免每个像素都刷新）。
 */

#include "bootpack.h"

void gdi_arc4(struct GDIDC *dc, int cx, int cy, int r, int q);

/* ---------- 内部：调色板换算 ---------- */

/* palette: 0..15 是 16 色固定表，16..231 是 6x6x6 色立方 */
int gdi_rgb(int r, int g, int b)
{
	if (r < 0) { r = 0; }
	if (r > 255) { r = 255; }
	if (g < 0) { g = 0; }
	if (g > 255) { g = 255; }
	if (b < 0) { b = 0; }
	if (b > 255) { b = 255; }
	return 0xFF000000 | (r << 16) | (g << 8) | b;
}

static void gdi_unrgb(int c, int *pr, int *pg, int *pb)
{
	*pr = (c >> 16) & 0xff;
	*pg = (c >> 8) & 0xff;
	*pb = c & 0xff;
	return;
}

/* ---------- 内部：脏矩形 ---------- */

static void gdi_dirty(struct GDIDC *dc, int x0, int y0, int x1, int y1)
{
	if (x0 < dc->cx0) { x0 = dc->cx0; }
	if (y0 < dc->cy0) { y0 = dc->cy0; }
	if (x1 > dc->cx1) { x1 = dc->cx1; }
	if (y1 > dc->cy1) { y1 = dc->cy1; }
	if (x0 > x1 || y0 > y1) {
		return;
	}
	if (x0 < dc->dx0) { dc->dx0 = x0; }
	if (y0 < dc->dy0) { dc->dy0 = y0; }
	if (x1 > dc->dx1) { dc->dx1 = x1; }
	if (y1 > dc->dy1) { dc->dy1 = y1; }
	return;
}

/* ---------- DC 管理 ---------- */

void gdi_init(struct GDIDC *dc, struct SHEET *sht, int x, int y, int w, int h)
{
	dc->sht = sht;
	dc->ox = x;
	dc->oy = y;
	dc->cx0 = x;
	dc->cy0 = y;
	dc->cx1 = x + w - 1;
	dc->cy1 = y + h - 1;
	if (dc->cx1 > sht->bxsize - 1) { dc->cx1 = sht->bxsize - 1; }
	if (dc->cy1 > sht->bysize - 1) { dc->cy1 = sht->bysize - 1; }
	dc->pen = COL8_000000;
	dc->brush = COL8_ffffff;
	dc->penw = 1;
	dc->xor = 0;
	dc->px = 0;
	dc->py = 0;
	dc->dx0 = 0x7fffffff;
	dc->dy0 = 0x7fffffff;
	dc->dx1 = -1;
	dc->dy1 = -1;
	return;
}

void gdi_pen(struct GDIDC *dc, int col)
{
	dc->pen = col;
	return;
}

void gdi_brush(struct GDIDC *dc, int col)
{
	dc->brush = col;
	return;
}

void gdi_penw(struct GDIDC *dc, int w)
{
	if (w < 1) { w = 1; }
	if (w > 8) { w = 8; }
	dc->penw = w;
	return;
}

void gdi_xor(struct GDIDC *dc, int on)
{
	dc->xor = on;
	return;
}

void gdi_moveto(struct GDIDC *dc, int x, int y)
{
	dc->px = x;
	dc->py = y;
	return;
}

/* ---------- 像素 ---------- */

void gdi_pset(struct GDIDC *dc, int x, int y)
{
	struct SHEET *s;
	int wx, wy;

	wx = x + dc->ox;
	wy = y + dc->oy;
	if (wx < dc->cx0 || dc->cx1 < wx || wy < dc->cy0 || dc->cy1 < wy) {
		return;
	}
	s = dc->sht;
	if (dc->xor != 0) {
		((unsigned int *) s->buf)[wy * s->bxsize + wx] ^= (unsigned int) dc->pen;
	} else {
		((unsigned int *) s->buf)[wy * s->bxsize + wx] = (unsigned int) dc->pen;
	}
	gdi_dirty(dc, wx, wy, wx, wy);
	return;
}

/* 单像素水平线（不受 penw 影响，填充用） */
void gdi_hline(struct GDIDC *dc, int x0, int x1, int y)
{
	struct SHEET *s;
	int x, wx, wy;

	if (x0 > x1) {
		x = x0;
		x0 = x1;
		x1 = x;
	}
	wy = y + dc->oy;
	if (wy < dc->cy0 || dc->cy1 < wy) {
		return;
	}
	if (x0 + dc->ox < dc->cx0) { x0 = dc->cx0 - dc->ox; }
	if (x1 + dc->ox > dc->cx1) { x1 = dc->cx1 - dc->ox; }
	if (x0 > x1) {
		return;
	}
	s = dc->sht;
	wx = x0 + dc->ox;
	for (x = x0; x <= x1; x++) {
		if (dc->xor != 0) {
			((unsigned int *) s->buf)[wy * s->bxsize + wx] ^= (unsigned int) dc->pen;
		} else {
			((unsigned int *) s->buf)[wy * s->bxsize + wx] = (unsigned int) dc->pen;
		}
		wx++;
	}
	gdi_dirty(dc, x0 + dc->ox, wy, x1 + dc->ox, wy);
	return;
}

static void gdi_vline(struct GDIDC *dc, int y0, int y1, int x)
{
	int y;

	for (y = y0; y <= y1; y++) {
		gdi_pset(dc, x, y);
	}
	return;
}

/* 粗画笔：在 (x,y) 画 penw x penw 的方块 */
static void gdi_penblock(struct GDIDC *dc, int x, int y)
{
	int h, i, j;

	h = dc->penw - 1;
	if (h <= 0) {
		gdi_pset(dc, x, y);
		return;
	}
	for (j = 0; j <= h; j++) {
		for (i = 0; i <= h; i++) {
			gdi_pset(dc, x - (h / 2) + i, y - (h / 2) + j);
		}
	}
	return;
}

/* ---------- 直线 ---------- */

void gdi_line(struct GDIDC *dc, int x0, int y0, int x1, int y1)
{
	int dx, dy, sx, sy, err, e2;

	dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
	dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
	sx = (x0 < x1) ? 1 : -1;
	sy = (y0 < y1) ? 1 : -1;
	err = dx - dy;
	for (;;) {
		gdi_penblock(dc, x0, y0);
		if (x0 == x1 && y0 == y1) {
			break;
		}
		e2 = err * 2;
		if (e2 > -dy) {
			err -= dy;
			x0 += sx;
		}
		if (e2 < dx) {
			err += dx;
			y0 += sy;
		}
	}
	return;
}

void gdi_lineto(struct GDIDC *dc, int x, int y)
{
	gdi_line(dc, dc->px, dc->py, x, y);
	dc->px = x;
	dc->py = y;
	return;
}

/* ---------- 矩形 ---------- */

void gdi_fillrect(struct GDIDC *dc, int x0, int y0, int x1, int y1)
{
	int old, y;

	old = dc->pen;
	dc->pen = dc->brush;
	for (y = y0; y <= y1; y++) {
		gdi_hline(dc, x0, x1, y);
	}
	dc->pen = old;
	return;
}

void gdi_rect(struct GDIDC *dc, int x0, int y0, int x1, int y1)
{
	gdi_hline(dc, x0, x1, y0);
	gdi_hline(dc, x0, x1, y1);
	gdi_vline(dc, y0, y1, x0);
	gdi_vline(dc, y0, y1, x1);
	return;
}

void gdi_roundrect(struct GDIDC *dc, int x0, int y0, int x1, int y1, int r)
{
	int d;

	d = r ? r : 1;
	gdi_hline(dc, x0 + d, x1 - d, y0);
	gdi_hline(dc, x0 + d, x1 - d, y1);
	gdi_vline(dc, y0 + d, y1 - d, x0);
	gdi_vline(dc, y0 + d, y1 - d, x1);
	gdi_arc4(dc, x0 + d, y0 + d, d, 1);
	gdi_arc4(dc, x1 - d, y0 + d, d, 2);
	gdi_arc4(dc, x0 + d, y1 - d, d, 3);
	gdi_arc4(dc, x1 - d, y1 - d, d, 4);
	return;
}

/* 圆角四个 1/4 弧：q=1 左上 2 右上 3 左下 4 右下 */
void gdi_arc4(struct GDIDC *dc, int cx, int cy, int r, int q)
{
	int x, y, d;

	x = 0;
	y = r;
	d = 3 - 2 * r;
	while (x <= y) {
		if (q == 1) {
			gdi_pset(dc, cx - y, cy - x);
			gdi_pset(dc, cx - x, cy - y);
		} else if (q == 2) {
			gdi_pset(dc, cx + y, cy - x);
			gdi_pset(dc, cx + x, cy - y);
		} else if (q == 3) {
			gdi_pset(dc, cx - y, cy + x);
			gdi_pset(dc, cx - x, cy + y);
		} else {
			gdi_pset(dc, cx + y, cy + x);
			gdi_pset(dc, cx + x, cy + y);
		}
		if (d < 0) {
			d += 4 * x + 6;
		} else {
			d += 4 * (x - y) + 10;
			y--;
		}
		x++;
	}
	return;
}

/* ---------- 圆 / 椭圆 ---------- */

void gdi_circle(struct GDIDC *dc, int cx, int cy, int r, int fill)
{
	int x, y, d, old;

	if (r < 1) {
		return;
	}
	if (fill != 0) {
		old = dc->pen;
		dc->pen = dc->brush;
		for (y = -r; y <= r; y++) {
			x = 0;
			while ((x + 1) * (x + 1) + y * y <= r * r) {
				x++;
			}
			gdi_hline(dc, cx - x, cx + x, cy + y);
		}
		dc->pen = old;
	}
	x = 0;
	y = r;
	d = 3 - 2 * r;
	while (x <= y) {
		gdi_pset(dc, cx + x, cy + y);
		gdi_pset(dc, cx - x, cy + y);
		gdi_pset(dc, cx + x, cy - y);
		gdi_pset(dc, cx - x, cy - y);
		gdi_pset(dc, cx + y, cy + x);
		gdi_pset(dc, cx - y, cy + x);
		gdi_pset(dc, cx + y, cy - x);
		gdi_pset(dc, cx - y, cy - x);
		if (d < 0) {
			d += 4 * x + 6;
		} else {
			d += 4 * (x - y) + 10;
			y--;
		}
		x++;
	}
	return;
}

/* 椭圆：|dx/rx|^2+|dy/ry|^2<=1，用 Q10 定点避免浮点 */
static int ell_in(int dx, int dy, int rx, int ry)
{
	int a, b;

	a = dx * 1024 / rx;
	b = dy * 1024 / ry;
	return (a * a + b * b <= 1048576);
}

void gdi_ellipse(struct GDIDC *dc, int cx, int cy, int rx, int ry, int fill)
{
	int dy, lo, hi, mid, old, best, prev;

	if (rx < 1 || ry < 1) {
		return;
	}
	if (fill != 0) {
		old = dc->pen;
		dc->pen = dc->brush;
		for (dy = -ry; dy <= ry; dy++) {
			lo = 0;
			hi = rx;
			best = -1;
			while (lo <= hi) {
				mid = (lo + hi) / 2;
				if (ell_in(mid, dy, rx, ry)) {
					best = mid;
					lo = mid + 1;
				} else {
					hi = mid - 1;
				}
			}
			if (best >= 0) {
				gdi_hline(dc, cx - best, cx + best, cy + dy);
			}
		}
		dc->pen = old;
	}
	prev = -1;
	for (dy = -ry; dy <= ry; dy++) {
		lo = 0;
		hi = rx;
		best = -1;
		while (lo <= hi) {
			mid = (lo + hi) / 2;
			if (ell_in(mid, dy, rx, ry)) {
				best = mid;
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
		if (best >= 0) {
			if (prev >= 0) {
				/* 相邻两行之间补水平段，避免宽高差大时出现虚线 */
				gdi_hline(dc, cx - best, cx - prev, cy + dy);
				gdi_hline(dc, cx + prev, cx + best, cy + dy);
			} else {
				gdi_pset(dc, cx - best, cy + dy);
				gdi_pset(dc, cx + best, cy + dy);
			}
			prev = best;
		}
	}
	return;
}

/* ---------- 多边形 ---------- */

void gdi_poly(struct GDIDC *dc, int *pts, int n, int fill)
{
	int i, j, k, y, y0, y1, xs[32], t, cnt, old;

	if (n < 2) {
		return;
	}
	if (fill != 0 && n <= 32) {
		y0 = pts[1];
		y1 = pts[1];
		for (i = 1; i < n; i++) {
			if (pts[i * 2 + 1] < y0) { y0 = pts[i * 2 + 1]; }
			if (pts[i * 2 + 1] > y1) { y1 = pts[i * 2 + 1]; }
		}
		old = dc->pen;
		dc->pen = dc->brush;
		for (y = y0; y <= y1; y++) {
			cnt = 0;
			for (i = 0; i < n; i++) {
				j = i + 1;
				if (j >= n) { j = 0; }
				/* 边的两个端点跨过扫描线 y 才求交 */
				if ((pts[i * 2 + 1] <= y && y < pts[j * 2 + 1]) ||
						(pts[j * 2 + 1] <= y && y < pts[i * 2 + 1])) {
					if (cnt < 32) {
						xs[cnt] = pts[i * 2] + (y - pts[i * 2 + 1]) *
								(pts[j * 2] - pts[i * 2]) / (pts[j * 2 + 1] - pts[i * 2 + 1]);
						cnt++;
					}
				}
			}
			for (i = 0; i < cnt; i++) {
				for (j = i + 1; j < cnt; j++) {
					if (xs[j] < xs[i]) {
						t = xs[i];
						xs[i] = xs[j];
						xs[j] = t;
					}
				}
			}
			for (i = 0; i + 1 < cnt; i += 2) {
				gdi_hline(dc, xs[i], xs[i + 1], y);
			}
		}
		dc->pen = old;
	}
	for (i = 0; i < n; i++) {
		j = i + 1;
		if (j >= n) {
			j = 0;
		}
		gdi_line(dc, pts[i * 2], pts[i * 2 + 1], pts[j * 2], pts[j * 2 + 1]);
	}
	return;
}

/* ---------- 文字 ---------- */

void gdi_text(struct GDIDC *dc, int x, int y, int col, int bg, char *s)
{
	int w, wx, wy, h;

	w = cn_strwidth(s);
	if (w <= 0) {
		w = 8;
	}
	h = 16;
	wx = x + dc->ox;
	wy = y + dc->oy;
	if (wx < dc->cx0 || wy < dc->cy0 || wx + w - 1 > dc->cx1 || wy + h - 1 > dc->cy1) {
		return;
	}
	if (bg >= 0) {
		boxfill8(dc->sht->buf, dc->sht->bxsize, bg, wx, wy, wx + w - 1, wy + h - 1);
	}
	putcn8_asc(dc->sht->buf, dc->sht->bxsize, wx, wy, col, s);
	gdi_dirty(dc, wx, wy, wx + w - 1, wy + h - 1);
	return;
}

/* ---------- 渐变 ---------- */

void gdi_gradv(struct GDIDC *dc, int x0, int y0, int x1, int y1, int c0, int c1)
{
	int r0, g0, b0, r1, g1, b1, r, g, b, y, n, old;

	if (y1 < y0) {
		return;
	}
	gdi_unrgb(c0, &r0, &g0, &b0);
	gdi_unrgb(c1, &r1, &g1, &b1);
	n = y1 - y0;
	if (n < 1) {
		n = 1;
	}
	old = dc->pen;
	for (y = y0; y <= y1; y++) {
		r = r0 + (r1 - r0) * (y - y0) / n;
		g = g0 + (g1 - g0) * (y - y0) / n;
		b = b0 + (b1 - b0) * (y - y0) / n;
		dc->pen = gdi_rgb(r, g, b);
		gdi_hline(dc, x0, x1, y);
	}
	dc->pen = old;
	return;
}

/* ---------- 位块传送（透明色可指定） ---------- */

void gdi_blit(struct GDIDC *dc, int x, int y, unsigned char *src, int sw, int sh, int transparent)
{
	int i, j;
	unsigned int c;

	for (j = 0; j < sh; j++) {
		for (i = 0; i < sw; i++) {
			c = ((unsigned int *) src)[j * sw + i];
			if (transparent >= 0 && (int) c == transparent) {
				continue;
			}
			dc->pen = (int) c;
			gdi_pset(dc, x + i, y + j);
		}
	}
	return;
}

/* ---------- 刷新 ---------- */

void gdi_flush(struct GDIDC *dc)
{
	if (dc->dx1 < dc->dx0 || dc->dy1 < dc->dy0) {
		return;
	}
	sheet_refresh(dc->sht, dc->dx0, dc->dy0, dc->dx1 + 1, dc->dy1 + 1);
	dc->dx0 = 0x7fffffff;
	dc->dy0 = 0x7fffffff;
	dc->dx1 = -1;
	dc->dy1 = -1;
	return;
}

void gdi_clear(struct GDIDC *dc)
{
	int old;

	old = dc->brush;
	gdi_fillrect(dc, dc->cx0 - dc->ox, dc->cy0 - dc->oy, dc->cx1 - dc->ox, dc->cy1 - dc->oy);
	dc->brush = old;
	return;
}

/* dwm.c : Desktop Window Manager —— 系统界面基础绘制的唯一实现者
 *
 * 这个程序（c:\system\dwm.exe）从内核手里接过整台机器的界面：
 *   1) GDI 栅格化：填充/线/矩形/圆角/圆/椭圆/多边形/渐变/文本（ASCII 8x16 + GBK 16x16）
 *   2) 图层合成：按 z 序把窗口表面叠到桌面壁上，处理透明色
 *   3) Aero 效果：窗口投影、标题栏毛玻璃、圆角、淡入动画
 *   4) Present：把合成好的脏矩形交给内核拷进显存
 *
 * 表面像素全在本进程的堆里（api_malloc），内核只持有线性地址做元数据与命中测试，
 * 因此内核不再需要任何绘图代码；图形原语通过命令环以 DWMCMD 投递过来。
 */
#include "apilib.h"
#include "haribote/dwm_proto.h"
#include "string.h"

#define HEAP_MIN	(4 * 1024 * 1024)
#define CMDBATCH	64
#define ROUND_R		7
#define GLASS_H		24
#define SHADOW_R		8
#define FADE_TICKS		16		/* 淡入时长（100Hz 节拍） */

static char *heap;
static int gtrace = 0;
static int HEAP_SIZE_ACT;
static struct DWMHDR *hdr;
static unsigned int *front;
static int scr_w, scr_h;

static unsigned int *dst;
static int dst_w, dst_h;
static int clx0, cly0, clx1, cly1;

static struct DWMCMD cmdbuf[CMDBATCH];
static int order[DWM_NSURF];
static int back_sid;

#define RGB6(r, g, b)	(0xFF000000 | ((r) * 0x330000) | ((g) * 0x3300) | ((b) * 0x33))

/* ---------- 基础 ---------- */

static void mem_zero(void *p, int n)
{
	char *q = (char *) p;
	int i;
	for (i = 0; i < n; i++) {
		q[i] = 0;
	}
	return;
}

static int clamp(int v, int lo, int hi)
{
	if (v < lo) { return lo; }
	if (v > hi) { return hi; }
	return v;
}

static void log(char *s)
{
	api_dwm_log(s);
	return;
}

static void set_dst(int sid)
{
	if (sid < 0 || sid >= DWM_NSURF || hdr->s_off[sid] < 0) {
		dst = 0;
		dst_w = 0;
		dst_h = 0;
		clx1 = -1;
		cly1 = -1;
		return;
	}
	dst = (unsigned int *) (heap + hdr->s_off[sid]);
	dst_w = hdr->s_w[sid];
	dst_h = hdr->s_h[sid];
	clx0 = 0;
	cly0 = 0;
	clx1 = dst_w - 1;
	cly1 = dst_h - 1;
	return;
}

static void set_clip(struct DWMCMD *c)
{
	int a;

	a = c->cx0;
	if (a > clx0) { clx0 = a; }
	a = c->cy0;
	if (a > cly0) { cly0 = a; }
	a = c->cx1;
	if (a < clx1) { clx1 = a; }
	a = c->cy1;
	if (a < cly1) { cly1 = a; }
	return;
}

/* ---------- 像素原语 ---------- */

static void px(int x, int y, unsigned int c)
{
	if (dst == 0 || x < clx0 || x > clx1 || y < cly0 || y > cly1) {
		return;
	}
	dst[y * dst_w + x] = c;
	return;
}

static void hline(int x0, int x1, int y, unsigned int c)
{
	int x;
	unsigned int *p;

	if (dst == 0 || y < cly0 || y > cly1) {
		return;
	}
	if (x0 < clx0) { x0 = clx0; }
	if (x1 > clx1) { x1 = clx1; }
	if (x0 > x1) {
		return;
	}
	p = dst + y * dst_w;
	for (x = x0; x <= x1; x++) {
		p[x] = c;
	}
	return;
}

static void vline(int y0, int y1, int x, unsigned int c)
{
	int y;

	if (dst == 0 || x < clx0 || x > clx1) {
		return;
	}
	if (y0 < cly0) { y0 = cly0; }
	if (y1 > cly1) { y1 = cly1; }
	for (y = y0; y <= y1; y++) {
		dst[y * dst_w + x] = c;
	}
	return;
}

static void fill(int x0, int y0, int x1, int y1, unsigned int c)
{
	int y;

	if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
	if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
	for (y = y0; y <= y1; y++) {
		hline(x0, x1, y, c);
	}
	return;
}

static void penblock(int x, int y, unsigned int c, int w)
{
	int h, i, j;

	h = w - 1;
	if (h <= 0) {
		px(x, y, c);
		return;
	}
	for (j = 0; j <= h; j++) {
		for (i = 0; i <= h; i++) {
			px(x - (h / 2) + i, y - (h / 2) + j, c);
		}
	}
	return;
}

static void line(int x0, int y0, int x1, int y1, unsigned int c, int w)
{
	int dx, dy, sx, sy, err, e2;

	dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
	dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
	sx = (x0 < x1) ? 1 : -1;
	sy = (y0 < y1) ? 1 : -1;
	err = dx - dy;
	for (;;) {
		penblock(x0, y0, c, w);
		if (x0 == x1 && y0 == y1) {
			break;
		}
		e2 = err * 2;
		if (e2 > -dy) { err -= dy; x0 += sx; }
		if (e2 < dx) { err += dx; y0 += sy; }
	}
	return;
}

static void arc4(int cx, int cy, int r, int q, unsigned int c)
{
	int x, y, d;

	x = 0;
	y = r;
	d = 3 - 2 * r;
	while (x <= y) {
		if (q == 1) {
			px(cx - y, cy - x, c); px(cx - x, cy - y, c);
		} else if (q == 2) {
			px(cx + y, cy - x, c); px(cx + x, cy - y, c);
		} else if (q == 3) {
			px(cx - y, cy + x, c); px(cx - x, cy + y, c);
		} else {
			px(cx + y, cy + x, c); px(cx + x, cy + y, c);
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

/* ---------- 字模 ---------- */

static unsigned char *glyph_ascii(int c)
{
	return (unsigned char *) (heap + DWM_HANKAKU_OFF + (c & 0xff) * 16);
}

/* 全量 GB18030 索引（#71）：索引区每项 4B = code(u16) + glyph(u16)，码点升序 */
static unsigned char *glyph_cn(unsigned char b1, unsigned char b2)
{
	unsigned char *idx;
	int n, lo, hi, mid;
	unsigned int code, mc, g;

	n = hdr->pad0;
	if (n <= 0) {
		return 0;
	}
	idx = heap + DWM_FONTIDX_OFF;
	code = ((unsigned int) b1 << 8) | b2;
	lo = 0;
	hi = n - 1;
	while (lo <= hi) {
		mid = (lo + hi) / 2;
		mc = (unsigned int) idx[mid * 4] | ((unsigned int) idx[mid * 4 + 1] << 8);
		if (mc == code) {
			g = (unsigned int) idx[mid * 4 + 2] | ((unsigned int) idx[mid * 4 + 3] << 8);
			return heap + DWM_FONTGLY_OFF + g * 32;
		}
		if (mc < code) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	return 0;
}

static void glyph8(int x, int y, unsigned int c, unsigned char *g)
{
	int i, k, bits;

	for (i = 0; i < 16; i++) {
		bits = g[i];
		for (k = 0; k < 8; k++) {
			if ((bits & (0x80 >> k)) != 0) {
				px(x + k, y + i, c);
			}
		}
	}
	return;
}

static void glyph16(int x, int y, unsigned int c, unsigned char *g)
{
	int i, k, bits;

	for (i = 0; i < 16; i++) {
		bits = g[i * 2];
		for (k = 0; k < 8; k++) {
			if ((bits & (0x80 >> k)) != 0) {
				px(x + k, y + i, c);
			}
		}
		bits = g[i * 2 + 1];
		for (k = 0; k < 8; k++) {
			if ((bits & (0x80 >> k)) != 0) {
				px(x + 8 + k, y + i, c);
			}
		}
	}
	return;
}

/* ---------- 混合 ---------- */

/* f=0 → a 原样；f=256 → b 全取 */
static unsigned int mix(unsigned int a, unsigned int b, int f)
{
	int r, g, bl;
	int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
	int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;

	r = ar + (br - ar) * f / 256;
	g = ag + (bg - ag) * f / 256;
	bl = ab + (bb - ab) * f / 256;
	return 0xFF000000 | (r << 16) | (g << 8) | bl;
}

static unsigned int darken(unsigned int c, int f)
{
	int r, g, b;

	r = ((c >> 16) & 255) * (256 - f) / 256;
	g = ((c >> 8) & 255) * (256 - f) / 256;
	b = (c & 255) * (256 - f) / 256;
	return 0xFF000000 | (r << 16) | (g << 8) | b;
}

static unsigned int surf_px(int sid, int x, int y)
{
	unsigned int *p;
	int w, h;

	if (sid < 0 || hdr->s_off[sid] < 0) {
		return 0xFF000000;
	}
	p = (unsigned int *) (heap + hdr->s_off[sid]);
	w = hdr->s_w[sid];
	h = hdr->s_h[sid];
	if (x < 0 || y < 0 || x >= w || y >= h) {
		return 0xFF000000;
	}
	return p[y * w + x];
}

/* 标题栏毛玻璃取样：对桌面底层做 3x3 稀疏模糊 */
static unsigned int blur_at(int x, int y)
{
	int i, j, n, r, g, b;
	unsigned int c;

	r = 0; g = 0; b = 0; n = 0;
	for (j = -1; j <= 1; j++) {
		for (i = -1; i <= 1; i++) {
			c = surf_px(back_sid, x + i * 4, y + j * 4);
			r += (c >> 16) & 255;
			g += (c >> 8) & 255;
			b += c & 255;
			n++;
		}
	}
	r /= n; g /= n; b /= n;
	/* 略微提亮偏冷，做出玻璃质感 */
	return 0xFF000000 | (clamp(r + 20, 0, 255) << 16) | (clamp(g + 24, 0, 255) << 8) | clamp(b + 34, 0, 255);
}

/* 圆角覆盖率：256=完全保留，0=完全透出下层 */
static int corner_cov(int sx, int sy, int w, int h)
{
	int dx, dy, cx, cy, d2, r;

	r = ROUND_R;
	dx = -1;
	if (sx < r && sy < r) {
		cx = r; cy = r; dx = sx - cx; dy = sy - cy;
	} else if (sx >= w - r && sy < r) {
		cx = w - r - 1; cy = r; dx = sx - cx; dy = sy - cy;
	} else if (sx < r && sy >= h - r) {
		cx = r; cy = h - r - 1; dx = sx - cx; dy = sy - cy;
	} else if (sx >= w - r && sy >= h - r) {
		cx = w - r - 1; cy = h - r - 1; dx = sx - cx; dy = sy - cy;
	}
	if (dx < 0) {
		return 256;
	}
	d2 = dx * dx + dy * dy;
	if (d2 <= (r - 2) * (r - 2)) {
		return 256;
	}
	if (d2 >= r * r) {
		return 0;
	}
	/* 边缘一像素做线性过渡 */
	d2 = (r * r - d2) * 256 / (r * r - (r - 2) * (r - 2));
	if (d2 > 256) { d2 = 256; }
	if (d2 < 0) { d2 = 0; }
	return d2;
}

static int shadow_at(int x, int y, int n)
{
	int i, sid, lx, ly, w, h, dx, dy, d, v, best;

	best = 0;
	for (i = 0; i < n; i++) {
		sid = order[i];
		if (hdr->l_win[sid] == 0 || hdr->l_z[sid] <= 0) {
			continue;
		}
		lx = hdr->l_x[sid];
		ly = hdr->l_y[sid];
		w = hdr->s_w[sid];
		h = hdr->s_h[sid];
		if (x < lx - SHADOW_R || x >= lx + w + SHADOW_R ||
				y < ly - SHADOW_R || y >= ly + h + SHADOW_R) {
			continue;
		}
		dx = 0;
		if (x < lx) { dx = lx - x; } else if (x >= lx + w) { dx = x - (lx + w) + 1; }
		dy = 0;
		if (y < ly) { dy = ly - y; } else if (y >= ly + h) { dy = y - (ly + h) + 1; }
		if (dx == 0 && dy == 0) {
			continue;
		}
		d = (dx > dy) ? dx : dy;
		v = 70 - d * 9;
		if (v > best) {
			best = v;
		}
	}
	return best;
}

/* ---------- 合成 ---------- */

static int build_order(void)
{
	int i, j, k, n;

	n = 0;
	for (i = 0; i < DWM_NSURF; i++) {
		if (hdr->s_off[i] >= 0 && hdr->l_z[i] >= 0) {
			order[n] = i;
			n++;
		}
	}
	for (i = 1; i < n; i++) {
		k = order[i];
		j = i - 1;
		while (j >= 0 && hdr->l_z[order[j]] > hdr->l_z[k]) {
			order[j + 1] = order[j];
			j--;
		}
		order[j + 1] = k;
	}
	for (i = n; i < DWM_NSURF; i++) {
		order[i] = -1;
	}
	back_sid = -1;
	for (i = 0; i < n; i++) {
		if (hdr->l_z[order[i]] == 0) {
			back_sid = order[i];
			break;
		}
	}
	return n;
}

static int anim_active(void)
{
	int i, a;

	for (i = 0; i < DWM_NSURF; i++) {
		if (hdr->s_off[i] < 0 || hdr->l_z[i] < 0 || hdr->l_anim[i] == 0) {
			continue;
		}
		a = (hdr->tick - hdr->l_anim[i]) * 256 / FADE_TICKS;
		if (a >= 256) {
			hdr->l_anim[i] = 0;
		} else {
			return 1;
		}
	}
	return 0;
}

static void compose(int rx0, int ry0, int rx1, int ry1)
{
	int n, i, k, x, y, sid, lx, ly, w, h, sx, sy, inv, cov, a, anim, d, eff;
	unsigned int *src, out, pix;
	int covered;
	int below;

	n = build_order();
	rx0 = clamp(rx0, 0, scr_w);
	if (ry0 < 0) { ry0 = 0; }
	if (ry1 > scr_h) { ry1 = scr_h; }
	if (rx1 > scr_w) { rx1 = scr_w; }
	eff = hdr->effect;

	for (y = ry0; y < ry1; y++) {
		/* 快速路径：若整行都被最顶层不透明表面完整覆盖，直接整行拷贝，
		 * 省掉逐像素叠层（拖动窗口/整屏重绘时快一个数量级） */
		if (n > 0) {
			sid = order[n - 1];
			lx = hdr->l_x[sid];
			ly = hdr->l_y[sid];
			w = hdr->s_w[sid];
			h = hdr->s_h[sid];
			sy = y - ly;
			if (rx0 >= lx && rx1 <= lx + w && sy >= 0 && sy < h && hdr->s_inv[sid] == -1) {
				int ok = 1;
				if (hdr->l_win[sid] != 0) {
					if ((eff & DWMF_ROUND) != 0 && (sy < ROUND_R || sy >= h - ROUND_R)) {
						ok = 0;
					}
					if ((eff & DWMF_GLASS) != 0 && sy < GLASS_H && w < scr_w) {
						ok = 0;
					}
					if ((eff & DWMF_FADE) != 0 && hdr->l_anim[sid] != 0) {
						ok = 0;
					}
				}
				if (ok != 0) {
					src = (unsigned int *) (heap + hdr->s_off[sid]) + sy * w + (rx0 - lx);
					memcpy(front + y * scr_w + rx0, src, (rx1 - rx0) * 4);
					continue;
				}
			}
		}
		for (x = rx0; x < rx1; x++) {
			out = 0xFF000000;
			covered = 0;
			below = 0;
			for (k = 0; k < n; k++) {
				sid = order[k];
				lx = hdr->l_x[sid];
				ly = hdr->l_y[sid];
				w = hdr->s_w[sid];
				h = hdr->s_h[sid];
				sx = x - lx;
				sy = y - ly;
				if (sx < 0 || sy < 0 || sx >= w || sy >= h) {
					continue;
				}
				src = (unsigned int *) (heap + hdr->s_off[sid]);
				pix = src[sy * w + sx];
				inv = hdr->s_inv[sid];
				if (inv != -1 && pix == (unsigned int) inv) {
					continue;
				}
				covered = 1;
				if (hdr->l_win[sid] != 0) {
					/* 全屏窗口没有可见标题栏，不做玻璃，避免整条顶边被压暗 */
					if (below != 0 && (eff & DWMF_GLASS) != 0 && sy < GLASS_H && w < scr_w) {
						/* 玻璃只混“本层下面已经合成出来的像素”，
						 * 底下什么都没有时保持原样，避免压出黑带 */
						pix = mix(pix, out, 88);
					}
					if ((eff & DWMF_ROUND) != 0) {
						cov = corner_cov(sx, sy, w, h);
						if (cov < 256) {
							out = mix(pix, out, cov);
							below = 1;
							continue;
						}
					}
					anim = hdr->l_anim[sid];
					if ((eff & DWMF_FADE) != 0 && anim != 0) {
						a = (hdr->tick - anim) * 256 / FADE_TICKS;
						if (a < 256) {
							out = mix(pix, out, a > 0 ? a : 0);
							below = 1;
							continue;
						}
					}
				}
				out = pix;
				below = 1;
			}
			if (covered == 0 && (eff & DWMF_SHADOW) != 0 && n > 0) {
				d = shadow_at(x, y, n);
				if (d > 0) {
					out = darken(out, d);
				}
			}
			front[y * scr_w + x] = out;
		}
	}
	return;
}

static void present_rect(int x0, int y0, int x1, int y1)
{
	if (x1 <= x0 || y1 <= y0) {
		return;
	}
	compose(x0, y0, x1, y1);
	api_dwm_present(heap + hdr->front_off, x0, y0, x1 - x0, y1 - y0);
	return;
}

/* ---------- 壁纸（原先在内核 desktop_draw 里的像素循环，搬到 DWM） ---------- */

static int bayer16[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

static void wallpaper(int style, int h1)
{
	int x, y, f, base, frac, lv, g, n, w, h;

	set_dst(0);		/* 约定：sid 0 = 桌面底层 */
	if (dst == 0) {
		return;
	}
	w = dst_w;
	h = dst_h;
	if (h1 > 0 && h1 < h) {
		h = h1;		/* 只铺到任务栏上方 */
	}
	if (style == 1) {
		fill(0, 0, w - 1, h - 1, RGB6(0, 0, 2));
		return;
	}
	if (style == 3) {
		fill(0, 0, w - 1, h - 1, 0xFF000000);
		n = 0;
		for (y = 2; y < h - 2; y += 3) {
			for (x = 2; x < w - 2; x += 3) {
				n = (n * 1103515245 + 12345) & 0x7fffffff;
				if ((n & 1023) < 3) {
					dst[y * dst_w + x] = 0xFFffffff;
				} else if ((n & 1023) < 8) {
					dst[y * dst_w + x] = 0xFF848484;
				}
			}
		}
		return;
	}
	for (y = 0; y < h; y++) {
		f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);
		base = f >> 8;
		frac = (f >> 4) & 15;
		for (x = 0; x < w; x++) {
			lv = base;
			if (bayer16[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {
				lv++;
			}
			if (style == 2) {
				dst[y * dst_w + x] = RGB6(0, lv + 1, 5 - lv);
			} else {
				g = (lv >= 3) ? 1 : 0;
				dst[y * dst_w + x] = RGB6(0, g, 5 - lv);
			}
		}
	}
	return;
}

/* ---------- 命令执行 ---------- */

static void text_run(int x, int y, unsigned int col, unsigned char *s, int n)
{
	int i;
	unsigned char *g;

	if (n > DWM_TEXTMAX) {
		n = DWM_TEXTMAX;
	}
	for (i = 0; i < n; i++) {
		if (s[i] >= 0x81 && i + 1 < n) {
			g = glyph_cn(s[i], s[i + 1]);
			if (g != 0) {
				glyph16(x, y, col, g);
			}
			x += 16;
			i++;
		} else {
			glyph8(x, y, col, glyph_ascii(s[i]));
			x += 8;
		}
	}
	return;
}

static void do_text(struct DWMCMD *c)
{
	int x, y, n;
	unsigned char *s;
	unsigned int col;

	set_dst(c->sid);
	set_clip(c);
	x = c->x0;
	y = c->y0;
	col = (unsigned int) c->c0;
	s = (unsigned char *) c->text;
	n = c->n;
	if (n > DWM_TEXTMAX) {
		n = DWM_TEXTMAX;
	}
	text_run(x, y, col, s, n);
	return;
}

/* ---------- 窗口外框（标题栏/按钮）由 dwm 统一绘制 ----------
 * 客户端只画客户区，标题栏的三个按钮位置与内核命中测试保持一致 */

static char ttl[DWM_NSURF][DWM_TEXTMAX];
static int ttl_len[DWM_NSURF];
static int act_sid = -1;

/* 当前“活动窗口”：z 最高的普通窗口（有标题栏） */
static int active_window(void)
{
	int i, best = -1, bz = -1;

	for (i = 0; i < DWM_NSURF; i++) {
		if (hdr->s_off[i] < 0 || hdr->l_win[i] == 0 || hdr->l_z[i] < 0) {
			continue;
		}
		if (hdr->l_z[i] > bz) {
			bz = hdr->l_z[i];
			best = i;
		}
	}
	return best;
}

static void chrome_button(int cx, int cy, int kind, unsigned int col)
{
	if (kind == 0) {			/* 最小化 */
		hline(cx - 4, cx + 4, cy, col);
		return;
	}
	if (kind == 1) {			/* 最大化 */
		hline(cx - 4, cx + 4, cy - 3, col);
		hline(cx - 4, cx + 4, cy + 3, col);
		vline(cy - 3, cy + 3, cx - 4, col);
		vline(cy - 3, cy + 3, cx + 4, col);
		return;
	}
	/* 关闭：× */
	line(cx - 3, cy - 3, cx + 3, cy + 3, col, 1);
	line(cx + 3, cy - 3, cx - 3, cy + 3, col, 1);
	return;
}

static void draw_chrome(struct DWMCMD *c)
{
	int w, h, yy, tt, r, g, b, act, len;
	unsigned int cc, tc, ic, icon;
	unsigned char *s;

	set_dst(c->sid);
	if (dst == 0) {
		return;
	}
	w = dst_w;
	h = dst_h;
	if (w < 80 || h < 40) {
		return;
	}
	clx0 = 0; cly0 = 0; clx1 = w - 1; cly1 = h - 1;
	act = c->n;
	s = (unsigned char *) c->text;
	len = c->x1;
	if (len < 0) { len = 0; }
	if (len > DWM_TEXTMAX) { len = DWM_TEXTMAX; }

	/* 标题栏渐变 */
	for (yy = 2; yy <= 21; yy++) {
		tt = (yy - 2) * 100 / 19;
		if (act != 0) {
			r = 128 - tt * 62 / 100;
			g = 178 - tt * 74 / 100;
			b = 238 - tt * 92 / 100;
		} else {
			r = 234 - tt * 46 / 100;
			g = 238 - tt * 44 / 100;
			b = 244 - tt * 42 / 100;
		}
		cc = 0xFF000000 | (r << 16) | (g << 8) | b;
		hline(2, w - 3, yy, cc);
	}
	/* 标题栏与客户区之间的分界线 */
	hline(2, w - 3, 22, (act != 0) ? 0xFF8FB6DC : 0xFFCED4DB);
	hline(2, w - 3, 21, (act != 0) ? 0xFF6E9CC6 : 0xFFB4BCC6);

	/* 左侧应用图标 */
	icon = (act != 0) ? 0xFF2E6DB4 : 0xFF97A4B2;
	fill(8, 5, 17, 16, icon);
	fill(9, 6, 16, 15, 0xFFFFFFFF);
	fill(10, 8, 15, 9, icon);
	fill(10, 11, 15, 12, icon);

	/* 标题文字 */
	tc = (act != 0) ? 0xFFFFFFFF : 0xFF3C4A58;
	text_run(24, 4, tc, s, len);

	/* 右上角三个按钮 */
	chrome_button(w - 46, 10, 0, tc);
	chrome_button(w - 31, 10, 1, tc);
	chrome_button(w - 16, 10, 2, tc);
	return;
}

/* 用保存的标题重画某个窗口的标题栏（激活状态由 z 序决定） */
static void redraw_chrome(int sid)
{
	struct DWMCMD c;
	int i;

	if (sid < 0 || sid >= DWM_NSURF) {
		return;
	}
	if (hdr->s_off[sid] < 0 || hdr->l_win[sid] == 0) {
		return;
	}
	memset((char *) &c, 0, sizeof(c));
	c.op = DWMC_TITLE;
	c.sid = sid;
	c.n = (sid == act_sid) ? 1 : 0;
	c.x1 = ttl_len[sid];
	for (i = 0; i < ttl_len[sid]; i++) {
		c.text[i] = ttl[sid][i];
	}
	draw_chrome(&c);
	return;
}

/* z 序变化后刷新前后两个窗口的标题栏配色 */
static void log_num(char *tag, int v)
{
	char s[32], t[12];
	int n = 0, i = 0, j;

	while (tag[n] != 0 && n < 20) {
		s[n] = tag[n];
		n++;
	}
	if (v < 0) {
		s[n++] = '-';
		v = -v;
	}
	if (v == 0) {
		t[i++] = '0';
	}
	while (v > 0) {
		t[i++] = (char) ('0' + v % 10);
		v /= 10;
	}
	for (j = i - 1; j >= 0; j--) {
		s[n++] = t[j];
	}
	s[n] = 0;
	log(s);
	return;
}

static void update_active(void)
{
	int a, old;

	a = active_window();
	if (a == act_sid) {
		return;
	}
	old = act_sid;
	act_sid = a;
	redraw_chrome(old);
	redraw_chrome(a);
	return;
}

static void exec(struct DWMCMD *c)
{
	int i, n, r;
	short *pt;
	unsigned int c0, c1;

	if (0) {
		char s[8];
		s[0] = 'e'; s[1] = 'x'; s[2] = '0' + c->op / 10;
		s[3] = '0' + c->op % 10; s[4] = 0;
		log(s);
		gtrace++;
	}
	switch (c->op) {
	case DWMC_TITLE:
		if (c->sid >= 0 && c->sid < DWM_NSURF) {
			int tl = c->x1;
			if (tl < 0) { tl = 0; }
			if (tl > DWM_TEXTMAX) { tl = DWM_TEXTMAX; }
			for (i = 0; i < tl; i++) {
				ttl[c->sid][i] = c->text[i];
			}
			ttl_len[c->sid] = tl;
		}
		update_active();
		redraw_chrome(c->sid);
		break;
	case DWMC_FILL:
		set_dst(c->sid);
		set_clip(c);
		fill(c->x0, c->y0, c->x1, c->y1, (unsigned int) c->c0);
		break;
	case DWMC_PIXEL:
		set_dst(c->sid);
		set_clip(c);
		if (c->n != 0 && dst != 0 && c->x0 >= clx0 && c->x0 <= clx1 &&
				c->y0 >= cly0 && c->y0 <= cly1) {
			dst[c->y0 * dst_w + c->x0] ^= (unsigned int) c->c0;
		} else {
			px(c->x0, c->y0, (unsigned int) c->c0);
		}
		break;
	case DWMC_HLINE:
		set_dst(c->sid);
		set_clip(c);
		hline(c->x0, c->x1, c->y0, (unsigned int) c->c0);
		break;
	case DWMC_LINE:
		set_dst(c->sid);
		set_clip(c);
		line(c->x0, c->y0, c->x1, c->y1, (unsigned int) c->c0, c->n);
		break;
	case DWMC_RECT:
		set_dst(c->sid);
		set_clip(c);
		c0 = (unsigned int) c->c0;
		n = (c->n < 1) ? 1 : c->n;
		for (i = 0; i < n; i++) {
			hline(c->x0 + i, c->x1 - i, c->y0 + i, c0);
			hline(c->x0 + i, c->x1 - i, c->y1 - i, c0);
			vline(c->y0 + i, c->y1 - i, c->x0 + i, c0);
			vline(c->y0 + i, c->y1 - i, c->x1 - i, c0);
		}
		break;
	case DWMC_ROUND:
		set_dst(c->sid);
		set_clip(c);
		c0 = (unsigned int) c->c0;
		r = (c->n < 1) ? 1 : c->n;
		n = (c->n < 1) ? 1 : c->n;
		hline(c->x0 + r, c->x1 - r, c->y0, c0);
		hline(c->x0 + r, c->x1 - r, c->y1, c0);
		vline(c->y0 + r, c->y1 - r, c->x0, c0);
		vline(c->y0 + r, c->y1 - r, c->x1, c0);
		arc4(c->x0 + r, c->y0 + r, r, 1, c0);
		arc4(c->x1 - r, c->y0 + r, r, 2, c0);
		arc4(c->x0 + r, c->y1 - r, r, 3, c0);
		arc4(c->x1 - r, c->y1 - r, r, 4, c0);
		(void) n;
		break;
	case DWMC_CIRCLE:
		set_dst(c->sid);
		set_clip(c);
		r = c->n;
		c0 = (unsigned int) c->c0;
		c1 = (unsigned int) c->c1;
		if (r < 1) {
			break;
		}
		if (c->x1 != 0) {
			int yy, xx;
			for (yy = -r; yy <= r; yy++) {
				xx = 0;
				while ((xx + 1) * (xx + 1) + yy * yy <= r * r) {
					xx++;
				}
				hline(c->x0 - xx, c->x0 + xx, c->y0 + yy, c1);
			}
		}
		{
			int xx, yy, d;
			xx = 0;
			yy = r;
			d = 3 - 2 * r;
			while (xx <= yy) {
				px(c->x0 + xx, c->y0 + yy, c0);
				px(c->x0 - xx, c->y0 + yy, c0);
				px(c->x0 + xx, c->y0 - yy, c0);
				px(c->x0 - xx, c->y0 - yy, c0);
				px(c->x0 + yy, c->y0 + xx, c0);
				px(c->x0 - yy, c->y0 + xx, c0);
				px(c->x0 + yy, c->y0 - xx, c0);
				px(c->x0 - yy, c->y0 - xx, c0);
				if (d < 0) {
					d += 4 * xx + 6;
				} else {
					d += 4 * (xx - yy) + 10;
					yy--;
				}
				xx++;
			}
		}
		break;
	case DWMC_ELLIPSE:
		set_dst(c->sid);
		set_clip(c);
		{
			int dy, lo, hi, mid, best, prev, rx, ry, old;
			rx = c->x1;
			ry = c->y1;
			c0 = (unsigned int) c->c0;
			c1 = (unsigned int) c->c1;
			if (rx < 1 || ry < 1) {
				break;
			}
			if (c->n != 0) {
				for (dy = -ry; dy <= ry; dy++) {
					lo = 0; hi = rx; best = -1;
					while (lo <= hi) {
						mid = (lo + hi) / 2;
						if ((mid * 1024 / rx) * (mid * 1024 / rx) + (dy * 1024 / ry) * (dy * 1024 / ry) <= 1048576) {
							best = mid; lo = mid + 1;
						} else {
							hi = mid - 1;
						}
					}
					if (best >= 0) {
						hline(c->x0 - best, c->x0 + best, c->y0 + dy, c1);
					}
				}
			}
			old = 0;
			prev = -1;
			for (dy = -ry; dy <= ry; dy++) {
				lo = 0; hi = rx; best = -1;
				while (lo <= hi) {
					mid = (lo + hi) / 2;
					if ((mid * 1024 / rx) * (mid * 1024 / rx) + (dy * 1024 / ry) * (dy * 1024 / ry) <= 1048576) {
						best = mid; lo = mid + 1;
					} else {
						hi = mid - 1;
					}
				}
				if (best >= 0) {
					if (prev >= 0) {
						hline(c->x0 - best, c->x0 - prev, c->y0 + dy, c0);
						hline(c->x0 + prev, c->x0 + best, c->y0 + dy, c0);
					} else {
						px(c->x0 - best, c->y0 + dy, c0);
						px(c->x0 + best, c->y0 + dy, c0);
					}
					prev = best;
				}
			}
			(void) old;
		}
		break;
	case DWMC_POLY:
		set_dst(c->sid);
		set_clip(c);
		{
			int *xs, cnt, yy, i0, j0, y0, y1, t;
			int ptsx[16], ptsy[16];
			int np;
			np = c->n;
			if (np < 2 || np > 16) {
				break;
			}
			pt = (short *) c->text;
			y0 = 0x7fffffff;
			y1 = -0x7fffffff;
			for (i0 = 0; i0 < np; i0++) {
				ptsx[i0] = pt[i0 * 2];
				ptsy[i0] = pt[i0 * 2 + 1];
				if (ptsy[i0] < y0) { y0 = ptsy[i0]; }
				if (ptsy[i0] > y1) { y1 = ptsy[i0]; }
			}
			c0 = (unsigned int) c->c0;
			c1 = (unsigned int) c->c1;
			if (c->x0 != 0) {
				int xs2[16];
				for (yy = y0; yy <= y1; yy++) {
					cnt = 0;
					for (i0 = 0; i0 < np; i0++) {
						j0 = i0 + 1;
						if (j0 >= np) { j0 = 0; }
						if ((ptsy[i0] <= yy && yy < ptsy[j0]) ||
								(ptsy[j0] <= yy && yy < ptsy[i0])) {
							if (cnt < 16) {
								xs2[cnt] = ptsx[i0] + (yy - ptsy[i0]) *
										(ptsx[j0] - ptsx[i0]) / (ptsy[j0] - ptsy[i0]);
								cnt++;
							}
						}
					}
					for (i0 = 0; i0 < cnt; i0++) {
						for (j0 = i0 + 1; j0 < cnt; j0++) {
							if (xs2[j0] < xs2[i0]) {
								t = xs2[i0]; xs2[i0] = xs2[j0]; xs2[j0] = t;
							}
						}
					}
					for (i0 = 0; i0 + 1 < cnt; i0 += 2) {
						hline(xs2[i0], xs2[i0 + 1], yy, c1);
					}
				}
			}
			for (i0 = 0; i0 < np; i0++) {
				j0 = i0 + 1;
				if (j0 >= np) { j0 = 0; }
				line(ptsx[i0], ptsy[i0], ptsx[j0], ptsy[j0], c0, 1);
			}
		}
		break;
	case DWMC_GRADV:
		set_dst(c->sid);
		set_clip(c);
		{
			int y, n2, r0, g0, b0, r1, g1, b1;
			int c_a = c->c0, c_b = c->c1;
			if (c->y1 < c->y0) {
				break;
			}
			r0 = (c_a >> 16) & 255; g0 = (c_a >> 8) & 255; b0 = c_a & 255;
			r1 = (c_b >> 16) & 255; g1 = (c_b >> 8) & 255; b1 = c_b & 255;
			n2 = c->y1 - c->y0;
			if (n2 < 1) { n2 = 1; }
			for (y = c->y0; y <= c->y1; y++) {
				hline(c->x0, c->x1, y,
					0xFF000000 | ((r0 + (r1 - r0) * (y - c->y0) / n2) << 16) |
					((g0 + (g1 - g0) * (y - c->y0) / n2) << 8) |
					(b0 + (b1 - b0) * (y - c->y0) / n2));
			}
		}
		break;
	case DWMC_TEXT:
		do_text(c);
		break;
	case DWMC_WALLPAPER:
		wallpaper(c->n, c->x0);
		break;
	case DWMC_PRESENT:
		update_active();
		present_rect(c->x0, c->y0, c->x1, c->y1);
		break;
	case DWMC_SETMODE:
		/* 分辨率变了：重新取尺寸与前缓冲地址（内核已换好） */
		scr_w = (int) hdr->scr_w;
		scr_h = (int) hdr->scr_h;
		front = (unsigned int *) (heap + hdr->front_off);
		break;
	default:
		break;
	}
	return;
}

/* ---------- 主循环 ---------- */

void HariMain(void)
{
	int n, k, i;
	int base;

	/* 数据段 offset 0 不是 .hrb 文件头，堆区间由内核按段大小算好回传：
	 * 传 (0,0) 表示“用内核算出来的预留 malloc 区”。 */
	base = api_dwm_attach(0, 0);
	if (base <= 0) {
		api_dwm_log("DWM: attach rejected\r\n");
		api_end();
	}
	heap = (char *) base;
	hdr = (struct DWMHDR *) heap;
	HEAP_SIZE_ACT = hdr->heap_size;
	scr_w = hdr->scr_w;
	scr_h = hdr->scr_h;
	front = (unsigned int *) (heap + hdr->front_off);
	api_dwm_log("DWM: compositor online\r\n");

	for (;;) {
		n = api_dwm_wait(anim_active() ? 30 : 0);
		if (n > 0) {
			while ((k = api_dwm_getcmd((char *) cmdbuf, sizeof(cmdbuf))) > 0) {
				for (i = 0; i < k / (int) sizeof(struct DWMCMD); i++) {
					exec(&cmdbuf[i]);
				}
			}
			api_dwm_done();
		}
		if (anim_active() != 0) {
			/* 淡入动画期间由 dwm 自己驱动重绘 */
			build_order();
			for (i = 0; i < DWM_NSURF; i++) {
				if (hdr->s_off[i] >= 0 && hdr->l_z[i] >= 0 && hdr->l_anim[i] != 0) {
					present_rect(hdr->l_x[i], hdr->l_y[i],
							hdr->l_x[i] + hdr->s_w[i], hdr->l_y[i] + hdr->s_h[i]);
				}
			}
		}
	}
}




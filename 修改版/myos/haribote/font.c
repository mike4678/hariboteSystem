/* font.c : 内核自绘字体渲染管线（v11）
 *
 * 两条通路，全部在内核里完成，不依赖任何外挂点阵字体文件：
 *
 *  1) 矢量笔画：数字 0-9 与字母 A-Z 用线段骨架描述（6x10 网格），
 *     可任意倍率放大且边缘绝对锐利 —— fnt_vec_char / font_vec_text
 *
 *  2) 位图采样：小写字母、标点、中文用内嵌字形（hankaku / cnf_data），
 *     经双线性采样 + Bayer 抖动生成"灰度边缘"，放大后不再是硬锯齿 ——
 *     fnt_aa_blit / font_text
 *
 * 中文数据来自内核内嵌表 cnfont.c（不再从磁盘读 HZK16 才能显示）。
 */
#include "bootpack.h"

/* ---------------- 矢量笔画表 ---------------- */
/* 网格：x 0..5，y 0..9；格式 {段数, x0,y0,x1,y1, ...} */
static unsigned char vg[36][30] = {
	{ 4, 1,0, 5,0,  5,0, 5,9,  5,9, 1,9,  1,9, 1,0 },	/* 0 */
	{ 2, 3,0, 3,9,  1,2, 3,0 },							/* 1 */
	{ 5, 1,0, 5,0,  5,0, 5,4,  5,4, 1,4,  1,4, 1,9,  1,9, 5,9 },	/* 2 */
	{ 4, 1,0, 5,0,  5,0, 5,9,  5,9, 1,9,  1,4, 5,4 },	/* 3 */
	{ 3, 1,0, 1,5,  1,5, 5,5,  5,0, 5,9 },				/* 4 */
	{ 5, 5,0, 1,0,  1,0, 1,4,  1,4, 5,4,  5,4, 5,9,  5,9, 1,9 },	/* 5 */
	{ 5, 5,0, 1,0,  1,0, 1,9,  1,9, 5,9,  5,9, 5,4,  5,4, 1,4 },	/* 6 */
	{ 2, 1,0, 5,0,  5,0, 2,9 },							/* 7 */
	{ 5, 1,0, 5,0,  5,0, 5,9,  5,9, 1,9,  1,9, 1,0,  1,4, 5,4 },	/* 8 */
	{ 5, 5,4, 1,4,  1,4, 1,0,  1,0, 5,0,  5,0, 5,9,  5,9, 1,9 },	/* 9 */
	{ 5, 1,9, 1,4,  1,4, 3,0,  3,0, 5,4,  5,4, 5,9,  1,6, 5,6 },	/* A */
	{ 7, 1,0, 1,9,  1,0, 4,1,  4,1, 5,3,  5,3, 4,4,  4,4, 1,5,  1,5, 4,6,  4,6, 5,8 },	/* B */
	{ 3, 5,0, 1,0,  1,0, 1,9,  1,9, 5,9 },				/* C */
	{ 6, 1,0, 1,9,  1,0, 4,0,  4,0, 5,2,  5,2, 5,7,  5,7, 4,9,  4,9, 1,9 },	/* D */
	{ 4, 5,0, 1,0,  1,0, 1,9,  1,9, 5,9,  1,5, 4,5 },	/* E */
	{ 3, 5,0, 1,0,  1,0, 1,9,  1,5, 4,5 },				/* F */
	{ 5, 5,0, 1,0,  1,0, 1,9,  1,9, 5,9,  5,9, 5,5,  5,5, 3,5 },	/* G */
	{ 3, 1,0, 1,9,  5,0, 5,9,  1,5, 5,5 },				/* H */
	{ 3, 2,0, 4,0,  3,0, 3,9,  2,9, 4,9 },				/* I */
	{ 3, 4,0, 4,7,  4,7, 2,9,  2,9, 1,8 },				/* J */
	{ 3, 1,0, 1,9,  5,0, 1,5,  1,5, 5,9 },				/* K */
	{ 2, 1,0, 1,9,  1,9, 5,9 },							/* L */
	{ 4, 1,9, 1,0,  1,0, 3,4,  3,4, 5,0,  5,0, 5,9 },	/* M */
	{ 3, 1,9, 1,0,  1,0, 5,9,  5,9, 5,0 },				/* N */
	{ 4, 1,0, 5,0,  5,0, 5,9,  5,9, 1,9,  1,9, 1,0 },	/* O */
	{ 4, 1,9, 1,0,  1,0, 5,0,  5,0, 5,5,  5,5, 1,5 },	/* P */
	{ 5, 1,0, 5,0,  5,0, 5,9,  5,9, 1,9,  1,9, 1,0,  3,6, 5,10 },	/* Q */
	{ 5, 1,9, 1,0,  1,0, 5,0,  5,0, 5,5,  5,5, 1,5,  1,5, 5,9 },	/* R */
	{ 5, 5,0, 1,0,  1,0, 1,4,  1,4, 5,5,  5,5, 5,9,  5,9, 1,9 },	/* S */
	{ 2, 1,0, 5,0,  3,0, 3,9 },							/* T */
	{ 3, 1,0, 1,9,  1,9, 5,9,  5,9, 5,0 },				/* U */
	{ 2, 1,0, 3,9,  3,9, 5,0 },							/* V */
	{ 4, 1,0, 2,9,  2,9, 3,4,  3,4, 4,9,  4,9, 5,0 },	/* W */
	{ 2, 1,0, 5,9,  5,0, 1,9 },							/* X */
	{ 3, 1,0, 3,5,  5,0, 3,5,  3,5, 3,9 },				/* Y */
	{ 3, 1,0, 5,0,  5,0, 1,9,  1,9, 5,9 }				/* Z */
};

static int vg_index(char ch)
{
	if (ch >= '0' && ch <= '9') {
		return ch - '0';
	}
	if (ch >= 'A' && ch <= 'Z') {
		return 10 + (ch - 'A');
	}
	return -1;
}

/* 期望：矢量字符宽度 = 6 * scale，行高 = 10 * scale */
int fnt_vec_w(int scale)
{
	if (scale < 1) {
		scale = 1;
	}
	return 6 * scale;
}

int fnt_vec_h(int scale)
{
	if (scale < 1) {
		scale = 1;
	}
	return 10 * scale;
}

/* 直接写像素（buf 为图层缓冲区） */
static void putpix_s(unsigned char *buf, int xsize, int x, int y, int col)
{
	if (x < 0 || x >= xsize || y < 0) {
		return;
	}
	((unsigned int *) buf)[x + y * xsize] = (unsigned int) col;
	return;
}

/* 画一条线段（Bresenham），坐标单位是网格，scale 放大 */
static void vline(unsigned char *buf, int xsize, int ox, int oy, int col, int x0, int y0, int x1, int y1, int scale, int w)
{
	int dx, dy, sx, sy, err, e2, i, k;

	x0 *= scale;
	y0 *= scale;
	x1 *= scale;
	y1 *= scale;
	dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
	dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
	sx = (x1 >= x0) ? 1 : -1;
	sy = (y1 >= y0) ? 1 : -1;
	err = dx - dy;
	for (i = 0; i < 5000; i++) {
		for (k = 0; k < w; k++) {
			putpix_s(buf, xsize, ox + x0, oy + y0 + k, col);
		}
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

/* 描边宽度（scale 越大越粗，但保持锐利） */
static int vpen(int scale)
{
	if (scale <= 2) {
		return 1;
	}
	return (scale + 1) / 2;
}

void fnt_vec_char(unsigned char *buf, int xsize, int x, int y, int col, char ch, int scale)
{
	int i = vg_index(ch);
	int w;
	if (i < 0) {
		return;
	}
	if (scale < 1) {
		scale = 1;
	}
	w = vpen(scale);
	for (i = 0; i < vg[vg_index(ch)][0]; i++) {
		vline(buf, xsize, x, y, col,
			vg[vg_index(ch)][1 + i * 4], vg[vg_index(ch)][2 + i * 4],
			vg[vg_index(ch)][3 + i * 4], vg[vg_index(ch)][4 + i * 4], scale, w);
	}
	return;
}

/* ---------------- 位图字形 + 抖动抗锯齿 ---------------- */
static unsigned char bayer4[16] = {
	0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
};

static int bmp_bit(unsigned char *bits, int gw, int gh, int stride, int x, int y)
{
	if (x < 0 || x >= gw || y < 0 || y >= gh) {
		return 0;
	}
	return (bits[y * stride + (x >> 3)] >> (7 - (x & 7))) & 1;
}

/* 把 gw x gh 的单色位图按 scale 放大绘制到 buf，边缘用 4 级抖动模拟灰度 */
void fnt_aa_blit(unsigned char *buf, int xsize, int ox, int oy, int col,
	unsigned char *bits, int gw, int gh, int scale)
{
	int stride = (gw + 7) / 8;
	int ox_p, oy_p, sx16, sy16, sx, sy, fx, fy;
	int b00, b10, b01, b11, cov;

	if (scale < 1) {
		scale = 1;
	}
	for (oy_p = 0; oy_p < gh * scale; oy_p++) {
		sy16 = ((oy_p * 2 + 1) * 8) / scale - 8;	/* 源坐标 ×16 */
		sy = sy16 >> 4;
		fy = sy16 & 15;
		if (fy < 0) {
			fy = 0;
		}
		for (ox_p = 0; ox_p < gw * scale; ox_p++) {
			sx16 = ((ox_p * 2 + 1) * 8) / scale - 8;
			sx = sx16 >> 4;
			fx = sx16 & 15;
			if (fx < 0) {
				fx = 0;
			}
			b00 = bmp_bit(bits, gw, gh, stride, sx, sy);
			b10 = bmp_bit(bits, gw, gh, stride, sx + 1, sy);
			b01 = bmp_bit(bits, gw, gh, stride, sx, sy + 1);
			b11 = bmp_bit(bits, gw, gh, stride, sx + 1, sy + 1);
			cov = ((b00 * (16 - fx) + b10 * fx) * (16 - fy) + (b01 * (16 - fx) + b11 * fx) * fy) >> 4;
			/* cov: 0..256 → 0..16 */
			cov = cov >> 4;
			if (cov <= 0) {
				continue;
			}
			if (scale == 1) {
				putpix_s(buf, xsize, ox + ox_p, oy + oy_p, col);
			} else if (bayer4[((oy_p & 3) << 2) + (ox_p & 3)] < cov) {
				putpix_s(buf, xsize, ox + ox_p, oy + oy_p, col);
			}
		}
	}
	return;
}

/* ---------------- 对外：大字串 ---------------- */
/* 只画矢量字符（数字/大写），其它字符留空；返回宽度 */
int font_vec_text(unsigned char *buf, int xsize, int x, int y, int col, char *s, int scale)
{
	int w = 0;
	for (; *s != 0; s++) {
		if (*s == ' ') {
			x += fnt_vec_w(scale);
			w += fnt_vec_w(scale);
			continue;
		}
		if (vg_index(*s) >= 0) {
			fnt_vec_char(buf, xsize, x, y, col, *s, scale);
			x += fnt_vec_w(scale);
			w += fnt_vec_w(scale);
		}
	}
	return w;
}

int font_vec_width(char *s, int scale)
{
	int w = 0;
	for (; *s != 0; s++) {
		if (vg_index(*s) >= 0 || *s == ' ') {
			w += fnt_vec_w(scale);
		}
	}
	return w;
}

/* 混排大字：ASCII 走 8x16 内嵌字形抖动放大，汉字走内嵌 cnf 表 */
int font_text(unsigned char *buf, int xsize, int x, int y, int col, char *s, int scale)
{
	extern char hankaku[4096];
	unsigned char *p = (unsigned char *) s;
	unsigned char *g;
	int w = 0;

	if (scale < 1) {
		scale = 1;
	}
	while (*p != 0) {
		if (cn_is_lead(p[0]) && p[1] != 0) {
			g = cn_glyph_at(p[0], p[1]);
			if (g != 0) {
				fnt_aa_blit(buf, xsize, x + w, y, col, g, 16, 16, scale);
			}
			w += 16 * scale;
			p += 2;
		} else {
			fnt_aa_blit(buf, xsize, x + w, y, col, (unsigned char *) hankaku + (*p) * 16, 8, 16, scale);
			w += 8 * scale;
			p++;
		}
	}
	return w;
}

int font_text_width(char *s, int scale)
{
	unsigned char *p = (unsigned char *) s;
	int w = 0;
	if (scale < 1) {
		scale = 1;
	}
	while (*p != 0) {
		if (cn_is_lead(p[0]) && p[1] != 0) {
			w += 16 * scale;
			p += 2;
		} else {
			w += 8 * scale;
			p++;
		}
	}
	return w;
}

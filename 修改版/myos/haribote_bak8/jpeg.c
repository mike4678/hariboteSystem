/* jpeg.c : baseline JPEG (SOF0) 解码器
 * 支持 4:4:4 / 4:2:2 / 4:2:0，整数 IDCT，输出 8bpp 调色板索引 */
#include "bootpack.h"

#define JP_MAXW		2048
#define JP_MAXH		2048

struct JHUF {
	int maxcode[18];
	int mincode[18];
	int valptr[18];
	unsigned char val[256];
};

struct JDEC {
	int w, h, nc;
	int sf[4][2];
	int qt[4];
	unsigned short qtb[4][64];
	struct JHUF dct[4];
	struct JHUF act[4];
	int pred[4];
	int td[4], ta[4];		/* 各分量的 DC/AC Huffman 表号（来自 SOS） */
	int ri;
	int hmax, vmax;
	int mcuw, mcuh;
	int pw, ph;
	int cw[4], ch[4];
	unsigned char *pl[4];
};

static unsigned char *jsrc;
static int jlen, jpos, jbit, jcnt;

/* cos((2x+1)*u*pi/16)*4096；u=0 行已折入 1/sqrt(2) */
static const int jcos[64] = {
	2896, 2896, 2896, 2896, 2896, 2896, 2896, 2896,
	4017, 3406, 2276,  799, -799, -2276, -3406, -4017,
	3784, 1567, -1567, -3784, -3784, -1567, 1567, 3784,
	3406, -799, -4017, -2276, 2276, 4017,  799, -3406,
	2896, -2896, -2896, 2896, 2896, -2896, -2896, 2896,
	2276, -4017,  799, 3406, -3406, -799, 4017, -2276,
	1567, -3784, 3784, -1567, -1567, 3784, -3784, 1567,
	 799, -2276, 3406, -4017, 4017, -3406, 2276, -799
};

static const int jbayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

static int jgetbit(void)
{
	int c;
	if (jcnt == 0) {
		c = 0;
		if (jpos < jlen) {
			c = jsrc[jpos++];
		}
		if (c == 0xff) {
			if (jpos < jlen && jsrc[jpos] == 0x00) {
				jpos++;
			} else {
				c = 0;
			}
		}
		jbit = c;
		jcnt = 8;
	}
	jcnt--;
	return (jbit >> jcnt) & 1;
}

static int jgetbits(int n)
{
	int v = 0;
	while (n-- > 0) {
		v = (v << 1) | jgetbit();
	}
	return v;
}

static int jextend(int v, int t)
{
	if (t == 0) {
		return 0;
	}
	if (v < (1 << (t - 1))) {
		return v - (1 << t) + 1;
	}
	return v;
}

static int jhdec(struct JHUF *h)
{
	int code = 0, l;
	for (l = 1; l <= 16; l++) {
		code = (code << 1) | jgetbit();
		if (h->maxcode[l] >= 0 && code <= h->maxcode[l]) {
			return h->val[h->valptr[l] + code - h->mincode[l]];
		}
	}
	return 0;
}

static void jhbuild(struct JHUF *h, unsigned char *bits, unsigned char *vals)
{
	int l, i, code = 0, k = 0;
	for (l = 0; l <= 17; l++) {
		h->maxcode[l] = -1;
		h->mincode[l] = 0;
		h->valptr[l] = 0;
	}
	for (l = 1; l <= 16; l++) {
		h->valptr[l] = k;
		h->mincode[l] = code;
		for (i = 0; i < bits[l - 1]; i++) {
			h->val[k] = vals[k];
			k++;
		}
		if (bits[l - 1] > 0) {
			h->maxcode[l] = code + bits[l - 1] - 1;
		}
		code = (code + bits[l - 1]) << 1;
	}
	h->maxcode[17] = 0x7fffffff;
	return;
}

static void jidct(short *blk, int *out8)
{
	int tmp[64], x, y, u, v;
	long s;

	for (y = 0; y < 8; y++) {
		for (x = 0; x < 8; x++) {
			s = 0;
			for (u = 0; u < 8; u++) {
				s += (long) blk[y * 8 + u] * jcos[u * 8 + x];
			}
			tmp[y * 8 + x] = (int) (s / 4096);
		}
	}
	for (x = 0; x < 8; x++) {
		for (y = 0; y < 8; y++) {
			s = 0;
			for (v = 0; v < 8; v++) {
				s += (long) tmp[v * 8 + x] * jcos[v * 8 + y];
			}
			s = s / 16384 + 128;
			if (s < 0) { s = 0; }
			if (s > 255) { s = 255; }
			out8[y * 8 + x] = (int) s;
		}
	}
	return;
}

static void jblock(struct JDEC *d, int comp, short *blk, int *out8)
{
	int t, diff, i, k, z, rs, s, r;
	unsigned short *q = d->qtb[d->qt[comp]];

	for (i = 0; i < 64; i++) {
		blk[i] = 0;
	}
	t = jhdec(&d->dct[d->td[comp]]);
	diff = 0;
	if (t > 0) {
		diff = jextend(jgetbits(t), t);
	}
	{
		static int jdbg_n = 0;
		if (jdbg_n < 4) {
			dbg_num("JPt", t);
			dbg_num("JPd", diff);
			jdbg_n++;
		}
	}
	d->pred[comp] += diff;
	blk[0] = (short) (d->pred[comp] * (int) q[0]);

	k = 1;
	while (k < 64) {
		rs = jhdec(&d->act[d->ta[comp]]);
		s = rs & 15;
		r = rs >> 4;
		if (s == 0) {
			if (r != 15) {
				break;
			}
			k += 16;
			continue;
		}
		k += r;
		if (k > 63) {
			break;
		}
		z = jextend(jgetbits(s), s);
		blk[k] = (short) (z * (int) q[k]);
		k++;
	}
	jidct(blk, out8);
	return;
}

/* 解析所有 marker 到 SOS，返回 SOS 数据起点；失败返回 -1 */
static int jparse(struct JDEC *d, int *psos)
{
	int i, n, len, seg;
	unsigned char *p;
	unsigned char bits[17], vals[256];

	for (i = 0; i < 4; i++) {
		d->sf[i][0] = 1;
		d->sf[i][1] = 1;
		d->qt[i] = 0;
		d->pred[i] = 0;
		d->td[i] = 0;
		d->ta[i] = 0;
	}
	jpos = 2;

	while (jpos + 4 < jlen) {
		if (jsrc[jpos] != 0xff) {
			jpos++;
			continue;
		}
		seg = jsrc[jpos + 1];
		jpos += 2;
		if (seg == 0xd8 || seg == 0xd9) {
			continue;
		}
		if (seg == 0xda) {
			*psos = jpos;
			return 0;
		}
		if (jpos + 2 > jlen) {
			break;
		}
		len = (jsrc[jpos] << 8) | jsrc[jpos + 1];

		if (seg == 0xdb) {		/* DQT */
			p = jsrc + jpos + 2;
			n = jpos + len;
			while (p < jsrc + n) {
				int pq = p[0] >> 4;
				int tq = p[0] & 15;
				p++;
				if (tq > 3) {
					break;
				}
				for (i = 0; i < 64; i++) {
					if (pq != 0) {
						d->qtb[tq][i] = (unsigned short) ((p[0] << 8) | p[1]);
						p += 2;
					} else {
						d->qtb[tq][i] = (unsigned short) p[0];
						p++;
					}
				}
			}
		} else if (seg == 0xc4) {	/* DHT */
			p = jsrc + jpos + 2;
			n = jpos + len;
			while (p + 17 <= jsrc + n) {
				int tc = p[0] >> 4;
				int th = p[0] & 15;
				int tot = 0;
				bits[0] = 0;
				for (i = 0; i < 16; i++) {
					bits[i] = p[1 + i];
					tot += bits[i];
				}
				p += 17;
				if (tot > 256) {
					break;
				}
				for (i = 0; i < tot; i++) {
					vals[i] = p[i];
				}
				p += tot;
				if (th < 4) {
					if (tc == 0) {
						jhbuild(&d->dct[th], bits, vals);
					} else {
						jhbuild(&d->act[th], bits, vals);
					}
				}
			}
		} else if (seg == 0xc0 || seg == 0xc1) {	/* SOF0/SOF1 */
			p = jsrc + jpos + 2;
			d->h = (p[1] << 8) | p[2];
			d->w = (p[3] << 8) | p[4];
			d->nc = p[5];
			if (d->nc < 1 || d->nc > 4) {
				return -1;
			}
			if (d->w <= 0 || d->h <= 0 || d->w > JP_MAXW || d->h > JP_MAXH) {
				return -1;
			}
			for (i = 0; i < d->nc; i++) {
				d->sf[i][0] = p[7 + i * 3] >> 4;
				d->sf[i][1] = p[7 + i * 3] & 15;
				d->qt[i] = p[8 + i * 3];
				if (d->sf[i][0] == 0) { d->sf[i][0] = 1; }
				if (d->sf[i][1] == 0) { d->sf[i][1] = 1; }
			}
		} else if (seg == 0xdd) {	/* DRI */
			d->ri = (jsrc[jpos + 2] << 8) | jsrc[jpos + 3];
		}
		jpos += len;
	}
	return -1;
}

/* 解码像素平面 */
static int jdecode(struct JDEC *d)
{
	short blk[64];
	int out8[64];
	int mx, my, ci, bx, by, xx, yy, px, py;
	int total, done;

	d->hmax = 1;
	d->vmax = 1;
	for (ci = 0; ci < d->nc; ci++) {
		if (d->sf[ci][0] > d->hmax) { d->hmax = d->sf[ci][0]; }
		if (d->sf[ci][1] > d->vmax) { d->vmax = d->sf[ci][1]; }
	}
	d->mcuw = (d->w + 8 * d->hmax - 1) / (8 * d->hmax);
	d->mcuh = (d->h + 8 * d->vmax - 1) / (8 * d->vmax);
	d->pw = d->mcuw * 8 * d->hmax;
	d->ph = d->mcuh * 8 * d->vmax;
	for (ci = 0; ci < d->nc; ci++) {
		d->cw[ci] = d->pw * d->sf[ci][0] / d->hmax;
		d->ch[ci] = d->ph * d->sf[ci][1] / d->vmax;
		d->pl[ci] = (unsigned char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR,
				(d->cw[ci] * d->ch[ci] + 4095) & ~4095);
		if (d->pl[ci] == 0) {
			return -1;
		}
		for (xx = 0; xx < d->cw[ci] * d->ch[ci]; xx++) {
			d->pl[ci][xx] = 128;
		}
	}

	total = 0;
	done = 0;
	for (my = 0; my < d->mcuh; my++) {
		for (mx = 0; mx < d->mcuw; mx++) {
			if (d->ri > 0 && total > 0 && (total % d->ri) == 0) {
				/* 跳过 RST marker */
				jcnt = 0;
				while (jpos + 1 < jlen) {
					if (jsrc[jpos] == 0xff && jsrc[jpos + 1] >= 0xd0 && jsrc[jpos + 1] <= 0xd7) {
						jpos += 2;
						break;
					}
					jpos++;
				}
				for (ci = 0; ci < 4; ci++) {
					d->pred[ci] = 0;
				}
			}
			for (ci = 0; ci < d->nc; ci++) {
				for (by = 0; by < d->sf[ci][1]; by++) {
					for (bx = 0; bx < d->sf[ci][0]; bx++) {
						px = (mx * d->sf[ci][0] + bx) * 8;
						py = (my * d->sf[ci][1] + by) * 8;
						jblock(d, ci, blk, out8);
						for (yy = 0; yy < 8; yy++) {
							for (xx = 0; xx < 8; xx++) {
								if (py + yy < d->ch[ci] && px + xx < d->cw[ci]) {
									d->pl[ci][(py + yy) * d->cw[ci] + px + xx] = (unsigned char) out8[yy * 8 + xx];
								}
							}
						}
					}
				}
			}
			total++;
			done = 1;
		}
	}
	return (done != 0) ? 0 : -1;
}

/* 平面 → 目标 8bpp，带缩放和 Bayer 抖动 */
static void jblit(struct JDEC *d, unsigned char *dst, int dststride,
		int ox, int oy, int dw, int dh)
{
	int x, y, sx, sy, cx, cy, Y, cb, cr, r, g, b, idx, dr;
	int s1 = d->sf[1][0], s2 = d->sf[1][1];
	int t1 = (d->nc > 2) ? d->sf[2][0] : 1;
	int t2 = (d->nc > 2) ? d->sf[2][1] : 1;

	for (y = 0; y < dh; y++) {
		sy = y * d->h / dh;
		if (sy >= d->h) { sy = d->h - 1; }
		for (x = 0; x < dw; x++) {
			sx = x * d->w / dw;
			if (sx >= d->w) { sx = d->w - 1; }
			Y = d->pl[0][sy * d->cw[0] + sx];
			if (d->nc >= 3) {
				cy = sy * s2 / d->vmax;
				cx = sx * s1 / d->hmax;
				if (cy >= d->ch[1]) { cy = d->ch[1] - 1; }
				if (cx >= d->cw[1]) { cx = d->cw[1] - 1; }
				cb = d->pl[1][cy * d->cw[1] + cx];
				cy = sy * t2 / d->vmax;
				cx = sx * t1 / d->hmax;
				if (cy >= d->ch[2]) { cy = d->ch[2] - 1; }
				if (cx >= d->cw[2]) { cx = d->cw[2] - 1; }
				cr = d->pl[2][cy * d->cw[2] + cx];
			} else {
				cb = 128;
				cr = 128;
			}
			dr = cr - 128;
			r = Y + (1402 * dr) / 1000;
			g = Y - (344 * (cb - 128) + 714 * dr) / 1000;
			b = Y + (1772 * (cb - 128)) / 1000;
			if (r < 0) { r = 0; }
			if (r > 255) { r = 255; }
			if (g < 0) { g = 0; }
			if (g > 255) { g = 255; }
			if (b < 0) { b = 0; }
			if (b > 255) { b = 255; }
			idx = 16 + (r * 5 + jbayer[((y & 3) << 2) + (x & 3)]) / 255
				+ ((g * 5 + jbayer[((y & 3) << 2) + (x & 3)]) / 255) * 6
				+ ((b * 5 + jbayer[((y & 3) << 2) + (x & 3)]) / 255) * 36;
			if (idx < 16) { idx = 16; }
			if (idx > 231) { idx = 231; }
			dst[(oy + y) * dststride + ox + x] = (unsigned char) idx;
		}
	}
	return;
}

void jfree(struct JDEC *d)
{
	int ci;
	for (ci = 0; ci < 4; ci++) {
		if (d->pl[ci] != 0) {
			memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) d->pl[ci],
					(d->cw[ci] * d->ch[ci] + 4095) & ~4095);
			d->pl[ci] = 0;
		}
	}
	return;
}

/* 对外接口：把 JPEG 绘制到 dst 的 (ox,oy) 起的 dw x dh 区域（按比例适配）
 * 返回 0 成功，-1 失败 */
int jpg_draw(unsigned char *src, int len, unsigned char *dst, int dststride,
		int ox, int oy, int maxw, int maxh, int *poutw, int *pouth)
{
	static struct JDEC d;
	int sos = 0, rc, i;
	int scale_w, scale_h;

	for (i = 0; i < 4; i++) {
		d.pl[i] = 0;
		d.cw[i] = 0;
		d.ch[i] = 0;
	}
	d.nc = 0;
	d.ri = 0;

	if (src == 0 || len < 128) {
		return -1;
	}
	if (src[0] != 0xff || src[1] != 0xd8) {
		return -1;
	}
	jsrc = src;
	jlen = len;
	jpos = 0;
	jcnt = 0;

	rc = jparse(&d, &sos);
	if (rc != 0) {
		return -1;
	}
	jpos = sos + 2;
	{
		int n = jsrc[sos + 2];		/* Ns：组件数（长度字段之后） */
		int p = sos + 3;
		int ss, se, a, t;
		if (n < 1 || n > 4) {
			return -1;
		}
		for (i = 0; i < n; i++) {
			t = jsrc[p + i * 2 + 1];
			d.td[i] = t >> 4;
			d.ta[i] = t & 15;
		}
		p += n * 2;
		ss = jsrc[p]; se = jsrc[p + 1]; a = jsrc[p + 2];
		(void) ss; (void) se; (void) a;
		jpos = p + 3;			/* 熵编码数据起点 */
		dbg_num("JPsos", sos);
		dbg_num("JPw", d.w);
		dbg_num("JPh", d.h);
		dbg_num("JPnc", d.nc);
		dbg_num("JPtd0", d.td[0]);
		dbg_num("JPta0", d.ta[0]);
		dbg_num("JPpos", jpos);
		dbg_num("JPb", jsrc[jpos]);
	}

	if (jdecode(&d) != 0) {
		jfree(&d);
		return -1;
	}

	/* 等比适配 */
	scale_w = maxw;
	scale_h = maxw * d.h / d.w;
	if (scale_h > maxh) {
		scale_h = maxh;
		scale_w = maxh * d.w / d.h;
	}
	if (scale_w < 1) { scale_w = 1; }
	if (scale_h < 1) { scale_h = 1; }

	ox += (maxw - scale_w) / 2;
	oy += (maxh - scale_h) / 2;
	jblit(&d, dst, dststride, ox, oy, scale_w, scale_h);
	if (poutw != 0) { *poutw = scale_w; }
	if (pouth != 0) { *pouth = scale_h; }
	jfree(&d);
	return 0;
}

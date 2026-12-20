/* bmp.c : BMP 解码（C 重写，替代原 NASM 专有语法的 bmp.nasm）
 *
 * 接口与原汇编一致（供 gview.c 调用）：
 *   int info_BMP(struct DLL_STRPICENV *env, int *info, int size, char *fp);
 *   int decode0_BMP(struct DLL_STRPICENV *env, int size, char *fp,
 *                   int b_type, char *buf, int skip);
 * 支持 1/4/8/24 bpp、无压缩（BI_RGB）BMP；调色板 BGRX 四字节。
 * b_type=4 时输出 struct RGB { b, g, r, t } 四字节/像素。
 * env 为 64KB 工作区预留，C 版本不使用；skip 保留参数。
 */

struct DLL_STRPICENV {
	int work[64 * 1024 / 4];
};

struct RGBB {
	unsigned char b, g, r, t;
};

struct BMPH {
	int width;
	int height;		/* 可能为负（top-down），解析后取绝对值另记方向 */
	int bpp;
	int offbits;
	int linebytes;
	int paln;
	int topdown;
	int hsize;
	int ok;
};

static unsigned int rd32(char *p)
{
	return (unsigned char) p[0] | ((unsigned int) (unsigned char) p[1] << 8) |
		((unsigned int) (unsigned char) p[2] << 16) |
		((unsigned int) (unsigned char) p[3] << 24);
}

static unsigned int rd16(char *p)
{
	return (unsigned char) p[0] | ((unsigned int) (unsigned char) p[1] << 8);
}

static void bmp_parse(struct BMPH *h, int size, char *fp)
{
	h->ok = 0;
	h->width = 0;
	h->height = 0;
	h->bpp = 0;
	h->linebytes = 0;
	h->paln = 0;
	h->topdown = 0;
	h->hsize = 0;

	if (size < 28 || fp == 0) {
		return;
	}
	if (fp[0] != 'B' || fp[1] != 'M') {
		return;
	}
	h->offbits = (int) rd32(fp + 10);
	h->hsize = (int) rd32(fp + 14);

	if (h->hsize == 12) {
		/* OS/2 BITMAPCOREHEADER */
		if (size < 26) {
			return;
		}
		h->width = (int) rd16(fp + 18);
		h->height = (int) rd16(fp + 20);
		h->bpp = (int) rd16(fp + 26);
	} else {
		if (h->hsize < 40 || size < 40) {
			return;
		}
		h->width = (int) rd32(fp + 18);
		h->height = (int) rd32(fp + 22);
		h->bpp = (int) rd16(fp + 28);
		if (rd32(fp + 30) != 0) {
			return;		/* 压缩类型不支持 */
		}
	}

	if (h->width <= 0 || h->height == 0) {
		return;
	}
	if (h->bpp != 1 && h->bpp != 4 && h->bpp != 8 && h->bpp != 24) {
		return;
	}

	h->topdown = (h->height < 0);
	if (h->topdown) {
		h->height = -h->height;
	}
	h->linebytes = ((h->width * h->bpp + 31) / 32) * 4;
	if (h->bpp == 8) {
		h->paln = 256;
	} else if (h->bpp == 4) {
		h->paln = 16;
	} else if (h->bpp == 1) {
		h->paln = 2;
	} else {
		h->paln = 0;
	}
	h->ok = 1;
	return;
}

int info_BMP(struct DLL_STRPICENV *env, int *info, int size, char *fp)
{
	struct BMPH h;

	bmp_parse(&h, size, fp);
	if (h.ok == 0) {
		return 0;			/* 不是 BMP */
	}
	info[0] = 1;
	info[1] = 0;
	info[2] = h.width;
	info[3] = h.height;
	return 1;
}

int decode0_BMP(struct DLL_STRPICENV *env, int size, char *fp, int b_type,
		char *buf, int skip)
{
	struct BMPH h;
	struct RGBB *out;
	char *img, *pal;
	int row, col, srcrow, srcbyte, pi;
	unsigned char b, g, r, byte;

	bmp_parse(&h, size, fp);
	if (h.ok == 0) {
		return 1;
	}
	out = (struct RGBB *) buf;
	img = fp + h.offbits;
	pal = fp + 14 + h.hsize;

	for (row = 0; row < h.height; row++) {
		srcrow = h.topdown ? row : h.height - 1 - row;
		srcbyte = srcrow * h.linebytes;
		for (col = 0; col < h.width; col++) {
			b = 0;
			g = 0;
			r = 0;
			if (h.bpp == 24) {
				b = (unsigned char) img[srcbyte + col * 3];
				g = (unsigned char) img[srcbyte + col * 3 + 1];
				r = (unsigned char) img[srcbyte + col * 3 + 2];
			} else if (h.bpp == 8) {
				pi = (unsigned char) img[srcbyte + col];
				b = (unsigned char) pal[pi * 4];
				g = (unsigned char) pal[pi * 4 + 1];
				r = (unsigned char) pal[pi * 4 + 2];
			} else if (h.bpp == 4) {
				byte = (unsigned char) img[srcbyte + col / 2];
				pi = (col & 1) ? (byte & 0x0F) : (byte >> 4);
				b = (unsigned char) pal[pi * 4];
				g = (unsigned char) pal[pi * 4 + 1];
				r = (unsigned char) pal[pi * 4 + 2];
			} else {		/* 1 bpp */
				byte = (unsigned char) img[srcbyte + col / 8];
				pi = (byte >> (7 - (col & 7))) & 1;
				b = (unsigned char) pal[pi * 4];
				g = (unsigned char) pal[pi * 4 + 1];
				r = (unsigned char) pal[pi * 4 + 2];
			}
			out[row * h.width + col].b = b;
			out[row * h.width + col].g = g;
			out[row * h.width + col].r = r;
			out[row * h.width + col].t = 0;
		}
	}
	return 0;
}

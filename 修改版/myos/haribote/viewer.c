/* viewer.c : 图片查看器（BMP 24/32 位 + JPEG），等比适配显示 */
#include "bootpack.h"

char *g_view_file = 0;

static unsigned int v_rd32(unsigned char *p)
{
	return (unsigned int) p[0] | ((unsigned int) p[1] << 8) |
		((unsigned int) p[2] << 16) | ((unsigned int) p[3] << 24);
}

static unsigned int v_rd16(unsigned char *p)
{
	return (unsigned int) p[0] | ((unsigned int) p[1] << 8);
}

static int v_quant(int r, int g, int b, int x, int y)
{
	int d = (x + y) & 1;		/* 简易棋盘抖动 */
	int idx = 16 + (r * 5 + d * 32) / 255
		+ ((g * 5 + d * 32) / 255) * 6
		+ ((b * 5 + d * 32) / 255) * 36;
	if (idx < 16) { idx = 16; }
	if (idx > 231) { idx = 231; }
	return idx;
}

/* BMP 24/32 位 → 8bpp，等比适配到 (ox,oy,maxw,maxh) */
int bmp_draw(unsigned char *p, int sz, unsigned char *dst, int stride,
		int ox, int oy, int maxw, int maxh, int *poutw, int *pouth)
{
	int bw, bh, off, bpp, stride_src, k;
	int dw, dh, x, y, sx, sy, i, j;
	unsigned char *row;

	if (p[0] != 'B' || p[1] != 'M') {
		return -1;
	}
	off = (int) v_rd32(p + 10);
	bw = (int) v_rd32(p + 18);
	bh = (int) v_rd32(p + 22);
	bpp = (int) v_rd16(p + 28);
	if (bpp != 24 && bpp != 32) {
		return -2;
	}
	if (bw <= 0 || bh == 0 || bw > 4096 || bh > 4096 || bh < -4096) {
		return -3;
	}
	k = (bh < 0) ? -1 : 1;
	if (bh < 0) { bh = -bh; }
	stride_src = ((bw * bpp / 8) + 3) & ~3;
	if (off + stride_src * bh > sz) {
		return -3;
	}

	dw = maxw;
	dh = maxw * bh / bw;
	if (dh > maxh) {
		dh = maxh;
		dw = maxh * bw / bh;
	}
	if (dw < 1) { dw = 1; }
	if (dh < 1) { dh = 1; }
	ox += (maxw - dw) / 2;
	oy += (maxh - dh) / 2;

	for (y = 0; y < dh; y++) {
		sy = y * bh / dh;
		if (k > 0) { sy = bh - 1 - sy; }
		row = p + off + sy * stride_src;
		for (x = 0; x < dw; x++) {
			int b, g, r;
			sx = x * bw / dw;
			i = sx * (bpp / 8);
			b = row[i];
			g = row[i + 1];
			r = row[i + 2];
			j = 0xFF000000 | (r << 16) | (g << 8) | b;
			if ((oy + y) < 4096 && (ox + x) < 4096) {
				((unsigned int *) dst)[(oy + y) * stride + ox + x] = (unsigned int) j;
			}
		}
	}
	if (poutw != 0) { *poutw = dw; }
	if (pouth != 0) { *pouth = dh; }
	return 0;
}

/* ---- 查看器窗口 ---- */
static void view_message(struct SHEET *sht, int x, int y, int *pmsg)
{
	(void) sht; (void) x; (void) y; (void) pmsg;
	return;
}

void img_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, sz = 0, dw = 0, dh = 0, rc = -1;
	unsigned char *p = 0;
	char line[96];
	int n;

	(void) dummy;
	(void) arg;
	task->cons = 0;

	boxfill8(sht->buf, sht->bxsize, COL8_3c3c3c, 0, 22, sht->bxsize - 1, sht->bysize - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, 4, 26, sht->bxsize - 5, sht->bysize - 26);

	if (g_view_file != 0 && g_view_file[0] != 0) {
		p = f32_readname(g_view_file, &sz);
		if (p == 0) {
			n = 0;
			line[n++] = 'n'; line[n++] = 'o'; line[n++] = ' ';
			line[n++] = 'f'; line[n++] = 'i'; line[n++] = 'l'; line[n++] = 'e';
			line[n] = 0;
			putfonts8_asc_sht(sht, 16, 40, COL8_ffffff, COL8_000000, line, n);
		} else if (sz > 2 && p[0] == 'B' && p[1] == 'M') {
			rc = bmp_draw(p, sz, sht->buf, sht->bxsize, 6, 28,
					sht->bxsize - 12, sht->bysize - 56, &dw, &dh);
		} else if (p[0] == 0xff && p[1] == 0xd8) {
			rc = jpg_draw(p, sz, sht->buf, sht->bxsize, 6, 28,
					sht->bxsize - 12, sht->bysize - 56, &dw, &dh);
		} else {
			rc = -9;
		}
	}

	/* 底部状态栏 */
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 4, sht->bysize - 24, sht->bxsize - 5, sht->bysize - 5);
	if (rc == 0) {
		n = 0;
		if (g_view_file != 0) {
			while (g_view_file[n] != 0 && n < 40) {
				line[n] = g_view_file[n];
				n++;
			}
		}
		line[n++] = ' ';
		line[n++] = '0' + (dw / 1000) % 10;
		line[n++] = '0' + (dw / 100) % 10;
		line[n++] = '0' + (dw / 10) % 10;
		line[n++] = '0' + dw % 10;
		line[n++] = 'x';
		line[n++] = '0' + (dh / 1000) % 10;
		line[n++] = '0' + (dh / 100) % 10;
		line[n++] = '0' + (dh / 10) % 10;
		line[n++] = '0' + dh % 10;
		line[n] = 0;
		putfonts8_asc_sht(sht, 10, sht->bysize - 20, COL8_000000, COL8_c6c6c6, line, n);
	} else {
		putfonts8_asc_sht(sht, 10, sht->bysize - 20, COL8_ff0000, COL8_c6c6c6,
				"unsupported or damaged image", 28);
	}
	sheet_refresh(sht, 0, 0, sht->bxsize, sht->bysize);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			io_sti();
			io_hlt();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();
		if (msg == MSG_CLOSE) {
			if (p != 0) {
				memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) p, (sz + 4095) & ~4095);
			}
			gui_close_self(sht);
			return;
		}
	}
	return;
}

void ui_open_image(char *name)
{
	struct TASK *task;
	struct SHEET *s;

	{
		static char vnbuf[40];
		int vi = 0;
		while (name[vi] != 0 && vi < 39) {
			vnbuf[vi] = name[vi];
			vi++;
		}
		vnbuf[vi] = 0;
		g_view_file = vnbuf;
	}
	s = gui_open((int) &img_task, "Image Viewer", 700, 540, 0, 0, &task);
	if (s != 0) {
		sheet_slide(s, 120, 60);
		sheet_updown(s, ((struct SHTCTL *) *((int *) 0x0fe4))->top);
		keywin_on(s);
	}
	return;
}

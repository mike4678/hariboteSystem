/* cn.c : 中文字库（HZK16 点阵）加载与中英混排绘制 */
#include "bootpack.h"
#include "cnfont.h"
#include "dwm_proto.h"

#define CN_FONT_SIZE	261696		/* 87 * 94 * 32 */

unsigned char *cn_font = 0;
int cn_font_size = 0;

/* 全量 GB18030 字库（#71，GBF1 格式）：索引区 + 字模区，运行时从磁盘加载 */
static unsigned char *full_font = 0;
static int full_n = 0;
static unsigned char *full_idx = 0;
static unsigned char *full_gly = 0;

/* 读小端 u16 */
static unsigned int rd_u16(unsigned char *p)
{
	return ((unsigned int) p[0]) | ((unsigned int) p[1] << 8);
}

/* 从 FAT32 根目录读取 HZK16.FNT（GB2312 16x16 点阵，兜底） */
void cn_init(void)
{
	int size = 0, fn;
	unsigned char *p;
	size = 0;
	p = f32_readname("HZK16.FNT", &size);
	if (p != 0 && size >= CN_FONT_SIZE) {
		cn_font = p;
		cn_font_size = size;
	}
	/* 全量 GB18030.FNT（GBF1）：头 16B，索引 n*4，字模 n*32 */
	fn = 0;
	p = f32_readname("GB18030.FNT", &fn);
	if (p != 0 && fn >= 20 && p[0] == 'G' && p[1] == 'B' && p[2] == 'F' && p[3] == '1') {
		full_n = (int) rd_u16(p + 6);
		if (full_n > 0 && full_n <= DWM_FONT_MAXN &&
		    fn >= 16 + full_n * 4 + full_n * 32) {
			full_font = p;
			full_idx = p + 16;
			full_gly = p + 16 + full_n * 4;
		}
	}
	return;
}

int cn_full_count(void)
{
	return full_n;
}

unsigned char *cn_full_data(void)
{
	return full_font;
}

int cn_ready(void)
{
	return (cn_font != 0) ? 1 : 0;
}

static unsigned char *cn_glyph(unsigned char b1, unsigned char b2)
{
	int idx, k, lo, hi, mid;
	unsigned int code, gidx;

	/* 优先全量 GB18030 索引（码点二分） */
	if (full_font != 0) {
		code = ((unsigned int) b1 << 8) | b2;
		lo = 0;
		hi = full_n - 1;
		while (lo <= hi) {
			mid = (lo + hi) / 2;
			if (rd_u16(full_idx + mid * 4) == code) {
				gidx = rd_u16(full_idx + mid * 4 + 2);
				return full_gly + gidx * 32;
			}
			if (rd_u16(full_idx + mid * 4) < code) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
	}
	if (b1 < 0xa1 || b1 > 0xf7 || b2 < 0xa1 || b2 > 0xfe) {
		return 0;
	}
	/* v11：优先用内核内嵌字形表（cnfont.c），不再依赖磁盘 HZK16 */
	k = cnf_find(((unsigned int) b1 << 8) | b2);
	if (k >= 0) {
		return cnf_data + k * 32;
	}
	if (cn_font == 0) {
		return 0;
	}
	idx = ((b1 - 0xa1) * 94 + (b2 - 0xa1)) * 32;
	if (idx + 32 > cn_font_size) {
		return 0;
	}
	return cn_font + idx;
}

/* 对外：取一个汉字的 16x16 位图（找不到返回 0） */
unsigned char *cn_glyph_at(unsigned char b1, unsigned char b2)
{
	return cn_glyph(b1, b2);
}

int cn_embedded(void)
{
	return CNF_N;
}

/* 判断是否 GBK 首字节（0x81..0xFE） */
int cn_is_lead(unsigned char c)
{
	return (c >= 0x81) ? 1 : 0;
}

/* 计算混排字符串的像素宽度 */
int cn_strwidth(char *s)
{
	unsigned char *p;
	int w;
	p = (unsigned char *) s;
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

/* 在 buf 上绘制中英混排字符串，返回绘制宽度 */
int putcn8_asc(unsigned char *buf, int xsize, int x, int y, int col, char *s)
{
	unsigned char *p;
	unsigned char *g;
	char t[2];
	int w, j, k, bits, o, sid, n;
	struct DWMCMD *cmd;

	/* DWM 模式：整串（GBK 混排）交给 dwm.exe 用自己的字库绘制 */
	sid = dwm_sid_of(buf);
	if (sid >= 0) {
		p = (unsigned char *) s;
		w = 0;
		while (*p != 0) {
			cmd = dwm_newcmd(DWMC_TEXT, sid);
			if (cmd == 0) {
				break;
			}
			n = 0;
			while (p[n] != 0 && n < DWM_TEXTMAX - 2) {
				if (cn_is_lead(p[n]) && p[n + 1] != 0) {
					if (n + 2 > DWM_TEXTMAX - 1) {
						break;
					}
					cmd->text[n] = p[n];
					cmd->text[n + 1] = p[n + 1];
					n += 2;
				} else {
					cmd->text[n] = p[n];
					n++;
				}
			}
			cmd->text[n] = 0;
			cmd->n = n;
			cmd->x0 = x + w;
			cmd->y0 = y;
			cmd->c0 = col;
			cmd->c1 = -1;
			j = 0;
			while (j < n) {
				if (cn_is_lead(p[j]) && j + 1 < n) {
					w += 16;
					j += 2;
				} else {
					w += 8;
					j++;
				}
			}
			dwm_commit(cmd);
			p += n;
			if (n == 0) {
				break;
			}
		}
		return w;
	}
	p = (unsigned char *) s;
	w = 0;
	while (*p != 0) {
		if (cn_is_lead(p[0]) && p[1] != 0) {
			g = cn_glyph(p[0], p[1]);
			if (g != 0) {
				o = (y * xsize) + x + w;
				for (j = 0; j < 16; j++) {
					bits = g[j * 2];
					for (k = 0; k < 8; k++) {
						if ((bits & (0x80 >> k)) != 0) {
							((unsigned int *) buf)[o + j * xsize + k] = (unsigned int) col;
						}
					}
					bits = g[j * 2 + 1];
					for (k = 0; k < 8; k++) {
						if ((bits & (0x80 >> k)) != 0) {
							((unsigned int *) buf)[o + j * xsize + 8 + k] = (unsigned int) col;
						}
					}
				}
				w += 16;
				p += 2;
				continue;
			}
		}
		t[0] = p[0];
		t[1] = 0;
		putfonts8_asc(buf, xsize, x + w, y, col, t);
		w += 8;
		p++;
	}
	return w;
}

/* 带背景填充与局部刷新的混排绘制（l 为保留参数，兼容原接口） */
void putcn8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l)
{
	int w;
	w = cn_strwidth(s);
	if (w <= 0) {
		w = 8;
	}
	boxfill8(sht->buf, sht->bxsize, b, x, y, x + w - 1, y + 15);
	putcn8_asc(sht->buf, sht->bxsize, x, y, c, s);
	sheet_refresh(sht, x, y, x + w, y + 16);
	return;
}

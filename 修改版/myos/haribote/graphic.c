/* �O���t�B�b�N�����֌W */

#include "bootpack.h"
#include "dwm_proto.h"

void init_palette(void)
{
	static unsigned char table_rgb[16 * 3] = {
		0x00, 0x00, 0x00,	/*  0:�� */
		0xff, 0x00, 0x00,	/*  1:���邢�� */
		0x00, 0xff, 0x00,	/*  2:���邢�� */
		0xff, 0xff, 0x00,	/*  3:���邢���F */
		0x00, 0x00, 0xff,	/*  4:���邢�� */
		0xff, 0x00, 0xff,	/*  5:���邢�� */
		0x00, 0xff, 0xff,	/*  6:���邢���F */
		0xff, 0xff, 0xff,	/*  7:�� */
		0xc6, 0xc6, 0xc6,	/*  8:���邢�D�F */
		0x84, 0x00, 0x00,	/*  9:�Â��� */
		0x00, 0x84, 0x00,	/* 10:�Â��� */
		0x84, 0x84, 0x00,	/* 11:�Â����F */
		0x00, 0x00, 0x84,	/* 12:�Â��� */
		0x84, 0x00, 0x84,	/* 13:�Â��� */
		0x00, 0x84, 0x84,	/* 14:�Â����F */
		0x84, 0x84, 0x84	/* 15:�Â��D�F */
	};
	unsigned char table2[216 * 3];
	int r, g, b;
	set_palette(0, 15, table_rgb);
	for (b = 0; b < 6; b++) {
		for (g = 0; g < 6; g++) {
			for (r = 0; r < 6; r++) {
				table2[(r + g * 6 + b * 36) * 3 + 0] = r * 51;
				table2[(r + g * 6 + b * 36) * 3 + 1] = g * 51;
				table2[(r + g * 6 + b * 36) * 3 + 2] = b * 51;
			}
		}
	}
	set_palette(16, 231, table2);
	return;
}

void set_palette(int start, int end, unsigned char *rgb)
{
	int i, eflags;
	eflags = io_load_eflags();	/* ���荞�݋��t���O�̒l���L�^���� */
	io_cli(); 					/* ���t���O��0�ɂ��Ċ��荞�݋֎~�ɂ��� */
	io_out8(0x03c8, start);
	for (i = start; i <= end; i++) {
		io_out8(0x03c9, rgb[0] / 4);
		io_out8(0x03c9, rgb[1] / 4);
		io_out8(0x03c9, rgb[2] / 4);
		rgb += 3;
	}
	io_store_eflags(eflags);	/* ���荞�݋��t���O�����ɖ߂� */
	return;
}

void boxfill8(unsigned char *vram, int xsize, int c, int x0, int y0, int x1, int y1)
{
	int x, y;
	int sid;
	struct DWMCMD *cmd;
	static int guard_n = 0;

	/* DWM 模式：矩形填充作为一条 GDI 命令交给 dwm.exe 栅格化 */
	sid = dwm_sid_of(vram);
	if (sid >= 0) {
		cmd = dwm_newcmd(DWMC_FILL, sid);
		if (cmd != 0) {
			cmd->x0 = x0; cmd->y0 = y0; cmd->x1 = x1; cmd->y1 = y1;
			cmd->c0 = c;
			dwm_commit(cmd);
			return;
		}
	}

	/* 越界自检：所有合法图层缓冲都在 1MB 以上；坐标不可能 >= 4096
	   一旦命中就拒绝绘制并打串口日志，避免刷坏 GDT / 任务栈 */
	if ((unsigned int) vram < 0x100000 || xsize <= 0 || xsize > 4096 ||
			x1 >= 4096 || y1 >= 4096 || x0 > x1 || y0 > y1) {
		if (guard_n < 24) {
			guard_n++;
			dbg_str("BOXFILL bad buf=");
			dbg_hex((unsigned int) vram);
			dbg_str(" xs=");
			dbg_dec(xsize);
			dbg_str(" box=");
			dbg_dec(x0); dbg_str(","); dbg_dec(y0);
			dbg_str("-"); dbg_dec(x1); dbg_str(","); dbg_dec(y1);
			dbg_str(" c="); dbg_dec(c);
			dbg_str("\r\n");
		}
		return;
	}
	for (y = y0; y <= y1; y++) {
		unsigned int *row = (unsigned int *) (vram + (y * xsize + x0) * 4);
		for (x = 0; x <= x1 - x0; x++)
			row[x] = (unsigned int) c;
	}
	return;
}

void init_screen8(char *vram, int x, int y)
{
	boxfill8(vram, x, COL8_008484,  0,     0,      x -  1, y - 29);
	boxfill8(vram, x, COL8_C6C6C6,  0,     y - 28, x -  1, y - 28);
	boxfill8(vram, x, COL8_FFFFFF,  0,     y - 27, x -  1, y - 27);
	boxfill8(vram, x, COL8_C6C6C6,  0,     y - 26, x -  1, y -  1);

	boxfill8(vram, x, COL8_FFFFFF,  3,     y - 24, 59,     y - 24);
	boxfill8(vram, x, COL8_FFFFFF,  2,     y - 24,  2,     y -  4);
	boxfill8(vram, x, COL8_848484,  3,     y -  4, 59,     y -  4);
	boxfill8(vram, x, COL8_848484, 59,     y - 23, 59,     y -  5);
	boxfill8(vram, x, COL8_000000,  2,     y -  3, 59,     y -  3);
	boxfill8(vram, x, COL8_000000, 60,     y - 24, 60,     y -  3);

	boxfill8(vram, x, COL8_848484, x - 47, y - 24, x -  4, y - 24);
	boxfill8(vram, x, COL8_848484, x - 47, y - 23, x - 47, y -  4);
	boxfill8(vram, x, COL8_FFFFFF, x - 47, y -  3, x -  4, y -  3);
	boxfill8(vram, x, COL8_FFFFFF, x -  3, y - 24, x -  3, y -  3);
	return;
}

void putfont8(char *vram, int xsize, int x, int y, int c, char *font)
{
	int i;
	unsigned int *p, cc;
	char d;
	cc = (unsigned int) c;
	for (i = 0; i < 16; i++) {
		p = (unsigned int *) (vram + ((y + i) * xsize + x) * 4);
		d = font[i];
		if ((d & 0x80) != 0) { p[0] = cc; }
		if ((d & 0x40) != 0) { p[1] = cc; }
		if ((d & 0x20) != 0) { p[2] = cc; }
		if ((d & 0x10) != 0) { p[3] = cc; }
		if ((d & 0x08) != 0) { p[4] = cc; }
		if ((d & 0x04) != 0) { p[5] = cc; }
		if ((d & 0x02) != 0) { p[6] = cc; }
		if ((d & 0x01) != 0) { p[7] = cc; }
	}
	return;
}

void putfonts8_asc(char *vram, int xsize, int x, int y, int c, unsigned char *s)
{
	extern char hankaku[4096];
	struct TASK *task = task_now();
	char *nihongo = (char *) *((int *) 0x0fe8), *font;
	int k, t, sid, n;
	struct DWMCMD *cmd;

	/* DWM 模式：整串文本作为 GDI 命令交给 dwm.exe（GBK 解码也在那边）
	 * 注意：不看 langmode，中英混排一律走命令，否则直接写表面会被
	 * 尚在队列里的填充命令按顺序倒挂覆盖（控制台文字会整片消失） */
	{
		sid = dwm_sid_of((unsigned char *) vram);
		if (sid >= 0) {
			while (*s != 0x00) {
				cmd = dwm_newcmd(DWMC_TEXT, sid);
				if (cmd == 0) {
					return;
				}
				cmd->x0 = x;
				cmd->y0 = y;
				cmd->c0 = c;
				cmd->c1 = -1;
				n = 0;
				while (s[n] != 0x00 && n < DWM_TEXTMAX - 1) {
					cmd->text[n] = s[n];
					n++;
				}
				cmd->text[n] = 0;
				cmd->n = n;
				dwm_commit(cmd);
				{	/* 按真实字宽推进：GBK 前导字节 16，半角 8 */
					int j = 0;
					while (j < n) {
						if (s[j] >= 0x81 && j + 1 < n) {
							x += 16;
							j += 2;
						} else {
							x += 8;
							j++;
						}
					}
				}
				s += n;
			}
			return;
		}
	}
	if (task->langmode == 0) {
		for (; *s != 0x00; s++) {
			putfont8(vram, xsize, x, y, c, hankaku + *s * 16);
			x += 8;
		}
	}
	if (task->langmode == 1) {
		for (; *s != 0x00; s++) {
			if (task->langbyte1 == 0) {
				if ((0x81 <= *s && *s <= 0x9f) || (0xe0 <= *s && *s <= 0xfc)) {
					task->langbyte1 = *s;
				} else {
					putfont8(vram, xsize, x, y, c, nihongo + *s * 16);
				}
			} else {
				if (0x81 <= task->langbyte1 && task->langbyte1 <= 0x9f) {
					k = (task->langbyte1 - 0x81) * 2;
				} else {
					k = (task->langbyte1 - 0xe0) * 2 + 62;
				}
				if (0x40 <= *s && *s <= 0x7e) {
					t = *s - 0x40;
				} else if (0x80 <= *s && *s <= 0x9e) {
					t = *s - 0x80 + 63;
				} else {
					t = *s - 0x9f;
					k++;
				}
				task->langbyte1 = 0;
				font = nihongo + 256 * 16 + (k * 94 + t) * 32;
				putfont8(vram, xsize, x - 8, y, c, font     );	/* ������ */
				putfont8(vram, xsize, x    , y, c, font + 16);	/* �E���� */
			}
			x += 8;
		}
	}
	if (task->langmode == 2) {
		for (; *s != 0x00; s++) {
			if (task->langbyte1 == 0) {
				if (0x81 <= *s && *s <= 0xfe) {
					task->langbyte1 = *s;
				} else {
					putfont8(vram, xsize, x, y, c, nihongo + *s * 16);
				}
			} else {
				k = task->langbyte1 - 0xa1;
				t = *s - 0xa1;
				task->langbyte1 = 0;
				font = nihongo + 256 * 16 + (k * 94 + t) * 32;
				putfont8(vram, xsize, x - 8, y, c, font     );	/* ������ */
				putfont8(vram, xsize, x    , y, c, font + 16);	/* �E���� */
			}
			x += 8;
		}
	}
	return;
}

void init_mouse_cursor8(char *mouse, int bc)
/* �}�E�X�J�[�\���������i16x16�j */
{
	static char cursor[16][16] = {
		"**************..",
		"*OOOOOOOOOOO*...",
		"*OOOOOOOOOO*....",
		"*OOOOOOOOO*.....",
		"*OOOOOOOO*......",
		"*OOOOOOO*.......",
		"*OOOOOOO*.......",
		"*OOOOOOOO*......",
		"*OOOO**OOO*.....",
		"*OOO*..*OOO*....",
		"*OO*....*OOO*...",
		"*O*......*OOO*..",
		"**........*OOO*.",
		"*..........*OOO*",
		"............*OO*",
		".............***"
	};
	int x, y;

	for (y = 0; y < 16; y++) {
		for (x = 0; x < 16; x++) {
			if (cursor[y][x] == '*') {
				((unsigned int *) mouse)[y * 16 + x] = COL8_000000;
			}
			if (cursor[y][x] == 'O') {
				((unsigned int *) mouse)[y * 16 + x] = COL8_FFFFFF;
			}
			if (cursor[y][x] == '.') {
				((unsigned int *) mouse)[y * 16 + x] = (unsigned int) bc;
			}
		}
	}
	return;
}

void putblock8_8(char *vram, int vxsize, int pxsize,
	int pysize, int px0, int py0, char *buf, int bxsize)
{
	int x, y;
	unsigned int *d, *s;
	for (y = 0; y < pysize; y++) {
		d = (unsigned int *) (vram + ((py0 + y) * vxsize + px0) * 4);
		s = (unsigned int *) (buf + (y * bxsize) * 4);
		for (x = 0; x < pxsize; x++) {
			d[x] = s[x];
		}
	}
	return;
}

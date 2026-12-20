#include "bootpack.h"
#include "string.h"

/* 关于窗口：独立文件，Windows 关于对话框样式
 *  #24 样式对齐 Windows 关于页
 *  #38 版权原文
 *  #39 授权许可：硬件唯一码（注册码）+ 许可码输入 + 注册状态
 *  注：联网校验 system.csource.com.cn 依赖 HTTPS/TLS（#31），当前为本地演示比对。
 */

#define AB_W	430
#define AB_H	262

/* 许可页状态 */
static int ab_page = 0;			/* 0=主页 1=许可页 */
static char ab_lic[16];
static int ab_liclen = 0;
static int ab_lic_ok = -1;		/* -1 未注册 0 校验失败 1 已注册 */

/* 注册码（硬件唯一识别码）：由主机名 + 内存容量派生，格式 8-4-4-4-12 */
static void ab_guid(char *out)
{
	char *h = reg_get("SYS.HOST");
	unsigned int a = 0x811c9dc5, b = 0x01000193, mem = memtotal_get();
	int i, n = 0;
	const char *hex = "0123456789abcdef";

	if (h != 0) {
		for (i = 0; h[i] != 0 && i < 23; i++) {
			a ^= (unsigned char) h[i];
			a *= b;
		}
	}
	for (i = 0; i < 4; i++) {
		a ^= (mem >> (i * 8)) & 0xff;
		a *= b;
	}
	for (i = 0; i < 8; i++) { out[n++] = hex[(a >> (i * 4)) & 0xf]; }
	out[n++] = '-';
	b ^= a;
	for (i = 0; i < 4; i++) { out[n++] = hex[(b >> (i * 4)) & 0xf]; }
	out[n++] = '-';
	for (i = 0; i < 4; i++) { out[n++] = hex[(a >> ((i + 4) * 4)) & 0xf]; }
	out[n++] = '-';
	for (i = 0; i < 4; i++) { out[n++] = hex[(b >> ((i + 4) * 4)) & 0xf]; }
	out[n++] = '-';
	for (i = 0; i < 12; i++) {
		unsigned int t = a ^ (b << (i & 3));
		out[n++] = hex[(t >> ((i & 7) * 4)) & 0xf];
	}
	out[n] = 0;
	return;
}

static void ab_put(struct SHEET *sht, int x, int y, int col, char *s)
{
	putcn8_asc_sht(sht, x, y, col, COL8_c6c6c6, s, -1);
	return;
}

static void ab_btn(struct SHEET *sht, int x, int y, int w, int h, char *s, int down)
{
	int W = sht->bxsize;
	if (down == 0) {
		boxfill8(sht->buf, W, COL8_ffffff, x, y, x + w - 1, y + h - 1);
		boxfill8(sht->buf, W, COL8_848484, x, y + h - 1, x + w - 1, y + h - 1);
		boxfill8(sht->buf, W, COL8_848484, x + w - 1, y, x + w - 1, y + h - 1);
		boxfill8(sht->buf, W, 0xFFE8E8E8, x + 1, y + 1, x + w - 2, y + h - 2);
	} else {
		boxfill8(sht->buf, W, COL8_848484, x, y, x + w - 1, y + h - 1);
		boxfill8(sht->buf, W, 0xFFE8E8E8, x + 1, y + 1, x + w - 2, y + h - 2);
	}
	putcn8_asc_sht(sht, x + (w - cn_strwidth(s)) / 2, y + (h - 16) / 2,
			COL8_000000, 0xFFE8E8E8, s, -1);
	return;
}

static void ab_draw_main(struct SHEET *sht)
{
	int W = sht->bxsize;
	char guid[40];

	boxfill8(sht->buf, W, COL8_c6c6c6, 0, 22, W - 1, sht->bysize - 1);
	boxfill8(sht->buf, W, COL8_ffffff, 3, 24, W - 4, 152);

	/* 左侧四色窗格标志 64x64 */
	boxfill8(sht->buf, W, COL8_ff0000, 18, 44, 45, 71);
	boxfill8(sht->buf, W, 0xFF008000, 49, 44, 76, 71);
	boxfill8(sht->buf, W, 0xFF0060D0, 18, 75, 45, 102);
	boxfill8(sht->buf, W, 0xFFFFD000, 49, 75, 76, 102);

	/* 右侧文字 */
	ab_put(sht, 92, 40, COL8_000000, "MyOS 2026");
	ab_put(sht, 92, 62, COL8_3c3c3c, "Alpha 1.34");
	ab_put(sht, 92, 86, COL8_3c3c3c, "FAT32 / NTFS / MBR+GPT / PE");
	ab_put(sht, 92, 108, COL8_3c3c3c, "32-bit protected mode kernel");
	ab_guid(guid);
	ab_put(sht, 92, 130, COL8_3c3c3c, guid);

	/* 分隔线 */
	boxfill8(sht->buf, W, COL8_848484, 3, 154, W - 4, 154);
	boxfill8(sht->buf, W, COL8_ffffff, 3, 155, W - 4, 155);

	/* 版权原文（#38）：长句拆两行，避免右侧溢出 */
	ab_put(sht, 12, 166, COL8_000000,
		"\xB4\xCB\xCF\xB5\xCD\xB3\xB0\xE6\xC8\xA8\xD3\xC9\xB6\xB9\xB0\xFC"
		"\xA1\xA2\x33\x30\xCC\xEC\xD7\xD4\xD6\xC6\xB2\xD9\xD7\xF7\xCF\xB5"
		"\xCD\xB3\xD7\xF7\xD5\xDF");
	ab_put(sht, 12, 186, COL8_3c3c3c, "Source \xB0\xE6\xC8\xA8\xCB\xF9\xD3\xD0");
	ab_put(sht, 12, 206, COL8_3c3c3c, "(c) 2026 MyOS Project.  All rights reserved.");

	/* 按钮：授权许可（左）/ 确定（右） */
	ab_btn(sht, 12, AB_H - 34, 116, 24,
		"\xCA\xDA\xC8\xA8\xD0\xED\xBF\xC9", 0);	/* 授权许可 */
	ab_btn(sht, W - 92, AB_H - 34, 78, 24,
		"\xC8\xB7\xB6\xA8", 0);			/* 确定 */
	sheet_refresh(sht, 3, 24, W - 3, AB_H - 3);
	return;
}

static void ab_draw_lic(struct SHEET *sht)
{
	int W = sht->bxsize, x;
	char guid[40];

	boxfill8(sht->buf, W, COL8_c6c6c6, 0, 22, W - 1, sht->bysize - 1);
	boxfill8(sht->buf, W, COL8_ffffff, 3, 24, W - 4, 200);

	ab_put(sht, 12, 34, COL8_000000, "\xCA\xDA\xC8\xA8\xD0\xED\xBF\xC9"); /* 授权许可 */

	/* 注册码（硬件唯一识别码） */
	ab_guid(guid);
	ab_put(sht, 12, 66, COL8_3c3c3c, "\xD7\xA2\xB2\xE1\xC2\xEB:"); /* 注册码: */
	ab_put(sht, 96, 66, COL8_000000, guid);

	/* 许可码输入框 */
	ab_put(sht, 12, 100, COL8_3c3c3c, "\xD0\xED\xBF\xC9\xC2\xEB:"); /* 许可码: */
	boxfill8(sht->buf, W, COL8_ffffff, 96, 96, 360, 118);
	boxfill8(sht->buf, W, COL8_848484, 96, 96, 360, 96);
	boxfill8(sht->buf, W, COL8_848484, 96, 118, 360, 118);
	boxfill8(sht->buf, W, COL8_848484, 96, 96, 96, 118);
	boxfill8(sht->buf, W, COL8_848484, 360, 96, 360, 118);
	for (x = 0; x < ab_liclen; x++) {
		putcn8_asc_sht(sht, 102 + x * 9, 102, COL8_000000, COL8_ffffff,
				&ab_lic[x], 1);
	}

	/* 状态行 */
	if (ab_lic_ok == 1) {
		ab_put(sht, 12, 140, 0xFF008000, "\xD2\xD1\xD7\xA2\xB2\xE1"); /* 已注册 */
	} else if (ab_lic_ok == 0) {
		ab_put(sht, 12, 140, COL8_ff0000, "\xD7\xA2\xB2\xE1\xCA\xA7\xB0\xDC"); /* 注册失败 */
	} else {
		ab_put(sht, 12, 140, COL8_3c3c3c,
			"\xCE\xB4\xD7\xA2\xB2\xE1");	/* 未注册 */
	}

	ab_btn(sht, W - 180, AB_H - 34, 78, 24,
		"\xC8\xB7\xB6\xA8", 0);			/* 确定 */
	ab_btn(sht, W - 92, AB_H - 34, 78, 24,
		"\xC8\xA1\xCF\xFB", 0);			/* 取消 */
	sheet_refresh(sht, 3, 24, W - 3, AB_H - 3);
	return;
}

static void ab_draw(struct SHEET *sht)
{
	if (ab_page == 0) {
		ab_draw_main(sht);
	} else {
		ab_draw_lic(sht);
	}
	return;
}

/* 本地演示许可码比对；联网校验见 #39/#31 */
static void ab_verify(void)
{
	char in[16];
	int i;
	for (i = 0; i < ab_liclen && i < 15; i++) {
		in[i] = ab_lic[i];
	}
	in[i] = 0;
	if (strcmp(in, "MYOS2026") == 0) {
		ab_lic_ok = 1;
		reg_set("LICENSE", "1");
	} else {
		ab_lic_ok = 0;
	}
	return;
}

void about_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	(void) dummy;
	(void) arg;
	task->cons = 0;

	ab_lic_ok = (reg_geti("LICENSE", 0) != 0) ? 1 : -1;
	ab_liclen = 0;
	ab_lic[0] = 0;
	ab_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == 0x2000) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (ab_page == 0) {
					/* 主页：授权许可 / 确定 */
					if (12 <= x && x <= 128 && AB_H - 34 <= y && y <= AB_H - 10) {
						ab_page = 1;
						ab_liclen = 0;
						ab_lic[0] = 0;
						ab_draw(sht);
					} else if (sht->bxsize - 92 <= x && y >= AB_H - 34) {
						gui_close_self(sht);
					}
				} else {
					/* 许可页：确定 / 取消 */
					if (sht->bxsize - 180 <= x && x <= sht->bxsize - 102 &&
							AB_H - 34 <= y && y <= AB_H - 10) {
						ab_verify();
						ab_draw(sht);
					} else if (sht->bxsize - 92 <= x && y >= AB_H - 34) {
						ab_page = 0;
						ab_draw(sht);
					}
				}
			} else if (msg == 0x3000) {
				window_set_title(sht, L_WIN_ABOUT);
				ab_draw(sht);
			} else if (msg == 0x2003) {
				ab_draw(sht);
			} else if (ab_page == 1 && 256 <= msg && msg <= 511) {
				int c = msg - 256;
				if (c == 0x0e) {				/* Backspace */
					if (ab_liclen > 0) {
						ab_liclen--;
						ab_lic[ab_liclen] = 0;
						ab_draw(sht);
					}
				} else if (c == 0x1c) {			/* 回车：校验 */
					ab_verify();
					ab_draw(sht);
				} else if (0x20 <= c && c <= 0x7e && ab_liclen < 15) {
					ab_lic[ab_liclen++] = (char) c;
					ab_lic[ab_liclen] = 0;
					ab_draw(sht);
				}
			} else if (msg == 4 || (256 <= msg && msg <= 511)) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_about(void)
{
	struct TASK *task;
	ab_page = 0;
	gui_open((int) &about_task, L_WIN_ABOUT, AB_W, AB_H, 0, 0, &task);
	return;
}

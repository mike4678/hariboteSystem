/* note.c : 记事本（外部 .hrb 程序）
 *
 * 功能：打开命令行指定的文本文件，查看 / 录入 / 退格 / 换行，方向键移动光标。
 * 键值（经内核投递到 task fifo）：
 *   0x08 退格；0x0d 回车；0x20..0x7e 可打印字符；
 *   0x1048 上、0x1050 下、0x104b 左、0x104d 右。
 */
#include "apilib.h"

#define COLS 56
#define ROWS 22
#define BUFSZ 4096

static unsigned char winbuf[COLS * 8 * ROWS * 4];
static char text[BUFSZ];
static int len = 0, cur = 0;
static char fname[32];

static void bcopy(char *d, char *s, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		d[i] = s[i];
	}
}

static void cur_pos(int idx, int *row, int *col)
{
	int r = 0, c = 0, i;
	for (i = 0; i < idx; i++) {
		if (text[i] == 0x0a) {
			r++;
			c = 0;
		} else {
			c++;
		}
	}
	*row = r;
	*col = c;
}

static void draw(int win)
{
	int row = 0, start = 0, i, r, c, n;
	char s[COLS + 1];

	api_boxfilwin(win, 6, 27, COLS * 8 + 9, ROWS * 16 + 30, 7);
	for (i = 0; i <= len; i++) {
		if (text[i] == 0x0a || i == len) {
			n = i - start;
			if (n > COLS) {
				n = COLS;
			}
			if (row < ROWS) {
				bcopy(s, text + start, n);
				s[n] = 0;
				api_putstrwin(win + 1, 8, row * 16 + 29, 0, n, s);
			}
			row++;
			start = i + 1;
		}
	}
	cur_pos(cur, &r, &c);
	if (r < ROWS) {
		api_boxfilwin(win, 8 + c * 8, r * 16 + 29, 8 + c * 8 + 8, r * 16 + 45, 0);
		if (c < COLS && cur < len) {
			api_putstrwin(win + 1, 8 + c * 8, r * 16 + 29, 15, 1, &text[cur]);
		}
	}
	api_refreshwin(win, 6, 27, COLS * 8 + 10, ROWS * 16 + 31);
}

static void ins(char ch)
{
	int i;
	if (len >= BUFSZ - 1) {
		return;
	}
	for (i = len; i > cur; i--) {
		text[i] = text[i - 1];
	}
	text[cur] = ch;
	len++;
	cur++;
}

static void del(void)
{
	int i;
	if (cur <= 0) {
		return;
	}
	for (i = cur; i < len; i++) {
		text[i - 1] = text[i];
	}
	len--;
	cur--;
}

static void move_up(void)
{
	int r, c, i;
	if (cur <= 0) {
		return;
	}
	cur_pos(cur, &r, &c);
	if (r == 0) {
		return;
	}
	/* 跳到上一行首列附近：从 cur 往前找上一个换行 */
	for (i = cur - 1; i >= 0; i--) {
		if (text[i] == 0x0a) {
			break;
		}
	}
	cur = i + 1;
	/* 尽量对齐原列 */
	for (i = 0; i < c && cur + i < len && text[cur + i] != 0x0a; i++) {
	}
	cur += i;
}

static void move_down(void)
{
	int r, c, i;
	if (cur >= len) {
		return;
	}
	cur_pos(cur, &r, &c);
	for (i = cur; i < len; i++) {
		if (text[i] == 0x0a) {
			break;
		}
	}
	if (i >= len) {
		return;
	}
	cur = i + 1;
	for (i = 0; i < c && cur + i < len && text[cur + i] != 0x0a; i++) {
	}
	cur += i;
}

void HariMain(void)
{
	int win, f, sz;
	char cmd[32], *p;

	api_cmdline(cmd, 32);
	for (p = cmd; *p > ' '; p++) {
	}
	if (*p != 0) {
		int i;
		for (i = 0; p[i] != 0 && i < 31; i++) {
			fname[i] = p[i];
		}
		fname[i] = 0;
	}

	if (fname[0] != 0) {
		f = api_fopen(fname);
		if (f != 0) {
			sz = api_fsize(f, 0);
			if (sz > BUFSZ - 1) {
				sz = BUFSZ - 1;
			}
			api_fread(text, sz, f);
			api_fclose(f);
			len = sz;
			text[len] = 0;
			cur = len;
		}
	}

	win = api_openwin(winbuf, COLS * 8 + 16, ROWS * 16 + 37, -1, "记事本");
	draw(win);

	for (;;) {
		int k = api_getkey(1);
		if (k == 0x08) {
			del();
		} else if (k == 0x0d) {
			ins(0x0a);
		} else if (k >= 0x20 && k <= 0x7e) {
			ins((char) k);
		} else if (k == 0x104b) {
			if (cur > 0) {
				cur--;
			}
		} else if (k == 0x104d) {
			if (cur < len) {
				cur++;
			}
		} else if (k == 0x1048) {
			move_up();
		} else if (k == 0x1050) {
			move_down();
		} else {
			continue;
		}
		draw(win);
	}
}

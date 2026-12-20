/* note.c : 记事本（外部 .exe 程序）
 *
 * 功能：打开命令行指定的文本文件，查看 / 录入 / 退格 / 换行，方向键移动光标；
 * 顶部"保存"按钮点击写回文件（无文件名时存为 NOTE.TXT）。
 * 消息码（经内核投递到 task fifo，api_getmsg 原样返回）：
 *   256+0x08 退格；256+0x0d 回车；256+0x20..0x7e 可打印字符；
 *   0x1048 上、0x1050 下、0x104b 左、0x104d 右；0x2000 鼠标点击（后跟坐标）。
 */
#include "apilib.h"

#define COLS 56
#define ROWS 21
#define BUFSZ 4096

/* 顶部保存按钮（窗口内坐标） */
#define BTN_X0 8
#define BTN_Y0 24
#define BTN_X1 60
#define BTN_Y1 40

static unsigned char winbuf[COLS * 8 * ROWS * 4];
static char text[BUFSZ];
static int len = 0, cur = 0;
static char fname[32];
static int save_state = 0;	/* 0=无提示 1=已保存 -1=保存失败 */

/* 关闭窗口消息：内核点 X 时投递（>=256，可被 api_getmsg 取回） */
#define MSG_CLOSE	0x2003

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

	/* 保存按钮 */
	api_boxfilwin(win, BTN_X0, BTN_Y0, BTN_X1, BTN_Y1, 8);
	api_putstrwin(win + 1, BTN_X0 + 5, BTN_Y0 + 4, 15, 6, "保存");

	/* 编辑区（按钮带下方） */
	api_boxfilwin(win, 6, BTN_Y1 + 3, COLS * 8 + 9, ROWS * 16 + BTN_Y1 + 6, 7);
	for (i = 0; i <= len; i++) {
		if (text[i] == 0x0a || i == len) {
			n = i - start;
			if (n > COLS) {
				n = COLS;
			}
			if (row < ROWS) {
				bcopy(s, text + start, n);
				s[n] = 0;
				api_putstrwin(win + 1, 8, row * 16 + BTN_Y1 + 5, 0, n, s);
			}
			row++;
			start = i + 1;
		}
	}
	cur_pos(cur, &r, &c);
	if (r < ROWS) {
		api_boxfilwin(win, 8 + c * 8, r * 16 + BTN_Y1 + 5, 8 + c * 8 + 8, r * 16 + BTN_Y1 + 21, 0);
		if (c < COLS && cur < len) {
			api_putstrwin(win + 1, 8 + c * 8, r * 16 + BTN_Y1 + 5, 15, 1, &text[cur]);
		}
	}
	/* 保存状态提示条（成功绿 / 失败红） */
	if (save_state != 0) {
		int sy = ROWS * 16 + BTN_Y1 + 8;
		int col = (save_state == 1) ? 2 : 4;
		char *msg = (save_state == 1) ? "\xD2\xD1\xB1\xA3\xB4\xE6" : "\xB1\xA3\xB4\xE6\xCA\xA7\xB0\xDC";
		api_boxfilwin(win, 6, sy, COLS * 8 + 9, sy + 16, 7);
		api_putstrwin(win + 1, 10, sy + 3, col, 12, msg);
	}
	api_refreshwin(win, 6, BTN_Y1 + 3, COLS * 8 + 10, ROWS * 16 + BTN_Y1 + 7);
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
	for (i = cur - 1; i >= 0; i--) {
		if (text[i] == 0x0a) {
			break;
		}
	}
	cur = i + 1;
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

static int save(void)
{
	int r;
	if (fname[0] == 0) {
		bcopy(fname, "NOTE.TXT", 8);
		fname[8] = 0;
	}
	r = api_fwrite(fname, text, len);
	save_state = (r == 0) ? 1 : -1;
	return r;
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

	win = api_openwin(winbuf, COLS * 8 + 16, ROWS * 16 + 55, -1, "记事本");
	draw(win);

	for (;;) {
		int m = api_getmsg();
		if (m == MSG_CLOSE) {
			/* 关闭窗口：先写回再退出 */
			save();
			api_end();
		} else if (m == 0x2000) {
			int x = api_mouse_x(), y = api_mouse_y();
			if (x >= BTN_X0 && x <= BTN_X1 && y >= BTN_Y0 && y <= BTN_Y1) {
				save();
			}
		} else if (m == 256 + 8) {
			save_state = 0;
			del();
		} else if (m == 256 + 13) {
			save_state = 0;
			ins(0x0a);
		} else if (m >= 256 + 0x20 && m <= 256 + 0x7e) {
			save_state = 0;
			ins((char) (m - 256));
		} else if (m == 0x104b) {
			if (cur > 0) {
				cur--;
			}
		} else if (m == 0x104d) {
			if (cur < len) {
				cur++;
			}
		} else if (m == 0x1048) {
			move_up();
		} else if (m == 0x1050) {
			move_down();
		} else {
			continue;
		}
		draw(win);
	}
}

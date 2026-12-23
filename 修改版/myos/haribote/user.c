/* user.c : 多用户 —— 用户表、登录、注销、切换用户、创建用户、头像
 *
 * 用户数据保存在 FAT32 根目录的 USERS.DAT（每行一条，竖线分隔）：
 *   name|full|avatar|admin|haspass|hash|logged
 *
 * 内置两个账户：Administrator（管理员，无密码）、Guest（标准用户，默认禁用登录）
 */
#include "bootpack.h"

#define USER_MAX	8
#define UDAT		"USERS.DAT"

struct UREC {
	int used;
	char name[16];
	char full[24];
	int avatar;
	int admin;
	int haspass;
	unsigned int hash;
	int disabled;
};

struct UREC g_user[USER_MAX];
int g_user_n = 0;
int g_cur_user = -1;
int g_need_setup = 0;		/* 首次运行、还没有非内置用户时为 1 */

static struct SHEET *logon_sht = 0;
int g_logon_msg = -1;		/* 调试：登录窗口最后收到的消息 */
extern int g_dbg_focusw;
extern int g_dbg_top;
extern int g_demo;

/* ---------------- 小工具 ---------------- */

static int us_len(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static void us_cpy(char *d, char *s, int max)
{
	int i = 0;
	while (s[i] != 0 && i < max - 1) {
		d[i] = s[i];
		i++;
	}
	d[i] = 0;
	return;
}

static int us_eq(char *a, char *b)
{
	int i = 0;
	while (a[i] != 0 && b[i] != 0) {
		if (a[i] != b[i]) {
			return 0;
		}
		i++;
	}
	return a[i] == b[i];
}

static unsigned int us_hash(char *s)
{
	unsigned int h = 5381;
	int i = 0;
	while (s[i] != 0) {
		h = h * 33 + (unsigned char) s[i];
		i++;
	}
	return h;
}

static char *us_itoa(char *b, int v)
{
	char t[12];
	int n = 0, i = 0;
	if (v == 0) {
		b[0] = '0';
		b[1] = 0;
		return b;
	}
	if (v < 0) {
		b[n++] = '-';
		v = -v;
	}
	while (v > 0) {
		t[i++] = '0' + (v % 10);
		v = v / 10;
	}
	while (i > 0) {
		b[n++] = t[--i];
	}
	b[n] = 0;
	return b;
}

/* 中英混排文字：有小写字母/汉字都能画 */
void utxt(struct SHEET *sht, int x, int y, int c, int b, char *s)
{
	putcn8_asc_sht(sht, x, y, c, b, s, 0);
	return;
}

int utxt_w(char *s)
{
	return cn_strwidth(s);
}

/* 自绘头像：圆脸 + 头发 + 眼睛 + 微笑，n 决定配色 */
void user_avatar(struct GDIDC *dc, int cx, int cy, int r, int n)
{
	int skin[8] = {gdi_rgb(242,201,160), gdi_rgb(240,192,144), gdi_rgb(232,185,138), gdi_rgb(245,208,169), gdi_rgb(221,176,138), gdi_rgb(242,201,160), gdi_rgb(233,198,164), gdi_rgb(240,201,176)};
	int hair[8] = {gdi_rgb(58,42,26), gdi_rgb(26,26,26), gdi_rgb(90,58,26), gdi_rgb(138,90,42), gdi_rgb(42,42,58), gdi_rgb(106,42,42), gdi_rgb(42,58,42), gdi_rgb(74,58,42)};
	int shirt[8] = {gdi_rgb(42,90,154), gdi_rgb(42,122,90), gdi_rgb(138,42,74), gdi_rgb(74,74,138), gdi_rgb(154,106,42), gdi_rgb(42,106,138), gdi_rgb(106,42,106), gdi_rgb(58,106,58)};
	int i;

	gdi_brush(dc, shirt[n & 7]);
	/* 肩膀 */
	gdi_ellipse(dc, cx, cy + r + r / 2, r + r / 3, r / 2, 1);
	/* 脸 */
	gdi_brush(dc, skin[n & 7]);
	gdi_ellipse(dc, cx, cy, r - r / 6, r, 1);
	/* 头发（上半圆 + 刘海） */
	gdi_brush(dc, hair[n & 7]);
	gdi_ellipse(dc, cx, cy - r / 3, r - r / 6, r / 2, 1);
	gdi_fillrect(dc, cx - r + r / 6, cy - r / 3, cx + r - r / 6, cy - r / 8);
	/* 眼睛 */
	gdi_brush(dc, gdi_rgb(42,42,42));
	gdi_ellipse(dc, cx - r / 3, cy + r / 8, r / 12 + 1, r / 10 + 1, 1);
	gdi_ellipse(dc, cx + r / 3, cy + r / 8, r / 12 + 1, r / 10 + 1, 1);
	/* 微笑 */
	dc->pen = gdi_rgb(138,74,58);
	dc->penw = 1;
	for (i = -r / 3; i <= r / 3; i++) {
		gdi_pset(dc, cx + i, cy + r / 3 - (i * i) / (r * 2));
	}
	return;
}

/* ---------------- 存储 ---------------- */

void user_save(void)
{
	char buf[1024];
	char nb[12];
	int i, n = 0;

	buf[0] = 0;
	for (i = 0; i < USER_MAX; i++) {
		if (g_user[i].used == 0) {
			continue;
		}
		us_cpy(buf + n, g_user[i].name, 16);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_cpy(buf + n, g_user[i].full, 24);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_itoa(nb, g_user[i].avatar);
		us_cpy(buf + n, nb, 12);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_itoa(nb, g_user[i].admin);
		us_cpy(buf + n, nb, 12);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_itoa(nb, g_user[i].haspass);
		us_cpy(buf + n, nb, 12);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_itoa(nb, (int) g_user[i].hash);
		us_cpy(buf + n, nb, 12);
		n += us_len(buf + n);
		buf[n++] = '|';
		us_itoa(nb, g_user[i].disabled);
		us_cpy(buf + n, nb, 12);
		n += us_len(buf + n);
		buf[n++] = '\n';
	}
	buf[n] = 0;
	if (f32_ok() == 0) {
		return;
	}
	f32_delete(UDAT);
	f32_create(UDAT, buf, (unsigned int) n);
	return;
}

static int us_field(char *line, int idx, char *out, int max)
{
	int i = 0, f = 0, n = 0;
	while (line[i] != 0) {
		if (line[i] == '|' || line[i] == '\n' || line[i] == '\r') {
			if (f == idx) {
				out[n] = 0;
				return 1;
			}
			f++;
			n = 0;
		} else if (f == idx) {
			if (n < max - 1) {
				out[n++] = line[i];
			}
		}
		i++;
	}
	if (f == idx) {
		out[n] = 0;
		return 1;
	}
	return 0;
}

static int us_atoi(char *s)
{
	int v = 0, neg = 0, i = 0;
	if (s[0] == '-') {
		neg = 1;
		i = 1;
	}
	while (s[i] >= '0' && s[i] <= '9') {
		v = v * 10 + (s[i] - '0');
		i++;
	}
	return neg ? -v : v;
}

int user_add(char *name, char *pass, int admin, int avatar)
{
	int i, idx = -1;
	if (g_user_n >= USER_MAX) {
		return -1;
	}
	for (i = 0; i < USER_MAX; i++) {
		if (g_user[i].used == 0) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {
		return -1;
	}
	g_user[idx].used = 1;
	us_cpy(g_user[idx].name, name, 16);
	us_cpy(g_user[idx].full, name, 24);
	g_user[idx].avatar = avatar;
	g_user[idx].admin = admin;
	g_user[idx].disabled = 0;
	if (pass != 0 && pass[0] != 0) {
		g_user[idx].haspass = 1;
		g_user[idx].hash = us_hash(pass);
	} else {
		g_user[idx].haspass = 0;
		g_user[idx].hash = 0;
	}
	g_user_n++;
	user_save();
	return idx;
}

int user_del(int idx)
{
	if (idx < 0 || idx >= USER_MAX || g_user[idx].used == 0) {
		return -1;
	}
	if (us_eq(g_user[idx].name, "Administrator")) {
		return -2;
	}
	g_user[idx].used = 0;
	g_user_n--;
	if (g_cur_user == idx) {
		g_cur_user = -1;
	}
	user_save();
	return 0;
}

int user_find(char *name)
{
	int i;
	for (i = 0; i < USER_MAX; i++) {
		if (g_user[i].used != 0 && us_eq(g_user[i].name, name)) {
			return i;
		}
	}
	return -1;
}

void user_init(void)
{
	int i, size = 0, n = 0, line = 0;
	unsigned char *p;
	char f[256];
	char *s;
	int custom = 0;

	for (i = 0; i < USER_MAX; i++) {
		g_user[i].used = 0;
	}
	g_user_n = 0;
	g_cur_user = -1;
	g_need_setup = 0;

	if (f32_ok() != 0) {
		p = f32_readname(UDAT, &size);
	} else {
		p = 0;
	}
	if (p != 0 && size > 0) {
		s = (char *) p;
		i = 0;
		while (i < size) {
			/* 取一行 */
			n = 0;
			while (i < size && s[i] != '\n' && n < 200) {
				f[n++] = s[i++];
			}
			f[n] = 0;
			if (i < size && s[i] == '\n') {
				i++;
			}
			if (n < 5) {
				continue;
			}
			if (us_field(f, 0, g_user[line].name, 16) == 0) {
				continue;
			}
			g_user[line].used = 1;
			us_field(f, 1, g_user[line].full, 24);
			us_field(f, 2, f, 8); g_user[line].avatar = us_atoi(f);
			us_field(f, 3, f, 8); g_user[line].admin = us_atoi(f);
			us_field(f, 4, f, 8); g_user[line].haspass = us_atoi(f);
			us_field(f, 5, f, 12); g_user[line].hash = (unsigned int) us_atoi(f);
			us_field(f, 6, f, 8); g_user[line].disabled = us_atoi(f);
			if (g_user[line].name[0] == 0) {
				g_user[line].used = 0;
				continue;
			}
			if (us_eq(g_user[line].name, "Administrator") == 0 &&
					us_eq(g_user[line].name, "Guest") == 0) {
				custom++;
			}
			line++;
			if (line >= USER_MAX) {
				break;
			}
		}
		g_user_n = line;
	}

	if (g_user_n == 0) {
		/* 内置账户 */
		user_add("Administrator", "", 1, 0);
		user_add("Guest", "", 0, 3);
		g_user[1].disabled = 1;
		user_save();
		custom = 0;
	}
	if (custom == 0) {
		g_need_setup = 1;		/* 首次运行需要建一个用户 */
	}
	return;
}

int user_count(void)
{
	int i, n = 0;
	for (i = 0; i < USER_MAX; i++) {
		if (g_user[i].used != 0) {
			n++;
		}
	}
	return n;
}

int user_at(int n)
{
	int i, k = 0;
	for (i = 0; i < USER_MAX; i++) {
		if (g_user[i].used != 0) {
			if (k == n) {
				return i;
			}
			k++;
		}
	}
	return -1;
}

/* ===================================================================
 * 登录界面（全屏遮罩式，Windows 10 风格：深蓝 + 头像 + 密码框）
 * =================================================================== */

#define LG_W	1024
#define LG_H	744

struct LOGON {
	struct SHEET *sht;
	int sel;		/* 当前选中用户下标 */
	int field;		/* 1=密码框 */
	char pw[32];
	int pwn;
	char msg[48];
	int msg_tick;
};

static void logon_draw(struct LOGON *d)
{
	struct SHEET *sht = d->sht;
	struct GDIDC dc;
	int w = sht->bxsize, h = sht->bysize;
	int cx = w / 2, cy = h / 2 - 40;
	int i, u;

	gdi_init(&dc, sht, 0, 0, w, h);
	/* 背景渐变 */
	gdi_gradv(&dc, 0, 0, w - 1, h - 1, gdi_rgb(36,72,140), gdi_rgb(12,26,56));
	/* 装饰光点 */
	for (i = 0; i < 40; i++) {
		int px = (i * 97 + 37) % w;
		int py = (i * 151 + 13) % h;
		gdi_brush(&dc, gdi_rgb(80,130,200));
		gdi_fillrect(&dc, px, py, px + 1, py + 1);
	}

	u = d->sel;
	if (u < 0 || g_user[u].used == 0) {
		u = user_at(0);
		d->sel = u;
	}

	/* 头像 */
	if (u >= 0) {
		user_avatar(&dc, cx, cy - 30, 60, g_user[u].avatar);
		utxt(sht, cx - cn_strwidth(g_user[u].full) / 2, cy + 60, gdi_rgb(255,255,255), gdi_rgb(10,26,58), g_user[u].full);
	} else {
		utxt(sht, cx - 60, cy, gdi_rgb(255,255,255), gdi_rgb(10,26,58), L_USR_FIRSTRUN);
	}

	/* 密码框 */
	{
		int bx0 = cx - 140, bx1 = cx + 140, by0 = cy + 92, by1 = cy + 124;
		gdi_brush(&dc, gdi_rgb(255,255,255));
		gdi_pen(&dc, d->field != 0 ? gdi_rgb(74,154,224) : gdi_rgb(136,136,136));
		gdi_roundrect(&dc, bx0, by0, bx1, by1, 8);
		if (d->pwn == 0) {
			utxt(sht, bx0 + 12, by0 + 7, gdi_rgb(110,110,110), gdi_rgb(255,255,255), "\xc3\xdc\xc2\xeb");
		} else {
			for (i = 0; i < d->pwn && i < 20; i++) {
				int px = bx0 + 12 + i * 10;
				gdi_brush(&dc, gdi_rgb(42,42,42));
				gdi_ellipse(&dc, px + 3, by0 + 14, 3, 3, 1);
			}
		}
	}

	/* 提示与按钮 */
	if (d->msg[0] != 0) {
		utxt(sht, cx - cn_strwidth(d->msg) / 2, cy + 136, gdi_rgb(255,128,128), gdi_rgb(10,26,58), d->msg);
	}
	gdi_brush(&dc, gdi_rgb(42,106,176));
	gdi_roundrect(&dc, cx + 100, cy + 92, cx + 140, cy + 124, 6);
	utxt(sht, cx + 112, cy + 99, gdi_rgb(255,255,255), gdi_rgb(42,106,176), "\xb5\xc7\xc2\xbc");

	/* 左下角：切换用户提示 */
	utxt(sht, 24, h - 40, gdi_rgb(154,176,200), gdi_rgb(10,26,58), L_USR_SWITCH);
	/* 右下角：时钟 */
	{
		struct DATETIME dtn;
		char t[16];
		time_now(&dtn);
		dt_time_str(&dtn, t);
		putfonts8_asc_sht(sht, w - 24 - 8 * us_len(t), h - 40, gdi_rgb(255,255,255), gdi_rgb(10,26,58), t, 0);
	}
	{	/* DEBUG: 登录窗口状态（交付前移除） */
		char dbg[64];
		int n = 0, v, t, st, dd;
		if (0) {
		dbg[n++] = 'u'; dbg[n++] = '=';
		dbg[n++] = (char) ('0' + (d->sel < 0 ? 9 : d->sel % 10));
		dbg[n++] = ' '; dbg[n++] = 'p'; dbg[n++] = '=';
		dbg[n++] = (char) ('0' + (d->pwn % 10));
		dbg[n++] = ' '; dbg[n++] = 'm'; dbg[n++] = '=';
		v = g_logon_msg;
		if (v < 0) {
			dbg[n++] = '-';
		} else {
			t = 10000; st = 0;
			while (t > 0) {
				dd = (v / t) % 10;
				if (dd != 0) {
					st = 1;
				}
				if (st != 0 || t == 1) {
					dbg[n++] = (char) ('0' + dd);
				}
				t /= 10;
			}
		}
		dbg[n++] = ' '; dbg[n++] = 'f'; dbg[n++] = '=';
		v = g_dbg_focusw;
		if (v < 0) {
			dbg[n++] = '-';
		} else {
			t = 10000; st = 0;
			while (t > 0) {
				dd = (v / t) % 10;
				if (dd != 0) {
					st = 1;
				}
				if (st != 0 || t == 1) {
					dbg[n++] = (char) ('0' + dd);
				}
				t /= 10;
			}
		}
		dbg[n++] = ' '; dbg[n++] = 't'; dbg[n++] = '=';
		dbg[n++] = (char) ('0' + (g_dbg_top % 10));
		dbg[n] = 0;
		putfonts8_asc_sht(sht, 12, 12, gdi_rgb(255,255,0), gdi_rgb(24,52,110), dbg, 0);
		}
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 0, 0, w, h);
	return;
}

/* 只刷新右下角时钟（每秒一次，避免整屏重绘） */
static void logon_clock(struct LOGON *d)
{
	struct SHEET *sht = d->sht;
	struct DATETIME dtn;
	char t[16];
	int w = sht->bxsize, h = sht->bysize;

	time_now(&dtn);
	dt_time_str(&dtn, t);
	boxfill8(sht->buf, sht->bxsize, (unsigned char) gdi_rgb(4, 8, 24), w - 200, h - 44, w - 2, h - 20);
	putfonts8_asc_sht(sht, w - 24 - 8 * us_len(t), h - 40, gdi_rgb(255, 255, 255), gdi_rgb(4, 8, 24), t, 0);
	sheet_refresh(sht, w - 200, h - 44, w, h - 20);
	return;
}

/* 登录尝试：成功返回下标，失败 -1 */
static int logon_try(struct LOGON *d)
{
	int u = d->sel;
	if (u < 0 || g_user[u].used == 0) {
		return -1;
	}
	if (g_user[u].disabled != 0) {
		us_cpy(d->msg, L_SVC_DISABLED, 48);
		return -1;
	}
	if (g_user[u].haspass == 0) {
		return u;
	}
	d->pw[d->pwn] = 0;
	if (us_hash(d->pw) == g_user[u].hash) {
		return u;
	}
	us_cpy(d->msg, L_USR_PASSERR, 48);
	d->pwn = 0;
	return -1;
}

void user_apply_session(void);

static void logon_step(struct LOGON *d, int dir)
{
	int n = user_count();
	int k = 0, i, cur = 0;
	if (n <= 1) {
		return;
	}
	for (i = 0; i < n; i++) {
		if (user_at(i) == d->sel) {
			cur = i;
		}
	}
	k = cur + dir;
	if (k < 0) {
		k = n - 1;
	}
	if (k >= n) {
		k = 0;
	}
	d->sel = user_at(k);
	d->pwn = 0;
	d->msg[0] = 0;
	return;
}

void logon_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct LOGON d;
	int msg, x, y, i;
	(void) dummy; (void) arg;

	d.sht = sht;
	d.sel = user_at(0);
	d.field = 1;
	d.pwn = 0;
	d.msg[0] = 0;
	d.msg_tick = 0;
	task->cons = 0;

	logon_draw(&d);
	{
		struct TIMER *tm = timer_alloc();
		timer_init(tm, &task->fifo, 0x7001);
		timer_settime(tm, 100);
		for (;;) {
			io_cli();
			if (fifo32_status(&task->fifo) == 0) {
				io_sti();
				io_hlt();
			} else {
				msg = fifo32_get(&task->fifo);
				io_sti();
				g_logon_msg = msg;
				if (msg < 0x7001) { dbg_str("LM:"); dbg_dec(msg); dbg_str("\r\n"); }
				if (msg == 0x7001) {	/* 每秒刷新时钟 */
					timer_settime(tm, 100);
					logon_clock(&d);
					if (g_demo != 0) {
						d.msg_tick++;
						if (d.msg_tick >= 4) {	/* 演示模式：4 秒后自动登录 */
							i = logon_try(&d);
							dbg_num("LT", i);
						if (i >= 0) {
								g_cur_user = i;
								timer_cancelall(&task->fifo);
								user_apply_session();
								g_logon_done = 1;
			dbg_str("LGok\r\n");
								logon_sht = 0;
								sheet_slide(sht, -2048, -2048);
								sheet_updown(sht, -1);
								desktop_refresh_all();
								gui_close_self(sht);
								return;
							}
						}
					}
					continue;
				}
				if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				/* 点击密码框 */
				if (y > 0) {
					d.field = 1;
					logon_draw(&d);
				}
			} else if (msg == 0x1048 || msg == 256 + 'p') {
				logon_step(&d, -1);
				logon_draw(&d);
			} else if (msg == 0x1050 || msg == 256 + 'n') {
				logon_step(&d, 1);
				logon_draw(&d);
			} else if (msg == 256 + 8) {
				if (d.pwn > 0) {
					d.pwn--;
				}
				d.msg[0] = 0;
				logon_draw(&d);
			} else if (msg == 256 + 13 || msg == 256 + 10 || msg == 256 + 0x1c) {
				i = logon_try(&d);
				dbg_num("LT", i);
				if (i >= 0) {
					g_cur_user = i;
					timer_cancelall(&task->fifo);
					user_apply_session();
					g_logon_done = 1;
					dbg_str("LOGON OK\r\n");
					logon_sht = 0;
					sheet_slide(sht, -2048, -2048);
					sheet_updown(sht, -1);
					desktop_refresh_all();
										gui_close_self(sht);
										return;
				}
				logon_draw(&d);
			} else if (256 <= msg && msg <= 511) {
				if (d.pwn < 30 && (msg - 256) >= 0x20) {
					d.pw[d.pwn++] = (char) (msg - 256);
				}
				d.msg[0] = 0;
				logon_draw(&d);
			} else if (msg == MSG_LANG) {
				logon_draw(&d);
			}
		}
		}
	}
	return;
}

void ui_open_logon(void)
{
	struct TASK *task;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	int w = 1024, h = 768;
	if (shtctl != 0) {
		w = shtctl->xsize;
		h = shtctl->ysize;			/* 全屏覆盖：连任务栏区域一起盖住 */
	}
	logon_sht = gui_open((int) &logon_task, L_USR_WELCOME, w, h, 0, 0, &task);
	if (logon_sht != 0) {
		logon_sht->flags |= SHTF_NOCHROME;
		logon_sht->title[0] = 0;
		dwm_layer(logon_sht);
		sheet_slide(logon_sht, 0, 0);
		if (shtctl != 0) {
			sheet_updown(logon_sht, shtctl->top);	/* 提到最上层（鼠标层之下） */
		}
		keywin_on(logon_sht);		/* 键盘焦点交给登录窗口 */
	}
	return;
}

/* 供内核设置键盘焦点用 */
struct SHEET *ui_logon_sheet(void)
{
	return logon_sht;
}

/* ===================================================================
 * 通用小按钮
 * =================================================================== */
static void ubtn(struct SHEET *sht, int x, int y, int w, int h, char *label, int hot)
{
	struct GDIDC dc;
	int bg = hot ? gdi_rgb(216,232,248) : gdi_rgb(230,230,230);
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, bg);
	gdi_fillrect(&dc, x, y, x + w - 1, y + h - 1);
	gdi_pen(&dc, gdi_rgb(255,255,255));
	gdi_line(&dc, x, y, x + w - 1, y);
	gdi_line(&dc, x, y, x, y + h - 1);
	gdi_pen(&dc, gdi_rgb(144,144,144));
	gdi_line(&dc, x, y + h - 1, x + w - 1, y + h - 1);
	gdi_line(&dc, x + w - 1, y, x + w - 1, y + h - 1);
	gdi_flush(&dc);
	utxt(sht, x + (w - cn_strwidth(label)) / 2, y + (h - 16) / 2, gdi_rgb(0,0,0), bg, label);
	return;
}

static void input_box(struct SHEET *sht, int x, int y, int w, int h, char *buf, int n, int focus, char *empty)
{
	struct GDIDC dc;
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, gdi_rgb(255,255,255));
	gdi_fillrect(&dc, x, y, x + w - 1, y + h - 1);
	gdi_pen(&dc, focus ? gdi_rgb(42,106,176) : gdi_rgb(154,154,154));
	gdi_rect(&dc, x, y, x + w - 1, y + h - 1);
	if (focus != 0 && n >= 0 && (tick10_get() / 50) % 2 == 0) {
		int cx = x + 6 + 8 * n;
		gdi_brush(&dc, gdi_rgb(0,0,0));
		gdi_fillrect(&dc, cx, y + 4, cx + 1, y + h - 5);
	}
	gdi_flush(&dc);
	if (n == 0) {
		utxt(sht, x + 6, y + (h - 16) / 2, gdi_rgb(154,154,154), gdi_rgb(255,255,255), empty);
	} else {
		char t[40];
		int i;
		for (i = 0; i < n && i < 32; i++) {
			t[i] = buf[i];
		}
		t[n < 32 ? n : 32] = 0;
		putfonts8_asc_sht(sht, x + 6, y + (h - 16) / 2, gdi_rgb(0,0,0), gdi_rgb(255,255,255), t, 0);
	}
	return;
}

/* ===================================================================
 * 用户账户管理窗口
 * =================================================================== */
#define UA_W	660
#define UA_H	470
#define UA_ROWH	36
#define UA_ROWN	6
#define UA_LISTY	40

struct UADM {
	struct SHEET *sht;
	int sel;
	int mode;		/* 0 浏览，1 输入新密码 */
	char buf[32];
	int blen;
	int tipset;
	char tip[64];
	int hover;
};

static struct UADM *uadm_g = 0;	/* 新建用户窗口关闭后刷新列表用 */

static void uadm_draw(struct UADM *d)
{
	struct SHEET *sht = d->sht;
	struct GDIDC dc;
	int i, u, y, n;

	gdi_init(&dc, sht, 0, 0, UA_W, UA_H);
	gdi_brush(&dc, gdi_rgb(240,240,240));
	gdi_fillrect(&dc, 0, 24, UA_W - 1, UA_H - 1);

	/* 左列表 */
	gdi_brush(&dc, gdi_rgb(255,255,255));
	gdi_pen(&dc, gdi_rgb(176,176,176));
	gdi_rect(&dc, 14, UA_LISTY - 8, UA_W - 15, UA_LISTY + UA_ROWN * UA_ROWH + 4);

	n = user_count();
	if (d->sel < 0) {
		d->sel = user_at(0);
	}
	for (i = 0; i < UA_ROWN; i++) {
		if (i >= n) {
			break;
		}
		u = user_at(i);
		if (u < 0) {
			break;
		}
		y = UA_LISTY + i * UA_ROWH;
		if (u == d->sel) {
			gdi_brush(&dc, gdi_rgb(208,228,248));
			gdi_fillrect(&dc, 16, y, UA_W - 17, y + UA_ROWH - 1);
		}
		user_avatar(&dc, 40, y + UA_ROWH / 2 - 1, 13, g_user[u].avatar);
		utxt(sht, 62, y + 9, gdi_rgb(0,0,0), u == d->sel ? gdi_rgb(208,228,248) : gdi_rgb(255,255,255), g_user[u].name);
		utxt(sht, 300, y + 9, gdi_rgb(80,80,80), u == d->sel ? gdi_rgb(208,228,248) : gdi_rgb(255,255,255),
			g_user[u].admin ? L_USR_ADM : L_USR_STD);
		if (g_user[u].haspass != 0) {
			utxt(sht, 420, y + 9, gdi_rgb(80,80,80), u == d->sel ? gdi_rgb(208,228,248) : gdi_rgb(255,255,255), "*");
		}
		if (g_user[u].disabled != 0) {
			utxt(sht, 440, y + 9, gdi_rgb(160,160,160), u == d->sel ? gdi_rgb(208,228,248) : gdi_rgb(255,255,255), L_SVC_DISABLED);
		}
		if (u == g_cur_user) {
			utxt(sht, 560, y + 9, gdi_rgb(42,122,42), u == d->sel ? gdi_rgb(208,228,248) : gdi_rgb(255,255,255), L_USR_LOGONAS);
		}
	}

	/* 按钮行 */
	y = UA_LISTY + UA_ROWN * UA_ROWH + 16;
	ubtn(sht, 16, y, 96, 26, L_USR_NEW, 0);
	ubtn(sht, 120, y, 96, 26, L_USR_DEL, 0);
	ubtn(sht, 224, y, 96, 26, L_USR_PASS, 0);
	ubtn(sht, 328, y, 96, 26, L_USR_AVATAR, 0);
	ubtn(sht, 432, y, 96, 26, L_SVC_REFRESH, 0);

	/* 密码输入行 */
	y += 40;
	if (d->mode == 1) {
		utxt(sht, 16, y + 5, gdi_rgb(0,0,0), gdi_rgb(240,240,240), L_USR_PASS);
		input_box(sht, 100, y, 260, 26, d->buf, d->blen, 1, "");
		ubtn(sht, 376, y, 72, 26, "OK", 0);
	}

	/* 提示 */
	if (d->tipset != 0) {
		utxt(sht, 16, UA_H - 34, gdi_rgb(42,90,154), gdi_rgb(240,240,240), d->tip);
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 0, 0, UA_W, UA_H);
	return;
}

static void uadm_tip(struct UADM *d, char *s)
{
	us_cpy(d->tip, s, 64);
	d->tipset = 1;
	return;
}

static void uadm_setpass(struct UADM *d)
{
	int u = d->sel;
	if (u < 0) {
		return;
	}
	d->buf[d->blen] = 0;
	if (d->blen == 0) {
		g_user[u].haspass = 0;
		g_user[u].hash = 0;
		uadm_tip(d, "password cleared");
	} else {
		g_user[u].haspass = 1;
		g_user[u].hash = us_hash(d->buf);
		uadm_tip(d, "password updated");
	}
	user_save();
	d->mode = 0;
	d->blen = 0;
	return;
}

void uadm_refresh(void)
{
	if (uadm_g != 0) {
		uadm_draw(uadm_g);
	}
	return;
}

void uadm_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct UADM d;
	int msg, x, y, i, u, yb;
	(void) dummy; (void) arg;

	d.sht = sht;
	d.sel = user_at(0);
	d.mode = 0;
	d.blen = 0;
	d.buf[0] = 0;
	d.tipset = 0;
	d.tip[0] = 0;
	d.hover = -1;
	task->cons = 0;
	uadm_g = &d;

	uadm_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			io_sti();
			io_hlt();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (d.mode == 1) {
					/* 密码行：点 OK 生效，点别处取消 */
					if (y >= UA_LISTY + UA_ROWN * UA_ROWH + 56 &&
							y <= UA_LISTY + UA_ROWN * UA_ROWH + 82 &&
							x >= 376 && x <= 448) {
						uadm_setpass(&d);
					} else if (d.mode == 1) {
						d.mode = 0;
						d.blen = 0;
					}
					uadm_draw(&d);
					continue;
				}
				/* 列表 */
				if (y >= UA_LISTY && y < UA_LISTY + UA_ROWN * UA_ROWH && x >= 16 && x < UA_W - 16) {
					i = (y - UA_LISTY) / UA_ROWH;
					u = user_at(i);
					if (u >= 0) {
						d.sel = u;
						d.tipset = 0;
					}
					uadm_draw(&d);
					continue;
				}
				/* 按钮 */
				yb = UA_LISTY + UA_ROWN * UA_ROWH + 16;
				if (y >= yb && y <= yb + 26) {
					if (x >= 16 && x <= 112) {
						ui_open_newuser();
					} else if (x >= 120 && x <= 216) {
						i = user_del(d.sel);
						if (i == -2) {
							uadm_tip(&d, "cannot delete Administrator");
						} else if (i == 0) {
							d.sel = user_at(0);
							uadm_tip(&d, "deleted");
						}
					} else if (x >= 224 && x <= 320) {
						d.mode = 1;
						d.blen = 0;
						d.buf[0] = 0;
						uadm_tip(&d, "");
					} else if (x >= 328 && x <= 424) {
						if (d.sel >= 0) {
							g_user[d.sel].avatar = (g_user[d.sel].avatar + 1) & 7;
							user_save();
							uadm_tip(&d, "avatar changed");
						}
					} else if (x >= 432 && x <= 528) {
						d.tipset = 0;
					}
					uadm_draw(&d);
					continue;
				}
			} else if (d.mode == 1 && 256 <= msg && msg <= 511) {
				i = msg - 256;
				if (i == 8) {
					if (d.blen > 0) {
						d.blen--;
					}
				} else if (i == 13) {
					uadm_setpass(&d);
				} else if (i == 0x1b) {
					d.mode = 0;
					d.blen = 0;
				} else if (i >= 0x20 && d.blen < 30) {
					d.buf[d.blen++] = (char) i;
				}
				uadm_draw(&d);
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_USR_TITLE);
				uadm_draw(&d);
			} else if (msg == MSG_CLOSE) {
				uadm_g = 0;
				gui_close_self(sht);
			} else if (msg == 0x1048) {
				u = user_at(0);
				i = 0;
				while (i < user_count()) {
					if (user_at(i) == d.sel) {
						if (i > 0) {
							d.sel = user_at(i - 1);
						}
						break;
					}
					i++;
				}
				(void) u;
				uadm_draw(&d);
			} else if (msg == 0x1050) {
				i = 0;
				while (i < user_count()) {
					if (user_at(i) == d.sel) {
						if (i + 1 < user_count()) {
							d.sel = user_at(i + 1);
						}
						break;
					}
					i++;
				}
				uadm_draw(&d);
			}
		}
	}
	return;
}

void ui_open_users(void)
{
	struct TASK *task;
	gui_open((int) &uadm_task, L_USR_TITLE, UA_W, UA_H, 0, 0, &task);
	return;
}

/* ===================================================================
 * 新建用户窗口
 * =================================================================== */
#define UN_W	440
#define UN_H	330

struct UNEW {
	struct SHEET *sht;
	int field;		/* 0 用户名，1 密码 */
	char name[16];
	int nl;
	char pw[16];
	int pl;
	int avatar;
	char tip[48];
};

static void unew_draw(struct UNEW *d)
{
	struct SHEET *sht = d->sht;
	struct GDIDC dc;
	int i;

	gdi_init(&dc, sht, 0, 0, UN_W, UN_H);
	gdi_brush(&dc, gdi_rgb(240,240,240));
	gdi_fillrect(&dc, 0, 24, UN_W - 1, UN_H - 1);

	utxt(sht, 24, 40, gdi_rgb(0,0,0), gdi_rgb(240,240,240), L_USR_NAME);
	input_box(sht, 24, 60, UN_W - 48, 26, d->name, d->nl, d->field == 0, "user name");
	utxt(sht, 24, 96, gdi_rgb(0,0,0), gdi_rgb(240,240,240), L_USR_PASS);
	input_box(sht, 24, 116, UN_W - 48, 26, d->pw, d->pl, d->field == 1, "optional");

	utxt(sht, 24, 154, gdi_rgb(0,0,0), gdi_rgb(240,240,240), L_USR_AVATAR);
	for (i = 0; i < 8; i++) {
		int x = 24 + i * 50, y = 176;
		if (i == d->avatar) {
			gdi_brush(&dc, gdi_rgb(42,106,176));
			gdi_pen(&dc, gdi_rgb(42,106,176));
			gdi_rect(&dc, x - 2, y - 2, x + 41, y + 41);
		}
		user_avatar(&dc, x + 20, y + 20, 17, i);
	}

	ubtn(sht, 24, 240, 110, 28, L_USR_CREATE, 1);
	ubtn(sht, 146, 240, 110, 28, "Cancel", 0);
	if (d->tip[0] != 0) {
		utxt(sht, 24, 286, gdi_rgb(192,32,32), gdi_rgb(240,240,240), d->tip);
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 0, 0, UN_W, UN_H);
	return;
}

void unew_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct UNEW d;
	int msg, x, y, i, r;
	(void) dummy; (void) arg;

	d.sht = sht;
	d.field = 0;
	us_cpy(d.name, "User", 16);
	d.nl = 4;
	d.pw[0] = 0;
	d.pl = 0;
	d.avatar = 4;
	d.tip[0] = 0;
	task->cons = 0;

	unew_draw(&d);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			io_sti();
			io_hlt();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (y >= 60 && y <= 86) {
					d.field = 0;
				} else if (y >= 116 && y <= 142) {
					d.field = 1;
				} else if (y >= 174 && y <= 219 && x >= 24) {
					i = (x - 24) / 50;
					if (i >= 0 && i < 8) {
						d.avatar = i;
					}
				} else if (y >= 240 && y <= 268) {
					if (x >= 24 && x <= 134) {
						d.name[d.nl] = 0;
						if (d.nl == 0) {
							us_cpy(d.tip, "name required", 48);
						} else if (user_find(d.name) >= 0) {
							us_cpy(d.tip, "user exists", 48);
						} else {
							d.pw[d.pl] = 0;
							r = user_add(d.name, d.pw, 0, d.avatar);
							if (r >= 0) {
								uadm_refresh();
								user_set_setup_done();
								gui_close_self(sht);
								return;
							}
							us_cpy(d.tip, "create failed", 48);
						}
					} else if (x >= 146 && x <= 256) {
						gui_close_self(sht);
						return;
					}
				}
				unew_draw(&d);
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (i == 0x09) {
					d.field = d.field == 0 ? 1 : 0;
				} else if (i == 0x1b) {
					gui_close_self(sht);
					return;
				} else if (i == 8) {
					if (d.field == 0 && d.nl > 0) {
						d.nl--;
					}
					if (d.field == 1 && d.pl > 0) {
						d.pl--;
					}
				} else if (i == 13) {
					if (d.field == 0) {
						d.field = 1;
					} else {
						/* 直接创建 */
						d.name[d.nl] = 0;
						d.pw[d.pl] = 0;
						if (d.nl > 0 && user_find(d.name) < 0) {
							if (user_add(d.name, d.pw, 0, d.avatar) >= 0) {
								uadm_refresh();
								user_set_setup_done();
								gui_close_self(sht);
								return;
							}
						}
						us_cpy(d.tip, "name required or exists", 48);
					}
				} else if (i >= 0x20) {
					if (d.field == 0 && d.nl < 14) {
						d.name[d.nl++] = (char) i;
					} else if (d.field == 1 && d.pl < 14) {
						d.pw[d.pl++] = (char) i;
					}
				}
				unew_draw(&d);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_newuser(void)
{
	struct TASK *task;
	gui_open((int) &unew_task, L_USR_NEW, UN_W, UN_H, 0, 0, &task);
	return;
}

/* ===================================================================
 * 会话相关
 * =================================================================== */
void user_set_setup_done(void)
{
	g_need_setup = 0;
	return;
}

char *user_name(void)
{
	if (g_cur_user < 0 || g_user[g_cur_user].used == 0) {
		return "Guest";
	}
	return g_user[g_cur_user].full;
}

char *user_login(void)
{
	if (g_cur_user < 0 || g_user[g_cur_user].used == 0) {
		return "";
	}
	return g_user[g_cur_user].name;
}

int user_admin(void)
{
	if (g_cur_user < 0) {
		return 0;
	}
	return g_user[g_cur_user].admin;
}

int user_avatar_of(int idx)
{
	if (idx < 0 || g_user[idx].used == 0) {
		return 0;
	}
	return g_user[idx].avatar;
}

int user_logged_count(void)
{
	return g_cur_user >= 0 ? 1 : 0;
}

char *user_name_at(int idx)
{
	if (idx < 0 || idx >= USER_MAX || g_user[idx].used == 0) {
		return "-";
	}
	return g_user[idx].name;
}

int user_admin_at(int idx)
{
	if (idx < 0 || idx >= USER_MAX || g_user[idx].used == 0) {
		return 0;
	}
	return g_user[idx].admin;
}

int user_used_at(int idx)
{
	if (idx < 0 || idx >= USER_MAX) {
		return 0;
	}
	return g_user[idx].used;
}

/* 会话切换后刷新桌面（用户名、壁纸、任务栏） */
void user_apply_session(void)
{
	desktop_refresh_all();
	return;
}

/* 注销：关掉所有窗口 → 回登录界面 */
void user_logoff(void)
{
	g_cur_user = -1;
	desk_close_all();
	ui_open_logon();
	return;
}

/* 切换用户（开始菜单）：先关窗回登录 */
void user_switch(void)
{
	user_logoff();
	return;
}


/* ================= �ػ�/����/ע�� ����һ�Ի���#66 ��Դ��ڣ� ================= */
static struct SHEET *pw_sht = 0;

static void pw_btn(struct SHEET *sht, int x, int y, int w, int h, char *label)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize;
	boxfill8(buf, W, COL8_c6c6c6, x, y, x + w - 1, y + h - 1);
	boxfill8(buf, W, COL8_ffffff, x, y, x + w - 1, y);
	boxfill8(buf, W, COL8_ffffff, x, y, x, y + h - 1);
	boxfill8(buf, W, COL8_848484, x, y + h - 1, x + w - 1, y + h - 1);
	boxfill8(buf, W, COL8_848484, x + w - 1, y, x + w - 1, y + h - 1);
	putcn8_asc(buf, W, x + (w - cn_strwidth(label)) / 2, y + (h - 12) / 2,
			COL8_000000, label);
}

static void pw_draw(struct SHEET *sht)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize, H = sht->bysize;
	int px = W / 2 - 140, py = H / 2 - 90, pw = 280, ph = 180;
	int bx = px + 40, bw = 200, bh = 32, gap = 12, by = py + 44;

	/* ȫ��ѹ������ */
	boxfill8(buf, W, 0xFF101828, 0, 0, W - 1, H - 1);
	/* ������� */
	boxfill8(buf, W, COL8_ffffff, px, py, px + pw - 1, py + ph - 1);
	boxfill8(buf, W, COL8_848484, px, py, px + pw - 1, py);
	boxfill8(buf, W, COL8_848484, px, py + ph - 1, px + pw - 1, py + ph - 1);
	boxfill8(buf, W, COL8_848484, px, py, px, py + ph - 1);
	boxfill8(buf, W, COL8_848484, px + pw - 1, py, px + pw - 1, py + ph - 1);
	/* ����: �ػ�ѡ�� */
	putcn8_asc(buf, W, px + 16, py + 16, COL8_000000,
			"\xB9\xD8\xBB\xFA\xD1\xA1\xCF\xEE");
	/* �ػ� / ���� / ע�� */
	pw_btn(sht, bx, by, bw, bh, "\xB9\xD8\xBB\xFA");
	pw_btn(sht, bx, by + bh + gap, bw, bh, "\xD6\xD8\xC6\xF4");
	pw_btn(sht, bx, by + 2 * (bh + gap), bw, bh, "\xD7\xA2\xCF\xFA");

	sheet_refresh(sht, 0, 0, W, H);
	return;
}

static void pw_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	(void) dummy;
	(void) arg;
	task->cons = 0;
	pw_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				int W, H, px, py, bx, bw, bh, gap, by, b, ry;
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				W = sht->bxsize;
				H = sht->bysize;
				px = W / 2 - 140;
				py = H / 2 - 90;
				bx = px + 40;
				bw = 200;
				bh = 32;
				gap = 12;
				by = py + 44;
				for (b = 0; b < 3; b++) {
					ry = by + b * (bh + gap);
					if (x >= bx && x < bx + bw && y >= ry && y < ry + bh) {
						if (b == 0) { kernel_shutdown(); }
						else if (b == 1) { kernel_reboot(); }
						else { user_logoff(); }
					}
				}
			} else if (msg == MSG_CLOSE) {
				/* �������رձ������ƹ���¼ */
			}
		}
	}
}

void ui_open_power(void)
{
	struct TASK *task;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	int w = 1024, h = 768;
	if (shtctl != 0) {
		w = shtctl->xsize;
		h = shtctl->ysize;
	}
	pw_sht = gui_open((int) &pw_task, "\xB9\xD8\xBB\xFA", w, h, 0, 0, &task);
	if (pw_sht != 0) {
		pw_sht->flags |= SHTF_NOCHROME;
		pw_sht->title[0] = 0;
		dwm_layer(pw_sht);
		sheet_slide(pw_sht, 0, 0);
		if (shtctl != 0) {
			sheet_updown(pw_sht, shtctl->top);
		}
	}
	return;
}

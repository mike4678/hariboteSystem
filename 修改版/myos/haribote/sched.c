/* sched.c : 计划任务（简化版 Task Scheduler）
 *
 * 任务结构：名称 / 命令 / 间隔秒 / 启用 / 上次运行时刻(tick10)
 * 存盘：FAT32 根目录 SCHED.DAT，行格式 name|cmd|every|enabled|last
 *
 * 命令只识别内核内置动作（不跑外部 shell）：
 *   beep            蜂鸣
 *   wall            切换下一张壁纸
 *   lock            锁定到登录界面
 *   svc on|off      启动/停止网络服务
 *   msg 文本        弹提示
 */
#include "bootpack.h"

#define SC_MAX		10
#define SCDAT		"SCHED.DAT"

struct SCTASK {
	char name[20];
	char cmd[28];
	int every;		/* 秒 */
	int enabled;
	int last;		/* tick10/100 */
	int used;
	int runs;
};

static struct SCTASK sc[SC_MAX];
static int sc_n = 0;
static int sc_tick = 0;

static void c_cpy(char *d, char *s, int max)
{
	int i = 0;
	while (s[i] != 0 && i < max - 1) {
		d[i] = s[i];
		i++;
	}
	d[i] = 0;
	return;
}

static int c_len(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static int c_atoi(char *s)
{
	int v = 0, i = 0;
	while (s[i] >= '0' && s[i] <= '9') {
		v = v * 10 + (s[i] - '0');
		i++;
	}
	return v;
}

static void c_itoa(char *b, int v)
{
	char t[12];
	int n = 0, i = 0;
	if (v <= 0) {
		b[0] = '0';
		b[1] = 0;
		return;
	}
	while (v > 0) {
		t[i++] = '0' + (v % 10);
		v /= 10;
	}
	while (i > 0) {
		b[n++] = t[--i];
	}
	b[n] = 0;
	return;
}

int sched_count(void)
{
	return sc_n;
}

char *sched_name(int i)
{
	if (i < 0 || i >= sc_n) {
		return "-";
	}
	return sc[i].name;
}

char *sched_cmd(int i)
{
	if (i < 0 || i >= sc_n) {
		return "-";
	}
	return sc[i].cmd;
}

int sched_every(int i)
{
	if (i < 0 || i >= sc_n) {
		return 0;
	}
	return sc[i].every;
}

int sched_enabled(int i)
{
	if (i < 0 || i >= sc_n) {
		return 0;
	}
	return sc[i].enabled;
}

int sched_last(int i)
{
	if (i < 0 || i >= sc_n) {
		return 0;
	}
	return sc[i].last;
}

void sched_save(void)
{
	char buf[512];
	char nb[12];
	int i, n = 0;

	buf[0] = 0;
	for (i = 0; i < sc_n; i++) {
		c_cpy(buf + n, sc[i].name, 20);
		n += c_len(buf + n);
		buf[n++] = '|';
		c_cpy(buf + n, sc[i].cmd, 28);
		n += c_len(buf + n);
		buf[n++] = '|';
		c_itoa(nb, sc[i].every);
		c_cpy(buf + n, nb, 12);
		n += c_len(buf + n);
		buf[n++] = '|';
		c_itoa(nb, sc[i].enabled);
		c_cpy(buf + n, nb, 12);
		n += c_len(buf + n);
		buf[n++] = '|';
		c_itoa(nb, sc[i].last);
		c_cpy(buf + n, nb, 12);
		n += c_len(buf + n);
		buf[n++] = '\n';
	}
	buf[n] = 0;
	if (f32_ok() == 0) {
		return;
	}
	f32_delete(SCDAT);
	f32_create(SCDAT, buf, (unsigned int) n);
	return;
}

int sched_add(char *name, char *cmd, int every)
{
	if (sc_n >= SC_MAX) {
		return -1;
	}
	c_cpy(sc[sc_n].name, name, 20);
	c_cpy(sc[sc_n].cmd, cmd, 28);
	sc[sc_n].every = every < 5 ? 5 : every;
	sc[sc_n].enabled = 1;
	sc[sc_n].last = 0;
	sc[sc_n].used = 1;
	sc[sc_n].runs = 0;
	sc_n++;
	sched_save();
	return sc_n - 1;
}

int sched_del(int i)
{
	int k;
	if (i < 0 || i >= sc_n) {
		return -1;
	}
	for (k = i; k < sc_n - 1; k++) {
		sc[k] = sc[k + 1];
	}
	sc_n--;
	sched_save();
	return 0;
}

int sched_enable(int i, int en)
{
	if (i < 0 || i >= sc_n) {
		return -1;
	}
	sc[i].enabled = en != 0 ? 1 : 0;
	sched_save();
	return 0;
}

int sched_init(void)
{
	int size = 0, i = 0, n, line = 0;
	unsigned char *p;
	char *s;
	char f[80];
	char t[16];

	sc_n = 0;
	if (f32_ok() != 0) {
		p = f32_readname(SCDAT, &size);
	} else {
		p = 0;
	}
	if (p != 0 && size > 0) {
		s = (char *) p;
		while (i < size && line < SC_MAX) {
			n = 0;
			while (i < size && s[i] != '\n' && n < 78) {
				f[n++] = s[i++];
			}
			f[n] = 0;
			if (i < size && s[i] == '\n') {
				i++;
			}
			if (n < 5) {
				continue;
			}
			/* name */
			n = 0;
			{
				int m = 0;
				while (f[m] != '|' && f[m] != 0 && n < 19) {
					sc[line].name[n++] = f[m++];
				}
				sc[line].name[n] = 0;
				if (f[m] != '|') {
					continue;
				}
				m++;
				n = 0;
				while (f[m] != '|' && f[m] != 0 && n < 27) {
					sc[line].cmd[n++] = f[m++];
				}
				sc[line].cmd[n] = 0;
				if (f[m] != '|') {
					continue;
				}
				m++;
				n = 0;
				while (f[m] != '|' && f[m] != 0 && n < 14) {
					t[n++] = f[m++];
				}
				t[n] = 0;
				sc[line].every = c_atoi(t);
				if (f[m] != '|') {
					continue;
				}
				m++;
				n = 0;
				while (f[m] != '|' && f[m] != 0 && n < 14) {
					t[n++] = f[m++];
				}
				t[n] = 0;
				sc[line].enabled = c_atoi(t);
									if (f[m] == '|') {
					m++;
					n = 0;
					while (f[m] != 0 && n < 14) {
						t[n++] = f[m++];
					}
					t[n] = 0;
					sc[line].last = c_atoi(t);
				}
			}
			sc[line].used = 1;
			sc[line].runs = 0;
			line++;
		}
		sc_n = line;
	}
	if (sc_n == 0) {
		sched_add("wall-rotate", "wall", 60);
		sched_add("beep-tick", "beep", 30);
		sc[1].enabled = 0;
		sched_save();
	}
	sc_tick = tick10_get() / 100;
	return sc_n;
}

/* 执行一个内置动作 */
static void sched_do(char *cmd)
{
	if (cmd[0] == 'b' && cmd[1] == 'e') {
		sound_beep(880, 40);
	} else if (cmd[0] == 'w' && cmd[1] == 'a') {
		desk_next_wall();
	} else if (cmd[0] == 'l' && cmd[1] == 'o') {
		user_logoff();
	} else if (cmd[0] == 's' && cmd[1] == 'v') {
		if (cmd[3] == 'o' && cmd[4] == 'n') {
			svc_start(0);
		} else if (cmd[3] == 'o' && cmd[4] == 'f') {
			svc_stop(0);
		}
	}
	return;
}

void sched_poll(void)
{
	int now, i;
	if (sc_n == 0) {
		return;
	}
	now = tick10_get() / 100;
	if (now == sc_tick) {
		return;
	}
	sc_tick = now;
	for (i = 0; i < sc_n; i++) {
		if (sc[i].enabled == 0 || sc[i].every <= 0) {
			continue;
		}
		if (now - sc[i].last >= sc[i].every) {
			sc[i].last = now;
			sc[i].runs++;
			sched_do(sc[i].cmd);
		}
	}
	return;
}

/* ===================================================================
 * 计划任务窗口
 * =================================================================== */
#define SCW_W	720
#define SCW_H	420
#define SCW_ROWH	28
#define SCW_TY	88

static void scw_row(struct SHEET *sht, int y, struct SCTASK *t, int sel)
{
	char b[16];
	int bg = gdi_rgb(255, 255, 255);
	if (sel != 0) {
		bg = gdi_rgb(208, 228, 248);
		boxfill8(sht->buf, sht->bxsize, (unsigned char) bg, 16, y, SCW_W - 17, y + SCW_ROWH - 1);
	}
	utxt(sht, 24, y + 6, gdi_rgb(0, 0, 0), bg, t->name);
	utxt(sht, 200, y + 6, gdi_rgb(40, 40, 40), bg, t->cmd);
	c_itoa(b, t->every);
	putfonts8_asc(sht->buf, sht->bxsize, 400, y + 6, gdi_rgb(40, 40, 40), b);
	utxt(sht, 470, y + 6, t->enabled ? gdi_rgb(26, 122, 26) : gdi_rgb(150, 150, 150), bg,
		t->enabled ? L_SCH_ON : L_SCH_OFF);
	if (t->last > 0) {
		c_itoa(b, t->last);
		putfonts8_asc(sht->buf, sht->bxsize, 570, y + 6, gdi_rgb(80, 80, 80), b);
	}
	return;
}

static void scw_draw(struct SHEET *sht, int sel, char *tip)
{
	struct GDIDC dc;
	int i, y;

	gdi_init(&dc, sht, 0, 0, SCW_W, SCW_H);
	gdi_brush(&dc, gdi_rgb(240, 240, 240));
	gdi_fillrect(&dc, 0, 24, SCW_W - 1, SCW_H - 1);

	utxt(sht, 16, 30, gdi_rgb(40, 40, 40), gdi_rgb(240, 240, 240), L_SCH_TITLE);
	gdi_brush(&dc, gdi_rgb(223, 232, 242));
	gdi_fillrect(&dc, 16, SCW_TY - 22, SCW_W - 17, SCW_TY - 4);
	utxt(sht, 24, SCW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_SCH_NAME);
	utxt(sht, 200, SCW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_SCH_CMD);
	utxt(sht, 400, SCW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_SCH_EVERY);
	utxt(sht, 470, SCW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_SVC_STATE);
	utxt(sht, 570, SCW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_SCH_LAST);

	y = SCW_TY;
	for (i = 0; i < sc_n; i++) {
		scw_row(sht, y, &sc[i], i == sel);
		y += SCW_ROWH;
	}
	if (sc_n == 0) {
		utxt(sht, 24, SCW_TY + 6, gdi_rgb(120, 120, 120), gdi_rgb(255, 255, 255), L_SCH_EMPTY);
	}

	if (tip != 0 && tip[0] != 0) {
		utxt(sht, 16, SCW_H - 34, gdi_rgb(42, 90, 154), gdi_rgb(240, 240, 240), tip);
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 0, 0, SCW_W, SCW_H);
	return;
}

static void scw_btn(struct SHEET *sht, int x, int y, int w, char *lbl)
{
	struct GDIDC dc;
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, gdi_rgb(230, 230, 230));
	gdi_fillrect(&dc, x, y, x + w - 1, y + 25);
	gdi_pen(&dc, gdi_rgb(255, 255, 255));
	gdi_line(&dc, x, y, x + w - 1, y);
	gdi_pen(&dc, gdi_rgb(144, 144, 144));
	gdi_line(&dc, x, y + 25, x + w - 1, y + 25);
	gdi_flush(&dc);
	utxt(sht, x + (w - cn_strwidth(lbl)) / 2, y + 5, gdi_rgb(0, 0, 0), gdi_rgb(230, 230, 230), lbl);
	return;
}

static void scw_buttons(struct SHEET *sht, int y)
{
	scw_btn(sht, 16, y, 110, L_SCH_NEW);
	scw_btn(sht, 132, y, 90, L_SCH_ENABLE);
	scw_btn(sht, 228, y, 90, L_SCH_DISABLE);
	scw_btn(sht, 324, y, 90, L_SCH_DELETE);
	scw_btn(sht, 420, y, 90, L_SVC_REFRESH);
	return;
}

void sched_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int sel = 0, msg, x, y, yb, i;
	(void) dummy; (void) arg;
	task->cons = 0;

	yb = SCW_TY + SC_MAX * SCW_ROWH + 10;
	scw_draw(sht, sel, L_SCH_HINT);
	scw_buttons(sht, yb);
	sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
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
				if (y >= SCW_TY && y < SCW_TY + sc_n * SCW_ROWH) {
					i = (y - SCW_TY) / SCW_ROWH;
					if (i >= 0 && i < sc_n) {
						sel = i;
					}
					scw_draw(sht, sel, L_SCH_HINT);
					scw_buttons(sht, yb);
					sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
					continue;
				}
				if (y >= yb && y <= yb + 26) {
					if (x >= 16 && x <= 126) {
						ui_open_schednew();
					} else if (x >= 132 && x <= 222) {
						sched_enable(sel, 1);
					} else if (x >= 228 && x <= 318) {
						sched_enable(sel, 0);
					} else if (x >= 324 && x <= 414) {
						sched_del(sel);
						if (sel >= sc_n && sel > 0) {
							sel--;
						}
					}
					scw_draw(sht, sel, L_SCH_HINT);
					scw_buttons(sht, yb);
					sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
					continue;
				}
			} else if (msg == 0x1048) {
				if (sel > 0) {
					sel--;
				}
				scw_draw(sht, sel, L_SCH_HINT);
				scw_buttons(sht, yb);
				sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
			} else if (msg == 0x1050) {
				if (sel + 1 < sc_n) {
					sel++;
				}
				scw_draw(sht, sel, L_SCH_HINT);
				scw_buttons(sht, yb);
				sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
			} else if (msg == 256 + ' ') {
				sched_enable(sel, sc[sel].enabled == 0);
				scw_draw(sht, sel, L_SCH_HINT);
				scw_buttons(sht, yb);
				sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
			} else if (msg == 256 + 'n') {
				ui_open_schednew();
				scw_draw(sht, sel, L_SCH_HINT);
				scw_buttons(sht, yb);
				sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_MENU_SCH);
				scw_draw(sht, sel, L_SCH_HINT);
				scw_buttons(sht, yb);
				sheet_refresh(sht, 0, yb, SCW_W, yb + 28);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_sched(void)
{
	struct TASK *task;
	gui_open((int) &sched_task, L_MENU_SCH, SCW_W, SCW_H, 0, 0, &task);
	return;
}

/* ===================================================================
 * 新建计划任务窗口
 * =================================================================== */
#define SN_W	440
#define SN_H	270

struct SNEW {
	struct SHEET *sht;
	int field;		/* 0 名称 1 命令 2 间隔 */
	char name[20];
	int nl;
	char cmd[28];
	int cl;
	char ev[8];
	int el;
	char tip[40];
};

static void snew_draw(struct SNEW *d)
{
	struct SHEET *sht = d->sht;
	struct GDIDC dc;

	gdi_init(&dc, sht, 0, 0, SN_W, SN_H);
	gdi_brush(&dc, gdi_rgb(240, 240, 240));
	gdi_fillrect(&dc, 0, 24, SN_W - 1, SN_H - 1);

	utxt(sht, 20, 34, gdi_rgb(0, 0, 0), gdi_rgb(240, 240, 240), L_SCH_NAME);
	/* 名称框 */
	gdi_brush(&dc, gdi_rgb(255, 255, 255));
	gdi_fillrect(&dc, 20, 54, SN_W - 21, 79);
	gdi_pen(&dc, d->field == 0 ? gdi_rgb(42, 106, 176) : gdi_rgb(154, 154, 154));
	gdi_rect(&dc, 20, 54, SN_W - 21, 79);
	gdi_flush(&dc);
	putfonts8_asc_sht(sht, 26, 59, gdi_rgb(0, 0, 0), gdi_rgb(255, 255, 255), d->name, d->nl);

	utxt(sht, 20, 88, gdi_rgb(0, 0, 0), gdi_rgb(240, 240, 240), L_SCH_CMD);
	{
		struct GDIDC d2;
		gdi_init(&d2, sht, 0, 0, SN_W, SN_H);
		gdi_brush(&d2, gdi_rgb(255, 255, 255));
		gdi_fillrect(&d2, 20, 108, SN_W - 21, 133);
		gdi_pen(&d2, d->field == 1 ? gdi_rgb(42, 106, 176) : gdi_rgb(154, 154, 154));
		gdi_rect(&d2, 20, 108, SN_W - 21, 133);
		gdi_flush(&d2);
	}
	putfonts8_asc_sht(sht, 26, 113, gdi_rgb(0, 0, 0), gdi_rgb(255, 255, 255), d->cmd, d->cl);

	utxt(sht, 20, 142, gdi_rgb(0, 0, 0), gdi_rgb(240, 240, 240), L_SCH_EVERY);
	{
		struct GDIDC d3;
		gdi_init(&d3, sht, 0, 0, SN_W, SN_H);
		gdi_brush(&d3, gdi_rgb(255, 255, 255));
		gdi_fillrect(&d3, 20, 162, 120, 187);
		gdi_pen(&d3, d->field == 2 ? gdi_rgb(42, 106, 176) : gdi_rgb(154, 154, 154));
		gdi_rect(&d3, 20, 162, 120, 187);
		gdi_flush(&d3);
	}
	putfonts8_asc_sht(sht, 26, 167, gdi_rgb(0, 0, 0), gdi_rgb(255, 255, 255), d->ev, d->el);

	if (d->tip[0] != 0) {
		utxt(sht, 20, 196, gdi_rgb(192, 32, 32), gdi_rgb(240, 240, 240), d->tip);
	}
	sheet_refresh(sht, 0, 0, SN_W, SN_H);
	return;
}

void snew_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct SNEW d;
	int msg, i;
	(void) dummy; (void) arg;

	d.sht = sht;
	d.field = 0;
	c_cpy(d.name, "task1", 20);
	d.nl = 5;
	c_cpy(d.cmd, "wall", 28);
	d.cl = 4;
	c_cpy(d.ev, "60", 8);
	d.el = 2;
	d.tip[0] = 0;
	task->cons = 0;

	snew_draw(&d);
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
				i = fifo32_get(&task->fifo);
				i = fifo32_get(&task->fifo);
				io_sti();
				snew_draw(&d);
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (i == 9) {
					d.field = (d.field + 1) % 3;
				} else if (i == 0x1b) {
					gui_close_self(sht);
					return;
				} else if (i == 8) {
					if (d.field == 0 && d.nl > 0) { d.nl--; }
					if (d.field == 1 && d.cl > 0) { d.cl--; }
					if (d.field == 2 && d.el > 0) { d.el--; }
				} else if (i == 13) {
					if (d.field < 2) {
						d.field++;
					} else {
						d.name[d.nl] = 0;
						d.cmd[d.cl] = 0;
						d.ev[d.el] = 0;
						if (d.nl == 0 || d.cl == 0) {
							c_cpy(d.tip, "name/cmd required", 40);
						} else {
							sched_add(d.name, d.cmd, c_atoi(d.ev));
							gui_close_self(sht);
							return;
						}
					}
				} else if (i >= 0x20) {
					if (d.field == 0 && d.nl < 18) { d.name[d.nl++] = (char) i; }
					if (d.field == 1 && d.cl < 26) { d.cmd[d.cl++] = (char) i; }
					if (d.field == 2 && d.el < 6 && i >= '0' && i <= '9') { d.ev[d.el++] = (char) i; }
				}
				snew_draw(&d);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_schednew(void)
{
	struct TASK *task;
	gui_open((int) &snew_task, L_SCH_NEWT, SN_W, SN_H, 0, 0, &task);
	return;
}

/* svc.c : 服务管理器（Windows 服务控制管理器简化版）
 *
 * 每个服务有：名称、描述、运行状态、启动类型（自动/手动/禁用）。
 * 状态保存到 FAT32 根目录 SERVICES.DAT：
 *   name|state|starttype
 */
#include "bootpack.h"

#define SVC_MAX		10
#define SDAT		"SERVICES.DAT"

#define ST_STOPPED	0
#define ST_RUNNING	1

#define ST_AUTO		0
#define ST_MANUAL	1
#define ST_DISABLE	2

struct SERVICE {
	char name[20];
	char desc[48];
	char cmd[20];		/* 关联的命令/模块，供启动时调用 */
	int state;
	int starttype;
	int used;
	int hits;		/* 被启动过几次 */
};

static struct SERVICE svc[SVC_MAX];
static int svc_n = 0;

static void s_cpy(char *d, char *s, int max)
{
	int i = 0;
	while (s[i] != 0 && i < max - 1) {
		d[i] = s[i];
		i++;
	}
	d[i] = 0;
	return;
}

static int s_eq(char *a, char *b)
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

static int s_atoi(char *s)
{
	int v = 0, i = 0;
	while (s[i] >= '0' && s[i] <= '9') {
		v = v * 10 + (s[i] - '0');
		i++;
	}
	return v;
}

static void s_add(char *name, char *desc, char *cmd, int st)
{
	if (svc_n >= SVC_MAX) {
		return;
	}
	s_cpy(svc[svc_n].name, name, 20);
	s_cpy(svc[svc_n].desc, desc, 48);
	s_cpy(svc[svc_n].cmd, cmd, 20);
	svc[svc_n].state = ST_STOPPED;
	svc[svc_n].starttype = st;
	svc[svc_n].used = 1;
	svc[svc_n].hits = 0;
	svc_n++;
	return;
}

int svc_count(void)
{
	return svc_n;
}

char *svc_name(int i)
{
	if (i < 0 || i >= svc_n) {
		return "-";
	}
	return svc[i].name;
}

char *svc_desc(int i)
{
	if (i < 0 || i >= svc_n) {
		return "-";
	}
	return svc[i].desc;
}

int svc_state(int i)
{
	if (i < 0 || i >= svc_n) {
		return 0;
	}
	return svc[i].state;
}

int svc_starttype(int i)
{
	if (i < 0 || i >= svc_n) {
		return 0;
	}
	return svc[i].starttype;
}

int svc_start(int i)
{
	if (i < 0 || i >= svc_n) {
		return -1;
	}
	if (svc[i].starttype == ST_DISABLE) {
		return -2;		/* 被禁用，无法启动 */
	}
	svc[i].state = ST_RUNNING;
	svc[i].hits++;
	return 0;
}

int svc_stop(int i)
{
	if (i < 0 || i >= svc_n) {
		return -1;
	}
	svc[i].state = ST_STOPPED;
	return 0;
}

int svc_set_auto(int i, int auto_start)
{
	if (i < 0 || i >= svc_n) {
		return -1;
	}
	svc[i].starttype = auto_start;
	return 0;
}

int svc_running(char *name)
{
	int i;
	for (i = 0; i < svc_n; i++) {
		if (s_eq(svc[i].name, name)) {
			return svc[i].state == ST_RUNNING;
		}
	}
	return 0;
}

void svc_save(void)
{
	char buf[512];
	char nb[8];
	int i, n = 0;

	buf[0] = 0;
	for (i = 0; i < svc_n; i++) {
		s_cpy(buf + n, svc[i].name, 20);
		while (buf[n] != 0) {
			n++;
		}
		buf[n++] = '|';
		buf[n++] = '0' + svc[i].state;
		buf[n++] = '|';
		buf[n++] = '0' + svc[i].starttype;
		buf[n++] = '\n';
	}
	buf[n] = 0;
	if (f32_ok() == 0) {
		return;
	}
	f32_delete(SDAT);
	f32_create(SDAT, buf, (unsigned int) n);
		return;
}

int svc_init(void)
{
	int defs[8] = {ST_AUTO, ST_AUTO, ST_MANUAL, ST_MANUAL, ST_MANUAL, ST_AUTO, ST_AUTO, ST_DISABLE};
	int i, size = 0, n, line;
	unsigned char *p;
	char *s;
	char f[32];

	svc_n = 0;
	s_add("NetSvc", L_SVC_D_NET, "net", defs[0]);
	s_add("TimeSvc", L_SVC_D_TIME, "time", defs[1]);
	s_add("FtpSvc", L_SVC_D_FTP, "ftp", defs[2]);
	s_add("SshSvc", L_SVC_D_SSH, "ssh", defs[3]);
	s_add("SmbSvc", L_SVC_D_SMB, "smb", defs[4]);
	s_add("AudioSvc", L_SVC_D_AUDIO, "sound", defs[5]);
	s_add("SchedSvc", L_SVC_D_SCHED, "sched", defs[6]);
	s_add("PrintSvc", L_SVC_D_PRINT, "print", defs[7]);

	/* 读回上次配置 */
	if (f32_ok() == 0) {
		return svc_n;
	}
	p = f32_readname(SDAT, &size);
	if (p == 0 || size <= 0) {
		svc_save();
		return svc_n;
	}
	s = (char *) p;
	i = 0;
	line = 0;
	while (i < size && line < SVC_MAX) {
		n = 0;
		while (i < size && s[i] != '\n' && n < 30) {
			f[n++] = s[i++];
		}
		f[n] = 0;
		if (i < size && s[i] == '\n') {
			i++;
		}
		if (n < 3) {
			continue;
		}
		/* name|state|type */
		for (n = 0; n < svc_n; n++) {
			int k = 0, m = 0;
			char nm[24];
			while (f[m] != '|' && f[m] != 0 && k < 23) {
				nm[k++] = f[m++];
			}
			nm[k] = 0;
			if (s_eq(nm, svc[n].name) && f[m] == '|') {
				svc[n].state = f[m + 1] - '0';
				svc[n].starttype = f[m + 3] - '0';
				break;
			}
		}
		line++;
	}
	/* 自动启动的服务真正跑起来 */
	for (i = 0; i < svc_n; i++) {
		if (svc[i].starttype == ST_AUTO) {
			svc[i].state = ST_RUNNING;
		}
	}
	svc_save();
	return svc_n;
}

/* ===================================================================
 * 服务窗口
 * =================================================================== */
#define SV_W	720
#define SV_H	430
#define SV_ROWH	30
#define SV_ROWN	8
#define SV_TY	80

static void svc_row(struct SHEET *sht, int y, struct SERVICE *v, int sel)
{
	int bg = gdi_rgb(255, 255, 255);
	if (sel != 0) {
		bg = gdi_rgb(208, 228, 248);
		boxfill8(sht->buf, sht->bxsize, (unsigned char) bg, 16, y, SV_W - 17, y + SV_ROWH - 1);
	}
	utxt(sht, 24, y + 7, gdi_rgb(0, 0, 0), bg, v->name);
	utxt(sht, 170, y + 7, gdi_rgb(64, 64, 64), bg, v->desc);
	utxt(sht, 470, y + 7, v->state == ST_RUNNING ? gdi_rgb(26, 122, 26) : gdi_rgb(160, 32, 32), bg,
		v->state == ST_RUNNING ? L_SVC_RUNNING : L_SVC_STOPPED);
	if (v->starttype == ST_AUTO) {
		utxt(sht, 570, y + 7, gdi_rgb(26, 74, 138), bg, L_SVC_AUTO);
	} else if (v->starttype == ST_MANUAL) {
		utxt(sht, 570, y + 7, gdi_rgb(64, 64, 64), bg, L_SVC_MANUAL);
	} else {
		utxt(sht, 570, y + 7, gdi_rgb(144, 144, 144), bg, L_SVC_DISABLED);
	}
	return;
}

/* 底部按钮行：启动 / 停止 / 自动 / 手动 / 禁用 */
static void svc_buttons(struct SHEET *sht, int y)
{
	char *lbl[5];
	int i, x;

	lbl[0] = L_SVC_START;
	lbl[1] = L_SVC_STOP;
	lbl[2] = L_SVC_AUTO;
	lbl[3] = L_SVC_MANUAL;
	lbl[4] = L_SVC_DISABLED;
	for (i = 0; i < 5; i++) {
		x = 16 + i * 96;
		boxfill8(sht->buf, sht->bxsize, (unsigned char) gdi_rgb(236,236,236), x, y, x + 89, y + 27);
		boxfill8(sht->buf, sht->bxsize, (unsigned char) gdi_rgb(160,160,160), x, y + 26, x + 89, y + 27);
		boxfill8(sht->buf, sht->bxsize, (unsigned char) gdi_rgb(255,255,255), x, y, x + 89, y);
		utxt(sht, x + (90 - cn_strwidth(lbl[i])) / 2, y + 6, gdi_rgb(32,32,32), gdi_rgb(236,236,236), lbl[i]);
	}
	return;
}

static void svc_draw(struct SHEET *sht, int sel, char *tip){
	struct GDIDC dc;
	int i, y;

	gdi_init(&dc, sht, 0, 0, SV_W, SV_H);
	gdi_brush(&dc, gdi_rgb(240,240,240));
	gdi_fillrect(&dc, 0, 24, SV_W - 1, SV_H - 1);

	utxt(sht, 16, 30, gdi_rgb(42,42,42), gdi_rgb(240,240,240), L_SVC_TITLE);
	/* 表头 */
	gdi_brush(&dc, gdi_rgb(223,232,242));
	gdi_fillrect(&dc, 16, SV_TY - 24, SV_W - 17, SV_TY - 4);
	utxt(sht, 24, SV_TY - 20, gdi_rgb(32,48,64), gdi_rgb(223,232,242), L_SVC_NAME);
	utxt(sht, 170, SV_TY - 20, gdi_rgb(32,48,64), gdi_rgb(223,232,242), L_SVC_DESC);
	utxt(sht, 470, SV_TY - 20, gdi_rgb(32,48,64), gdi_rgb(223,232,242), L_SVC_STATE);
	utxt(sht, 570, SV_TY - 20, gdi_rgb(32,48,64), gdi_rgb(223,232,242), L_SVC_STARTTYPE);

	/* 列表 */
	y = SV_TY;
	for (i = 0; i < SV_ROWN; i++) {
		if (i >= svc_n) {
			break;
		}
		svc_row(sht, y, &svc[i], i == sel);
		y += SV_ROWH;
	}

	gdi_brush(&dc, gdi_rgb(240,240,240));
	gdi_fillrect(&dc, 0, y + 4, SV_W - 1, SV_H - 1);
	if (tip != 0 && tip[0] != 0) {
		utxt(sht, 16, y + 40, gdi_rgb(42,90,154), gdi_rgb(240,240,240), tip);
	}
	gdi_flush(&dc);
	svc_buttons(sht, SV_TY + svc_n * SV_ROWH + 10);	/* 按钮要在底色之后画 */
	sheet_refresh(sht, 0, 0, SV_W, SV_H);
	return;
}

void svc_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct GDIDC dc;
	int sel = 0, msg, x, y, i, yb, m;
	(void) dummy; (void) arg;
	task->cons = 0;

	svc_draw(sht, sel, L_SVC_HINT);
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
				yb = SV_TY + svc_n * SV_ROWH + 10;
				if (y >= SV_TY && y < SV_TY + svc_n * SV_ROWH && x >= 16) {
					i = (y - SV_TY) / SV_ROWH;
					if (i >= 0 && i < svc_n) {
						sel = i;
					}
					svc_draw(sht, sel, L_SVC_HINT);
					continue;
				}
				if (y >= yb && y <= yb + 28) {
					if (x >= 16 && x <= 106) {
						m = svc_start(sel);
						if (m == -2) {
							svc_draw(sht, sel, L_SVC_CANNOT);
						} else {
							svc_save();
							svc_draw(sht, sel, L_SVC_HINT);
						}
						continue;
					} else if (x >= 112 && x <= 202) {
						svc_stop(sel);
						svc_save();
						svc_draw(sht, sel, L_SVC_HINT);
						continue;
					} else if (x >= 208 && x <= 298) {
						svc[sel].starttype = ST_AUTO;
						svc_save();
						svc_draw(sht, sel, L_SVC_HINT);
						continue;
					} else if (x >= 304 && x <= 394) {
						svc[sel].starttype = ST_MANUAL;
						svc_save();
						svc_draw(sht, sel, L_SVC_HINT);
						continue;
					} else if (x >= 400 && x <= 490) {
						svc[sel].starttype = ST_DISABLE;
						svc[sel].state = ST_STOPPED;
						svc_save();
						svc_draw(sht, sel, L_SVC_HINT);
						continue;
					}
				}
			} else if (msg == 0x1048) {
				if (sel > 0) {
					sel--;
				}
				svc_draw(sht, sel, L_SVC_HINT);
			} else if (msg == 0x1050) {
				if (sel + 1 < svc_n) {
					sel++;
				}
				svc_draw(sht, sel, L_SVC_HINT);
			} else if (msg == 256 + 13) {
				if (svc[sel].state == ST_RUNNING) {
					svc_stop(sel);
				} else {
					svc_start(sel);
				}
				svc_save();
				svc_draw(sht, sel, L_SVC_HINT);
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_MENU_SVC);
				svc_draw(sht, sel, L_SVC_HINT);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_services(void)
{
	struct TASK *task;
	gui_open((int) &svc_task, L_MENU_SVC, SV_W, SV_H, 0, 0, &task);
	return;
}


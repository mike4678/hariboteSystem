/* tm2.c : Windows 风格任务管理器（v11）
 *
 * 4 个选项卡：
 *   进程   —— 列出所有任务（PID / 名称 / 优先级 / 状态 / 类型），可结束任务
 *   性能   —— CPU 使用率（折线）、内存、磁盘使用率与磁盘信息、网卡收发流量
 *   启动   —— 启动项（自动启动的服务）列表，可启用/禁用
 *   用户   —— 登录用户与本机账户，可注销/切换用户
 */
#include "bootpack.h"

#define T2_W		740
#define T2_H		486
#define T2_TABY		30
#define T2_TABW		104
#define T2_TABH		24
#define T2_CY		60

/* bottom button bar geometry (uilib UI_BUTTON) */
#define BTN_Y		(T2_H - 28)
#define BTN_H		25
#define BTN_W		88
#define BTN_END_X	12
#define BTN_REF_X	106
#define BTN_ACT1_X	200
#define BTN_ACT2_X	294

#define B_END		0
#define B_REFRESH	1
#define B_ACT1		2
#define B_ACT2		3

#define T2_TAB_PROC	0
#define T2_TAB_PERF	1
#define T2_TAB_START	2
#define T2_TAB_USER	3
#define T2_TABS		4

static int t2_tab = T2_TAB_PROC;
static int t2_sel = 0;
static int t2_usersel = 0;
static struct UI_BUTTON t2_b[4];
static int cpu_hist[64];
static int cpu_n = 0;
static int cpu_peak = 0;
static int cpu_lastloop = 0;
static unsigned int rx_last = 0, tx_last = 0;
static int rx_rate = 0, tx_rate = 0;
static unsigned int rd_last = 0, wr_last = 0;
static int rd_rate = 0, wr_rate = 0;
static char *t2_tabname(int i)
{
	if (i == T2_TAB_PROC) {
		return L_TM_TAB_PROC;
	}
	if (i == T2_TAB_PERF) {
		return L_TM_TAB_PERF;
	}
	if (i == T2_TAB_START) {
		return L_TM_TAB_START;
	}
	return L_TM_TAB_USER;
}

/* ---------- 字符串工具 ---------- */
static int ulen(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static void uhnum(char *b, int v)
{
	char t[12];
	int n = 0, i = 0;
	if (v == 0) {
		b[0] = '0';
		b[1] = 0;
		return;
	}
	if (v < 0) {
		b[n++] = '-';
		v = -v;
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

/* format an integer plus an optional suffix into a *cleared* buffer:
 * uhnum only writes the digits it produces, so reusing one buffer for a
 * shorter value left the previous tail in place ("0%0%") */
static void unum_s(char *b, int v, char sfx)
{
	int i, n;

	for (i = 0; i < 15; i++) {
		b[i] = 0;
	}
	uhnum(b, v);
	if (sfx != 0) {
		n = ulen(b);
		b[n] = sfx;
		b[n + 1] = 0;
	}
	return;
}

/* fill a rectangle through gdi: boxfill8 takes an 8bpp palette index and
 * the sheets are 32bpp, so casting gdi_rgb() to unsigned char painted a
 * bogus palette colour (blue bands / blue selection rows) */
static void ufill(struct SHEET *sht, int x0, int y0, int x1, int y1, int col)
{
	struct GDIDC dc;

	gdi_init(&dc, sht, 0, 0, T2_W, T2_H);
	gdi_brush(&dc, col);
	gdi_fillrect(&dc, x0, y0, x1, y1);
	gdi_flush(&dc);
	return;
}

/* d = d + a + c */
static void ucat2(char *d, char *a, char *c)
{
	int n = 0, i = 0;
	while (d[n] != 0) {
		n++;
	}
	while (a[i] != 0) {
		d[n++] = a[i++];
	}
	i = 0;
	while (c[i] != 0) {
		d[n++] = c[i++];
	}
	d[n] = 0;
	return;
}

/* ---------- 采样 ---------- */
int tm2_cpu_usage(void)
{
	int pct;
	pct = cpustat_total_pct();
	if (pct < 0) {
		pct = 0;
	}
	if (pct > 100) {
		pct = 100;
	}
	if (cpu_n >= 64) {
		cpu_n = 0;
	}
	cpu_hist[cpu_n++] = pct;
	cpu_lastloop = g_loop_cnt;
	return pct;
}

int tm2_mem_total(void)
{
	return (int) mem_total_kb();
}

int tm2_mem_used(void)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	return (int) (memman_total(memman) / 1024);
}

/* ---------- 绘制工具 ---------- */
static void t2_bar(struct SHEET *sht, int x, int y, int w, int h, int pct)
{
	struct GDIDC dc;
	int i, fw;
	if (pct < 0) {
		pct = 0;
	}
	if (pct > 100) {
		pct = 100;
	}
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, gdi_rgb(230, 236, 240));
	gdi_fillrect(&dc, x, y, x + w - 1, y + h - 1);
	gdi_pen(&dc, gdi_rgb(150, 160, 170));
	gdi_rect(&dc, x, y, x + w - 1, y + h - 1);
	fw = (w - 2) * pct / 100;
	for (i = 0; i < fw; i++) {
		int c;
		if (pct < 60) {
			c = gdi_rgb(60 + i * 160 / (w + 1), 180, 90);
		} else if (pct < 85) {
			c = gdi_rgb(230, 190, 60);
		} else {
			c = gdi_rgb(220, 70, 60);
		}
		gdi_brush(&dc, c);
		gdi_fillrect(&dc, x + 1 + i, y + 1, x + 1 + i, y + h - 2);
	}
	gdi_flush(&dc);
	return;
}

static void t2_hdr(struct SHEET *sht, int y, char *a, char *b, char *c, char *d)
{
	ufill(sht, 16, y, T2_W - 17, y + 19, gdi_rgb(223, 232, 242));
	utxt(sht, 22, y + 2, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), a);
	utxt(sht, 130, y + 2, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), b);
	utxt(sht, 330, y + 2, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), c);
	utxt(sht, 430, y + 2, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), d);
	return;
}

/* ---------- 进程页 ---------- */
static int t2_proc_row(int n, int *pid, char **name, int *prio, int *state, int *user, int *prot, char **cmd, int *ppid)
{
	struct TASKCTL *tc = taskctl;
	int i, k = 0;
	for (i = 0; i < MAX_TASKS; i++) {
		if (tc->tasks0[i].flags == 0) {
			continue;
		}
		if (k == n) {
			*pid = i;
			*name = tc->tasks0[i].name;
			*prio = tc->tasks0[i].priority;
			*state = tc->tasks0[i].flags;
			*user = tc->tasks0[i].tss.ss0;
			*prot = task_is_protected(&tc->tasks0[i]);
			*cmd = tc->tasks0[i].cmdline;
			*ppid = tc->tasks0[i].parent_pid;
			return 1;
		}
		k++;
	}
	return 0;
}

static int t2_sel_protected(void)
{
	int pid, prio, state, user, prot, ppid;
	char *nm, *cmd;
	if (t2_proc_row(t2_sel, &pid, &nm, &prio, &state, &user, &prot, &cmd, &ppid) == 0) {
		return 0;
	}
	return prot;
}

static void t2_draw_proc(struct SHEET *sht, int sel)
{
	int i, y, pid, prio, state, user, prot, ppid, row = 0, cpup, ccol;
	char *nm, *cmd;
	char b[16], pre[4];
	int hbg = gdi_rgb(223, 232, 242);
	int sbg = gdi_rgb(255, 255, 255);

	/* 表头 */
	ufill(sht, 16, T2_CY, T2_W - 17, T2_CY + 19, hbg);
	utxt(sht, 22, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, "PID");
	utxt(sht, 64, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, "PPID");
	utxt(sht, 100, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, L_TM_TASKNAME);
	utxt(sht, 240, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, "CPU%");
	utxt(sht, 296, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, L_TM_PRIO);
	utxt(sht, 352, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, L_SVC_STATE);
	utxt(sht, 424, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, "Type");
	utxt(sht, 500, T2_CY + 2, gdi_rgb(32, 48, 64), hbg, "Command");

	y = T2_CY + 22;
	for (i = 0; i < 12; i++) {
		if (t2_proc_row(i, &pid, &nm, &prio, &state, &user, &prot, &cmd, &ppid) == 0) {
			break;
		}
		sbg = i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255);
		if (i == sel) {
			ufill(sht, 16, y, T2_W - 17, y + 21, gdi_rgb(208, 228, 248));
		}
		unum_s(b, pid, 0);
		putfonts8_asc(sht->buf, sht->bxsize, 22, y + 2, gdi_rgb(40, 40, 40), b);
		if (ppid < 0) {
			utxt(sht, 64, y + 2, gdi_rgb(110, 110, 110), sbg, "-");
		} else {
			unum_s(b, ppid, 0);
			putfonts8_asc(sht->buf, sht->bxsize, 64, y + 2, gdi_rgb(40, 40, 40), b);
		}
		if (prot) {
			pre[0] = 0xa1; pre[1] = 0xf4; pre[2] = ' '; pre[3] = 0;
			utxt(sht, 100, y + 2, gdi_rgb(110, 110, 110), sbg, pre);
			utxt(sht, 116, y + 2, gdi_rgb(110, 110, 110), sbg, nm);
		} else if (nm == 0 || nm[0] == 0) {
			utxt(sht, 100, y + 2, gdi_rgb(120, 120, 120), sbg, "Idle");
		} else {
			utxt(sht, 100, y + 2, gdi_rgb(0, 0, 0), sbg, nm);
		}
		/* cpu% of this process over the last sample window */
		cpup = cpustat_task_pct(pid);
		unum_s(b, cpup, '%');
		ccol = (cpup >= 60) ? gdi_rgb(198, 48, 38) :
			((cpup >= 25) ? gdi_rgb(190, 130, 20) : gdi_rgb(70, 70, 70));
		putfonts8_asc(sht->buf, sht->bxsize, 240, y + 2, ccol, b);
		unum_s(b, prio, 0);
		putfonts8_asc(sht->buf, sht->bxsize, 296, y + 2, gdi_rgb(40, 40, 40), b);
		if (state == 2) {
			utxt(sht, 352, y + 2, gdi_rgb(26, 122, 26), sbg, L_TM_RUN);
		} else {
			utxt(sht, 352, y + 2, gdi_rgb(130, 130, 130), sbg, L_TM_SLEEP);
		}
		if (user != 0) {
			utxt(sht, 424, y + 2, gdi_rgb(42, 90, 154), sbg, "USER");
		} else {
			utxt(sht, 424, y + 2, gdi_rgb(100, 100, 100), sbg, "KERNEL");
		}
		if (cmd != 0 && cmd[0] != 0) {
			utxt(sht, 500, y + 2, gdi_rgb(110, 110, 110), sbg, cmd);
		}
		y += 22;
		row++;
	}
	(void) row;
	return;
}

/* one gauge per logical cpu: box + fill bar + number, 7 per row */
static void t2_draw_percpu(struct SHEET *sht)
{
	struct GDIDC dc;
	int n, i, x, y, p, bw, tc;
	char b[16], b2[16];

	n = cpustat_ncpu();
	if (n > 14) {
		n = 14;
	}
	gdi_init(&dc, sht, 0, 0, T2_W, T2_H);
	utxt(sht, 24, T2_CY + 292, gdi_rgb(32, 48, 64), gdi_rgb(255, 255, 255), "CPU CORES");
	for (i = 0; i < n; i++) {
		x = 24 + (i % 7) * 96;
		y = T2_CY + 310 + (i / 7) * 52;
		/* frame + white body.  boxfill8 takes an 8bpp palette index, the
		 * sheet is 32bpp, so the old code painted garbage colors here;
		 * everything goes through gdi now */
		gdi_brush(&dc, gdi_rgb(255, 255, 255));
		gdi_pen(&dc, gdi_rgb(150, 160, 170));
		gdi_fillrect(&dc, x, y, x + 89, y + 43);
		gdi_rect(&dc, x, y, x + 89, y + 43);
		b[0] = 'C'; b[1] = 'P'; b[2] = 'U';
		uhnum(b + 3, i);
		p = cpustat_cpu_pct(i);
		if (p < 0) {
			gdi_text(&dc, x + 5, y + 3, gdi_rgb(150, 150, 150), -1, b);
			gdi_text(&dc, x + 5, y + 23, gdi_rgb(160, 160, 160), -1, "offline");
			continue;
		}
		gdi_text(&dc, x + 5, y + 3, gdi_rgb(50, 50, 50), -1, b);
		/* bar trough, fill from the left, percentage printed in it */
		gdi_brush(&dc, gdi_rgb(232, 236, 241));
		gdi_fillrect(&dc, x + 4, y + 22, x + 85, y + 41);
		if (p > 0) {
			bw = 81 * p / 100;
			if (bw < 2) {
				bw = 2;
			}
			gdi_brush(&dc, (p >= 70) ? gdi_rgb(206, 104, 96) :
				((p >= 35) ? gdi_rgb(224, 184, 104) : gdi_rgb(120, 190, 140)));
			gdi_fillrect(&dc, x + 4, y + 22, x + 4 + bw, y + 41);
		}
		unum_s(b2, p, '%');
		tc = (p >= 70) ? gdi_rgb(255, 255, 255) : gdi_rgb(30, 30, 30);
		gdi_text(&dc, x + 6, y + 24, tc, -1, b2);
	}
	return;
}

/* ---------- perf page ---------- */
static void t2_draw_perf(struct SHEET *sht)
{
	struct GDIDC dc;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned int st[4];
	int cpup, memtot, memfree, memused, pct, disktot, diskfree, diskpct;
	int gx, gy, gw, gh, i, x0, y0;
	char b[32], b2[32];

	gdi_init(&dc, sht, 0, 0, T2_W, T2_H);
	gdi_brush(&dc, gdi_rgb(255, 255, 255));
	gdi_fillrect(&dc, 16, T2_CY, T2_W - 17, T2_H - 34);

	cpup = cpustat_total_pct();

	/* CPU 区 */
	utxt(sht, 24, T2_CY + 6, gdi_rgb(32, 48, 64), gdi_rgb(255, 255, 255), L_TM_CPUPERF);
	gx = 24;
	gy = T2_CY + 28;
	gw = 340;
	gh = 90;
	gdi_pen(&dc, gdi_rgb(120, 140, 160));
	gdi_brush(&dc, gdi_rgb(245, 248, 250));
	gdi_fillrect(&dc, gx, gy, gx + gw - 1, gy + gh - 1);
	gdi_rect(&dc, gx, gy, gx + gw - 1, gy + gh - 1);
	for (i = 1; i < 4; i++) {
		gdi_pen(&dc, gdi_rgb(225, 232, 238));
		gdi_line(&dc, gx + 1, gy + gh * i / 4, gx + gw - 2, gy + gh * i / 4);
	}
	/* 折线 */
	if (cpu_n >= 2) {
		int lx = gx;
		for (i = 1; i < cpu_n; i++) {
			x0 = lx + 1 + (gw - 3) * (i - 1) / 63;
			y0 = gy + gh - 2 - (gh - 4) * cpu_hist[i - 1] / 100;
			gdi_pen(&dc, gdi_rgb(40, 120, 200));
			gdi_line(&dc, x0, y0, lx + 1 + (gw - 3) * i / 63, gy + gh - 2 - (gh - 4) * cpu_hist[i] / 100);
		}
	}
	/* 大号百分比 */
	uhnum(b, cpup);
	putfonts8_asc(sht->buf, sht->bxsize, 384, T2_CY + 40, gdi_rgb(40, 120, 200), b);
	putfonts8_asc(sht->buf, sht->bxsize, 384 + 8 * ulen(b), T2_CY + 40, gdi_rgb(40, 120, 200), "%");
	utxt(sht, 384, T2_CY + 70, gdi_rgb(90, 90, 90), gdi_rgb(255, 255, 255), L_TM_CPU);

	/* 内存 */
	memtot = tm2_mem_total();
	memfree = (int) (memman_total(memman) / 1024);
	memused = memtot - memfree;
	if (memused < 0) {
		memused = 0;
	}
	pct = memtot > 0 ? memused * 100 / memtot : 0;
	utxt(sht, 24, T2_CY + 130, gdi_rgb(32, 48, 64), gdi_rgb(255, 255, 255), L_TM_PHYS);
	t2_bar(sht, 24, T2_CY + 150, 300, 14, pct);
	uhnum(b, memused / 1024);
	putfonts8_asc(sht->buf, sht->bxsize, 336, T2_CY + 150, gdi_rgb(40, 40, 40), b);
	putfonts8_asc(sht->buf, sht->bxsize, 336 + 8 * ulen(b), T2_CY + 150, gdi_rgb(40, 40, 40), "/");
	uhnum(b2, memfree / 1024);
	putfonts8_asc(sht->buf, sht->bxsize, 336 + 8 * ulen(b) + 8, T2_CY + 150, gdi_rgb(40, 40, 40), b2);
	putfonts8_asc(sht->buf, sht->bxsize, 336 + 8 * ulen(b) + 8 + 8 * ulen(b2), T2_CY + 150, gdi_rgb(40, 40, 40), "MB");

	/* 磁盘 */
	f32_stat(st);
	disktot = st[2];
	diskfree = st[1];
	diskpct = disktot > 0 ? (disktot - diskfree) * 100 / disktot : 0;
	utxt(sht, 24, T2_CY + 174, gdi_rgb(32, 48, 64), gdi_rgb(255, 255, 255), L_TM_DISKUSE);
	t2_bar(sht, 24, T2_CY + 194, 300, 14, diskpct);
	uhnum(b, diskpct);
	putfonts8_asc(sht->buf, sht->bxsize, 336, T2_CY + 194, gdi_rgb(40, 40, 40), b);
	putfonts8_asc(sht->buf, sht->bxsize, 336 + 8 * ulen(b), T2_CY + 194, gdi_rgb(40, 40, 40), "%");

	/* 磁盘读写速率 */
	uhnum(b, rd_rate / 1024);
	{
		char s[64];
		s[0] = 0;
		ucat2(s, "R", " ");
		ucat2(s, b, " KB/s");
		utxt(sht, 24, T2_CY + 218, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), s);
	}
	uhnum(b, wr_rate / 1024);
	{
		char s[64];
		s[0] = 0;
		ucat2(s, "W", " ");
		ucat2(s, b, " KB/s");
		utxt(sht, 220, T2_CY + 218, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), s);
	}
	uhnum(b, disk_sectors() / 2048);
	{
		char s[64];
		int n = 0;
		s[0] = 0;
		/* "总容量 NNN MB" */
		ucat2(s, L_TM_TOTAL, " ");
		ucat2(s, b, " MB");
		utxt(sht, 24, T2_CY + 240, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), s);
		(void) n;
	}

	/* 网络 */
	utxt(sht, 24, T2_CY + 268, gdi_rgb(32, 48, 64), gdi_rgb(255, 255, 255), L_TM_NET);
	uhnum(b, rx_rate / 1024);
	{
		char s[64];
		s[0] = 0;
		ucat2(s, L_TM_RX, " ");
		ucat2(s, b, " KB/s");
		utxt(sht, 24, T2_CY + 290, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), s);
	}
	t2_draw_percpu(sht);
	uhnum(b, tx_rate / 1024);
	{
		char s[64];
		s[0] = 0;
		ucat2(s, L_TM_TX, " ");
		ucat2(s, b, " KB/s");
		utxt(sht, 220, T2_CY + 290, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), s);
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 16, T2_CY, T2_W - 16, T2_H - 34);
	return;
}

/* ---------- 启动页 ---------- */
static void t2_draw_start(struct SHEET *sht, int sel)
{
	int i, y, k = 0;
	char b[16];

	t2_hdr(sht, T2_CY, L_TM_STARTNAME, L_SVC_STATE, L_SVC_STARTTYPE, "");
	y = T2_CY + 22;
	for (i = 0; i < svc_count(); i++) {
		if (y > T2_H - 60) {
			break;
		}
		if (i == sel) {
			ufill(sht, 16, y, T2_W - 17, y + 21, gdi_rgb(208, 228, 248));
		}
		utxt(sht, 22, y + 2, gdi_rgb(0, 0, 0), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), svc_name(i));
		utxt(sht, 130, y + 2, svc_state(i) ? gdi_rgb(26, 122, 26) : gdi_rgb(150, 150, 150),
			i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255),
			svc_state(i) ? L_SVC_RUNNING : L_SVC_STOPPED);
		if (svc_starttype(i) == 0) {
			utxt(sht, 330, y + 2, gdi_rgb(26, 74, 138), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), L_SVC_AUTO);
		} else if (svc_starttype(i) == 1) {
			utxt(sht, 330, y + 2, gdi_rgb(64, 64, 64), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), L_SVC_MANUAL);
		} else {
			utxt(sht, 330, y + 2, gdi_rgb(150, 150, 150), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), L_SVC_DISABLED);
		}
		y += 22;
		k++;
	}
	(void) k;
	(void) b;
	return;
}

/* ---------- 用户页 ---------- */
static void t2_draw_user(struct SHEET *sht, int sel)
{
	int i, y;
	char b[16];

	t2_hdr(sht, T2_CY, L_TM_USERNAME, L_USR_TYPE, L_TM_STATUS, "");
	y = T2_CY + 22;
	for (i = 0; i < user_count(); i++) {
		int u = user_at(i);
		if (u < 0) {
			break;
		}
		if (i == sel) {
			ufill(sht, 16, y, T2_W - 17, y + 21, gdi_rgb(208, 228, 248));
		}
		utxt(sht, 22, y + 2, gdi_rgb(0, 0, 0), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), user_name_at(u));
		utxt(sht, 130, y + 2, gdi_rgb(64, 64, 64), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255),
			user_admin_at(u) ? L_USR_ADM : L_USR_STD);
		if (u == g_cur_user) {
			utxt(sht, 330, y + 2, gdi_rgb(26, 122, 26), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), L_USR_LOGONAS);
		} else {
			utxt(sht, 330, y + 2, gdi_rgb(140, 140, 140), i == sel ? gdi_rgb(208, 228, 248) : gdi_rgb(255, 255, 255), L_TM_LOGGED);
		}
		y += 22;
	}
	utxt(sht, 22, y + 12, gdi_rgb(70, 70, 70), gdi_rgb(255, 255, 255), L_USR_LOGONAS);
	utxt(sht, 130, y + 12, gdi_rgb(26, 122, 26), gdi_rgb(255, 255, 255), user_name());
	(void) b;
	return;
}

/* ---------- 主体 ---------- */
static void t2_draw(struct SHEET *sht)
{
	struct GDIDC dc;
	int i;

	gdi_init(&dc, sht, 0, 0, T2_W, T2_H);
	gdi_brush(&dc, gdi_rgb(240, 240, 240));
	gdi_fillrect(&dc, 0, 24, T2_W - 1, T2_H - 1);

	/* 选项卡 */
	for (i = 0; i < T2_TABS; i++) {
		int tx = 12 + i * (T2_TABW + 2);
		int bg = (i == t2_tab) ? gdi_rgb(255, 255, 255) : gdi_rgb(214, 220, 228);
		gdi_brush(&dc, bg);
		gdi_fillrect(&dc, tx, T2_TABY, tx + T2_TABW - 1, T2_TABY + T2_TABH - 1);
		gdi_pen(&dc, gdi_rgb(150, 160, 170));
		gdi_rect(&dc, tx, T2_TABY, tx + T2_TABW - 1, T2_TABY + T2_TABH - 1);
		utxt(sht, tx + (T2_TABW - cn_strwidth(t2_tabname(i))) / 2, T2_TABY + 4,
			i == t2_tab ? gdi_rgb(20, 20, 20) : gdi_rgb(80, 80, 80), bg, t2_tabname(i));
	}
	/* 内容白底 */
	gdi_brush(&dc, gdi_rgb(255, 255, 255));
	gdi_fillrect(&dc, 12, T2_CY, T2_W - 13, T2_H - 32);
	gdi_pen(&dc, gdi_rgb(150, 160, 170));
	gdi_rect(&dc, 12, T2_CY, T2_W - 13, T2_H - 32);
	gdi_flush(&dc);

	if (t2_tab == T2_TAB_PROC) {
		t2_draw_proc(sht, t2_sel);
	} else if (t2_tab == T2_TAB_PERF) {
		t2_draw_perf(sht);
	} else if (t2_tab == T2_TAB_START) {
		t2_draw_start(sht, t2_sel);
	} else {
		t2_draw_user(sht, t2_usersel);
	}
	sheet_refresh(sht, 0, 0, T2_W, T2_H);
	return;
}

/* configure + paint one uilib button slot */
static void t2_btn_cfg(struct SHEET *sht, int slot, int x, const char *lbl, int hot, int dis)
{
	ui_button_init(&t2_b[slot], x, BTN_Y, BTN_W, BTN_H, lbl);
	t2_b[slot].hot = hot;
	t2_b[slot].disabled = dis;
	ui_button_draw(sht, &t2_b[slot]);
	return;
}

/* lay out the bottom button bar for the current tab */
static void t2_paint_buttons(struct SHEET *sht)
{
	int protected_sel = t2_sel_protected();

	/* END: process page only */
	if (t2_tab == T2_TAB_PROC) {
		t2_btn_cfg(sht, B_END, BTN_END_X, L_TM_END, 1, protected_sel);
	} else {
		t2_btn_cfg(sht, B_END, BTN_END_X, "", 0, 1);
	}
	/* REFRESH: every page */
	t2_btn_cfg(sht, B_REFRESH, BTN_REF_X, L_SVC_REFRESH, 0, 0);

	if (t2_tab == T2_TAB_START) {
		t2_btn_cfg(sht, B_ACT1, BTN_ACT1_X, L_SVC_START, 0, 0);
		t2_btn_cfg(sht, B_ACT2, BTN_ACT2_X, L_SVC_STOP, 0, 0);
	} else if (t2_tab == T2_TAB_USER) {
		t2_btn_cfg(sht, B_ACT1, BTN_ACT1_X, L_TM_LOGOFF, 0, 0);
		t2_btn_cfg(sht, B_ACT2, BTN_ACT2_X, L_TM_SWITCHU, 0, 0);
	} else {
		t2_btn_cfg(sht, B_ACT1, BTN_ACT1_X, "", 0, 1);
		t2_btn_cfg(sht, B_ACT2, BTN_ACT2_X, "", 0, 1);
	}
	return;
}

void tm2_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct TIMER *timer;
	int msg, x, y, i, bx;

	(void) dummy; (void) arg;
	task->cons = 0;
	t2_tab = T2_TAB_PROC;
	t2_sel = 0;

	timer = timer_alloc();
	timer_init(timer, &task->fifo, 1);
	timer_settime(timer, 300);

	cpu_lastloop = g_loop_cnt;
	rx_last = net_rx_by;
	tx_last = net_tx_by;
	rd_last = ata_rd_bytes;
	wr_last = ata_wr_bytes;
	for (i = 0; i < 64; i++) {
		cpu_hist[i] = 0;
	}
	cpu_n = 0;

	t2_draw(sht);
	t2_paint_buttons(sht);
	sheet_refresh(sht, 0, T2_H - 30, T2_W, T2_H);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			io_sti();
			io_hlt();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == 1) {
				tm2_cpu_usage();
				/* 网卡速率（1 秒采样） */
				rx_rate = (int) (net_rx_by - rx_last);
				tx_rate = (int) (net_tx_by - tx_last);
				rx_last = net_rx_by;
				tx_last = net_tx_by;
				rd_rate = (int) (ata_rd_bytes - rd_last);
				wr_rate = (int) (ata_wr_bytes - wr_last);
				rd_last = ata_rd_bytes;
				wr_last = ata_wr_bytes;
				t2_draw(sht);
				t2_paint_buttons(sht);
				sheet_refresh(sht, 0, T2_H - 30, T2_W, T2_H);
				timer_settime(timer, 300);
			} else if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				/* 选项卡 */
				if (y >= T2_TABY && y <= T2_TABY + T2_TABH) {
					i = (x - 12) / (T2_TABW + 2);
					if (i >= 0 && i < T2_TABS) {
						t2_tab = i;
						t2_draw(sht);
						t2_paint_buttons(sht);
						sheet_refresh(sht, 0, T2_H - 30, T2_W, T2_H);
					}
					continue;
				}
				/* 行选择 */
				if (y >= T2_CY + 22 && y < T2_H - 40 && x >= 16 && x <= T2_W - 17) {
					i = (y - T2_CY - 22) / 22;
					if (t2_tab == T2_TAB_PROC || t2_tab == T2_TAB_START) {
						t2_sel = i;
					} else if (t2_tab == T2_TAB_USER) {
						t2_usersel = i;
					}
					t2_draw(sht);
					continue;
				}
				/* 底部按钮 */
				if (y >= BTN_Y && y <= BTN_Y + BTN_H - 1) {
					if (t2_tab == T2_TAB_PROC && ui_button_hit(&t2_b[B_END], x, y)) {
						/* 结束选中任务 */
						int pid, prio, state, usr, prot, ppid;
						char *nm, *cmd;
						if (t2_proc_row(t2_sel, &pid, &nm, &prio, &state, &usr, &prot, &cmd, &ppid) != 0) {
							struct TASKCTL *tc = taskctl;
							if (prot == 0 && pid > 0 && tc->tasks0[pid].fifo.size > 0) {
								fifo32_put(&tc->tasks0[pid].fifo, MSG_CLOSE);
							}
						}
					} else if (ui_button_hit(&t2_b[B_REFRESH], x, y)) {
						t2_draw(sht);
					} else if (t2_tab == T2_TAB_START) {
						if (ui_button_hit(&t2_b[B_ACT1], x, y)) {
							svc_start(t2_sel);
						} else if (ui_button_hit(&t2_b[B_ACT2], x, y)) {
							svc_stop(t2_sel);
						}
						svc_save();
						t2_draw(sht);
					} else if (t2_tab == T2_TAB_USER) {
						if (ui_button_hit(&t2_b[B_ACT1], x, y)) {
							timer_cancel(timer);
							user_logoff();
							return;
						} else if (ui_button_hit(&t2_b[B_ACT2], x, y)) {
							timer_cancel(timer);
							user_switch();
							return;
						}
					}
					t2_paint_buttons(sht);
					sheet_refresh(sht, 0, T2_H - 30, T2_W, T2_H);
					continue;
				}
			} else if (msg == 0x1048) {
				if (t2_sel > 0) {
					t2_sel--;
				}
				t2_draw(sht);
			} else if (msg == 0x1050) {
				t2_sel++;
				t2_draw(sht);
			} else if (msg == 256 + 9) {
				t2_tab = (t2_tab + 1) % T2_TABS;
				t2_draw(sht);
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_WIN_TM);
				t2_draw(sht);
			} else if (msg == MSG_CLOSE) {
				timer_cancel(timer);
				gui_close_self(sht);
				return;
			}
		}
	}
	(void) bx;
	return;
}

void ui_open_tasks2(void)
{
	struct TASK *task;
	gui_open((int) &tm2_task, L_WIN_TM, T2_W, T2_H, 0, 0, &task);
	return;
}

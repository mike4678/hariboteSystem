/* MyOS 2.0 图形界面：文件管理器 / 任务管理器 / 文本查看器 */

#include "bootpack.h"
#include <stdio.h>
#include "string.h"

#define MSG_CLICK	0x2000
#define MSG_UP		0x1048
#define MSG_DOWN	0x1050
#define MSG_CLOSE	4
#define MSG_LANG	0x3000

/* ---------- 工具函数 ---------- */
void uipad(char *d, char *s, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		d[i] = (s[i] != 0) ? s[i] : ' ';
	}
	d[n] = 0;
	return;
}

void uinum(char *d, unsigned int v)
{
	char t[12];
	int i = 0, j;
	if (v == 0) {
		t[i++] = '0';
	}
	while (v > 0) {
		t[i++] = '0' + (v % 10);
		v = v / 10;
	}
	for (j = 0; j < i; j++) {
		d[j] = t[i - 1 - j];
	}
	d[i] = 0;
	return;
}

void uicat(char *d, char *s)
{
	int i = 0;
	while (d[i] != 0) {
		i++;
	}
	while (*s != 0) {
		d[i++] = *s++;
	}
	d[i] = 0;
	return;
}

static char *tm_name(char *nm)
{
	if (nm[0] == 'k') {
		return L_C_KERNEL;
	}
	if (nm[0] == 't' && nm[1] == 'a' && nm[2] == 's') {
		return L_C_TASK;
	}
	if (nm[0] == 'c') {
		return L_C_CONS;
	}
	return L_C_APP;
}

int uilower(int c)
{
	if ('A' <= c && c <= 'Z') {
		return c + 0x20;
	}
	return c;
}

/* 大小写不敏感比较两个文件名（1=相同） */
static int pr_name_eq(char *a, char *b)
{
	while (*a != 0 || *b != 0) {
		if (uilower(*a) != uilower(*b)) {
			return 0;
		}
		a++;
		b++;
	}
	return 1;
}

int uiext(char *name, char *ext)
{
	int n = 0, m = 0, k;
	while (name[n] != 0) {
		n++;
	}
	while (ext[m] != 0) {
		m++;
	}
	if (n < m) {
		return 0;
	}
	for (k = 0; k < m; k++) {
		if (uilower(name[n - m + k]) != uilower(ext[k])) {
			return 0;
		}
	}
	return 1;
}

/* ---------- 打开一个 GUI 任务 ---------- */
struct SHEET *gui_open(int eip, char *title, int w, int h, int arg1, char *arg2, struct TASK **ptask)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *sht = sheet_alloc(shtctl);
	unsigned char *buf = dwm_buf_alloc(w, h, -1);
	struct TASK *task = task_alloc();
	struct TASK *father = task_now();
	int *gfifo = (int *) memman_alloc_4k(memman, 128 * 4);
	if (sht == 0 || buf == 0 || task == 0 || gfifo == 0) {
		kernel_panic("0x0000001A", "MEMORY MANAGEMENT");
	}

	task->parent = father;
	task->parent_pid = father ? (int)(father - taskctl->tasks0) : -1;

	sheet_setbuf(sht, buf, w, h, -1);
	dwm_batch_begin();		/* 建窗 + 任务栏加按钮期间整块提交，避免中途刷屏闪任务栏 */
	dwm_sync();
	boxfill8(buf, w, COL8_C6C6C6, 0, 0, w - 1, h - 1); /* 清空回收堆缓冲，避免未绘制区域残留旧像素 */
	make_window8(buf, w, h, title, 0);
	sht->task = task;
	sht->flags |= 0x40;
	sht->maxed = 0;
	sht->norm_w = w;
	sht->norm_h = h;
	{
		int k;
		for (k = 0; k < 27 && title[k] != 0; k++) {
			sht->title[k] = title[k];
		}
		sht->title[k] = 0;
	}
	task->win_w = w;
	task->win_h = h;
	task->cons_stack = memman_alloc_4k(memman, 64 * 1024);
	task->tss.esp = task->cons_stack + 64 * 1024 - 16;
	task->tss.eip = eip;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	*((int *) (task->tss.esp + 4)) = (int) sht;
	*((int *) (task->tss.esp + 8)) = arg1;
	*((int *) (task->tss.esp + 12)) = (int) arg2;
	fifo32_init(&task->fifo, 128, gfifo, task);
	task_run(task, 2, 2);
	setname(task->name, "app");
	task_set_cmdline(task, (arg2 != 0 && arg2[0] != 0) ? arg2 : title);
	sheet_slide(sht, 100, 60);
	sheet_updown(sht, shtctl->top + 1);
	taskbar_draw();
	fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (sht - shtctl->sheets0));
	*ptask = task;
	dwm_batch_end();
	return sht;
}

/* 请求内核释放本窗口 */
void gui_close_self(struct SHEET *sht)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct FIFO32 *sysfifo = (struct FIFO32 *) *((int *) 0x0fec);
	sht->flags |= 0x800;	/* close pending: main loop reclaims */
	fifo32_put(sysfifo, 3000 + (int) (sht - shtctl->sheets0));
	/* 任务不能 return：asm_end_app 会恢复到已失效的栈并跑飞。
	   这里原地挂起，由主循环 close_guiwin() 回收（task_sleep + 释放资源）。 */
	for (;;) {
		io_hlt();
	}
}

/* ================= 文件管理器（资源管理器风格） ================= */
#define FM_W	496
#define FM_H	372
#define FM_MENU_Y	24
#define FM_TB_Y		44
#define FM_AD_Y		72
#define FM_HD_Y		96
#define FM_TOP		116
#define FM_ST_H		26
#define FM_DBL_TICK	35		/* 350ms 内同一行算双击 */
#define FM_STACK	6

#define FM_MSG_UP2	0x2005	/* 右键菜单结果：后面跟一个 id */

/* 右键菜单 id */
#define MI_OPEN		1
#define MI_VIEW		2
#define MI_NEWFILE	3
#define MI_NEWDIR	4
#define MI_DELETE	5
#define MI_REFRESH	6
#define MI_UP		7
#define MI_ABOUT	8
#define MI_COPY		9
#define MI_PASTE	10
#define MI_PROP		11
#define MI_RENAME	12

/* 文件复制剪贴板：源目录簇 + 8.3 文件名 */
static unsigned int clip_cl = 0;
static char clip_name[64] = "";
static int clip_isdir = 0;
static int clip_valid = 0;
static int clip_iso = 0;
static char clip_path[96] = "";

struct FMPATH {
	char name[13];
	unsigned int cl;
};

struct FMDATA {
	struct SHEET *sht;
	struct TASK *task;
	struct FIFO32 *fifo;
	struct FAT32ENT list[128];
	int n, sel, top, rows, upflag;
	int ltick, lrow;
	struct FMPATH stk[FM_STACK];
	int depth;
	int edit;		/* 0=无 1=新建文件 2=新建文件夹 3=重命名已有项 */
	char ename[64];
	int elen;
	char oldname[64];	/* 重命名前的原始文件名 */
	char msg[48];
	int vol;
	char isopath[96];
	int nodisc;
	int sb_drag;	/* 1=正在拖拽滚动条滑块 */
	int sb_off;		/* 按下点相对滑块顶部的 y 偏移 */
};

static void fm_prop_sel(struct FMDATA *d);

/* 无刷新绘制（整窗画完后统一刷新一次，避免逐格重画拖慢速度） */
static void fm_text(struct SHEET *sht, int x, int y, int c, int b, char *s)
{
	int w;
	w = cn_strwidth(s);
	if (w <= 0) {
		w = 8;
	}
	boxfill8(sht->buf, sht->bxsize, b, x, y, x + w - 1, y + 15);
	putcn8_asc(sht->buf, sht->bxsize, x, y, c, s);
	return;
}

/* 16x16 类型小图标 */
static void fm_icon(unsigned char *buf, int xs, int x, int y, int attr, char *name)
{
	if ((attr & 0x10) != 0) {		/* 文件夹 */
		boxfill8(buf, xs, COL8_ffff00, x, y + 3, x + 15, y + 14);
		boxfill8(buf, xs, COL8_ffff00, x + 1, y + 1, x + 7, y + 3);
		boxfill8(buf, xs, COL8_848484, x, y + 14, x + 15, y + 14);
		boxfill8(buf, xs, COL8_848484, x + 15, y + 3, x + 15, y + 14);
		boxfill8(buf, xs, COL8_ffffff, x + 2, y + 5, x + 13, y + 5);
		return;
	}
	if (uiext(name, ".exe") != 0) {		/* EXE：蓝色程序窗 */
		boxfill8(buf, xs, COL8_000000, x, y + 1, x + 15, y + 15);
		boxfill8(buf, xs, COL8_0080ff, x + 1, y + 2, x + 14, y + 14);
		boxfill8(buf, xs, COL8_ffffff, x + 1, y + 2, x + 14, y + 5);
		boxfill8(buf, xs, COL8_000000, x + 1, y + 7, x + 14, y + 7);
		return;
	}
	if (uiext(name, ".exe") != 0) {		/* 应用：绿色程序窗 */
		boxfill8(buf, xs, COL8_000000, x, y + 1, x + 15, y + 15);
		boxfill8(buf, xs, COL8_00ff00, x + 1, y + 2, x + 14, y + 14);
		boxfill8(buf, xs, COL8_ffffff, x + 1, y + 2, x + 14, y + 5);
		boxfill8(buf, xs, COL8_000000, x + 1, y + 7, x + 14, y + 7);
		return;
	}
	if (uiext(name, ".sys") != 0) {		/* 系统文件：方块 */
		boxfill8(buf, xs, COL8_848484, x + 1, y + 1, x + 14, y + 14);
		boxfill8(buf, xs, COL8_c6c6c6, x + 3, y + 3, x + 12, y + 12);
		boxfill8(buf, xs, COL8_000000, x + 6, y + 6, x + 9, y + 9);
		return;
	}
	if (uiext(name, ".dll") != 0) {		/* 动态链接库：青色方块 */
		boxfill8(buf, xs, COL8_000000, x, y + 1, x + 15, y + 15);
		boxfill8(buf, xs, COL8_008484, x + 1, y + 2, x + 14, y + 14);
		boxfill8(buf, xs, COL8_ffffff, x + 3, y + 4, x + 12, y + 7);
		boxfill8(buf, xs, COL8_ffffff, x + 3, y + 9, x + 12, y + 12);
		return;
	}
	if (uiext(name, ".jpg") != 0 || uiext(name, ".png") != 0 ||
			uiext(name, ".bmp") != 0) {	/* 图像：拼贴色块 */
		boxfill8(buf, xs, COL8_848484, x + 1, y + 1, x + 14, y + 14);
		boxfill8(buf, xs, COL8_ffff00, x + 2, y + 2, x + 7, y + 7);
		boxfill8(buf, xs, COL8_0080ff, x + 8, y + 2, x + 13, y + 7);
		boxfill8(buf, xs, COL8_ff0000, x + 2, y + 8, x + 7, y + 13);
		boxfill8(buf, xs, COL8_00ff00, x + 8, y + 8, x + 13, y + 13);
		return;
	}
	if (uiext(name, ".wav") != 0) {		/* 音频：音符方块 */
		boxfill8(buf, xs, COL8_848484, x + 1, y + 1, x + 14, y + 14);
		boxfill8(buf, xs, COL8_c6c6c6, x + 3, y + 3, x + 12, y + 12);
		boxfill8(buf, xs, COL8_000000, x + 6, y + 4, x + 7, y + 11);
		boxfill8(buf, xs, COL8_000000, x + 8, y + 5, x + 11, y + 6);
		return;
	}
	/* 文本文档：白纸折角 */
	boxfill8(buf, xs, COL8_848484, x, y + 1, x + 12, y + 15);
	boxfill8(buf, xs, COL8_ffffff, x + 1, y + 2, x + 11, y + 14);
	boxfill8(buf, xs, COL8_ffffff, x + 12, y + 1, x + 14, y + 3);
	boxfill8(buf, xs, COL8_000000, x + 3, y + 5, x + 10, y + 5);
	boxfill8(buf, xs, COL8_000000, x + 3, y + 8, x + 10, y + 8);
	boxfill8(buf, xs, COL8_000000, x + 3, y + 11, x + 8, y + 11);
	return;
}

static void pr_big_icon(unsigned char *buf, int xs, int x, int y, int attr, char *name)
{
	if ((attr & 0x10) != 0) {		/* folder 32px */
		boxfill8(buf, xs, COL8_ffff00, x, y + 5, x + 31, y + 28);
		boxfill8(buf, xs, COL8_ffff00, x + 2, y + 1, x + 15, y + 5);
		boxfill8(buf, xs, COL8_848484, x, y + 28, x + 31, y + 28);
		boxfill8(buf, xs, COL8_848484, x + 31, y + 5, x + 31, y + 28);
		boxfill8(buf, xs, COL8_ffffff, x + 4, y + 11, x + 27, y + 11);
		return;
	}
	if (uiext(name, ".exe") != 0) {
		boxfill8(buf, xs, COL8_000000, x, y + 2, x + 31, y + 30);
		boxfill8(buf, xs, COL8_0080ff, x + 1, y + 3, x + 30, y + 29);
		boxfill8(buf, xs, COL8_ffffff, x + 1, y + 3, x + 30, y + 9);
		boxfill8(buf, xs, COL8_000000, x + 1, y + 13, x + 30, y + 13);
		return;
	}
	if (uiext(name, ".sys") != 0) {
		boxfill8(buf, xs, COL8_848484, x + 1, y + 2, x + 30, y + 30);
		boxfill8(buf, xs, COL8_c6c6c6, x + 5, y + 6, x + 26, y + 26);
		boxfill8(buf, xs, COL8_000000, x + 12, y + 12, x + 19, y + 19);
		return;
	}
	if (uiext(name, ".dll") != 0) {
		boxfill8(buf, xs, COL8_000000, x, y + 2, x + 31, y + 30);
		boxfill8(buf, xs, COL8_008484, x + 1, y + 3, x + 30, y + 29);
		boxfill8(buf, xs, COL8_ffffff, x + 6, y + 8, x + 25, y + 14);
		boxfill8(buf, xs, COL8_ffffff, x + 6, y + 18, x + 25, y + 24);
		return;
	}
	if (uiext(name, ".jpg") != 0 || uiext(name, ".png") != 0 || uiext(name, ".bmp") != 0) {
		boxfill8(buf, xs, COL8_848484, x + 1, y + 2, x + 30, y + 30);
		boxfill8(buf, xs, COL8_ffff00, x + 3, y + 4, x + 15, y + 15);
		boxfill8(buf, xs, COL8_0080ff, x + 17, y + 4, x + 28, y + 15);
		boxfill8(buf, xs, COL8_ff0000, x + 3, y + 17, x + 15, y + 28);
		boxfill8(buf, xs, COL8_00ff00, x + 17, y + 17, x + 28, y + 28);
		return;
	}
	if (uiext(name, ".wav") != 0) {
		boxfill8(buf, xs, COL8_848484, x + 1, y + 2, x + 30, y + 30);
		boxfill8(buf, xs, COL8_c6c6c6, x + 5, y + 6, x + 26, y + 26);
		boxfill8(buf, xs, COL8_000000, x + 13, y + 8, x + 15, y + 24);
		boxfill8(buf, xs, COL8_000000, x + 16, y + 10, x + 23, y + 12);
		return;
	}
	/* text document 32px */
	boxfill8(buf, xs, COL8_848484, x + 2, y + 2, x + 26, y + 30);
	boxfill8(buf, xs, COL8_ffffff, x + 3, y + 3, x + 25, y + 29);
	boxfill8(buf, xs, COL8_ffffff, x + 26, y + 2, x + 30, y + 8);
	boxfill8(buf, xs, COL8_000000, x + 7, y + 9, x + 21, y + 9);
	boxfill8(buf, xs, COL8_000000, x + 7, y + 15, x + 21, y + 15);
	boxfill8(buf, xs, COL8_000000, x + 7, y + 21, x + 17, y + 21);
	return;
}

static void fm_button(struct SHEET *sht, int x0, int y0, int w, int h, char *label)
{
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, x0, y0, x0 + w - 1, y0 + h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, x0, y0, x0 + w - 1, y0);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, x0, y0, x0, y0 + h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, x0 + 1, y0 + h - 1, x0 + w - 1, y0 + h - 1);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, x0 + w - 1, y0 + 1, x0 + w - 1, y0 + h - 1);
	fm_text(sht, x0 + (w - cn_strwidth(label)) / 2, y0 + (h - 16) / 2, COL8_000000, COL8_c6c6c6, label);
	return;
}

static char *fm_typename(struct FAT32ENT *e)
{
	if ((e->attr & 0x10) != 0) {
		return L_FM_T_DIR;
	}
	if (uiext(e->name, ".exe") != 0) {
		return L_FM_T_EXE;
	}
	if (uiext(e->name, ".sys") != 0) {
		return L_FM_T_SYS;
	}
	if (uiext(e->name, ".dll") != 0) {
		return L_FM_T_DLL;
	}
	if (uiext(e->name, ".jpg") != 0 || uiext(e->name, ".png") != 0 ||
			uiext(e->name, ".bmp") != 0) {
		return L_FM_T_IMG;
	}
	if (uiext(e->name, ".wav") != 0) {
		return L_FM_T_WAV;
	}
	return L_FM_T_TXT;
}

/* 当前目录的起始簇 */
static unsigned int fm_cwd(struct FMDATA *d)
{
	return d->stk[d->depth].cl;
}

/* 显示行总数（含 ".."） */
static int fm_total(struct FMDATA *d)
{
	return d->n + ((d->upflag != 0) ? 1 : 0);
}

/* 显示行 i 对应的项；返回 0 表示越界 */
static int fm_rowent(struct FMDATA *d, int i, struct FAT32ENT *out)
{
	if (d->upflag != 0) {
		if (i == 0) {
			out->name[0] = '.';
			out->name[1] = '.';
			out->name[2] = 0;
			out->attr = 0x10;
			out->cluster = d->stk[(d->depth > 0) ? (d->depth - 1) : 0].cl;
			out->size = 0;
			return 1;
		}
		i--;
	}
	if (i < 0 || i >= d->n) {
		return 0;
	}
	*out = d->list[i];
	return 1;
}

/* 地址栏里的路径 */
static void fm_cd_letter(char *s)
{
	char cl[4];
	drv_cd_letter(cl);
	s[0] = cl[0];
	s[1] = ':';
	s[2] = 0;
	return;
}

static void fm_iso_full(struct FMDATA *d, char *s, int max)
{
	int i = 0, j = 0;
	char cl[4];

	drv_cd_letter(cl);
	s[j++] = cl[0];
	if (j < max - 1) { s[j++] = ':'; }
	if (j < max - 1) { s[j++] = 0x5c; }
	while (d->isopath[i] != 0 && j < max - 1) {
		s[j++] = d->isopath[i++];
	}
	s[j] = 0;
	return;
}

/* text clipped to maxw pixels (a CJK glyph is 16px) so a long Joliet name
   never runs into the size column */
static void fm_text_w(struct SHEET *sht, int x, int y, int c, int b, char *s, int maxw)
{
	char t[88];
	int i = 0, k = 0, w = 0, cw, uc;

	while (s[i] != 0 && k < 84) {
		uc = (unsigned char) s[i];
		cw = (uc >= 0x81) ? 16 : 8;
		if (w + cw > maxw) {
			break;
		}
		if (cw == 16) {
			if (s[i + 1] == 0) {
				break;
			}
			t[k++] = s[i];
			t[k++] = s[i + 1];
			i += 2;
		} else {
			t[k++] = s[i];
			i++;
		}
		w += cw;
	}
	t[k] = 0;
	if (k == 0) {
		t[0] = ' ';
		t[1] = 0;
	}
	boxfill8(sht->buf, sht->bxsize, b, x, y, x + (w > 0 ? w : 8) - 1, y + 15);
	putcn8_asc(sht->buf, sht->bxsize, x, y, c, t);
	return;
}

static void fm_path(struct FMDATA *d, char *s)
{
	int i, k, j = 0;

	if (d->vol == 1) {
		fm_iso_full(d, s, 60);
		return;
	}
	if (d->depth == 0) {
		for (i = 0; L_FM_PATH_ROOT[i] != 0 && j < 60; i++) {
			s[j++] = L_FM_PATH_ROOT[i];
		}
		s[j] = 0;
		return;
	}
	for (i = 1; i <= d->depth; i++) {
		s[j++] = 0x5c;		/* 反斜杠 */
		for (k = 0; k < 12 && d->stk[i].name[k] != 0; k++) {
			s[j++] = d->stk[i].name[k];
		}
	}
	s[j] = 0;
	return;
}

static void fm_status(struct FMDATA *d, char *msg)
{
	struct SHEET *sht = d->sht;
	char s[96], t[12];
	struct FAT32ENT e;
	int W = sht->bxsize, H = sht->bysize;

	boxfill8(sht->buf, W, COL8_c6c6c6, 3, H - FM_ST_H, W - 4, H - 4);
	boxfill8(sht->buf, W, COL8_ffffff, 3, H - FM_ST_H, W - 4, H - FM_ST_H);
	s[0] = 0;
	if (msg != 0) {
		uicat(s, msg);
	} else if (d->vol == 1 && d->nodisc != 0) {
		uicat(s, "CD-ROM ");
		fm_iso_full(d, t, 11);
		uicat(s, t);
		uicat(s, "  no disc - insert a disc");
	} else if (d->vol == 1) {
		uinum(t, (unsigned int) fm_total(d));
		uicat(s, t);
		uicat(s, " CD-ROM object(s)");
		if (fm_rowent(d, d->sel, &e) != 0) {
			uicat(s, "    ");
			uicat(s, e.name);
		}
	} else if (d->edit != 0) {
		uicat(s, (d->edit == 1) ? L_FM_PROMPT_FILE : ((d->edit == 2) ? L_FM_PROMPT_DIR : "Rename: "));
	} else {
		uinum(t, (unsigned int) fm_total(d));
		uicat(s, t);
		uicat(s, " ");
		uicat(s, L_FM_OBJ);
		if (fm_rowent(d, d->sel, &e) != 0) {
			uicat(s, "    ");
			uicat(s, L_FM_SEL);
			uicat(s, ": ");
			uicat(s, e.name);
		}
	}
	fm_text(sht, 10, H - FM_ST_H + 5, COL8_000000, COL8_c6c6c6, s);
	sheet_refresh(sht, 3, H - FM_ST_H, W - 3, H - 3);
	return;
}

static void fm_editbar(struct FMDATA *d)
{
	struct SHEET *sht = d->sht;
	int W = sht->bxsize, i, x;

	boxfill8(sht->buf, W, COL8_c6c6c6, 3, FM_AD_Y, W - 4, FM_HD_Y - 1);
	fm_text(sht, 10, FM_AD_Y + 4, COL8_000000, COL8_c6c6c6,
		(d->edit == 1) ? L_FM_NEWF : ((d->edit == 2) ? L_FM_NEWD : "Rename"));
	boxfill8(sht->buf, W, COL8_848484, 70, FM_AD_Y + 2, W - 11, FM_AD_Y + 21);
	boxfill8(sht->buf, W, COL8_ffffff, 71, FM_AD_Y + 3, W - 12, FM_AD_Y + 20);
	x = 76;
	for (i = 0; i < d->elen; i++) {
		char c[2];
		c[0] = d->ename[i];
		c[1] = 0;
		putfonts8_asc(sht->buf, W, x, FM_AD_Y + 4, COL8_000000, c);
		x += 8;
	}
	boxfill8(sht->buf, W, COL8_000000, x, FM_AD_Y + 4, x, FM_AD_Y + 18);
	sheet_refresh(sht, 3, FM_AD_Y, W - 3, FM_HD_Y - 1);
	return;
}

/* #47 滚动条滑块几何：top/bot=轨道上下界，th=滑块高，ty=滑块顶 */
static void sb_geom(struct FMDATA *d, int *top, int *bot, int *th, int *ty)
{
	int total = fm_total(d);
	int Hh = d->sht->bysize;
	int st_y = Hh - FM_ST_H;
	int range;

	*top = FM_TOP - 2;
	*bot = st_y - 4;
	range = *bot - *top;
	*th = (range * d->rows) / total;
	if (*th < 16) {
		*th = 16;
	}
	if (*th > range) {
		*th = range;
	}
	*ty = *top + (range - *th) * d->top / (total - d->rows);
	return;
}

/* #47 通用垂直滚动条：内容超出可视高度时，右侧轨道 + 滑块；
 * 轨道上半点击向上翻页，下半点击向下翻页；滑块可拖拽；方向键滚动列表。 */
static void fm_scrollbar(struct FMDATA *d)
{
	struct SHEET *sht = d->sht;
	int W = sht->bxsize, H = sht->bysize;
	int st_y = H - FM_ST_H;
	int top = FM_TOP - 2, bot = st_y - 4;
	int total = fm_total(d);
	int bar_x = W - 9;
	int range, th, ty;

	if (total <= d->rows) {
		return;
	}
	boxfill8(sht->buf, W, COL8_c6c6c6, bar_x, top, W - 1, bot);
	boxfill8(sht->buf, W, COL8_848484, bar_x, top, bar_x, bot);
	range = bot - top;
	th = (range * d->rows) / total;
	if (th < 16) {
		th = 16;
	}
	if (th > range) {
		th = range;
	}
	ty = top + (range - th) * d->top / (total - d->rows);
	boxfill8(sht->buf, W, COL8_848484, bar_x, ty, W - 1, ty + th - 1);
	boxfill8(sht->buf, W, COL8_ffffff, bar_x, ty, W - 1, ty);
	boxfill8(sht->buf, W, COL8_ffffff, bar_x, ty, bar_x, ty + th - 1);
	boxfill8(sht->buf, W, COL8_000000, bar_x, ty + th - 1, W - 1, ty + th - 1);
	boxfill8(sht->buf, W, COL8_000000, W - 1, ty, W - 1, ty + th - 1);
}

/* title follows the active volume: GBK for the fixed part */
static void fm_vol_title(struct SHEET *sht, int vol, int di)
{
	char t[56], cl[4];
	int n;
	t[0] = 0xce; t[1] = 0xd2; t[2] = 0xb5; t[3] = 0xc4;
	t[4] = 0xb5; t[5] = 0xe7; t[6] = 0xc4; t[7] = 0xd4;
	t[8] = ' '; t[9] = '-'; t[10] = ' ';
	n = 11;
	if (vol == 1) {
		drv_cd_letter(cl);
		t[n++] = cl[0];
		t[n++] = ':';
		t[n++] = ' ';
		t[n++] = 'C'; t[n++] = 'D'; t[n++] = '-';
		t[n++] = 'R'; t[n++] = 'O'; t[n++] = 'M';
	} else {
		char *tn;
		drv_letter(di, cl);
		t[n++] = cl[0];
		t[n++] = ':';
		t[n++] = ' ';
		tn = part_typename(part_get(di)->type);
		while (tn[0] != 0 && n < 50) {
			t[n++] = *tn++;
		}
	}
	t[n] = 0;
	window_set_title(sht, t);
	return;
}

static void fm_draw(struct FMDATA *d)
{
	struct SHEET *sht = d->sht;
	char nm[16], sz[16], path[64];
	struct FAT32ENT e;
	int i, row, y, fg, bg, W, H, st_y;
	int mx, x1, x2, x3, x4, x5, xsz, xtp, LX;

	W = sht->bxsize;
	H = sht->bysize;
	st_y = H - FM_ST_H;
	d->rows = (st_y - 6 - FM_TOP) / 16;
	if (d->rows < 1) {
		d->rows = 1;
	}
	if (d->rows > 40) {
		d->rows = 40;
	}
	LX = 112;
	xsz = W - 176;
	xtp = W - 96;

	mx = 10;
	x1 = mx;
	x2 = x1 + cn_strwidth(L_TB_FILES) + 18;
	x3 = x2 + cn_strwidth(L_FM_EDIT) + 18;
	x4 = x3 + cn_strwidth(L_FM_VIEW) + 18;
	x5 = x4 + cn_strwidth(L_FM_HELP) + 18;

	boxfill8(sht->buf, W, COL8_c6c6c6, 3, 22, W - 4, H - 4);
	/* 菜单栏 */
	fm_text(sht, x1, FM_MENU_Y + 1, COL8_000000, COL8_c6c6c6, L_TB_FILES);
	fm_text(sht, x2, FM_MENU_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_EDIT);
	fm_text(sht, x3, FM_MENU_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_VIEW);
	fm_text(sht, x4, FM_MENU_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_HELP);
	boxfill8(sht->buf, W, COL8_848484, 3, FM_MENU_Y + 19, W - 4, FM_MENU_Y + 19);
	boxfill8(sht->buf, W, COL8_ffffff, 3, FM_MENU_Y + 20, W - 4, FM_MENU_Y + 20);

	/* 工具栏 */
	fm_button(sht, 8, FM_TB_Y + 2, 58, 22, L_FM_OPEN);
	fm_button(sht, 70, FM_TB_Y + 2, 58, 22, L_FM_VIEW);
	fm_button(sht, 132, FM_TB_Y + 2, 58, 22, L_FM_NEW);
	fm_button(sht, 194, FM_TB_Y + 2, 58, 22, L_FM_REFRESH);
	fm_button(sht, 256, FM_TB_Y + 2, 58, 22, L_FM_UP);
	boxfill8(sht->buf, W, COL8_848484, 3, FM_TB_Y + 26, W - 4, FM_TB_Y + 26);

	/* 地址栏 */
	if (d->edit != 0) {
		fm_editbar(d);
	} else {
		boxfill8(sht->buf, W, COL8_c6c6c6, 3, FM_AD_Y, W - 4, FM_HD_Y - 1);
		fm_text(sht, 10, FM_AD_Y + 4, COL8_000000, COL8_c6c6c6, L_FM_ADDR);
		boxfill8(sht->buf, W, COL8_848484, 44, FM_AD_Y + 2, W - 11, FM_AD_Y + 21);
		boxfill8(sht->buf, W, COL8_ffffff, 45, FM_AD_Y + 3, W - 12, FM_AD_Y + 20);
		fm_path(d, path);
		fm_text(sht, 50, FM_AD_Y + 4, COL8_000000, COL8_ffffff, path);
	}

	boxfill8(sht->buf, W, COL8_c6c6c6, LX, FM_HD_Y, W - 9, FM_HD_Y + 17);
	boxfill8(sht->buf, W, COL8_ffffff, LX, FM_HD_Y, W - 9, FM_HD_Y);
	boxfill8(sht->buf, W, COL8_848484, LX, FM_HD_Y + 17, W - 9, FM_HD_Y + 17);
	fm_text(sht, LX + 28, FM_HD_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_NAME);
	fm_text(sht, xsz, FM_HD_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_SIZE);
	fm_text(sht, xtp, FM_HD_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_TYPE);

	/* 列表区 */
	boxfill8(sht->buf, W, COL8_ffffff, LX, FM_TOP - 2, W - 9, st_y - 4);
	for (i = 0; i < d->rows; i++) {
		row = d->top + i;
		if (row >= fm_total(d)) {
			break;
		}
		if (fm_rowent(d, row, &e) == 0) {
			break;
		}
		y = FM_TOP + i * 16;
		bg = (row == d->sel) ? COL8_000080 : COL8_ffffff;
		fg = (row == d->sel) ? COL8_ffffff : COL8_000000;
		boxfill8(sht->buf, W, bg, LX, y, W - 9, y + 15);
		fm_icon(sht->buf, W, LX + 6, y, e.attr, e.name);
		if (d->vol == 1) {
			fm_text_w(sht, LX + 28, y, fg, bg, e.name, xsz - LX - 34);
		} else {
			uipad(nm, e.name, 12);
			putfonts8_asc(sht->buf, W, LX + 28, y, fg, nm);
		}
		if ((e.attr & 0x10) != 0) {
			putfonts8_asc(sht->buf, W, xsz, y, fg, "<DIR>");
		} else if (e.name[0] == '.' && e.name[1] == '.') {
			putfonts8_asc(sht->buf, W, xsz, y, fg, "<UP>");
		} else {
			uinum(sz, e.size);
			putfonts8_asc(sht->buf, W, xsz, y, (row == d->sel) ? COL8_ffffff : COL8_3c3c3c, sz);
		}
		fm_text(sht, xtp, y, fg, bg, fm_typename(&e));
	}
	if (d->vol == 1 && d->nodisc != 0) {
		/* empty drive: say so instead of pretending the disc has no files */
		putcn8_asc(sht->buf, W, LX + 24, FM_TOP + 34, COL8_808080,
			(char *) "\xc7\xeb\xb2\xe5\xc8\xeb\xb9\xe2\xc5\xcc");
		putfonts8_asc(sht->buf, W, LX + 24, FM_TOP + 56, COL8_808080,
			"Please insert a disc into the drive");
		putfonts8_asc(sht->buf, W, LX + 24, FM_TOP + 78, COL8_808080,
			"and press F5 to read it");
	}
	fm_scrollbar(d);
	/* left drive pane */
	{
		int dy0, di, dn, dw, ry;
		char dl[4], dt[40];

		dy0 = FM_TOP - 2;
		boxfill8(sht->buf, W, COL8_ffffff, 8, dy0, LX - 6, st_y - 4);
		boxfill8(sht->buf, W, COL8_848484, LX - 7, dy0, LX - 6, st_y - 4);
		boxfill8(sht->buf, W, COL8_848484, 8, dy0, LX - 6, dy0 + 16);
		fm_text(sht, 14, dy0 + 1, COL8_000000, COL8_848484, "DRIVES");
		if (part_count() == 0) { part_scan(); }
		dn = part_count();
		if (dn > 4) { dn = 4; }
		for (di = 0; di <= part_count() && di < 8; di++) {
			ry = dy0 + 22 + di * 18;
			if (di == part_count()) {
				/* CD-ROM row: letter + type, same geometry as the disks */
				char cl[4];
				if (ry + 16 > st_y - 6) {
					break;
				}
				drv_cd_letter(cl);
				boxfill8(sht->buf, W, (d->vol == 1) ? COL8_000080 : COL8_ffffff,
					12, ry, LX - 10, ry + 15);
				boxfill8(sht->buf, W, COL8_848484, 12, ry + 15, LX - 10, ry + 15);
				boxfill8(sht->buf, W, COL8_848484, 14, ry + 1, 29, ry + 14);
				boxfill8(sht->buf, W, COL8_c6c6c6, 15, ry + 2, 28, ry + 13);
				boxfill8(sht->buf, W, COL8_ffffff, 20, ry + 6, 23, ry + 9);
				dt[0] = cl[0];
				dt[1] = ':';
				dt[2] = 'C';
				dt[3] = 'D';
				dt[4] = '-';
				dt[5] = 'R';
				dt[6] = 'O';
				dt[7] = 'M';
				dt[8] = 0;
				fm_text_w(sht, 34, ry, (d->vol == 1) ? COL8_ffffff : COL8_000000,
					(d->vol == 1) ? COL8_000080 : COL8_ffffff, dt, LX - 12 - 34);
				continue;
			}
			if (part_get(di) == 0) { continue; }
			if (ry + 16 > st_y - 6) {
				break;
			}
			if (ry < dy0) { break; }
			drv_letter(di, dl);
			boxfill8(sht->buf, W, COL8_ffffff, 12, ry, LX - 10, ry + 15);
			boxfill8(sht->buf, W, COL8_848484, 12, ry + 15, LX - 10, ry + 15);
			fm_icon(sht->buf, W, 14, ry, 0x10, "DRV");
			dt[0] = dl[0];
			dt[1] = ':';
			dt[2] = ' ';
			dt[3] = 0;
			dw = 0;
			{
				char *tn;
				int tp = part_get(di)->type;
				tn = "RAW";
				if (tp == 0x0b || tp == 0x0c || tp == 0x01 ||
				    tp == 0x04 || tp == 0x06 || tp == 0x0e) {
					tn = "FAT32";
				} else if (tp == 0x07) {
					tn = "NTFS";
				} else if (tp == 0x83) {
					tn = "Linux";
				} else if (tp == 0xef) {
					tn = "EFI";
				}
				while (tn[dw] != 0 && dw < 12) {
					dt[3 + dw] = tn[dw];
					dw++;
				}
			}
			dt[3 + dw] = 0;
			fm_text_w(sht, 34, ry, COL8_000000, COL8_ffffff, dt, LX - 12 - 34);
		}
	}

	/* 列头 */
	sheet_refresh(sht, 3, 22, W - 3, H - 3);
	fm_status(d, (d->msg[0] != 0) ? d->msg : 0);
	return;
}

/* 在文件管理器里按回车：开新控制台执行 */
void fm_exec(struct SHEET *sht, char *name)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *c = open_console_exec(name);
	if (c != 0) {
		sheet_slide(c, sht->vx0 + 14, sht->vy0 + 20);
		sheet_updown(c, shtctl->top - 1);
	}
	return;
}

static void fm_msgset(struct FMDATA *d, char *m, char *extra, int rc)
{
	char s[48];
	int i = 0, j;

	for (j = 0; j < 48; j++) {
		s[j] = 0;
		d->msg[j] = 0;
	}
	if (rc != 0) {
		uipad(d->msg, (char *) L_FM_ERR, 47);
		return;
	}
	while (m[i] != 0 && i < 24) {
		s[i] = m[i];
		i++;
	}
	if (extra != 0) {
		s[i++] = ' ';
		for (j = 0; extra[j] != 0 && i < 46; j++) {
			s[i++] = extra[j];
		}
	}
	s[i] = 0;
	uipad(d->msg, s, 47);
	return;
}

/* 刷新列表（按当前目录） */
static void fm_refresh(struct FMDATA *d)
{
	if (d->vol == 1) {
		int r = iso_sync();
		d->n = 0;
		d->nodisc = 0;
		if (r <= 0) {
			d->nodisc = 1;
		} else {
			int base = 0;
			if (d->isopath[0] != 0) {
				struct FAT32ENT up;
				up.name[0] = '.';
				up.name[1] = '.';
				up.name[2] = 0;
				up.attr = 0x10;
				up.cluster = 2;
				up.size = 0;
				up.cdate = up.ctime = up.adate = 0;
				up.mdate = up.mtime = 0;
				d->list[0] = up;
				base = 1;
			}
			d->n = iso_list_ent(d->isopath, &d->list[base], 128 - base);
			if (d->n < 0) {
				d->n = 0;
			}
			d->n += base;
		}
		d->upflag = 0;
		if (d->sel >= d->n) { d->sel = d->n - 1; }
		if (d->sel < 0) { d->sel = 0; }
		if (d->top > d->sel) { d->top = d->sel; }
		fm_draw(d);
		return;
	}
	d->n = f32_list_at(fm_cwd(d), d->list, 128);
	d->upflag = (d->depth > 0) ? 1 : 0;
	if (d->sel >= fm_total(d)) {
		d->sel = fm_total(d) - 1;
	}
	if (d->sel < 0) {
		d->sel = 0;
	}
	if (d->top > d->sel) {
		d->top = d->sel;
	}
	fm_draw(d);
	return;
}

static void fm_enter(struct FMDATA *d, struct FAT32ENT *e)
{
	int i;

	if (d->vol == 1) {
		int n;
		if ((e->attr & 0x10) == 0) {
			return;
		}
		if (e->name[0] == '.' && e->name[1] == '.') {
			n = 0;
			while (d->isopath[n] != 0) { n++; }
			while (n > 0 && d->isopath[n - 1] != 0x5c) { n--; }
			if (n > 0) { n--; }
			d->isopath[n] = 0;
			d->sel = 0;
			d->top = 0;
			d->msg[0] = 0;
			fm_refresh(d);
			return;
		}
		n = 0;
		while (d->isopath[n] != 0) { n++; }
		if (n > 0 && n < 92) { d->isopath[n++] = 0x5c; }
		for (i = 0; e->name[i] != 0 && n < 92; i++) {
			d->isopath[n++] = e->name[i];
		}
		d->isopath[n] = 0;
		d->sel = 0;
		d->top = 0;
		d->msg[0] = 0;
		fm_refresh(d);
		return;
	}
	if ((e->attr & 0x10) == 0 || e->cluster < 2) {
		return;
	}
	/* ".." */
	if (e->name[0] == '.' && e->name[1] == '.') {
		if (d->depth > 0) {
			d->depth--;
			d->sel = 0;
			d->top = 0;
			d->msg[0] = 0;
			fm_refresh(d);
		}
		return;
	}
	if (d->depth >= FM_STACK - 1) {
		return;
	}
	d->depth++;
	for (i = 0; i < 12 && e->name[i] != 0; i++) {
		d->stk[d->depth].name[i] = e->name[i];
	}
	d->stk[d->depth].name[i] = 0;
	d->stk[d->depth].cl = e->cluster;
	d->sel = 0;
	d->top = 0;
	d->msg[0] = 0;
	fm_refresh(d);
	return;
}

/* 打开选中的项 */
static void fm_open_sel(struct FMDATA *d)
{
	struct FAT32ENT e;
	int i;


	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	d->msg[0] = 0;
	if ((e.attr & 0x10) != 0) {
		fm_enter(d, &e);
		return;
	}
	if (d->vol == 1) {
		char fp[110];
		if (iso_sync() <= 0) {
			d->nodisc = 1;
			fm_draw(d);
			return;
		}
		fm_iso_full(d, fp, 108);
		i = 0;
		while (fp[i] != 0) { i++; }
		if (i < 105 && fp[i - 1] != 0x5c) { fp[i++] = 0x5c; }
		{
			int m;
			for (m = 0; e.name[m] != 0 && i < 108; m++) {
				fp[i++] = e.name[m];
			}
		}
		fp[i] = 0;
		if (uiext(e.name, ".exe") != 0) {
			fm_exec(d->sht, fp);
		} else {
			char rp[96];
			int m = 2, k = 0;
			while (fp[m] != 0 && k < 95) { rp[k++] = fp[m++]; }
			rp[k] = 0;
			ui_open_view_iso(rp, e.name);
		}
		fm_draw(d);
		return;
	}
	if (uiext(e.name, ".exe") != 0) {
		if (d->depth != 0) {
			uipad(d->msg, (char *) L_FM_EXE_ROOT, 47);
			fm_draw(d);
			return;
		}
		fm_exec(d->sht, e.name);
	} else {
		ui_open_view_ex(e.name, fm_cwd(d));
	}
	fm_draw(d);
	return;
}

static void fm_view_sel(struct FMDATA *d)
{
	struct FAT32ENT e;
	int i;

	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	d->msg[0] = 0;
	if ((e.attr & 0x10) != 0) {
		fm_enter(d, &e);
		return;
	}
	if (d->vol == 1) {
		char fp[110], rp[96];
		int m = 3, k = 0;
		if (iso_sync() <= 0) {
			d->nodisc = 1;
			fm_draw(d);
			return;
		}
		fm_iso_full(d, fp, 108);
		i = 0;
		while (fp[i] != 0) { i++; }
		if (i < 105 && fp[i - 1] != 0x5c) { fp[i++] = 0x5c; }
		{
			int j;
			for (j = 0; e.name[j] != 0 && i < 108; j++) {
				fp[i++] = e.name[j];
			}
		}
		fp[i] = 0;
		while (fp[m] != 0 && k < 95) { rp[k++] = fp[m++]; }
		rp[k] = 0;
		ui_open_view_iso(rp, e.name);
		fm_draw(d);
		return;
	}
	ui_open_view_ex(e.name, fm_cwd(d));
	fm_draw(d);
	return;
}

/* 新建：进入输入名字的状态 */
static void fm_new(struct FMDATA *d, int kind)
{
	if (d->vol == 1) {
		uipad(d->msg, "CD-ROM is read-only", 47);
		fm_draw(d);
		return;
	}
	d->edit = kind;
	d->elen = 0;
	d->ename[0] = 0;
	d->oldname[0] = 0;
	d->msg[0] = 0;
	fm_draw(d);
	return;
}

/* 进入已有项的内联重命名（等价右键重命名），名字预填当前项 */
static void fm_start_rename(struct FMDATA *d)
{
	struct FAT32ENT e;
	int n = 0;

	if (d->vol == 1) {
		uipad(d->msg, "CD-ROM is read-only", 47);
		fm_draw(d);
		return;
	}
	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	if (e.name[0] == '.' && e.name[1] == '.') {
		return;
	}
	strncpy(d->oldname, e.name, 63);
	d->oldname[63] = 0;
	strncpy(d->ename, e.name, 63);
	d->ename[63] = 0;
	while (d->ename[n] != 0) { n++; }
	d->elen = n;
	d->edit = 3;
	d->msg[0] = 0;
	fm_draw(d);
	return;
}

static int fm_nameeq(char *a, char *b)
{
	int i = 0;
	while (a[i] != 0 && b[i] != 0) {
		if (uilower(a[i]) != uilower(b[i])) {
			return 0;
		}
		i++;
	}
	return ((a[i] == 0 && b[i] == 0) ? 1 : 0);
}

static void fm_do_new(struct FMDATA *d)
{
	int rc, i;

	if (d->elen == 0) {
		d->edit = 0;
		fm_draw(d);
		return;
	}
	d->ename[d->elen] = 0;
	rc = -1;
	if (d->edit == 1) {
		rc = f32_create_at(fm_cwd(d), d->ename, "", 0);
	} else if (d->edit == 2) {
		rc = f32_mkdir_at(fm_cwd(d), d->ename);
	} else {
		/* 重命名：新名与旧名相同则视为取消 */
		if (fm_nameeq(d->ename, d->oldname) != 0) {
			d->edit = 0;
			fm_draw(d);
			return;
		}
		rc = f32_rename_at(fm_cwd(d), d->oldname, d->ename);
		if (rc == -4) {
			uipad(d->msg, "Name already exists", 47);
		} else if (rc == -2) {
			uipad(d->msg, "Invalid file name", 47);
		}
	}
	if (rc != 0) {
		if (d->edit == 3) {
			fm_draw(d);
			return;
		}
		uipad(d->msg, (char *) L_FM_ERR, 47);
	} else {
		fm_msgset(d, (char *) L_FM_CREATED, d->ename, rc);
	}
	d->edit = 0;
	fm_refresh(d);
	/* 选中刚建/改名的那一项 */
	for (i = 0; i < d->n; i++) {
		if (fm_nameeq(d->list[i].name, d->ename) != 0) {
			d->sel = i + d->upflag;
			if (d->sel >= d->top + d->rows) {
				d->top = d->sel - d->rows + 1;
			}
			if (d->top < 0) {
				d->top = 0;
			}
			break;
		}
	}
	fm_draw(d);
	return;
}

static void fm_delete_sel(struct FMDATA *d)
{
	struct FAT32ENT e;
	int rc;

	if (d->vol == 1) {
		uipad(d->msg, "CD-ROM is read-only", 47);
		fm_draw(d);
		return;
	}
	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	if (e.name[0] == '.' && e.name[1] == '.') {
		return;
	}
	rc = recycle_put(fm_cwd(d), e.name);
	if (rc == -2) {
		uipad(d->msg, (char *) L_FM_DELDIR, 47);
	} else if (rc == -3) {
		fm_msgset(d, (char *) L_FM_DELETED, e.name, 0);
	} else {
		fm_msgset(d, (char *) L_FM_DELETED, e.name, rc);
	}
	fm_refresh(d);
	return;
}

/* 复制选定项到剪贴板（文件 / 目录均可；目录粘贴时整棵子树递归复制） */
static void fm_copy_sel(struct FMDATA *d)
{
	struct FAT32ENT e;

	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	if (e.name[0] == '.' && e.name[1] == '.') {
		return;
	}
	if (d->vol == 1) {
		int k = 0, m;
		if (iso_sync() <= 0) {
			d->nodisc = 1;
			fm_draw(d);
			return;
		}
		clip_iso = 1;
		clip_cl = 0;
		while (d->isopath[k] != 0 && k < 90) {
			clip_path[k] = d->isopath[k];
			k++;
		}
		if (k > 0 && k < 92) { clip_path[k++] = 0x5c; }
		for (m = 0; e.name[m] != 0 && k < 94; m++) {
			clip_path[k++] = e.name[m];
		}
		clip_path[k] = 0;
		strncpy(clip_name, e.name, 63);
		clip_name[63] = 0;
		clip_isdir = ((e.attr & 0x10) != 0);
		clip_valid = 1;
		fm_msgset(d, (char *) L_MN_COPY, e.name, 0);
		return;
	}
	clip_iso = 0;
	clip_cl = fm_cwd(d);
	strncpy(clip_name, e.name, 63);
	clip_name[63] = 0;
	clip_isdir = ((e.attr & 0x10) != 0);
	clip_valid = 1;
	fm_msgset(d, (char *) L_MN_COPY, e.name, 0);
	return;
}

/* 把剪贴板项粘贴到当前目录（同名不覆盖；目录递归复制） */
static void fm_paste_sel(struct FMDATA *d)
{
	struct FAT32ENT e;
	int rc, size, alloc;
	unsigned char *data;

	if (clip_valid == 0) {
		return;
	}
	if (d->vol == 1) {
		uipad(d->msg, "CD-ROM is read-only: paste into C:", 47);
		fm_draw(d);
		return;
	}
	if (clip_iso != 0) {
		unsigned char *dat;
		int sz = 0, alc = 0, prc;
		if (clip_isdir != 0) {
			uipad(d->msg, "CD folder: copy the files inside", 47);
			return;
		}
		if (iso_sync() <= 0) {
			d->nodisc = 1;
			fm_draw(d);
			return;
		}
		dat = iso_load(clip_path, &sz, &alc);
		if (dat == 0) {
			uipad(d->msg, (char *) L_FM_ERR, 47);
			return;
		}
		prc = f32_create_at(fm_cwd(d), clip_name, (char *) dat, sz);
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) dat, (unsigned int) alc);
		if (prc != 0) {
			uipad(d->msg, (char *) L_FM_ERR, 47);
		} else {
			fm_msgset(d, "Copied", clip_name, 0);
			fm_refresh(d);
		}
		return;
	}
	if (f32_find_at(fm_cwd(d), clip_name, &e) != 0) {
		uipad(d->msg, (char *) L_FM_ERR, 47);	/* 同名冲突 */
		return;
	}
	if (clip_isdir != 0) {
		rc = f32_copy_entry(clip_cl, fm_cwd(d), clip_name);
	} else {
		data = f32_read_at(clip_cl, clip_name, &size);
		if (data == 0) {
			return;
		}
		rc = f32_create_at(fm_cwd(d), clip_name, (char *) data, size);
		alloc = (size + 4095) & 0xfffff000;
		if (alloc == 0) {
			alloc = 4096;
		}
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) data, alloc);
	}
	if (rc != 0) {
		uipad(d->msg, (char *) L_FM_ERR, 47);
	} else {
		fm_refresh(d);
	}
	return;
}

/* 右键菜单 */
static void fm_menu(struct FMDATA *d, int mx, int my)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	static char *items[12];
	static int ids[12];
	struct FAT32ENT e;
	int n = 0, isdir = 0, isdot = 0, x = d->sht->vx0 + mx, y = d->sht->vy0 + my;

	if (fm_rowent(d, d->sel, &e) != 0) {
		isdir = ((e.attr & 0x10) != 0);
		isdot = (e.name[0] == '.' && e.name[1] == '.');
	}
	items[n] = L_MN_OPEN;
	ids[n] = MI_OPEN;
	n++;
	items[n] = L_MN_PROP;
	ids[n] = MI_PROP;
	n++;
	if (isdot == 0) {
		items[n] = L_MN_RENAME;
		ids[n] = MI_RENAME;
		n++;
	}
	if (isdir == 0) {
		items[n] = L_MN_VIEW;
		ids[n] = MI_VIEW;
		n++;
	}
	if (isdot == 0) {
		items[n] = L_MN_COPY;
		ids[n] = MI_COPY;
		n++;
	}
	if (clip_valid != 0) {
		items[n] = L_MN_PASTE;
		ids[n] = MI_PASTE;
		n++;
	}
	items[n] = L_FM_NEWF;
	ids[n] = MI_NEWFILE;
	n++;
	items[n] = L_FM_NEWD;
	ids[n] = MI_NEWDIR;
	n++;
	if (d->depth > 0 || isdir == 0) {
		items[n] = L_MN_DELETE;
		ids[n] = MI_DELETE;
		n++;
	}
	items[n] = L_MN_REFRESH;
	ids[n] = MI_REFRESH;
	n++;
	(void) binfo;
	menu_pop(x, y, items, ids, n, d->sht);
	return;
}

/* 菜单栏下拉（文件 / 编辑 / 查看 / 帮助） */
static void fm_menubar(struct FMDATA *d, int x)
{
	static char *items[8];
	static int ids[8];
	int n = 0, x1, x2, x3, x4;
	int sx = d->sht->vx0 + x;
	int sy = d->sht->vy0 + FM_MENU_Y + 21;

	x1 = 10;
	x2 = x1 + cn_strwidth(L_TB_FILES) + 18;
	x3 = x2 + cn_strwidth(L_FM_EDIT) + 18;
	x4 = x3 + cn_strwidth(L_FM_VIEW) + 18;

	if (x < x2) {					/* 文件 */
		items[n] = L_MN_OPEN;		ids[n] = MI_OPEN;		n++;
		items[n] = L_FM_NEWF;		ids[n] = MI_NEWFILE;	n++;
		items[n] = L_FM_NEWD;		ids[n] = MI_NEWDIR;		n++;
		items[n] = L_MN_DELETE;		ids[n] = MI_DELETE;		n++;
		items[n] = L_MN_REFRESH;	ids[n] = MI_REFRESH;	n++;
		items[n] = L_FM_UP;			ids[n] = MI_UP;			n++;
	} else if (x < x3) {			/* 编辑 */
		items[n] = L_MN_OPEN;		ids[n] = MI_OPEN;		n++;
		items[n] = L_MN_COPY;		ids[n] = MI_COPY;		n++;
		if (clip_valid != 0) {
			items[n] = L_MN_PASTE;	ids[n] = MI_PASTE;		n++;
		}
		items[n] = L_MN_DELETE;		ids[n] = MI_DELETE;		n++;
		items[n] = L_MN_REFRESH;	ids[n] = MI_REFRESH;	n++;
	} else if (x < x4) {			/* 查看 */
		items[n] = L_MN_VIEW;		ids[n] = MI_VIEW;		n++;
		items[n] = L_MN_REFRESH;	ids[n] = MI_REFRESH;	n++;
		items[n] = L_FM_UP;			ids[n] = MI_UP;			n++;
	} else {						/* 帮助 */
		items[n] = L_MN_ABOUT;		ids[n] = MI_ABOUT;		n++;
	}
	menu_pop(sx, sy, items, ids, n, d->sht);
	return;
}
/* 右键菜单回调 */
static void fm_menu_act(struct FMDATA *d, int id)
{
	d->msg[0] = 0;
	if (id == MI_OPEN) {
		fm_open_sel(d);
	} else if (id == MI_VIEW) {
		fm_view_sel(d);
	} else if (id == MI_NEWFILE) {
		fm_new(d, 1);
	} else if (id == MI_NEWDIR) {
		fm_new(d, 2);
	} else if (id == MI_DELETE) {
		fm_delete_sel(d);
	} else if (id == MI_COPY) {
		fm_copy_sel(d);
	} else if (id == MI_PASTE) {
		fm_paste_sel(d);
	} else if (id == MI_REFRESH) {
		fm_refresh(d);
	} else if (id == MI_ABOUT) {
		ui_open_about();
	} else if (id == MI_UP) {
		if (d->depth > 0) {
			d->depth--;
			d->sel = 0;
			d->top = 0;
			fm_refresh(d);
		}
	} else if (id == MI_PROP) {
		fm_prop_sel(d);
	} else if (id == MI_RENAME) {
		fm_start_rename(d);
	}
	return;
}

/* ================= 文件属性窗口 ================= */
#define PR_W	360
#define PR_H	358
#define PR_FLAG_X0	16
#define PR_FLAG_DX	80
#define PR_FLAG_Y	238
#define PR_NAME_X	58
#define PR_NAME_Y	28
#define PR_NAME_H	22

static char pr_path[128];
static char pr_name[64];		/* 打开时的原始文件名 */
static char pr_edit[64];		/* 编辑中的文件名（确认后等价右键重命名） */
static char pr_err[48];			/* 底部状态/错误提示 */
static struct FMDATA *pr_fm = 0;
static int pr_tab = 0;	/* 回写后刷新所在文件管理器 */
static struct { int bit; char *lab; } pr_flags[4] = {
	{0x01, 0}, {0x02, 0}, {0x04, 0}, {0x20, 0}
};

static void pr_comma(unsigned int v, char *b)
{
	char tmp[16]; int n = 0, k = 0;
	if (v == 0) { b[0] = '0'; b[1] = 0; return; }
	while (v > 0) { tmp[n++] = '0' + (v % 10); v /= 10; }
	while (n > 0) {
		b[k++] = tmp[--n];
		if (n > 0 && n % 3 == 0) { b[k++] = ','; }
	}
	b[k] = 0;
}

static void pr_fmt_size(unsigned int bytes, char *out)
{
	char c[16];
	pr_comma(bytes, c);
	if (bytes >= 1048576) {
		sprintf(out, "%u MB (%s �ֽ�)", bytes / 1048576, c);
	} else if (bytes >= 1024) {
		sprintf(out, "%u KB (%s �ֽ�)", bytes / 1024, c);
	} else {
		sprintf(out, "%u �ֽ� (%u �ֽ�)", bytes, bytes);
	}
}

static void pr_dt_str(unsigned int datew, unsigned int timew, char *out)
{
	int y, mo, d, h, mi, s;
	if (datew == 0) {
		sprintf(out, "-");
		return;
	}
	y = ((datew >> 9) & 0x7f) + 1980;
	mo = (datew >> 5) & 0xf;
	d = datew & 0x1f;
	h = (timew >> 11) & 0x1f;
	mi = (timew >> 5) & 0x3f;
	s = (timew & 0x1f) * 2;
	sprintf(out, "%d��%d��%d�գ�%02d:%02d:%02d", y, mo, d, h, mi, s);
}

static void pr_date_str(unsigned int datew, char *out)
{
	int y, mo, d;
	if (datew == 0) {
		sprintf(out, "-");
		return;
	}
	y = ((datew >> 9) & 0x7f) + 1980;
	mo = (datew >> 5) & 0xf;
	d = datew & 0x1f;
	sprintf(out, "%d��%d��%d��", y, mo, d);
}

static void pr_draw(struct SHEET *sht, struct FAT32ENT *e)
{
	char s[96];
	unsigned int occ;
	int y, k, x;

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, PR_W - 9, PR_H - 26);

	/* ---- tab strip ---- */
	{
		char *tl[3] = { L_PR_TAB_GENERAL, "\xB0\xB2\xC8\xAB", "\xCF\xEA\xCF\xB8\xD0\xC5\xCF\xA2" };
		int tx[3] = { 16, 128, 240 };
		for (k = 0; k < 3; k++) {
			int active = (pr_tab == k);
			boxfill8(sht->buf, sht->bxsize, active ? COL8_ffffff : COL8_c6c6c6,
					tx[k], 28, tx[k] + 106, 50);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, tx[k], 28, tx[k] + 106, 28);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, tx[k], 50, tx[k] + 106, 50);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, tx[k], 28, tx[k], 50);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, tx[k] + 106, 28, tx[k] + 106, 50);
			fm_text(sht, tx[k] + 8, 34, COL8_000000, active ? COL8_ffffff : COL8_c6c6c6, tl[k]);
		}
	}

	if (pr_tab == 0) {
		pr_big_icon(sht->buf, sht->bxsize, 16, 56, e->attr, pr_edit);
		boxfill8(sht->buf, sht->bxsize, COL8_ffffff, PR_NAME_X, 58, PR_W - 16, 80);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, PR_NAME_X, 58, PR_W - 16, 58);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, PR_NAME_X, 80, PR_W - 16, 80);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, PR_NAME_X, 58, PR_NAME_X, 80);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, PR_W - 16, 58, PR_W - 16, 80);
		fm_text(sht, PR_NAME_X + 5, 62, COL8_000000, COL8_ffffff, pr_edit);

		y = 100;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_TYPE);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, fm_typename(e));
		y += 20;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_LOC);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, pr_path);
		y += 20;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_SIZE);
		pr_fmt_size(e->size, s);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, s);
		y += 20;
		occ = ((e->size + 511) / 512) * 512;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_DISK);
		pr_fmt_size(occ, s);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, s);
		y += 20;
		{
			char t[24];
			pr_dt_str(e->cdate, e->ctime, t);
			fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_CREATED);
			fm_text(sht, 120, y, COL8_000000, COL8_ffffff, t);
		}
		y += 20;
		{
			char t[24];
			pr_dt_str(e->mdate, e->mtime, t);
			fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_MODIFIED);
			fm_text(sht, 120, y, COL8_000000, COL8_ffffff, t);
		}
		y += 20;
		{
			char t[16];
			pr_date_str(e->adate, t);
			fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_ACCESSED);
			fm_text(sht, 120, y, COL8_000000, COL8_ffffff, t);
		}

		fm_text(sht, 16, 244, COL8_3c3c3c, COL8_ffffff, L_PR_OPENWITH);
		fm_text(sht, 120, 244, COL8_000000, COL8_ffffff, fm_typename(e));
		fm_button(sht, 250, 238, 92, 22, "\xB8\xFC\xB8\xC4(C)...");
		fm_button(sht, 250, 262, 92, 22, "\xB8\xDF\xBC\xB6(D)...");

		fm_text(sht, 16, 296, COL8_000000, COL8_ffffff, L_PR_ATTR);
		for (k = 0; k < 4; k++) {
			x = 16 + k * 80;
			boxfill8(sht->buf, sht->bxsize, COL8_ffffff, x, 296, x + 11, 307);
			boxfill8(sht->buf, sht->bxsize, COL8_848484, x, 296, x + 11, 307);
			if ((e->attr & pr_flags[k].bit) != 0) {
				boxfill8(sht->buf, sht->bxsize, COL8_000080, x + 2, 298, x + 9, 305);
			}
			fm_text(sht, x + 16, 294, COL8_000000, COL8_ffffff, pr_flags[k].lab);
		}

		if (pr_err[0] != 0) {
			fm_text(sht, 16, 318, COL8_ff0000, COL8_ffffff, pr_err);
		}
	} else if (pr_tab == 1) {
		fm_text(sht, 16, 64, COL8_3c3c3c, COL8_ffffff, "\xD7\xE9\xBB\xF2\xD3\xC3\xBB\xA7\xC3\xFB");
		boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 16, 86, 344, 150);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, 16, 86, 344, 86);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, 16, 150, 344, 150);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, 16, 86, 16, 150);
		boxfill8(sht->buf, sht->bxsize, COL8_848484, 344, 86, 344, 150);
		fm_text(sht, 28, 98, COL8_000000, COL8_ffffff, "Administrators");
		fm_text(sht, 200, 98, COL8_000000, COL8_ffffff, "\xB6\xC1\xC8\xA1");
		fm_text(sht, 28, 122, COL8_000000, COL8_ffffff, "Users");
		fm_text(sht, 200, 122, COL8_000000, COL8_ffffff, "\xB6\xC1\xC8\xA1 \xD0\xB4\xC8\xEB");
		fm_text(sht, 16, 176, COL8_3c3c3c, COL8_ffffff, "\xB0\xB2\xC8\xAB\xC9\xE8\xD6\xC3\xA3\xA8\xD6\xBB\xB6\xC1\xCA\xBE\xC0\xFD\xA3\xA9");
	} else {
		y = 64;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_TYPE);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, fm_typename(e));
		y += 22;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_LOC);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, pr_path);
		y += 22;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_SIZE);
		pr_fmt_size(e->size, s);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, s);
		y += 22;
		occ = ((e->size + 511) / 512) * 512;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_DISK);
		pr_fmt_size(occ, s);
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, s);
		y += 22;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, "\xB0\xE6\xB1\xBE");
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, "1.0");
		y += 22;
		fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, "\xCE\xC4\xBC\xFE\xCB\xB5\xC3\xF7");
		fm_text(sht, 120, y, COL8_000000, COL8_ffffff, "-");
		y += 22;
		{
			char t[24];
			pr_dt_str(e->cdate, e->ctime, t);
			fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_CREATED);
			fm_text(sht, 120, y, COL8_000000, COL8_ffffff, t);
		}
		y += 22;
		{
			char t[24];
			pr_dt_str(e->mdate, e->mtime, t);
			fm_text(sht, 16, y, COL8_3c3c3c, COL8_ffffff, L_PR_MODIFIED);
			fm_text(sht, 120, y, COL8_000000, COL8_ffffff, t);
		}
	}

	fm_button(sht, 88, PR_H - 38, 80, 24, L_PR_APPLY);
	fm_button(sht, 176, PR_H - 38, 80, 24, L_PR_CANCEL);
	fm_button(sht, PR_W - 96, PR_H - 38, 80, 24, L_PR_OK);
	sheet_refresh(sht, 3, 24, PR_W - 3, PR_H - 3);
	return;
}

static int pr_commit(struct SHEET *sht, unsigned int cl, struct FAT32ENT *e)
{
	int rc;

	pr_err[0] = 0;
	/* 文件名未改：只回写属性 */
	if (pr_name_eq(pr_edit, pr_name) != 0) {
		f32_set_attr_at(cl, pr_name, 0xff, e->attr);
		return 1;
	}
	rc = f32_rename_at(cl, pr_name, pr_edit);
	if (rc != 0) {
		if (rc == -4) {
			strncpy(pr_err, L_PR_ERR_EXIST, 47);
		} else if (rc == -2) {
			strncpy(pr_err, L_PR_ERR_NAME, 47);
		} else {
			strncpy(pr_err, L_PR_ERR_RENAME, 47);
		}
		pr_err[47] = 0;
		return 0;
	}
	/* 改名成功后，属性写到新名 */
	f32_set_attr_at(cl, pr_edit, 0xff, e->attr);
	strncpy(pr_name, pr_edit, 63);
	pr_name[63] = 0;
	if (pr_fm != 0) {
		fm_refresh(pr_fm);
	}
	return 1;
}

static void prop_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct FAT32ENT e;
	int msg, x, y, k;
	unsigned int cl = (unsigned int) dummy;

	task->cons = 0;
	(void) arg;
	if (f32_find_at(cl, pr_name, &e) == 0) {
		gui_close_self(sht);
	}
	pr_err[0] = 0;
	pr_flags[0].lab = L_PR_RO;
	pr_flags[1].lab = L_PR_HID;
	pr_flags[2].lab = L_PR_SYS;
	pr_flags[3].lab = L_PR_ARC;
	pr_tab = 0;
	pr_draw(sht, &e);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (y >= 28 && y < 50) {
					if (x >= 16 && x < 126) { pr_tab = 0; }
					else if (x >= 128 && x < 238) { pr_tab = 1; }
					else if (x >= 240 && x < 346) { pr_tab = 2; }
					pr_draw(sht, &e);
					continue;
				}
				if (pr_tab != 0) { continue; }
				{
					int happly = (x >= 88 && x < 168 && y >= PR_H - 38 && y < PR_H - 14);
					int hcancel = (x >= 176 && x < 256 && y >= PR_H - 38 && y < PR_H - 14);
					int hok = (x >= PR_W - 96 && x < PR_W - 16 && y >= PR_H - 38 && y < PR_H - 14);
					if (happly) {
						if (pr_commit(sht, cl, &e) != 0) { pr_draw(sht, &e); }
						continue;
					}
					if (hcancel) {
						f32_set_attr_at(cl, pr_name, 0xff, e.attr);
						gui_close_self(sht);
						continue;
					}
					if (hok) {
						if (pr_commit(sht, cl, &e) != 0) {
							gui_close_self(sht);
						} else {
							pr_draw(sht, &e);
						}
						continue;
					}
					for (k = 0; k < 4; k++) {
						int fx = 16 + k * 80;
						if (x >= fx && x < fx + 12 && y >= 296 && y < 308) {
							e.attr ^= pr_flags[k].bit;
							pr_draw(sht, &e);
							break;
						}
					}
				}
			} else if (msg == 0x2003 || msg == 4) {
				/* 关闭按钮：回写属性（不提交改名） */
				f32_set_attr_at(cl, pr_name, 0xff, e.attr);
				gui_close_self(sht);
			} else if (256 <= msg && msg <= 511) {
				int c = msg - 256;
				if (pr_tab != 0) { continue; }
				if (c == 0x1b) {				/* ESC：回写属性后关闭 */
					f32_set_attr_at(cl, pr_name, 0xff, e.attr);
					gui_close_self(sht);
				} else if (c == 0x0e) {			/* Backspace */
					int n = 0;
					while (pr_edit[n] != 0) { n++; }
					if (n > 0) {
						pr_edit[n - 1] = 0;
						pr_err[0] = 0;
						pr_draw(sht, &e);
					}
				} else if (c == 0x1c) {			/* 回车：提交改名 */
					if (pr_commit(sht, cl, &e) != 0) {
						gui_close_self(sht);
					} else {
						pr_draw(sht, &e);
					}
				} else if (0x20 <= c && c <= 0x7e) {
					int n = 0;
					char ch = (char) c;
					if (ch == '/' || ch == '\\' || ch == ':') {
						continue;
					}
					while (pr_edit[n] != 0) { n++; }
					if (n < 63) {
						pr_edit[n] = ch;
						pr_edit[n + 1] = 0;
						pr_err[0] = 0;
						pr_draw(sht, &e);
					}
				}
			}
		}
	}
}

static void fm_prop_sel(struct FMDATA *d)
{
	struct FAT32ENT e;
	struct TASK *task;

	if (fm_rowent(d, d->sel, &e) == 0) {
		return;
	}
	strncpy(pr_name, e.name, 63);
	pr_name[63] = 0;
	strncpy(pr_edit, e.name, 63);
	pr_edit[63] = 0;
	pr_fm = d;
	fm_path(d, pr_path);
	gui_open((int) &prop_task, L_MN_PROP, PR_W, PR_H, (int) fm_cwd(d), pr_name, &task);
	return;
}

void fm_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct FMDATA d;
	int i, di, msg, x, y, t, W;

	d.sht = sht;
	d.task = task;
	d.fifo = &task->fifo;
	d.sel = 0;
	d.top = 0;
	d.upflag = 0;
	d.depth = 0;
	d.edit = 0;
	d.elen = 0;
	d.ename[0] = 0;
	d.msg[0] = 0;
	d.sb_drag = 0;
	d.sb_off = 0;
	d.rows = 14;
	d.vol = 0;
	d.isopath[0] = 0;
	d.nodisc = 0;
	d.ltick = -1000;
	d.lrow = -1;
	d.stk[0].cl = f32_root();
	d.stk[0].name[0] = 0;
	task->cons = 0;
	(void) dummy;

	/* #29/#40 我的文档：优先新骨架 USERFOLDER\ADMIN（用户根目录）；
	 * 找不到再退回旧 DOCS / MYDOCS / USER；都没有则留在根目录 */
	if (arg != 0 && strcmp(arg, "docs") == 0) {
		struct FAT32ENT e;
		unsigned int ucl = f32_resolve("USERFOLDER\\ADMIN", 0);
		if (ucl >= 2) {
			d.stk[0].cl = ucl;
		} else if (f32_find_at(d.stk[0].cl, "DOCS", &e) != 0 ||
				f32_find_at(d.stk[0].cl, "MYDOCS", &e) != 0 ||
				f32_find_at(d.stk[0].cl, "USER", &e) != 0) {
			if ((e.attr & 0x10) != 0) {
				d.stk[0].cl = e.cluster;
			}
		}
	}

	d.n = f32_list_at(fm_cwd(&d), d.list, 128);
	fm_draw(&d);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			W = sht->bxsize;
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (d.edit != 0) {
					/* 编辑中：点别处等于取消 */
					if (y < FM_AD_Y || y > FM_AD_Y + 22) {
						d.edit = 0;
						d.msg[0] = 0;
						fm_draw(&d);
					}
					continue;
				}
				d.msg[0] = 0;
				/* 工具栏按钮 */
				if (FM_MENU_Y <= y && y < FM_MENU_Y + 20) {
					fm_menubar(&d, x);
					continue;
				}
				if (FM_TB_Y + 2 <= y && y < FM_TB_Y + 24) {
					if (8 <= x && x < 66) {
						fm_open_sel(&d);
					} else if (70 <= x && x < 128) {
						fm_view_sel(&d);
					} else if (132 <= x && x < 190) {
						fm_new(&d, 1);
					} else if (194 <= x && x < 252) {
						fm_refresh(&d);
					} else if (256 <= x && x < 314) {
						if (d.vol == 1) {
							int n = 0;
							while (d.isopath[n] != 0) { n++; }
							while (n > 0 && d.isopath[n - 1] != 0x5c) { n--; }
							if (n > 0) { n--; }
							d.isopath[n] = 0;
							d.sel = 0;
							d.top = 0;
							fm_refresh(&d);
						} else if (d.depth > 0) {
							d.depth--;
							d.sel = 0;
							d.top = 0;
							fm_refresh(&d);
						}
					}
					continue;
				}
				/* 左侧驱动器栏：点击切换盘符/分区（复用 part_mount 重新挂载） */
				if (x < 106 && y >= FM_TOP - 2) {
					di = (y - (FM_TOP - 2) - 22) / 18;
					if (di >= 0 && di == part_count()) {
						/* switch to the optical drive: mount or show the prompt */
						d.vol = 1;
						d.depth = 0;
						d.isopath[0] = 0;
						d.sel = 0;
						d.top = 0;
						d.msg[0] = 0;
						iso_sync();
						fm_vol_title(sht, 1, 0);
						fm_refresh(&d);
					} else if (di >= 0 && di < part_count()) {
						if (part_mount(di) == 0) {
							d.vol = 0;
							d.depth = 0;
							d.sel = 0;
							d.top = 0;
							d.stk[0].cl = f32_root();
							d.msg[0] = 0;
						}
						fm_vol_title(sht, 0, di);
						fm_refresh(&d);
					}
					continue;
				}
				/* #47 右侧滚动条：点滑块进入拖拽；轨道上半向上翻页、下半向下翻页 */
				if (x >= W - 9) {
					int total = fm_total(&d);
					if (total > d.rows) {
						int top, bot, th, ty;
						sb_geom(&d, &top, &bot, &th, &ty);
						if (y >= ty && y <= ty + th - 1) {
							/* 点中滑块：记录按下偏移，进入拖拽 */
							d.sb_drag = 1;
							d.sb_off = y - ty;
						} else {
							if (y < ty) {
								d.top -= d.rows;
								if (d.top < 0) { d.top = 0; }
							} else if (y > ty + th - 1) {
								d.top += d.rows;
								if (d.top > total - d.rows) { d.top = total - d.rows; }
							}
							if (d.sel < d.top) { d.sel = d.top; }
							if (d.sel > d.top + d.rows - 1) { d.sel = d.top + d.rows - 1; }
							fm_draw(&d);
						}
					}
					continue;
				}
				/* 列表行：单击选中，双击打开 */
				if (8 <= x && x < W - 8 && FM_TOP <= y && y < FM_TOP + d.rows * 16) {
					i = d.top + (y - FM_TOP) / 16;
					if (i >= 0 && i < fm_total(&d)) {
						t = tick10_get();
						if (i == d.lrow && t - d.ltick <= FM_DBL_TICK) {
							d.lrow = -1;
							d.sel = i;
							fm_draw(&d);
							fm_open_sel(&d);
						} else {
							d.lrow = i;
							d.ltick = t;
							if (d.sel != i) {
								d.sel = i;
								fm_draw(&d);
							} else {
								fm_status(&d, 0);
							}
						}
					}
				}
			} else if (msg == 0x2001) {
				/* 拖拽滑块：按鼠标 y 换算 top */
				int dy2, total, top, bot, th, ty, range;
				io_cli();
				fifo32_get(&task->fifo);
				dy2 = fifo32_get(&task->fifo);
				io_sti();
				if (d.sb_drag) {
					total = fm_total(&d);
					if (total > d.rows) {
						sb_geom(&d, &top, &bot, &th, &ty);
						range = bot - top;
						ty = dy2 - d.sb_off;
						if (ty < top) { ty = top; }
						if (ty > bot - th) { ty = bot - th; }
						if (range - th > 0) {
							d.top = ty * (total - d.rows) / (range - th);
						}
						if (d.top < 0) { d.top = 0; }
						if (d.top > total - d.rows) { d.top = total - d.rows; }
						if (d.sel < d.top) { d.sel = d.top; }
						if (d.sel > d.top + d.rows - 1) { d.sel = d.top + d.rows - 1; }
						fm_draw(&d);
					}
				}
			} else if (msg == 0x2002) {
				d.sb_drag = 0;
			} else if (msg == 0x1050 || msg == 0x1048 ||
					msg == 256 + 'n' || msg == 256 + 'p') {	/* 下/上：方向键或 n/p */
				i = fm_total(&d);
				if (i > 0) {
					if (msg == 0x1050 || msg == 256 + 'n') {
						if (d.sel < i - 1) {
							d.sel++;
						}
					} else {
						if (d.sel > 0) {
							d.sel--;
						}
					}
					if (d.sel < d.top) {
						d.top = d.sel;
					}
					if (d.sel >= d.top + d.rows) {
						d.top = d.sel - d.rows + 1;
					}
					fm_draw(&d);
				}
			} else if (msg == 256 + 13) {			/* Enter：打开选中项 */
				fm_open_sel(&d);
			} else if (msg == 256 + 8) {			/* Backspace：上一级 */
				if (d.depth > 0) {
					d.depth--;
					d.sel = 0;
					d.top = 0;
					fm_refresh(&d);
				}
			} else if (msg == 0x2004) {		/* 右键 */
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (d.edit != 0) {
					continue;
				}
				if (8 <= x && x < W - 8 && FM_TOP <= y && y < FM_TOP + d.rows * 16) {
					i = d.top + (y - FM_TOP) / 16;
					if (i >= 0 && i < fm_total(&d)) {
						d.sel = i;
						d.msg[0] = 0;
						fm_draw(&d);
					}
					fm_menu(&d, x, y);
				}
			} else if (msg == FM_MSG_UP2) {	/* 菜单结果 */
				io_cli();
				i = fifo32_get(&task->fifo);
				io_sti();
				fm_menu_act(&d, i);
			} else if (msg == 0x2003) {		/* 窗口尺寸变了（最大化/还原） */
				fm_draw(&d);
			} else if (msg == MSG_LANG) {
				{
		char tl[48], dl[4];
		char *src = L_WIN_FM;
		int k = 0;
		drv_letter(0, dl);
		while (src[k] != 0 && k < 28) { tl[k] = src[k]; k++; }
		tl[k++] = ' ';
		tl[k++] = '-';
		tl[k++] = ' ';
		tl[k++] = dl[0];
		tl[k++] = dl[1];
		tl[k] = 0;
		window_set_title(sht, tl);
	}
				fm_draw(&d);
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
			} else if (msg == MSG_UP) {
				if (d.sel > 0) {
					d.sel--;
					if (d.sel < d.top) {
						d.top = d.sel;
					}
					fm_draw(&d);
				}
			} else if (msg == MSG_DOWN) {
				if (d.sel < fm_total(&d) - 1) {
					d.sel++;
					if (d.sel >= d.top + d.rows) {
						d.top = d.sel - d.rows + 1;
					}
					fm_draw(&d);
				}
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (d.edit != 0) {
					if (i == 0x0a) {
						fm_do_new(&d);
					} else if (i == 0x1b) {
						d.edit = 0;
						d.msg[0] = 0;
						fm_draw(&d);
					} else if (i == 0x08) {
						if (d.elen > 0) {
							d.elen--;
							d.ename[d.elen] = 0;
							fm_draw(&d);
						}
					} else if (0x20 <= i && i <= 0x7e) {
						char ch = (char) i;
						int lim = (d.edit == 3) ? 63 : 12;
						if (d.edit == 3 && (ch == '/' || ch == '\\' || ch == ':')) {
							continue;
						}
						if (d.elen < lim) {
							d.ename[d.elen] = ch;
							d.elen++;
							d.ename[d.elen] = 0;
							fm_draw(&d);
						}
					}
					continue;
				}
				if (i == 0x1b) {
					gui_close_self(sht);
				} else if (i == 0x0a) {
					fm_open_sel(&d);
				} else if (i == 'r' || i == 'R') {
					fm_refresh(&d);
				} else if (i == 'v' || i == 'V') {
					fm_view_sel(&d);
				} else if (i == 'n' || i == 'N') {
					fm_new(&d, 1);
				} else if (i == 'j' || i == 'J') {
					if (d.sel < fm_total(&d) - 1) {
						d.sel++;
						if (d.sel >= d.top + d.rows) {
							d.top = d.sel - d.rows + 1;
						}
						fm_draw(&d);
					}
				} else if (i == 'k' || i == 'K') {
					if (d.sel > 0) {
						d.sel--;
						if (d.sel < d.top) {
							d.top = d.sel;
						}
						fm_draw(&d);
					}
				} else if (i == 0x08) {
					if (d.depth > 0) {
						d.depth--;
						d.sel = 0;
						d.top = 0;
						fm_refresh(&d);
					}
				}
			}
		}
	}
	return;	/* 不会到这里 */
}

void ui_open_files(void)
{
	struct TASK *task;
	struct SHEET *sht;
	sht = gui_open((int) &fm_task, L_WIN_FM, FM_W, FM_H, 0, 0, &task);
	(void) sht;
	return;
}


/* ================= 任务管理器 ================= */
#define TM_W	400
#define TM_H	280
#define TM_ROWS	11

void tm_draw(struct SHEET *sht)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int i, row = 0, y, n = 0;
	char s[64], nm[16], t[12];

	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 28, TM_W - 9, TM_H - 26);
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 8, 26, TM_W - 9, 44);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 8, 26, TM_W - 9, 26);
	boxfill8(sht->buf, sht->bxsize, COL8_848484, 8, 44, TM_W - 9, 44);
	putcn8_asc_sht(sht, 12, 28, COL8_000000, COL8_c6c6c6, L_TM_ID, 0);
	putcn8_asc_sht(sht, 44, 28, COL8_000000, COL8_c6c6c6, L_TM_NAME, 0);
	putcn8_asc_sht(sht, 164, 28, COL8_000000, COL8_c6c6c6, L_TM_LV, 0);
	putcn8_asc_sht(sht, 204, 28, COL8_000000, COL8_c6c6c6, L_TM_PRI, 0);
	putcn8_asc_sht(sht, 254, 28, COL8_000000, COL8_c6c6c6, L_TM_STATE, 0);
	putcn8_asc_sht(sht, 344, 28, COL8_000000, COL8_c6c6c6, L_TM_TSS, 0);

	for (i = 0; i < MAX_TASKS; i++) {
		struct TASK *task = taskctl->tasks0 + i;
		if (task->flags == 0) {
			continue;
		}
		if (row >= TM_ROWS) {
			break;
		}
		n++;
		y = 46 + row * 16;
		uinum(t, i);
		putfonts8_asc_sht(sht, 12 + (i < 10 ? 8 : (i < 100 ? 0 : 0)), y, COL8_3c3c3c, COL8_ffffff, t, 4);
		(void) nm;
		putcn8_asc_sht(sht, 44, y, COL8_000000, COL8_ffffff, tm_name(task->name), 0);
		t[0] = '0' + task->level;
		t[1] = 0;
		putfonts8_asc_sht(sht, 164, y, COL8_3c3c3c, COL8_ffffff, t, 1);
		uinum(t, task->priority);
		putfonts8_asc_sht(sht, 204, y, COL8_3c3c3c, COL8_ffffff, t, 3);
		if (task->flags == 2) {
			putcn8_asc_sht(sht, 254, y, RGB6(0, 4, 0), COL8_ffffff, L_TM_RUN, 0);
		} else {
			putcn8_asc_sht(sht, 254, y, COL8_848484, COL8_ffffff, L_TM_SLEEP, 0);
		}
		putcn8_asc_sht(sht, 340, y, (task->tss.ss0 != 0) ? RGB6(0, 3, 5) : COL8_3c3c3c,
			COL8_ffffff, tm_name(task->name), 0);
		row++;
	}

	/* 底部：内存 */
	s[0] = 0;
	uicat(s, L_TM_TSK);
	uicat(s, " ");
	uinum(t, n);
	uicat(s, t);
	uicat(s, "   ");
	uicat(s, L_TM_FREE);
	uicat(s, " ");
	uinum(t, memman_total(memman) / 1024);
	uicat(s, t);
	uicat(s, "KB   ");
	uicat(s, L_TM_TOTAL);
	uicat(s, " ");
	uinum(t, (unsigned int) (memtotal_get() / (1024 * 1024)));
	uicat(s, t);
	uicat(s, "MB");
	boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, 3, TM_H - 24, TM_W - 4, TM_H - 4);
	boxfill8(sht->buf, sht->bxsize, COL8_ffffff, 3, TM_H - 24, TM_W - 4, TM_H - 24);
	putcn8_asc_sht(sht, 10, TM_H - 20, COL8_000000, COL8_c6c6c6, s, 0);
	sheet_refresh(sht, 8, 28, TM_W - 8, TM_H - 6);
	return;
}

void tm_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct TIMER *timer;
	int msg;
	(void) dummy; (void) arg;
	task->cons = 0;
	timer = timer_alloc();
	timer_init(timer, &task->fifo, 1);
	timer_settime(timer, 50);
	tm_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_LANG) {
				window_set_title(sht, L_WIN_TM);
				tm_draw(sht);
			} else if (msg == MSG_CLOSE || (256 <= msg && msg <= 511 && msg - 256 == 0x1b)) {
				timer_cancel(timer);
				gui_close_self(sht);
			} else if (msg == 1) {
				tm_draw(sht);
				timer_settime(timer, 50);
			}
		}
	}
	return;
}

void ui_open_tasks(void)
{
	struct TASK *task;
	gui_open((int) &tm_task, L_WIN_TM, TM_W, TM_H, 0, 0, &task);
	return;
}

/* ================= 文本查看器 ================= */
#define VW_W	488
#define VW_H	340
#define VW_ROWS	17
#define VW_COLS	58

static unsigned char *g_view_src = 0;
static int g_view_len = 0;
static int g_view_alloc = 0;

/* give the compositor a couple of ticks before the first paint: a window
   drawn in the very tick it was created has been seen to trip DWM */
static void view_settle(struct TASK *task, int msgslot)
{
	struct TIMER *tv;
	int msg;
	tv = timer_alloc();
	if (tv == 0) {
		return;
	}
	timer_init(tv, &task->fifo, msgslot);
	timer_settime(tv, 4);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == msgslot) {
				break;
			}
		}
	}
	timer_free(tv);
	return;
}

void view_task(struct SHEET *sht, int dummy, char *name)
{
	struct TASK *task = task_now();
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *p = 0;
	int size = 0, top = 0, rows = 0, msg, i;
	int v_drag = 0, v_off = 0;
	int allocsz = 0;
	unsigned int dircl;
	char line[VW_COLS + 2];
	char title[32];

	dircl = (dummy != 0) ? ((unsigned int) dummy) : f32_root();
	task->cons = 0;
	/* 标题栏写文件名 */
	i = 0;
	while (name[i] != 0 && i < 20) {
		title[i] = name[i];
		i++;
	}
	title[i] = 0;
	make_window8(sht->buf, sht->bxsize, sht->bysize, title, 0);

	if (dummy == -1) {
		/* opened straight from a disc: iso_load already read it into RAM */
		p = g_view_src;
		size = g_view_len;
		allocsz = g_view_alloc;
		g_view_src = 0;
	} else {
		p = f32_read_at(dircl, name, &size);
		allocsz = size;
	}
	if (p == 0) {
		putcn8_asc_sht(sht, 20, 40, COL8_ff0000, COL8_000000, L_VIEW_NF, 0);
	} else {
		i = 0;
		while (i < size && rows < 400) {
			if (p[i] == 0x0a) {
				rows++;
			}
			i++;
		}
		rows++;
	}
	view_settle(task, 0x0777);
	boxfill8(sht->buf, sht->bxsize, COL8_000000, 8, 28, sht->bxsize - 9, sht->bysize - 26);

	for (;;) {
		/* 重绘可见区 */
		if (p != 0) {
			int li = 0, li2 = 0, cnt = 0, k;
			boxfill8(sht->buf, sht->bxsize, COL8_000000, 8, 28, sht->bxsize - 9, sht->bysize - 26);
			for (i = 0; i < size && cnt < top + VW_ROWS; i++) {
				if (p[i] == 0x0a || li == VW_COLS) {
					if (cnt >= top) {
						line[li] = 0;
						putfonts8_asc_sht(sht, 12, 30 + (cnt - top) * 17, COL8_ffffff, COL8_000000, line, li);
					}
					cnt++;
					li = 0;
				} else if (p[i] != 0x0d) {
					line[li++] = p[i];
				}
			}
			if (li > 0 && cnt >= top && cnt < top + VW_ROWS) {
				line[li] = 0;
				putfonts8_asc_sht(sht, 12, 30 + (cnt - top) * 17, COL8_ffffff, COL8_000000, line, li);
			}
			(void) li2; (void) k;
		}
		/* 垂直滚动条：右侧轨道 + 比例滑块 */
		{
			int bx = sht->bxsize - 16, by0 = 28, by1 = sht->bysize - 26;
			int bh = by1 - by0, th, ty, span;
			boxfill8(sht->buf, sht->bxsize, COL8_c6c6c6, bx, by0, bx + 12, by1);
			if (rows > VW_ROWS) {
				th = bh * VW_ROWS / rows;
				if (th < 16) { th = 16; }
				span = rows - VW_ROWS;
				ty = by0 + (bh - th) * top / span;
				boxfill8(sht->buf, sht->bxsize, COL8_848484, bx + 1, ty, bx + 11, ty + th - 1);
			}
		}
		sheet_refresh(sht, 8, 28, sht->bxsize - 8, sht->bysize - 26);

		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				int cx, cy;
				io_cli();
				cx = fifo32_get(&task->fifo);
				cy = fifo32_get(&task->fifo);
				io_sti();
				if (rows > VW_ROWS) {
					int bx = sht->bxsize - 16, by0 = 28, by1 = sht->bysize - 26;
					int bh = by1 - by0, th, ty, span;
					if (cx >= bx && cx <= bx + 12) {
						th = bh * VW_ROWS / rows;
						if (th < 16) { th = 16; }
						span = rows - VW_ROWS;
						ty = by0 + (bh - th) * top / span;
						if (cy >= ty && cy <= ty + th - 1) {
							/* 点中滑块：记录按下偏移，进入拖拽 */
							v_drag = 1;
							v_off = cy - ty;
						} else if (cy < ty) {
							top -= VW_ROWS;
							if (top < 0) { top = 0; }
						} else if (cy > ty + th) {
							top += VW_ROWS;
							if (top > span) { top = span; }
						}
					}
				}
			} else if (msg == 0x2001) {
				int dy;
				io_cli();
				fifo32_get(&task->fifo);
				dy = fifo32_get(&task->fifo);
				io_sti();
				if (v_drag && rows > VW_ROWS) {
					int bx = sht->bxsize - 16, by0 = 28, by1 = sht->bysize - 26;
					int bh = by1 - by0, th, ty, span, range;
					th = bh * VW_ROWS / rows;
					if (th < 16) { th = 16; }
					span = rows - VW_ROWS;
					range = bh;
					ty = dy - v_off;
					if (ty < by0) { ty = by0; }
					if (ty > by1 - th) { ty = by1 - th; }
					if (range - th > 0) {
						top = (ty - by0) * span / (range - th);
					}
					if (top < 0) { top = 0; }
					if (top > span) { top = span; }
				}
			} else if (msg == 0x2002) {
				v_drag = 0;
			} else if (msg == MSG_CLOSE) {
				if (p != 0) {
					memman_free_4k(memman, (int) p, (unsigned int) allocsz);
				}
				gui_close_self(sht);
				break;
			} else if (msg == 0x1000 + 0x48) {
				if (top > 0) top--;
			} else if (msg == MSG_DOWN) {
				if (top + VW_ROWS < rows) top++;
			} else if (256 <= msg && msg <= 511) {
				i = msg - 256;
				if (i == 0x1b) {
					if (p != 0) {
						memman_free_4k(memman, (int) p, (unsigned int) allocsz);
					}
					gui_close_self(sht);
					break;
				} else if (i == 'q' || i == 'Q') {
					if (p != 0) {
						memman_free_4k(memman, (int) p, (unsigned int) allocsz);
					}
					gui_close_self(sht);
					break;
				}
			}
		}
	}
	return;
}

void ui_open_view(char *name)
{
	ui_open_view_ex(name, 0);
	return;
}

/* ================= 运行对话框（#28 / #43） ================= */
#define RUN_W	372
#define RUN_H	152

static char run_cmd[48];
static int run_len = 0;

static void run_draw(struct SHEET *sht)
{
	int W = sht->bxsize, x;

	boxfill8(sht->buf, W, COL8_c6c6c6, 0, 22, W - 1, sht->bysize - 1);
	boxfill8(sht->buf, W, COL8_ffffff, 3, 24, W - 4, 116);

	/* 提示：输入要运行的程序名称 */
	putcn8_asc_sht(sht, 12, 34, COL8_000000, COL8_ffffff,
		"\xCA\xE4\xC8\xEB\xD2\xAA\xD4\xCB\xD0\xD0\xB5\xC4\xB3\xCC\xD0\xF2\xC3\xFB\xB3\xC6", -1);

	/* 输入框 */
	boxfill8(sht->buf, W, COL8_ffffff, 12, 58, W - 13, 84);
	boxfill8(sht->buf, W, COL8_848484, 12, 58, W - 13, 58);
	boxfill8(sht->buf, W, COL8_848484, 12, 84, W - 13, 84);
	boxfill8(sht->buf, W, COL8_848484, 12, 58, 12, 84);
	boxfill8(sht->buf, W, COL8_848484, W - 13, 58, W - 13, 84);
	for (x = 0; x < run_len; x++) {
		putcn8_asc_sht(sht, 18 + x * 9, 64, COL8_000000, COL8_ffffff,
				&run_cmd[x], 1);
	}

	/* 按钮：确定 / 取消 */
	boxfill8(sht->buf, W, COL8_c6c6c6, W - 180, 96, W - 102, 120);
	boxfill8(sht->buf, W, COL8_ffffff, W - 180, 96, W - 102, 96);
	boxfill8(sht->buf, W, COL8_848484, W - 180, 120, W - 102, 120);
	putcn8_asc_sht(sht, W - 180 + 24, 100, COL8_000000, COL8_c6c6c6,
		"\xC8\xB7\xB6\xA8", -1);			/* 确定 */
	boxfill8(sht->buf, W, COL8_c6c6c6, W - 92, 96, W - 14, 120);
	boxfill8(sht->buf, W, COL8_ffffff, W - 92, 96, W - 14, 96);
	boxfill8(sht->buf, W, COL8_848484, W - 92, 120, W - 14, 120);
	putcn8_asc_sht(sht, W - 92 + 24, 100, COL8_000000, COL8_c6c6c6,
		"\xC8\xA1\xCF\xFB", -1);			/* 取消 */
	sheet_refresh(sht, 3, 24, W - 3, RUN_H - 3);
	return;
}

static void run_launch(void)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *c;

	if (run_len == 0) {
		return;
	}
	if (strcmp(run_cmd, "systemver") == 0 || strcmp(run_cmd, "about") == 0) {
		/* #46 入口：运行 systemver 打开关于页 */
		ui_open_about();
		return;
	}
	if (strcmp(run_cmd, "calc") == 0) {
		/* #28：计算器（现有 calc.exe，在控制台中运行表达式） */
		c = open_console_exec("calc");
		if (c != 0) {
			sheet_updown(c, shtctl->top + 1);
		}
		return;
	}
	if (strcmp(run_cmd, "cmd") == 0 || strcmp(run_cmd, "console") == 0) {
		c = open_console(shtctl, memtotal_get());
		if (c != 0) {
			sheet_slide(c, 160, 80);
			sheet_updown(c, shtctl->top + 1);
		}
	} else {
		/* 其它程序 / .exe / smb 命令透传到新控制台执行（#43） */
		c = open_console_exec(run_cmd);
		if (c != 0) {
			sheet_updown(c, shtctl->top + 1);
		}
	}
	return;
}

void run_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y;
	(void) dummy;
	(void) arg;
	task->cons = 0;

	run_len = 0;
	run_cmd[0] = 0;
	run_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();
				if (sht->bxsize - 180 <= x && x <= sht->bxsize - 102 &&
						96 <= y && y <= 120) {
					run_launch();
					gui_close_self(sht);
				} else if (sht->bxsize - 92 <= x && y >= 96) {
					gui_close_self(sht);
				}
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_WIN_RUN);
				run_draw(sht);
			} else if (msg == 0x2003) {
				run_draw(sht);
			} else if (256 <= msg && msg <= 511) {
				int c = msg - 256;
				if (c == 0x0e) {				/* Backspace */
					if (run_len > 0) {
						run_len--;
						run_cmd[run_len] = 0;
						run_draw(sht);
					}
				} else if (c == 0x1c) {			/* 回车 */
					run_launch();
					gui_close_self(sht);
				} else if (0x20 <= c && c <= 0x7e && run_len < 46) {
					run_cmd[run_len++] = (char) c;
					run_cmd[run_len] = 0;
					run_draw(sht);
				}
			} else if (msg == MSG_CLOSE) {
				gui_close_self(sht);
			}
		}
	}
	return;
}

void ui_open_run(void)
{
	struct TASK *task;
	gui_open((int) &run_task, L_WIN_RUN, RUN_W, RUN_H, 0, 0, &task);
	return;
}

/* 我的文档（#29）：打开文件管理器，定位用户文档目录；目录规整见 #40 */
void ui_open_mydocs(void)
{
	struct TASK *task;
	gui_open((int) &fm_task, L_WIN_FM, FM_W, FM_H, 0, "docs", &task);
	return;
}

/* 从指定目录（0 = 根目录）打开文本查看器 */
void ui_open_view_ex(char *name, unsigned int dircl)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task;
	char *nm = (char *) memman_alloc_4k(memman, 32);
	int i;
	for (i = 0; i < 31 && name[i] != 0; i++) {
		nm[i] = name[i];
	}
	nm[i] = 0;
	gui_open((int) &view_task, L_WIN_VIEW, VW_W, VW_H, (int) dircl, nm, &task);
	return;
}

/* open a file that lives on the optical disc (read into RAM first) */
void ui_open_view_iso(char *path, char *name)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task;
	unsigned char *buf;
	char *nm;
	int sz = 0, alc = 0, i;

	if (iso_sync() <= 0) {
		return;
	}
	buf = iso_load(path, &sz, &alc);
	if (buf == 0) {
		return;
	}
	nm = (char *) memman_alloc_4k(memman, 32);
	for (i = 0; i < 31 && name[i] != 0; i++) {
		nm[i] = name[i];
	}
	nm[i] = 0;
	g_view_src = buf;
	g_view_len = sz;
	g_view_alloc = alc;
	gui_open((int) &view_task, L_WIN_VIEW, VW_W, VW_H, -1, nm, &task);
	return;
}

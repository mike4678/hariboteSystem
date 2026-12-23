/* asmhead.nas */
struct BOOTINFO { /* 0x0ff0-0x0fff */
	char cyls; /* ????????????????????? */
	char leds; /* ???????????LED??? */
	char vmode; /* ??????  ???????? */
	char reserve;
	short scrnx, scrny; /* ????? */
	char *vram;
	unsigned int disk_lba; /* ???? LBA (FAT32 ??) */
};
#define ADR_BOOTINFO	0x00000ff0

/* naskfunc.nas */
void io_hlt(void);
void io_cli(void);
void io_sti(void);
void io_stihlt(void);
int io_in8(int port);
void io_out8(int port, int data);
int io_in16(int port);
void io_out16(int port, int data);
int io_in32(int port);
void io_out32(int port, int data);
void io_insw(int port, void *addr, int count);
void io_outsw(int port, void *addr, int count);
int io_load_eflags(void);
void io_store_eflags(int eflags);
void load_gdtr(int limit, int addr);
void load_idtr(int limit, int addr);
int load_cr0(void);
void store_cr0(int cr0);
int load_cr2(void);
int load_cr3(void);
void store_cr3(int cr3);
int load_cr4(void);
void store_cr4(int cr4);
void asm_paging_on(int cr3);
void load_tr(int tr);
void asm_inthandler0c(void);
void asm_inthandler0d(void);
void asm_exc00(void);
void asm_exc03(void);
void asm_exc06(void);
void asm_exc07(void);
void asm_exc08(void);
void asm_exc09(void);
void asm_exc0a(void);
void asm_exc0b(void);
void asm_exc0e(void);
void asm_inthandler20(void);
void asm_inthandler21(void);
void asm_inthandler2c(void);
unsigned int memtest_sub(unsigned int start, unsigned int end);
void farjmp(int eip, int cs);
void farcall(int eip, int cs);
void asm_hrb_api(void);
void start_app(int eip, int cs, int esp, int ds, int *tss_esp0);
void asm_end_app(void);

/* fifo.c */
struct FIFO32 {
	int *buf;
	int p, q, size, free, flags;
	struct TASK *task;
};
void fifo32_init(struct FIFO32 *fifo, int size, int *buf, struct TASK *task);
int fifo32_put(struct FIFO32 *fifo, int data);
int fifo32_get(struct FIFO32 *fifo);
int fifo32_status(struct FIFO32 *fifo);

/* graphic.c */
void init_palette(void);
void set_palette(int start, int end, unsigned char *rgb);
void boxfill8(unsigned char *vram, int xsize, int c, int x0, int y0, int x1, int y1);
void init_screen8(char *vram, int x, int y);
void putfont8(char *vram, int xsize, int x, int y, int c, char *font);
void putfonts8_asc(char *vram, int xsize, int x, int y, int c, unsigned char *s);
void init_mouse_cursor8(char *mouse, int bc);
void putblock8_8(char *vram, int vxsize, int pxsize,
	int pysize, int px0, int py0, char *buf, int bxsize);
/* 真彩色（32bpp XRGB）：0xFF000000 | R<<16 | G<<8 | B */
#define COL8_000000		0xFF000000
#define COL8_FF0000		0xFFFF0000
#define COL8_00FF00		0xFF00FF00
#define COL8_FFFF00		0xFFFFFF00
#define COL8_0000FF		0xFF0000FF
#define COL8_FF00FF		0xFFFF00FF
#define COL8_00FFFF		0xFF00FFFF
#define COL8_FFFFFF		0xFFFFFFFF
#define COL8_C6C6C6		0xFFC6C6C6
#define COL8_840000		0xFF840000
#define COL8_008400		0xFF008400
#define COL8_848400		0xFF848400
#define COL8_000084		0xFF000084
#define COL8_840084		0xFF840084
#define COL8_008484		0xFF008484
#define COL8_848484		0xFF848484

/* dsctbl.c */
struct SEGMENT_DESCRIPTOR {
	short limit_low, base_low;
	char base_mid, access_right;
	char limit_high, base_high;
};
struct GATE_DESCRIPTOR {
	short offset_low, selector;
	char dw_count, access_right;
	short offset_high;
};
void init_gdtidt(void);
void set_segmdesc(struct SEGMENT_DESCRIPTOR *sd, unsigned int limit, int base, int ar);
void set_gatedesc(struct GATE_DESCRIPTOR *gd, int offset, int selector, int ar);
#define ADR_IDT			0x0026f800
#define LIMIT_IDT		0x000007ff
#define ADR_GDT			0x00270000
#define LIMIT_GDT		0x0000ffff
#define ADR_BOTPAK		0x00280000
#define LIMIT_BOTPAK	0x0007ffff
#define AR_DATA32_RW	0x4092
#define AR_CODE32_ER	0x409a
#define AR_LDT			0x0082
#define AR_TSS32		0x0089
#define AR_INTGATE32	0x008e

/* int.c */
void init_pic(void);
#define PIC0_ICW1		0x0020
#define PIC0_OCW2		0x0020
#define PIC0_IMR		0x0021
#define PIC0_ICW2		0x0021
#define PIC0_ICW3		0x0021
#define PIC0_ICW4		0x0021
#define PIC1_ICW1		0x00a0
#define PIC1_OCW2		0x00a0
#define PIC1_IMR		0x00a1
#define PIC1_ICW2		0x00a1
#define PIC1_ICW3		0x00a1
#define PIC1_ICW4		0x00a1

/* keyboard.c */
void inthandler21(int *esp);
void wait_KBC_sendready(void);
void init_keyboard(struct FIFO32 *fifo, int data0);
#define PORT_KEYDAT		0x0060
#define PORT_KEYCMD		0x0064

/* mouse.c */
struct MOUSE_DEC {
	unsigned char buf[3], phase;
	int x, y, btn;
	int wheel;
};
void inthandler2c(int *esp);
void enable_mouse(struct FIFO32 *fifo, int data0, struct MOUSE_DEC *mdec);
int mouse_decode(struct MOUSE_DEC *mdec, unsigned char dat);

/* memory.c */
#define MEMMAN_FREES		4090	/* ????R?32KB */
#define MEMMAN_ADDR			0x003c0000
struct FREEINFO {	/* ??????? */
	unsigned int addr, size;
};
struct MEMMAN {		/* ???????U? */
	int frees, maxfrees, lostsize, losts;
	struct FREEINFO free[MEMMAN_FREES];
};
unsigned int memtest(unsigned int start, unsigned int end);
void memman_init(struct MEMMAN *man);
unsigned int memman_total(struct MEMMAN *man);
unsigned int memman_alloc(struct MEMMAN *man, unsigned int size);
int memman_free(struct MEMMAN *man, unsigned int addr, unsigned int size);
unsigned int memman_alloc_4k(struct MEMMAN *man, unsigned int size);
unsigned int memman_alloc_high_4k(struct MEMMAN *man, unsigned int size);
int memman_free_4k(struct MEMMAN *man, unsigned int addr, unsigned int size);

/* sheet.c */
#define MAX_SHEETS		256
struct SHEET {
	unsigned char *buf;
	int bxsize, bysize, vx0, vy0, col_inv, height, flags;
	struct SHTCTL *ctl;
	struct TASK *task;
	char title[28];		/* 任务栏按钮文字（UTF-8/GBK 混排） */
	int norm_w, norm_h;	/* 最大化前的尺寸 */
	int norm_x, norm_y;	/* 最大化前的位置 */
	int maxed;			/* 1 = 已最大化 */
	int sid;			/* DWM 表面号，-1 = 内核自管缓冲 */
};
#define SHTF_NOCHROME	0x800	/* 全屏遮罩（登录/电源）：不画标题栏与最小化/最大化/关闭按钮 */
struct SHTCTL {
	unsigned char *vram, *map;
	int xsize, ysize, top;
	struct SHEET *sheets[MAX_SHEETS];
	struct SHEET sheets0[MAX_SHEETS];
};
struct SHTCTL *shtctl_init(struct MEMMAN *memman, unsigned char *vram, int xsize, int ysize);
struct SHEET *sheet_alloc(struct SHTCTL *ctl);
void sheet_setbuf(struct SHEET *sht, unsigned char *buf, int xsize, int ysize, int col_inv);
void sheet_updown(struct SHEET *sht, int height);
void sheet_refresh(struct SHEET *sht, int bx0, int by0, int bx1, int by1);
void sheet_slide(struct SHEET *sht, int vx0, int vy0);
void sheet_free(struct SHEET *sht);

/* timer.c */
#define MAX_TIMER		500
struct TIMER {
	struct TIMER *next;
	unsigned int timeout;
	char flags, flags2;
	struct FIFO32 *fifo;
	int data;
};
struct TIMERCTL {
	unsigned int count, next;
	struct TIMER *t0;
	struct TIMER timers0[MAX_TIMER];
};
extern struct TIMERCTL timerctl;
void init_pit(void);
struct TIMER *timer_alloc(void);
void timer_free(struct TIMER *timer);
void timer_init(struct TIMER *timer, struct FIFO32 *fifo, int data);
void timer_settime(struct TIMER *timer, unsigned int timeout);
void inthandler20(int *esp);
int timer_cancel(struct TIMER *timer);
void timer_cancelall(struct FIFO32 *fifo);

/* mtask.c */
#define MAX_TASKS		1000	/* ?o?^?X?N?? */
#define TASK_GDT0		3		/* TSS??GDT???????????A?^? */
#define MAX_TASKS_LV	100
#define MAX_TASKLEVELS	10
#define TASK_MAX_CPU		256	/* sanity ceiling, real count comes from the madt */	/* one run queue set per cpu */
struct TSS32 {
	int backlink, esp0, ss0, esp1, ss1, esp2, ss2, cr3;
	int eip, eflags, eax, ecx, edx, ebx, esp, ebp, esi, edi;
	int es, cs, ss, ds, fs, gs;
	int ldtr, iomap;
};
struct TASK {
	int sel, flags; /* sel??GDT?????^??? */
	int level, priority;
	struct FIFO32 fifo;
	struct TSS32 tss;
	struct SEGMENT_DESCRIPTOR ldt[2];
	struct CONSOLE *cons;
	int ds_base, cons_stack;
	struct FILEHANDLE *fhandle;
	int *fat;
	char *cmdline;
	unsigned char langmode, langbyte1;
	char name[12];
	int win_w, win_h;
	int protected;	/* 1 = core process, cannot be ended from taskmgr */
	struct TASK *parent;	/* parent task, NULL = root/kernel */
	int parent_pid;	/* parent task index, -1 = none */
	char cmd[64];	/* cached command line (process tree view) */
	unsigned int fpu;	/* 512B x87/sse image, 16B aligned, 0 = none */
	unsigned int fpu_raw;	/* raw memman pointer of that image */
	int home;		/* cpu that owns this task run queue */
	int migratable;		/* may be stolen by an idle cpu */
};
struct TASKLEVEL {
	int running; /* ?????A???^?X?N??? */
	int now; /* ????????A???^?X?N???????????????????????? */
	struct TASK *tasks[MAX_TASKS_LV];
};
struct TASKCPU {
	int tid;		/* task running here, -1 = none */
	int now_lv;
	char lv_change;
	int switches;		/* preemptions taken on this cpu */
	int steals;		/* tasks pulled from another cpu */
	struct TASKLEVEL level[MAX_TASKLEVELS];
};
struct TASKCTL {
	struct TASKCPU *cpu;	/* the queues live outside the heap block */
	struct TASK tasks0[MAX_TASKS];
};
extern struct TASKCTL *taskctl;
extern struct TIMER *task_timer;struct TASK *task_now(void);
int task_local_cpu(void);
void task_run_cpu(struct TASK *task, int cpu, int level, int priority);
void task_switch_cpu(int cpu);
struct TASK *task_cpu_take(int cpu);
void task_smp_test(void);
struct TASK *task_init(struct MEMMAN *memman);
struct TASK *task_alloc(void);
void task_run(struct TASK *task, int level, int priority);
void task_fpu_release(struct TASK *task);
void task_fpu_restore_now(void);
void task_fpu_test(void);
void task_switch(void);
void task_sleep(struct TASK *task);
void task_set_protected(struct TASK *task);
int task_is_protected(struct TASK *task);
void task_set_cmdline(struct TASK *task, char *cl);

/* cpustat.c : per-cpu / per-process cpu usage sampling */
void cpustat_init(void);
int cpustat_bsp(void);
void cpustat_tick_bsp(void);
void cpustat_tick_ap(int idx, int busy);
int cpustat_ncpu(void);
int cpustat_cpu_pct(int idx);
int cpustat_cpu_ticks(int idx);
int cpustat_total_pct(void);
int cpustat_task_pct(int pid);
int cpustat_task_ticks(int pid);
int cpustat_is_idle(int pid);

/* window.c */
void make_window8(unsigned char *buf, int xsize, int ysize, char *title, char act);
void make_grip8(unsigned char *buf, int xsize, int ysize);
void putfonts8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l);
void make_textbox8(struct SHEET *sht, int x0, int y0, int sx, int sy, int c);
void make_wtitle8(unsigned char *buf, int xsize, char *title, char act);
void change_wtitle8(struct SHEET *sht, char act);

/* generic vertical scrollbar widget (uilib-ready), see uiscroll.c */
struct SCROLLBAR {
	int x, y, w, h;
	int total, page, pos;
};
void scrl_init(struct SCROLLBAR *sb, int x, int y, int w, int h);
void scrl_set(struct SCROLLBAR *sb, int total, int page, int pos);
int scrl_maxpos(struct SCROLLBAR *sb);
void scrl_draw(struct SHEET *sht, struct SCROLLBAR *sb);
int scrl_hit(struct SCROLLBAR *sb, int x, int y);
/* thumb geometry + drag-position mapping (uiscroll.c) */
void scrl_thumb_rect(struct SCROLLBAR *sb, int *tx, int *ty, int *th);
int  scrl_pos_from_y(struct SCROLLBAR *sb, int y);

/* ===================== uilib reusable widgets ===================== */

/* push button */
struct UI_BUTTON {
	int x, y, w, h;
	char label[32];
	int hot;	/* pressed / hovered */
	int disabled;
};
void ui_button_init(struct UI_BUTTON *b, int x, int y, int w, int h, const char *label);
void ui_button_draw(struct SHEET *sht, struct UI_BUTTON *b);
int  ui_button_hit(const struct UI_BUTTON *b, int x, int y);

/* single-line text editor (state only; host owns painting).
   Used by the console command line, input boxes, registry value fields, etc. */
struct UI_EDIT {
	char *buf;		/* owned buffer, cap bytes */
	int cap;
	int len;
	int cur;		/* cursor index in buf */
	int changed;
};
void ui_edit_init(struct UI_EDIT *e, char *buf, int cap);
void ui_edit_insert_at(struct UI_EDIT *e, char c);
void ui_edit_backspace(struct UI_EDIT *e);
void ui_edit_del(struct UI_EDIT *e);
void ui_edit_left(struct UI_EDIT *e);
void ui_edit_right(struct UI_EDIT *e);
void ui_edit_home(struct UI_EDIT *e);
void ui_edit_end(struct UI_EDIT *e);
int  ui_edit_key(struct UI_EDIT *e, int key);	/* 256+code; 1=consumed */
int  ui_edit_cursor_x(struct UI_EDIT *e, int x0);
int  ui_edit_text_w(struct UI_EDIT *e);

/* checkbox */
struct UI_CHECK {
	int x, y, w, h;
	char label[32];
	int checked;
	int hot;
};
void ui_check_init(struct UI_CHECK *c, int x, int y, int w, int h, const char *label);
void ui_check_draw(struct SHEET *sht, struct UI_CHECK *c);
int  ui_check_hit(const struct UI_CHECK *c, int x, int y);
void ui_check_toggle(struct UI_CHECK *c);

/* progress bar */
struct UI_PROG {
	int x, y, w, h;
	int total, cur;
};
void ui_prog_init(struct UI_PROG *p, int x, int y, int w, int h);
void ui_prog_set(struct UI_PROG *p, int cur, int total);
void ui_prog_draw(struct SHEET *sht, struct UI_PROG *p);

/* single-select list */
struct UI_LIST {
	int x, y, w, h;
	char **items;
	int n;
	int sel;
	int rowh;
};
void ui_list_init(struct UI_LIST *l, int x, int y, int w, int h, char **items, int n);
void ui_list_sel(struct UI_LIST *l, int sel);
int  ui_list_hit(const struct UI_LIST *l, int x, int y);
void ui_list_draw(struct SHEET *sht, struct UI_LIST *l);

/* clipboard (text) */
void ui_clip_set(const char *s);
char *ui_clip_get(void);

/* ---- uilib2.c : form controls ---- */

/* radio button (exclusive within a group; host clears siblings on select) */
struct UI_RADIO {
	int x, y, w, h;
	char label[32];
	int checked;
	int hot;
};
void ui_radio_init(struct UI_RADIO *r, int x, int y, int w, int h, const char *label);
void ui_radio_draw(struct SHEET *sht, struct UI_RADIO *r);
int  ui_radio_hit(const struct UI_RADIO *r, int x, int y);
void ui_radio_select(struct UI_RADIO *r);

/* static label (align: UI_ST_LEFT/CENTER/RIGHT; frame: 1 = sunken box) */
#define UI_ST_LEFT	0
#define UI_ST_CENTER	1
#define UI_ST_RIGHT	2
struct UI_STATIC {
	int x, y, w, h;
	char text[64];
	int align;
	int frame;
};
void ui_static_init(struct UI_STATIC *s, int x, int y, int w, int h, const char *text, int align);
void ui_static_draw(struct SHEET *sht, struct UI_STATIC *s);

/* group box: caption border enclosing a cluster of controls */
struct UI_GROUP {
	int x, y, w, h;
	char caption[32];
};
void ui_group_init(struct UI_GROUP *g, int x, int y, int w, int h, const char *caption);
void ui_group_draw(struct SHEET *sht, struct UI_GROUP *g);

/* combo box: drop-down single-select (read-only list) */
struct UI_COMBO {
	int x, y, w, h;
	char **items;
	int n, sel;
	int open;
	int rowh;
};
void ui_combo_init(struct UI_COMBO *c, int x, int y, int w, int h, char **items, int n);
void ui_combo_set_sel(struct UI_COMBO *c, int sel);
int  ui_combo_toggle_open(struct UI_COMBO *c);
int  ui_combo_hit_field(const struct UI_COMBO *c, int x, int y);
int  ui_combo_hit_list(const struct UI_COMBO *c, int x, int y);
void ui_combo_draw(struct SHEET *sht, struct UI_COMBO *c);

/* multiline editor (host owns the flat buffer; lines split on '\n') */
struct UI_MEDIT {
	char *buf;
	int cap, len, cur;
	int topline, rowh, cols;
};
void ui_medit_init(struct UI_MEDIT *m, char *buf, int cap, int rowh, int cols);
void ui_medit_insert_at(struct UI_MEDIT *m, char c);
void ui_medit_backspace(struct UI_MEDIT *m);
void ui_medit_del(struct UI_MEDIT *m);
void ui_medit_left(struct UI_MEDIT *m);
void ui_medit_right(struct UI_MEDIT *m);
void ui_medit_home(struct UI_MEDIT *m);
void ui_medit_end(struct UI_MEDIT *m);
void ui_medit_up(struct UI_MEDIT *m);
void ui_medit_down(struct UI_MEDIT *m);
void ui_medit_enter(struct UI_MEDIT *m);
int  ui_medit_key(struct UI_MEDIT *m, int key);
int  ui_medit_line_count(const struct UI_MEDIT *m);
void ui_medit_draw(struct SHEET *sht, struct UI_MEDIT *m, int x, int y, int w, int h);

/* horizontal scrollbar (mirror of uiscroll.c) */
struct UI_HSCROLL {
	int x, y, w, h;
	int total, page, pos;
};
void ui_hscrl_init(struct UI_HSCROLL *s, int x, int y, int w, int h);
void ui_hscrl_set(struct UI_HSCROLL *s, int total, int page, int pos);
int  ui_hscrl_maxpos(struct UI_HSCROLL *s);
void ui_hscrl_thumb_rect(struct UI_HSCROLL *s, int *tx, int *ty, int *tw);
int  ui_hscrl_pos_from_x(struct UI_HSCROLL *s, int x);
void ui_hscrl_draw(struct SHEET *sht, struct UI_HSCROLL *s);
int  ui_hscrl_hit(struct UI_HSCROLL *s, int x, int y);

/* ---- uilib3.c : view controls ---- */

/* list-view report (multi-column) */
struct UI_LVCOL {
	int w;
	char title[32];
};
struct UI_LISTVIEW {
	int x, y, w, h;
	struct UI_LVCOL *cols;
	int ncol;
	char ***rows;
	int nrow;
	int sel, rowh, headh;
};
void ui_lv_init(struct UI_LISTVIEW *v, int x, int y, int w, int h, struct UI_LVCOL *cols, int ncol, char ***rows, int nrow);
void ui_lv_set_sel(struct UI_LISTVIEW *v, int sel);
int  ui_lv_hit(const struct UI_LISTVIEW *v, int x, int y);
void ui_lv_draw(struct SHEET *sht, struct UI_LISTVIEW *v);

/* tree view node (parent/child/sibling linked; open = expanded) */
struct UI_TNODE {
	char text[32];
	int parent;
	int child;
	int sibling;
	int open;
};
struct UI_TREE {
	int x, y, w, h;
	struct UI_TNODE *nodes;
	int n;
	int sel, rowh;
};
void ui_tree_init(struct UI_TREE *t, int x, int y, int w, int h, struct UI_TNODE *nodes, int n);
int  ui_tree_depth(const struct UI_TREE *t, int idx);
void ui_tree_toggle(struct UI_TREE *t, int idx);
int  ui_tree_hit(const struct UI_TREE *t, int x, int y);
void ui_tree_draw(struct SHEET *sht, struct UI_TREE *t);

/* tab control */
struct UI_TAB {
	int x, y, w, h;
	char **titles;
	int n, cur, tabh;
};
void ui_tab_init(struct UI_TAB *t, int x, int y, int w, int h, char **titles, int n);
void ui_tab_set_cur(struct UI_TAB *t, int cur);
int  ui_tab_hit(const struct UI_TAB *t, int x, int y);
void ui_tab_draw(struct SHEET *sht, struct UI_TAB *t);

/* checked list box (per-row flag in host-provided array) */
struct UI_CHECKLIST {
	int x, y, w, h;
	char **items;
	int n;
	int *checked;
	int sel, rowh;
};
void ui_cl_init(struct UI_CHECKLIST *c, int x, int y, int w, int h, char **items, int n, int *checked);
int  ui_cl_hit(const struct UI_CHECKLIST *c, int x, int y);
void ui_cl_toggle(struct UI_CHECKLIST *c, int idx);
void ui_cl_draw(struct SHEET *sht, struct UI_CHECKLIST *c);

/* splitter bar (horiz=1: bar runs horizontally, drag up/down) */
struct UI_SPLIT {
	int x, y, w, h;
	int horiz;
};
void ui_split_init(struct UI_SPLIT *s, int x, int y, int w, int h, int horiz);
int  ui_split_hit(const struct UI_SPLIT *s, int x, int y);
void ui_split_draw(struct SHEET *sht, struct UI_SPLIT *s);

/* ---- uilib4.c : frame / popup controls ---- */

/* message box layout (buttons: MB_OK / MB_OKCANCEL / MB_YESNO) */
#define MB_OK		1
#define MB_OKCANCEL	2
#define MB_YESNO	3
struct UI_MSGBOX {
	int x, y, w, h;
	char title[32];
	char text[128];
	int buttons;
};
void ui_msgbox_init(struct UI_MSGBOX *m, int x, int y, int w, int h, const char *title, const char *text, int buttons);
void ui_msgbox_draw(struct SHEET *sht, struct UI_MSGBOX *m);
int  ui_msgbox_hit(struct UI_MSGBOX *m, int x, int y); /* 1=OK/Yes, 2=Cancel/No, 0=none */

/* status bar: segmented panes */
struct UI_STATUSBAR {
	int x, y, w, h;
	char **parts;
	int n;
};
void ui_sb_init(struct UI_STATUSBAR *s, int x, int y, int w, int h, char **parts, int n);
void ui_sb_draw(struct SHEET *sht, struct UI_STATUSBAR *s);

/* toolbar: flat icon-button row */
struct UI_TOOLBAR {
	int x, y, w, h;
	char **btns;
	int n;
	int hot;
	int rowh;
};
void ui_tb_init(struct UI_TOOLBAR *t, int x, int y, int w, int h, char **btns, int n);
int  ui_tb_hit(const struct UI_TOOLBAR *t, int x, int y);
void ui_tb_draw(struct SHEET *sht, struct UI_TOOLBAR *t);

/* tooltip bubble */
struct UI_TOOLTIP {
	int x, y, w, h;
	char text[64];
};
void ui_tip_init(struct UI_TOOLTIP *t, int x, int y, const char *text);
void ui_tip_draw(struct SHEET *sht, struct UI_TOOLTIP *t);

/* trackbar / slider */
struct UI_TRACKBAR {
	int x, y, w, h;
	int min, max, val;
	int horiz;
};
void ui_track_init(struct UI_TRACKBAR *t, int x, int y, int w, int h, int min, int max, int horiz);
void ui_track_setval(struct UI_TRACKBAR *t, int val);
int  ui_track_pos_from_x(struct UI_TRACKBAR *t, int x);
void ui_track_draw(struct SHEET *sht, struct UI_TRACKBAR *t);

/* up-down spin */
struct UI_UPDOWN {
	int x, y, w, h;
	int min, max, val;
};
void ui_updown_init(struct UI_UPDOWN *u, int x, int y, int w, int h, int min, int max);
void ui_updown_setval(struct UI_UPDOWN *u, int val);
void ui_updown_step(struct UI_UPDOWN *u, int dir); /* dir +1 / -1 */
int  ui_updown_hit(const struct UI_UPDOWN *u, int x, int y); /* 1 up, 2 down, 0 none */
void ui_updown_draw(struct SHEET *sht, struct UI_UPDOWN *u);

/* picture box (host-provided bitmap; gdi_blit source) */
struct UI_PICTURE {
	int x, y, w, h;
	unsigned char *bmp;
	int sw, sh;
	int transparent;
};
void ui_pic_init(struct UI_PICTURE *p, int x, int y, int w, int h, unsigned char *bmp, int sw, int sh, int transparent);
void ui_pic_draw(struct SHEET *sht, struct UI_PICTURE *p);

/* property grid: name / value two columns */
struct UI_PROPGRID {
	int x, y, w, h;
	char **names;
	char **vals;
	int n, sel, rowh;
};
void ui_pg_init(struct UI_PROPGRID *g, int x, int y, int w, int h, char **names, char **vals, int n);
int  ui_pg_hit(const struct UI_PROPGRID *g, int x, int y);
void ui_pg_draw(struct SHEET *sht, struct UI_PROPGRID *g);

/* tray icon placeholder */
struct UI_TRAY {
	int x, y, w, h;
	int icon;
	char tip[16];
};
void ui_tray_init(struct UI_TRAY *t, int x, int y, int w, int h, int icon, const char *tip);
int  ui_tray_hit(const struct UI_TRAY *t, int x, int y);
void ui_tray_draw(struct SHEET *sht, struct UI_TRAY *t);

/* application timer (host polls ui_timer_tick once per system tick) */
struct UI_TIMER {
	int id;
	int period;
	int ticks;
	int expired;
};
void ui_timer_register(struct UI_TIMER *t, int id, int period);
void ui_timer_tick(struct UI_TIMER *t);
int  ui_timer_expired(struct UI_TIMER *t);

/* console.c */
struct CONSOLE {
	struct SHEET *sht;
	int cur_x, cur_y, cur_c;
	struct TIMER *timer;
	/* history ring + scroll state (console mirror of rendered rows) */
	char *ring;		/* hcap x hlin bytes */
	char *curline;	/* accumulating row, hlin bytes */
	struct SCROLLBAR *sb;
	int hcap, hlin;
	int hcnt;		/* committed rows currently in ring */
	int hstart;		/* absolute index of oldest ring row */
	int hpos;		/* view-top absolute index */
	int follow;		/* 1 = view follows tail */
	/* command-line history (separate from the output ring) */
	char *hist;		/* histcap x hlin bytes */
	int histn, histcap;
	int hist_pos;	/* browse index; -1 = editing the draft */
	char draft[64];	/* unsaved current line while browsing history */
	struct UI_EDIT edit;	/* single-line editor for the command prompt */
};
struct FILEHANDLE {
	char *buf;
	int size;
	int pos;
};
void console_task(struct SHEET *sheet, int memtotal, char *bootcmd, int appmode);
void cons_putchar(struct CONSOLE *cons, int chr, char move);
void cons_newline(struct CONSOLE *cons);
void cons_putstr0(struct CONSOLE *cons, char *s);
void cons_putrun(struct CONSOLE *cons, unsigned char *p, int n);
void cons_putstr1(struct CONSOLE *cons, char *s, int l);
void cons_runcmd(char *cmdline, struct CONSOLE *cons, int *fat, int memtotal);
void cmd_mem(struct CONSOLE *cons, int memtotal);
void cmd_cls(struct CONSOLE *cons);
void cmd_dir(struct CONSOLE *cons, char *path);
void cmd_exit(struct CONSOLE *cons, int *fat);
void cmd_start(struct CONSOLE *cons, char *cmdline, int memtotal);
void cmd_ncst(struct CONSOLE *cons, char *cmdline, int memtotal);
void cmd_langmode(struct CONSOLE *cons, char *cmdline);
void cmd_df(struct CONSOLE *cons);
void cmd_type(struct CONSOLE *cons, char *cmdline);
void cmd_write(struct CONSOLE *cons, char *cmdline);
void cmd_del(struct CONSOLE *cons, char *cmdline);
int cmd_app(struct CONSOLE *cons, int *fat, char *cmdline);
int *hrb_api(int edi, int esi, int ebp, int esp, int ebx, int edx, int ecx, int eax);
int *inthandler0d(int *esp);
int *inthandler0c(int *esp);
void hrb_api_linewin(struct SHEET *sht, int x0, int y0, int x1, int y1, int col);

/* ata.c : ATA PIO ?? */
int ata_init(void);

/* Alpha 1.78: ATAPI optical drive + ISO9660 */
struct ISOENT {
	char name[64];
	unsigned int lba;
	unsigned int size;
	int dir;
};
struct FAT32ENT;
/* Alpha 1.80: unified block device layer (blkdev.c) */
#define BLK_DISK	0
#define BLK_CDROM	1
struct BLKDEV {
	char name[8];
	int type;
	int bs;
	int ready;
	int (*probe)(void);
	int (*media)(void);
	unsigned int (*blocks)(void);
	unsigned int (*gen)(void);
	int (*read)(unsigned int lba, unsigned char *buf, int n);
	int (*write)(unsigned int lba, unsigned char *buf, int n);
	void (*model)(char *out);
	int (*eject)(void);
	int (*load)(void);
	int (*sense)(void);
	int (*check)(void);
};
int blk_init(void);
int blk_register(struct BLKDEV *d);
int blk_count(void);
struct BLKDEV *blk_at(int i);
struct BLKDEV *blk_cd(void);
struct BLKDEV *blk_disk(void);
int blk_cd_ready(void);
int blk_cd_media(void);
unsigned int blk_cd_blocks(void);
unsigned int blk_cd_gen(void);
int blk_cd_check(void);
int blk_cd_read(unsigned int lba, unsigned char *buf, int n);
void blk_cd_model(char *out);
int blk_cd_eject(void);
int blk_cd_load(void);
int blk_cd_sense(void);
int blk_readsect(unsigned int lba, unsigned char *buf);
int blk_writesect(unsigned int lba, unsigned char *buf);
unsigned int blk_disk_blocks(void);
void blk_disk_model(char *out);
/* Alpha 1.80: AHCI / SATA ATAPI (ahci.c) */
int ahci_init(void);
int ahci_ready(void);
/* ata.c helpers used by blkdev */
int ata_ready(void);
unsigned int ata_sectors(void);
/* pci.c: config space write */
void pci_cfg_write(int i, int off, unsigned int v);
int atapi_init(void);
int atapi_ready(void);
unsigned int atapi_blocks(void);
void atapi_model(char *out);
int atapi_last_sense(void);
int atapi_read(unsigned int lba, unsigned char *buf, int n);
int iso_mount(void);
int iso_ready(void);
unsigned int iso_total_blocks(void);
void iso_volume_id(char *out);
int iso_resolve(char *path, unsigned int *plba, unsigned int *psize, int *pdir);
int iso_list(char *path, struct ISOENT *out, int max);
int iso_read(char *path, unsigned char *buf, int maxlen, int *psize);
void iso_boot_dump(void);
char *iso_fmt_num(char *dst, unsigned int v);
int iso_sync(void);
int iso_joliet(void);
int iso_list_ent(char *path, struct FAT32ENT *out, int max);
unsigned char *iso_load(char *path, int *psize, int *palloc);
unsigned char *iso_load(char *path, int *psize, int *palloc);
int atapi_media_present(void);
unsigned int atapi_media_gen(void);
int atapi_media_check(void);
int atapi_last_key(void);
int atapi_eject(void);
int atapi_load(void);
int u2g_load(void);
int u2g_ready(void);
unsigned int u2g(unsigned int uc);
void ata_model(char *out);
int ata_init_d(int drive, unsigned int *psectors);
int ata_reads_n(int drive, unsigned int lba, unsigned char *buf, int n);
int ata_writes_n(int drive, unsigned int lba, unsigned char *buf, int n);
extern unsigned int ata_rd_bytes, ata_wr_bytes;
int os_install(struct CONSOLE *cons);
int tcp_connect(int slot, unsigned int ip, int port);
int tcp_write(int slot, unsigned char *d, int n);
int tcp_read(int slot, unsigned char *out, int max, int ms, int *got);
unsigned int tcp_seq_get(int slot);
void tcp_seq_set(int slot, unsigned int v);
void tcp_consume(int slot, int n);
void tcp_close(int slot);
int tcp_state_get(int slot);
/* file.c */ int f32_ok(void);
/* cn.c */ extern unsigned char *cn_font;
/* cn.c */ extern int cn_font_size;
/* cn.c */ int cn_full_count(void);
/* cn.c */ unsigned char *cn_full_data(void);
/* netcheck.c */ void netcheck_start(struct TASK *ctask);
/* netapp.c */ void ui_open_browser(void);
/* netapp.c */ void ui_open_ftp(void);
/* netapp.c */ void ui_open_ssh(void);
/* netapp.c */ int ftp_list_dir(char *host, char *dir, char *out, int omax, char *msg, int msz);
/* netapp.c */ int smb_probe(char *host, char *out, int omax, char *msg, int msz);

/* crypt.c */
void md5_digest(const unsigned char *data, int len, unsigned char out[16]);
void md4_digest(const unsigned char *data, int len, unsigned char out[16]);
void hmac_md5(const unsigned char *key, int klen, const unsigned char *data, int dlen, unsigned char out[16]);
int crypt_selftest(void);

/* ntlm.c */
void ntlm_hash(const char *password, unsigned char out16[16]);
void ntv2_hash(const unsigned char ntlm[16], const char *user, const char *domain, unsigned char out16[16]);
int ntlm_selftest(void);

/* smb2.c */
int smb2_login(char *host, char *user, char *pass, char *share, char *file,
	       char *puttext, int putlen,
	       char *out, int omax, char *msg, int msz);

int ata_readsect(unsigned int lba, unsigned char *buf);
int ata_writesect(unsigned int lba, unsigned char *buf);

/* file.c : FAT32 ???? */
struct FAT32ENT {
	char name[64];
	int attr;
	unsigned int cluster;
	unsigned int size;
	unsigned int cdate;	/* 创建日期字（FAT32 0x10） */
	unsigned int ctime;	/* 创建时间字（FAT32 0x0E） */
	unsigned int adate;	/* 访问日期字（FAT32 0x12） */
	unsigned int mdate;	/* 修改日期字（FAT32 0x18） */
	unsigned int mtime;	/* 修改时间字（FAT32 0x16） */
};
int f32_mount(unsigned int part_lba);
int f32_ready(void);
int f32_list(struct FAT32ENT *list, int max);
int f32_list_at(unsigned int dircl, struct FAT32ENT *list, int max);
int f32_find_at(unsigned int dircl, char *name, struct FAT32ENT *out);
int f32_count_at(unsigned int dircl);
unsigned int f32_cwd(void);
int f32_chdir(unsigned int cl);
struct FAT32ENT *f32_find(char *name);
struct FAT32ENT *f32_search_path(char *base, struct FAT32ENT *out);
unsigned char *f32_read(struct FAT32ENT *e, int *psize);
unsigned char *f32_readname(char *name, int *psize);
unsigned char *f32_read_at(unsigned int dircl, char *name, int *psize);
int f32_create(char *name, char *data, unsigned int size);
int f32_create_at(unsigned int dircl, char *name, char *data, unsigned int size);
int f32_mkdir_at(unsigned int dircl, char *name);
unsigned int f32_resolve(char *path, int create);
int f32_mkdir_path(char *path);
int f32_create_path(char *path, char *data, unsigned int size);
int f32_delete(char *name);
int f32_delete_at(unsigned int dircl, char *name);
int f32_rename_at(unsigned int dircl, char *oldname, char *newname);
int f32_copy_entry(unsigned int src_parent, unsigned int dst_parent, char *name);
int f32_set_attr_at(unsigned int dircl, char *name, int attr_mask, int attr_val);
void f32_info(char *s);
extern unsigned int f32_dbg[8];
extern unsigned int f32_dbg_ata;
extern unsigned int f32_dbg_lba;

/* tek.c */
int tek_getsize(unsigned char *p);
int tek_decomp(unsigned char *p, char *q, int size);

/* bootpack.c */
struct TASK *open_constask(struct SHEET *sht, unsigned int memtotal);
struct SHEET *open_console(struct SHTCTL *shtctl, unsigned int memtotal);

/* 6x6x6 palette cube (16..231) */
#define RGB6(r, g, b)	(0xFF000000 | ((r) * 0x330000) | ((g) * 0x3300) | ((b) * 0x33))

/* ---- v2 auto prototypes ---- */
/* bootpack.c */ void setname(char *d, char *s);/* bootpack.c */ void splash_show(int percent, char *msg);
/* bootpack.c */ int vbe_setmode(int w, int h);
/* bootpack.c */ void desktop_draw(void);
/* bootpack.c */ void taskbar_draw(void);
/* bootpack.c */ void close_guiwin(struct SHEET *sht);
/* bootpack.c */ int kernel_set_mode(int w, int h);
/* bootpack.c */ int kernel_cycle_mode(void);
/* bootpack.c */ void HariMain(void);
/* bootpack.c */ void keywin_off(struct SHEET *key_win);
/* bootpack.c */ void keywin_on(struct SHEET *key_win);
/* bootpack.c */ struct TASK *open_constask_cmd(struct SHEET *sht, unsigned int memtotal, char *cmd);
/* bootpack.c */ unsigned int memtotal_get(void);
/* bootpack.c */ struct SHEET *open_console_exec(char *cmd);
/* bootpack.c */ void close_constask(struct TASK *task);
/* bootpack.c */ void close_console(struct SHEET *sht);
/* bootpack.c */ int tick10_get(void);
/* console.c */ void cons_putcn(struct CONSOLE *cons, int b1, int b2);
/* console.c */ void cons_putnum(struct CONSOLE *cons, int v);
/* console.c */ void cmd_mode(struct CONSOLE *cons, char *cmdline);
/* console.c */ void cmd_time(struct CONSOLE *cons);
/* console.c */ void cmd_part(struct CONSOLE *cons);
/* console.c */ void cmd_view(struct CONSOLE *cons, char *cmdline);
/* console.c */ void cmd_ntfs(struct CONSOLE *cons);
/* console.c */ void cmd_ntfscat(struct CONSOLE *cons, char *cmdline);
/* mtask.c */ void task_add(struct TASK *task);
/* mtask.c */ void task_remove(struct TASK *task);
/* mtask.c */ void task_switchsub(void);
/* mtask.c */ void task_idle(void);
/* ntfs.c */ int ntfs_ready(void);
/* ntfs.c */ int ntfs_mount(unsigned int part_lba);
/* ntfs.c */ int ntfs_list(char *out, int maxlen);
/* ntfs.c */ unsigned char *ntfs_readfile(char *name, int *psize);
/* pe.c */ int pe_exec(unsigned char *p, int size, struct TASK *task, struct CONSOLE *cons);
/* pe.c */ int pe_find_resource(unsigned char *img, int soi, int type_id, int res_id, unsigned int *out_rva, unsigned int *out_size);
/* pe.c */ int cmd_exe(struct CONSOLE *cons, char *cmdline);
/* naskfunc.nas */ int pe_call_dllmain(unsigned int entry, unsigned int hinst, unsigned int reason, unsigned int reserved);
/* ntp.c */
/* assoc.c */
char *assoc_prog(char *name);
int assoc_open(struct CONSOLE *cons, char *name);
void cmd_assoc(struct CONSOLE *cons, char *line);
void cmd_open(struct CONSOLE *cons, char *name);
/* pkg.c */
int font_install(char *name);
void cmd_fontinst(struct CONSOLE *cons, char *line);
int pkg_install(char *name, int *psize);
void cmd_setup(struct CONSOLE *cons, char *rest);
void cmd_apps(struct CONSOLE *cons);
int pkg_update(int *papplied, int *pbytes);
void cmd_update(struct CONSOLE *cons);
/* pnp.c */
int pnp_scan(void);
int pnp_count(void);
void pnp_diag_gpu(void);

/* video.c : 显示后端抽象层 */
struct VIDEO_INFO;
void video_init(void);
struct VIDEO_INFO *video_info(void);
char *video_be_name(int be);
void svga_flush(int x, int y, int w, int h);
void cmd_lspci(struct CONSOLE *cons);
unsigned int pci_cfg_read(int dev, int fn, int off);
/* usb.c */
int usb_init(void);
int usb_ready(void);
int usb_io(void);
int usb_ports(void);
int usb_port_state(int i);
unsigned int usb_port_reg(int i);
int usb_event_count(void);
void usb_poll(void);
void cmd_usb(struct CONSOLE *cons);
/* sheet.c */ void sheet_refreshmap(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0);
/* sheet.c */ void sheet_refreshsub(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0, int h1);
/* ui.c */ void uipad(char *d, char *s, int n);
/* ui.c */ void uinum(char *d, unsigned int v);
/* ui.c */ void uicat(char *d, char *s);
/* ui.c */ int uilower(int c);
/* ui.c */ int uiext(char *name, char *ext);
/* ui.c */ struct SHEET *gui_open(int eip, char *title, int w, int h, int arg1, char *arg2, struct TASK **ptask);
/* ui.c */ void gui_close_self(struct SHEET *sht);
/* ui.c */ void fm_exec(struct SHEET *sht, char *name);
/* ui.c */ void fm_task(struct SHEET *sht, int dummy, char *arg);
/* ui.c */ void ui_open_files(void);
/* ui.c */ void ui_open_run(void);
/* ui.c */ void ui_open_mydocs(void);
/* ui.c */ void run_task(struct SHEET *sht, int dummy, char *arg);
/* ui.c */ void tm_draw(struct SHEET *sht);
/* ui.c */ void tm_task(struct SHEET *sht, int dummy, char *arg);
/* ui.c */ void ui_open_tasks(void);
/* ui.c */ void view_task(struct SHEET *sht, int dummy, char *name);
/* ui.c */ void ui_open_view(char *name);
/* ui.c */ void ui_open_view_iso(char *path, char *name);

/* ---- extra colors (lowercase aliases on 6x6x6 cube) ---- */
#define COL8_000080	RGB6(0, 0, 3)
#define COL8_0080ff	RGB6(0, 3, 5)
#define COL8_00ff00	RGB6(0, 5, 0)
#define COL8_00ffff	RGB6(0, 5, 5)
#define COL8_3c3c3c	RGB6(1, 1, 1)
#define COL8_6c6c6c	RGB6(2, 2, 2)
#define COL8_808080	RGB6(3, 3, 3)
#define COL8_a0a0a0	RGB6(3, 3, 3)
#define COL8_c6c6c6	RGB6(4, 4, 4)
#define COL8_ff0000	RGB6(5, 0, 0)
#define COL8_ffff00	RGB6(5, 5, 0)
#define COL8_ffffff		0xFFFFFFFF

#include "lang.h"

void cn_init(void);
int cn_ready(void);
int cn_is_lead(unsigned char c);
int cn_strwidth(char *s);
int putcn8_asc(unsigned char *buf, int xsize, int x, int y, int col, char *s);
void putcn8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l);
void cons_putcn(struct CONSOLE *cons, int b1, int b2);

/* ---- v4 : 系统信息 / 分区 / 新窗口 ---- */
/* sys.c */
struct DATETIME {
	int y, mo, d, h, mi, s, wd;
};
#define TZ_N	9
int lang_get(void);
void lang_set(int l);
int ntp_sync(unsigned int ip, int port, int timeout_ms, struct DATETIME *pout);
void rtc_write(struct DATETIME *dt);
void cmd_timesync(struct CONSOLE *cons, char *line);
int rtc_read(struct DATETIME *dt);
void time_now(struct DATETIME *dt);
int tz_count(void);
int tz_get(void);
void tz_set(int i);
int tz_offset(int i);
char *tz_name(int i);
char *weekday_name(int wd);
void dt_date_str(struct DATETIME *dt, char *s);
void dt_time_str(struct DATETIME *dt, char *s);

/* part.c */
struct PART {
	int used;
	int type;			/* MBR 类型字节 / GPT 探测结果（0x0c FAT32, 0x07 NTFS） */
	int boot;
	unsigned int lba;
	unsigned int sectors;
	int gpt;			/* 1 = 来自 GPT 分区项 */
	unsigned char gtype[16];	/* GPT 类型 GUID（混合端序，原样） */
	char name[24];			/* GPT 分区名（UTF-16 → ASCII） */
};
int part_scan(void);
int part_count(void);
struct PART *part_get(int i);
unsigned int disk_sectors(void);
int part_create(void);
int part_format(int i);
int part_delete(int i);
int part_mount(int i);
int part_scheme(void);			/* 0 = MBR, 1 = GPT */
int part_gpt_ok(void);			/* GPT 头/项 CRC 是否都通过 */
int part_togpt(void);			/* 把 MBR 磁盘转成 GPT（保留引导项） */
char *part_typename(int i);		/* "EFI 系统" / "基本数据" / "Linux" ... */

/* ata.c */
extern unsigned int ata_total_sectors;

/* file.c */
void f32_stat(unsigned int *o);
int f32_remount(unsigned int lba);
unsigned int f32_root(void);
unsigned int f32_cwd(void);
int f32_chdir(unsigned int cl);

/* window.c */
void window_set_title(struct SHEET *sht, char *title);

/* bootpack.c */
void lang_apply(int l);
void timebar_draw(void);
void kernel_shutdown(void);
void kernel_reboot(void);
void kernel_panic(char *stop, char *msg);

/* gdi.c : 图形设备接口 ------------------------------------------------ */
struct GDIDC {
	struct SHEET *sht;			/* 目标图层 */
	int ox, oy;					/* 画布原点（窗口坐标） */
	int cx0, cy0, cx1, cy1;		/* 裁剪矩形（窗口坐标） */
	int pen;					/* 画笔颜色 */
	int brush;					/* 画刷颜色 */
	int penw;					/* 画笔宽度 */
	int xor;					/* 1 = ROP_XOR（预览用，自反） */
	int px, py;					/* 当前点 */
	int dx0, dy0, dx1, dy1;		/* 脏矩形（窗口坐标） */
};
void gdi_init(struct GDIDC *dc, struct SHEET *sht, int x, int y, int w, int h);
void gdi_pen(struct GDIDC *dc, int col);
void gdi_brush(struct GDIDC *dc, int col);
void gdi_penw(struct GDIDC *dc, int w);
void gdi_xor(struct GDIDC *dc, int on);
void gdi_moveto(struct GDIDC *dc, int x, int y);
void gdi_pset(struct GDIDC *dc, int x, int y);
void gdi_hline(struct GDIDC *dc, int x0, int x1, int y);
void gdi_line(struct GDIDC *dc, int x0, int y0, int x1, int y1);
void gdi_lineto(struct GDIDC *dc, int x, int y);
void gdi_fillrect(struct GDIDC *dc, int x0, int y0, int x1, int y1);
void gdi_rect(struct GDIDC *dc, int x0, int y0, int x1, int y1);
void gdi_roundrect(struct GDIDC *dc, int x0, int y0, int x1, int y1, int r);
void gdi_arc4(struct GDIDC *dc, int cx, int cy, int r, int q);
void gdi_circle(struct GDIDC *dc, int cx, int cy, int r, int fill);
void gdi_ellipse(struct GDIDC *dc, int cx, int cy, int rx, int ry, int fill);
void gdi_poly(struct GDIDC *dc, int *pts, int n, int fill);
void gdi_text(struct GDIDC *dc, int x, int y, int col, int bg, char *s);
void gdi_gradv(struct GDIDC *dc, int x0, int y0, int x1, int y1, int c0, int c1);
void gdi_blit(struct GDIDC *dc, int x, int y, unsigned char *src, int sw, int sh, int transparent);
void gdi_flush(struct GDIDC *dc);
void gdi_clear(struct GDIDC *dc);
int gdi_rgb(int r, int g, int b);
extern int gdi_mx, gdi_my, gdi_btn;		/* 主循环每帧更新的鼠标状态 */

/* ui2.c */
void ui_open_disks(void);
void ui_open_disp(void);
void ui_open_drv(void);
void disp_boot_apply(void);
int drv_set(int i, int ch);
int drv_letter(int i, char *buf);
int drv_cd_letter(char *buf);
void ui_open_time(void);
void ui_open_panel(void);
void ui_open_devices(void);
void ui_open_net(void);
void ui_open_paint(void);
void ui_open_about(void);
void ui_open_mine(void);
void ui_open_note(void);
void ui_open_calc(void);
void ui_open_logview(void);
void ui_open_cdrom(void);
void ui_open_filedlg(int mode, char *doc, int doc_max, int *doc_len, const char *title);
int fd_get_result(void);
void ui_open_registry(void);
/* sys.c */ int cpu_longmode(void);
/* sys.c */ int cpu_nx(void);
/* sys.c */ void cpu_vendor(char *out);
/* sys.c */ void cpu_brand(char *out);
/* sys.c */ void cpu_id32(unsigned int leaf, unsigned int *out);
/* sys.c */ void cpu_id32_sub(unsigned int leaf, unsigned int sub, unsigned int *out);
/* sound.c */ int sound_init(struct MEMMAN *memman);
/* sound.c */ int sound_ready(void);
/* sound.c */ int sound_play_wav(unsigned char *w, int len, char *msg, int msz);
/* sound.c */ void sound_beep(int freq, int ms);
/* sound.c */ void sound_set_vol(int v);
/* sound.c */ int sound_get_vol(void);
/* sound.c */ void sound_set_mute(int m);
/* sound.c */ int sound_get_mute(void);
void paint_task(struct SHEET *sht, int dummy, char *arg);
void about_task(struct SHEET *sht, int dummy, char *arg);
void reg_task(struct SHEET *sht, int dummy, char *arg);
void netw_task(struct SHEET *sht, int dummy, char *arg);
void disk_task(struct SHEET *sht, int dummy, char *arg);
void dt_task(struct SHEET *sht, int dummy, char *arg);
void cp_task(struct SHEET *sht, int dummy, char *arg);
void dev_task(struct SHEET *sht, int dummy, char *arg);
void ui_open_view_ex(char *name, unsigned int dircl);

/* reg.c : 注册表 ------------------------------------------------------ */
void reg_init(void);
char *reg_get(char *key);
int reg_geti(char *key, int def);
int reg_set(char *key, char *val);
void reg_expand(char *src, char *dst, int max);
int reg_save(void);
int reg_count(void);
char *reg_key(int i);
char *reg_val(int i);

/* menu.c : 右键菜单 --------------------------------------------------- */
void menu_pop(int x, int y, char **items, int *ids, int n, struct SHEET *owner);
void menu_close(void);
int menu_visible(void);
int menu_pick(int mx, int my);
/* bootpack.c : 桌面右键菜单动作 */
void desktop_menu_action(int id);

/* net.c */
int net_init(struct MEMMAN *memman);
void ndbg(char *s);
void serial_init(void);
void net_start(struct MEMMAN *memman);
void net_task(void);
void net_service(void);
int net_dhcp(void);
int net_ping(unsigned int ip, int timeout_ms, unsigned int *pms);
int net_resolve(char *name, unsigned int *pip);
int net_http(char *host, char *path, unsigned int ip, int port, unsigned char *out, int max, int *plen);
int net_arp(unsigned int ip, int wait_ms);
int net_udp_send(unsigned int dst, unsigned int sport, unsigned int dport, unsigned char *data, int len);
void ntp_input(unsigned char *p, int len);
void net_diag(char *out, int max);
unsigned int net_parse_ip(char *s);
void net_ip_str(char *d, unsigned int ip);
void dhcp_input(unsigned char *p, int len);
void dns_input(unsigned char *p, int len);
extern int net_ready;
extern int net_dhcp_ok;
extern unsigned char net_mac[6];
extern unsigned int net_ip, net_mask, net_gw, net_dns;
extern unsigned int net_tx_pk, net_rx_pk, net_tx_by, net_rx_by;

/* ---- v11 : user.c ---- */
extern int g_cur_user;
extern int g_need_setup;
extern int g_mouse_x, g_mouse_y, g_mouse_btn;
void user_init(void);
int user_count(void);
int user_at(int n);
int user_find(char *name);
int user_add(char *name, char *pass, int admin, int avatar);
int user_del(int idx);
void user_save(void);
void ui_open_logon(void);
void ui_open_power(void);
struct SHEET *ui_logon_sheet(void);
void demo_poll(void);
extern int g_demo;
extern int g_logon_done;
void ui_open_users(void);
/* recycle.c */
unsigned int recycle_dir(void);
int recycle_count(void);
int recycle_put(unsigned int dircl, char *name);
void ui_open_recycle(void);
/* wallpaper.c */
extern struct SHEET *sht_back_g;
extern int g_wall;
extern int g_desk_built;
int wall_load_bmp(char *name);
void wall_apply(int repaint);
/* dwm.c : 桌面窗口管理器（合成/GDI 由 dwm.exe 承担） */
struct DWMCMD;
int dwm_active(void);
int dwm_state(void);
struct TASK *dwm_start(void);
void dwm_task_main(void);
unsigned char *dwm_buf_alloc(int w, int h, int col_inv);
void dwm_buf_free(unsigned char *buf, int size);
int dwm_sid_of(unsigned char *buf);
struct DWMCMD *dwm_newcmd(int op, int sid);
int dwm_commit(struct DWMCMD *c);
void dwm_sync(void);
void dwm_present(int x0, int y0, int x1, int y1);
void dwm_flush(void);
void dwm_batch_begin(void);
void dwm_batch_end(void);
int dwm_submit_count(void);
int dwm_busy(void);
int dwm_pix_count(void);
int dwm_present_count(void);
void dwm_layer(struct SHEET *sht);
void dwm_layer_all(struct SHTCTL *ctl);
void dwm_sheet_bind(struct SHEET *sht);
void dwm_fallback(char *why);
void dwm_poll(void);
void dwm_tick(void);
void dwm_log(char *s);
int dwm_api_attach(int heap_off, int heap_size);
int dwm_api_wait(int ms);
int dwm_api_getcmd(int dst, int max);
int dwm_api_present(int src_off, int x, int y, int w, int h);
int dwm_api_done(void);
void dwm_dump_layers(void);
void dwm_set_title(unsigned char *buf, char *title, int act);
/* search.c */
void ui_open_search(void);
/* jpeg.c */
int jpg_draw(unsigned char *src, int len, unsigned char *dst, int dststride, int ox, int oy, int maxw, int maxh, int *poutw, int *pouth);
/* viewer.c */
int bmp_draw(unsigned char *p, int sz, unsigned char *dst, int stride, int ox, int oy, int maxw, int maxh, int *poutw, int *pouth);
void ui_open_image(char *name);
/* dbg.c */
void dbg_putc(int c);
void dbg_str(char *s);
void dbg_hex(unsigned int v);
void dbg_dec(int v);
void dbg_num(char *tag, int v);
/* log.c */
int log_put(char *s);
int log_dump(int kb);
unsigned char *log_read(int *psz);
void ui_open_newuser(void);
void logon_task(struct SHEET *sht, int dummy, char *arg);
void uadm_task(struct SHEET *sht, int dummy, char *arg);
void unew_task(struct SHEET *sht, int dummy, char *arg);
void uadm_refresh(void);
void user_apply_session(void);
void user_logoff(void);
void user_switch(void);
void user_set_setup_done(void);
char *user_name(void);
char *user_login(void);
int user_admin(void);
int user_avatar_of(int idx);
int user_logged_count(void);
char *user_name_at(int idx);
int user_admin_at(int idx);
int user_used_at(int idx);
void user_avatar(struct GDIDC *dc, int cx, int cy, int r, int n);
void utxt(struct SHEET *sht, int x, int y, int c, int b, char *s);
int utxt_w(char *s);

/* ---- v11 : svc.c ---- */
int svc_init(void);
int svc_count(void);
char *svc_name(int i);
char *svc_desc(int i);
int svc_state(int i);
int svc_starttype(int i);
int svc_start(int i);
int svc_stop(int i);
int svc_set_auto(int i, int auto_start);
void ui_open_services(void);
void svc_task(struct SHEET *sht, int dummy, char *arg);

/* ---- v11 : sched.c ---- */
int sched_init(void);
int sched_count(void);
char *sched_name(int i);
char *sched_cmd(int i);
int sched_every(int i);
int sched_enabled(int i);
int sched_last(int i);
int sched_add(char *name, char *cmd, int every);
int sched_del(int i);
int sched_enable(int i, int en);
void sched_poll(void);
void ui_open_sched(void);
void sched_task(struct SHEET *sht, int dummy, char *arg);

/* ---- v11 : gp.c ---- */
int gp_init(void);
int gp_count(void);
char *gp_name(int i);
char *gp_value(int i);
int gp_get(int i);
void gp_set(int i, int v);
void ui_open_gpedit(void);
void gp_task(struct SHEET *sht, int dummy, char *arg);

/* ---- v11 : tm2.c ---- */
void ui_open_tasks2(void);
void tm2_task(struct SHEET *sht, int dummy, char *arg);
int tm2_cpu_usage(void);
int tm2_mem_used(void);
int tm2_mem_total(void);

/* ---- v11 : bootpack.c 导出 ---- */
void desktop_refresh_all(void);
void desk_close_all(void);
extern int g_cur_res;

/* ---- v11 : 消息宏（与 ui.c 内定义一致，加保护避免重定义） ---- */
#ifndef MSG_CLICK
#define MSG_CLICK	0x2000
#endif
#ifndef MSG_RCLICK
#define MSG_RCLICK	0x2004
#endif
#ifndef MSG_UP
#define MSG_UP		0x1048
#endif
#ifndef MSG_DOWN
#define MSG_DOWN	0x1050
#endif
#ifndef MSG_WHEEL
#define MSG_WHEEL	0x1060
#endif
#ifndef MSG_CLOSE
#define MSG_CLOSE	4
#endif
#ifndef MSG_LANG
#define MSG_LANG	0x3000
#endif
#ifndef MSG_IME
#define MSG_IME		0x3101
#endif

/* 输入法（ctfmon）：拼音 -> 汉字候选 */
struct IME_ENT {
	char *py;
	unsigned short gb;
};
extern const struct IME_ENT ime_tab[];
extern const int ime_tab_n;
extern int ime_on;
int ime_cands(const char *py, unsigned short *out, int max);
void ime_toggle(void);
void ui_open_schednew(void);
void snew_task(struct SHEET *sht, int dummy, char *arg);
void sched_save(void);
int svc_running(char *name);
void svc_save(void);
void desk_next_wall(void);
int gp_state_raw(int i);
void gp_save(void);
extern int g_loop_cnt;
unsigned int mem_total_kb(void);

/* ---- v11 : font.c ---- */
unsigned char *cn_glyph_at(unsigned char b1, unsigned char b2);
int cn_embedded(void);
void fnt_vec_char(unsigned char *buf, int xsize, int x, int y, int col, char ch, int scale);
int fnt_vec_w(int scale);
int fnt_vec_h(int scale);
void fnt_aa_blit(unsigned char *buf, int xsize, int ox, int oy, int col,
	unsigned char *bits, int gw, int gh, int scale);
int font_vec_text(unsigned char *buf, int xsize, int x, int y, int col, char *s, int scale);
int font_vec_width(char *s, int scale);
int font_text(unsigned char *buf, int xsize, int x, int y, int col, char *s, int scale);
int font_text_width(char *s, int scale);

void pci_scan(void);
int pci_count(void);
int pci_get(int i, unsigned int *id, unsigned int *cls, unsigned int *bsf);
unsigned int pci_cfg_reg(int i, int off);
void pci_hex(char *d, unsigned int v, int n);
char *pci_classname(unsigned int cls);

/* spd.c : SMBus/EE1004 内存型号 */
void spd_mem_info(char *out, int omax);

void drvreg_scan(void);
int drvreg_count(void);
char *drvreg_name(int i, int *state);
void drvreg_hex(char *d, unsigned int v);
int drvreg_bound_count(void);
int drvreg_kind(int i);
char *drvreg_kind_name(int kind);
int drvreg_load_sys(char *img, int size);

/* smp.c : 32-bit SMP foundation (ACPI MADT / LAPIC / AP bring-up / IPI) */
struct SMPCPU;
void smp_trampoline_reserve(struct MEMMAN *memman);
int smp_early(void);
void smp_init(struct MEMMAN *memman);
void smp_ap_enter(void);
void smp_ipi_handler(int vec);
int smp_this_cpu(void);
int smp_cpu_count(void);
int smp_max_cpu(void);	/* per-cpu table capacity */
int smp_online_count(void);
int smp_cpu_apic(int idx);
int smp_is_bsp(void);
int smp_lock(volatile int *lk);
void smp_unlock(volatile int *lk, int flags);
int xchg32(int *ptr, int val);
void smp_invlpg(unsigned int vaddr);
int smp_tss_load(int idx);
unsigned int smp_cpu_tss_sel(int idx);
void smp_cpu_set_task(int idx, int on);
int smp_cpu_in_task(int idx);
int smp_call(int idx, unsigned int (*fn)(unsigned int, unsigned int), unsigned int a, unsigned int b, unsigned int *ret);
int smp_parallel(unsigned int (*fn)(unsigned int, unsigned int), unsigned int base, unsigned int len, unsigned int *out);
unsigned int smp_tsc(void);
void smp_bkl_enter(int cls);
void smp_bkl_leave(void);
void smp_bkl_enter_cls(int cls);
int smp_bkl_contend_count(void);
void smp_lapic_timer_start(unsigned int count);
int smp_preempt_enable(int on);
int smp_bkl_order_bad_count(void);
void smp_ctx_switch(unsigned int *save_esp, unsigned int load_esp);
void smp_cpuid(int leaf, int sub, unsigned int *out);
void asm_fxsave(void *p);
void asm_fxrstor(void *p);
unsigned int asm_fpu_enable(void);
unsigned int asm_fpu_getcw(void);
void asm_fpu_setcw(unsigned int w);
int smp_job_submit(unsigned int (*fn)(unsigned int, unsigned int), unsigned int a, unsigned int b);
void asm_inthandler80(void);
void asm_inthandler81(void);
void asm_inthandler82(void);
void asm_inthandler83(void);
void asm_inthandler_ff(void);


/* pg.c : 32-bit paging base (identity map, PSE for the MMIO window) */
int pg_init(struct MEMMAN *man, struct BOOTINFO *binfo, unsigned int ram_top);
int pg_enable(void);
int pg_is_on(void);
unsigned int pg_kernel_cr3(void);
unsigned int pg_probe(unsigned int va);
int pg_map_user(unsigned int va, unsigned int pa, unsigned int attr);
unsigned int pg_unmap_4k(unsigned int va);
void pg_restore_4k(unsigned int va, unsigned int ent);
void pg_fault(unsigned int cr2, unsigned int err);
unsigned int pg_fault_count(void);
void pg_selftest(void);
unsigned int pg_as_new(void);
int pg_as_map4k(unsigned int pd, unsigned int va, unsigned int pa);
int pg_as_unmap4k(unsigned int pd, unsigned int va);
unsigned int pg_as_probe(unsigned int pd, unsigned int va);
void pg_as_free(unsigned int pd);
unsigned int pg_as_count(void);
unsigned int pg_as_switches(void);
void pg_as_use(unsigned int pd);
void pg_as_selftest(void);
void task_set_pd(struct TASK *t, unsigned int pd);
void task_set_cr3_all(unsigned int cr3);
extern int task_max_cpu;	/* live core count for the task queues */
void smp_tss_set_cr3_all(unsigned int cr3);

extern struct TASK *task_idle_task;

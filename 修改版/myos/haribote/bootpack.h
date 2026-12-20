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
void load_tr(int tr);
void asm_inthandler0c(void);
void asm_inthandler0d(void);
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
};
struct TASKLEVEL {
	int running; /* ?????A???^?X?N??? */
	int now; /* ????????A???^?X?N???????????????????????? */
	struct TASK *tasks[MAX_TASKS_LV];
};
struct TASKCTL {
	int now_lv; /* ????????~??x?? */
	char lv_change; /* ????^?X?N?X?C?b?`?^????A???x????????????????????????? */
	struct TASKLEVEL level[MAX_TASKLEVELS];
	struct TASK tasks0[MAX_TASKS];
};
extern struct TASKCTL *taskctl;
extern struct TIMER *task_timer;
struct TASK *task_now(void);
struct TASK *task_init(struct MEMMAN *memman);
struct TASK *task_alloc(void);
void task_run(struct TASK *task, int level, int priority);
void task_switch(void);
void task_sleep(struct TASK *task);

/* window.c */
void make_window8(unsigned char *buf, int xsize, int ysize, char *title, char act);
void make_grip8(unsigned char *buf, int xsize, int ysize);
void putfonts8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l);
void make_textbox8(struct SHEET *sht, int x0, int y0, int sx, int sy, int c);
void make_wtitle8(unsigned char *buf, int xsize, char *title, char act);
void change_wtitle8(struct SHEET *sht, char act);

/* console.c */
struct CONSOLE {
	struct SHEET *sht;
	int cur_x, cur_y, cur_c;
	struct TIMER *timer;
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
int ata_init_d(int drive, unsigned int *psectors);
int ata_reads_n(int drive, unsigned int lba, unsigned char *buf, int n);
int ata_writes_n(int drive, unsigned int lba, unsigned char *buf, int n);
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
/* pe.c */ int cmd_exe(struct CONSOLE *cons, char *cmdline);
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
void ui_open_time(void);
void ui_open_panel(void);
void ui_open_devices(void);
void ui_open_net(void);
void ui_open_paint(void);
void ui_open_about(void);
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
int dwm_submit_count(void);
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

void drvreg_scan(void);
int drvreg_count(void);
char *drvreg_name(int i, int *state);
void drvreg_hex(char *d, unsigned int v);
int drvreg_bound_count(void);
int drvreg_kind(int i);
char *drvreg_kind_name(int kind);
int drvreg_load_sys(char *img, int size);

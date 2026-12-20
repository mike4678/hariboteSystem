/* MyOS 2.0 内核主程序 (基于 harib27f + FAT32) */

#include "bootpack.h"
#include <stdio.h>

#define KEYCMD_LED		0xed

/* ---- 任务栏 ---- */
#define TASKBAR_H		28
struct TBTN {
	int x0, x1, id;
	struct SHEET *sht;
};
static struct TBTN tb_btn[32];
void volbtn_draw(void);
void vol_panel_draw(void);
int vol_panel_hit(int mx, int my);
static int tb_nbtn = 0;
static int tb_time_slot = -1;
static char tb_info[64];

static struct SHTCTL *shtctl_g = 0;
struct SHEET *sht_back_g = 0;
static struct SHEET *key_win_g = 0;
static struct SHEET *sht_mouse_g = 0;
static unsigned int memtotal_g = 0;
static int uptime_10 = 0;
static int tick10_g = 0;
int mouse_pk_g = 0;		/* 已收到的鼠标数据包数（调试） */

/* 启动模式：0=正常 1=安全模式 2=安全模式+网络 3=仅命令行 */
int g_boot_mode = 0;
static int hb_1s = 0;
int g_wall = 0;			/* 壁纸样式 0..3 */
int g_net_ok = 0;		/* 网络是否已初始化 */
int g_dbg_focusw = -1;
int g_dbg_top = -1;
int g_demo = 0;			/* 0 = 真正登录（Administrator 默认空密码，回车即进） */
int g_logon_done = 0;		/* 1 = 已有用户登录，演示窗口开始工作 */
int g_desk_built = 0;		/* 1 = 登录后桌面已创建 */

/* 10ms 节拍累计（双击判定用） */
int tick10_get(void)
{
	return tick10_g;
}

/* ---- 启动画面用调色板 16..47 ---- */

/* 简易字符串复制（内核不链接 libc） */
void setname(char *d, char *s)
{
	int i;
	for (i = 0; i < 11 && s[i] != 0; i++) {
		d[i] = s[i];
	}
	d[i] = 0;
	return;
}

static void vfill(unsigned char *v, int w, int x0, int y0, int x1, int y1, int c)
{
	int x, y;
	for (y = y0; y <= y1; y++) {
		for (x = x0; x <= x1; x++) {
			v[y * w + x] = c;
		}
	}
	return;
}

static void vtext(unsigned char *v, int w, int x, int y, int col, int scale, char *s)
{
	extern char hankaku[4096];
	int i, px, py, bx, by, bits;
	for (i = 0; s[i] != 0; i++) {
		unsigned char *f = (unsigned char *) hankaku + ((unsigned char) s[i]) * 16;
		for (py = 0; py < 16; py++) {
			bits = f[py];
			for (px = 0; px < 8; px++) {
				if ((bits & (0x80 >> px)) != 0) {
					for (by = 0; by < scale; by++) {
						for (bx = 0; bx < scale; bx++) {
							int X = x + px * scale + bx, Y = y + py * scale + by;
							v[Y * w + X] = col;
						}
					}
				}
			}
		}
		x += 8 * scale;
	}
	return;
}

/* ---- 实心圆点 ---- */
static void vdot(unsigned char *v, int w, int cx, int cy, int r, int col)
{
	int dx, dy;
	for (dy = -r; dy <= r; dy++) {
		for (dx = -r; dx <= r; dx++) {
			if (dx * dx + dy * dy <= r * r) {
				v[(cy + dy) * w + (cx + dx)] = col;
			}
		}
	}
	return;
}

/* ---- 纯忙等（不依赖中断 / timer） ---- */
static void spin_loop(int n)
{
	volatile int i;
	for (i = 0; i < n; i++) {
		;
	}
	return;
}

/* ---- 四色窗格标志（正中） ---- */
static void splash_logo(unsigned char *v, int w, int x, int y, int s)
{
	int h1 = s / 2, gap = s / 16;
	if (gap < 2) {
		gap = 2;
	}
	vfill(v, w, x, y, x + h1 - gap - 1, y + h1 - gap - 1, COL8_ff0000);
	vfill(v, w, x + h1 + gap, y, x + s - 1, y + h1 - gap - 1, COL8_00ff00);
	vfill(v, w, x, y + h1 + gap, x + h1 - gap - 1, y + s - 1, COL8_0000FF);
	vfill(v, w, x + h1 + gap, y + h1 + gap, x + s - 1, y + s - 1, COL8_ffff00);
	return;
}

/* ---- 右上角 Source(c) ---- */
static void splash_sign(unsigned char *v, int w, int sw)
{
	int i;
	char *s = "Source(c)";
	int n = 9;
	for (i = 0; i < n; i++) {
		;
	}
	vtext(v, w, sw - 12 - n * 8, 12, COL8_848484, 1, s);
	return;
}

/* ---- 启动开场动画：圆点自下而上汇聚成球，再转圈 ---- */
void splash_anim(void)
{
	static signed char dx[12] = { 64, 55, 32, 0, -32, -55, -64, -55, -32, 0, 32, 55 };
	static signed char dy[12] = { 0, 32, 55, 64, 55, 32, 0, -32, -55, -64, -55, -32 };
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *v;
	int w, h, cx, cy, lx, ly, ls, R, f, i, k, t, y0, tx, ty, bx, by, r;

	v = binfo->vram;
	w = binfo->scrnx;
	h = binfo->scrny;
	cx = w / 2;
	cy = h / 2 + 40;
	ls = 72;
	lx = cx - ls / 2;
	ly = cy - 205;
	R = 58;
	y0 = h - 16;

	for (f = 0; f < 108; f++) {
		vfill(v, w, 0, 0, w - 1, h - 1, COL8_000000);
		splash_logo(v, w, lx, ly, ls);
		splash_sign(v, w, w);
		if (f < 100) {
			char *tip = "MyOS 11.0";
			vtext(v, w, cx - 4 * 8 * 2, cy + 96, COL8_3c3c3c, 2, tip);
		}

		for (i = 0; i < 12; i++) {
			if (f < 40) {
				/* 阶段一：从下方依次升起，排到圆周上 */
				k = i;
				t = (f - i * 2) * 100 / 34;
				if (t < 0) {
					t = 0;
				}
				if (t > 100) {
					t = 100;
				}
				tx = cx + (dx[k] * R) / 64;
				ty = cy + (dy[k] * R) / 64;
				bx = tx;
				by = y0 + ((ty - y0) * t) / 100;
				r = 3 + t / 40;
			} else if (f < 66) {
				/* 阶段二：绕圈旋转 */
				k = (i + (f - 40) / 3) % 12;
				bx = cx + (dx[k] * R) / 64;
				by = cy + (dy[k] * R) / 64;
				r = 5;
			} else if (f < 84) {
				/* 阶段三：向中心收拢，汇成一个球 */
				k = (i + (f - 40) / 3) % 12;
				t = (f - 66) * 100 / 18;
				if (t > 100) {
					t = 100;
				}
				bx = cx + (dx[k] * R * (100 - t)) / 6400;
				by = cy + (dy[k] * R * (100 - t)) / 6400;
				r = 5 - t / 34;
				if (r < 2) {
					r = 2;
				}
			} else {
				/* 阶段四：只留中心球，外围不再画点 */
				bx = cx;
				by = cy;
				r = 0;
			}
			if (r > 0) {
				vdot(v, w, bx, by, r, COL8_ffffff);
			}
		}

		if (f >= 80) {
			/* 中心球 */
			t = (f - 80) * 100 / 10;
			if (t > 100) {
				t = 100;
			}
			r = (6 + t * 6 / 100);
			vdot(v, w, cx, cy, r, COL8_ffffff);
			/* 转圈加载：外圈 8 个点跑马 */
			for (i = 0; i < 8; i++) {
				k = (i + (f - 84) / 2) % 8;
				if (k < 5) {
					int a = i * 8;
					int px = cx + (dx[a % 12] * (R + 8)) / 64;
					int py = cy + (dy[a % 12] * (R + 8)) / 64;
					vdot(v, w, px, py, 3, COL8_00ffff);
				}
			}
			if (f < 84) {
				/* 收拢阶段不外圈 */
			}
		}
		spin_loop(2500000);
	}
	return;
}
/* 启动画面：直接绘到 VRAM（静态进度画面） */
void splash_show(int percent, char *msg)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *v = binfo->vram;
	int w = binfo->scrnx, h = binfo->scrny;
	int x, y, lx, ly, lw, bx, by, bw;

	/* 背景：上下渐变黑 → 深蓝 */
	for (y = 0; y < h; y++) {
		int t = y * 3 / h;
		int c = RGB6(0, 0, t);
		for (x = 0; x < w; x++) {
			v[y * w + x] = c;
		}
	}

	/* 正中：四色窗格 */
	lx = w / 2 - 56;
	ly = h / 2 - 150;
	if (ly < 20) {
		ly = 20;
	}
	splash_logo(v, w, lx, ly, 112);

	/* 主标题 */
	{
		char *tt = "MyOS";
		bw = 4 * 8 * 5;
		bx = (w - bw) / 2;
		by = ly + 132;
		vtext(v, w, bx, by, COL8_ffffff, 5, tt);
		vtext(v, w, bx + bw + 24, by + 10, COL8_00ffff, 4, "11.0");
	}

	/* 副标题 */
	{
		char *sub = "MyOS 11.0  /  FAT32 + NTFS + GPT + PE(DLL)  /  32-bit";
		int len = 0;
		while (sub[len] != 0) {
			len++;
		}
		vtext(v, w, (w - len * 8) / 2, by + 118, COL8_848484, 1, sub);
	}

	/* 右上角 */
	splash_sign(v, w, w);

	/* 进度条 */
	bw = w / 2;
	if (bw > 420) {
		bw = 420;
	}
	bx = (w - bw) / 2;
	by = h - h / 5;
	vfill(v, w, bx - 2, by - 2, bx + bw + 2, by + 16, COL8_3c3c3c);
	vfill(v, w, bx, by, bx + bw, by + 14, COL8_000000);
	lw = (bw - 4) * percent / 100;
	if (lw > 0) {
		vfill(v, w, bx + 2, by + 2, bx + 2 + lw, by + 12, COL8_00ffff);
	}

	/* 百分比 + 消息 */
	if (msg != 0) {
		if (cn_ready() != 0) {
			putcn8_asc(v, w, bx, by + 26, COL8_c6c6c6, msg);
		} else {
			vtext(v, w, bx, by + 26, COL8_c6c6c6, 1, msg);
		}
	}
	{
		char s[8];
		int p = percent;
		s[0] = '0' + (p / 10) % 10;
		s[1] = '0' + p % 10;
		s[2] = '%';
		s[3] = 0;
		vtext(v, w, bx + bw - 24, by + 26, COL8_ffffff, 1, s);
	}
	return;
}
/* ============ 启动选项菜单（图形界面，中文） ============ */
static void boot_menu_draw(int sel, int left, int n)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *v = binfo->vram;
	int w = binfo->scrnx, h = binfo->scrny;
	int cx = w / 2, cy = h / 2;
	int hh = 56 + n * 48 + 60;
	int x0, x1, y0, y1;
	int i, y;
	char *items[4];
	char s[4];

	x0 = cx - 300;
	x1 = cx + 300;
	y0 = cy - hh / 2;
	y1 = y0 + hh;

	items[0] = L_BM_1;
	items[1] = L_BM_2;
	items[2] = L_BM_3;
	items[3] = L_BM_4;
	if (n == 2) {
		items[1] = L_BM_3;		/* F8 高级菜单：MyOS 2026 / 带网络的安全模式 */
	}

	boxfill8(v, w, RGB6(0, 0, 2), 0, 0, w - 1, h - 1);
	/* 外框 + 面板 */
	boxfill8(v, w, COL8_000000, x0 - 1, y0 - 1, x1 + 1, y1 + 1);
	boxfill8(v, w, COL8_c6c6c6, x0, y0, x1, y1);
	boxfill8(v, w, COL8_ffffff, x0, y0, x1, y0 + 1);
	/* 标题栏 */
	boxfill8(v, w, COL8_000084, x0 + 2, y0 + 2, x1 - 2, y0 + 36);
	boxfill8(v, w, COL8_0080ff, x0 + 12, y0 + 12, x0 + 25, y0 + 25);
	boxfill8(v, w, COL8_00ffff, x0 + 27, y0 + 12, x0 + 40, y0 + 25);
	putcn8_asc(v, w, x0 + 52, y0 + 10, COL8_ffffff, L_BM_TITLE);
	/* 选项列表 */
	for (i = 0; i < n; i++) {
		y = y0 + 56 + i * 48;
		if (i == sel) {
			boxfill8(v, w, COL8_000080, x0 + 16, y, x1 - 16, y + 40);
			boxfill8(v, w, COL8_0080ff, x0 + 16, y, x0 + 19, y + 40);
			boxfill8(v, w, COL8_0080ff, x1 - 19, y, x1 - 16, y + 40);
			boxfill8(v, w, COL8_0080ff, x0 + 16, y, x1 - 16, y + 2);
			boxfill8(v, w, COL8_0080ff, x0 + 16, y + 38, x1 - 16, y + 40);
			putcn8_asc(v, w, x0 + 36, y + 12, COL8_ffffff, items[i]);
		} else {
			boxfill8(v, w, COL8_ffffff, x0 + 16, y, x1 - 16, y + 40);
			boxfill8(v, w, COL8_848484, x0 + 16, y, x0 + 17, y + 40);
			boxfill8(v, w, COL8_848484, x1 - 17, y, x1 - 16, y + 40);
			putcn8_asc(v, w, x0 + 36, y + 12, COL8_000000, items[i]);
		}
	}
	/* 底部提示 + 倒计时 */
	boxfill8(v, w, COL8_848484, x0 + 16, y1 - 40, x1 - 16, y1 - 39);
	putcn8_asc(v, w, x0 + 20, y1 - 30, COL8_3c3c3c, L_BM_HINT);
	{
		int ax = x1 - 16 - cn_strwidth(L_BM_AUTO);
		int nx = ax - 14;
		putcn8_asc(v, w, ax, y1 - 30, COL8_000084, L_BM_AUTO);
		if (left >= 10) {
			s[0] = '0' + left / 10;
			s[1] = '0' + left % 10;
			s[2] = 0;
			nx = ax - 22;
		} else {
			s[0] = '0' + left;
			s[1] = 0;
		}
		putcn8_asc(v, w, nx, y1 - 30, COL8_000084, s);
	}
	return;
}

/* 返回 0=正常 1=安全 2=安全+网络 3=仅命令行 */
static int boot_menu(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct FIFO32 *fifo = (struct FIFO32 *) *((int *) 0x0fec);
	int sel = 0, left, idle = 0, i, c, ret = -1;
	int adv = 0, n = 4;

	if (binfo->scrnx < 700 || binfo->scrny < 460) {
		return 0;			/* 分辨率太小：跳过菜单 */
	}
	/* 停留时间可在「我的电脑-属性-启动和故障恢复」里改 */
	left = reg_geti("BootTimeout", 15);
	if (left < 3) {
		left = 3;
	}
	if (left > 60) {
		left = 60;
	}
	boot_menu_draw(sel, left, n);
	for (;;) {
		if (fifo32_status(fifo) == 0) {
			io_hlt();		/* 每次唤醒约 10ms（PIT 100Hz） */
			idle++;
			if (idle >= 100) {
				idle = 0;
				left--;
				if (left <= 0) {
					ret = sel;
					break;
				}
				boot_menu_draw(sel, left, n);
			}
			continue;
		}
		i = fifo32_get(fifo);
		if (256 <= i && i < 512) {
			c = i - 256;
			if (c == 0x42) {			/* F8：高级启动选项 */
				if (adv == 0) {
					adv = 1;
					n = 2;
					sel = 0;
					boot_menu_draw(sel, left, n);
				}
				continue;
			}
			if (c >= 0x02 && c <= 0x05) {		/* 数字键直接选择 */
				if (c - 0x02 < n) {
					if (adv != 0) {
						ret = ((c - 0x02) == 0) ? 0 : 2;
					} else {
						ret = c - 0x02;
					}
					break;
				}
			}
			if (c == 0x48 && sel > 0) {		/* 上 */
				sel--;
				boot_menu_draw(sel, left, n);
			} else if (c == 0x50 && sel < n - 1) {	/* 下 */
				sel++;
				boot_menu_draw(sel, left, n);
			} else if (c == 0x1c) {			/* 回车 */
				if (adv != 0) {
					ret = (sel == 0) ? 0 : 2;
				} else {
					ret = sel;
				}
				break;
			}
		}
	}
	splash_show(80, L_SPL8);
	return ret;
}

/* Bochs VBE 设置分辨率 */
static void vbe_write(unsigned short idx, unsigned short val)
{
	io_out16(0x01ce, idx);
	io_out16(0x01cf, val);
	return;
}

int vbe_setmode(int w, int h)
{
	vbe_write(4, 0x00);			/* 先关闭 */
	vbe_write(1, w);
	vbe_write(2, h);
	vbe_write(3, 8);			/* 8bpp 调色板模式（与内核绘制一致） */
	vbe_write(6, w);			/* 虚拟宽度 = 实际宽度，保证行距正确 */
	vbe_write(7, h);
	vbe_write(8, 0);			/* 显示起点 */
	vbe_write(9, 0);
	vbe_write(4, 0x41);			/* LFB ?? */
	/* 清零 CRTC 显示起始地址：防止进入图形模式前文本模式滚屏留下的偏移 */
	io_out8(0x3d4, 0x0c);
	io_out8(0x3d5, 0x00);
	io_out8(0x3d4, 0x0d);
	io_out8(0x3d5, 0x00);
	vbe_write(8, 0);
	vbe_write(9, 0);
	/* 读回确认 */
	io_out16(0x01ce, 1);
	if (io_in16(0x01cf) != w) {
		return -1;
	}
	io_out16(0x01ce, 2);
	if (io_in16(0x01cf) != h) {
		return -1;
	}
	return 0;
}

/* ---- 桌面图标（Windows 风格，双击打开） ---- */
#define DI_N	19
struct DICON {
	int x, y, id;
};
static struct DICON dicon[DI_N] = {
	{ 40, 16, 1 },		/* 我的电脑 */
	{ 40, 104, 2 },		/* 磁盘管理 */
	{ 40, 192, 3 },		/* 控制面板 */
	{ 40, 280, 4 },		/* 设备管理器 */
	{ 40, 368, 9 },		/* 画图 */
	{ 128, 16, 5 },		/* 日期时间 */
	{ 128, 104, 6 },	/* 任务管理器 */
	{ 128, 192, 7 },	/* 命令行 */
	{ 128, 280, 8 },	/* net */
	{ 128, 368, 10 },	/* registry */
	{ 216, 16, 11 },	/* web browser */
	{ 216, 104, 12 },	/* ftp */
	{ 216, 192, 13 },	/* ssh / telnet */
	{ 216, 280, 14 },	/* 服务 */
	{ 216, 368, 15 },	/* 组策略 */
	{ 304, 16, 16 },	/* 计划任务 */
	{ 304, 104, 17 },	/* 用户账户 */
	{ 304, 192, 18 },	/* 回收站 */
	{ 304, 280, 19 }	/* 文件搜索 */};
static int dicon_sel = -1;
/* 桌面图标拖动状态 */
static int dicon_drag = -1;
static int dicon_drag_dx = 0, dicon_drag_dy = 0, dicon_drag_moved = 0;

static char *dicon_text(int id)
{
	if (id == 1) return L_DI_PC;
	if (id == 2) return L_DI_DISK;
	if (id == 3) return L_DI_CP;
	if (id == 4) return L_DI_DEV;
	if (id == 5) return L_DI_TIME;
	if (id == 6) return L_DI_TASKS;
	if (id == 8) return L_DI_NET;
	if (id == 9) return L_DI_PAINT;
	if (id == 10) return L_DI_REG;
	if (id == 11) return "Browser";
	if (id == 12) return "FTP";
	if (id == 13) return "SSH";
	if (id == 14) return L_MENU_SVC;
	if (id == 15) return L_MENU_GP;
	if (id == 16) return L_MENU_SCH;
	if (id == 17) return L_MENU_USERS;
	if (id == 18) return L_DI_BIN;
	if (id == 19) return L_DI_SEARCH;
	return L_DI_CONS;
}

static void dicon_icon(unsigned char *buf, int w, int id, int x, int y)
{
	if (id == 1) {			/* 我的电脑：显示器 */
		boxfill8(buf, w, COL8_000000, x, y, x + 31, y + 25);
		boxfill8(buf, w, COL8_c6c6c6, x + 1, y + 1, x + 30, y + 24);
		boxfill8(buf, w, COL8_000000, x + 3, y + 4, x + 28, y + 18);
		boxfill8(buf, w, COL8_0080ff, x + 4, y + 5, x + 27, y + 17);
		boxfill8(buf, w, COL8_ffffff, x + 6, y + 7, x + 13, y + 9);
		boxfill8(buf, w, COL8_ffffff, x + 6, y + 11, x + 20, y + 11);
		boxfill8(buf, w, COL8_848484, x + 12, y + 25, x + 19, y + 28);
		boxfill8(buf, w, COL8_000000, x + 8, y + 29, x + 23, y + 29);
	} else if (id == 6) {		/* 任务管理器：柱状图 */
		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 29);
		boxfill8(buf, w, COL8_ffffff, x + 1, y + 3, x + 30, y + 28);
		boxfill8(buf, w, COL8_000080, x + 1, y + 3, x + 30, y + 8);
		boxfill8(buf, w, COL8_0080ff, x + 4, y + 20, x + 8, y + 27);
		boxfill8(buf, w, COL8_0080ff, x + 11, y + 14, x + 15, y + 27);
		boxfill8(buf, w, COL8_0080ff, x + 18, y + 17, x + 22, y + 27);
		boxfill8(buf, w, COL8_0080ff, x + 25, y + 11, x + 29, y + 27);
	} else if (id == 2) {		/* 磁盘管理：硬盘柱面 */
		boxfill8(buf, w, COL8_000000, x + 1, y + 4, x + 30, y + 28);
		boxfill8(buf, w, COL8_c6c6c6, x + 2, y + 5, x + 29, y + 27);
		boxfill8(buf, w, COL8_ffffff, x + 4, y + 7, x + 27, y + 11);
		boxfill8(buf, w, COL8_848484, x + 4, y + 12, x + 27, y + 13);
		boxfill8(buf, w, COL8_ffffff, x + 4, y + 14, x + 27, y + 18);
		boxfill8(buf, w, COL8_848484, x + 4, y + 19, x + 27, y + 20);
		boxfill8(buf, w, COL8_ffffff, x + 4, y + 21, x + 27, y + 25);
		boxfill8(buf, w, COL8_00ff00, x + 24, y + 23, x + 26, y + 25);
	} else if (id == 3) {		/* 控制面板：滑杆 */
		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 28);
		boxfill8(buf, w, COL8_ffffff, x + 1, y + 3, x + 30, y + 27);
		boxfill8(buf, w, COL8_000080, x + 1, y + 3, x + 30, y + 8);
		boxfill8(buf, w, COL8_848484, x + 5, y + 12, x + 26, y + 12);
		boxfill8(buf, w, COL8_0080ff, x + 5, y + 12, x + 14, y + 12);
		boxfill8(buf, w, COL8_000000, x + 12, y + 9, x + 16, y + 15);
		boxfill8(buf, w, COL8_848484, x + 5, y + 21, x + 26, y + 21);
		boxfill8(buf, w, COL8_0080ff, x + 5, y + 21, x + 21, y + 21);
		boxfill8(buf, w, COL8_000000, x + 19, y + 18, x + 23, y + 24);
	} else if (id == 4) {		/* 设备管理器：芯片 */
		boxfill8(buf, w, COL8_000000, x + 8, y + 8, x + 23, y + 23);
		boxfill8(buf, w, COL8_0080ff, x + 9, y + 9, x + 22, y + 22);
		boxfill8(buf, w, COL8_000000, x + 6, y + 11, x + 8, y + 12);
		boxfill8(buf, w, COL8_000000, x + 6, y + 15, x + 8, y + 16);
		boxfill8(buf, w, COL8_000000, x + 6, y + 19, x + 8, y + 20);
		boxfill8(buf, w, COL8_000000, x + 23, y + 11, x + 25, y + 12);
		boxfill8(buf, w, COL8_000000, x + 23, y + 15, x + 25, y + 16);
		boxfill8(buf, w, COL8_000000, x + 23, y + 19, x + 25, y + 20);
		boxfill8(buf, w, COL8_000000, x + 13, y + 5, x + 14, y + 7);
		boxfill8(buf, w, COL8_000000, x + 17, y + 5, x + 18, y + 7);
		boxfill8(buf, w, COL8_000000, x + 13, y + 24, x + 14, y + 26);
		boxfill8(buf, w, COL8_000000, x + 17, y + 24, x + 18, y + 26);
	} else if (id == 5) {		/* 日期时间：时钟 */
		boxfill8(buf, w, COL8_000000, x + 2, y + 3, x + 29, y + 28);
		boxfill8(buf, w, COL8_ffffff, x + 3, y + 4, x + 28, y + 27);
		boxfill8(buf, w, COL8_000080, x + 15, y + 8, x + 16, y + 15);
		boxfill8(buf, w, COL8_000080, x + 15, y + 15, x + 22, y + 16);
		boxfill8(buf, w, COL8_ff0000, x + 14, y + 14, x + 17, y + 17);
	} else if (id == 8) {		/* 网络：两台电脑互连 */
		boxfill8(buf, w, COL8_000000, x + 1, y + 6, x + 14, y + 19);
		boxfill8(buf, w, COL8_c6c6c6, x + 2, y + 7, x + 13, y + 18);
		boxfill8(buf, w, COL8_0080ff, x + 3, y + 8, x + 12, y + 15);
		boxfill8(buf, w, COL8_000000, x + 17, y + 12, x + 30, y + 25);
		boxfill8(buf, w, COL8_c6c6c6, x + 18, y + 13, x + 29, y + 24);
		boxfill8(buf, w, COL8_0080ff, x + 19, y + 14, x + 28, y + 21);
		boxfill8(buf, w, COL8_00ff00, x + 14, y + 12, x + 17, y + 13);
		boxfill8(buf, w, COL8_00ff00, x + 14, y + 16, x + 17, y + 17);
		boxfill8(buf, w, COL8_ffffff, x + 6, y + 20, x + 9, y + 22);
		boxfill8(buf, w, COL8_ffffff, x + 22, y + 26, x + 25, y + 28);
	} else if (id == 9) {		/* 画图：调色板 + 画笔 */
		boxfill8(buf, w, COL8_000000, x + 1, y + 4, x + 30, y + 27);
		boxfill8(buf, w, COL8_ffffff, x + 2, y + 5, x + 29, y + 26);
		boxfill8(buf, w, COL8_ff0000, x + 4, y + 7, x + 11, y + 13);
		boxfill8(buf, w, COL8_00ff00, x + 13, y + 7, x + 20, y + 13);
		boxfill8(buf, w, COL8_0000FF, x + 4, y + 15, x + 11, y + 21);
		boxfill8(buf, w, COL8_ffff00, x + 13, y + 15, x + 20, y + 21);
		boxfill8(buf, w, COL8_000000, x + 22, y + 8, x + 27, y + 9);
		boxfill8(buf, w, COL8_000000, x + 24, y + 10, x + 28, y + 19);
		boxfill8(buf, w, COL8_840000, x + 24, y + 20, x + 25, y + 24);
		boxfill8(buf, w, COL8_ff0000, x + 21, y + 24, x + 28, y + 26);
	} else if (id == 10) {		/* registry */
		boxfill8(buf, w, COL8_000000, x + 2, y + 3, x + 29, y + 28);
		boxfill8(buf, w, COL8_ffffff, x + 3, y + 4, x + 28, y + 27);
		boxfill8(buf, w, COL8_000080, x + 3, y + 4, x + 28, y + 9);
		boxfill8(buf, w, COL8_ffffff, x + 5, y + 6, x + 15, y + 7);
		boxfill8(buf, w, COL8_c6c6c6, x + 6, y + 13, x + 10, y + 14);
		boxfill8(buf, w, COL8_0080ff, x + 13, y + 13, x + 25, y + 14);
		boxfill8(buf, w, COL8_c6c6c6, x + 6, y + 18, x + 10, y + 19);
		boxfill8(buf, w, COL8_0080ff, x + 13, y + 18, x + 25, y + 19);
		boxfill8(buf, w, COL8_c6c6c6, x + 6, y + 23, x + 10, y + 24);
		boxfill8(buf, w, COL8_0080ff, x + 13, y + 23, x + 22, y + 24);
	} else if (id == 11) {		/* 浏览器：地球 */
		boxfill8(buf, w, COL8_000000, x, y + 1, x + 31, y + 29);
		boxfill8(buf, w, COL8_ffffff, x + 1, y + 2, x + 30, y + 28);
		boxfill8(buf, w, COL8_000080, x + 1, y + 2, x + 30, y + 6);
		boxfill8(buf, w, COL8_0080ff, x + 4, y + 9, x + 27, y + 26);
		boxfill8(buf, w, COL8_00ff00, x + 8, y + 12, x + 14, y + 16);
		boxfill8(buf, w, COL8_00ff00, x + 18, y + 15, x + 24, y + 22);
		boxfill8(buf, w, COL8_ffffff, x + 8, y + 20, x + 12, y + 24);
		boxfill8(buf, w, COL8_ffffff, x + 3, y + 3, x + 6, y + 5);
		boxfill8(buf, w, COL8_ff0000, x + 26, y + 3, x + 29, y + 5);
	} else if (id == 12) {		/* FTP：文件夹 + 箭头 */
		boxfill8(buf, w, COL8_000000, x + 1, y + 7, x + 30, y + 27);
		boxfill8(buf, w, COL8_ffff00, x + 2, y + 8, x + 29, y + 26);
		boxfill8(buf, w, COL8_ffff00, x + 2, y + 4, x + 12, y + 7);
		boxfill8(buf, w, COL8_000000, x + 8, y + 14, x + 24, y + 15);
		boxfill8(buf, w, COL8_000000, x + 8, y + 19, x + 24, y + 20);
		boxfill8(buf, w, COL8_0000FF, x + 19, y + 10, x + 20, y + 24);
		boxfill8(buf, w, COL8_0000FF, x + 17, y + 21, x + 22, y + 22);
	} else if (id == 13) {		/* SSH：终端 */
		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 29);
		boxfill8(buf, w, COL8_c6c6c6, x, y + 2, x + 31, y + 5);
		vtext(buf, w, x + 3, y + 11, COL8_00ff00, 1, "SSH");
		vtext(buf, w, x + 3, y + 20, COL8_00ff00, 1, ">_");
	} else if (id == 14) {		/* 服务：齿轮 */
		boxfill8(buf, w, COL8_000000, x + 2, y + 2, x + 29, y + 29);
		boxfill8(buf, w, COL8_c6c6c6, x + 3, y + 3, x + 28, y + 28);
		boxfill8(buf, w, COL8_000080, x + 13, y + 3, x + 18, y + 8);
		boxfill8(buf, w, COL8_000080, x + 13, y + 23, x + 18, y + 28);
		boxfill8(buf, w, COL8_000080, x + 3, y + 13, x + 8, y + 18);
		boxfill8(buf, w, COL8_000080, x + 23, y + 13, x + 28, y + 18);
		boxfill8(buf, w, COL8_000080, x + 10, y + 10, x + 21, y + 21);
		boxfill8(buf, w, COL8_ffffff, x + 13, y + 13, x + 18, y + 18);
	} else if (id == 15) {		/* 组策略：盾牌 */
		boxfill8(buf, w, COL8_000000, x + 3, y + 2, x + 28, y + 29);
		boxfill8(buf, w, COL8_000080, x + 4, y + 3, x + 27, y + 20);
		boxfill8(buf, w, COL8_0080ff, x + 8, y + 21, x + 23, y + 22);
		boxfill8(buf, w, COL8_0080ff, x + 12, y + 23, x + 19, y + 25);
		boxfill8(buf, w, COL8_ffffff, x + 14, y + 8, x + 17, y + 17);
		boxfill8(buf, w, COL8_ffff00, x + 13, y + 17, x + 18, y + 19);
	} else if (id == 16) {		/* 计划任务：闹钟 */
		boxfill8(buf, w, COL8_000000, x + 4, y + 5, x + 27, y + 28);
		boxfill8(buf, w, COL8_ffffff, x + 5, y + 6, x + 26, y + 27);
		boxfill8(buf, w, COL8_ff0000, x + 2, y + 2, x + 8, y + 5);
		boxfill8(buf, w, COL8_ff0000, x + 23, y + 2, x + 29, y + 5);
		boxfill8(buf, w, COL8_000000, x + 15, y + 11, x + 16, y + 17);
		boxfill8(buf, w, COL8_000000, x + 15, y + 16, x + 21, y + 17);
		boxfill8(buf, w, COL8_848484, x + 13, y + 29, x + 18, y + 30);
	} else if (id == 17) {		/* 用户账户：两个人 */
		boxfill8(buf, w, COL8_000000, x + 3, y + 3, x + 13, y + 13);
		boxfill8(buf, w, COL8_ffff00, x + 4, y + 4, x + 12, y + 12);
		boxfill8(buf, w, COL8_000080, x + 1, y + 15, x + 15, y + 28);
		boxfill8(buf, w, COL8_000000, x + 17, y + 5, x + 27, y + 15);
		boxfill8(buf, w, COL8_ffff00, x + 18, y + 6, x + 26, y + 14);
		boxfill8(buf, w, COL8_0080ff, x + 15, y + 17, x + 29, y + 28);
	} else if (id == 18) {		/* 回收站：垃圾桶 */
		boxfill8(buf, w, COL8_000000, x + 6, y + 4, x + 25, y + 7);
		boxfill8(buf, w, COL8_c6c6c6, x + 7, y + 5, x + 24, y + 6);
		boxfill8(buf, w, COL8_000000, x + 12, y + 1, x + 19, y + 3);
		boxfill8(buf, w, COL8_c6c6c6, x + 13, y + 2, x + 18, y + 2);
		boxfill8(buf, w, COL8_000000, x + 5, y + 8, x + 26, y + 9);
		boxfill8(buf, w, COL8_848484, x + 7, y + 10, x + 24, y + 29);
		boxfill8(buf, w, COL8_c6c6c6, x + 8, y + 11, x + 23, y + 28);
		boxfill8(buf, w, COL8_848484, x + 11, y + 13, x + 11, y + 25);
		boxfill8(buf, w, COL8_848484, x + 15, y + 13, x + 15, y + 25);
		boxfill8(buf, w, COL8_848484, x + 19, y + 13, x + 19, y + 25);
	} else if (id == 19) {		/* 文件搜索：放大镜 */
		int r, cx = x + 12, cy = y + 12, dx, dy;
		boxfill8(buf, w, COL8_ffffff, x + 2, y + 2, x + 23, y + 23);
		boxfill8(buf, w, COL8_000000, x + 3, y + 3, x + 22, y + 22);
		for (r = 0; r < 9; r++) {
			for (dx = -r; dx <= r; dx++) {
				dy = 9 - r;
				if (dy >= 0) {
					boxfill8(buf, w, COL8_0080ff, cx + dx, cy - dy, cx + dx, cy - dy);
					boxfill8(buf, w, COL8_0080ff, cx + dx, cy + dy, cx + dx, cy + dy);
				}
			}
			boxfill8(buf, w, COL8_0080ff, cx - r, cy - (9 - r), cx - r, cy + (9 - r));
			boxfill8(buf, w, COL8_0080ff, cx + r, cy - (9 - r), cx + r, cy + (9 - r));
		}
		boxfill8(buf, w, COL8_ffffff, cx - 5, cy - 5, cx + 5, cy + 5);
		boxfill8(buf, w, COL8_000000, x + 20, y + 20, x + 30, y + 30);
		boxfill8(buf, w, COL8_c6c6c6, x + 21, y + 21, x + 29, y + 29);
		boxfill8(buf, w, COL8_000000, x + 22, y + 22, x + 28, y + 28);
	} else {			/* 命令行：黑窗口 */
		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 28);
		boxfill8(buf, w, COL8_c6c6c6, x, y + 2, x + 31, y + 6);
		boxfill8(buf, w, COL8_ffffff, x + 2, y + 2, x + 31, y + 2);
		vtext(buf, w, x + 4, y + 12, COL8_ffffff, 1, ">_");
	}
	return;
}

static void dicon_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf = sht_back_g->buf;
	int w = binfo->scrnx, i, tw;

	for (i = 0; i < DI_N; i++) {
		if (i == dicon_sel) {
			boxfill8(buf, w, COL8_c6c6c6, dicon[i].x - 4, dicon[i].y - 2, dicon[i].x + 35, dicon[i].y + 51);
		}
		dicon_icon(buf, w, dicon[i].id, dicon[i].x, dicon[i].y);
		tw = cn_strwidth(dicon_text(dicon[i].id));
		putcn8_asc(buf, w, dicon[i].x + 16 - tw / 2, dicon[i].y + 34, COL8_ffffff, dicon_text(dicon[i].id));
	}
	return;
}

/* 桌面壁纸（渐变 + 水印），任务栏由 taskbar_draw 负责 */
void desktop_draw(void)
{
	dbg_str("DD:+\r\n");
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf = sht_back_g->buf;
	int w = binfo->scrnx, h = binfo->scrny;
	int x, y, f, base, frac, lv, c, g, n;
	static unsigned char bayer[16] = {
		0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
	};

	if (g_boot_mode == 1 || g_boot_mode == 2) {
		/* 安全模式：纯深色底，不画渐变 */
		boxfill8(buf, w, RGB6(0, 0, 1), 0, 0, w - 1, h - 1);
	} else if (g_wall == 4) {
		/* 4：自定义图片壁纸（已在 wall_apply 里加载进后台图层，这里不覆盖） */
		if (wall_load_bmp("WALL.BMP") != 0) {
			boxfill8(buf, w, RGB6(0, 0, 3), 0, 0, w - 1, h - 1);
		}
	} else if (g_wall == 0) {
		/* 0：经典蓝色渐变（Bayer 抖动） */
		for (y = 0; y < h; y++) {
			f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);
			base = f >> 8;
			frac = (f >> 4) & 15;
			for (x = 0; x < w; x++) {
				lv = base;
				if (bayer[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {
					lv++;
				}
				g = (lv >= 3) ? 1 : 0;
				c = RGB6(0, g, 5 - lv);
				buf[y * w + x] = c;
			}
		}
	} else if (g_wall == 1) {
		/* 1：纯深蓝（Windows 经典） */
		boxfill8(buf, w, RGB6(0, 0, 2), 0, 0, w - 1, h - 1);
	} else if (g_wall == 2) {
		/* 2：青绿渐变 */
		for (y = 0; y < h; y++) {
			f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);
			base = f >> 8;
			frac = (f >> 4) & 15;
			for (x = 0; x < w; x++) {
				lv = base;
				if (bayer[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {
					lv++;
				}
				buf[y * w + x] = RGB6(0, lv + 1, 5 - lv);
			}
		}
	} else {
		/* 3：黑底星空 */
		boxfill8(buf, w, COL8_000000, 0, 0, w - 1, h - 1);
		n = 0;
		for (y = 2; y < h - TASKBAR_H - 2; y += 3) {
			for (x = 2; x < w - 2; x += 3) {
				n = (n * 1103515245 + 12345) & 0x7fffffff;
				if ((n & 1023) < 3) {
					buf[y * w + x] = COL8_ffffff;
				} else if ((n & 1023) < 8) {
					buf[y * w + x] = COL8_848484;
				}
			}
		}
	}
	putfonts8_asc(buf, w, w - 20 - cn_strwidth("MyOS 11.0"),
		h - TASKBAR_H - 24, RGB6(0, 2, 4), "MyOS 11.0");
	if (g_boot_mode != 3) {
		dicon_draw();
	}
	dbg_str("DD:-\r\n");
	return;
}

/* ---- 开始菜单（贴在任务栏左下角，单层弹出） ---- */
#define SM_W	200
#define SM_HEAD	30
#define SM_IH	26
#define SM_N	19
#define SM_H	(SM_HEAD + SM_N * SM_IH + 20)

static struct SHEET *sm_sht = 0;
static int sm_vis = 0;

static char *sm_label(int i)
{
	switch (i) {
	case 1: return L_TB_CONS;
	case 2: return L_TB_FILES;
	case 3: return L_TB_TASKS;
	case 4: return L_DI_DISK;
	case 5: return L_DI_CP;
	case 6: return L_DI_DEV;
	case 7: return L_DI_TIME;
	case 8: return L_SM_LANG;
	case 9: return L_SM_MODE;
	case 10: return L_SM_NET;
	case 12: return L_MENU_SVC;
	case 13: return L_MENU_GP;
	case 14: return L_MENU_SCH;
	case 15: return L_MENU_USERS;
	case 16: return L_USR_SWITCH;
	case 17: return L_USR_LOGOFF;
	case 18: return L_SM_ABOUT;
	case 19: return L_SM_SHUT;
	}
	return L_DI_PAINT;
}

static void sm_draw(void)
{
	unsigned char *buf = sm_sht->buf;
	int i, y;

	boxfill8(buf, SM_W, COL8_ffffff, 0, 0, SM_W - 1, SM_H - 1);
	boxfill8(buf, SM_W, COL8_000080, 0, 0, SM_W - 1, SM_HEAD - 1);
	boxfill8(buf, SM_W, COL8_0080ff, 8, 8, 15, 15);
	boxfill8(buf, SM_W, COL8_00ffff, 17, 8, 24, 15);
	boxfill8(buf, SM_W, COL8_00ff00, 8, 17, 15, 24);
	boxfill8(buf, SM_W, COL8_ffff00, 17, 17, 24, 24);
	putcn8_asc(buf, SM_W, 32, 7, COL8_ffffff, L_SM_VER);

	for (i = 1; i <= SM_N; i++) {
		y = SM_HEAD + (i - 1) * SM_IH;
		if (i == SM_N) {
			boxfill8(buf, SM_W, COL8_848484, 8, y + 1, SM_W - 9, y + 1);
			boxfill8(buf, SM_W, COL8_ffffff, 8, y + 2, SM_W - 9, y + 2);
		}
		boxfill8(buf, SM_W, COL8_c6c6c6, 8, y + 5, 23, y + 20);
		boxfill8(buf, SM_W, COL8_ffffff, 9, y + 6, 22, y + 19);
		if (i == SM_N) {
			boxfill8(buf, SM_W, COL8_ff0000, 11, y + 8, 20, y + 17);
			putcn8_asc(buf, SM_W, 32, y + 5, COL8_ff0000, sm_label(i));
		} else {
			boxfill8(buf, SM_W, COL8_0080ff, 11, y + 8, 20, y + 17);
			putcn8_asc(buf, SM_W, 32, y + 5, COL8_000000, sm_label(i));
		}
	}
	boxfill8(buf, SM_W, COL8_848484, 0, 0, SM_W - 1, 0);
	boxfill8(buf, SM_W, COL8_848484, 0, 0, 0, SM_H - 1);
	boxfill8(buf, SM_W, COL8_000000, SM_W - 2, 2, SM_W - 1, SM_H - 1);
	boxfill8(buf, SM_W, COL8_000000, 2, SM_H - 2, SM_W - 1, SM_H - 1);
	return;
}

static void sm_open(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *buf;

	if (sm_sht == 0) {
		sm_sht = sheet_alloc(shtctl_g);
		buf = (unsigned char *) memman_alloc_4k(memman, SM_W * SM_H);
		sheet_setbuf(sm_sht, buf, SM_W, SM_H, -1);
	}
	sm_draw();
	sheet_slide(sm_sht, 4, binfo->scrny - TASKBAR_H - SM_H);
	sheet_updown(sm_sht, shtctl_g->top);	/* 鼠标指针仍在最上层 */
	sm_vis = 1;
	return;
}

static void sm_close(void)
{
	if (sm_vis == 0) {
		return;
	}
	sheet_updown(sm_sht, -1);
	sm_vis = 0;
	return;
}

/* 0=点在菜单外 -1=点在标题区 1..4=点中某一项 */
static int sm_hit(int mx, int my)
{
	int x, y, i;

	if (sm_vis == 0) {
		return 0;
	}
	x = mx - sm_sht->vx0;
	y = my - sm_sht->vy0;
	if (x < 0 || x >= SM_W || y < 0 || y >= SM_H) {
		return 0;
	}
	if (y < SM_HEAD) {
		return -1;
	}
	i = (y - SM_HEAD) / SM_IH + 1;
	if (i < 1 || i > SM_N) {
		return -1;
	}
	return i;
}

static void sm_action(int i)
{
	struct SHEET *c;

	if (i == 1) {
		c = open_console(shtctl_g, memtotal_g);
		setname(c->task->name, "console");
		sheet_slide(c, 160, 80);
		sheet_updown(c, shtctl_g->top + 1);
		fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (c - shtctl_g->sheets0));
	} else if (i == 2) {
		ui_open_files();
	} else if (i == 3) {
		ui_open_tasks2();
	} else if (i == 4) {
		ui_open_disks();
	} else if (i == 5) {
		ui_open_panel();
	} else if (i == 6) {
		ui_open_devices();
	} else if (i == 7) {
		ui_open_time();
	} else if (i == 8) {
		lang_apply(1 - lang_get());
	} else if (i == 9) {
		if (memtotal_g > 0) {
			kernel_cycle_mode();
		}
	} else if (i == 10) {
		ui_open_net();
	} else if (i == 11) {
		ui_open_paint();
	} else if (i == 12) {
		ui_open_services();
	} else if (i == 13) {
		ui_open_gpedit();
	} else if (i == 14) {
		ui_open_sched();
	} else if (i == 15) {
		ui_open_users();
	} else if (i == 16) {
		user_switch();
	} else if (i == 17) {
		user_logoff();
	} else if (i == 18) {
		ui_open_about();
	} else if (i == 19) {
		kernel_shutdown();
	}
	return;
}

/* ---- 桌面图标双击 ---- */
static int dc_id = 0, dc_tick = -1000;

static int is_dblclick(int id, int t)
{
	if (id == dc_id && t - dc_tick <= 35) {
		dc_id = 0;
		return 1;
	}
	dc_id = id;
	dc_tick = t;
	return 0;
}

static void desktop_action(int id)
{
	struct SHEET *c;

	if (id == 1) {
		ui_open_files();
	} else if (id == 2) {
		ui_open_disks();
	} else if (id == 3) {
		ui_open_panel();
	} else if (id == 4) {
		ui_open_devices();
	} else if (id == 5) {
		ui_open_time();
	} else if (id == 6) {
		ui_open_tasks2();
	} else if (id == 7) {
		c = open_console(shtctl_g, memtotal_g);
		setname(c->task->name, "console");
		sheet_slide(c, 160, 80);
		sheet_updown(c, shtctl_g->top + 1);
		fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (c - shtctl_g->sheets0));
	} else if (id == 8) {
		ui_open_net();
	} else if (id == 9) {
		ui_open_paint();
	} else if (id == 10) {
		ui_open_registry();
	} else if (id == 11) {
		ui_open_browser();
	} else if (id == 12) {
		ui_open_ftp();
	} else if (id == 13) {
		ui_open_ssh();
	} else if (id == 14) {
		ui_open_services();
	} else if (id == 15) {
		ui_open_gpedit();
	} else if (id == 16) {
		ui_open_sched();
	} else if (id == 17) {
		ui_open_users();
	} else if (id == 18) {
		ui_open_recycle();
	} else if (id == 19) {
		ui_open_search();
	}
	return;
}

/* ---- 登录成功后创建桌面：控制台窗口 + 任务栏 + 网络自检 ---- */
static void desk_after_login(struct SHEET **pkey, struct SHEET **plast)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct SHEET *w;

	log_put("==== MyOS 2026 session start ====");
	log_put("boot: graphical mode entered, desktop built");
	w = open_console(shtctl_g, memtotal_g);
	if (w == 0) {
		return;
	}
	*pkey = w;
	setname(w->task->name, "console");
	sheet_slide(w, (binfo->scrnx > 560) ? (binfo->scrnx - 512) : 32, 4);
	sheet_updown(w, 1);
	if (sht_mouse_g != 0) {
		sheet_updown(sht_mouse_g, shtctl_g->top);
	}
	keywin_on(w);
	*plast = w;
	taskbar_draw();
	return;
}

/* ---- window maximize / restore (GUI windows only) ---- */
static void gui_toggle_max(struct SHEET *sht)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int nw, nh;
	unsigned char *nb;

	if ((sht->flags & 0x40) == 0) {
		return;
	}
	if ((sht->flags & 0x400) != 0) {
		return;			/* window declares itself not maximizable */
	}
	if (sht->maxed != 0) {
		nw = sht->norm_w;
		nh = sht->norm_h;
	} else {
		sht->norm_w = sht->bxsize;
		sht->norm_h = sht->bysize;
		sht->norm_x = sht->vx0;
		sht->norm_y = sht->vy0;
		nw = binfo->scrnx;
		nh = binfo->scrny - TASKBAR_H;
	}
	nb = (unsigned char *) memman_alloc_4k(memman, nw * nh);
	memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize);
	boxfill8(nb, nw, COL8_c6c6c6, 0, 0, nw - 1, nh - 1);
	sht->buf = nb;
	sheet_updown(sht, -1);		/* hide before resizing */
	sheet_setbuf(sht, nb, nw, nh, -1);
	if (sht->maxed != 0) {
		sht->maxed = 0;
		sheet_slide(sht, sht->norm_x, sht->norm_y);
	} else {
		sht->maxed = 1;
		sheet_slide(sht, 0, 0);
	}
	make_window8(sht->buf, sht->bxsize, sht->bysize, sht->title, 1);
	sheet_updown(sht, shtctl_g->top);
	if (sht_mouse_g != 0) {
		sheet_updown(sht_mouse_g, shtctl_g->top);
	}
	if (sht->task != 0) {
		sht->task->win_w = sht->bxsize;
		sht->task->win_h = sht->bysize;
		io_cli();
		fifo32_put(&sht->task->fifo, 0x2003);
		io_sti();
	}
	sheet_refresh(sht, 0, 0, sht->bxsize, sht->bysize);
	return;
}

/* ---- window resize by dragging the bottom-right grip ---- */
static void gui_resize(struct SHEET *sht, int nw, int nh)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *nb, *ob;
	int ow, oh, cw, ch, x, y;

	if ((sht->flags & 0x40) == 0) {
		return;
	}
	if (nw < 240) {
		nw = 240;
	}
	if (nh < 140) {
		nh = 140;
	}
	ow = sht->bxsize;
	oh = sht->bysize;
	if (nw == ow && nh == oh) {
		return;
	}
	nb = (unsigned char *) memman_alloc_4k(memman, nw * nh);
	if (nb == 0) {
		return;
	}
	ob = sht->buf;
	boxfill8(nb, nw, COL8_c6c6c6, 0, 0, nw - 1, nh - 1);
	/* 保留左上角原有内容（按新尺寸裁剪） */
	cw = ((ow < nw) ? ow : nw) - 6;
	ch = ((oh < nh) ? oh : nh) - 6;
	for (y = 0; y < ch; y++) {
		for (x = 0; x < cw; x++) {
			nb[(y + 3) * nw + (x + 3)] = ob[(y + 3) * ow + (x + 3)];
		}
	}
	sht->buf = nb;
	sheet_updown(sht, -1);
	sheet_setbuf(sht, nb, nw, nh, -1);
	make_window8(nb, nw, nh, sht->title, 1);
	memman_free_4k(memman, (int) ob, ow * oh);
	sht->maxed = 0;
	sheet_updown(sht, shtctl_g->top);
	if (sht_mouse_g != 0) {
		sheet_updown(sht_mouse_g, shtctl_g->top);
	}
	if (sht->task != 0) {
		sht->task->win_w = nw;
		sht->task->win_h = nh;
		io_cli();
		fifo32_put(&sht->task->fifo, 0x2003);
		io_sti();
	}
	sheet_refresh(sht, 0, 0, nw, nh);
	return;
}

/* ---- desktop right-click menu ---- */
static void desktop_menu(int mx, int my)
{
	static char *items[16];
	static int ids[16];
	int n = 0;

	items[n] = L_MN_REFRESH;	ids[n] = 1; n++;
	items[n] = L_TB_FILES;		ids[n] = 2; n++;
	items[n] = L_TB_CONS;		ids[n] = 3; n++;
	items[n] = L_MN_PAINT;		ids[n] = 4; n++;
	items[n] = L_MN_TASKS;		ids[n] = 5; n++;
	items[n] = L_MN_DISPLAY;	ids[n] = 6; n++;
	items[n] = L_MN_WALL;		ids[n] = 9; n++;
	items[n] = L_MN_ABOUT;		ids[n] = 7; n++;
	items[n] = L_MN_SHUT;		ids[n] = 8; n++;
	menu_pop(mx, my, items, ids, n, 0);
	return;
}

void desktop_menu_action(int id)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct SHEET *c;

	if (id == 1) {
		desktop_draw();
		sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
		taskbar_draw();
	} else if (id == 2) {
		ui_open_files();
	} else if (id == 3) {
		c = open_console(shtctl_g, memtotal_g);
		setname(c->task->name, "console");
		sheet_slide(c, 160, 80);
		sheet_updown(c, shtctl_g->top + 1);
		fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (c - shtctl_g->sheets0));
	} else if (id == 4) {
		ui_open_paint();
	} else if (id == 5) {
		ui_open_tasks2();
	} else if (id == 6) {
		ui_open_panel();
	} else if (id == 7) {
		ui_open_about();
	} else if (id == 8) {
		kernel_shutdown();
	} else if (id == 9) {
		g_wall = (g_wall + 1) & 3;
		desktop_draw();
		sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
		taskbar_draw();
	}
	return;
}

/* ---- shutdown ---- */
void kernel_shutdown(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	int w = binfo->scrnx, h = binfo->scrny, t0;

	io_cli();
	boxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);
	putcn8_asc(binfo->vram, w, w / 2 - 80, h / 2 - 16, COL8_ffffff, L_SHUT_MSG);
	putcn8_asc(binfo->vram, w, w / 2 - 60, h / 2 + 12, COL8_c6c6c6, L_SHUT_BYE);
	t0 = tick10_g;
	while (tick10_g - t0 < 120) {
		io_sti();
		io_hlt();
	}
	io_cli();
	io_out16(0x604, 0x2000);	/* QEMU ACPI PM1a */
	io_out16(0xb004, 0x2000);	/* old QEMU / Bochs */
	io_out16(0x8900, 0x0001);	/* Bochs debug shutdown */
	for (;;) {
		io_hlt();
	}
	return;
}

/* ---- reboot：键盘控制器复位（QEMU / 真机通用） ---- */
void kernel_reboot(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	int w = binfo->scrnx, h = binfo->scrny, t0;

	io_cli();
	boxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);
	putcn8_asc(binfo->vram, w, w / 2 - 96, h / 2 - 8, COL8_ffffff, "Restarting MyOS ...");
	for (t0 = tick10_g; tick10_g - t0 < 60; ) {
		io_sti();
		io_hlt();
	}
	io_cli();
	io_out8(0x64, 0xfe);		/* 8042: pulse reset line */
	io_out8(0x64, 0xfe);
	{	/* 兜底：三重故障 */
		struct SEGMENT_DESCRIPTOR *gdt = (struct SEGMENT_DESCRIPTOR *) 0x00270000;
		int i;
		for (i = 0; i < 8192; i++) {
			set_segmdesc(gdt + i, 0, 0, 0);
		}
		load_gdtr(0xffff, 0x00000000);
	}
	for (;;) {
		io_hlt();
	}
	return;
}

static void title_set(struct SHEET *sht, char *t)
{
	int i;
	for (i = 0; t[i] != 0 && i < 27; i++) {
		sht->title[i] = t[i];
	}
	sht->title[i] = 0;
	return;
}

void taskbar_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf;
	int w, h, y0;
	int i, x, len, bx1;
	char *t;

	if (g_desk_built == 0) {
		return;			/* 登录前不画任务栏 */
	}
	dbg_str("TB:go\r\n");
	buf = sht_back_g->buf;
	w = binfo->scrnx;
	h = binfo->scrny;
	y0 = h - TASKBAR_H;

	vfill(buf, w, 0, y0, w - 1, h - 1, COL8_3c3c3c);
	vfill(buf, w, 0, y0, w - 1, y0 + 1, COL8_848484);
	vfill(buf, w, 0, h - 1, w - 1, h - 1, COL8_000000);

	tb_nbtn = 0;
	tb_time_slot = -1;
	/* start button */
	tb_btn[0].x0 = 4;
	tb_btn[0].x1 = 72;
	tb_btn[0].id = 10;
	tb_btn[0].sht = 0;
	boxfill8(buf, w, RGB6(0, 4, 1), 4, y0 + 3, 72, h - 4);
	boxfill8(buf, w, RGB6(0, 5, 2), 5, y0 + 4, 71, y0 + 4);
	boxfill8(buf, w, RGB6(0, 2, 0), 5, h - 5, 71, h - 5);
	boxfill8(buf, w, COL8_0080ff, 10, y0 + 8, 15, y0 + 13);
	boxfill8(buf, w, COL8_00ffff, 17, y0 + 8, 22, y0 + 13);
	boxfill8(buf, w, COL8_ffff00, 10, y0 + 15, 15, y0 + 20);
	boxfill8(buf, w, COL8_00ff00, 17, y0 + 15, 22, y0 + 20);
	putcn8_asc(buf, w, 28, y0 + 6, COL8_ffffff, L_TB_START);
	tb_nbtn = 1;

	/* one button per open window */
	x = 80;
	if (shtctl_g != 0) {
		for (i = 0; i < MAX_SHEETS && tb_nbtn < 30; i++) {
			struct SHEET *s = &shtctl_g->sheets0[i];
			if (s == 0) {
				continue;
			}
			if ((s->flags & 0x60) == 0) {
				continue;		/* GUI window or console gets a taskbar button */
			}
			t = s->title;
			if (t[0] == 0) {
				t = ((s->flags & 0x20) != 0) ? L_WIN_CONS : L_TB_FILES;
			}
			len = cn_strwidth(t) + 20;
			if (len > 150) {
				len = 150;
			}
			if (x + len > w - 124) {
				break;
			}
			bx1 = x + len;
			boxfill8(buf, w, COL8_6c6c6c, x, y0 + 3, bx1, h - 4);
			boxfill8(buf, w, COL8_a0a0a0, x, y0 + 3, bx1, y0 + 4);
			if (s->height < 0) {
				putcn8_asc(buf, w, x + 9, y0 + 6, COL8_848484, t);
			} else if (s == key_win_g) {
				boxfill8(buf, w, COL8_000080, x, y0 + 3, x + 2, h - 4);
				putcn8_asc(buf, w, x + 9, y0 + 6, COL8_ffffff, t);
			} else {
				putcn8_asc(buf, w, x + 9, y0 + 6, COL8_c6c6c6, t);
			}
			tb_btn[tb_nbtn].x0 = x;
			tb_btn[tb_nbtn].x1 = bx1;
			tb_btn[tb_nbtn].id = 100 + (int) (s - shtctl_g->sheets0);
			tb_btn[tb_nbtn].sht = s;
			tb_nbtn++;
			x = bx1 + 4;
		}
	}

	/* 安全模式标记 */
	if (g_boot_mode != 0) {
		char *tag = (g_boot_mode == 2) ? L_BM_SAFENET : L_BM_SAFE;
		x = w - 130 - cn_strwidth(tag);
		if (x > 80) {
			boxfill8(buf, w, RGB6(5, 0, 0), x, y0 + 5, x + cn_strwidth(tag) + 7, h - 6);
			putcn8_asc(buf, w, x + 4, y0 + 6, COL8_ffffff, tag);
		}
	}

	/* volume + clock at right */
	volbtn_draw();
	timebar_draw();
	sheet_refresh(sht_back_g, 0, y0, w, h);
	return;
}

/* ============ 任务栏音量（喇叭 + 弹出滑块） ============ */
static int vol_open = 0;

int vol_panel_x0(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	return binfo->scrnx - 158;
}

int vol_panel_y0(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	return binfo->scrny - TASKBAR_H - 48;
}

void vol_panel_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf = sht_back_g->buf;
	int w = binfo->scrnx;
	int x0 = vol_panel_x0(), y0 = vol_panel_y0();
	int v, sx0, sx1, lw;
	char s[16];

	if (vol_open == 0) {
		desktop_draw();
		sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
		return;
	}
	boxfill8(buf, w, COL8_3c3c3c, x0, y0, x0 + 151, y0 + 45);
	boxfill8(buf, w, COL8_848484, x0 + 1, y0 + 1, x0 + 150, y0 + 22);
	boxfill8(buf, w, COL8_000080, x0 + 2, y0 + 2, x0 + 149, y0 + 21);
	putfonts8_asc(buf, w, x0 + 8, y0 + 7, COL8_ffffff, "Volume");
	v = sound_get_vol();
	s[0] = '0' + (v / 100) % 10;
	s[1] = '0' + (v / 10) % 10;
	s[2] = '0' + v % 10;
	s[3] = '%';
	s[4] = 0;
	if (v < 100) {
		putfonts8_asc(buf, w, x0 + 120, y0 + 7, COL8_ffffff, &s[1]);
	} else {
		putfonts8_asc(buf, w, x0 + 120, y0 + 7, COL8_ffffff, s);
	}
	if (sound_get_mute() != 0) {
		putfonts8_asc(buf, w, x0 + 64, y0 + 7, COL8_FF0000, "MUTE");
	}
	sx0 = x0 + 10;
	sx1 = x0 + 141;
	boxfill8(buf, w, COL8_000000, sx0, y0 + 28, sx1, y0 + 36);
	boxfill8(buf, w, COL8_6c6c6c, sx0 + 1, y0 + 30, sx1 - 1, y0 + 34);
	lw = (sx1 - sx0 - 4) * v / 100;
	if (lw > 0) {
		boxfill8(buf, w, COL8_00ff00, sx0 + 2, y0 + 30, sx0 + 1 + lw, y0 + 34);
	}
	boxfill8(buf, w, COL8_ffffff, sx0 + 1 + lw, y0 + 27, sx0 + 4 + lw, y0 + 37);
	putfonts8_asc(buf, w, x0 + 8, y0 + 39, COL8_c6c6c6, "click to set volume");
	sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
	return;
}

int vol_panel_hit(int mx, int my)
{
	int x0 = vol_panel_x0(), y0 = vol_panel_y0();
	int sx0 = x0 + 10, sx1 = x0 + 141;
	int v;

	if (vol_open == 0) {
		return 0;
	}
	if (mx < x0 || x0 + 151 < mx || my < y0 || y0 + 45 < my) {
		return 0;
	}
	if (my < y0 + 24) {
		sound_set_mute(sound_get_mute() ? 0 : 1);
		vol_panel_draw();
		return 1;
	}
	v = (mx - sx0) * 100 / (sx1 - sx0);
	sound_set_vol(v);
	vol_panel_draw();
	return 1;
}

void volbtn_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf = sht_back_g->buf;
	int w = binfo->scrnx, y0 = binfo->scrny - TASKBAR_H;
	int x1 = w - 122, x0 = x1 - 24;

	boxfill8(buf, w, COL8_6c6c6c, x0, y0 + 3, x1, binfo->scrny - 4);
	boxfill8(buf, w, COL8_a0a0a0, x0, y0 + 3, x1, y0 + 4);
	boxfill8(buf, w, COL8_ffffff, x0 + 5, y0 + 11, x0 + 8, y0 + 16);
	boxfill8(buf, w, COL8_ffffff, x0 + 9, y0 + 9, x0 + 10, y0 + 18);
	boxfill8(buf, w, COL8_ffffff, x0 + 11, y0 + 7, x0 + 12, y0 + 20);
	if (sound_get_mute() != 0) {
		boxfill8(buf, w, COL8_FF0000, x0 + 15, y0 + 12, x0 + 19, y0 + 15);
	} else if (sound_ready() != 0) {
		boxfill8(buf, w, COL8_00ff00, x0 + 15, y0 + 12, x0 + 16, y0 + 15);
		boxfill8(buf, w, COL8_00ff00, x0 + 17, y0 + 10, x0 + 18, y0 + 17);
	} else {
		boxfill8(buf, w, COL8_848484, x0 + 15, y0 + 13, x0 + 19, y0 + 14);
	}
	tb_btn[tb_nbtn].x0 = x0;
	tb_btn[tb_nbtn].x1 = x1;
	tb_btn[tb_nbtn].id = 21;
	tb_btn[tb_nbtn].sht = 0;
	tb_nbtn++;
	return;
}
/* 任务栏右下角时钟：日期 + 时:分（跟随所选时区） */
void timebar_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf;
	struct DATETIME dt;
	int w, h, y0, bw = 112, x0;
	char s[24];

	if (sht_back_g == 0) {
		return;
	}
	buf = sht_back_g->buf;
	w = binfo->scrnx;
	h = binfo->scrny;
	y0 = h - TASKBAR_H;
	x0 = w - bw - 4;
	time_now(&dt);

	boxfill8(buf, w, COL8_6c6c6c, x0, y0 + 3, x0 + bw - 1, h - 4);
	boxfill8(buf, w, COL8_a0a0a0, x0, y0 + 3, x0 + bw - 1, y0 + 4);

	s[0] = '0' + dt.mo / 10;
	s[1] = '0' + dt.mo % 10;
	s[2] = '-';
	s[3] = '0' + dt.d / 10;
	s[4] = '0' + dt.d % 10;
	s[5] = ' ';
	s[6] = '0' + dt.h / 10;
	s[7] = '0' + dt.h % 10;
	s[8] = ':';
	s[9] = '0' + dt.mi / 10;
	s[10] = '0' + dt.mi % 10;
	s[11] = 0;
	putfonts8_asc(buf, w, x0 + 8, y0 + 6, COL8_ffffff, s);

	if (tb_time_slot < 0) {
		if (tb_nbtn < 32) {
			tb_time_slot = tb_nbtn;
			tb_nbtn++;
		}
	}
	if (tb_time_slot >= 0) {
		tb_btn[tb_time_slot].x0 = x0;
		tb_btn[tb_time_slot].x1 = x0 + bw - 1;
		tb_btn[tb_time_slot].id = 20;
		tb_btn[tb_time_slot].sht = 0;
	}
	sheet_refresh(sht_back_g, x0, y0, x0 + bw, h);
	return;
}

/* 切换界面语言：重画桌面/任务栏，通知所有窗口换标题与内容 */
void lang_apply(int l)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct SHEET *s;
	int i;

	lang_set(l);
	if (sht_back_g != 0) {
		desktop_draw();
		sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
	}
	if (shtctl_g == 0) {
		return;
	}
	taskbar_draw();
	if (sm_vis != 0) {
		sm_close();
	}
	for (i = 1; i <= shtctl_g->top; i++) {
		s = shtctl_g->sheets[i];
		if (s == 0) {
			continue;
		}
		if ((s->flags & 0x40) != 0) {
			if (s->task != 0) {
				fifo32_put(&s->task->fifo, 0x3000);
			}
		} else if ((s->flags & 0x20) != 0) {
			make_wtitle8(s->buf, s->bxsize, L_WIN_CONS, (s->flags & 0x200) != 0);
			sheet_refresh(s, 3, 3, s->bxsize, 21);
			if (s->task != 0) {
				fifo32_put(&s->task->fifo, 0x3000);
			}
		}
	}
	return;
}

/* 关闭 GUI 窗口（任务自己请求） */
void close_guiwin(struct SHEET *sht)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	dbg_str("CG+:\r\n");
	struct TASK *task = sht->task;
	int size = sht->bxsize * sht->bysize;
	memman_free_4k(memman, (int) sht->buf, size);
	sheet_free(sht);
	dbg_str("CGs\r\n");
	if (task != 0) {
		timer_cancelall(&task->fifo);	/* 关键：撤掉该窗口任务的所有定时器，避免唤醒已退出的任务 */
		task_sleep(task);
		if (task->cons_stack != 0) {
			memman_free_4k(memman, task->cons_stack, 64 * 1024);
			task->cons_stack = 0;
		}
		if (task->fifo.buf != 0) {
			memman_free_4k(memman, (int) task->fifo.buf, 128 * 4);
			task->fifo.buf = 0;
			task->fifo.p = 0;
			task->fifo.q = 0;
			task->fifo.size = 0;
			task->fifo.free = 0;
			task->fifo.flags = 0;
			task->fifo.task = 0;
		}
		task->flags = 0;
	}
	dbg_str("CG-\r\n");
	taskbar_draw();		/* 重建任务栏按钮表，避免残留已关闭窗口的按钮 */
	return;
}

/* 分辨率循环切换：800x600 → 1024x768 → 1280x1024 → 1600x1200 →
   1920x1080(2K 档) → 2560x1440 → 3840x2160(4K 档)，哪个切不动就跳过 */
static const struct { short w, h; } mode_tab[] = {
	{ 800, 600 }, { 1024, 768 }, { 1280, 1024 }, { 1600, 1200 },
	{ 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }, { 0, 0 }
};

int kernel_cycle_mode(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	int i, n = 0, cur = 0, tries;

	while (mode_tab[n].w != 0) {
		n++;
	}
	for (i = 0; i < n; i++) {
		if (mode_tab[i].w == binfo->scrnx && mode_tab[i].h == binfo->scrny) {
			cur = i;
		}
	}
	for (tries = 1; tries <= n; tries++) {
		i = (cur + tries) % n;
		if (kernel_set_mode(mode_tab[i].w, mode_tab[i].h) == 0) {
			return 0;
		}
	}
	return -1;
}

/* 切换分辨率：重排桌面与窗口 */
int kernel_set_mode(int w, int h)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int oldw = binfo->scrnx, oldh = binfo->scrny;
	int i, max;

	if (w == oldw && h == oldh) {
		return 0;
	}
	if (vbe_setmode(w, h) != 0) {
		vbe_setmode(oldw, oldh);	/* ?? */
		return -1;
	}
	/* 释放旧的桌面缓冲 */
	memman_free_4k(memman, (int) sht_back_g->buf, oldw * oldh);
	/* 图层 ID 映射表是按旧分辨率分配的，必须跟着放大，否则越界写坏堆 */
	if (shtctl_g->map != 0) {
		memman_free_4k(memman, (int) shtctl_g->map, oldw * oldh);
	}
	shtctl_g->map = (unsigned char *) memman_alloc_4k(memman, w * h);
	if (shtctl_g->map == 0) {
		return -1;
	}
	binfo->scrnx = w;
	binfo->scrny = h;
	sht_back_g->bxsize = w;
	sht_back_g->bysize = h;
	sht_back_g->buf = (unsigned char *) memman_alloc_4k(memman, w * h);
	sheet_setbuf(sht_back_g, sht_back_g->buf, w, h, -1);
	shtctl_g->xsize = w;
	shtctl_g->ysize = h;
	desktop_draw();
	sheet_slide(sht_back_g, 0, 0);
	taskbar_draw();

	/* 把放不下的窗口拉回屏内 */
	max = shtctl_g->top;
	for (i = 1; i <= max; i++) {
		struct SHEET *s = shtctl_g->sheets[i];
		int nx = s->vx0, ny = s->vy0;
		if (nx + s->bxsize > w) nx = w - s->bxsize;
		if (ny + s->bysize > h) ny = h - s->bysize;
		if (nx < 0) nx = 0;
		if (ny < 0) ny = 0;
		if (nx != s->vx0 || ny != s->vy0) {
			sheet_slide(s, nx, ny);
		}
	}
	/* 清屏重绘所有 sheet */
	boxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);
	for (i = 0; i <= shtctl_g->top; i++) {
		struct SHEET *s = shtctl_g->sheets[i];
		sheet_refresh(s, 0, 0, s->bxsize, s->bysize);
	}
	return 0;
}

/* 任务栏点击 */
static void taskbar_click(int mx, int my)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct SHEET *s;
	int i;

	if (my < binfo->scrny - TASKBAR_H) {
		return;
	}
	for (i = 0; i < tb_nbtn; i++) {
		if (tb_btn[i].x0 <= mx && mx <= tb_btn[i].x1) {
			if (tb_btn[i].id == 10) {
				if (sm_vis != 0) {
					sm_close();
				} else {
					sm_open();
				}
			} else if (tb_btn[i].id == 20) {
				ui_open_time();
			} else if (tb_btn[i].id == 21) {
				vol_open = (vol_open == 0) ? 1 : 0;
				vol_panel_draw();
			} else if (tb_btn[i].id >= 100) {
				s = tb_btn[i].sht;
				if (s == 0) {
					return;
				}
				if (s->height < 0) {
					sheet_updown(s, shtctl_g->top);
					if (sht_mouse_g != 0) {
						sheet_updown(sht_mouse_g, shtctl_g->top);
					}
					fifo32_put((struct FIFO32 *) *((int *) 0x0fec),
						5000 + (int) (s - shtctl_g->sheets0));
				} else if (s == key_win_g) {
					sheet_updown(s, -1);
				} else {
					fifo32_put((struct FIFO32 *) *((int *) 0x0fec),
						5000 + (int) (s - shtctl_g->sheets0));
				}
				taskbar_draw();
			}
			return;
		}
	}
	return;
}

static void splash_wait(int n)
{
	int i;
	for (i = 0; i < n; i++) {
		io_hlt();
	}
	return;
}

void HariMain(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	struct SHTCTL *shtctl;
	char s[40];
	struct FIFO32 fifo, keycmd;
	int fifobuf[128], keycmd_buf[32];
	int mx, my, i, new_mx = -1, new_my = 0, new_wx = 0x7fffffff, new_wy = 0;
	unsigned int memtotal;
	struct MOUSE_DEC mdec;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *buf_back, buf_mouse[256];
	struct SHEET *sht_back, *sht_mouse;
	struct TASK *task_a, *task;
	struct TIMER *tb_timer, *tk_timer;
	static char keytable0[0x80] = {
		0,   0,   '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '^', 0x08, 0,
		'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '@', '[', 0x0a, 0, 'A', 'S',
		'D', 'F', 'G', 'H', 'J', 'K', 'L', ';', ':', 0,   0,   ']', 'Z', 'X', 'C', 'V',
		'B', 'N', 'M', ',', '.', '/', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
		0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',
		'2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
		0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
		0,   0,   0,   0x5c, 0,  0,   0,   0,   0,   0,   0,   0,   0,   0x5c, 0,  0
	};
	static char keytable1[0x80] = {
		0,   0,   '!', 0x22, '#', '$', '%', '&', 0x27, '(', ')', '~', '=', '~', 0x08, 0,
		'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '`', '{', 0x0a, 0, 'A', 'S',
		'D', 'F', 'G', 'H', 'J', 'K', 'L', '+', '*', 0,   0,   '}', 'Z', 'X', 'C', 'V',
		'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
		0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',
		'2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
		0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
		0,   0,   0,   '_', 0,   0,   0,   0,   0,   0,   0,   0,   0,   '|', 0,   0
	};
	int key_shift = 0, key_leds = (binfo->leds >> 4) & 7, keycmd_wait = -1, key_e0 = 0, key_ctrl = 0;
	int j, x, y, mmx = -1, mmy = -1, mmx2 = 0, btn_down = 0, rbtn_down = 0;
	struct SHEET *drag_sht = 0;		/* 正在被拖拽绘制的 GUI 窗口 */
	struct SHEET *rz_sht = 0;		/* 正在被拉伸的窗口 */
	int rz_x0 = 0, rz_y0 = 0, rz_w0 = 0, rz_h0 = 0;
	struct SHEET *sht = 0, *key_win, *sht2, *last_active = 0;
	unsigned char *nihongo;
	extern char hankaku[4096];

	init_gdtidt();
	init_pic();
	io_sti();
	g_boot_mode = *((unsigned char *) 0x0ff3);
	if (g_boot_mode > 3) {
		g_boot_mode = 0;
	}
	fifo32_init(&fifo, 128, fifobuf, 0);
	*((int *) 0x0fec) = (int) &fifo;
	init_pit();
	init_keyboard(&fifo, 256);
	enable_mouse(&fifo, 512, &mdec);
	io_out8(PIC0_IMR, 0xf8);
	io_out8(PIC1_IMR, 0xef);
	fifo32_init(&keycmd, 32, keycmd_buf, 0);

	/* ============ 启动画面 ============ */
	init_palette();
	splash_anim();				/* 开场动画：圆点升起 → 汇成球 → 转圈 */
	splash_show(10, "Initializing devices ...");
	splash_wait(40);

	memtotal = memtest(0x00400000, 0xbfffffff);
	memman_init(memman);
	memman_free(memman, 0x00001000, 0x0009e000);	/* 0x00001000 - 0x0009efff */
	memman_free(memman, 0x00400000, memtotal - 0x00400000);

	splash_show(35, "Setting up GDT / IDT / paging ...");
	splash_wait(40);
	shtctl = shtctl_init(memman, binfo->vram, binfo->scrnx, binfo->scrny);
	task_a = task_init(memman);
	fifo.task = task_a;
	setname(task_a->name, "kernel");
	task_run(task_a, 1, 2);
	*((int *) 0x0fe4) = (int) shtctl;
	task_a->langmode = 0;

	/* ---- 硬盘 + FAT32 文件系统 ---- */
	splash_show(55, "Detecting ATA disk (PIO mode) ...");
	splash_wait(45);
	f32_dbg_ata = ata_init();
	f32_dbg_lba = binfo->disk_lba;
	f32_mount(binfo->disk_lba);
	splash_show(75, "Mounting FAT32 file system ...");
	splash_wait(35);
	if (f32_ready() == 1) {
		log_put("==== MyOS 2026 boot ====");
		log_put("kernel: FAT32 mounted, GUI starting");
	}
	cn_init();
	reg_init();
	/* ---- v18：USB 主机控制器（UHCI）探测 ---- */
	usb_init();
	/* ---- v11：用户 / 服务 / 策略 / 计划任务 ---- */
	user_init();
	svc_init();
	gp_init();
	sched_init();
	splash_show(80, L_SPL8);
	splash_wait(30);
	g_boot_mode = boot_menu();
	/* 菜单期间丢弃过 PS/2 数据：退出后清空残留事件 */
	while (fifo32_status(&fifo) > 0) {
		fifo32_get(&fifo);
	}
	if (g_boot_mode == 1 || g_boot_mode == 3) {
		/* 安全模式 / 仅命令行：不加载网卡驱动与协议栈 */
		splash_show(84, "Safe mode: network skipped");
	} else {
		net_init(memman);
		g_net_ok = 1;
		splash_show(85, L_SPL6);
	}
	splash_wait(25);
	splash_show(95, L_SPL7);
	splash_wait(30);

	/* sht_back */
	sht_back  = sheet_alloc(shtctl);
	buf_back  = (unsigned char *) memman_alloc_4k(memman, binfo->scrnx * binfo->scrny);
	sheet_setbuf(sht_back, buf_back, binfo->scrnx, binfo->scrny, -1);
	sht_back_g = sht_back;
	shtctl_g = shtctl;
	memtotal_g = memtotal;
	desktop_draw();

	/* sht_cons 延后到登录成功后创建（见 desk_after_login） */

	/* sht_mouse */
	sht_mouse = sheet_alloc(shtctl);
	sheet_setbuf(sht_mouse, buf_mouse, 16, 16, 99);
	sht_mouse_g = sht_mouse;
	init_mouse_cursor8(buf_mouse, 99);
	mx = (binfo->scrnx - 16) / 2;
	my = (binfo->scrny - 28 - 16) / 2;

	sheet_slide(sht_back,  0,  0);
	sheet_slide(sht_mouse, mx, my);
	sheet_updown(sht_back,  0);
	sheet_updown(sht_mouse, 1);

	/* 让键盘状态和 LED 保持一致 */
	fifo32_put(&keycmd, KEYCMD_LED);
	fifo32_put(&keycmd, key_leds);

	/* 从 FAT32 分区读取日文字体 nihongo.fnt */
	nihongo = f32_readname("nihongo.fnt", &i);
	if (nihongo == 0) {
		nihongo = (unsigned char *) memman_alloc_4k(memman, 16 * 256 + 32 * 94 * 47);
		for (i = 0; i < 16 * 256; i++) {
			nihongo[i] = hankaku[i];
		}
		for (i = 16 * 256; i < 16 * 256 + 32 * 94 * 47; i++) {
			nihongo[i] = 0xff;
		}
	}
	*((int *) 0x0fe8) = (int) nihongo;

	/* 任务栏时钟定时器 */
	tb_timer = timer_alloc();
	timer_init(tb_timer, &fifo, 4000);
	timer_settime(tb_timer, 100);

	/* 10ms 节拍：双击判定与界面计时 */
	tk_timer = timer_alloc();
	timer_init(tk_timer, &fifo, 4001);
	timer_settime(tk_timer, 10);

	/* 网络守护任务（DHCP + 收包） */
	net_start(memman);

	/* 声卡（SB16 + DMA） */
	sound_init(memman);

	/* v11：首次运行或正常启动 → 先走登录界面（Windows 式欢迎屏） */
	ui_open_logon();
	/* 登录窗口独占键盘焦点（否则按键会被底下的控制台吃掉） */
	{
		struct SHEET *ls = ui_logon_sheet();
		g_dbg_top = shtctl->top;
		if (ls != 0) {
			sheet_updown(ls, shtctl->top);
			key_win = ls;
			keywin_on(key_win);
			last_active = ls;
		}
		g_dbg_focusw = (key_win != 0) ? key_win->bxsize : -2;
	}

	for (;;) {
		g_loop_cnt++;
		if ((g_loop_cnt & 0xfffff) == 0) {
			dbg_str("HB ");
			dbg_dec(g_loop_cnt >> 20);
			dbg_str("\r\n");
		}
		/* 登录完成 → 此时才创建桌面（控制台/任务栏/图标可用） */
		if (g_logon_done != 0 && g_desk_built == 0) {
			g_desk_built = 1;
			dbg_str("DB:BEGIN\r\n");
			desk_after_login(&key_win, &last_active);
			dbg_str("DB:END\r\n");
		}
		if ((g_loop_cnt & 0x3f) == 0) { dbg_str("."); }
		dbg_str("S+");
		sched_poll();
		dbg_str("S-");
		/* PS/2 轮询兜底：某些虚拟机/主板不会替 aux 数据触发 IRQ12，
		   这里直接查 8042 状态口，有 aux 数据就自己读出来送进 FIFO。 */
		if ((io_in8(0x64) & 0x21) == 0x21) {
			int rawm = io_in8(0x60);
			fifo32_put(&fifo, rawm + 512);
		}
		net_service();
		if (fifo32_status(&keycmd) > 0 && keycmd_wait < 0) {
			keycmd_wait = fifo32_get(&keycmd);
			wait_KBC_sendready();
			io_out8(PORT_KEYDAT, keycmd_wait);
		}
		io_cli();
		if (fifo32_status(&fifo) == 0) {
			if (new_mx >= 0) {
				io_sti();
				sheet_slide(sht_mouse, new_mx, new_my);
				new_mx = -1;
			} else if (new_wx != 0x7fffffff) {
				io_sti();
				sheet_slide(sht, new_wx, new_wy);
				new_wx = 0x7fffffff;
			} else {
				task_sleep(task_a);
				io_sti();
			}
		} else {
			i = fifo32_get(&fifo);
			io_sti();
			if (key_win != 0 && key_win->flags == 0) {	/* 窗口被关闭 */
				key_win = 0;
				{
					int zz3;
					for (zz3 = shtctl->top - 1; zz3 > 0; zz3--) {
						sht2 = shtctl->sheets[zz3];
						if (sht2 == sht_mouse || sht2->flags == 0) {
							continue;
						}
						key_win = sht2;
						keywin_on(key_win);
						break;
					}
				}
			}
			/* 新打开的窗口自动获得键盘焦点（像 Windows 一样） */
			{
				int zz;
				sht2 = 0;
				for (zz = shtctl->top - 1; zz > 0; zz--) {
					if ((shtctl->sheets[zz]->flags & 0x40) != 0 && shtctl->sheets[zz]->task != 0) {
						sht2 = shtctl->sheets[zz];
						break;
					}
				}
				if (sht2 != 0 && sht2 != last_active) {	/* 只在新窗口出现时切一次 */
					last_active = sht2;
					if (sht2 != key_win && (sht2->flags & 0x200) == 0) {
						if (key_win != 0) {
							keywin_off(key_win);
						}
						key_win = sht2;
						keywin_on(key_win);
					}
				}
			}
			if (i == 256 + 0xe0) {	/* extended key prefix (arrows) */
					key_e0 = 1;
					continue;
				}
				if (key_e0 != 0) {
					key_e0 = 0;
					if (i == 256 + 0x1c) {	/* 小键盘回车 → 当回车处理 */
						if (key_win != 0 && key_win->task != 0) {
							fifo32_put(&key_win->task->fifo, 256 + 13);
						}
						continue;
					}
					if ((i == 256 + 0x48 || i == 256 + 0x50 ||
							i == 256 + 0x4b || i == 256 + 0x4d) &&
							key_win != 0 && (key_win->flags & 0x60) != 0 &&
							key_win->task != 0) {
						fifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));
					}
					continue;
				}
			if (256 <= i && i <= 511) { /* 键盘数据 */
				if (i == 256 + 0x3b) {	/* F1：打开文件搜索 */
					ui_open_search();
					continue;
				}
				if (i == 256 + 0x1d) {	/* 左 Ctrl */
					key_ctrl = 1;
				}
				if (i == 256 + 0x9d) {
					key_ctrl = 0;
				}
				if (key_ctrl != 0 && i == 256 + 0x39) {	/* Ctrl+Space：输入法开关 */
					key_ctrl = 0;
					if (key_win != 0 && key_win->task != 0) {
						fifo32_put(&key_win->task->fifo, MSG_IME);
					}
					continue;
				}
				if (i < 0x80 + 256) {
					if (key_shift == 0) {
						s[0] = keytable0[i - 256];
					} else {
						s[0] = keytable1[i - 256];
					}
				} else {
					s[0] = 0;
				}
				if ('A' <= s[0] && s[0] <= 'Z') {
					if (((key_leds & 4) == 0 && key_shift == 0) ||
							((key_leds & 4) != 0 && key_shift != 0)) {
						s[0] += 0x20;
					}
				}
				if (s[0] != 0) {
					dbg_str("K:");
					dbg_dec(i - 256);
					dbg_str(" kw=");
					dbg_dec((int) key_win);
					dbg_str("\r\n");
					if (key_win != 0) {
						fifo32_put(&key_win->task->fifo, s[0] + 256);
					}
				}
				/* GUI 窗口：把方向键也送进去 */
				if (key_win != 0 && (key_win->flags & 0x40) != 0 && key_win->task != 0) {
					if (i == 256 + 0x48 || i == 256 + 0x50 ||
							i == 256 + 0x4b || i == 256 + 0x4d) {
						fifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));
					}
				}
				if (i == 256 + 0x0f && key_win != 0) {	/* Tab：轮到下一个窗口 */
					{
						int zz2;
						keywin_off(key_win);
						for (zz2 = key_win->height - 1; zz2 > 0; zz2--) {
							if ((shtctl->sheets[zz2]->flags & 0x40) != 0 && shtctl->sheets[zz2]->task != 0) {
								break;
							}
						}
						if (zz2 <= 0) {
							zz2 = shtctl->top - 1;
						}
						key_win = shtctl->sheets[zz2];
						keywin_on(key_win);
					}
				}
				if (i == 256 + 0x2a) {
					key_shift |= 1;
				}
				if (i == 256 + 0x36) {
					key_shift |= 2;
				}
				if (i == 256 + 0xaa) {
					key_shift &= ~1;
				}
				if (i == 256 + 0xb6) {
					key_shift &= ~2;
				}
				if (i == 256 + 0x3a) {	/* CapsLock */
					key_leds ^= 4;
					fifo32_put(&keycmd, KEYCMD_LED);
					fifo32_put(&keycmd, key_leds);
				}
				if (i == 256 + 0x45) {	/* NumLock */
					key_leds ^= 2;
					fifo32_put(&keycmd, KEYCMD_LED);
					fifo32_put(&keycmd, key_leds);
				}
				if (i == 256 + 0x46) {	/* ScrollLock */
					key_leds ^= 1;
					fifo32_put(&keycmd, KEYCMD_LED);
					fifo32_put(&keycmd, key_leds);
				}
				if (i == 256 + 0x3b && key_shift != 0 && key_win != 0) {	/* Shift+F1 */
					task = key_win->task;
					if (task != 0 && task->tss.ss0 != 0) {
						cons_putstr0(task->cons, "\nBreak(key) :\n");
						io_cli();
						task->tss.eax = (int) &(task->tss.esp0);
						task->tss.eip = (int) asm_end_app;
						io_sti();
						task_run(task, -1, 0);
					}
				}
				if (i == 256 + 0x3c && key_shift != 0) {	/* Shift+F2 : 新控制台 */
					if (key_win != 0) {
						keywin_off(key_win);
					}
					key_win = open_console(shtctl, memtotal);
					setname(key_win->task->name, "console");
					sheet_slide(key_win, 32, 4);
					sheet_updown(key_win, shtctl->top + 1);
					keywin_on(key_win);
				}
				if (i == 256 + 0x57) {	/* F11 */
					sheet_updown(shtctl->sheets[1], shtctl->top);
				}
				if (i == 256 + 0x58) {	/* F12 : 分辨率切换 */
					kernel_cycle_mode();
				}
				if (i == 256 + 0xfa) {
					keycmd_wait = -1;
				}
				if (i == 256 + 0xfe) {
					wait_KBC_sendready();
					io_out8(PORT_KEYDAT, keycmd_wait);
				}
			} else if (512 <= i && i <= 767) { /* 鼠标数据 */
				if (mouse_decode(&mdec, i - 512) != 0) {
					mouse_pk_g++;
					mx += mdec.x;
					my += mdec.y;
					if (mx < 0) {
						mx = 0;
					}
					if (my < 0) {
						my = 0;
					}
					if (mx > binfo->scrnx - 1) {
						mx = binfo->scrnx - 1;
					}
					if (my > binfo->scrny - 1) {
						my = binfo->scrny - 1;
					}
					new_mx = mx;
					new_my = my;
					if ((mdec.btn & 0x06) != 0) {
						if (rbtn_down == 0) {
							int hit = 0;
							rbtn_down = 1;
							if (menu_visible() != 0) {
								menu_pick(mx, my);
							} else if (sm_vis != 0) {
								sm_close();
							} else if (my < binfo->scrny - TASKBAR_H) {
								for (j = shtctl->top; j > 0; j--) {
									sht = shtctl->sheets[j];
									if (sht == sht_mouse) {
										continue;
									}
									x = mx - sht->vx0;
									y = my - sht->vy0;
									if (0 <= x && x < sht->bxsize && 0 <= y && y < sht->bysize) {
										if (sht->buf[y * sht->bxsize + x] != sht->col_inv) {
											hit = 1;
											if ((sht->flags & 0x40) != 0 && sht->task != 0) {
												io_cli();
												fifo32_put(&sht->task->fifo, 0x2004);
												fifo32_put(&sht->task->fifo, x);
												fifo32_put(&sht->task->fifo, y);
												io_sti();
											}
											break;
										}
									}
								}
								if (hit == 0) {
									desktop_menu(mx, my);
								}
							}
						}
					} else {
						rbtn_down = 0;
					}
					if ((mdec.btn & 0x01) != 0) {
						if (btn_down == 0) {
							int hit = 0;
							btn_down = 1;
							mmx = -1;
							if (menu_visible() != 0) {
								menu_pick(mx, my);
							} else if (sm_vis != 0) {
								/* 开始菜单打开时，这次点击只用于菜单 */
								j = sm_hit(mx, my);
								sm_close();
								if (j > 0) {
									sm_action(j);
								}
							} else {
								for (j = shtctl->top; j > 0; j--) {
									sht = shtctl->sheets[j];
									if (sht == sht_mouse) {	/* 鼠标指针层不参与点击判定 */
										continue;
									}
									x = mx - sht->vx0;
									y = my - sht->vy0;
									if (0 <= x && x < sht->bxsize && 0 <= y && y < sht->bysize) {
										if (sht->buf[y * sht->bxsize + x] != sht->col_inv) {
											hit = 1;
											sheet_updown(sht, shtctl->top);
											sheet_updown(sht_mouse, shtctl->top);	/* 指针永远可见 */
											if (sht != key_win) {
												if (key_win != 0) {
													keywin_off(key_win);
												}
												key_win = sht;
												keywin_on(key_win);
											}
											if ((sht->flags & 0x40) != 0 &&
													sht->bxsize - 22 <= x && sht->bysize - 22 <= y) {
												/* 右下角把手：开始拉伸窗口 */
												rz_sht = sht;
												rz_x0 = mx;
												rz_y0 = my;
												rz_w0 = sht->bxsize;
												rz_h0 = sht->bysize;
												break;
											}
											if (3 <= x && x < sht->bxsize - 51 && 3 <= y && y < 21) {
												mmx = mx;
												mmy = my;
												mmx2 = sht->vx0;
												new_wy = sht->vy0;
											}
											if (5 <= y && y < 19 && sht->bxsize - 51 <= x && x < sht->bxsize - 5) {
												if (x >= sht->bxsize - 21) {
													/* close: rightmost button */
													if ((sht->flags & 0x10) != 0) {
														task = sht->task;
														cons_putstr0(task->cons, "\nBreak(mouse) :\n");
														io_cli();
														task->tss.eax = (int) &(task->tss.esp0);
														task->tss.eip = (int) asm_end_app;
														io_sti();
														task_run(task, -1, 0);
													} else {
														task = sht->task;
														sheet_updown(sht, -1);
														if (key_win != 0) {
															keywin_off(key_win);
														}
														key_win = shtctl->sheets[shtctl->top - 1];
														if (key_win != 0) {
															keywin_on(key_win);
														}
														io_cli();
														fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 3000 + (int) (sht - shtctl->sheets0));
														io_sti();
													}
												} else if (x >= sht->bxsize - 36) {
													/* maximize / restore */
													gui_toggle_max(sht);
												} else {
													/* minimize */
													sheet_updown(sht, -1);
													taskbar_draw();
												}
											}
											/* GUI 窗口：把点击坐标送进任务 */
											if ((sht->flags & 0x40) != 0 && sht->task != 0) {
												if (!(3 <= x && x < sht->bxsize - 3 && 3 <= y && y < 21) &&
														!(5 <= y && y < 19 && sht->bxsize - 51 <= x)) {
													io_cli();
													fifo32_put(&sht->task->fifo, 0x2000);
													fifo32_put(&sht->task->fifo, x);
													fifo32_put(&sht->task->fifo, y);
													io_sti();
													drag_sht = sht;		/* 之后拖动会收到 0x2001 */
												}
											}
											break;
										}
									}
								}
								if (hit == 0) {
									if (vol_open != 0 && vol_panel_hit(mx, my) != 0) {
										/* volume panel handled */
									} else if (my >= binfo->scrny - TASKBAR_H) {
										taskbar_click(mx, my);
									} else {
										/* 桌面图标：双击打开 */
										for (j = 0; j < DI_N; j++) {
											if (dicon[j].x - 4 <= mx && mx < dicon[j].x + 36 &&
													dicon[j].y - 2 <= my && my < dicon[j].y + 54) {
												if (dicon_sel != j) {
													dicon_sel = j;
													desktop_draw();
													sheet_refresh(sht_back, 0, 0, binfo->scrnx, binfo->scrny);
												}
												/* 准备拖动：记录按下点与图标左上角的偏移 */
												dicon_drag = j;
												dicon_drag_dx = mx - dicon[j].x;
												dicon_drag_dy = my - dicon[j].y;
												dicon_drag_moved = 0;
												if (is_dblclick(dicon[j].id, tick10_get()) != 0) {
													dicon_drag = -1;	/* 双击打开窗口，不进入拖动 */
													desktop_action(dicon[j].id);
												}
												break;
											}
										}
									}
								}
							}
						}
						if (dicon_drag >= 0) {
							/* 把图标拖到鼠标位置（夹在桌面可视区内） */
							int nx = mx - dicon_drag_dx;
							int ny = my - dicon_drag_dy;
							if (nx < 0) nx = 0;
							if (ny < 0) ny = 0;
							if (nx > binfo->scrnx - 40) nx = binfo->scrnx - 40;
							if (ny > binfo->scrny - TASKBAR_H - 54) ny = binfo->scrny - TASKBAR_H - 54;
							if (nx != dicon[dicon_drag].x || ny != dicon[dicon_drag].y) {
								dicon[dicon_drag].x = nx;
								dicon[dicon_drag].y = ny;
								dicon_drag_moved = 1;
								dc_id = 0;		/* 拖过就不算双击的第一下 */
								desktop_draw();
								sheet_refresh(sht_back, 0, 0, binfo->scrnx, binfo->scrny);
							}
						} else if (mmx >= 0) {
							x = mx - mmx;
							y = my - mmy;
							new_wx = (mmx2 + x + 2) & ~3;
							new_wy = new_wy + y;
							mmy = my;
						} else if (rz_sht != 0) {
							/* 拉伸中：实时改窗口大小（内容左上角对齐） */
							int nw = rz_w0 + (mx - rz_x0);
							int nh = rz_h0 + (my - rz_y0);
							nw = (nw + 3) & ~3;
							if (nw > binfo->scrnx - rz_sht->vx0) {
								nw = binfo->scrnx - rz_sht->vx0;
							}
							if (nh > binfo->scrny - TASKBAR_H - rz_sht->vy0) {
								nh = binfo->scrny - TASKBAR_H - rz_sht->vy0;
							}
							gui_resize(rz_sht, nw, nh);
						} else if (drag_sht != 0 && drag_sht->task != 0) {
							/* 拖拽绘制：把鼠标位置送进窗口任务 */
							io_cli();
							if (fifo32_status(&drag_sht->task->fifo) < 16) {
								fifo32_put(&drag_sht->task->fifo, 0x2001);
								fifo32_put(&drag_sht->task->fifo, mx - drag_sht->vx0);
								fifo32_put(&drag_sht->task->fifo, my - drag_sht->vy0);
							}
							io_sti();
						}
					} else {
						btn_down = 0;
						mmx = -1;
						rz_sht = 0;
						if (dicon_drag >= 0) {
							/* 松手：图标留在新位置 */
							dicon_sel = dicon_drag;
							dicon_drag = -1;
							desktop_draw();
							sheet_refresh(sht_back, 0, 0, binfo->scrnx, binfo->scrny);
						}
						if (drag_sht != 0 && drag_sht->task != 0) {
							io_cli();
							fifo32_put(&drag_sht->task->fifo, 0x2002);
							io_sti();
						}
						drag_sht = 0;
						if (new_wx != 0x7fffffff) {
							sheet_slide(sht, new_wx, new_wy);
							new_wx = 0x7fffffff;
						}
					}
				}
			} else if (i == 4001) {			/* 10ms ?? */
				tick10_g++;
				timer_settime(tk_timer, 10);
			} else if (i == 4000) {			/* 任务栏时钟 */
				uptime_10++;
				hb_1s++;
				if (hb_1s >= 10) {
					hb_1s = 0;
					dbg_str("T\r\n");
					usb_poll();			/* 每 1 秒轮询一次 USB 端口（热插拔） */
				}
				timebar_draw();
				timer_settime(tb_timer, 100);
				demo_poll();
			} else if (768 <= i && i <= 1023) {	/* 控制台关闭 */
				close_console(shtctl->sheets0 + (i - 768));
			} else if (1024 <= i && i <= 2023) {
				close_constask(taskctl->tasks0 + (i - 1024));
			} else if (2024 <= i && i <= 2279) {	/* 控制台窗口关闭 */
				sht2 = shtctl->sheets0 + (i - 2024);
				memman_free_4k(memman, (int) sht2->buf, sht2->bxsize * sht2->bysize);
				sheet_free(sht2);
			} else if (5000 <= i && i <= 5255) {	/* 请求键盘焦点 */
				sht2 = shtctl->sheets0 + (i - 5000);
				if (sht2->flags != 0) {
					if (key_win != 0) {
						keywin_off(key_win);
					}
					key_win = sht2;
					sheet_updown(sht2, shtctl->top);
					taskbar_draw();
					sheet_updown(sht_mouse, shtctl->top);	/* 指针永远可见 */
					keywin_on(key_win);
				}
			} else if (3000 <= i && i <= 3255) {	/* GUI 窗口关闭 */
				dbg_num("CLM", i - 3000);
				close_guiwin(shtctl->sheets0 + (i - 3000));
			}
		}
	}
}

void keywin_off(struct SHEET *key_win)
{
	key_win->flags &= ~0x200;
	change_wtitle8(key_win, 0);
	if (key_win_g == key_win) {
		key_win_g = 0;
	}
	if ((key_win->flags & 0x60) != 0 && key_win->task != 0) {
		fifo32_put(&key_win->task->fifo, 3);
	}
	return;
}

void keywin_on(struct SHEET *key_win)
{
	key_win->flags |= 0x200;
	key_win_g = key_win;
	change_wtitle8(key_win, 1);
	if ((key_win->flags & 0x60) != 0 && key_win->task != 0) {
		fifo32_put(&key_win->task->fifo, 2);
	}
	return;
}

struct TASK *open_constask(struct SHEET *sht, unsigned int memtotal)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task = task_alloc();
	int *cons_fifo = (int *) memman_alloc_4k(memman, 128 * 4);
	task->cons_stack = memman_alloc_4k(memman, 64 * 1024);
	task->tss.esp = task->cons_stack + 64 * 1024 - 16;
	task->tss.eip = (int) &console_task;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	*((int *) (task->tss.esp + 4)) = (int) sht;
	*((int *) (task->tss.esp + 8)) = memtotal;
	*((int *) (task->tss.esp + 12)) = 0;		/* 启动命令 */
	*((int *) (task->tss.esp + 16)) = 0;		/* appmode = 0 */
	fifo32_init(&task->fifo, 128, cons_fifo, task);
	task_run(task, 2, 2);
	return task;
}

/* 带启动命令的控制台任务（文件管理器双击 exe 用） */
struct TASK *open_constask_cmd(struct SHEET *sht, unsigned int memtotal, char *cmd)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task = task_alloc();
	int *cons_fifo = (int *) memman_alloc_4k(memman, 128 * 4);
	task->cons_stack = memman_alloc_4k(memman, 64 * 1024);
	task->tss.esp = task->cons_stack + 64 * 1024 - 16;
	task->tss.eip = (int) &console_task;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	*((int *) (task->tss.esp + 4)) = (int) sht;
	*((int *) (task->tss.esp + 8)) = memtotal;
	*((int *) (task->tss.esp + 12)) = (int) cmd;
	*((int *) (task->tss.esp + 16)) = 1;		/* appmode=1: no banner, no prompt */
	fifo32_init(&task->fifo, 128, cons_fifo, task);
	task_run(task, 2, 2);
	return task;
}

unsigned int memtotal_get(void)
{
	return memtotal_g;
}

/* 新建一个控制台窗口，并在其中自动执行 cmd */
struct SHEET *open_console_exec(char *cmd)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHEET *sht = sheet_alloc(shtctl_g);
	unsigned char *buf = (unsigned char *) memman_alloc_4k(memman, 480 * 240);
	char *c = (char *) memman_alloc_4k(memman, 64);
	int i;

	for (i = 0; i < 60 && cmd[i] != 0; i++) {
		c[i] = cmd[i];
	}
	c[i] = 0;
	sheet_setbuf(sht, buf, 480, 240, -1);
	make_window8(buf, 480, 240, L_WIN_CONS, 0);
	make_textbox8(sht, 8, 28, 464, 192, COL8_000000);
	sht->task = open_constask_cmd(sht, memtotal_g, c);
	sht->flags |= 0x20;
	title_set(sht, c);
	sheet_slide(sht, 40, 30);
	sheet_updown(sht, shtctl_g->top + 1);
	fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (sht - shtctl_g->sheets0));
	return sht;
}

struct SHEET *open_console(struct SHTCTL *shtctl, unsigned int memtotal)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHEET *sht = sheet_alloc(shtctl);
	unsigned char *buf = (unsigned char *) memman_alloc_4k(memman, 480 * 240);
	sheet_setbuf(sht, buf, 480, 240, -1);
	make_window8(buf, 480, 240, L_WIN_CONS, 0);
	make_textbox8(sht, 8, 28, 464, 192, COL8_000000);
	sht->task = open_constask(sht, memtotal);
	sht->flags |= 0x20;
	title_set(sht, L_WIN_CONS);
	return sht;
}

void close_constask(struct TASK *task)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	task_sleep(task);
	memman_free_4k(memman, task->cons_stack, 64 * 1024);
	memman_free_4k(memman, (int) task->fifo.buf, 128 * 4);
	task->flags = 0;
	return;
}

void close_console(struct SHEET *sht)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task = sht->task;
	memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize);
	sheet_free(sht);
	close_constask(task);
	return;
}








/* ================= v11 导出：桌面/会话 ================= */
static int demo_step = -1;
static int demo_tick = 0;
void demo_poll(void)		/* 演示/便捷：无密码用户自动登录 + 依次打开各新窗口（交付前置 0） */
{
	int st;
	if (g_demo == 0) {
		return;
	}
	st = (uptime_10 - 8) / 8;
	if (st < 0 || st == demo_step) {
		return;
	}
	demo_step = st;
	if (st == 0) {
		ui_open_services();
	} else if (st == 1) {
		ui_open_sched();
	} else if (st == 2) {
		ui_open_users();
	} else if (st == 3) {
		ui_open_gpedit();
	} else if (st == 4) {
		ui_open_tasks2();
	}
	return;
}

void desk_next_wall(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	g_wall = (g_wall + 1) & 3;
	desktop_draw();
	sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
	taskbar_draw();
	return;
}

void desktop_refresh_all(void)
{
	dbg_str("RA:+\r\n");
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	desktop_draw();
	dbg_str("RA:draw\r\n");
	sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);
	dbg_str("RA:refresh\r\n");
	taskbar_draw();
	dbg_str("RA:-\r\n");
	return;
}

/* 注销：向所有子窗口投递关闭消息（不强制删层，让各任务自己收尾） */
void desk_close_all(void)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *s;
	struct TASK *t;
	int i;
	if (shtctl == 0) {
		return;
	}
	for (i = shtctl->top - 1; i >= 0; i--) {
		s = shtctl->sheets[i];
		if (s == sht_back_g || s == sht_mouse_g) {
			continue;
		}
		t = s->task;
		if (t == 0) {
			continue;
		}
		if (t->flags == 0 || t->fifo.buf == 0) {	/* 已结束的任务，别再投递 */
			continue;
		}
		fifo32_put(&t->fifo, MSG_CLOSE);
	}
	return;
}

/* ================= v11 导出：采样 ================= */
int g_loop_cnt = 0;			/* 主循环迭代计数（CPU 占用估算用） */

unsigned int mem_total_kb(void)
{
	return memtotal_g / 1024;
}

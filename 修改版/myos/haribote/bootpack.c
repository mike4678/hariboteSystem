/* MyOS 2.0 �ں������� (���� harib27f + FAT32) */



#include "bootpack.h"



#include <stdio.h>

#include <string.h>



#define KEYCMD_LED		0xed



/* ---- ������ ---- */

#define TASKBAR_H		28

#define TASKBAR_W		28

struct TBTN {

	int x0, x1, y0, y1, id;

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

int g_tb_pos = 0;			/* ������λ�ã�0=�� 1=�� 2=�� 3=�ң�ע��� TBPOS�� */



/* ��ǰ���״̬�����ⲿ���� apilib ��ȡ������Ϊ��Ļ�������꣩ */

int g_mouse_x = 0, g_mouse_y = 0, g_mouse_btn = 0;



/* ֡������DWM 60fps ��ͼ�� */

/* TEST-ONLY timing helpers: 32-bit only, gas2nask cannot emit .quad */

unsigned int g_sync_cyc = 0;

static int g_last_submit = 0;

int g_sync_num = 0;



unsigned int rdtsc32(void);	/* TEST-ONLY */

static int g_frame_tick = -1;	/* ��һ�κϳɶ�Ӧ�� 10ms tick */

int g_frames = 0;		/* �Ѻϳ�֡�� */

static struct TIMER *g_frm_timer = 0;	/* 10ms ֡��ʱ�� */

static struct SHEET *g_drag_win = 0;	/* ���ڱ��϶��Ĵ��ڣ��������϶��� */

int g_mv = 0;				/* �϶���������������̽�룩 */

static int g_sync_ticks = 0;		/* �ۼ��� dwm_sync ��ĵ��� tick */

static int g_frm_cnt = 0;		/* ֡��ʱ���¼����� */



/* �������������Σ������������Σ��������꣩������=��/��������=��/�� */

static void tb_rect(int *rx0, int *ry0, int *rx1, int *ry1)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	int w = binfo->scrnx, h = binfo->scrny;

	switch (g_tb_pos) {

	case 1:		/* ���� */

		*rx0 = 0; *ry0 = 0; *rx1 = w - 1; *ry1 = TASKBAR_H - 1;

		break;

	case 2:		/* ��� */

		*rx0 = 0; *ry0 = 0; *rx1 = TASKBAR_W - 1; *ry1 = h - 1;

		break;

	case 3:		/* �Ҳ� */

		*rx0 = w - TASKBAR_W; *ry0 = 0; *rx1 = w - 1; *ry1 = h - 1;

		break;

	default:	/* �ײ� */

		*rx0 = 0; *ry0 = h - TASKBAR_H; *rx1 = w - 1; *ry1 = h - 1;

	}

	return;

}

static int tb_is_h(void) { return g_tb_pos == 0 || g_tb_pos == 1; }

static int tb_hit(int mx, int my)

{

	int bx0, by0, bx1, by1;

	tb_rect(&bx0, &by0, &bx1, &by1);

	return (mx >= bx0 && mx <= bx1 && my >= by0 && my <= by1);

}



static int uptime_10 = 0;

static int tick10_g = 0;

int mouse_pk_g = 0;

int mouse_raw_g = 0;		/* ���յ���������ݰ��������ԣ� */



/* ����ģʽ��0=���� 1=��ȫģʽ 2=��ȫģʽ+���� 3=�������� */

int g_boot_mode = 0;

int g_no_restart = 0;		/* F8��ϵͳ����ʧ��ʱ������ */

int g_boot_log = 0;		/* F8����¼����������־ */

int g_run_memtest = 0;		/* �����˵�ѡ�����ڴ���� */

static int hb_1s = 0;

int g_wall = 0;			/* ��ֽ��ʽ 0..3 */

int g_net_ok = 0;		/* �����Ƿ��ѳ�ʼ�� */

int g_dbg_focusw = -1;

int g_dbg_top = -1;

int g_demo = 0;			/* 0 = ������¼��Administrator Ĭ�Ͽ����룬�س������� */

int g_logon_done = 0;		/* 1 = �����û���¼����ʾ���ڿ�ʼ���� */

int g_desk_built = 0;
int g_power_lock = 0;



/* 10ms �����ۼƣ�˫���ж��ã� */

int tick10_get(void)

{

	return tick10_g;

}



/* ---- ���������õ�ɫ�� 16..47 ---- */



/* �����ַ������ƣ��ں˲����� libc�� */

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

		unsigned int *row = (unsigned int *) v + y * w;

		for (x = x0; x <= x1; x++) {

			row[x] = (unsigned int) c;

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

							((unsigned int *) v)[Y * w + X] = (unsigned int) col;

						}

					}

				}

			}

		}

		x += 8 * scale;

	}

	return;

}



/* ---- ʵ��Բ�� ---- */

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



/* ---- ��æ�ȣ��������ж� / timer�� ---- */

static void spin_loop(int n)

{

	volatile int i;

	for (i = 0; i < n; i++) {

		;

	}

	return;

}



/* ---- ��ɫ�����־�����У� ---- */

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



/* ---- ���Ͻ� Source(c) ---- */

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



/* ---- ��������������Բ�����¶��ϻ�۳�����תȦ ---- */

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

			char *tip = "Alpha 1.79";

			vtext(v, w, cx - 4 * 8 * 2, cy + 96, COL8_3c3c3c, 2, tip);

		}



		for (i = 0; i < 12; i++) {

			if (f < 40) {

				/* �׶�һ�����·����������ŵ�Բ���� */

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

				/* �׶ζ�����Ȧ��ת */

				k = (i + (f - 40) / 3) % 12;

				bx = cx + (dx[k] * R) / 64;

				by = cy + (dy[k] * R) / 64;

				r = 5;

			} else if (f < 84) {

				/* �׶�������������£�����һ���� */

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

				/* �׶��ģ�ֻ����������Χ���ٻ��� */

				bx = cx;

				by = cy;

				r = 0;

			}

			if (r > 0) {

				vdot(v, w, bx, by, r, COL8_ffffff);

			}

		}



		if (f >= 80) {

			/* ������ */

			t = (f - 80) * 100 / 10;

			if (t > 100) {

				t = 100;

			}

			r = (6 + t * 6 / 100);

			vdot(v, w, cx, cy, r, COL8_ffffff);

			/* תȦ���أ���Ȧ 8 �������� */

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

				/* ��£�׶β���Ȧ */

			}

		}

		spin_loop(2500000);

	}

	return;

}

/* �������棺Windows Vista ��񣨴��ڵ� + ���뼫����� + �����־ + �ײ������������� */

void splash_show(int percent, char *msg)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *v = binfo->vram;

	int w = binfo->scrnx, h = binfo->scrny;

	int x, y, cx, cy, dx, dy, d2, r2, c, lx, ly, by, bx, bw, off, i, lw;

	unsigned int *p;



	(void) msg;

	vfill(v, w, 0, 0, w - 1, h - 1, COL8_000000);



	/* ������� */

	cx = w / 2;

	cy = h / 2 - h / 10;

	r2 = h / 3;

	for (y = cy - r2; y <= cy + r2; y++) {

		if (y < 0 || y >= h) { continue; }

		p = (unsigned int *) v + y * w;

		for (x = cx - r2; x <= cx + r2; x++) {

			if (x < 0 || x >= w) { continue; }

			dx = x - cx;

			dy = y - cy;

			d2 = dx * dx + dy * dy;

			if (d2 > r2 * r2) { continue; }

			c = 46 - d2 * 46 / (r2 * r2);

			if (c <= 0) { continue; }

			p[x] = 0xFF000000 | ((unsigned int) (c / 2) << 16)

					| ((unsigned int) (c * 4 / 5) << 8) | (unsigned int) (c * 3 / 2);

		}

	}



	/* �����־ */

	lx = w / 2 - 45;

	ly = cy - 48;

	splash_logo(v, w, lx, ly, 90);



	/* ��־�·��汾�֣�Vista ����ʲô��û�У�ֻ���ܵ���һ�У� */

	{

		char *tt = "Alpha 1.79";

		int len = 0;

		while (tt[len] != 0) { len++; }

		vtext(v, w, (w - len * 8 * 2) / 2, ly + 108, 0xFF9A9A9A, 2, tt);

	}



	/* �ײ�������������Vista ������ */

	bw = 300;

	if (bw > w / 2) { bw = w / 2; }

	bx = (w - bw) / 2;

	by = h - h / 6;

	vfill(v, w, bx, by, bx + bw, by + 3, 0xFF303030);

	off = (percent * 7) % (bw + 60) - 30;

	for (i = 0; i < 3; i++) {

		int sx = bx + off + i * 34;

		lw = 22;

		if (sx < bx) { lw -= (bx - sx); sx = bx; }

		if (sx + lw > bx + bw) { lw = bx + bw - sx; }

		if (lw <= 0) { continue; }

		vfill(v, w, sx, by, sx + lw, by + 2, 0xFFF0F0F0);

	}



	/* ���°�Ȩ������Ʒ�� */

	vtext(v, w, 24, h - 34, 0xFF808080, 1, "(C) Source 2026");

	splash_sign(v, w, w);

	return;

}

/* ============ ����ѡ��˵����ڵװ��֣�boot.ini ��� ============ */

static void boot_menu_draw(int sel, int left, int adv)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *v = binfo->vram;

	int w = binfo->scrnx, h = binfo->scrny;

	int n = adv ? 5 : 2;

	char *items[5];

	char s[4];

	int x0 = w / 2 - 280, y = 130, i;



	if (adv != 0) {

		items[0] = L_BM_2;

		items[1] = L_BM_3;

		items[2] = L_BM_4;

		items[3] = "\xCA\xA7\xB0\xDC\xCA\xB1\xB2\xBB\xD6\xD8\xC6\xF4";	/* ʧ��ʱ������ */

		items[4] = "\xBC\xC7\xC2\xBC\xC6\xF4\xB6\xAF\xB9\xFD\xB3\xCC\xC8\xD5\xD6\xBE";	/* ��¼����������־ */

	} else {

		items[0] = L_BM_TITLE;

		items[1] = "Memory test";

	}



	/* �ڵװ��� */

	boxfill8(v, w, COL8_000000, 0, 0, w - 1, h - 1);

	putcn8_asc(v, w, x0, 60, COL8_ffffff, "MyOS 2026  Boot Options");



	for (i = 0; i < n; i++) {

		int y0 = y + i * 34;

		if (i == sel) {

			boxfill8(v, w, COL8_000080, x0, y0, x0 + 560, y0 + 28);

			putcn8_asc(v, w, x0 + 16, y0 + 8, COL8_ffffff, items[i]);

		} else {

			putcn8_asc(v, w, x0 + 16, y0 + 8, COL8_ffffff, items[i]);

		}

	}



	/* �ײ���ʾ + ����ʱ���������ڡ������͹��ϻָ�����ģ� */

	putcn8_asc(v, w, x0, h - 60, COL8_c6c6c6, "Up/Down select   Enter ok   F8 advanced");

	if (left >= 10) {

		s[0] = '0' + left / 10;

		s[1] = '0' + left % 10;

		s[2] = 0;

	} else {

		s[0] = '0' + left;

		s[1] = 0;

	}

	putcn8_asc(v, w, x0 + 380, h - 60, COL8_ffffff, "auto start in");

	putcn8_asc(v, w, x0 + 500, h - 60, COL8_ffffff, s);

	return;

}



/* ���� g_boot_mode��0=���� 1=��ȫ 2=��ȫ+���� 3=�������У����� g_no_restart/g_boot_log/g_run_memtest */

static int boot_menu(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	struct FIFO32 *fifo = (struct FIFO32 *) *((int *) 0x0fec);

	int sel = 0, left, idle = 0, i, c, ret = -1;

	int adv = 0, n;

	struct MOUSE_DEC mm;

	int my = 0, yi;



	mm.phase = 0;

	dbg_str("BM:enter\r\n");

	if (binfo->scrnx < 700 || binfo->scrny < 460) {

		return 0;			/* �ֱ���̫С�������˵� */

	}

	/* ͣ��ʱ����ڡ��ҵĵ���-����-�����͹��ϻָ������ */

	left = reg_geti("BootTimeout", 15);

	if (left < 3) {

		left = 3;

	}

	if (left > 60) {

		left = 60;

	}

	n = adv ? 5 : 2;

	boot_menu_draw(sel, left, adv);

	for (;;) {

		if (fifo32_status(fifo) == 0) {

			io_hlt();		/* ÿ�λ���Լ 10ms��PIT 100Hz�� */

			idle++;

			if (idle >= 100) {

				idle = 0;

				left--;

				if (left <= 0) {

					ret = sel;

					break;

				}

				boot_menu_draw(sel, left, adv);

			}

			continue;

		}

		i = fifo32_get(fifo);

		dbg_str("BM:i="); dbg_hex(i); dbg_str("\r\n");

		if (i >= 512) {

			/* ��꣺���벢����� y ����ѡ��˵��� */

			if (mouse_decode(&mm, (unsigned char) (i - 512)) == 1) {

				my += mm.y;

				if ((mm.btn & 0x01) != 0) {

					for (yi = 0; yi < n; yi++) {

						int y0 = 130 + yi * 34;

						if (my >= y0 && my < y0 + 28) { sel = yi; ret = yi; break; }

					}

				}

			}

			continue;

		}

		if (256 <= i && i < 512) {

			c = i - 256;

			if (c == 0x42) {			/* F8���߼�����ѡ���� */

				adv = 1 - adv;

				sel = 0;

				n = adv ? 5 : 2;

				boot_menu_draw(sel, left, adv);

				continue;

			}

			if (c >= 0x02 && c <= 0x06) {		/* ���ּ�ֱ��ѡ�� */

				if (c - 0x02 < n) {

					ret = c - 0x02;

					break;

				}

			}

			if (c == 0x48 && sel > 0) {		/* �� */

				sel--;

				boot_menu_draw(sel, left, adv);

			} else if (c == 0x50 && sel < n - 1) {	/* �� */

				sel++;

				boot_menu_draw(sel, left, adv);

			} else if (c == 0x1c) {			/* �س� */

				ret = sel;

				break;

			}

		}

	}



	dbg_str("BM:ret="); dbg_hex(ret); dbg_str("\r\n");

	if (adv != 0) {

		switch (ret) {

		case 0: g_boot_mode = 1; break;		/* ��ȫģʽ */

		case 1: g_boot_mode = 2; break;		/* ������İ�ȫģʽ */

		case 2: g_boot_mode = 3; break;		/* �������д��� */

		case 3: g_boot_mode = 0; g_no_restart = 1; break;	/* ʧ�ܲ����� */

		case 4: g_boot_mode = 0; g_boot_log = 1; break;	/* ��¼������־ */

		}

	} else {

		g_boot_mode = 0;

		if (ret == 1) {

			g_run_memtest = 1;			/* �ڴ���� */

		}

	}

	splash_show(80, L_SPL8);

	return g_boot_mode;

}



/* ============ �ڴ���ԣ�Memtest ��񣬽�ɨ����ҳ���������ں�ռ������ ============ */

#define MT_ERR_N 24

/* ���ڴ汣������1MB �������ں�ӳ��/ջ/BOOTINFO/FIFO/�ж���������

 * �ڴ�����Ͻ�д�룬����Ȼ��ں˵��²���һ���˻�ϵͳ�� */

#define MT_PROT 0x00100000u

#define MT_TEST_N 7            /* �㷨������5 ���� + ���ƶ� + ��ַ���� */

#define MT_PASS_N 2            /* �� Pass ѭ������ */

static unsigned int mt_err_addr[MT_ERR_N];

static unsigned int mt_err_exp[MT_ERR_N];

static unsigned int mt_err_act[MT_ERR_N];

static int mt_err_test[MT_ERR_N];

static int mt_err_n;

static unsigned int mt_bitcnt[32];        /* ÿ�� lane��bit���ۼƳ������� */

static unsigned int mt_err_min, mt_err_max;

static unsigned int mt_total;

static char mt_cpu[48];                   /* CPU Ʒ��/������ */

static int mt_threads;                    /* CPU �߼��߳�����CPUID leaf1�� */

static int mt_l1d, mt_l1i, mt_l2, mt_l3;  /* �������� KB��0=δ֪��CPUID leaf4�� */

static char mt_slot[28];                  /* ���/SPD ״̬�ı� */

static int mt_smbus_io;                   /* SMBus BAR0 I/O �˿ڣ�0=δ�ҵ� */

static unsigned int mt_bw;                 /* ˳������� MB/s */

static int mt_finished;                     /* 5 ���㷨ȫ�������� 1����ʾ�����ʾ */



static const char *mt_test_name[MT_TEST_N] = {

	"Moving inversions, 32-bit",

	"Walking ones",

	"Walking zeros",

	"Pattern sequence",

	"Random numbers",

	"Moving block, address dep",

	"Address dependency, bit flip",

};



static unsigned int mt_pattern(int t, unsigned int p)

{

	unsigned int v;

	switch (t) {

	case 0:

		v = ~p ^ 0x5A5A5A5Au;

		break;

	case 1:

		v = 1u << ((p >> 2) & 31);

		break;

	case 2:

		v = ~(1u << ((p >> 2) & 31));

		break;

	case 3: {

		static const unsigned int pat[8] = {

			0x00000000u, 0xFFFFFFFFu, 0x55555555u, 0xAAAAAAAAu,

			0x33333333u, 0xCCCCCCCCu, 0x0F0F0F0Fu, 0xF0F0F0F0u

		};

		v = pat[(p >> 2) & 7];

		break;

	}

	case 4:

		v = p * 1103515245u + 12345u;

		break;

	case 5:

		v = p;					/* ���ƶ��������ֻ�����ɨ��ѭ������������ */

		break;

	case 6:

		v = ~p;					/* ��ַ��������ַλȡ����дУ�� */

		break;

	default:

		v = 0;

	}

	return v;

}



/* ��¼һ���ڴ���󣺵�ַ/����/ʵ��/�׺� + λӾ��ͳ�� + ��ַ���� */

static void mt_record_err(unsigned int p, unsigned int exp, unsigned int act, int t)

{

	int k, x;

	unsigned int diff;



	if (mt_err_n < MT_ERR_N) {

		int dup = 0;

		for (k = 0; k < mt_err_n; k++) {

			if (mt_err_addr[k] == p) { dup = 1; break; }

		}

		if (!dup) {

			mt_err_addr[mt_err_n] = p;

			mt_err_exp[mt_err_n] = exp;

			mt_err_act[mt_err_n] = act;

			mt_err_test[mt_err_n] = t;

			mt_err_n++;

		}

	}

	diff = exp ^ act;

	for (x = 0; x < 32; x++) {

		if (diff & (1u << x)) { mt_bitcnt[x]++; }

	}

	if (mt_err_min == 0 || p < mt_err_min) { mt_err_min = p; }

	if (p > mt_err_max) { mt_err_max = p; }

}



/* ---- CPU ��������̽�⣨CPUID leaf4 ȷ���� cache ������ ---- */

static void mt_cache_probe(void)

{

	unsigned int r[4];

	int sub, type, level, line, ways, parts, sets;

	unsigned int sz;



	mt_l1d = mt_l1i = mt_l2 = mt_l3 = 0;

	for (sub = 0; sub < 4; sub++) {

		cpu_id32_sub(4, sub, r);

		type = r[0] & 0xF;

		if (type == 0) {

			break;		/* �޸��� cache leaf */

		}

		level = (r[0] >> 24) & 0xFF;

		line = r[0] & 0xFFF;

		ways = (r[1] >> 22) & 0x3FF;

		parts = (r[1] >> 12) & 0x3FF;

		sets = r[2];

		sz = (ways + 1) * (parts + 1) * (line + 1) * (unsigned int) (sets + 1);

		if (level == 1) {

			if (type == 1) { mt_l1d = sz / 1024; }

			else if (type == 2) { mt_l1i = sz / 1024; }

		} else if (level == 2) {

			mt_l2 = sz / 1024;

		} else if (level == 3) {

			mt_l3 = sz / 1024;

		}

	}

	return;

}



/* ---- CPU ��Ϣ̽�⣨CPUID�� ---- */

static void mt_cpu_probe(void)

{

	unsigned int r[4];

	char name[48];

	int i = 0;



	name[0] = 0;

	cpu_brand(name);

	if (name[0] == 0) { cpu_vendor(name); }

	while (name[i] != 0 && i < (int) sizeof(mt_cpu) - 1) {

		mt_cpu[i] = name[i];

		i++;

	}

	mt_cpu[i] = 0;



	cpu_id32(1, r);

	mt_threads = (r[1] >> 16) & 0xFF;

	if (mt_threads <= 0) { mt_threads = 1; }

	mt_cache_probe();

}



/* ---- SMBus �����ֽڣ�������Ϊ�Ǽܣ��Ĵ���ƫ�ư���׼ ICH ���֣� ---- */

static unsigned int smbus_read_byte(int io, int slave, int off)

{

	int timeout;

	unsigned int sts;



	io_out8(io + 0x00, 0x1F);					/* ��״̬��־ */

	io_out8(io + 0x04, (slave << 1) & 0xFE);	/* �ӵ�ַ��дλ�� */

	io_out8(io + 0x05, off);					/* �����ֽ� */

	io_out8(io + 0x02, 0x48);					/* ���� + ���ֽ� */

	for (timeout = 0; timeout < 200000; timeout++) {

		sts = io_in8(io + 0x00);

		if (sts & 0x02) { break; }

	}

	if (!(sts & 0x02)) { return 0xFF; }

	return io_in8(io + 0x06);

}



static void mt_smbus_probe(void)

{

	int i;

	unsigned int id, cls, bsf, bar, spd;



	mt_smbus_io = 0;

	mt_slot[0] = 0;

	for (i = 0; i < pci_count(); i++) {

		pci_get(i, &id, &cls, &bsf);

		if (((cls >> 16) & 0xFFFF) == 0x0C05) {	/* SMBus class 0x0C05 */

			bar = pci_cfg_reg(i, 0x10);				/* BAR0 */

			if ((bar & 1) != 0) { mt_smbus_io = bar & 0xFFFC; }

			break;

		}

	}

	if (mt_smbus_io == 0) {

		sprintf(mt_slot, "Slot: N/A");

		return;

	}

	spd = smbus_read_byte(mt_smbus_io, 0x50, 0x00);	/* SPD EEPROM A1 */

	if (spd == 0xFF) {

		sprintf(mt_slot, "SPD: no EEPROM");

	} else {

		sprintf(mt_slot, "SPD: A1 %02X", spd);

	}

}



/* ---- ˳����������٣����� timerctl 100Hz ���ģ�ֻ�������ڴ棩 ---- */

static void mt_bw_probe(struct MEMMAN *memman)

{

	unsigned int addr, sz, p, t0, dt, bytes = 0;

	volatile unsigned int x;

	int i;



	t0 = timerctl.count;

	for (i = 0; i < memman->frees; i++) {

		addr = memman->free[i].addr;

		sz = memman->free[i].size;

		for (p = addr; p < addr + sz; p += 4) {

			x = *(volatile unsigned int *) p;

			bytes += 4;

			if (bytes >= 1024 * 1024) { break; }

		}

		if (bytes >= 1024 * 1024) { break; }

	}

	dt = timerctl.count - t0;

	if (dt == 0) { dt = 1; }

	mt_bw = bytes / 1024 * 100 / dt;	/* KB/s */

}



/* �ֲ�ˢ�£�ֻ�ػ������������������ۣ���ȫ���屳��������������˸��

 * ���Ȱ����׶����ھ�����ĸΪ����Ӧɨ MB��������/�� Pass �ۼơ� */

static void mt_draw_progress(unsigned char *v, int w, unsigned int scanned, int pass, char *line)

{

	int bx, bw, ratio;

	unsigned int scan_mb, total_mb_one;

	total_mb_one = (mt_total + ((1u << 20) - 1)) >> 20;

	scan_mb = scanned >> 20;

	if (scan_mb > total_mb_one) { scan_mb = total_mb_one; }

	ratio = total_mb_one ? scan_mb * 100 / total_mb_one : 0;

	if (ratio > 100) { ratio = 100; }



	/* �ֲ����������ǽ��������� + �����������ڴ�״���� */

	vfill(v, w, 16, 190, w - 16, 230, 0xFF14141A);

	sprintf(line, "Pass %d/%d   %u / %u MB   %d%%", pass + 1, MT_PASS_N, scan_mb, total_mb_one, ratio);

	vtext(v, w, 16, 194, 0xFFE8E8EC, 1, line);

	bx = 16;

	bw = w - 32;

	vfill(v, w, bx, 214, bx + bw, 228, 0xFF2A2A32);

	vfill(v, w, bx, 214, bx + bw * ratio / 100, 228, 0xFF35C4C0);

}



static void mt_draw(int pass, unsigned int scanned, int t, int w, int h, unsigned char *v)

{

	int y, bx, bw, x, col, cx, by, th;

	char line[64];



	/* ��ɫ���� */

	vfill(v, w, 0, 0, w - 1, h - 1, 0xFF14141A);



	/* �������� */

	vtext(v, w, 16, 12, 0xFFE8E8EC, 2, "MyOS Memory Diagnostic");

	sprintf(line, "Pass %d/%d   Test %d/%d", pass + 1, MT_PASS_N, t + 1, MT_TEST_N);

	vtext(v, w, w - 260, 16, 0xFF9A9AA2, 1, line);



	/* ����壺System */

	vfill(v, w, 16, 52, w / 2 - 8, 176, 0xFF1E1E26);

	vtext(v, w, 28, 60, 0xFF35C4C0, 1, "System");

	sprintf(line, "Processor : %s", mt_cpu);

	line[56] = 0;

	vtext(v, w, 28, 82, 0xFFE8E8EC, 1, line);

	sprintf(line, "Memory    : %u MB free", mt_total / (1024 * 1024));

	vtext(v, w, 28, 100, 0xFFE8E8EC, 1, line);

	sprintf(line, "Test      : %s", mt_test_name[t]);

	line[56] = 0;

	vtext(v, w, 28, 118, 0xFFE8E8EC, 1, line);

	if (mt_l1d == 0 && mt_l1i == 0 && mt_l2 == 0 && mt_l3 == 0) {

		vtext(v, w, 28, 136, 0xFF9A9AA2, 1, "Cache     : N/A");

	} else {

		sprintf(line, "Cache     : L1d %dK L1i %dK L2 %dK L3 %dK",

			mt_l1d, mt_l1i, mt_l2, mt_l3);

		line[56] = 0;

		vtext(v, w, 28, 136, 0xFFE8E8EC, 1, line);

	}



	/* CPU �̻߳��ǰ mt_threads �� RUN */

	vtext(v, w, 28, 154, 0xFF9A9AA2, 1, "CPUs:");

	th = mt_threads > 8 ? 8 : mt_threads;

	for (cx = 64, x = 0; x < 8; cx += 12, x++) {

		vfill(v, w, cx, 154, cx + 9, 166, x < th ? 0xFF4CD964 : 0xFF3A3A44);

	}



	/* ����壺Errors */

	vfill(v, w, w / 2 + 8, 52, w - 16, 176, 0xFF1E1E26);

	vtext(v, w, w / 2 + 20, 60, 0xFF35C4C0, 1, "Errors");

	sprintf(line, "Data: %d", mt_err_n);

	vtext(v, w, w / 2 + 20, 82, mt_err_n ? 0xFFE5484D : 0xFF4CD964, 1, line);

	vtext(v, w, w / 2 + 20, 100, 0xFF9A9AA2, 1, "ECC : 0  Uncorr: 0");

	vtext(v, w, w / 2 + 20, 118, 0xFF9A9AA2, 1, mt_slot);

	sprintf(line, "Mem BW: %u KB/s", mt_bw);

	vtext(v, w, w / 2 + 20, 136, 0xFF9A9AA2, 1, line);



	mt_draw_progress(v, w, scanned, pass, line);



	/* ������־�� */

	y = 246;

	vtext(v, w, 16, y, 0xFF9A9AA2, 1, "Test");

	vtext(v, w, 88, y, 0xFF9A9AA2, 1, "Type");

	vtext(v, w, 160, y, 0xFF9A9AA2, 1, "Address");

	vtext(v, w, 320, y, 0xFF9A9AA2, 1, "Expected");

	vtext(v, w, 460, y, 0xFF9A9AA2, 1, "Actual");

	for (x = 0; x < mt_err_n && y + 18 < 636; x++) {

		char a[12], e[12], ac[12];

		sprintf(line, "%d", mt_err_test[x] + 1);

		y += 18;

		vtext(v, w, 16, y, 0xFFE8E8EC, 1, line);

		vtext(v, w, 88, y, 0xFFE8E8EC, 1, "Data");

		sprintf(a, "%08X", mt_err_addr[x]);

		sprintf(e, "%08X", mt_err_exp[x]);

		sprintf(ac, "%08X", mt_err_act[x]);

		vtext(v, w, 160, y, 0xFFE5484D, 1, a);

		vtext(v, w, 320, y, 0xFFE8E8EC, 1, e);

		vtext(v, w, 460, y, 0xFFE8E8EC, 1, ac);

	}



	/* ���£�����λ���λͼ��32 lanes��8 �� x 4 �У� */

	y = 640;

	vtext(v, w, w / 2 + 8, y, 0xFF9A9AA2, 1, "Failing bit lanes:");

	for (x = 0; x < 32; x++) {

		int row = x / 8, colx = x % 8;

		cx = w / 2 + 8 + colx * 14;

		by = y + 18 + row * 11;

		col = mt_bitcnt[x] ? 0xFFE5484D : 0xFF2A2A32;

		vfill(v, w, cx, by, cx + 10, by + 9, col);

	}



	/* ��ַ�ֲ�������������һ�У�������һ�У�������ɫ */

	y = 706;

	vtext(v, w, 16, y, 0xFF9A9AA2, 1, "Address distribution:");

	bx = 150;

	bw = w - 166;

	vfill(v, w, bx, 722, bx + bw, 730, 0xFF2A2A32);

	if (mt_err_n > 0 && mt_err_max > mt_err_min) {

		for (x = 0; x < mt_err_n; x++) {

			unsigned int off = (mt_err_addr[x] - mt_err_min) * bw / (mt_err_max - mt_err_min);

			vfill(v, w, bx + off, 722, bx + off + 2, 730, 0xFFE5484D);

		}

	}



	/* ���������̬��ʾ�����ʾ��������ʾ�˳���ʾ */

	if (mt_finished) {

		cx = (w - 23 * 16) / 2;

		vtext(v, w, cx, 360, 0xFF4CD964, 2, "Memory test completed.");

		vtext(v, w, 16, 752, 0xFF4CD964, 1, "Press any key to exit.");

	} else {

		vtext(v, w, 16, 752, 0xFF9A9AA2, 1, "Esc / any key to continue ...");

	}

}



static void memtest_diag(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	struct FIFO32 *fifo = (struct FIFO32 *) *((int *) 0x0fec);

	unsigned char *v = binfo->vram;

	int w = binfo->scrnx, h = binfo->scrny;

	unsigned int addr, sz, p, scanned, wv, act, a, b;

	unsigned int fb0, fb1, pe;

	int i, key, t, x, pass;

	char line[64];



	/* ֡���� VRAM ���䣺ɨ����ͳ�ƶ����뱣��������ѻ���д�� */

	fb0 = (unsigned int) v;

	fb1 = fb0 + (unsigned int) w * (unsigned int) h * 4;



	mt_total = 0;

	for (i = 0; i < memman->frees; i++) {

		unsigned int pa = memman->free[i].addr, ps = memman->free[i].size;

		unsigned int pe = pa + ps;

		if (pa < MT_PROT) { continue; }				/* ���ڴ汣���� */

		if (pe > fb0 && pa < fb1) { continue; }		/* ֡���� VRAM */

		mt_total += ps;

	}

	mt_err_n = 0;

	mt_err_min = mt_err_max = 0;

	for (x = 0; x < 32; x++) { mt_bitcnt[x] = 0; }



	/* CPU �ͺ� / SMBus ��� SPD / �ڴ����̽�⣨ֻ�������ڴ棬�����ں�ռ������ */

	mt_cpu_probe();

	mt_smbus_probe();

	mt_bw_probe(memman);



	for (pass = 0; pass < MT_PASS_N; pass++) {

		for (t = 0; t < MT_TEST_N; t++) {

			scanned = 0;

			mt_draw(pass, scanned, t, w, h, v);

			for (i = 0; i < memman->frees; i++) {

				addr = memman->free[i].addr;

				sz = memman->free[i].size;

				pe = addr + sz;

				/* �������ڴ汣������֡���� VRAM */

				if (addr < MT_PROT) { continue; }

				if (pe > fb0 && addr < fb1) { continue; }

				for (p = addr; p < addr + sz; p += 4) {

					unsigned int *q = (unsigned int *) p;

					if (t == 5) {

						/* ���ƶ������� 32 λ�ֻ�����˫��ض�У�飨����ַ/���������� */

						unsigned int *q2 = (unsigned int *) (p + 4);

						if (p + 4 < addr + sz) {

							a = *q;

							b = *q2;

							*q = b;

							*q2 = a;

							act = *q;

							if (act != b) { mt_record_err(p, b, act, t); }

							act = *q2;

							if (act != a) { mt_record_err(p + 4, a, act, t); }

						} else {

							wv = mt_pattern(t, p);

							*q = wv;

							act = *q;

							if (act != wv) { mt_record_err(p, wv, act, t); }

						}

					} else {

						wv = mt_pattern(t, p);

						*q = wv;

						act = *q;

						if (act != wv) { mt_record_err(p, wv, act, t); }

					}

					scanned += 4;

					/* �ֶξֲ�ˢ�½��ȣ�ÿ 4MB������ ESC(0x101)/�س�(0x11c) ���˳��������¼����� */

					if ((scanned & 0x3FFFFF) == 0) {

						mt_draw_progress(v, w, scanned, pass, line);

						while (fifo32_status(fifo) != 0) {

							key = fifo32_get(fifo);

							if (key == 0x101 || key == 0x11c) { goto memtest_done; }

						}

					}

				}

			}

			mt_draw(pass, scanned, t, w, h, v);

		}

	}



	/* ȫ�����꣺�����֡���ȴ������˳� */

	mt_finished = 1;

	mt_draw(MT_PASS_N - 1, mt_total, MT_TEST_N - 1, w, h, v);



memtest_done:

	/* �ȴ������˳� */

	for (;;) {

		if (fifo32_status(fifo) != 0) {

			key = fifo32_get(fifo);

			break;

		}

		io_hlt();

	}

	return;

}



/* Bochs VBE ���÷ֱ��� */

static void vbe_write(unsigned short idx, unsigned short val)

{

	io_out16(0x01ce, idx);

	io_out16(0x01cf, val);

	return;

}



int vbe_setmode(int w, int h)

{

	vbe_write(4, 0x00);			/* �ȹر� */

	vbe_write(1, w);

	vbe_write(2, h);

	vbe_write(3, 32);			/* 32bpp ��ʣ��Ĵ��� 3 = BitsPerPixel = 32�� */

	vbe_write(6, w);			/* ������� = ʵ�ʿ��ȣ���֤�о���ȷ */

	vbe_write(7, h);

	vbe_write(8, 0);			/* ��ʾ��� */

	vbe_write(9, 0);

	vbe_write(4, 0x41);			/* LFB ?? */

	/* ���� CRTC ��ʾ��ʼ��ַ����ֹ����ͼ��ģʽǰ�ı�ģʽ�������µ�ƫ�� */

	io_out8(0x3d4, 0x0c);

	io_out8(0x3d5, 0x00);

	io_out8(0x3d4, 0x0d);

	io_out8(0x3d5, 0x00);

	vbe_write(8, 0);

	vbe_write(9, 0);

	/* ����ȷ�� */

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



/* ---- ����ͼ�꣨Windows ���˫���򿪣� ---- */

#define DI_N	19		/* ����ͼ���� */

#define DI_MAX	40		/* ͼ���������ޣ����� + ����Ŀ¼�ⲿ���� */

struct DICON {

	int x, y, id;		/* id�����ö�����ţ��ⲿͼ�� id=0 */

	int kind;		/* 0=���ö�����1=�ⲿ���� */

	char name[13];		/* �ⲿ�����ļ�����8.3�� */

};

static struct DICON dicon[DI_MAX] = {

	{ 40, 16, 1, 0, "" },		/* �ҵĵ��� */

	{ 40, 104, 2, 0, "" },		/* ���̹��� */

	{ 40, 192, 3, 0, "" },		/* ������� */

	{ 40, 280, 4, 0, "" },		/* �豸������ */

	{ 40, 368, 9, 0, "" },		/* ��ͼ */

	{ 128, 16, 5, 0, "" },		/* ����ʱ�� */

	{ 128, 104, 6, 0, "" },		/* ��������� */

	{ 128, 192, 7, 0, "" },		/* ������ */

	{ 128, 280, 8, 0, "" },		/* net */

	{ 128, 368, 10, 0, "" },		/* registry */

	{ 216, 16, 11, 0, "" },		/* web browser */

	{ 216, 104, 12, 0, "" },		/* ftp */

	{ 216, 192, 13, 0, "" },		/* ssh / telnet */

	{ 216, 280, 14, 0, "" },		/* ���� */

	{ 216, 368, 15, 0, "" },		/* ����� */

	{ 304, 16, 16, 0, "" },		/* �ƻ����� */

	{ 304, 104, 17, 0, "" },		/* �û��˻� */

	{ 304, 192, 18, 0, "" },		/* ����վ */

	{ 304, 280, 19, 0, "" }		/* �ļ����� */

};

static int dicon_n = DI_N;

static int dicon_sel = -1;

/* ����ͼ���϶�״̬ */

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



/* �ⲿ�����ִ�к�׺�ж���8.3 ��д���� */

static int dicon_is_exe(char *name)

{

	char *dot = 0;

	int i;

	for (i = 0; name[i] != 0; i++) {

		if (name[i] == '.') dot = name + i;

	}

	if (dot == 0) {

		return 0;

	}

	return strcmp(dot, ".EXE") == 0 ||

		strcmp(dot, ".SYS") == 0 || strcmp(dot, ".COM") == 0;

}



/* #40 ɨ������Ŀ¼ USERFOLDER\ADMIN\DESKTOP���ѿ�ִ�г���׷��Ϊ����ͼ�� */

static void dicon_load_desktop(void)

{

	struct FAT32ENT list[128];

	unsigned int cl;

	int n, i, idx;



	if (f32_ready() == 0) {

		return;

	}

	cl = f32_resolve("USERFOLDER\\ADMIN\\DESKTOP", 0);

	if (cl < 2) {

		return;

	}

	n = f32_list_at(cl, list, 128);

	for (i = 0; i < n; i++) {

		if ((list[i].attr & 0x10) != 0) {

			continue;		/* ������Ŀ¼ */

		}

		if (!dicon_is_exe(list[i].name)) {

			continue;

		}

		if (dicon_n >= DI_MAX) {

			break;

		}

		idx = dicon_n;

		dicon[dicon_n].kind = 1;

		dicon[dicon_n].id = 0;

		strncpy(dicon[dicon_n].name, list[i].name, 12);

		dicon[dicon_n].name[12] = 0;

		dicon[dicon_n].x = 40 + (idx % 4) * 88;

		dicon[dicon_n].y = 16 + (idx / 4) * 88;

		dicon_n++;

	}

	return;

}



static void dicon_icon(unsigned char *buf, int w, int id, int x, int y)

{

	if (id == 0) {			/* �ⲿ���򣺿�ִ���ļ� */

		boxfill8(buf, w, COL8_000000, x, y + 3, x + 31, y + 28);

		boxfill8(buf, w, COL8_ffffff, x + 1, y + 4, x + 30, y + 27);

		boxfill8(buf, w, COL8_0080ff, x + 4, y + 7, x + 27, y + 24);

		boxfill8(buf, w, COL8_ffffff, x + 8, y + 11, x + 23, y + 13);

		boxfill8(buf, w, COL8_ffffff, x + 8, y + 16, x + 18, y + 18);

	} else if (id == 1) {			/* �ҵĵ��ԣ���ʾ�� */

		boxfill8(buf, w, COL8_000000, x, y, x + 31, y + 25);

		boxfill8(buf, w, COL8_c6c6c6, x + 1, y + 1, x + 30, y + 24);

		boxfill8(buf, w, COL8_000000, x + 3, y + 4, x + 28, y + 18);

		boxfill8(buf, w, COL8_0080ff, x + 4, y + 5, x + 27, y + 17);

		boxfill8(buf, w, COL8_ffffff, x + 6, y + 7, x + 13, y + 9);

		boxfill8(buf, w, COL8_ffffff, x + 6, y + 11, x + 20, y + 11);

		boxfill8(buf, w, COL8_848484, x + 12, y + 25, x + 19, y + 28);

		boxfill8(buf, w, COL8_000000, x + 8, y + 29, x + 23, y + 29);

	} else if (id == 6) {		/* �������������״ͼ */

		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 29);

		boxfill8(buf, w, COL8_ffffff, x + 1, y + 3, x + 30, y + 28);

		boxfill8(buf, w, COL8_000080, x + 1, y + 3, x + 30, y + 8);

		boxfill8(buf, w, COL8_0080ff, x + 4, y + 20, x + 8, y + 27);

		boxfill8(buf, w, COL8_0080ff, x + 11, y + 14, x + 15, y + 27);

		boxfill8(buf, w, COL8_0080ff, x + 18, y + 17, x + 22, y + 27);

		boxfill8(buf, w, COL8_0080ff, x + 25, y + 11, x + 29, y + 27);

	} else if (id == 2) {		/* ���̹�����Ӳ������ */

		boxfill8(buf, w, COL8_000000, x + 1, y + 4, x + 30, y + 28);

		boxfill8(buf, w, COL8_c6c6c6, x + 2, y + 5, x + 29, y + 27);

		boxfill8(buf, w, COL8_ffffff, x + 4, y + 7, x + 27, y + 11);

		boxfill8(buf, w, COL8_848484, x + 4, y + 12, x + 27, y + 13);

		boxfill8(buf, w, COL8_ffffff, x + 4, y + 14, x + 27, y + 18);

		boxfill8(buf, w, COL8_848484, x + 4, y + 19, x + 27, y + 20);

		boxfill8(buf, w, COL8_ffffff, x + 4, y + 21, x + 27, y + 25);

		boxfill8(buf, w, COL8_00ff00, x + 24, y + 23, x + 26, y + 25);

	} else if (id == 3) {		/* ������壺���� */

		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 28);

		boxfill8(buf, w, COL8_ffffff, x + 1, y + 3, x + 30, y + 27);

		boxfill8(buf, w, COL8_000080, x + 1, y + 3, x + 30, y + 8);

		boxfill8(buf, w, COL8_848484, x + 5, y + 12, x + 26, y + 12);

		boxfill8(buf, w, COL8_0080ff, x + 5, y + 12, x + 14, y + 12);

		boxfill8(buf, w, COL8_000000, x + 12, y + 9, x + 16, y + 15);

		boxfill8(buf, w, COL8_848484, x + 5, y + 21, x + 26, y + 21);

		boxfill8(buf, w, COL8_0080ff, x + 5, y + 21, x + 21, y + 21);

		boxfill8(buf, w, COL8_000000, x + 19, y + 18, x + 23, y + 24);

	} else if (id == 4) {		/* �豸��������оƬ */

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

	} else if (id == 5) {		/* ����ʱ�䣺ʱ�� */

		boxfill8(buf, w, COL8_000000, x + 2, y + 3, x + 29, y + 28);

		boxfill8(buf, w, COL8_ffffff, x + 3, y + 4, x + 28, y + 27);

		boxfill8(buf, w, COL8_000080, x + 15, y + 8, x + 16, y + 15);

		boxfill8(buf, w, COL8_000080, x + 15, y + 15, x + 22, y + 16);

		boxfill8(buf, w, COL8_ff0000, x + 14, y + 14, x + 17, y + 17);

	} else if (id == 8) {		/* ���磺��̨���Ի��� */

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

	} else if (id == 9) {		/* ��ͼ����ɫ�� + ���� */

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

	} else if (id == 11) {		/* ����������� */

		boxfill8(buf, w, COL8_000000, x, y + 1, x + 31, y + 29);

		boxfill8(buf, w, COL8_ffffff, x + 1, y + 2, x + 30, y + 28);

		boxfill8(buf, w, COL8_000080, x + 1, y + 2, x + 30, y + 6);

		boxfill8(buf, w, COL8_0080ff, x + 4, y + 9, x + 27, y + 26);

		boxfill8(buf, w, COL8_00ff00, x + 8, y + 12, x + 14, y + 16);

		boxfill8(buf, w, COL8_00ff00, x + 18, y + 15, x + 24, y + 22);

		boxfill8(buf, w, COL8_ffffff, x + 8, y + 20, x + 12, y + 24);

		boxfill8(buf, w, COL8_ffffff, x + 3, y + 3, x + 6, y + 5);

		boxfill8(buf, w, COL8_ff0000, x + 26, y + 3, x + 29, y + 5);

	} else if (id == 12) {		/* FTP���ļ��� + ��ͷ */

		boxfill8(buf, w, COL8_000000, x + 1, y + 7, x + 30, y + 27);

		boxfill8(buf, w, COL8_ffff00, x + 2, y + 8, x + 29, y + 26);

		boxfill8(buf, w, COL8_ffff00, x + 2, y + 4, x + 12, y + 7);

		boxfill8(buf, w, COL8_000000, x + 8, y + 14, x + 24, y + 15);

		boxfill8(buf, w, COL8_000000, x + 8, y + 19, x + 24, y + 20);

		boxfill8(buf, w, COL8_0000FF, x + 19, y + 10, x + 20, y + 24);

		boxfill8(buf, w, COL8_0000FF, x + 17, y + 21, x + 22, y + 22);

	} else if (id == 13) {		/* SSH���ն� */

		boxfill8(buf, w, COL8_000000, x, y + 2, x + 31, y + 29);

		boxfill8(buf, w, COL8_c6c6c6, x, y + 2, x + 31, y + 5);

		vtext(buf, w, x + 3, y + 11, COL8_00ff00, 1, "SSH");

		vtext(buf, w, x + 3, y + 20, COL8_00ff00, 1, ">_");

	} else if (id == 14) {		/* ���񣺳��� */

		boxfill8(buf, w, COL8_000000, x + 2, y + 2, x + 29, y + 29);

		boxfill8(buf, w, COL8_c6c6c6, x + 3, y + 3, x + 28, y + 28);

		boxfill8(buf, w, COL8_000080, x + 13, y + 3, x + 18, y + 8);

		boxfill8(buf, w, COL8_000080, x + 13, y + 23, x + 18, y + 28);

		boxfill8(buf, w, COL8_000080, x + 3, y + 13, x + 8, y + 18);

		boxfill8(buf, w, COL8_000080, x + 23, y + 13, x + 28, y + 18);

		boxfill8(buf, w, COL8_000080, x + 10, y + 10, x + 21, y + 21);

		boxfill8(buf, w, COL8_ffffff, x + 13, y + 13, x + 18, y + 18);

	} else if (id == 15) {		/* ����ԣ����� */

		boxfill8(buf, w, COL8_000000, x + 3, y + 2, x + 28, y + 29);

		boxfill8(buf, w, COL8_000080, x + 4, y + 3, x + 27, y + 20);

		boxfill8(buf, w, COL8_0080ff, x + 8, y + 21, x + 23, y + 22);

		boxfill8(buf, w, COL8_0080ff, x + 12, y + 23, x + 19, y + 25);

		boxfill8(buf, w, COL8_ffffff, x + 14, y + 8, x + 17, y + 17);

		boxfill8(buf, w, COL8_ffff00, x + 13, y + 17, x + 18, y + 19);

	} else if (id == 16) {		/* �ƻ��������� */

		boxfill8(buf, w, COL8_000000, x + 4, y + 5, x + 27, y + 28);

		boxfill8(buf, w, COL8_ffffff, x + 5, y + 6, x + 26, y + 27);

		boxfill8(buf, w, COL8_ff0000, x + 2, y + 2, x + 8, y + 5);

		boxfill8(buf, w, COL8_ff0000, x + 23, y + 2, x + 29, y + 5);

		boxfill8(buf, w, COL8_000000, x + 15, y + 11, x + 16, y + 17);

		boxfill8(buf, w, COL8_000000, x + 15, y + 16, x + 21, y + 17);

		boxfill8(buf, w, COL8_848484, x + 13, y + 29, x + 18, y + 30);

	} else if (id == 17) {		/* �û��˻��������� */

		boxfill8(buf, w, COL8_000000, x + 3, y + 3, x + 13, y + 13);

		boxfill8(buf, w, COL8_ffff00, x + 4, y + 4, x + 12, y + 12);

		boxfill8(buf, w, COL8_000080, x + 1, y + 15, x + 15, y + 28);

		boxfill8(buf, w, COL8_000000, x + 17, y + 5, x + 27, y + 15);

		boxfill8(buf, w, COL8_ffff00, x + 18, y + 6, x + 26, y + 14);

		boxfill8(buf, w, COL8_0080ff, x + 15, y + 17, x + 29, y + 28);

	} else if (id == 18) {		/* ����վ������Ͱ */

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

	} else if (id == 19) {		/* �ļ��������Ŵ� */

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

	} else {			/* �����У��ڴ��� */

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



	for (i = 0; i < dicon_n; i++) {

		char *label;

		if (i == dicon_sel) {

			boxfill8(buf, w, COL8_c6c6c6, dicon[i].x - 4, dicon[i].y - 2, dicon[i].x + 35, dicon[i].y + 51);

		}

		if (dicon[i].kind == 1) {

			dicon_icon(buf, w, 0, dicon[i].x, dicon[i].y);

			label = dicon[i].name;

		} else {

			dicon_icon(buf, w, dicon[i].id, dicon[i].x, dicon[i].y);

			label = dicon_text(dicon[i].id);

		}

		tw = cn_strwidth(label);

		putcn8_asc(buf, w, dicon[i].x + 16 - tw / 2, dicon[i].y + 34, COL8_ffffff, label);

	}

	return;

}



/* �����ֽ������ + ˮӡ������������ taskbar_draw ���� */

/* 只重铺指定矩形区域的桌面背景（默认渐变壁纸），供图标拖动/局部重绘使用，

   避免每次移动都整屏 92 万像素重算（那是掉帧的主因）。

   非默认壁纸模式下退回整屏 desktop_draw，保证行为不变。 */

static void wall_fill_rect(int x0, int y0, int x1, int y1)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *buf = sht_back_g->buf;

	int w = binfo->scrnx, h = binfo->scrny, x, y, f, base, frac, lv, c, g;

	static unsigned char bayer[16] = {

		0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5

	};



	if (g_boot_mode == 0 && g_wall == 0) {

		if (x0 < 0) x0 = 0;

		if (y0 < 0) y0 = 0;

		if (x1 > w - 1) x1 = w - 1;

		if (y1 > h - 1) y1 = h - 1;

		if (x0 > x1 || y0 > y1) return;

		for (y = y0; y <= y1; y++) {

			f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);

			base = f >> 8;

			frac = (f >> 4) & 15;

			for (x = x0; x <= x1; x++) {

				lv = base;

				if (bayer[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {

					lv++;

				}

				g = (lv >= 3) ? 1 : 0;

				c = RGB6(0, g, 5 - lv);

				((unsigned int *) buf)[y * w + x] = (unsigned int) c;

			}

		}

		return;

	}

	/* 其他壁纸：整屏重铺（保持原样） */

	desktop_draw();

	return;

}



void desktop_draw(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *buf = sht_back_g->buf;

	dwm_batch_begin();		/* ������ֽ + ������һ���Ժϳɣ����÷� refresh ʱֻ��һ�λ��棬�����м�̬��˸ */

	dwm_sync();

	int w = binfo->scrnx, h = binfo->scrny;

	int x, y, f, base, frac, lv, c, g, n;

	static unsigned char bayer[16] = {

		0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5

	};



	if (g_boot_mode == 1 || g_boot_mode == 2) {

		/* ��ȫģʽ������ɫ�ף��������� */

		boxfill8(buf, w, RGB6(0, 0, 1), 0, 0, w - 1, h - 1);

	} else if (g_wall == 4) {

		/* 4���Զ���ͼƬ��ֽ������ wall_apply ����ؽ���̨ͼ�㣬���ﲻ���ǣ� */

		if (wall_load_bmp("WALL.BMP") != 0) {

			boxfill8(buf, w, RGB6(0, 0, 3), 0, 0, w - 1, h - 1);

		}

	} else if (g_wall == 0) {

		/* 0��������ɫ���䣨Bayer ������ */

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

				((unsigned int *) buf)[y * w + x] = (unsigned int) c;

			}

		}

	} else if (g_wall == 1) {

		/* 1����������Windows ���䣩 */

		boxfill8(buf, w, RGB6(0, 0, 2), 0, 0, w - 1, h - 1);

	} else if (g_wall == 2) {

		/* 2�����̽��� */

		for (y = 0; y < h; y++) {

			f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);

			base = f >> 8;

			frac = (f >> 4) & 15;

			for (x = 0; x < w; x++) {

				lv = base;

				if (bayer[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {

					lv++;

				}

				((unsigned int *) buf)[y * w + x] = RGB6(0, lv + 1, 5 - lv);

			}

		}

	} else {

		/* 3���ڵ��ǿ� */

		boxfill8(buf, w, COL8_000000, 0, 0, w - 1, h - 1);

		n = 0;

		for (y = 2; y < h - TASKBAR_H - 2; y += 3) {

			for (x = 2; x < w - 2; x += 3) {

				n = (n * 1103515245 + 12345) & 0x7fffffff;

				if ((n & 1023) < 3) {

					((unsigned int *) buf)[y * w + x] = COL8_ffffff;

				} else if ((n & 1023) < 8) {

					((unsigned int *) buf)[y * w + x] = COL8_848484;

				}

			}

		}

	}

	putfonts8_asc(buf, w, w - 20 - cn_strwidth("Alpha 1.79"),

		h - TASKBAR_H - 24, RGB6(0, 2, 4), "Alpha 1.79");

	if (g_boot_mode != 3) {

		dicon_draw();

	}

	/* �����ػ�Ḳ�����������벹������������������������ֽ���������Ϊ����ʧ�� */

	if (g_desk_built) {

		taskbar_draw();

	}

	dwm_batch_end();

	return;

}



/* ---- ��ʼ�˵����������������½ǣ����㵯�� + hover ������ ---- */

#define SM_W	200

#define SM_HEAD	30

#define SM_IH	26



/* ��Ŀ������ */

enum {

	SM_A_CONSOLE = 1, SM_A_FILES, SM_A_TASKS, SM_A_DISKS, SM_A_PANEL,

	SM_A_DEV, SM_A_TIME, SM_A_LANG, SM_A_MODE, SM_A_NET, SM_A_PAINT,

	SM_A_SVC, SM_A_GP, SM_A_SCH, SM_A_USERS, SM_A_SWITCH, SM_A_ABOUT,

	SM_A_RUN, SM_A_MYDOCS, SM_A_MINE, SM_A_NOTE, SM_A_CALC, SM_A_LOGVIEW, SM_A_POWER

};



struct SMITEM { int act; int grp; };	/* grp=1 ĩ�飺ע��/����/�ػ� */



static struct SMITEM sm_items[] = {

	{ SM_A_CONSOLE,  0 },

	{ SM_A_FILES,    0 },

	{ SM_A_TASKS,   0 },

	{ SM_A_DISKS,   0 },

	{ SM_A_PANEL,   0 },

	{ SM_A_DEV,     0 },

	{ SM_A_TIME,    0 },

	{ SM_A_LANG,    0 },

	{ SM_A_MODE,    0 },

	{ SM_A_NET,     0 },

	{ SM_A_PAINT,   0 },

	{ SM_A_SVC,     0 },

	{ SM_A_GP,      0 },

	{ SM_A_SCH,     0 },

	{ SM_A_USERS,   0 },

	{ SM_A_SWITCH,  0 },

	{ SM_A_ABOUT,   0 },

	{ SM_A_RUN,     0 },

	{ SM_A_MYDOCS,  0 },

	{ SM_A_MINE,    0 },

	{ SM_A_NOTE,    0 },

	{ SM_A_CALC,    0 },

	{ SM_A_LOGVIEW, 0 },

	{ SM_A_POWER,   1 }

};

#define SM_N (sizeof(sm_items) / sizeof(sm_items[0]))

#define SM_H (SM_HEAD + SM_N * SM_IH + 20)



static struct SHEET *sm_sht = 0;

static int sm_vis = 0;

static int sm_hover = 0;	/* ��ǰ hover ��Ŀ��� 1..N��0=�� */



static char *sm_label(int act)

{

	switch (act) {

	case SM_A_CONSOLE: return L_TB_CONS;

	case SM_A_FILES: return L_TB_FILES;

	case SM_A_TASKS: return L_TB_TASKS;

	case SM_A_DISKS: return L_DI_DISK;

	case SM_A_PANEL: return L_DI_CP;

	case SM_A_DEV: return L_DI_DEV;

	case SM_A_TIME: return L_DI_TIME;

	case SM_A_LANG: return L_SM_LANG;

	case SM_A_MODE: return L_SM_MODE;

	case SM_A_NET: return L_SM_NET;

	case SM_A_PAINT: return L_DI_PAINT;

	case SM_A_SVC: return L_MENU_SVC;

	case SM_A_GP: return L_MENU_GP;

	case SM_A_SCH: return L_MENU_SCH;

	case SM_A_USERS: return L_MENU_USERS;

	case SM_A_SWITCH: return L_USR_SWITCH;

	case SM_A_ABOUT: return L_SM_ABOUT;

	case SM_A_RUN: return L_WIN_RUN;

	case SM_A_MYDOCS: return "\xCE\xD2\xB5\xC4\xCE\xC4\xB5\xB5";

	case SM_A_MINE: return "\xC9\xA8\xC0\xD7";

	case SM_A_NOTE: return "\xBC\xC7\xCA\xC2\xB1\xBE";

	case SM_A_CALC: return "\xBC\xC6\xCB\xE3\xC6\xF7";	/* �ҵ��ĵ� */

	case SM_A_LOGVIEW: return "\xC8\xD5\xD6\xBE\xB2\xE9\xBF\xB4\xC6\xF7";

	case SM_A_POWER: return L_SM_SHUT;



	}

	return L_DI_PAINT;

}



static void sm_draw(void)

{

	unsigned char *buf = sm_sht->buf;

	int i, y, grp0, hover_fg, line_col;



	boxfill8(buf, SM_W, 0xFFF8F8F8, 0, 0, SM_W - 1, SM_H - 1);

	boxfill8(buf, SM_W, COL8_000080, 0, 0, SM_W - 1, SM_HEAD - 1);

	boxfill8(buf, SM_W, COL8_0080ff, 8, 8, 15, 15);

	boxfill8(buf, SM_W, COL8_00ffff, 17, 8, 24, 15);

	boxfill8(buf, SM_W, COL8_00ff00, 8, 17, 15, 24);

	boxfill8(buf, SM_W, COL8_ffff00, 17, 17, 24, 24);

	putcn8_asc(buf, SM_W, 32, 7, 0xFFF8F8F8, L_SM_VER);



	/* ��һ��ϵͳ����Ŀ֮ǰ���ָ��� */

	grp0 = 0;

	for (i = 0; i < SM_N; i++) {

		if (sm_items[i].grp != 0) { grp0 = i + 1; break; }

	}

	if (grp0 > 1) {

		y = SM_HEAD + (grp0 - 1) * SM_IH;

		boxfill8(buf, SM_W, COL8_848484, 8, y + 1, SM_W - 9, y + 1);

		boxfill8(buf, SM_W, 0xFFF8F8F8, 8, y + 2, SM_W - 9, y + 2);

	}



	for (i = 1; i <= SM_N; i++) {

		int act = sm_items[i - 1].act;

		int grp = sm_items[i - 1].grp;

		y = SM_HEAD + (i - 1) * SM_IH;

		if (i == sm_hover) {

			boxfill8(buf, SM_W, COL8_000080, 8, y + 3, SM_W - 9, y + 22);

			hover_fg = COL8_ffffff;

		} else {

			boxfill8(buf, SM_W, 0xFFE0E4E8, 8, y + 5, 23, y + 20);

			boxfill8(buf, SM_W, 0xFFF8F8F8, 9, y + 6, 22, y + 19);

			hover_fg = COL8_000000;

		}

		if (act == SM_A_POWER) {

			boxfill8(buf, SM_W, COL8_ff0000, 11, y + 8, 20, y + 17);

			line_col = COL8_ff0000;

		} else {

			boxfill8(buf, SM_W, COL8_0080ff, 11, y + 8, 20, y + 17);

			line_col = hover_fg;

		}

		putcn8_asc(buf, SM_W, 32, y + 5, line_col, sm_label(act));

	}

	boxfill8(buf, SM_W, COL8_848484, 0, 0, SM_W - 1, 0);

	boxfill8(buf, SM_W, COL8_848484, 0, 0, 0, SM_H - 1);

	boxfill8(buf, SM_W, COL8_000000, SM_W - 2, 2, SM_W - 1, SM_H - 1);

	boxfill8(buf, SM_W, COL8_000000, 2, SM_H - 2, SM_W - 1, SM_H - 1);

	sheet_refresh(sm_sht, 0, 0, SM_W, SM_H);

	return;

}



/* hover ���٣�����ƶ�ʱ���ã���Ŀ�仯���ػ� */

static void sm_hover_update(int mx, int my)

{

	int h;



	if (sm_vis == 0) {

		return;

	}

	h = sm_hit(mx, my);

	if (h != sm_hover) {

		sm_hover = h;

		sm_draw();

	}

	return;

}



static void sm_open(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	unsigned char *buf;



	if (sm_sht == 0) {

		sm_sht = sheet_alloc(shtctl_g);

		buf = dwm_buf_alloc(SM_W, SM_H, -1);

		sheet_setbuf(sm_sht, buf, SM_W, SM_H, -1);

	}

	sm_hover = 0;

	sm_draw();

	sheet_slide(sm_sht, 4, binfo->scrny - TASKBAR_H - SM_H);

	sheet_updown(sm_sht, shtctl_g->top);	/* ���ָ���������ϲ� */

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

	sm_hover = 0;

	return;

}



/* 0=���ڲ˵��� -1=���ڱ����� 1..4=����ĳһ�� */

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

	int act;



	if (i < 1 || i > SM_N) {

		return;

	}

	act = sm_items[i - 1].act;

	switch (act) {

	case SM_A_CONSOLE:

		c = open_console(shtctl_g, memtotal_g);

		setname(c->task->name, "console");

		sheet_slide(c, 160, 80);

		sheet_updown(c, shtctl_g->top + 1);

		fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (c - shtctl_g->sheets0));

		break;

	case SM_A_FILES: ui_open_files(); break;

	case SM_A_TASKS: ui_open_tasks2(); break;

	case SM_A_DISKS: ui_open_disks(); break;

	case SM_A_PANEL: ui_open_panel(); break;

	case SM_A_DEV: ui_open_devices(); break;

	case SM_A_TIME: ui_open_time(); break;

	case SM_A_LANG: lang_apply(1 - lang_get()); break;

	case SM_A_MODE:

		if (memtotal_g > 0) { kernel_cycle_mode(); }

		break;

	case SM_A_NET: ui_open_net(); break;

	case SM_A_PAINT: ui_open_paint(); break;

	case SM_A_SVC: ui_open_services(); break;

	case SM_A_GP: ui_open_gpedit(); break;

	case SM_A_SCH: ui_open_sched(); break;

	case SM_A_USERS: ui_open_users(); break;

	case SM_A_SWITCH: user_switch(); break;

	case SM_A_ABOUT: ui_open_about(); break;

	case SM_A_RUN: ui_open_run(); break;

	case SM_A_MYDOCS: ui_open_mydocs(); break;

	case SM_A_MINE: ui_open_mine(); break;

	case SM_A_NOTE: ui_open_note(); break;

	case SM_A_CALC: ui_open_calc(); break;

	case SM_A_LOGVIEW: ui_open_logview(); break;

	case SM_A_POWER: sm_close(); ui_open_power(); break;



	}

	return;

}



/* ---- ����ͼ��˫�� ---- */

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



/* ---- ��¼�ɹ��󴴽����棺����̨���� + ������ + �����Լ� ---- */

static void desk_after_login(struct SHEET **pkey, struct SHEET **plast)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	struct SHEET *w;

	int autocon;



	log_put("==== MyOS 2026 session start ====");

	log_put("boot: graphical mode entered, desktop built");

	disp_boot_apply();

	/* ������λ�ã�0=�ײ� 1=���� 2=��� 3=�Ҳࣨע��� TBPOS��ȱʡ�ײ��� */

	g_tb_pos = reg_geti("TBPOS", 0);

	if (g_tb_pos < 0 || g_tb_pos > 3) {

		g_tb_pos = 0;

	}

	/* ע��� AutoConsole=1 ʱ��¼���Զ�������̨��ȱʡ 0����¼��ֻ�����棬��������̨ */

	autocon = reg_geti("AutoConsole", 0);

	w = 0;

	if (autocon != 0) {

		w = open_console(shtctl_g, memtotal_g);

		if (w == 0) {

			goto tb_done;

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

	}

tb_done:

	/* #40 ɨ������Ŀ¼���ѿ�ִ�г���׷��Ϊ����ͼ�� */

	dicon_load_desktop();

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

		if (g_tb_pos == 1) {

			nw = binfo->scrnx;

			nh = binfo->scrny - TASKBAR_H;

		} else if (g_tb_pos == 2 || g_tb_pos == 3) {

			nw = binfo->scrnx - TASKBAR_W;

			nh = binfo->scrny;

		} else {

			nw = binfo->scrnx;

			nh = binfo->scrny - TASKBAR_H;

		}

	}

	dwm_sync();		/* �Ȱ��Ŷ��еĻ����䵽���棬����������� */

	nb = dwm_buf_alloc(nw, nh, -1);

	dwm_buf_free(sht->buf, sht->bxsize * sht->bysize * 4);

	boxfill8(nb, nw, COL8_c6c6c6, 0, 0, nw - 1, nh - 1);

	sht->buf = nb;

	sheet_updown(sht, -1);		/* hide before resizing */

	sheet_setbuf(sht, nb, nw, nh, -1);

	if (sht->maxed != 0) {

		sht->maxed = 0;

		sheet_slide(sht, sht->norm_x, sht->norm_y);

	} else {

		sht->maxed = 1;

		if (g_tb_pos == 1) {

			sheet_slide(sht, 0, TASKBAR_H);

		} else if (g_tb_pos == 2) {

			sheet_slide(sht, TASKBAR_W, 0);

		} else {

			sheet_slide(sht, 0, 0);

		}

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

	if (nw < 200) {

		nw = 200;

	}

	if (nh < 100) {

		nh = 100;

	}

	ow = sht->bxsize;

	oh = sht->bysize;

	if (nw < ow) { nw = ow; }
	if (nh < oh) { nh = oh; }

	if (nw == ow && nh == oh) {

		return;

	}

	dwm_sync();

	nb = dwm_buf_alloc(nw, nh, -1);

	if (nb == 0) {

		return;

	}

	ob = sht->buf;

	boxfill8(nb, nw, COL8_c6c6c6, 0, 0, nw - 1, nh - 1);

	/* �������Ͻ�ԭ�����ݣ����³ߴ�ü��� */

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

	dwm_buf_free(ob, ow * oh * 4);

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

	items[n] = L_DI_CP;		ids[n] = 10; n++;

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



	dwm_batch_begin();		/* ����/�����������ػ��ڼ䲻ˢ�� */

	dwm_sync();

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

		ui_open_disp();

	} else if (id == 7) {

		ui_open_about();

	} else if (id == 8) {

		kernel_shutdown();

	} else if (id == 9) {

		g_wall = (g_wall + 1) & 3;

		desktop_draw();

		sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);

		taskbar_draw();

	} else if (id == 10) {

		ui_open_panel();

	}

	dwm_batch_end();

	return;

}



/* ---- shutdown ---- */

void kernel_shutdown(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	int w = binfo->scrnx, h = binfo->scrny, t0;

	g_power_lock = 1;



	io_cli();

	boxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);

	putcn8_asc(binfo->vram, w, w / 2 - 80, h / 2 - 16, COL8_ffffff, L_SHUT_MSG);

	putcn8_asc(binfo->vram, w, w / 2 - 60, h / 2 + 12, COL8_c6c6c6, L_SHUT_BYE);

	t0 = tick10_g;

	while (tick10_g - t0 < 15) {

		io_sti();

		io_hlt();

	}

	io_cli();

	io_out16(0x604, 0x3400);	/* QEMU ACPI PM1a */

	io_out16(0xb004, 0x2000);	/* old QEMU / Bochs */

	io_out16(0x8900, 0x0001);	/* Bochs debug shutdown */

	for (;;) {

		io_hlt();

	}

	return;

}



/* ---- reboot�����̿�������λ��QEMU / ���ͨ�ã� ---- */

void kernel_reboot(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	int w = binfo->scrnx, h = binfo->scrny, t0;

	g_power_lock = 1;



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

	{	/* ���ף����ع��� */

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



/* ---- ����ͣ����OOM / ��������REG.DAT �� DUMPEN=1 ʱдС�ڴ�ת�� CRASH.DMP ---- */

/* BSOD ������ �� ����������GBK ת�壬��ģȡ����Ƕ cnf_data�� */

struct bsod_map { char *code; char *zh; };

static struct bsod_map bsod_table[] = {

	{ "0x0000001A", "\xC4\xDA\xB4\xE6\xB9\xDC\xC0\xED\xB4\xED\xCE\xF3" },

	{ "0x0000000A", "\xC4\xDA\xBA\xCB\xD6\xD0\xB6\xCF\xB4\xA6\xC0\xED\xB4\xED\xCE\xF3" },

	{ "0x0000003B", "\xCF\xB5\xCD\xB3\xB7\xFE\xCE\xF1\xB4\xED\xCE\xF3" },

	{ "0x00000050", "\xB7\xD6\xD2\xB3\xC4\xDA\xB4\xE6\xB7\xC3\xCE\xCA\xB4\xED\xCE\xF3" },

	{ "0x0000007F", "\xC4\xDA\xBA\xCB\xC4\xA3\xCA\xBD\xB4\xED\xCE\xF3" },

	{ "0x0000007E", "\xCF\xB5\xCD\xB3\xCF\xDF\xB3\xCC\xB4\xED\xCE\xF3" },

	{ "0x000000D1", "\xC7\xFD\xB6\xAF\xD6\xD0\xB6\xCF\xB4\xA6\xC0\xED\xB4\xED\xCE\xF3" },

	{ "0x000000C2", "\xC4\xDA\xB4\xE6\xB5\xF7\xD3\xC3\xB4\xED\xCE\xF3" },

	{ 0, 0 }

};



static char *bsod_desc(char *stop)

{

	int i;

	for (i = 0; bsod_table[i].code != 0; i++) {

		if (strcmp(bsod_table[i].code, stop) == 0) {

			return bsod_table[i].zh;

		}

	}

	return "\xCF\xB5\xCD\xB3\xB7\xA2\xC9\xFA\xB4\xED\xCE\xF3";	/* ϵͳ�������� */

}



/* �Ŵ���Ƶ��� ASCII �ַ���scale ���������ڿ��� */

static void putfont_big(unsigned char *vram, int xsize, int x, int y, char ch, int scale, int col)

{

	extern char hankaku[4096];

	char *g = hankaku + ((unsigned char) ch) * 16;

	int i, k, dy, dx, b;

	for (i = 0; i < 16; i++) {

		b = g[i];

		for (k = 0; k < 8; k++) {

			if ((b & (0x80 >> k)) != 0) {

				for (dy = 0; dy < scale; dy++) {

					for (dx = 0; dx < scale; dx++) {

						unsigned int *p = (unsigned int *) (vram + ((y + i * scale + dy) * xsize + x + k * scale + dx) * 4);

						*p = (unsigned int) col;

					}

				}

			}

		}

	}

}



void kernel_panic(char *stop, char *msg)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *v = binfo->vram;

	int w = binfo->scrnx, h = binfo->scrny;

	int x, y;

	char code_line[48];

	char *desc, *title;

	int rw, block_w, block_h, x0, y0, x_line, x_right, face_y;

	int scale = 3;

	int face_w = 8 * scale * 2;	/* ":(" �����Ŵ��ַ� */

	(void) msg;



	io_cli();

	for (y = 0; y < h; y++) {

		unsigned int *row = (unsigned int *) v + y * w;

		for (x = 0; x < w; x++) {

			row[x] = 0xFF0000AA;	/* Windows ������ɫ */

		}

	}



	desc = bsod_desc(stop);

	title = "\xCF\xB5\xCD\xB3\xD4\xCB\xD0\xD0\xB3\xF6\xCF\xD6\xB4\xED\xCE\xF3";	/* ϵͳ���г��ִ��� */

	strcpy(code_line, "\xB4\xED\xCE\xF3\xB1\xE0\xBA\xC5\x3A\x20");		/* ������:  */

	strcat(code_line, stop);



	/* �Ҳ������ı�����ȡ��� */

	rw = cn_strwidth(title);

	if (cn_strwidth(code_line) > rw) {

		rw = cn_strwidth(code_line);

	}

	if (cn_strwidth(desc) > rw) {

		rw = cn_strwidth(desc);

	}



	/* ���в��֣����� | ���� | �ı� */

	block_w = face_w + 32 + 2 + 24 + rw;

	block_h = 72;

	x0 = (w - block_w) / 2;

	y0 = (h - block_h) / 2;

	x_line = x0 + face_w + 32;

	x_right = x_line + 2 + 24;



	/* ���Ŵ���� */

	face_y = y0 + (block_h - 16 * scale) / 2;

	putfont_big(v, w, x0, face_y, ':', scale, COL8_ffffff);

	putfont_big(v, w, x0 + 8 * scale, face_y, '(', scale, COL8_ffffff);



	/* �м����� */

	for (y = y0; y < y0 + block_h; y++) {

		unsigned int *row = (unsigned int *) v + y * w;

		row[x_line] = COL8_c6c6c6;

		row[x_line + 1] = COL8_c6c6c6;

	}



	/* �Ҳࣺ���� / ���� / �������� */

	putcn8_asc(v, w, x_right, y0, COL8_ffffff, title);

	putcn8_asc(v, w, x_right, y0 + 24, COL8_c6c6c6, code_line);

	putcn8_asc(v, w, x_right, y0 + 48, COL8_c6c6c6, desc);



	/* �ײ���ת����ʾ + ������ʾ */

	if (reg_geti("DUMPEN", 0) != 0) {

		log_dump(256);

		putcn8_asc(v, w, (w - cn_strwidth("Minidump written to CRASH.DMP")) / 2, h - 60, COL8_ffffff, "Minidump written to CRASH.DMP");

	}

	putcn8_asc(v, w, (w - cn_strwidth("Press Ctrl+Alt+Del to restart.")) / 2, h - 36, COL8_c6c6c6, "Press Ctrl+Alt+Del to restart.");



	for (;;) {

		io_sti();

		io_hlt();

	}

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

	int w, h, y0, rx0, ry0, rx1, ry1;

	int i, x, len, bx1;

	char *t;



	if (g_desk_built == 0) {

		return;			/* ��¼ǰ���������� */

	}

	/* ��������"ֱд������� + ��������"��ϻ��ƣ��ȰѶ����ſգ�

	 * ��������ģʽ�������ػ棬������; Present ��������������/��ʧ�� */

	dwm_batch_begin();

	dwm_sync();

	tb_rect(&rx0, &ry0, &rx1, &ry1);

	buf = sht_back_g->buf;

	w = binfo->scrnx;

	h = binfo->scrny;

	y0 = ry0;



	vfill(buf, w, rx0, ry0, rx1, ry1, COL8_3c3c3c);

	if (tb_is_h()) {

		vfill(buf, w, rx0, ry0, rx1, ry0 + 1, COL8_848484);

		vfill(buf, w, rx0, ry1, rx1, ry1, COL8_000000);

	} else {

		vfill(buf, w, rx0, ry0, rx0 + 1, ry1, COL8_848484);

		vfill(buf, w, rx1, ry0, rx1, ry1, COL8_000000);

	}



	tb_nbtn = 0;

	tb_time_slot = -1;



	if (tb_is_h()) {

		/* ���򣨵�/��������ʼ��ť��������ť�������У�ʱ��/�������� */

		tb_btn[0].x0 = 4;

		tb_btn[0].x1 = 72;

		tb_btn[0].y0 = ry0 + 3;

		tb_btn[0].y1 = ry1 - 4;

		tb_btn[0].id = 10;

		tb_btn[0].sht = 0;

		boxfill8(buf, w, RGB6(0, 4, 1), 4, y0 + 3, 72, ry1 - 4);

		boxfill8(buf, w, RGB6(0, 5, 2), 5, y0 + 4, 71, y0 + 4);

		boxfill8(buf, w, RGB6(0, 2, 0), 5, ry1 - 5, 71, ry1 - 5);

		boxfill8(buf, w, COL8_0080ff, 10, y0 + 8, 15, y0 + 13);

		boxfill8(buf, w, COL8_00ffff, 17, y0 + 8, 22, y0 + 13);

		boxfill8(buf, w, COL8_ffff00, 10, y0 + 15, 15, y0 + 20);

		boxfill8(buf, w, COL8_00ff00, 17, y0 + 15, 22, y0 + 20);

		putcn8_asc(buf, w, 28, y0 + 6, COL8_ffffff, L_TB_START);

		tb_nbtn = 1;



		x = 80;

		if (shtctl_g != 0) {

			for (i = 0; i < MAX_SHEETS && tb_nbtn < 30; i++) {

				struct SHEET *s = &shtctl_g->sheets0[i];

				if (s == 0) {

					continue;

				}

				if ((s->flags & 0x60) == 0) {

					continue;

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

				boxfill8(buf, w, COL8_6c6c6c, x, ry0 + 3, bx1, ry1 - 4);

				boxfill8(buf, w, COL8_a0a0a0, x, ry0 + 3, bx1, ry0 + 4);

				if (s->height < 0) {

					putcn8_asc(buf, w, x + 9, ry0 + 6, COL8_848484, t);

				} else if (s == key_win_g) {

					boxfill8(buf, w, COL8_000080, x, ry0 + 3, x + 2, ry1 - 4);

					putcn8_asc(buf, w, x + 9, ry0 + 6, COL8_ffffff, t);

				} else {

					putcn8_asc(buf, w, x + 9, ry0 + 6, COL8_c6c6c6, t);

				}

				tb_btn[tb_nbtn].x0 = x;

				tb_btn[tb_nbtn].x1 = bx1;

				tb_btn[tb_nbtn].y0 = ry0 + 3;

				tb_btn[tb_nbtn].y1 = ry1 - 4;

				tb_btn[tb_nbtn].id = 100 + (int) (s - shtctl_g->sheets0);

				tb_btn[tb_nbtn].sht = s;

				tb_nbtn++;

				x = bx1 + 4;

			}

		}



		if (g_boot_mode != 0) {

			char *tag = (g_boot_mode == 2) ? L_BM_SAFENET : L_BM_SAFE;

			x = w - 130 - cn_strwidth(tag);

			if (x > 80) {

				boxfill8(buf, w, RGB6(5, 0, 0), x, ry0 + 5, x + cn_strwidth(tag) + 7, ry1 - 6);

				putcn8_asc(buf, w, x + 4, ry0 + 6, COL8_ffffff, tag);

			}

		}

	} else {

		/* ������/�ң�����ʼ��ť�ڶ�������ť����ѵ���ʱ��/�����ڵ� */

		int sy = ry0 + 4;

		tb_btn[0].x0 = rx0 + 3;

		tb_btn[0].x1 = rx1 - 3;

		tb_btn[0].y0 = sy;

		tb_btn[0].y1 = sy + 20;

		tb_btn[0].id = 10;

		tb_btn[0].sht = 0;

		boxfill8(buf, w, RGB6(0, 4, 1), rx0 + 3, sy, rx1 - 3, sy + 20);

		boxfill8(buf, w, RGB6(0, 5, 2), rx0 + 4, sy + 1, rx1 - 4, sy + 1);

		boxfill8(buf, w, COL8_0080ff, rx0 + 6, sy + 4, rx0 + 11, sy + 9);

		boxfill8(buf, w, COL8_00ffff, rx0 + 12, sy + 4, rx0 + 17, sy + 9);

		boxfill8(buf, w, COL8_ffff00, rx0 + 6, sy + 11, rx0 + 11, sy + 16);

		boxfill8(buf, w, COL8_00ff00, rx0 + 12, sy + 11, rx0 + 17, sy + 16);

		sy += 26;

		tb_nbtn = 1;



		if (shtctl_g != 0) {

			for (i = 0; i < MAX_SHEETS && tb_nbtn < 30; i++) {

				struct SHEET *s = &shtctl_g->sheets0[i];

				if (s == 0) {

					continue;

				}

				if ((s->flags & 0x60) == 0) {

					continue;

				}

				if (sy + 18 > ry1 - 34) {

					break;

				}

				boxfill8(buf, w, COL8_6c6c6c, rx0 + 3, sy, rx1 - 3, sy + 18);

				boxfill8(buf, w, COL8_a0a0a0, rx0 + 3, sy, rx1 - 3, sy + 1);

				if (s->height < 0) {

					boxfill8(buf, w, COL8_848484, rx0 + 6, sy + 5, rx0 + 13, sy + 12);

				} else if (s == key_win_g) {

					boxfill8(buf, w, COL8_000080, rx0 + 3, sy, rx0 + 5, sy + 18);

					boxfill8(buf, w, COL8_ffffff, rx0 + 7, sy + 5, rx0 + 13, sy + 12);

				} else {

					boxfill8(buf, w, COL8_c6c6c6, rx0 + 6, sy + 5, rx0 + 13, sy + 12);

				}

				tb_btn[tb_nbtn].x0 = rx0 + 3;

				tb_btn[tb_nbtn].x1 = rx1 - 3;

				tb_btn[tb_nbtn].y0 = sy;

				tb_btn[tb_nbtn].y1 = sy + 18;

				tb_btn[tb_nbtn].id = 100 + (int) (s - shtctl_g->sheets0);

				tb_btn[tb_nbtn].sht = s;

				tb_nbtn++;

				sy += 22;

			}

		}

	}



	/* volume + clock at right */

	volbtn_draw();

	timebar_draw();

	sheet_refresh(sht_back_g, rx0, ry0, rx1 + 1, ry1 + 1);

	dwm_batch_end();

	return;

}



/* ============ ���������������� + �������飩 ============ */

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

	int w = binfo->scrnx, rx0, ry0, rx1, ry1;

	int x0, x1, y0, y1, cx;

	tb_rect(&rx0, &ry0, &rx1, &ry1);



	if (tb_is_h()) {

		x1 = w - 122;

		x0 = x1 - 24;

		y0 = ry0 + 3;

		y1 = ry1 - 4;

	} else {

		x0 = rx0 + 3;

		x1 = rx1 - 3;

		y0 = ry1 - 24;

		y1 = ry1 - 5;

	}

	cx = (x0 + x1) / 2;



	boxfill8(buf, w, COL8_6c6c6c, x0, y0, x1, y1);

	boxfill8(buf, w, COL8_a0a0a0, x0, y0, x1, y0 + 1);

	boxfill8(buf, w, COL8_ffffff, cx - 7, y0 + 7, cx - 4, y0 + 12);

	boxfill8(buf, w, COL8_ffffff, cx - 3, y0 + 5, cx - 2, y0 + 14);

	boxfill8(buf, w, COL8_ffffff, cx - 1, y0 + 3, cx, y0 + 16);

	if (sound_get_mute() != 0) {

		boxfill8(buf, w, COL8_FF0000, cx + 3, y0 + 8, cx + 7, y0 + 11);

	} else if (sound_ready() != 0) {

		boxfill8(buf, w, COL8_00ff00, cx + 3, y0 + 8, cx + 4, y0 + 11);

		boxfill8(buf, w, COL8_00ff00, cx + 5, y0 + 6, cx + 6, y0 + 13);

	} else {

		boxfill8(buf, w, COL8_848484, cx + 3, y0 + 9, cx + 7, y0 + 10);

	}

	tb_btn[tb_nbtn].x0 = x0;

	tb_btn[tb_nbtn].x1 = x1;

	tb_btn[tb_nbtn].y0 = y0;

	tb_btn[tb_nbtn].y1 = y1;

	tb_btn[tb_nbtn].id = 21;

	tb_btn[tb_nbtn].sht = 0;

	tb_nbtn++;

	return;

}

/* ���������½�ʱ�ӣ����� + ʱ:�֣�������ѡʱ���� */

void timebar_draw(void)

{

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	unsigned char *buf;

	struct DATETIME dt;

	int w, h, y0, bw = 112, x0, rx0, ry0, rx1, ry1;

	char s[24];



	if (sht_back_g == 0) {

		return;

	}

	buf = sht_back_g->buf;

	w = binfo->scrnx;

	h = binfo->scrny;

	tb_rect(&rx0, &ry0, &rx1, &ry1);

	y0 = ry0;

	time_now(&dt);



	if (tb_is_h()) {

		x0 = w - bw - 4;

		boxfill8(buf, w, COL8_6c6c6c, x0, ry0 + 3, x0 + bw - 1, ry1 - 4);

		boxfill8(buf, w, COL8_a0a0a0, x0, ry0 + 3, x0 + bw - 1, ry0 + 4);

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

	} else {

		x0 = rx0 + 3;

		bw = rx1 - rx0 - 6;

		y0 = ry1 - 18;

		boxfill8(buf, w, COL8_6c6c6c, x0, y0, rx1 - 3, ry1 - 4);

		boxfill8(buf, w, COL8_a0a0a0, x0, y0, rx1 - 3, y0 + 1);

		s[0] = '0' + dt.h / 10;

		s[1] = '0' + dt.h % 10;

		s[2] = ':';

		s[3] = '0' + dt.mi / 10;

		s[4] = '0' + dt.mi % 10;

		s[5] = 0;

		putfonts8_asc(buf, w, x0 + 3, y0 + 5, COL8_ffffff, s);

	}



	if (tb_time_slot < 0) {

		if (tb_nbtn < 32) {

			tb_time_slot = tb_nbtn;

			tb_nbtn++;

		}

	}

	if (tb_time_slot >= 0) {

		tb_btn[tb_time_slot].x0 = x0;

		tb_btn[tb_time_slot].x1 = rx1 - 3;

		tb_btn[tb_time_slot].y0 = y0;

		tb_btn[tb_time_slot].y1 = ry1 - 4;

		tb_btn[tb_time_slot].id = 20;

		tb_btn[tb_time_slot].sht = 0;

	}

	sheet_refresh(sht_back_g, x0, ry0, rx1 + 1, ry1 + 1);

	return;

}



/* �л��������ԣ��ػ�����/��������֪ͨ���д��ڻ����������� */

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



/* �ر� GUI ���ڣ������Լ����� */

static void task_cons_res_free(struct TASK *task);

void close_guiwin(struct SHEET *sht)

{

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	struct TASK *task = sht->task;

	int size = sht->bxsize * sht->bysize * 4;

	int x0 = sht->vx0 - 24, y0 = sht->vy0 - 24;		/* ����Ӱ���� */

	int x1 = sht->vx0 + sht->bxsize + 24, y1 = sht->vy0 + sht->bysize + 24;



	/* �ش�ȫ��ֻ��һ֡�����ſն��в���������ģʽ��

	   �𴰡������桢�ؽ�����������ͬһ֡����ɣ������� */

		if ((sht->flags & 0x800) == 0) {
		return;	/* not requested by this window: the slot was reused */
	}
	sht->flags &= ~0x800;
dwm_batch_begin();

	dwm_sync();

	dwm_buf_free(sht->buf, size);

	sheet_free(sht);

	if (sht_back_g != 0) {

		/* ֻ������Ӱ�����򣨺���Ӱ�����������������ػ� */

		sheet_refresh(sht_back_g, x0, y0, x1, y1);

	}

	if (task != 0) {

		timer_cancelall(&task->fifo);	/* �ؼ��������ô�����������ж�ʱ�������⻽�����˳������� */

		task_sleep(task);
		task_cons_res_free(task);
		task->flags = 0;
		task_fpu_release(task);

	}

	taskbar_draw();		/* �ؽ���������ť������������ѹرմ��ڵİ�ť */

	dwm_batch_end();

	return;

}



/* �ֱ���ѭ���л���800x600 �� 1024x768 �� 1280x1024 �� 1600x1200 ��

   1920x1080(2K ��) �� 2560x1440 �� 3840x2160(4K ��)���ĸ��в��������� */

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



/* �л��ֱ��ʣ����������봰�� */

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

	/* �ͷžɵ����滺�� */

	dwm_sync();

	dwm_buf_free(sht_back_g->buf, oldw * oldh * 4);

	/* ͼ�� ID ӳ����ǰ��ɷֱ��ʷ���ģ�������ŷŴ󣬷���Խ��д���� */

	if (shtctl_g->map != 0) {

		memman_free_4k(memman, (int) shtctl_g->map, oldw * oldh);

	}

	shtctl_g->map = (unsigned char *) memman_alloc_4k(memman, w * h);

	if (shtctl_g->map == 0) {

		return -1;

	}

	binfo->scrnx = w;

	binfo->scrny = h;

	/* �·ֱ��ʣ�dwm ǰ���廻���³ߴ磬֮�����кϳɰ������ߴ��� */

	dwm_setmode(w, h);

	sht_back_g->bxsize = w;

	sht_back_g->bysize = h;

	sht_back_g->buf = dwm_buf_alloc(w, h, -1);

	sheet_setbuf(sht_back_g, sht_back_g->buf, w, h, -1);

	shtctl_g->xsize = w;

	shtctl_g->ysize = h;

	desktop_draw();

	sheet_slide(sht_back_g, 0, 0);

	taskbar_draw();



	/* �ѷŲ��µĴ����������� */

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

	/* �����ػ����� sheet */

	boxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);

	for (i = 0; i <= shtctl_g->top; i++) {

		struct SHEET *s = shtctl_g->sheets[i];

		sheet_refresh(s, 0, 0, s->bxsize, s->bysize);

	}

	return 0;

}



/* ��������� */

static void taskbar_click(int mx, int my)

{

	struct SHEET *s;

	int i;



	{

		int bx0, by0, bx1, by1;

		tb_rect(&bx0, &by0, &bx1, &by1);

		if (mx < bx0 || mx > bx1 || my < by0 || my > by1) {

			return;

		}

	}

	for (i = 0; i < tb_nbtn; i++) {

		if (tb_btn[i].x0 <= mx && mx <= tb_btn[i].x1 &&

		    tb_btn[i].y0 <= my && my <= tb_btn[i].y1) {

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

	int tick_now = 0;	/* 1=本帧已到点，可以落实移动并提交一次合成 */

	int tick_seen = -1;	/* 上一次落实过的 timerctl.count */

	unsigned int memtotal;

	struct MOUSE_DEC mdec;

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	unsigned char *buf_back, *buf_mouse;

	struct SHEET *sht_back, *sht_mouse;

	struct TASK *task_a, *task;

	struct TIMER *tb_timer, *tk_timer;

	static char keytable0[0x80] = {

		0,   0,   '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 0x08, 0,

		'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '[', ']', 0x0a, 0, 'A', 'S',

		'D', 'F', 'G', 'H', 'J', 'K', 'L', ';', 0x27, '`', 0,   '\\', 'Z', 'X', 'C', 'V',

		'B', 'N', 'M', ',', '.', '/', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,

		0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',

		'2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,

		0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,

		0,   0,   0,   0x5c, 0,  0,   0,   0,   0,   0,   0,   0,   0,   0x5c, 0,  0

	};

	static char keytable1[0x80] = {

		0,   0,   '!', 0x22, '#', '$', '%', '&', 0x27, '(', ')', '~', '_', '+', 0x08, 0,

		'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', 0x0a, 0, 'A', 'S',

		'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', 0x22, '~', 0,   '|', 'Z', 'X', 'C', 'V',

		'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,

		0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',

		'2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,

		0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,

		0,   0,   0,   '_', 0,   0,   0,   0,   0,   0,   0,   0,   0,   '|', 0,   0

	};

	int key_alt = 0, key_shift = 0, key_leds = (binfo->leds >> 4) & 7, keycmd_wait = -1, key_e0 = 0, key_ctrl = 0;

	int j, x, y, mmx = -1, mmy = -1, mmx2 = 0, btn_down = 0, rbtn_down = 0;

	struct SHEET *drag_sht = 0;		/* ���ڱ���ק���Ƶ� GUI ���� */

	struct SHEET *rz_sht = 0;		/* ���ڱ�����Ĵ��� */

	int rz_x0 = 0, rz_y0 = 0, rz_w0 = 0, rz_h0 = 0;

	int rz_dir = 0;	/* 1=right 2=bottom 3=corner */

	int rz_vx0 = 0, rz_vy0 = 0;
	struct SHEET *sht = 0, *key_win, *sht2, *last_active = 0;

	unsigned char *nihongo;

	extern char hankaku[4096];



	init_gdtidt();

	init_pic();

	io_sti();

	serial_init();				/* ������ǰ��ʼ������֤����������ϣ�VIDEO ���̽�⣩������ */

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



	/* ============ �������� ============ */

	vbe_setmode(binfo->scrnx, binfo->scrny);	/* Bochs VBE �˿��� 32bpp��QEMU/Bochs ��Ч�� */

	video_init();				/* ̽����ʾ��˲��ϱ���VBE ���� / Bochs / VMware / QXL / virtio / Native�� */

	init_palette();

	/* ���ٲ��ŵײ�Բ������Ŀ����������Լ��ֱ�ӽ������/�����˵� */

	splash_show(10, "Initializing devices ...");

	splash_wait(40);



	*(volatile unsigned int *)0x00008090 = 0x000000b1;
	*(volatile unsigned int *)0x00008094 = 0x000000b2;
	smp_early();	/* ACPI MADT must be read before memtest overwrites it */
	memtotal = memtest(0x00400000, 0xbfffffff);
	*(volatile unsigned int *)0x00008098 = 0x000000b3;

	memman_init(memman);

	memman_free(memman, 0x00001000, 0x0009e000);	/* 0x00001000 - 0x0009efff */

	memman_free(memman, 0x00400000, memtotal - 0x00400000);

	smp_trampoline_reserve(memman);	/* pin 0x7000 page for the AP trampoline */
	smp_init(memman);	/* ACPI+LAPIC+AP bring-up before the scheduler starts */
	*(volatile unsigned int *)0x0000809c = 0x000000b4;



	splash_show(35, "Setting up GDT / IDT / paging ...");

	splash_wait(40);

	shtctl = shtctl_init(memman, binfo->vram, binfo->scrnx, binfo->scrny);
	*(volatile unsigned int *)0x000080a0 = 0x000000b5;

	asm_fpu_enable();	/* CR0/CR4: enable x87 + sse on the bsp */
	task_a = task_init(memman);
	cpustat_init();

	task_fpu_test();
	/* per task fxsave/fxrstor self test (slots 50..53) */
#if TASK_SMP_SELFTEST
	task_smp_test();	/* off by default, see 1.75 notes */
#endif
	/* per cpu queues + migration self test (slots 54..63) */

	fifo.task = task_a;

	setname(task_a->name, "kernel");

	task_a->parent = 0;

	task_a->parent_pid = -1;

	task_set_cmdline(task_a, "SystemKernel.exe");

	task_run(task_a, 1, 2);

	*(volatile unsigned int *)0x000080a4 = 0x000000b6;

	*((int *) 0x0fe4) = (int) shtctl;

	task_a->langmode = 0;



	/* ---- Ӳ�� + FAT32 �ļ�ϵͳ ---- */

	splash_show(55, "Detecting storage (ATA / AHCI) ...");

	splash_wait(45);

	f32_dbg_ata = ata_init();

	/* Alpha 1.80: the SATA machine has no IDE channel at 0x1F0, so the
	 * block device layer has to pick a disk (and a CD) before FAT32
	 * and ISO9660 are mounted */
	blk_init();

	ahci_init();

	f32_dbg_lba = binfo->disk_lba;

	f32_mount(binfo->disk_lba);

	splash_show(75, "Mounting FAT32 file system ...");

	splash_wait(35);

	if (f32_ready() == 1) {

		log_put("==== MyOS 2026 boot ====");

		log_put("kernel: FAT32 mounted, GUI starting");

	}

	/* ---- CD/DVD-ROM: ATAPI probe + ISO9660 (Joliet) mount ---- */

	splash_show(80, "Probing CD-ROM (AHCI / ATAPI) ...");

	splash_wait(20);

	atapi_init();

	iso_mount();

	iso_boot_dump();

	cn_init();

	reg_init();

	/* ---- v18��USB ������������UHCI��̽�� ---- */

	usb_init();

	/* ---- v11���û� / ���� / ���� / �ƻ����� ---- */

	user_init();

	/* #40 Ŀ¼�Ǽܣ�ϵͳ�ļ� / �û���Ŀ¼ / ��ǰ�û����棨·�������ڴˣ����ڵ����������̻�Ŀ¼�� */

	if (f32_ready() != 0) {

		f32_mkdir_path("SYSTEM");

		f32_mkdir_path("USERFOLDER");

		f32_mkdir_path("USERFOLDER\\ADMIN\\DESKTOP");

	}

	svc_init();

	gp_init();

	sched_init();

	splash_show(80, L_SPL8);

	splash_wait(30);

	g_boot_mode = boot_menu();

	/* F8����¼����������־��#21 ����� */

	if (g_boot_log) {

		char lb[48];

		sprintf(lb, "boot mode=%d no_restart=%d memtest=%d",

			g_boot_mode, g_no_restart, g_run_memtest);

		log_put(lb);

	}

	/* �˵��ڼ䶪���� PS/2 ���ݣ��˳�����ղ����¼� */

	while (fifo32_status(&fifo) > 0) {

		fifo32_get(&fifo);

	}

	if (g_run_memtest) {

		memtest_diag();

	}

	if (g_boot_mode == 1 || g_boot_mode == 3) {

		/* ��ȫģʽ / �������У�����������������Э��ջ */

		splash_show(84, "Safe mode: network skipped");

	} else {

		net_init(memman);

		g_net_ok = 1;

		splash_show(85, L_SPL6);

	}

	splash_wait(25);

	splash_show(95, L_SPL7);

	splash_wait(30);



	/* DWM���� GDI/�ϳ����彻�� c:\system\dwm.exe��ʧ�����Զ����˵��ں�����Ⱦ�� */

	dwm_start();



	/* sht_back */

	sht_back  = sheet_alloc(shtctl);

	buf_back  = dwm_buf_alloc(binfo->scrnx, binfo->scrny, -1);

	sheet_setbuf(sht_back, buf_back, binfo->scrnx, binfo->scrny, -1);

	sht_back_g = sht_back;

	shtctl_g = shtctl;

	memtotal_g = memtotal;

	desktop_draw();



	/* sht_cons �Ӻ󵽵�¼�ɹ��󴴽����� desk_after_login�� */



	/* sht_mouse */

	sht_mouse = sheet_alloc(shtctl);

	buf_mouse = dwm_buf_alloc(16, 16, 0xFFFF00FF);

	sheet_setbuf(sht_mouse, buf_mouse, 16, 16, 0xFFFF00FF);

	sht_mouse_g = sht_mouse;

	init_mouse_cursor8(buf_mouse, 0xFFFF00FF);

	mx = (binfo->scrnx - 16) / 2;

	my = (binfo->scrny - 28 - 16) / 2;



	sheet_slide(sht_back,  0,  0);

	sheet_slide(sht_mouse, mx, my);

	sheet_updown(sht_back,  0);

	sheet_updown(sht_mouse, 1);



	/* �ü���״̬�� LED ����һ�� */

	fifo32_put(&keycmd, KEYCMD_LED);

	fifo32_put(&keycmd, key_leds);



	/* �� FAT32 ������ȡ�������� nihongo.fnt */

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



	/* ������ʱ�Ӷ�ʱ�� */

	tb_timer = timer_alloc();

	timer_init(tb_timer, &fifo, 4000);

	timer_settime(tb_timer, 100);



	/* 10ms ���ģ�˫���ж�������ʱ */

	tk_timer = timer_alloc();

	timer_init(tk_timer, &fifo, 4001);

	timer_settime(tk_timer, 10);



	/* �����ػ�����DHCP + �հ��� */

	net_start(memman);



	/* ������SB16 + DMA�� */

	sound_init(memman);



	/* v11���״����л��������� �� ���ߵ�¼���棨Windows ʽ��ӭ���� */

	ui_open_logon();

	/* ��¼���ڶ�ռ���̽��㣨���򰴼��ᱻ���µĿ���̨�Ե��� */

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

	/* ֡��ʱ������ѭ����ʼ�������ã����� 0x400 �������˵����ɰ��� */

	g_frm_timer = timer_alloc();

	if (g_frm_timer != 0) {

		timer_init(g_frm_timer, &fifo, 0x400);

		timer_settime(g_frm_timer, 1);

	}

	for (;;) {

		g_loop_cnt++;

		/* DWM��ÿ�ְѶ����ƽ��� dwm.exe��û�������ʱ dwm_sync ֱ�ӷ��أ��ɱ���0����

		   �б仯�������ϳ�+��ͼ����ѭ���� 10ms ֡��ʱ��������жϹ�ͬ������

		   �϶�ʱһ�� tick �ڻ�϶�������� 1~2 ֡ */

		dwm_poll();

		/* frame boundary: apply pending pointer/window moves once per 10ms tick.

		   Doing it per mouse packet would issue 100+ presents per second. */

		if (tick_seen != timerctl.count) {

			tick_seen = timerctl.count;	/* 直接看节拍计数器，0x400 被丢也不会停帧 */

			tick_now = 1;

		}

		if (tick_now != 0) {

			tick_now = 0;

			if (new_mx >= 0) {

				sheet_slide(sht_mouse, new_mx, new_my);

				new_mx = -1;

			}

			if (new_wx != 0x7fffffff) {

				if (g_drag_win != 0 &&

					(g_drag_win->vx0 != new_wx || g_drag_win->vy0 != new_wy)) {

					sheet_slide(g_drag_win, new_wx, new_wy);

					g_mv++;

				}

				new_wx = 0x7fffffff;

			}

		}

		{

			int p0 = dwm_present_count();

			unsigned int t0 = rdtsc32();

			if (g_power_lock == 0 && (dwm_submit_count() != g_last_submit || dwm_busy() != 0)) {

				dwm_sync();

				g_last_submit = dwm_submit_count();

			}

			g_sync_cyc += rdtsc32() - t0;

			g_sync_num++;

			if (dwm_present_count() != p0) {

				g_frames++;

			}

		}

		/* debug dump removed */

		if ((g_loop_cnt & 0xfffff) == 0) {

			dbg_str("HB ");

			dbg_dec(g_loop_cnt >> 20);

			dbg_str("\r\n");

		}

		/* ��¼��� �� ��ʱ�Ŵ������棨����̨/������/ͼ����ã� */

		if (g_logon_done != 0 && g_desk_built == 0) {

			g_desk_built = 1;

			dbg_str("DB:BEGIN\r\n");

			desk_after_login(&key_win, &last_active);

			dbg_str("DB:END\r\n");

		}

		sched_poll();

		/* PS/2 ��ѯ���ף�ĳЩ�����/���岻���� aux ���ݴ��� IRQ12��

		   ����ֱ�Ӳ� 8042 ״̬�ڣ�һ�ΰѿ��������ѹ���ֽ�ȫ�������� */

		{

			int guard = 0;

			while ((io_in8(0x64) & 0x21) == 0x21 && guard++ < 32) {

				int rawm = io_in8(0x60);

				fifo32_put(&fifo, rawm + 512);

			}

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

				if (g_drag_win != 0) {

					sheet_slide(g_drag_win, new_wx, new_wy);

				}

				new_wx = 0x7fffffff;

			} else {

				/* ���У��Ȱ���֡�Ƴ�ȥ��˯��10ms ֡��ʱ���������ʱ���ѣ�

				   ���Լ��� 60~100fps ��ͼ���ֲ����ռ CPU */

				dwm_sync();

				task_sleep(task_a);

				io_sti();

			}

		} else {

			i = fifo32_get(&fifo);

			io_sti();

			if (i == 0x400) {	/* ֡��ʱ����ֻ�ǽ��ģ�����װ������ */

				g_frm_cnt++;

				tick_now = 1;

				if (g_frm_timer != 0) {

					timer_settime(g_frm_timer, 1);

				}

				continue;

			}

			if (key_win != 0 && key_win->flags == 0) {	/* ���ڱ��ر� */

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

			/* �´򿪵Ĵ����Զ���ü��̽��㣨�� Windows һ���� */

			{

				int zz;

				sht2 = 0;

				for (zz = shtctl->top - 1; zz > 0; zz--) {

					if ((shtctl->sheets[zz]->flags & 0x40) != 0 && shtctl->sheets[zz]->task != 0) {

						sht2 = shtctl->sheets[zz];

						break;

					}

				}

				if (sht2 != 0 && sht2 != last_active) {	/* ֻ���´��ڳ���ʱ��һ�� */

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

						if (i == 256 + 0x53 && key_ctrl != 0 && key_alt != 0) { ui_open_tasks2(); continue; }

					if (i == 256 + 0x5b || i == 256 + 0x5c) {	/* Win ������/�ؿ�ʼ�˵� */

						if (sm_vis != 0) { sm_close(); } else { sm_open(); }

						continue;

					}

					if (i == 256 + 0x5d) {				/* Menu ���������Ҽ� */

						desktop_menu(binfo->scrnx / 2, binfo->scrny / 2);

						continue;

					}

					if (i == 256 + 0x1c) {	/* С���̻س� �� ���س����� */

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

			if (256 <= i && i <= 511) { /* �������� */

				if (i == 256 + 0x3b) {	/* F1�����ļ����� */

					ui_open_search();

					continue;

				}

				if (i == 256 + 0x1d) {	/* �� Ctrl */

					key_ctrl = 1;

				}

				if (i == 256 + 0x9d) {

					key_ctrl = 0;

				}

				if (key_ctrl != 0 && i == 256 + 0x39) {	/* Ctrl+Space�����뷨���� */

					key_ctrl = 0;

					if (key_win != 0 && key_win->task != 0) {

						fifo32_put(&key_win->task->fifo, MSG_IME);

					}

					continue;

					if (key_ctrl != 0 && i == 256 + 0x14) {	/* Ctrl+T���¿�����̨ */

						struct SHEET *nc = open_console(shtctl, memtotal);

						if (nc != 0) {

							sheet_slide(nc, 120, 90);

							sheet_updown(nc, shtctl->top - 1);

							keywin_on(nc);

						}

						continue;

					}

				}

				if (i == 256 + 0x38) { key_alt = 1; }

				if (i == 256 + 0xb8) { key_alt = 0; }

				if (i == 256 + 0x53 && key_ctrl != 0 && key_alt != 0) {

					ui_open_tasks2();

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

				if (key_shift != 0) {



					static char *shsym = "!@#$%^&*()";



					if (s[0] == '0') { s[0] = shsym[9]; }



					else if ('1' <= s[0] && s[0] <= '9') { s[0] = shsym[s[0] - '1']; }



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

				/* GUI ���ڣ��ѷ����Ҳ�ͽ�ȥ */

				if (key_win != 0 && (key_win->flags & 0x40) != 0 && key_win->task != 0) {

					if (i == 256 + 0x48 || i == 256 + 0x50 ||

							i == 256 + 0x4b || i == 256 + 0x4d) {

						fifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));

					}

				}

				if (i == 256 + 0x0f && key_win != 0) {	/* Tab���ֵ���һ������ */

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

				if (i == 256 + 0x38) { key_alt = 1; }

				if (i == 256 + 0xb8) { key_alt = 0; }

				if (i == 256 + 0x53 && key_ctrl != 0 && key_alt != 0) { ui_open_tasks2(); continue; }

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

				if (i == 256 + 0x3c && key_shift != 0) {	/* Shift+F2 : �¿���̨ */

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

				if (i == 256 + 0x58) {	/* F12 : �ֱ����л� */

					kernel_cycle_mode();

				}

				if (i == 256 + 0xfa) {

					keycmd_wait = -1;

				}

				if (i == 256 + 0xfe) {

					wait_KBC_sendready();

					io_out8(PORT_KEYDAT, keycmd_wait);

				}

			} else if (512 <= i && i <= 767) { /* ������� */

				mouse_raw_g++;

				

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

					g_mouse_x = mx;

					g_mouse_y = my;

					g_mouse_btn = mdec.btn;

						if (mdec.wheel != 0) {

							int wzz;

							struct SHEET *ws = 0;

							for (wzz = shtctl->top; wzz > 0; wzz--) {

								struct SHEET *qs = shtctl->sheets[wzz];

								int qx = mx - qs->vx0, qy = my - qs->vy0;

								if (0 <= qx && qx < qs->bxsize && 0 <= qy && qy < qs->bysize) {

									if (qs->buf[qy * qs->bxsize + qx] != qs->col_inv) {

										ws = qs;

										break;

									}

								}

							}

							if (ws != 0 && ws->task != 0 && (ws->flags & 0x40) != 0) {

								io_cli();

								fifo32_put(&ws->task->fifo, MSG_WHEEL);

								fifo32_put(&ws->task->fifo, mdec.wheel);

								io_sti();

							}

							mdec.wheel = 0;

						}

					/* 指针也按帧落实：这里是每包最热路径，直接 slide 会变成每包一次 Present */

					new_mx = mx;

					new_my = my;

					if (tick_now != 0) {

						new_mx = -1;

						sheet_slide(sht_mouse, mx, my);

					}

					if (sm_vis != 0) {

						sm_hover_update(mx, my);

					}

					if ((mdec.btn & 0x06) != 0) {

						if (rbtn_down == 0) {

							int hit = 0;

							rbtn_down = 1;

							if (menu_visible() != 0) {

								menu_pick(mx, my);

							} else if (sm_vis != 0) {

								sm_close();

							} else if (!tb_hit(mx, my)) {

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

								/* ��ʼ�˵���ʱ����ε��ֻ���ڲ˵� */

								j = sm_hit(mx, my);

								sm_close();

								if (j > 0) {

									sm_action(j);

								}

							} else {

								for (j = shtctl->top; j > 0; j--) {

									sht = shtctl->sheets[j];

									if (sht == sht_mouse) {	/* ���ָ��㲻�������ж� */

										continue;

									}

									x = mx - sht->vx0;

									y = my - sht->vy0;

									if (0 <= x && x < sht->bxsize && 0 <= y && y < sht->bysize) {

										if (sht->buf[y * sht->bxsize + x] != sht->col_inv) {

											hit = 1;

											sheet_updown(sht, shtctl->top);

											sheet_updown(sht_mouse, shtctl->top);	/* ָ����Զ�ɼ� */

											if (sht != key_win) {

												if (key_win != 0) {

													keywin_off(key_win);

												}

												key_win = sht;

												keywin_on(key_win);

											}

											if ((sht->flags & 0x40) != 0) {
												int L = x < 6, R = x >= sht->bxsize - 6;
												int B = y >= sht->bysize - 6;
												int T = y < 5;
												if (R && B)      { rz_dir = 3; }
												else if (R)      { rz_dir = 1; }
												else if (B && L) { rz_dir = 6; }
												else if (B)      { rz_dir = 2; }
												else if (T && R) { rz_dir = 9; }
												else if (T && L) { rz_dir = 12; }
												else if (T)      { rz_dir = 8; }
												else if (L && y >= 21) { rz_dir = 4; }
												if (rz_dir != 0) {
													rz_sht = sht;
													rz_x0 = mx;
													rz_y0 = my;
													rz_w0 = sht->bxsize;
													rz_h0 = sht->bysize;
													rz_vx0 = sht->vx0;
													rz_vy0 = sht->vy0;
													break;
												}
											}
											if (3 <= x && x < sht->bxsize - 51 && 3 <= y && y < 21) {

												mmx = mx;

												mmy = my;

												mmx2 = sht->vx0;

												new_wy = sht->vy0;

												g_drag_win = sht;	/* ���±��ϵĴ��ڣ��ƶ�ʱֱ�ӻ��� */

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

														/* ֪ͨ�ⲿ���򴰿ڹرգ��������д�����˳��������ô��ڲ�ʶ����� */

														if (task != 0 && fifo32_status(&task->fifo) < 16) {

															fifo32_put(&task->fifo, 0x2003);

														}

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

											/* GUI ���ڣ��ѵ�������ͽ����� */

											if ((sht->flags & 0x40) != 0 && sht->task != 0) {

												if (!(3 <= x && x < sht->bxsize - 3 && 3 <= y && y < 21) &&

														!(5 <= y && y < 19 && sht->bxsize - 51 <= x)) {

													io_cli();

													fifo32_put(&sht->task->fifo, 0x2000);

													fifo32_put(&sht->task->fifo, x);

													fifo32_put(&sht->task->fifo, y);

													io_sti();

													drag_sht = sht;		/* ֮���϶����յ� 0x2001 */

												}

											}

											break;

										}

									}

								}

								if (hit == 0) {

									if (vol_open != 0 && vol_panel_hit(mx, my) != 0) {

										/* volume panel handled */

									} else if (tb_hit(mx, my)) {

										taskbar_click(mx, my);

									} else {

										/* ����ͼ�꣺˫���� */

										for (j = 0; j < dicon_n; j++) {

											if (dicon[j].x - 4 <= mx && mx < dicon[j].x + 36 &&

													dicon[j].y - 2 <= my && my < dicon[j].y + 54) {

												if (dicon_sel != j) {

													dicon_sel = j;

													desktop_draw();

													sheet_refresh(sht_back, 0, 0, binfo->scrnx, binfo->scrny);

												}

												/* ׼���϶�����¼���µ���ͼ�����Ͻǵ�ƫ�� */

												dicon_drag = j;

												dicon_drag_dx = mx - dicon[j].x;

												dicon_drag_dy = my - dicon[j].y;

												dicon_drag_moved = 0;

												if (is_dblclick(j, tick10_get()) != 0) {

													dicon_drag = -1;	/* ˫���򿪴��ڣ��������϶� */

													if (dicon[j].kind == 1) {

														open_console_exec(dicon[j].name);

													} else {

														desktop_action(dicon[j].id);

													}

												}

												break;

											}

										}

									}

								}

							}

						}

						if (dicon_drag >= 0) {

							/* ��ͼ���ϵ����λ�ã���������������ڣ� */

							int nx = mx - dicon_drag_dx;

							int ny = my - dicon_drag_dy;

							if (nx < 0) nx = 0;

							if (ny < 0) ny = 0;

							if (nx > binfo->scrnx - 40) nx = binfo->scrnx - 40;

							if (ny > binfo->scrny - TASKBAR_H - 54) ny = binfo->scrny - TASKBAR_H - 54;

							if (nx != dicon[dicon_drag].x || ny != dicon[dicon_drag].y) {

								int ox = dicon[dicon_drag].x, oy = dicon[dicon_drag].y;

								dicon[dicon_drag].x = nx;

								dicon[dicon_drag].y = ny;

								dicon_drag_moved = 1;

								dc_id = 0;

								/* ֻ���̾�/��ͼ����Σ����������ػ� */

								dwm_batch_begin();

								wall_fill_rect(ox - 6, oy - 6, ox + 42, oy + 56);

								wall_fill_rect(nx - 6, ny - 6, nx + 42, ny + 56);

								dicon_draw();

								sheet_refresh(sht_back, ox - 6, oy - 6, ox + 42, oy + 56);

								sheet_refresh(sht_back, nx - 6, ny - 6, nx + 42, ny + 56);

								dwm_batch_end();

							}

						} else if (mmx >= 0 && g_drag_win != 0) {

							/* ֻ��¼Ŀ��λ�ã���֡�߽�ͳһ��ʵ */

							x = mx - mmx;

							y = my - mmy;

							new_wx = (mmx2 + x + 2) & ~3;

							new_wy = new_wy + y;

							mmy = my;

						} else if (rz_sht != 0) {

							/* �����У�ʵʱ�Ĵ��ڴ�С���������ϽǶ��룩 */

							int nw = rz_w0, nh = rz_h0, nvx = rz_vx0, nvy = rz_vy0;
							int dx = mx - rz_x0, dy = my - rz_y0;
							if (rz_dir & 1) { nw = rz_w0 + dx; }
							if (rz_dir & 2) { nh = rz_h0 + dy; }
							if (rz_dir & 4) { nw = rz_w0 - dx; nvx = rz_vx0 + dx; }
							if (rz_dir & 8) { nh = rz_h0 - dy; nvy = rz_vy0 + dy; }
							if (nh < 100) { nh = 100; if (rz_dir & 8) { nvy = rz_vy0 + (rz_h0 - nh); } }
							nw = (nw + 3) & ~3;

							if (nw > binfo->scrnx - rz_sht->vx0) {

								nw = binfo->scrnx - rz_sht->vx0;

							}

							if (nh > binfo->scrny - TASKBAR_H - rz_sht->vy0) {

								nh = binfo->scrny - TASKBAR_H - rz_sht->vy0;

							}

							gui_resize(rz_sht, nw, nh);

							if (nvx != rz_vx0 || nvy != rz_vy0) { sheet_slide(rz_sht, nvx, nvy); }
						} else if (drag_sht != 0 && drag_sht->task != 0) {

							/* ��ק���ƣ������λ���ͽ��������� */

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

						rz_dir = 0;

						g_drag_win = 0;

						if (dicon_drag >= 0) {

							/* ���֣�ͼ��������λ�� */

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

			} else if (i == 4000) {			/* ������ʱ�� */

				uptime_10++;

				hb_1s++;

				if (hb_1s >= 10) {

					hb_1s = 0;

					dbg_str("T\r\n");

					usb_poll();			/* ÿ 1 ����ѯһ�� USB �˿ڣ��Ȳ�Σ� */

				}

				timebar_draw();

				timer_settime(tb_timer, 100);

				demo_poll();

			} else if (768 <= i && i <= 1023) {	/* ����̨�ر� */

				close_console(shtctl->sheets0 + (i - 768));

			} else if (1024 <= i && i <= 2023) {

				close_constask(taskctl->tasks0 + (i - 1024));

			} else if (2024 <= i && i <= 2279) {	/* ����̨���ڹر� */

				sht2 = shtctl->sheets0 + (i - 2024);

				dwm_buf_free(sht2->buf, sht2->bxsize * sht2->bysize * 4);

				sheet_free(sht2);

			} else if (5000 <= i && i <= 5255) {	/* ������̽��� */

				sht2 = shtctl->sheets0 + (i - 5000);

				if (sht2->flags != 0) {

					if (key_win != 0) {

						keywin_off(key_win);

					}

					key_win = sht2;

					sheet_updown(sht2, shtctl->top);

					taskbar_draw();

					sheet_updown(sht_mouse, shtctl->top);	/* ָ����Զ�ɼ� */

					keywin_on(key_win);

				}

			} else if (3000 <= i && i <= 3255) {	/* GUI ���ڹر� */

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

	struct TASK *father = task_now();

	int *cons_fifo = (int *) memman_alloc_4k(memman, 128 * 4);

	task->parent = father;

	task->parent_pid = father ? (int)(father - taskctl->tasks0) : -1;

	task_set_cmdline(task, "c:\\system\\cmd.exe");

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

	*((int *) (task->tss.esp + 12)) = 0;		/* �������� */

	*((int *) (task->tss.esp + 16)) = 0;		/* appmode = 0 */

	fifo32_init(&task->fifo, 128, cons_fifo, task);

	task_run(task, 2, 2);

	return task;

}



/* ����������Ŀ���̨�����ļ�������˫�� exe �ã� */

struct TASK *open_constask_cmd(struct SHEET *sht, unsigned int memtotal, char *cmd)

{

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	struct TASK *task = task_alloc();

	struct TASK *father = task_now();

	int *cons_fifo = (int *) memman_alloc_4k(memman, 128 * 4);

	task->parent = father;

	task->parent_pid = father ? (int)(father - taskctl->tasks0) : -1;

	task_set_cmdline(task, cmd);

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

	*((int *) (task->tss.esp + 16)) = 0;		/* appmode=0: keep window + prompt after the app */

	fifo32_init(&task->fifo, 128, cons_fifo, task);

	task_run(task, 2, 2);

	return task;

}



unsigned int memtotal_get(void)

{

	return memtotal_g;

}



/* �½�һ������̨���ڣ����������Զ�ִ�� cmd */

struct SHEET *open_console_exec(char *cmd)

{

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	struct SHEET *sht = sheet_alloc(shtctl_g);

	unsigned char *buf = dwm_buf_alloc(480, 240, -1);

	char *c = (char *) memman_alloc_4k(memman, 64);

	int i;

	if (sht == 0 || buf == 0 || c == 0) {

		kernel_panic("0x0000001A", "MEMORY MANAGEMENT");

	}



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

	unsigned char *buf = dwm_buf_alloc(480, 240, -1);

	if (sht == 0 || buf == 0) {

		kernel_panic("0x0000001A", "MEMORY MANAGEMENT");

	}

	sheet_setbuf(sht, buf, 480, 240, -1);

	make_window8(buf, 480, 240, L_WIN_CONS, 0);

	make_textbox8(sht, 8, 28, 464, 192, COL8_000000);

	sht->task = open_constask(sht, memtotal);

	sht->flags |= 0x20;

	title_set(sht, L_WIN_CONS);

	return sht;

}



/* free a console task's stack and fifo; idempotent so that a second
   close path cannot double-free the same block (heap corruption) */
static void task_cons_res_free(struct TASK *task)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	if (task == 0) {
		return;
	}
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
	}
	return;
}

void close_constask(struct TASK *task)

{

	task_sleep(task);
	task_cons_res_free(task);
	task->flags = 0;
	task_fpu_release(task);

	return;

}



void close_console(struct SHEET *sht)

{

	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	struct TASK *task = sht->task;

	dwm_buf_free(sht->buf, sht->bxsize * sht->bysize * 4);

	sheet_free(sht);

	close_constask(task);

	return;

}

















/* ================= v11 ����������/�Ự ================= */

static int demo_step = -1;

static int demo_tick = 0;

void demo_poll(void)		/* ��ʾ/��ݣ��������û��Զ���¼ + ���δ򿪸��´��ڣ�����ǰ�� 0�� */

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

	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;

	dwm_batch_begin();

	dwm_sync();

	desktop_draw();

	sheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);

	taskbar_draw();

	dwm_batch_end();

	return;

}



/* ע�����������Ӵ���Ͷ�ݹر���Ϣ����ǿ��ɾ�㣬�ø������Լ���β�� */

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

		if (t->flags == 0 || t->fifo.buf == 0) {	/* �ѽ��������񣬱���Ͷ�� */

			continue;

		}

		fifo32_put(&t->fifo, MSG_CLOSE);

	}

	return;

}



/* ================= v11 ���������� ================= */

int g_loop_cnt = 0;			/* ��ѭ������������CPU ռ�ù����ã� */



unsigned int mem_total_kb(void)

{

	return memtotal_g / 1024;

}


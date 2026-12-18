/* gp.c : 组策略（简化版 gpedit）
 *
 * 9 条策略，每条三种状态：未配置 / 已启用 / 已禁用。
 * 未配置等价于启用（宽松默认）。
 * 存盘：GPOLICY.DAT，行格式 idx|state
 */
#include "bootpack.h"

#define GP_N		9
#define GPDAT		"GPOLICY.DAT"

#define GP_NOTSET	0
#define GP_ON		1
#define GP_OFF		2

static int gp_state[GP_N];
static int gp_idx[GP_N] = {0, 1, 2, 3, 4, 5, 6, 7, 8};

int gp_count(void)
{
	return GP_N;
}

char *gp_name(int i)
{
	switch (i) {
	case 0: return L_GP_WALL;
	case 1: return L_GP_TASKMGR;
	case 2: return L_GP_CMDLINE;
	case 3: return L_GP_CTRLPANEL;
	case 4: return L_GP_NET;
	case 5: return L_GP_USERS;
	case 6: return L_GP_SHUTDOWN;
	case 7: return L_GP_REGS;
	}
	return "-";
}

char *gp_value(int i)
{
	if (i < 0 || i >= GP_N) {
		return "-";
	}
	if (gp_state[i] == GP_ON) {
		return L_GP_ENABLED;
	}
	if (gp_state[i] == GP_OFF) {
		return L_GP_DISABLED;
	}
	return L_GP_NOTCONF;
}

int gp_state_raw(int i)
{
	if (i < 0 || i >= GP_N) {
		return GP_NOTSET;
	}
	return gp_state[i];
}

int gp_get(int i)
{
	if (i < 0 || i >= GP_N) {
		return 1;
	}
	return gp_state[i] == GP_OFF ? 0 : 1;
}

void gp_set(int i, int v)
{
	if (i < 0 || i >= GP_N) {
		return;
	}
	gp_state[i] = v;
	return;
}

void gp_save(void)
{
	char buf[128];
	int i, n = 0;

	for (i = 0; i < GP_N; i++) {
		buf[n++] = '0' + i;
		buf[n++] = '|';
		buf[n++] = '0' + gp_state[i];
		buf[n++] = '\n';
	}
	buf[n] = 0;
	if (f32_ok() == 0) {
		return;
	}
	f32_delete(GPDAT);
	f32_create(GPDAT, buf, (unsigned int) n);
	return;
}

int gp_init(void)
{
	int i, size = 0;
	unsigned char *p;
	char *s;

	for (i = 0; i < GP_N; i++) {
		gp_state[i] = GP_NOTSET;
	}
	if (f32_ok() != 0) {
		p = f32_readname(GPDAT, &size);
	} else {
		p = 0;
	}
	if (p != 0 && size >= 4) {
		s = (char *) p;
		for (i = 0; i + 3 < size; i += 4) {
			int k = s[i] - '0';
			if (k >= 0 && k < GP_N && s[i + 1] == '|') {
				int v = s[i + 2] - '0';
				if (v >= 0 && v <= 2) {
					gp_state[k] = v;
				}
			}
		}
	}
	return GP_N;
}

/* ===================================================================
 * 组策略窗口
 * =================================================================== */
#define GPW_W	640
#define GPW_H	430
#define GPW_ROWH	26
#define GPW_TY	104

static void gpw_draw(struct SHEET *sht, int sel, char *tip)
{
	struct GDIDC dc;
	int i, y, x;

	gdi_init(&dc, sht, 0, 0, GPW_W, GPW_H);
	gdi_brush(&dc, gdi_rgb(240, 240, 240));
	gdi_fillrect(&dc, 0, 24, GPW_W - 1, GPW_H - 1);

	utxt(sht, 16, 30, gdi_rgb(40, 40, 40), gdi_rgb(240, 240, 240), L_GP_TITLE);

	/* 左树 */
	gdi_brush(&dc, gdi_rgb(250, 250, 250));
	gdi_fillrect(&dc, 12, 52, 176, GPW_H - 44);
	gdi_pen(&dc, gdi_rgb(200, 200, 200));
	gdi_rect(&dc, 12, 52, 176, GPW_H - 44);
	utxt(sht, 22, 60, gdi_rgb(32, 48, 64), gdi_rgb(250, 250, 250), L_GP_COMP);
	utxt(sht, 34, 82, gdi_rgb(32, 48, 64), gdi_rgb(250, 250, 250), L_GP_POLICY);
	utxt(sht, 22, 116, gdi_rgb(32, 48, 64), gdi_rgb(250, 250, 250), L_GP_USER);
	utxt(sht, 34, 138, gdi_rgb(120, 120, 120), gdi_rgb(250, 250, 250), L_GP_NOTCONF);
	utxt(sht, 22, GPW_H - 80, gdi_rgb(120, 120, 120), gdi_rgb(250, 250, 250), L_SYS_SESSION);

	/* 右表头 */
	x = 190;
	gdi_brush(&dc, gdi_rgb(223, 232, 242));
	gdi_fillrect(&dc, x, GPW_TY - 22, GPW_W - 14, GPW_TY - 4);
	utxt(sht, x + 8, GPW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_GP_POLICY);
	utxt(sht, x + 300, GPW_TY - 19, gdi_rgb(32, 48, 64), gdi_rgb(223, 232, 242), L_GP_STATE);

	y = GPW_TY;
	for (i = 0; i < GP_N; i++) {
		int bg = gdi_rgb(255, 255, 255);
		if (i == sel) {
			bg = gdi_rgb(208, 228, 248);
			boxfill8(sht->buf, sht->bxsize, (unsigned char) bg, x, y, GPW_W - 15, y + GPW_ROWH - 1);
		}
		utxt(sht, x + 8, y + 5, gdi_rgb(0, 0, 0), bg, gp_name(i));
		utxt(sht, x + 300, y + 5,
			gp_state[i] == GP_ON ? gdi_rgb(26, 122, 26) :
			(gp_state[i] == GP_OFF ? gdi_rgb(170, 40, 40) : gdi_rgb(120, 120, 120)),
			bg, gp_value(i));
		y += GPW_ROWH;
	}

	if (tip != 0 && tip[0] != 0) {
		utxt(sht, 190, GPW_H - 34, gdi_rgb(42, 90, 154), gdi_rgb(240, 240, 240), tip);
	}
	gdi_flush(&dc);
	sheet_refresh(sht, 0, 0, GPW_W, GPW_H);
	return;
}

static void gpw_btn(struct SHEET *sht, int x, int y, int w, char *lbl)
{
	struct GDIDC dc;
	gdi_init(&dc, sht, 0, 0, sht->bxsize, sht->bysize);
	gdi_brush(&dc, gdi_rgb(230, 230, 230));
	gdi_fillrect(&dc, x, y, x + w - 1, y + 24);
	gdi_pen(&dc, gdi_rgb(255, 255, 255));
	gdi_line(&dc, x, y, x + w - 1, y);
	gdi_pen(&dc, gdi_rgb(144, 144, 144));
	gdi_line(&dc, x, y + 24, x + w - 1, y + 24);
	gdi_flush(&dc);
	utxt(sht, x + (w - cn_strwidth(lbl)) / 2, y + 4, gdi_rgb(0, 0, 0), gdi_rgb(230, 230, 230), lbl);
	return;
}

void gp_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int sel = 0, msg, x, y, yb, i;
	(void) dummy; (void) arg;
	task->cons = 0;

	yb = GPW_TY + GP_N * GPW_ROWH + 10;
	gpw_draw(sht, sel, L_GP_HINT);
	gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
	gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
	gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
	gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
	sheet_refresh(sht, 190, yb, 540, yb + 26);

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
				if (y >= GPW_TY && y < GPW_TY + GP_N * GPW_ROWH && x >= 190) {
					i = (y - GPW_TY) / GPW_ROWH;
					if (i >= 0 && i < GP_N) {
						if (i == sel) {
							/* 再点一次同一行 → 切换 */
							gp_state[i] = gp_state[i] == GP_ON ? GP_OFF : GP_ON;
						}
						sel = i;
					}
					gpw_draw(sht, sel, L_GP_HINT);
					gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
					gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
					gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
					gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
					sheet_refresh(sht, 190, yb, 540, yb + 26);
					continue;
				}
				if (y >= yb && y <= yb + 24) {
					if (x >= 190 && x <= 270) {
						gp_state[sel] = GP_ON;
					} else if (x >= 276 && x <= 356) {
						gp_state[sel] = GP_OFF;
					} else if (x >= 362 && x <= 442) {
						gp_state[sel] = GP_NOTSET;
					} else if (x >= 448 && x <= 528) {
						gp_save();
					}
					gpw_draw(sht, sel, L_GP_HINT);
					gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
					gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
					gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
					gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
					sheet_refresh(sht, 190, yb, 540, yb + 26);
					continue;
				}
			} else if (msg == 0x1048) {
				if (sel > 0) {
					sel--;
				}
				gpw_draw(sht, sel, L_GP_HINT);
				gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
				gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
				gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
				gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
				sheet_refresh(sht, 190, yb, 540, yb + 26);
			} else if (msg == 0x1050) {
				if (sel + 1 < GP_N) {
					sel++;
				}
				gpw_draw(sht, sel, L_GP_HINT);
				gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
				gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
				gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
				gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
				sheet_refresh(sht, 190, yb, 540, yb + 26);
			} else if (msg == 256 + 13) {
				gp_state[sel] = gp_state[sel] == GP_ON ? GP_OFF : GP_ON;
				gpw_draw(sht, sel, L_GP_HINT);
				gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
				gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
				gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
				gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
				sheet_refresh(sht, 190, yb, 540, yb + 26);
			} else if (msg == MSG_LANG) {
				window_set_title(sht, L_MENU_GP);
				gpw_draw(sht, sel, L_GP_HINT);
				gpw_btn(sht, 190, yb, 80, L_GP_ENABLED);
				gpw_btn(sht, 276, yb, 80, L_GP_DISABLED);
				gpw_btn(sht, 362, yb, 80, L_GP_NOTCONF);
				gpw_btn(sht, 448, yb, 80, L_GP_APPLY);
				sheet_refresh(sht, 190, yb, 540, yb + 26);
			} else if (msg == MSG_CLOSE) {
				gp_save();
				gui_close_self(sht);
				return;
			}
		}
	}
	return;
}

void ui_open_gpedit(void)
{
	struct TASK *task;
	gui_open((int) &gp_task, L_MENU_GP, GPW_W, GPW_H, 0, 0, &task);
	return;
}

/* MyOS ???????? */

#include "bootpack.h"
#include <stdio.h>
#include <string.h>

/* ??????????????????????????? */
#define CONS_W(c) ((c)->sht != 0 ? (c)->sht->bxsize : 256)
#define CONS_H(c) ((c)->sht != 0 ? (c)->sht->bysize : 165)

/* prompt: "c:\system>" — 10 glyphs, input starts right after the '>' */
#define PROMPT_STR	"c:\\system>"
#define PROMPT_LEN	10
#define CMD_X0		(8 + PROMPT_LEN * 8)
#define CMD_IDX(cons)	(((cons)->cur_x - CMD_X0) / 8)

/* ---------- history ring + scrollbar (uilib widget) ---------- */
static int cons_rows(struct CONSOLE *cons)
{
	int bottom, rows;
	if (cons->sht == 0) {
		return 12;
	}
	bottom = cons->sht->bysize - 18;
	if (bottom < 44) {
		bottom = 44;
	}
	rows = (bottom - 28) / 16;
	return rows > 0 ? rows : 1;
}

static void cons_h_reset(struct CONSOLE *cons)
{
	if (cons->curline != 0) {
		cons->curline[0] = 0;
	}
}

static void cons_h_put(struct CONSOLE *cons, int c)
{
	int n;
	if (cons->curline == 0) {
		return;
	}
	n = strlen(cons->curline);
	if (n < cons->hlin - 2) {
		cons->curline[n] = (char) c;
		cons->curline[n + 1] = 0;
	}
}

static void cons_h_commit(struct CONSOLE *cons)
{
	int idx;
	if (cons->ring == 0) {
		cons_h_reset(cons);
		return;
	}
	if (cons->hcnt == cons->hcap) {
		cons->hstart++;
		cons->hcnt--;
	}
	idx = cons->hstart + cons->hcnt;
	strncpy(&cons->ring[idx * cons->hlin], cons->curline, cons->hlin - 1);
	cons->ring[idx * cons->hlin + cons->hlin - 1] = 0;
	cons->hcnt++;
	cons_h_reset(cons);
	if (cons->follow != 0) {
		int tail, maxp;
		tail = cons->hstart + cons->hcnt - 1;
		maxp = cons->hstart + cons->hcnt - cons_rows(cons);
		if (maxp > tail) {
			maxp = tail;
		}
		if (maxp < cons->hstart) {
			maxp = cons->hstart;
		}
		cons->hpos = maxp;
	}
}

static void cons_repaint(struct CONSOLE *cons)
{
	struct SHEET *sh = cons->sht;
	int rows, bottom, k, vi, tail, maxpos, y;
	char line[64];

	if (sh == 0) {
		return;
	}
	bottom = sh->bysize - 18;
	if (bottom < 44) {
		bottom = 44;
	}
	rows = (bottom - 28) / 16;
	boxfill8(sh->buf, sh->bxsize, COL8_000000, 8, 28, sh->bxsize - 12, bottom);
	if (cons->hcnt > 0 && cons->ring != 0) {
		tail = cons->hstart + cons->hcnt - 1;
		maxpos = cons->hstart + cons->hcnt - rows;
		if (maxpos < cons->hstart) {
			maxpos = cons->hstart;
		}
		if (cons->hpos > maxpos) {
			cons->hpos = maxpos;
		}
		if (cons->hpos < cons->hstart) {
			cons->hpos = cons->hstart;
		}
		vi = cons->hpos;
		{
			int sx = cons->cur_x, sy = cons->cur_y;	/* keep live cursor */
			for (k = 0; k < rows; k++) {
				y = 28 + k * 16;
				if (vi > tail) {
					break;
				}
				strncpy(line, &cons->ring[vi * cons->hlin], cons->hlin - 1);
				line[cons->hlin - 1] = 0;
				cons->cur_x = 8;
				cons->cur_y = y;
				cons_putstr0(cons, line);
				vi++;
			}
			cons->cur_x = sx;
			cons->cur_y = sy;
		}
	}
	scrl_set(cons->sb, cons->hcnt, rows, cons->hpos - cons->hstart);
	scrl_draw(sh, cons->sb);
	sheet_refresh(sh, 0, 28, sh->bxsize, bottom + 1);
}

static void cons_scroll_line(struct CONSOLE *cons, int dir)
{
	int maxrel;
	if (cons->sht == 0 || cons->hcnt <= 0) {
		return;
	}
	maxrel = cons->hcnt - cons_rows(cons);
	if (maxrel < 0) {
		maxrel = 0;
	}
	if (dir < 0) {
		cons->follow = 0;
		cons->hpos--;
		if (cons->hpos < cons->hstart) {
			cons->hpos = cons->hstart;
		}
		cons_repaint(cons);
	} else {
		if (cons->follow != 0) {
			return;
		}
		cons->hpos++;
		if (cons->hpos >= cons->hstart + maxrel) {
			cons->hpos = cons->hstart + maxrel;
			cons->follow = 1;
			return;	/* back on live tail; leave the on-screen prompt as-is */
		}
		cons_repaint(cons);
	}
}

/* ---------- prompt + editable input line ---------- */
static void cons_draw_prompt(struct CONSOLE *cons)
{
	if (cons->sht == 0) {
		return;
	}
	putfonts8_asc_sht(cons->sht, 8, cons->cur_y, COL8_FFFF00, COL8_000000,
			PROMPT_STR, PROMPT_LEN);
	cons->cur_x = CMD_X0;
}

/* erase the editable input area on the current row, then redraw prompt + cmdline */
static void cons_redraw_input(struct CONSOLE *cons, char *cmdline)
{
	unsigned char *p;
	int x;
	char t[3];
	if (cons->sht == 0) {
		return;
	}
	boxfill8(cons->sht->buf, cons->sht->bxsize, COL8_000000,
		CMD_X0, cons->cur_y, cons->sht->bxsize - 12, cons->cur_y + 15);
	cons_draw_prompt(cons);
	p = (unsigned char *) cmdline;
	x = CMD_X0;
	while (*p != 0) {
		if (x >= CONS_W(cons) - 16) {
			break;
		}
		if (cn_is_lead(p[0]) && p[1] != 0) {
			t[0] = p[0];
			t[1] = p[1];
			t[2] = 0;
			putcn8_asc_sht(cons->sht, x, cons->cur_y, COL8_FFFFFF, COL8_000000, t, 2);
			x += 16;
			p += 2;
		} else {
			t[0] = p[0];
			t[1] = 0;
			putfonts8_asc_sht(cons->sht, x, cons->cur_y, COL8_FFFFFF, COL8_000000, t, 1);
			x += 8;
			p++;
		}
	}
	cons->cur_x = ui_edit_cursor_x(&cons->edit, CMD_X0);
	sheet_refresh(cons->sht, 8, cons->cur_y, cons->sht->bxsize, cons->cur_y + 16);
}

/* if the view is parked on history, snap back to the live tail before editing */
static void cons_back_to_tail(struct CONSOLE *cons)
{
	if (cons->follow == 0 && cons->hcnt > 0) {
		cons->follow = 1;
		cons->hpos = cons->hstart + cons->hcnt - 1;
		cons_repaint(cons);
	}
}

/* ---------- command history ---------- */
static void cons_hist_commit(struct CONSOLE *cons, char *cmdline)
{
	int idx;
	if (cons->hist == 0) {
		cons->hist_pos = -1;
		return;
	}
	if (cmdline[0] == 0) {
		cons->hist_pos = -1;
		return;
	}
	if (cons->histn == cons->histcap) {
		memmove(cons->hist, cons->hist + cons->hlin,
			(cons->histn - 1) * cons->hlin);
		cons->histn--;
	}
	idx = cons->histn;
	strncpy(&cons->hist[idx * cons->hlin], cmdline, cons->hlin - 1);
	cons->hist[idx * cons->hlin + cons->hlin - 1] = 0;
	cons->histn++;
	cons->hist_pos = -1;
}

static void cons_hist_browse(struct CONSOLE *cons, char *cmdline, int dir)
{
	int idx;
	if (cons->hist == 0 || cons->histn == 0) {
		return;
	}
	if (dir < 0) {	/* up: walk to older commands */
		if (cons->hist_pos == -1) {
			strncpy(cons->draft, cmdline, 63);
			cons->draft[63] = 0;
			cons->hist_pos = cons->histn - 1;
		} else if (cons->hist_pos > 0) {
			cons->hist_pos--;
		}
	} else {	/* down: walk to newer commands */
		if (cons->hist_pos == -1) {
			return;
		}
		if (cons->hist_pos < cons->histn - 1) {
			cons->hist_pos++;
		} else {
			cons->hist_pos = -1;
			strncpy(cmdline, cons->draft, 63);
			cmdline[63] = 0;
			cons->edit.len = strlen(cmdline);
			cons->edit.cur = cons->edit.len;
			cons_redraw_input(cons, cmdline);
			return;
		}
	}
	idx = cons->hist_pos;
	strncpy(cmdline, &cons->hist[idx * cons->hlin], 63);
	cmdline[63] = 0;
	cons->edit.len = strlen(cmdline);
	cons->edit.cur = cons->edit.len;
	cons_redraw_input(cons, cmdline);
}

/* ???????????????? */
static void cmd_debug(struct CONSOLE *cons, char *arg);

void cons_banner(struct CONSOLE *cons)
{
	struct TASK *task = task_now();
	char s[120];
	char *ver = reg_get("SYS.VER");
	char *build = reg_get("SYS.BUILD");

	if (cons->sht == 0) {
		return;
	}
	/* #44???????????????/???????? banner ? */
	sprintf(s, "Source System [%s build %s]",
		ver != 0 ? ver : "8.0", build != 0 ? build : "2026-12-18");
	cons_putstr0(cons, s);
	cons_newline(cons);
	(void) task;
	return;
}

/* ---------- ????ctfmon?---------- */

#define IME_COMP_MAX	14

static char ime_comp[IME_COMP_MAX + 1];
static int ime_comp_len = 0;
static unsigned short ime_cl[6];
static int ime_cln = 0;
static int ime_bar_on = 0;

static void ime_bar_show(struct CONSOLE *cons)
{
	char t[96];
	int n, i, y;

	if (cons == 0 || cons->sht == 0) {
		return;
	}
	y = cons->sht->bysize - 26;
	if (y < 60) {
		return;
	}
	n = 0;
	t[n++] = '[';
	for (i = 0; i < ime_comp_len && n < 18; i++) {
		t[n++] = ime_comp[i];
	}
	t[n++] = ']';
	t[n++] = ' ';
	for (i = 0; i < ime_cln && i < 6 && n < 84; i++) {
		t[n++] = '0' + i + 1;
		t[n++] = '.';
		t[n++] = (char) (ime_cl[i] >> 8);
		t[n++] = (char) (ime_cl[i] & 0xff);
		t[n++] = ' ';
	}
	t[n] = 0;
	boxfill8(cons->sht->buf, cons->sht->bxsize, COL8_000000, 0, y - 2, cons->sht->bxsize - 1, y + 17);
	putcn8_asc(cons->sht->buf, cons->sht->bxsize, 8, y, COL8_FFFF00, t);
	sheet_refresh(cons->sht, 0, y - 2, cons->sht->bxsize, y + 18);
	ime_bar_on = 1;
	return;
}

static void ime_bar_hide(struct CONSOLE *cons)
{
	int y;

	ime_bar_on = 0;
	ime_comp_len = 0;
	ime_comp[0] = 0;
	ime_cln = 0;
	if (cons == 0 || cons->sht == 0) {
		return;
	}
	y = cons->sht->bysize - 26;
	if (y < 60) {
		return;
	}
	boxfill8(cons->sht->buf, cons->sht->bxsize, COL8_000000, 0, y - 2, cons->sht->bxsize - 1, y + 17);
	sheet_refresh(cons->sht, 0, y - 2, cons->sht->bxsize, y + 18);
	return;
}

/* ??? GBK ???????????? 2 ???? = 16px? */
static void ime_commit(struct CONSOLE *cons, char *cmdline, unsigned short gb)
{
	if (gb != 0 && cons != 0 && cons->sht != 0) {
		ui_edit_insert_at(&cons->edit, (char) (gb >> 8));
		ui_edit_insert_at(&cons->edit, (char) (gb & 0xff));
		cons_redraw_input(cons, cmdline);
	}
	ime_bar_hide(cons);
	return;
}

/* ?? 1 ????????????? */
static int ime_key(struct CONSOLE *cons, char *cmdline, int i)
{
	int c;

	if (i == MSG_IME) {
		ime_toggle();
		if (ime_on != 0) {
			ime_comp_len = 0;
			ime_comp[0] = 0;
			ime_cln = 0;
			ime_bar_show(cons);
		} else {
			ime_bar_hide(cons);
		}
		return 1;
	}
	if (ime_on == 0) {
		return 0;
	}
	c = i - 256;
	if ('a' <= c && c <= 'z') {
		if (ime_comp_len < IME_COMP_MAX) {
			ime_comp[ime_comp_len] = (char) c;
			ime_comp_len++;
			ime_comp[ime_comp_len] = 0;
			ime_cln = ime_cands(ime_comp, ime_cl, 6);
		}
		ime_bar_show(cons);
		return 1;
	}
	if (c == 8) {			/* ???????????? */
		if (ime_comp_len > 0) {
			ime_comp_len--;
			ime_comp[ime_comp_len] = 0;
			ime_cln = ime_cands(ime_comp, ime_cl, 6);
			ime_bar_show(cons);
			return 1;
		}
		return 0;
	}
	if (c == 13) {			/* ??????????????? */
		if (ime_comp_len > 0) {
			ime_bar_hide(cons);
		}
		return 0;
	}
	if (c == ' ' && ime_comp_len > 0) {
		ime_commit(cons, cmdline, (ime_cln > 0) ? ime_cl[0] : 0);
		return 1;
	}
	if ('1' <= c && c <= '6' && ime_comp_len > 0 && ime_cln > 0) {
		c = c - '1';
		if (c < ime_cln) {
			ime_commit(cons, cmdline, ime_cl[c]);
		} else {
			ime_bar_hide(cons);
		}
		return 1;
	}
	return 0;
}

void console_task(struct SHEET *sheet, int memtotal, char *bootcmd, int appmode)
{
	task_fpu_restore_now();	/* first entry: clears TS, loads own x87 state */
	struct TASK *task = task_now();
	int i;
	struct CONSOLE cons;
	struct FILEHANDLE fhandle[8];
	char cmdline[64];
	unsigned char *nihongo = (unsigned char *) *((int *) 0x0fe8);

	cons.sht = sheet;
	cons.cur_x =  8;
	cons.cur_y = 28;
	cons.cur_c = -1;
	{
		struct MEMMAN *hm = (struct MEMMAN *) MEMMAN_ADDR;
		cons.ring = (char *) memman_alloc_4k(hm, 256 * 64);
		cons.curline = (char *) memman_alloc_4k(hm, 64);
		cons.hist = (char *) memman_alloc_4k(hm, 64 * 64);
		cons.sb = (struct SCROLLBAR *) memman_alloc_4k(hm, sizeof(struct SCROLLBAR));
		cons.hcap = 256;
		cons.hlin = 64;
		cons.hcnt = 0;
		cons.hstart = 0;
		cons.hpos = 0;
		cons.follow = 1;
		cons.histcap = 64;
		cons.histn = 0;
		cons.hist_pos = -1;
		cons.draft[0] = 0;
		cons.curline[0] = 0;
		if (cons.sht != 0) {
			scrl_init(cons.sb, cons.sht->bxsize - 10, 28, 8,
					cons.sht->bysize - 46);
			scrl_set(cons.sb, 0, cons_rows(&cons), 0);
			scrl_draw(cons.sht, cons.sb);
			sheet_refresh(cons.sht, cons.sht->bxsize - 12, 28,
					cons.sht->bxsize, cons.sht->bysize - 18);
		}
	}
	task->cons = &cons;
	task->cmdline = cmdline;
	ui_edit_init(&cons.edit, cmdline, 63);


	if (cons.sht != 0) {
		cons.timer = timer_alloc();
		timer_init(cons.timer, &task->fifo, 1);
		timer_settime(cons.timer, 50);
	}
	for (i = 0; i < 8; i++) {
		fhandle[i].buf = 0;
	}
	task->fhandle = fhandle;
	task->fat = 0;
	if (nihongo[4096] != 0xff) {
		task->langmode = 1;
	} else {
		task->langmode = 0;
	}
	task->langbyte1 = 0;

	/* ?????appmode ???????????????? banner? */
	if (appmode == 0) {
		cons_banner(&cons);
		cons_draw_prompt(&cons);
		cons_h_reset(&cons);
	}

	if (bootcmd != 0) {
		struct MEMMAN *bm = (struct MEMMAN *) MEMMAN_ADDR;
		int n;
		for (n = 0; n < 60 && bootcmd[n] != 0; n++) {
			cmdline[n] = bootcmd[n];
		}
		cmdline[n] = 0;
		cons_putstr0(&cons, L_RUN);
		cons_putstr0(&cons, cmdline);
		cons_newline(&cons);
		cons_runcmd(cmdline, &cons, task->fat, memtotal);
		memman_free_4k(bm, (int) bootcmd, 64);
	}

	/* appmode????????????????? */
	if (appmode != 0) {
		fifo32_put((struct FIFO32 *) *((int *) 0x0fec), 3000 + (int) (cons.sht - ((struct SHTCTL *) *((int *) 0x0fe4))->sheets0));
		for (;;) {
			task_sleep(task_now());
		}
	}
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			i = fifo32_get(&task->fifo);
			io_sti();
			if (i <= 1 && cons.sht != 0) { /* ???? */
				if (i != 0) {
					timer_init(cons.timer, &task->fifo, 0);
					if (cons.cur_c >= 0) {
						cons.cur_c = COL8_FFFFFF;
					}
				} else {
					timer_init(cons.timer, &task->fifo, 1);
					if (cons.cur_c >= 0) {
						cons.cur_c = COL8_000000;
					}
				}
				timer_settime(cons.timer, 50);
			}
			if (i == 2) {	/* ?? ON */
				cons.cur_c = COL8_FFFFFF;
			}
			if (i == 3) {	/* ?? OFF */
				if (cons.sht != 0) {
					boxfill8(cons.sht->buf, cons.sht->bxsize, COL8_000000,
						cons.cur_x, cons.cur_y + 14, cons.cur_x + 7, cons.cur_y + 15);
				}
				cons.cur_c = -1;
			}
			if (i == 4) {	/* ???? */
				cmd_exit(&cons, 0);
			}
			if (i == 0x3000) {	/* ???????????????????? */
				if (cons.sht != 0) {
					boxfill8(cons.sht->buf, cons.sht->bxsize, COL8_000000,
						0, 21, cons.sht->bxsize - 1, cons.sht->bysize - 1);
					sheet_refresh(cons.sht, 0, 21, cons.sht->bxsize, cons.sht->bysize);
					cons.cur_x = 8;
					cons.cur_y = 28;
					cons_banner(&cons);
					cons_draw_prompt(&cons);
					cons_h_reset(&cons);
				}
			}
			if (i == MSG_IME) {	/* Ctrl+Space???????ctfmon? */
				ime_key(&cons, cmdline, i);
			}
			if (i == MSG_WHEEL) {	/* mouse wheel */
				int d = fifo32_get(&task->fifo);
				cons_scroll_line(&cons, d < 0 ? -1 : 1);
			}
			if (i == 0x1048) {	/* arrow up: previous command */
				cons_hist_browse(&cons, cmdline, -1);
			}
			if (i == 0x1050) {	/* arrow down: next command */
				cons_hist_browse(&cons, cmdline, 1);
			}
			if (256 <= i && i <= 511) { /* ???? */
				if (ime_key(&cons, cmdline, i) != 0) {
					/* IME consumed */
				} else if (i == 10 + 256) {
					/* Enter: commit history, run the command */
					cons_back_to_tail(&cons);
					cons_hist_commit(&cons, cmdline);
					cons_newline(&cons);
					cons_runcmd(cmdline, &cons, 0, memtotal);
					if (cons.sht == 0) {
						cmd_exit(&cons, 0);
					}
					ui_edit_init(&cons.edit, cmdline, 63);
					cons_draw_prompt(&cons);
					cons_h_reset(&cons);
				} else if (ui_edit_key(&cons.edit, i)) {
					/* printable / backspace: repaint the input line */
					cons_back_to_tail(&cons);
					cons_redraw_input(&cons, cmdline);
				}
			}
			/* ???? */
			if (cons.sht != 0) {
				if (cons.cur_c >= 0) {
					/* underline caret: 1px line at the bottom of the cell */
					boxfill8(cons.sht->buf, cons.sht->bxsize, cons.cur_c,
						cons.cur_x, cons.cur_y + 14, cons.cur_x + 7, cons.cur_y + 15);
				}
				sheet_refresh(cons.sht, cons.cur_x, cons.cur_y, cons.cur_x + 8, cons.cur_y + 16);
			}
		}
	}
}

void cons_putchar(struct CONSOLE *cons, int chr, char move)
{
	char s[2];
	s[0] = chr;
	s[1] = 0;
	if (s[0] == 0x09) {	/* Tab */
		for (;;) {
			if (cons->sht != 0) {
				putfonts8_asc_sht(cons->sht, cons->cur_x, cons->cur_y, COL8_FFFFFF, COL8_000000, " ", 1);
			}
			cons->cur_x += 8;
			if (cons->cur_x == 8 + (CONS_W(cons) - 16)) {
				cons_newline(cons);
			}
			if (((cons->cur_x - 8) & 0x1f) == 0) {
				break;
			}
		}
	} else if (s[0] == 0x0a) {	/* ?? */
		cons_newline(cons);
	} else if (s[0] == 0x0d) {	/* ?? */
		/* ????? */
	} else {	/* ???? */
		cons_h_put(cons, chr);
		if (cons->sht != 0) {
			putfonts8_asc_sht(cons->sht, cons->cur_x, cons->cur_y, COL8_FFFFFF, COL8_000000, s, 1);
		}
		if (move != 0) {
			cons->cur_x += 8;
			if (cons->cur_x == 8 + (CONS_W(cons) - 16)) {
				cons_newline(cons);
			}
		}
	}
	return;
}

void cons_newline(struct CONSOLE *cons)
{
	int x, y, w, h, bottom;
	struct SHEET *sheet = cons->sht;
	struct TASK *task = task_now();
	cons_h_commit(cons);
	if (sheet == 0) {
		cons->cur_x = 8;
		cons->cur_y = 8;
		return;
	}
	w = CONS_W(cons) - 16;
	bottom = sheet->bysize - 18;
	if (bottom < 44) {
		bottom = 44;
	}
	h = (bottom - 28) & ~15;
	if (cons->cur_y < 28) {
		cons->cur_y = 28;
	}
	if (cons->cur_y > 28 + h) {
		cons->cur_y = 28 + h;
	}
	if (cons->cur_y < 28 + h) {
		cons->cur_y += 16;
	} else {
		dwm_sync();
		for (y = 28; y < 28 + h; y++) {
			for (x = 8; x < 8 + w; x++) {
				((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = ((unsigned int *) sheet->buf)[x + (y + 16) * sheet->bxsize];
			}
		}
		for (y = 28 + h; y < 28 + h + 16; y++) {
			for (x = 8; x < 8 + w; x++) {
				((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = COL8_000000;
			}
		}
		sheet_refresh(sheet, 8, 28, 8 + w, 28 + h + 16);
	}
	cons->cur_x = 8;
	if (task->langmode == 1 && task->langbyte1 != 0) {
		cons->cur_x = 16;
	}
	return;
}

void cons_putcn(struct CONSOLE *cons, int b1, int b2)
{
	char t[3];
	if (cons->cur_x > 8 + (CONS_W(cons) - 32)) {
		cons_newline(cons);
	}
	t[0] = b1;
	t[1] = b2;
	t[2] = 0;
	cons_h_put(cons, b1);
	cons_h_put(cons, b2);
	if (cons->sht != 0) {
		putcn8_asc_sht(cons->sht, cons->cur_x, cons->cur_y, COL8_FFFFFF, COL8_000000, t, 2);
	}
	cons->cur_x += 16;
	if (cons->cur_x > 8 + (CONS_W(cons) - 24)) {
		cons_newline(cons);
	}
	return;
}

/* Draw a run of ASCII in ONE shot: one background fill + one refresh for the
   whole run instead of fill/refresh per character. Long command output (dir,
   help) used to cost 60 refreshes per line. */
void cons_putrun(struct CONSOLE *cons, unsigned char *p, int n)
{
	char t[81];
	int i, room, k;

	while (n > 0) {
		if (cons->sht == 0) {
			cons->cur_x += n * 8;
			n = 0;
			break;
		}
		if (cons->cur_y + 16 > cons->sht->bysize - 2) {
			cons_newline(cons);
		}
		room = (8 + (CONS_W(cons) - 16) - cons->cur_x) / 8;
		if (room <= 0) {
			cons_newline(cons);
			continue;
		}
		i = (n < room) ? n : room;
		if (i > 80) {
			i = 80;
		}
		for (k = 0; k < i; k++) {
			t[k] = p[k];
		}
		t[i] = 0;
		putfonts8_asc_sht(cons->sht, cons->cur_x, cons->cur_y, COL8_FFFFFF, COL8_000000, t, i);
		cons->cur_x += i * 8;
		p += i;
		n -= i;
		if (cons->cur_x >= 8 + (CONS_W(cons) - 16)) {
			cons_newline(cons);
		}
	}
	if (cons->sht == 0 && cons->cur_x >= 8 + (CONS_W(cons) - 16)) {
		cons_newline(cons);
	}
	return;
}

void cons_putstr0(struct CONSOLE *cons, char *s)
{
	unsigned char *p = (unsigned char *) s;

	while (*p != 0) {
		if (*p >= 0x81 && p[1] != 0) {
			cons_putcn(cons, p[0], p[1]);
			p += 2;
		} else {
			cons_putchar(cons, *p, 1);
			p++;
		}
	}
	return;
}

void cons_putnum(struct CONSOLE *cons, int v)
{
	char t[12];
	int n = 0;

	if (v < 0) {
		cons_putchar(cons, '-', 1);
		v = -v;
	}
	if (v == 0) {
		cons_putchar(cons, '0', 1);
		return;
	}
	while (v > 0 && n < 11) {
		t[n] = '0' + (v % 10);
		v = v / 10;
		n++;
	}
	while (n > 0) {
		n--;
		cons_putchar(cons, t[n], 1);
	}
	return;
}

void cons_putstr1(struct CONSOLE *cons, char *s, int l)
{
	int i;
	for (i = 0; i < l; i++) {
		cons_putchar(cons, s[i], 1);
	}
	return;
}

/* ---------------- ???? ---------------- */
static unsigned char *http_buf = 0;

static void cmd_net(struct CONSOLE *cons)
{
	char s[160], a[20], b[20], c[20], d[20];

	if (net_ready == 0) {
		cons_putstr0(cons, "NIC : not found\n");
		cons_putstr0(cons, "tip : qemu-system-i386 ... -netdev user,id=n0 -device rtl8139,netdev=n0\n\n");
		return;
	}
	net_ip_str(a, net_ip);
	net_ip_str(b, net_mask);
	net_ip_str(c, net_gw);
	net_ip_str(d, net_dns);
	sprintf(s, "NIC : RTL8139  %x:%x:%x:%x:%x:%x\n", net_mac[0], net_mac[1], net_mac[2],
		net_mac[3], net_mac[4], net_mac[5]);
	cons_putstr0(cons, s);
	sprintf(s, "IP  : %s", a);
	cons_putstr0(cons, s);
	if (net_dhcp_ok != 0) {
		cons_putstr0(cons, "  (DHCP)");
	}
	cons_putstr0(cons, "\n");
	sprintf(s, "MASK: %s\nGW  : %s\nDNS : %s\n", b, c, d);
	cons_putstr0(cons, s);
	sprintf(s, "TX  : %d pkt / %d bytes\nRX  : %d pkt / %d bytes\n\n",
		net_tx_pk, net_tx_by, net_rx_pk, net_rx_by);
	cons_putstr0(cons, s);
	return;
}

static void cmd_dhcp(struct CONSOLE *cons)
{
	char s[40];
	cons_putstr0(cons, "DHCP ...\n");
	if (net_dhcp() != 0) {
		net_ip_str(s, net_ip);
		cons_putstr0(cons, "ip  ");
		cons_putstr0(cons, s);
		cons_putstr0(cons, "\n\n");
	} else {
		cons_putstr0(cons, "timeout (using defaults)\n\n");
	}
	return;
}

static void cmd_ping(struct CONSOLE *cons, char *arg)
{
	unsigned int ip, ms;
	char s[80];
	int i, ok = 0;

	if (net_ready == 0) {
		cons_putstr0(cons, "no NIC\n\n");
		return;
	}
	ip = net_parse_ip(arg);
	if (ip == 0) {
		ip = net_gw;
	}
	net_ip_str(s, ip);
	cons_putstr0(cons, "PING ");
	cons_putstr0(cons, s);
	cons_putstr0(cons, "\n");
	for (i = 0; i < 4; i++) {
		if (net_ping(ip, 150, &ms) != 0) {
			sprintf(s, "  reply %d ms\n", ms);
			ok++;
		} else {
			sprintf(s, "  timeout\n");
		}
		cons_putstr0(cons, s);
	}
	sprintf(s, "  %d/4 ok\n\n", ok);
	cons_putstr0(cons, s);
	return;
}

static void cmd_dns(struct CONSOLE *cons, char *name)
{
	unsigned int ip;
	char s[100], t[20];

	if (net_ready == 0) {
		cons_putstr0(cons, "no NIC\n\n");
		return;
	}
	cons_putstr0(cons, "DNS ");
	cons_putstr0(cons, name);
	cons_putstr0(cons, " ...\n");
	if (net_resolve(name, &ip) != 0) {
		net_ip_str(t, ip);
		sprintf(s, "  -> %s\n\n", t);
	} else {
		sprintf(s, "  failed\n\n");
	}
	cons_putstr0(cons, s);
	return;
}

/* ? HTML ?????????????? */
static void http_text(struct CONSOLE *cons, unsigned char *p, int len)
{
	int i = 0, col = 0, tag = 0, limit = 1200;
	char s[3];
	char lastc = 0;

	while (i < len && limit > 0) {
		char ch = p[i++];
		if (ch == '<') {
			tag = 1;
			continue;
		}
		if (ch == '>') {
			tag = 0;
			continue;
		}
		if (tag != 0) {
			continue;
		}
		if (ch == '&') {						/* ???????? */
			if (i + 3 < len && p[i] == 'l' && p[i + 1] == 't' && p[i + 2] == ';') {
				ch = '<';
				i += 3;
			} else if (i + 3 < len && p[i] == 'g' && p[i + 1] == 't' && p[i + 2] == ';') {
				ch = '>';
				i += 3;
			} else if (i + 4 < len && p[i] == 'a' && p[i + 1] == 'm' && p[i + 2] == 'p' && p[i + 3] == ';') {
				ch = '&';
				i += 4;
			} else if (i + 5 < len && p[i] == 'n' && p[i + 1] == 'b' && p[i + 2] == 's' && p[i + 3] == 'p' && p[i + 4] == ';') {
				ch = ' ';
				i += 5;
			} else {
				continue;
			}
		}
		if (ch == '\r') {
			continue;
		}
		if (ch == '\n' || ch == '\t') {
			ch = ' ';
		}
		if (ch == ' ' && (lastc == ' ' || lastc == 0)) {
			continue;
		}
		if (ch < ' ' || ch > '~') {				/* ? ASCII ??? */
			continue;
		}
		s[0] = ch;
		s[1] = 0;
		cons_putstr0(cons, s);
		lastc = ch;
		col++;
		limit--;
		if (col >= 55) {
			cons_newline(cons);
			col = 0;
			lastc = 0;
		}
	}
	cons_newline(cons);
	return;
}

static void cmd_http(struct CONSOLE *cons, char *arg)
{
	char host[64], path[96], save[12], s[100];
	char *p;
	int i, n, got, plen, port;
	unsigned int ip;

	if (http_buf == 0) {
		/* 16KB scratch now comes from the heap, not from the kernel image */
		http_buf = (unsigned char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, 16384);
		if (http_buf == 0) {
			cons_putstr0(cons, "out of memory\n\n");
			return;
		}
	}
	if (net_ready == 0) {
		cons_putstr0(cons, "no NIC\n\n");
		return;
	}
	/* ????host path [save] */
	p = arg;
	for (i = 0; i < 63 && *p != 0 && *p != ' '; i++) {
		host[i] = *p++;
	}
	host[i] = 0;
	while (*p == ' ') {
		p++;
	}
	for (i = 0; i < 95 && *p != 0 && *p != ' '; i++) {
		path[i] = *p++;
	}
	path[i] = 0;
	while (*p == ' ') {
		p++;
	}
	for (i = 0; i < 11 && *p != 0 && *p != ' '; i++) {
		save[i] = *p++;
	}
	save[i] = 0;
	if (host[0] == 0) {
		cons_putstr0(cons, "usage: http HOST PATH [SAVE.TXT]\n\n");
		return;
	}
	if (path[0] != '/') {
		path[0] = '/';
		path[1] = 0;
	}
	/* host ???????1.2.3.4:8080 */
	port = 0;
	for (i = 0; host[i] != 0; i++) {
		if (host[i] == ':') {
			port = 0;
			{
				int k;
				for (k = i + 1; host[k] >= '0' && host[k] <= '9'; k++) {
					port = port * 10 + (host[k] - '0');
				}
			}
			host[i] = 0;
			break;
		}
	}
	cons_putstr0(cons, "GET http://");
	cons_putstr0(cons, host);
	cons_putstr0(cons, path);
	cons_putstr0(cons, "\n");
	ip = net_parse_ip(host);
	if (ip == 0) {
		if (net_resolve(host, &ip) == 0) {
			cons_putstr0(cons, "dns failed\n\n");
			return;
		}
	}
	got = net_http(host, path, ip, port, http_buf, 16384, &plen);
	if (got == 0) {
		cons_putstr0(cons, "http failed\n\n");
		return;
	}
	sprintf(s, "got %d bytes\n", plen);
	cons_putstr0(cons, s);
	if (save[0] != 0 && f32_ready() != 0) {
		for (i = 0; save[i] != 0; i++) {		/* ?????? 8.3 */
			if (save[i] >= 'a' && save[i] <= 'z') {
				save[i] -= 32;
			}
		}
		n = f32_create(save, (char *) http_buf, plen);
		cons_putstr0(cons, n != 0 ? "saved: " : "save failed: ");
		cons_putstr0(cons, save);
		cons_putstr0(cons, "\n");
	}
	http_text(cons, http_buf, plen);
	cons_putstr0(cons, "\n");
	return;
}

void cmd_play(struct CONSOLE *cons, char *cmdline);
void cmd_smb(struct CONSOLE *cons, char *cmdline);
void cmd_smbput(struct CONSOLE *cons, char *cmdline);
void cmd_smbputf(struct CONSOLE *cons, char *cmdline);
void cmd_ftpget(struct CONSOLE *cons, char *cmdline);
void cmd_vol(struct CONSOLE *cons, char *cmdline);
void cmd_whoami(struct CONSOLE *cons);
void cmd_svc(struct CONSOLE *cons, char *line);
void cmd_gp(struct CONSOLE *cons, char *line);
void cmd_sch(struct CONSOLE *cons, char *line);

void cons_runcmd(char *cmdline, struct CONSOLE *cons, int *fat, int memtotal)
{
	if (strcmp(cmdline, "files") == 0 || strcmp(cmdline, "fm") == 0) {
		ui_open_files();
		cons_newline(cons);
	} else if (strcmp(cmdline, "bin") == 0 || strcmp(cmdline, "recycle") == 0) {
		ui_open_recycle();
		cons_newline(cons);
	} else if (strcmp(cmdline, "drvlist") == 0 || strcmp(cmdline, "drivers") == 0) {
		int di, dn = drvreg_count(), dst;
		char dh[16];
		cons_putstr0(cons, "Driver registry:");
		cons_newline(cons);
		for (di = 0; di < dn; di++) {
			cons_putstr0(cons, "  ");
			cons_putstr0(cons, drvreg_name(di, &dst));
			cons_putstr0(cons, "  [");
			cons_putstr0(cons, drvreg_kind_name(drvreg_kind(di)));
			cons_putstr0(cons, dst ? "]  [bound]" : "]  [-     ]");
			cons_newline(cons);
		}
} else if (strcmp(cmdline, "pci") == 0 || strcmp(cmdline, "lspci") == 0) {
		int pi, pn = pci_count();
		unsigned int pid, pcl, pbsf;
		char ph[16];
		cons_putstr0(cons, "PCI devices:");
		cons_newline(cons);
		for (pi = 0; pi < pn; pi++) {
			pci_get(pi, &pid, &pcl, &pbsf);
			pci_hex(ph, pid & 0xffff, 4);
			cons_putstr0(cons, ph);
			cons_putstr0(cons, ":");
			pci_hex(ph, (pid >> 16) & 0xffff, 4);
			cons_putstr0(cons, ph);
			cons_putstr0(cons, "  ");
			cons_putstr0(cons, pci_classname(pcl));
			cons_newline(cons);
		}
} else if (strcmp(cmdline, "drives") == 0 || strcmp(cmdline, "vol") == 0) {
		int dn = part_count();
		int di;
		char dl[4];
		char ds[64];
		struct PART *dp;
		cons_putstr0(cons, "Drives:");
		cons_newline(cons);
		for (di = 0; di < dn; di++) {
			dp = part_get(di);
			drv_letter(di, dl);
			ds[0] = 0;
			uicat(ds, dl);
			uicat(ds, "  ");
			uicat(ds, part_typename(di));
			uicat(ds, "  ");
			{
				unsigned int mb = dp->sectors / 2048;
				char nb[12];
				int k = 0;
				if (mb == 0) { nb[k++] = '0'; }
				while (mb > 0 && k < 11) { nb[k++] = (char) ('0' + mb % 10); mb = mb / 10; }
				nb[k] = 0;
				{
					int a = 0, b = k - 1, t;
					while (a < b) { t = nb[a]; nb[a] = nb[b]; nb[b] = (char) t; a++; b--; }
				}
				uicat(ds, nb);
				uicat(ds, " MB");
			}
			cons_putstr0(cons, ds);
			cons_newline(cons);
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "cdrom") == 0 || strcmp(cmdline, "cdinfo") == 0) {
		char cm[41], cv[33], cb[128], cn[16], cl[4];
		drv_cd_letter(cl);
		if (blk_cd_ready() == 0) {
			cons_putstr0(cons, "No optical drive detected.");
			cons_newline(cons);
		} else {
			blk_cd_check();
			iso_sync();
			blk_cd_model(cm);
			iso_volume_id(cv);
			cb[0] = 0;
			uicat(cb, "CD-ROM: ");
			uicat(cb, cm);
			cons_putstr0(cons, cb);
			cons_newline(cons);
			cb[0] = 0;
			uicat(cb, "  drive: ");
			uicat(cb, cl);
			uicat(cb, "   media: ");
			uicat(cb, (blk_cd_media() != 0) ? "disc in drive" : "empty - please insert a disc");
			cons_putstr0(cons, cb);
			cons_newline(cons);
			cb[0] = 0;
			uicat(cb, "  volume: ");
			uicat(cb, (cv[0] != 0) ? cv : "(no iso9660)");
			cons_putstr0(cons, cb);
			cons_newline(cons);
			cb[0] = 0;
			uicat(cb, "  sectors: ");
			uicat(cb, iso_fmt_num(cn, blk_cd_blocks()));
			uicat(cb, " x 2048 = ");
			uicat(cb, iso_fmt_num(cn, blk_cd_blocks() / 512));
			uicat(cb, " KB");
			cons_putstr0(cons, cb);
			cons_newline(cons);
			cb[0] = 0;
			uicat(cb, "  fs: ");
			uicat(cb, (iso_ready() != 0) ? "ISO9660 read-only, mounted" : "not mounted");
			uicat(cb, "   joliet: ");
			uicat(cb, (iso_joliet() != 0) ? "yes" : "no");
			cons_putstr0(cons, cb);
			cons_newline(cons);
			cb[0] = 0;
			uicat(cb, "  generation: ");
			uicat(cb, iso_fmt_num(cn, blk_cd_gen()));
			uicat(cb, "   (bumped on every insert / swap / eject)");
			cons_putstr0(cons, cb);
			cons_newline(cons);
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "cdeject") == 0 || strcmp(cmdline, "eject") == 0) {
		if (blk_cd_eject() == 0) {
			cons_putstr0(cons, "Tray opened. The volume is unmounted.");
		} else {
			cons_putstr0(cons, "No optical drive detected.");
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "cdload") == 0) {
		if (blk_cd_ready() == 0) {
			cons_putstr0(cons, "No optical drive detected.");
		} else if (blk_cd_load() == 0) {
			if (iso_mount() == 0) {
				cons_putstr0(cons, "Disc readable, volume mounted.");
			} else {
				cons_putstr0(cons, "Disc readable but no ISO9660 volume.");
			}
		} else {
			cons_putstr0(cons, "No disc in the drive - please insert a disc.");
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "isols") == 0 || strncmp(cmdline, "isols ", 6) == 0) {
		static struct ISOENT ie[32];
		char *ip = (char *) "";
		int in, ii;
		if (cmdline[5] == ' ') {
			ip = cmdline + 6;
		}
		if (iso_ready() == 0) {
			cons_putstr0(cons, "No ISO9660 volume.");
			cons_newline(cons);
		} else {
			in = iso_list(ip, ie, 32);
			if (in < 0) {
				cons_putstr0(cons, "Cannot list that path.");
				cons_newline(cons);
			} else {
				char lb[128], nn[16];
				for (ii = 0; ii < in; ii++) {
					lb[0] = 0;
					uicat(lb, ie[ii].dir ? "[DIR]  " : "       ");
					uicat(lb, ie[ii].name);
					if (ie[ii].dir == 0) {
						uicat(lb, "  ");
						uicat(lb, iso_fmt_num(nn, ie[ii].size));
					}
					cons_putstr0(cons, lb);
					cons_newline(cons);
				}
				lb[0] = 0;
				uicat(lb, iso_fmt_num(nn, (unsigned int) in));
				uicat(lb, " entries");
				cons_putstr0(cons, lb);
				cons_newline(cons);
			}
		}
		cons_newline(cons);
	} else if (strncmp(cmdline, "isocat ", 7) == 0) {
		unsigned char *ib = (unsigned char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, 8192);
		int ig, il, ik;
		if (iso_ready() == 0) {
			cons_putstr0(cons, "No ISO9660 volume.");
			cons_newline(cons);
		} else {
			ig = iso_read(cmdline + 7, ib, 8191, &il);
			if (ig < 0) {
				cons_putstr0(cons, "Cannot read that file.");
				cons_newline(cons);
			} else {
				char hb[96], hn[16];
				hb[0] = 0;
				uicat(hb, "size ");
				uicat(hb, iso_fmt_num(hn, (unsigned int) il));
				uicat(hb, ", showing ");
				uicat(hb, iso_fmt_num(hn, (unsigned int) ig));
				cons_putstr0(cons, hb);
				cons_newline(cons);
				ib[ig] = 0;
				cons_putstr0(cons, (char *) ib);
				cons_newline(cons);
			}
		}
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) ib, 8192);
		cons_newline(cons);
	} else if (strcmp(cmdline, "drv") == 0 || strcmp(cmdline, "letters") == 0) {
		ui_open_drv();
		cons_newline(cons);
	} else if (strcmp(cmdline, "disp") == 0 || strcmp(cmdline, "display") == 0) {
		ui_open_disp();
		cons_newline(cons);
	} else if (strcmp(cmdline, "find") == 0 || strcmp(cmdline, "search") == 0) {
		ui_open_search();
		cons_newline(cons);
	} else if (strncmp(cmdline, "wall", 4) == 0) {
		int rc;
		if (cmdline[4] == ' ') {
			int k = 5;
			while (cmdline[k] == ' ') {
				k++;
			}
			rc = wall_load_bmp(cmdline + k);
			if (rc == 0) {
				g_wall = 4;
				desktop_refresh_all();
				cons_putstr0(cons, "Wallpaper applied.");
			} else {
				cons_putstr0(cons, "Wallpaper load failed (need 24/32-bit BMP).");
			}
		} else {
			rc = wall_load_bmp("WALL.BMP");
			if (rc == 0) {
				g_wall = 4;
				desktop_refresh_all();
				cons_putstr0(cons, "Wallpaper applied: WALL.BMP");
			} else {
				cons_putstr0(cons, "Usage: wall FILE.BMP  (also tried WALL.BMP, failed)");
			}
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "log") == 0) {
		int sz = 0, k;
		unsigned char *p = log_read(&sz);
		if (p == 0) {
			cons_putstr0(cons, "No LOG.TXT yet.");
		} else {
			cons_putstr0(cons, "---- LOG.TXT ----");
			cons_newline(cons);
			for (k = 0; k < sz && k < 600; k++) {
				cons_putchar(cons, p[k], 1);
			}
			if (sz > 600) {
				cons_putstr0(cons, "\n... (truncated)");
			}
			cons_putstr0(cons, "\n---- end ----");
		}
		cons_newline(cons);
	} else if (strncmp(cmdline, "dump", 4) == 0) {
		int kb = 4096, rc, k;
		if (cmdline[4] == ' ') {
			kb = 0;
			for (k = 5; cmdline[k] >= '0' && cmdline[k] <= '9'; k++) {
				kb = kb * 10 + (cmdline[k] - '0');
			}
		}
		rc = log_dump(kb);
		if (rc >= 0) {
			cons_putstr0(cons, "Memory dumped to CRASH.DMP");
		} else {
			cons_putstr0(cons, "Dump failed (no space)");
		}
		cons_newline(cons);
	} else if (strncmp(cmdline, "img", 3) == 0 && (cmdline[3] == ' ' || cmdline[3] == 0)) {
		char *fn = cmdline + 3;
		while (*fn == ' ') { fn++; }
		if (*fn == 0) {
			cons_putstr0(cons, "Usage: img FILE.BMP | FILE.JPG");
		} else {
			ui_open_image(fn);
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "mem") == 0 && cons->sht != 0) {
		cmd_mem(cons, memtotal);
	} else if (strcmp(cmdline, "cls") == 0 && cons->sht != 0) {
		cmd_cls(cons);
	} else if (strncmp(cmdline, "dir", 3) == 0 && cons->sht != 0) {
		char *dp = cmdline + 3;
		while (*dp == ' ') { dp++; }
		cmd_dir(cons, *dp ? dp : 0);
	} else if (strncmp(cmdline, "mkdir", 5) == 0 && cons->sht != 0) {
		char *mp = cmdline + 5;
		while (*mp == ' ') { mp++; }
		if (*mp == 0) {
			cons_putstr0(cons, "Usage: mkdir PATH\n");
		} else if (f32_mkdir_path(mp) == 0) {
			cons_putstr0(cons, "Directory created\n");
		} else {
			cons_putstr0(cons, "mkdir failed\n");
		}
		cons_newline(cons);
	} else if (strncmp(cmdline, "cd", 2) == 0 && cons->sht != 0) {
		char *cp = cmdline + 2;
		while (*cp == ' ') { cp++; }
		if (*cp == 0) {
			f32_chdir(0);
		} else {
			unsigned int dcl = f32_resolve(cp, 0);
			if (dcl < 2) {
				cons_putstr0(cons, "Directory not found\n");
			} else {
				f32_chdir(dcl);
			}
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "df") == 0 && cons->sht != 0) {
		cmd_df(cons);
	} else if (strcmp(cmdline, "help") == 0 && cons->sht != 0) {
		cons_putstr0(cons, "dir [PATH]  cd PATH  mkdir PATH  df  type F  del F\n");
		cons_putstr0(cons, "files tasks disk panel dev  - open GUI window\n");
		cons_putstr0(cons, "view F   time  part  lang N  - viewer / clock / part / language\n");
		cons_putstr0(cons, "mode 800 600         - change resolution\n");
		cons_putstr0(cons, "X.EXE                - run PE32 program\n");
		cons_putstr0(cons, "ntfs  ntfsdir  ntfscat F  - NTFS volume\n");
		cons_putstr0(cons, "net  dhcp  ping IP  dns NAME  http HOST PATH [F]\n");
		cons_putstr0(cons, "play F.WAV  beep  vol N  mute  - sound card\n");
		cons_putstr0(cons, "install              - install MyOS to the 2nd disk\n");
		cons_putstr0(cons, "www  ftp  ssh        - browser / ftp / telnet windows\n");
		cons_putstr0(cons, "smb HOST  ftpget HOST - smb2 probe / ftp listing\n");
	cons_putstr0(cons, "smbput HOST SHARE FILE TEXT - smb2 write file\n");
	cons_putstr0(cons, "smbputf HOST SHARE RFILE LFILE - upload local file (4KB chunks)\n");
		cons_putstr0(cons, "mem  cls  start A  ncst A  exit\n");
		cons_putstr0(cons, "timesync [S] assoc open F setup F apps update font install F\n");
		cons_putstr0(cons, "lspci | pnp   - PCI / plug and play devices\n");
		cons_putstr0(cons, "svc list|start|stop   gp list|on|off   sch list|on|off|del\n");
		cons_putstr0(cons, "drvlist drivers   drives vol   dump   img F   wall F.BMP\n");
		cons_putstr0(cons, "langmode N   tz N   - language / time zone\n");
		cons_putstr0(cons, "set [KEY=VAL]       - global variables (systempath ...)\n");
		cons_newline(cons);
	} else if (strcmp(cmdline, "shutdown") == 0 || strcmp(cmdline, "halt") == 0) {
		cons_putstr0(cons, "Shutting down MyOS ...\n");
		kernel_shutdown();
	} else if (strcmp(cmdline, "reboot") == 0 || strcmp(cmdline, "restart") == 0) {
		cons_putstr0(cons, "Restarting MyOS ...\n");
		kernel_reboot();
	} else if (strcmp(cmdline, "debug") == 0) {
		cmd_debug(cons, 0);
	} else if (strncmp(cmdline, "debug ", 6) == 0) {
		cmd_debug(cons, cmdline + 6);
	} else if (strcmp(cmdline, "set") == 0 || strncmp(cmdline, "set ", 4) == 0) {
		cmd_set(cons, cmdline);
	} else if (strcmp(cmdline, "www") == 0 || strcmp(cmdline, "browser") == 0) {
		ui_open_browser();
		cons_newline(cons);
	} else if (strcmp(cmdline, "ftp") == 0) {
		ui_open_ftp();
		cons_newline(cons);
	} else if (strcmp(cmdline, "ssh") == 0 || strcmp(cmdline, "telnet") == 0) {
		ui_open_ssh();
		cons_newline(cons);
	} else if (strncmp(cmdline, "smbputf ", 8) == 0) {
		cmd_smbputf(cons, cmdline);
	} else if (strncmp(cmdline, "smbput ", 7) == 0) {
		cmd_smbput(cons, cmdline);
	} else if (strncmp(cmdline, "smb ", 4) == 0) {
		cmd_smb(cons, cmdline);
	} else if (strncmp(cmdline, "ftpget ", 7) == 0) {
		cmd_ftpget(cons, cmdline);
	} else if (strcmp(cmdline, "install") == 0) {
		os_install(cons);
	} else if (strncmp(cmdline, "play ", 5) == 0) {
		cmd_play(cons, cmdline);
	} else if (strcmp(cmdline, "beep") == 0) {
		sound_beep(800, 150);
		cons_putstr0(cons, "beep.\n\n");
	} else if (strcmp(cmdline, "vol") == 0 || strncmp(cmdline, "vol ", 4) == 0) {
		cmd_vol(cons, cmdline);
	} else if (strcmp(cmdline, "mute") == 0) {
		sound_set_mute(sound_get_mute() ? 0 : 1);
		cmd_vol(cons, cmdline);
	} else if (strcmp(cmdline, "exit") == 0) {
		cmd_exit(cons, fat);
	} else if (strncmp(cmdline, "start ", 6) == 0) {
		cmd_start(cons, cmdline, memtotal);
	} else if (strncmp(cmdline, "ncst ", 5) == 0) {
		cmd_ncst(cons, cmdline, memtotal);
	} else if (strncmp(cmdline, "langmode ", 9) == 0) {
		cmd_langmode(cons, cmdline);
	} else if (strncmp(cmdline, "type ", 5) == 0 && cons->sht != 0) {
		cmd_type(cons, cmdline);
	} else if (strncmp(cmdline, "write ", 6) == 0 && cons->sht != 0) {
		cmd_write(cons, cmdline);
	} else if (strncmp(cmdline, "del ", 4) == 0 && cons->sht != 0) {
		cmd_del(cons, cmdline);
	} else if (strncmp(cmdline, "mode ", 5) == 0) {
		cmd_mode(cons, cmdline);
	} else if (strcmp(cmdline, "usb") == 0 || strcmp(cmdline, "lsusb") == 0) {
		usb_poll();
		cmd_usb(cons);
	} else if (strcmp(cmdline, "ls") == 0 || strcmp(cmdline, "cn") == 0) {
		cons_putstr0(cons, "cn ready=");
		cons_putchar(cons, '0' + cn_ready(), 1);
		cons_putstr0(cons, " size>0:");
		cons_putchar(cons, '0' + ((cn_font_size > 0) ? 1 : 0), 1);
		cons_putstr0(cons, " firstbyte=");
		if (cn_font != 0) {
			cons_putchar(cons, '0' + (cn_font[0] & 1), 1);
		} else {
			cons_putchar(cons, '-', 1);
		}
		cons_newline(cons);
	} else if (strcmp(cmdline, "fm2") == 0) {
		cons_newline(cons);
	} else if (strcmp(cmdline, "tasks") == 0 || strcmp(cmdline, "tm") == 0) {
		ui_open_tasks2();
		cons_newline(cons);
	} else if (strcmp(cmdline, "services") == 0 || strcmp(cmdline, "sc") == 0) {
		ui_open_services();
		cons_newline(cons);
	} else if (strcmp(cmdline, "gpedit") == 0 || strcmp(cmdline, "gp") == 0) {
		ui_open_gpedit();
		cons_newline(cons);
	} else if (strcmp(cmdline, "schtasks") == 0 || strcmp(cmdline, "sched") == 0) {
		ui_open_sched();
		cons_newline(cons);
	} else if (strcmp(cmdline, "users") == 0 || strcmp(cmdline, "user") == 0) {
		ui_open_users();
		cons_newline(cons);
	} else if (strcmp(cmdline, "whoami") == 0) {
		cmd_whoami(cons);
	} else if (strcmp(cmdline, "logoff") == 0 || strcmp(cmdline, "logout") == 0) {
		cons_putstr0(cons, "Signing out ...\n");
		user_logoff();
		cons_newline(cons);
	} else if (strncmp(cmdline, "svc ", 4) == 0) {
		cmd_svc(cons, cmdline);
	} else if (strncmp(cmdline, "gp ", 3) == 0) {
		cmd_gp(cons, cmdline);
	} else if (strncmp(cmdline, "sch ", 4) == 0) {
		cmd_sch(cons, cmdline);
	} else if (strcmp(cmdline, "disk") == 0) {
		ui_open_disks();
		cons_newline(cons);
	} else if (strcmp(cmdline, "panel") == 0) {
		ui_open_panel();
		cons_newline(cons);
	} else if (strcmp(cmdline, "dev") == 0) {
		ui_open_devices();
		cons_newline(cons);
	} else if (strcmp(cmdline, "paint") == 0) {
		ui_open_paint();
		cons_newline(cons);
	} else if (strcmp(cmdline, "time") == 0) {
		cmd_time(cons);
	} else if (strcmp(cmdline, "part") == 0) {
		cmd_part(cons);
	} else if (strncmp(cmdline, "lang ", 5) == 0) {
		if (cmdline[5] == '0' || cmdline[5] == '1') {
			lang_apply(cmdline[5] - '0');
		}
		cons_newline(cons);
	} else if (strncmp(cmdline, "tz ", 3) == 0) {
		if (cmdline[3] >= '0' && cmdline[3] <= '0' + TZ_N - 1) {
			tz_set(cmdline[3] - '0');
			timebar_draw();
			cmd_time(cons);
		}
	} else if (strncmp(cmdline, "view ", 5) == 0 && cons->sht != 0) {
		cmd_view(cons, cmdline);
	} else if (strcmp(cmdline, "ntfs") == 0 || strcmp(cmdline, "ntfsdir") == 0) {
		cmd_ntfs(cons);
	} else if (strncmp(cmdline, "ntfscat ", 8) == 0) {
		cmd_ntfscat(cons, cmdline);
	} else if (strcmp(cmdline, "net") == 0) {
		cmd_net(cons);
	} else if (strcmp(cmdline, "dhcp") == 0) {
		cmd_dhcp(cons);
	} else if (strncmp(cmdline, "ping ", 5) == 0) {
		cmd_ping(cons, cmdline + 5);
	} else if (strncmp(cmdline, "dns ", 4) == 0) {
		cmd_dns(cons, cmdline + 4);
	} else if (strncmp(cmdline, "http ", 5) == 0) {
		cmd_http(cons, cmdline + 5);
	} else if (strncmp(cmdline, "timesync", 8) == 0) {
		cmd_timesync(cons, cmdline);
	} else if (strcmp(cmdline, "assoc") == 0 || strncmp(cmdline, "assoc ", 6) == 0) {
		cmd_assoc(cons, cmdline);
	} else if (strncmp(cmdline, "open ", 5) == 0) {
		cmd_open(cons, cmdline + 5);
	} else if (strncmp(cmdline, "setup ", 6) == 0 || strcmp(cmdline, "setup") == 0) {
		cmd_setup(cons, cmdline + 5);
	} else if (strcmp(cmdline, "apps") == 0) {
		cmd_apps(cons);
	} else if (strcmp(cmdline, "update") == 0) {
		cmd_update(cons);
	} else if (strncmp(cmdline, "font", 4) == 0 && (cmdline[4] == 0 || cmdline[4] == 32)) {
		cmd_fontinst(cons, cmdline);
	} else if (strcmp(cmdline, "nd") == 0) {
		char buf[400];
		net_diag(buf, 400);
		cons_putstr0(cons, buf);
		cons_newline(cons);
	} else if (strcmp(cmdline, "lspci") == 0 || strcmp(cmdline, "pnp") == 0) {
		cmd_lspci(cons);
	} else if (uiext(cmdline, ".exe") != 0) {
		if (cmd_exe(cons, cmdline) == -11) {
			cmd_app(cons, fat, cmdline);
		}
	} else if (cmdline[0] != 0) {
		if (cmd_app(cons, fat, cmdline) == 0) {
			cons_putstr0(cons, "Bad command.\n\n");
		}
	}
	return;
}

/* ---- v11??? / ?? / ?? / ???? ????? ---- */
void cmd_whoami(struct CONSOLE *cons)
{
	char s[100];
	sprintf(s, "user : %s\nadmin: %d\naccounts: %d\n\n", user_login(), user_admin(), user_count());
	cons_putstr0(cons, s);
	return;
}

void cmd_svc(struct CONSOLE *cons, char *line)
{
	int i, n = 0;
	char s[100];

	if (strcmp(line, "svc") == 0 || strncmp(line, "svc list", 8) == 0) {
		cons_putstr0(cons, "NAME          STATE    STARTUP\n");
		for (i = 0; i < svc_count(); i++) {
			sprintf(s, "%-13s %-8s %s\n", svc_name(i),
				svc_state(i) ? "running" : "stopped",
				svc_starttype(i) == 0 ? "auto" : (svc_starttype(i) == 1 ? "manual" : "disabled"));
			cons_putstr0(cons, s);
		}
		cons_newline(cons);
		return;
	}
	for (i = 0; i < svc_count(); i++) {
		if (strncmp(line, "svc start ", 10) == 0 && strcmp(svc_name(i), line + 10) == 0) {
			n = svc_start(i);
			svc_save();
			cons_putstr0(cons, n == 0 ? "service started.\n\n" : "cannot start (disabled).\n\n");
			return;
		}
		if (strncmp(line, "svc stop ", 9) == 0 && strcmp(svc_name(i), line + 9) == 0) {
			svc_stop(i);
			svc_save();
			cons_putstr0(cons, "service stopped.\n\n");
			return;
		}
	}
	cons_putstr0(cons, "usage: svc [list] | svc start NAME | svc stop NAME\n\n");
	return;
}

void cmd_gp(struct CONSOLE *cons, char *line)
{
	int i;
	char s[100];

	if (strcmp(line, "gp") == 0 || strncmp(line, "gp list", 7) == 0) {
		for (i = 0; i < gp_count(); i++) {
			sprintf(s, "%d  %-28s %s\n", i, gp_name(i), gp_value(i));
			cons_putstr0(cons, s);
		}
		cons_newline(cons);
		return;
	}
	/* gp on N / gp off N / gp clear N */
	i = line[3] - '0';
	if (i >= 0 && i < gp_count()) {
		if (strncmp(line, "gp on ", 6) == 0) {
			gp_set(i, 1);
		} else if (strncmp(line, "gp off ", 7) == 0) {
			gp_set(i, 2);
		} else if (strncmp(line, "gp clear ", 9) == 0) {
			gp_set(i, 0);
		}
		gp_save();
		cons_putstr0(cons, "policy updated.\n\n");
		return;
	}
	cons_putstr0(cons, "usage: gp [list] | gp on|off|clear N\n\n");
	return;
}

void cmd_sch(struct CONSOLE *cons, char *line)
{
	int i;
	char s[120];

	if (strcmp(line, "sch") == 0 || strncmp(line, "sch list", 8) == 0) {
		for (i = 0; i < sched_count(); i++) {
			sprintf(s, "%d  %-12s %-8s every %ds  %s\n", i, sched_name(i), sched_cmd(i),
				sched_every(i), sched_enabled(i) ? "on" : "off");
			cons_putstr0(cons, s);
		}
		cons_newline(cons);
		return;
	}
	i = line[4] - '0';
	if (i >= 0 && i < sched_count()) {
		if (strncmp(line, "sch on ", 7) == 0) {
			sched_enable(i, 1);
			cons_putstr0(cons, "task enabled.\n\n");
			return;
		}
		if (strncmp(line, "sch off ", 8) == 0) {
			sched_enable(i, 0);
			cons_putstr0(cons, "task disabled.\n\n");
			return;
		}
		if (strncmp(line, "sch del ", 8) == 0) {
			sched_del(i);
			cons_putstr0(cons, "task deleted.\n\n");
			return;
		}
	}
	cons_putstr0(cons, "usage: sch [list] | sch on|off|del N\n\n");
	return;
}

void cmd_mem(struct CONSOLE *cons, int memtotal)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	char s[60];
	sprintf(s, "total   %dMB\nfree %dKB\n\n", memtotal / (1024 * 1024), memman_total(memman) / 1024);
	cons_putstr0(cons, s);
	return;
}

void cmd_cls(struct CONSOLE *cons)
{
	int x, y, w, h;
	struct SHEET *sheet = cons->sht;
	w = CONS_W(cons) - 16;
	h = CONS_H(cons) - 28;
	for (y = 28; y < 28 + h; y++) {
		for (x = 8; x < 8 + w; x++) {
			((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = COL8_000000;
		}
	}
	sheet_refresh(sheet, 8, 28, 8 + w, 28 + h);
	cons->cur_y = 28;
	cons->hcnt = 0;
	cons->hstart = 0;
	cons->hpos = 0;
	cons->follow = 1;
	cons_h_reset(cons);
	return;
}

/* ??????? FAT32 ??? */
void cmd_dir(struct CONSOLE *cons, char *path)
{
	struct FAT32ENT list[48];
	unsigned int cl;
	int n, i, j, len;
	char s[40];
	char *p;

	if (path == 0 || path[0] == 0) {
		cl = f32_cwd();
	} else {
		cl = f32_resolve(path, 0);
		if (cl < 2) {
			cons_putstr0(cons, "Directory not found\n");
			return;
		}
	}
	n = f32_list_at(cl, list, 48);
	for (i = 0; i < n; i++) {
		p = list[i].name;
		for (j = 0; j < 12; j++) {
			s[j] = (*p != 0) ? *p : ' ';
			if (*p != 0) {
				p++;
			}
		}
		len = 0;
		{
			char sz[16];
			unsigned int v = list[i].size;
			int k = 0;
			if (v == 0) {
				sz[k++] = '0';
			}
			while (v > 0) {
				sz[k++] = '0' + (v % 10);
				v = v / 10;
			}
			for (j = k - 1; j >= 0; j--) {
				s[12 + len++] = sz[j];
			}
		}
		s[12 + len++] = 0x0a;
		s[12 + len] = 0;
		cons_putstr0(cons, s);
	}
	cons_putstr0(cons, "\n");
	return;
}

/* ????????????set ???? / set KEY=VAL ?? */
void cmd_set(struct CONSOLE *cons, char *cmdline)
{
	int i, n, eq = -1, kl = 20, vl = 48;
	char key[20], val[48];
	char *p = cmdline + 3;

	while (*p == ' ') { p++; }

	if (*p == 0) {
		for (i = 0; i < reg_count(); i++) {
			cons_putstr0(cons, reg_key(i));
			cons_putstr0(cons, "=");
			cons_putstr0(cons, reg_val(i));
			cons_newline(cons);
		}
		return;
	}

	for (n = 0; p[n] != 0; n++) {
		if (p[n] == '=') { eq = n; break; }
	}
	if (eq < 0) {
		cons_putstr0(cons, "Usage: set KEY=VAL\n");
		return;
	}
	for (n = 0; n < eq && n < kl - 1; n++) {
		key[n] = p[n];
	}
	key[n] = 0;
	for (n = eq + 1; p[n] != 0 && n - eq - 1 < vl - 1; n++) {
		val[n - eq - 1] = p[n];
	}
	val[n - eq - 1] = 0;
	{
		char ex[48];
		reg_expand(val, ex, sizeof(ex));
		strncpy(val, ex, sizeof(val) - 1);
		val[sizeof(val) - 1] = 0;
	}
	if (reg_set(key, val) != 0) {
		cons_putstr0(cons, "global variable table full\n");
		return;
	}
	reg_save();
	cons_putstr0(cons, "OK\n");
	return;
}

void cmd_df(struct CONSOLE *cons)
{
	char s[128];
	f32_info(s);
	cons_putstr0(cons, s);
	return;
}

/* ?????? */
/* ? GBK ????????? 16px?ASCII 8px? */
void cons_putmem(struct CONSOLE *cons, unsigned char *p, int size)
{
	int i = 0;
	while (i < size) {
		if (p[i] >= 0x81 && i + 1 < size) {
			cons_putcn(cons, p[i], p[i + 1]);
			i += 2;
		} else if (p[i] != 0x0d) {
			cons_putchar(cons, p[i], 1);
			i++;
		} else {
			i++;
		}
	}
	return;
}

void cmd_type(struct CONSOLE *cons, char *cmdline)
{
	unsigned char *p;
	int size, i;
	char name[14];

	for (i = 0; i < 13 && cmdline[5 + i] != 0 && cmdline[5 + i] != ' '; i++) {
		name[i] = cmdline[5 + i];
	}
	name[i] = 0;
	p = f32_readname(name, &size);
	if (p == 0) {
		cons_putstr0(cons, "file not found.\n\n");
		return;
	}
	cons_putmem(cons, p, size);
	cons_putstr0(cons, "\n");
	return;
}

/* ???????write NAME ?? */
void cmd_write(struct CONSOLE *cons, char *cmdline)
{
	char name[14], text[64];
	int i, j;
	int r;

	for (i = 0; i < 13 && cmdline[6 + i] != 0 && cmdline[6 + i] != ' '; i++) {
		name[i] = cmdline[6 + i];
	}
	name[i] = 0;
	i++;					/* ???? */
	for (j = 0; j < 60 && cmdline[6 + i] != 0; i++) {
		text[j++] = cmdline[6 + i];
	}
	text[j++] = 0x0a;
	text[j] = 0;
	r = f32_create(name, text, j);
	if (r == 0) {
		cons_putstr0(cons, "written: ");
		cons_putstr0(cons, name);
		cons_putstr0(cons, "\n");
	} else if (r == -3) {
		cons_putstr0(cons, "file exists (use del first).\n");
	} else {
		cons_putstr0(cons, "write failed.\n");
	}
	cons_putstr0(cons, "\n");
	return;
}

void cmd_del(struct CONSOLE *cons, char *cmdline)
{
	char name[14];
	int i, r;

	for (i = 0; i < 13 && cmdline[4 + i] != 0; i++) {
		name[i] = cmdline[4 + i];
	}
	name[i] = 0;
	r = f32_delete(name);
	if (r == 0) {
		cons_putstr0(cons, "deleted.\n");
	} else {
		cons_putstr0(cons, "delete failed.\n");
	}
	cons_putstr0(cons, "\n");
	return;
}

void cmd_exit(struct CONSOLE *cons, int *fat)
{
	struct TASK *task = task_now();
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct FIFO32 *fifo = (struct FIFO32 *) *((int *) 0x0fec);
	if (cons->sht != 0) {
		timer_cancel(cons->timer);
	}
	io_cli();
	if (cons->sht != 0) {
		fifo32_put(fifo, cons->sht - shtctl->sheets0 + 768);	/* 768-1023 */
	} else {
		fifo32_put(fifo, task - taskctl->tasks0 + 1024);	/* 1024-2023 */
	}
	io_sti();
	for (;;) {
		task_sleep(task);
	}
}

void cmd_start(struct CONSOLE *cons, char *cmdline, int memtotal)
{
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *sht = open_console(shtctl, memtotal);
	struct FIFO32 *fifo = &sht->task->fifo;
	int i;
	sheet_slide(sht, 32, 4);
	sheet_updown(sht, shtctl->top);
	for (i = 6; cmdline[i] != 0; i++) {
		fifo32_put(fifo, cmdline[i] + 256);
	}
	fifo32_put(fifo, 10 + 256);
	cons_newline(cons);
	return;
}

void cmd_ncst(struct CONSOLE *cons, char *cmdline, int memtotal)
{
	struct TASK *task = open_constask(0, memtotal);
	struct FIFO32 *fifo = &task->fifo;
	int i;
	for (i = 5; cmdline[i] != 0; i++) {
		fifo32_put(fifo, cmdline[i] + 256);
	}
	fifo32_put(fifo, 10 + 256);
	cons_newline(cons);
	return;
}

void cmd_langmode(struct CONSOLE *cons, char *cmdline)
{
	struct TASK *task = task_now();
	unsigned char mode = cmdline[9] - '0';
	if (mode <= 2) {
		task->langmode = mode;
	} else {
		cons_putstr0(cons, "mode number error.\n");
	}
	cons_newline(cons);
	return;
}

/* ?? flat ??????? .exe????? FAT32 ???? */
int cmd_app(struct CONSOLE *cons, int *fat, char *cmdline)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct FAT32ENT *ent;
	char name[18], *p, *q;
	struct TASK *task = task_now();
	int i, segsiz, datsiz, esp, dathrb, appsiz;
	struct SHTCTL *shtctl;
	struct SHEET *sht;

	/* ????????? */
	for (i = 0; i < 13; i++) {
		if (cmdline[i] <= ' ') {
			break;
		}
		name[i] = cmdline[i];
	}
	name[i] = 0;

	ent = f32_find(name);
	if (ent == 0 && name[i - 1] != '.') {
		/* ?????? .EXE ?? */
		name[i    ] = '.';
		name[i + 1] = 'E';
		name[i + 2] = 'X';
		name[i + 3] = 'E';
		name[i + 4] = 0;
		ent = f32_find(name);
	}
	if (ent == 0) {
		/* ????????? systempath ?????????????PATH ??? */
		static struct FAT32ENT ent2;
		ent = f32_search_path(name, &ent2);
	}

	if (ent != 0) {
		appsiz = ent->size;
		p = (char *) f32_read(ent, &appsiz);
		if (appsiz >= 36 && strncmp(p + 4, "Hari", 4) == 0 && *p == 0x00) {
			segsiz = *((int *) (p + 0x0000));
			esp    = *((int *) (p + 0x000c));
			datsiz = *((int *) (p + 0x0010));
			dathrb = *((int *) (p + 0x0014));
			q = (char *) memman_alloc_4k(memman, segsiz);
			task->ds_base = (int) q;
			set_segmdesc(task->ldt + 0, appsiz - 1, (int) p, AR_CODE32_ER + 0x60);
			set_segmdesc(task->ldt + 1, segsiz - 1, (int) q, AR_DATA32_RW + 0x60);
			for (i = 0; i < datsiz; i++) {
				q[esp + i] = p[dathrb + i];
			}
			start_app(0x1b, 0 * 8 + 4, esp, 1 * 8 + 4, &(task->tss.esp0));
			shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
			for (i = 0; i < MAX_SHEETS; i++) {
				sht = &(shtctl->sheets0[i]);
				if ((sht->flags & 0x11) == 0x11 && sht->task == task) {
					sheet_free(sht);
				}
			}
			for (i = 0; i < 8; i++) {
				if (task->fhandle[i].buf != 0) {
					memman_free_4k(memman, (int) task->fhandle[i].buf, task->fhandle[i].size);
					task->fhandle[i].buf = 0;
				}
			}
			timer_cancelall(&task->fifo);
			memman_free_4k(memman, (int) q, segsiz);
			task->langbyte1 = 0;
		} else {
			cons_putstr0(cons, ".exe file format error.\n");
		}
		memman_free_4k(memman, (int) p, appsiz);
		cons_newline(cons);
		return 1;
	}
	return 0;
}

int *hrb_api(int edi, int esi, int ebp, int esp, int ebx, int edx, int ecx, int eax)
{
	struct TASK *task = task_now();
	int ds_base = task->ds_base;
	struct CONSOLE *cons = task->cons;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *sht;
	struct FIFO32 *sys_fifo = (struct FIFO32 *) *((int *) 0x0fec);
	int *reg = &eax + 1;
	int i;
	struct FAT32ENT *ent;
	struct FILEHANDLE *fh;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;

	if (edx == 1) {
		cons_putchar(cons, eax & 0xff, 1);
	} else if (edx == 2) {
		cons_putstr0(cons, (char *) ebx + ds_base);
	} else if (edx == 3) {
		cons_putstr1(cons, (char *) ebx + ds_base, ecx);
	} else if (edx == 4) {
		return &(task->tss.esp0);
	} else if (edx == 5) {
		sht = sheet_alloc(shtctl);
		sht->task = task;
		sht->flags |= 0x10 | 0x40;
		{
			/* ????? DWM ?????dwm ????????????? */
			unsigned char *wb = dwm_buf_alloc(esi, edi, eax);
			sheet_setbuf(sht, wb, esi, edi, eax);
			make_window8(wb, esi, edi, (char *) ecx + ds_base, 0);
		}
		sheet_slide(sht, ((shtctl->xsize - esi) / 2) & ~3, (shtctl->ysize - edi) / 2);
		sheet_updown(sht, shtctl->top);
		reg[7] = (int) sht;
	} else if (edx == 6) {
		sht = (struct SHEET *) (ebx & 0xfffffffe);
		putcn8_asc(sht->buf, sht->bxsize, esi, edi, eax, (char *) ebp + ds_base);
		if ((ebx & 1) == 0) {
			sheet_refresh(sht, esi, edi, esi + ecx * 8, edi + 16);
		}
	} else if (edx == 7) {
		sht = (struct SHEET *) (ebx & 0xfffffffe);
		boxfill8(sht->buf, sht->bxsize, ebp, eax, ecx, esi, edi);
		if ((ebx & 1) == 0) {
			sheet_refresh(sht, eax, ecx, esi + 1, edi + 1);
		}
	} else if (edx == 8) {
		memman_init((struct MEMMAN *) (ebx + ds_base));
		ecx &= 0xfffffff0;
		memman_free((struct MEMMAN *) (ebx + ds_base), eax, ecx);
	} else if (edx == 9) {
		ecx = (ecx + 0x0f) & 0xfffffff0;
		reg[7] = memman_alloc((struct MEMMAN *) (ebx + ds_base), ecx);
	} else if (edx == 10) {
		ecx = (ecx + 0x0f) & 0xfffffff0;
		memman_free((struct MEMMAN *) (ebx + ds_base), eax, ecx);
	} else if (edx == 11) {
		sht = (struct SHEET *) (ebx & 0xfffffffe);
		((unsigned int *) sht->buf)[sht->bxsize * edi + esi] = (unsigned int) eax;
		if ((ebx & 1) == 0) {
			sheet_refresh(sht, esi, edi, esi + 1, edi + 1);
		}
	} else if (edx == 12) {
		sht = (struct SHEET *) ebx;
		sheet_refresh(sht, eax, ecx, esi, edi);
	} else if (edx == 13) {
		sht = (struct SHEET *) (ebx & 0xfffffffe);
		hrb_api_linewin(sht, eax, ecx, esi, edi, ebp);
		if ((ebx & 1) == 0) {
			if (eax > esi) {
				i = eax;
				eax = esi;
				esi = i;
			}
			if (ecx > edi) {
				i = ecx;
				ecx = edi;
				edi = i;
			}
			sheet_refresh(sht, eax, ecx, esi + 1, edi + 1);
		}
	} else if (edx == 14) {
		sheet_free((struct SHEET *) ebx);
	} else if (edx == 15) {
		for (;;) {
			io_cli();
			if (fifo32_status(&task->fifo) == 0) {
				if (eax != 0) {
					task_sleep(task);
				} else {
					io_sti();
					reg[7] = -1;
					return 0;
				}
			}
			i = fifo32_get(&task->fifo);
			io_sti();
			if (i <= 1 && cons->sht != 0) {
				timer_init(cons->timer, &task->fifo, 1);
				timer_settime(cons->timer, 50);
			}
			if (i == 2) {
				cons->cur_c = COL8_FFFFFF;
			}
			if (i == 3) {
				cons->cur_c = -1;
			}
			if (i == 4) {
				timer_cancel(cons->timer);
				io_cli();
				fifo32_put(sys_fifo, cons->sht - shtctl->sheets0 + 2024);
				cons->sht = 0;
				io_sti();
			}
			if (i >= 256) {
				reg[7] = i - 256;
				return 0;
			}
		}
	} else if (edx == 16) {
		reg[7] = (int) timer_alloc();
		((struct TIMER *) reg[7])->flags2 = 1;
	} else if (edx == 17) {
		timer_init((struct TIMER *) ebx, &task->fifo, eax + 256);
	} else if (edx == 18) {
		timer_settime((struct TIMER *) ebx, eax);
	} else if (edx == 19) {
		timer_free((struct TIMER *) ebx);
	} else if (edx == 20) {
		if (eax == 0) {
			i = io_in8(0x61);
			io_out8(0x61, i & 0x0d);
		} else {
			i = 1193180000 / eax;
			io_out8(0x43, 0xb6);
			io_out8(0x42, i & 0xff);
			io_out8(0x42, i >> 8);
			i = io_in8(0x61);
			io_out8(0x61, (i | 0x03) & 0x0f);
		}
	} else if (edx == 21) {
		/* ?????? FAT32 ?? */
		for (i = 0; i < 8; i++) {
			if (task->fhandle[i].buf == 0) {
				break;
			}
		}
		fh = &task->fhandle[i];
		reg[7] = 0;
		if (i < 8) {
			ent = f32_find((char *) ebx + ds_base);
			if (ent != 0) {
				reg[7] = (int) fh;
				fh->pos = 0;
				fh->buf = (char *) f32_read(ent, &fh->size);
			}
		}
	} else if (edx == 22) {
		fh = (struct FILEHANDLE *) eax;
		memman_free_4k(memman, (int) fh->buf, fh->size);
		fh->buf = 0;
	} else if (edx == 23) {
		fh = (struct FILEHANDLE *) eax;
		if (ecx == 0) {
			fh->pos = ebx;
		} else if (ecx == 1) {
			fh->pos += ebx;
		} else if (ecx == 2) {
			fh->pos = fh->size + ebx;
		}
		if (fh->pos < 0) {
			fh->pos = 0;
		}
		if (fh->pos > fh->size) {
			fh->pos = fh->size;
		}
	} else if (edx == 24) {
		fh = (struct FILEHANDLE *) eax;
		if (ecx == 0) {
			reg[7] = fh->size;
		} else if (ecx == 1) {
			reg[7] = fh->pos;
		} else if (ecx == 2) {
			reg[7] = fh->pos - fh->size;
		}
	} else if (edx == 25) {
		fh = (struct FILEHANDLE *) eax;
		for (i = 0; i < ecx; i++) {
			if (fh->pos == fh->size) {
				break;
			}
			*((char *) ebx + ds_base + i) = fh->buf[fh->pos];
			fh->pos++;
		}
		reg[7] = i;
	} else if (edx == 26) {
		i = 0;
		for (;;) {
			*((char *) ebx + ds_base + i) = task->cmdline[i];
			if (task->cmdline[i] == 0) {
				break;
			}
			if (i >= ecx) {
				break;
			}
			i++;
		}
		reg[7] = i;
	} else if (edx == 27) {
		reg[7] = task->langmode;
	} else if (edx == 28) {
		reg[7] = g_mouse_x;
	} else if (edx == 29) {
		reg[7] = g_mouse_y;
	} else if (edx == 30) {
		reg[7] = g_mouse_btn;
	} else if (edx == 31) {
		/* api_fwrite(char *fname, char *buf, int size)????????? 0/?? */
		char *fname = (char *) ebx + ds_base;
		char *data = (char *) eax + ds_base;
		if (f32_find(fname) != 0) {
			f32_delete(fname);
		}
		reg[7] = f32_create_path(fname, data, ecx);
	} else if (edx == 32) {
		/* api_getmsg()???? task fifo ??????? 256?????
		 * ????0x2000 ??(?? x,y) / 0x2001 ??(?? dx,dy) /
		 *         0x1048 ? 0x1050 ? 0x104b ? 0x104d ? / 256+???
		 * ?? 256 ????????/????????? */
		for (;;) {
			io_cli();
			if (fifo32_status(&task->fifo) == 0) {
				task_sleep(task);
			}
			i = fifo32_get(&task->fifo);
			io_sti();
			if (i >= 256) {
				reg[7] = i;
				return 0;
			}
		}
	} else if (edx == 33) {
		/* api_dwm_attach(heap_off, heap_size)?dwm.exe ???????????? */
		reg[7] = dwm_api_attach(ebx, ecx);
	} else if (edx == 34) {
		/* api_dwm_wait(ms)??????????? 0 */
		reg[7] = dwm_api_wait(ebx);
	} else if (edx == 35) {
		/* api_dwm_getcmd(dst, max)???? GDI ?? */
		reg[7] = dwm_api_getcmd(ebx, ecx);
	} else if (edx == 36) {
		/* api_dwm_present(src_off, x, y, w, h)??????? */
		reg[7] = dwm_api_present(ebx, esi, edi, eax, ecx);
	} else if (edx == 37) {
		/* api_dwm_done()???????? */
		reg[7] = dwm_api_done();
	} else if (edx == 38) {
		/* api_dwm_log(char *s)????? */
		dwm_log((char *) ebx + ds_base);
		reg[7] = 0;
	}
	return 0;
}

int *inthandler0c(int *esp)
{
	struct TASK *task = task_now();
	struct CONSOLE *cons = task->cons;
	char s[30];
	cons_putstr0(cons, "\nINT 0C :\n Stack Exception.\n");
	sprintf(s, "EIP = %08X\n", esp[11]);
	cons_putstr0(cons, s);
	return &(task->tss.esp0);
}

int *inthandler0d(int *esp)
{
	struct TASK *task = task_now();
	struct CONSOLE *cons = task->cons;
	char s[30];
	ndbg("GPF task=");
	ndbg(task->name);
	ndbg(" sel=");
	dbg_hex(task->sel);
	ndbg(" err=");
	dbg_hex(esp[10]);
	ndbg(" eip=");
	dbg_hex(esp[11]);
	ndbg(" cs=");
	dbg_hex(esp[12]);
	ndbg(" esp=");
	dbg_hex(esp[14]);
	ndbg(" ss=");
	dbg_hex(esp[15]);
	ndbg("\r\n");
	if (cons != 0 && cons->sht != 0) {
		cons_putstr0(cons, "\nINT 0D :\n General Protected Exception.\n");
		sprintf(s, "EIP = %08X\n", esp[11]);
		cons_putstr0(cons, s);
	}
	return &(task->tss.esp0);
}

void hrb_api_linewin(struct SHEET *sht, int x0, int y0, int x1, int y1, int col)
{
	int i, x, y, len, dx, dy;

	dx = x1 - x0;
	dy = y1 - y0;
	x = x0 << 10;
	y = y0 << 10;
	if (dx < 0) {
		dx = - dx;
	}
	if (dy < 0) {
		dy = - dy;
	}
	if (dx >= dy) {
		len = dx + 1;
		if (x0 > x1) {
			dx = -1024;
		} else {
			dx =  1024;
		}
		if (y0 <= y1) {
			dy = ((y1 - y0 + 1) << 10) / len;
		} else {
			dy = ((y1 - y0 - 1) << 10) / len;
		}
	} else {
		len = dy + 1;
		if (y0 > y1) {
			dy = -1024;
		} else {
			dy =  1024;
		}
		if (x0 <= x1) {
			dx = ((x1 - x0 + 1) << 10) / len;
		} else {
			dx = ((x1 - x0 - 1) << 10) / len;
		}
	}

	for (i = 0; i < len; i++) {
		((unsigned int *) sht->buf)[(y >> 10) * sht->bxsize + (x >> 10)] = (unsigned int) col;
		x += dx;
		y += dy;
	}

	return;
}



/* ---- v2 ???? ---- */
void cmd_mode(struct CONSOLE *cons, char *cmdline)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	int w = 0, h = 0, i = 5;
	char s[48];

	while (cmdline[i] >= '0' && cmdline[i] <= '9') {
		w = w * 10 + (cmdline[i] - '0');
		i++;
	}
	while (cmdline[i] == ' ') {
		i++;
	}
	while (cmdline[i] >= '0' && cmdline[i] <= '9') {
		h = h * 10 + (cmdline[i] - '0');
		i++;
	}
	if (w < 320 || h < 200 || w > 4096 || h > 4096) {
		cons_putstr0(cons, "usage: mode 800 600 / 1024 768 / 1920 1080 / 2560 1440 / 3840 2160\n\n");
		return;
	}
	if (kernel_set_mode(w, h) != 0) {
		cons_putstr0(cons, "VBE mode change failed, keeping current mode.\n");
	} else {
		sprintf(s, "resolution -> %dx%d\n", binfo->scrnx, binfo->scrny);
		cons_putstr0(cons, s);
	}
	cons_newline(cons);
	return;
}

void cmd_view(struct CONSOLE *cons, char *cmdline)
{
	char name[14];
	int i;
	for (i = 0; i < 13 && cmdline[5 + i] != 0 && cmdline[5 + i] != ' '; i++) {
		name[i] = cmdline[5 + i];
	}
	name[i] = 0;
	ui_open_view(name);
	cons_newline(cons);
	return;
}

void cmd_ntfs(struct CONSOLE *cons)
{
	char s[400];
	if (ntfs_mount(0) != 0) {
		cons_putstr0(cons, "no NTFS volume found on partition 2.\n\n");
		return;
	}
	ntfs_list(s, 380);
	cons_putstr0(cons, s);
	cons_newline(cons);
	return;
}

void cmd_ntfscat(struct CONSOLE *cons, char *cmdline)
{
	char name[32];
	unsigned char *p;
	int size, i;
	for (i = 0; i < 30 && cmdline[8 + i] != 0 && cmdline[8 + i] != ' '; i++) {
		name[i] = cmdline[8 + i];
	}
	name[i] = 0;
	p = ntfs_readfile(name, &size);
	if (p == 0) {
		cons_putstr0(cons, "file not found on NTFS.\n\n");
		return;
	}
	cons_putmem(cons, p, (size < 3000) ? size : 3000);
	cons_newline(cons);
	return;
}

void cmd_time(struct CONSOLE *cons)
{
	struct DATETIME dt;
	char s[80], d[12], t[12];
	time_now(&dt);
	dt_date_str(&dt, d);
	dt_time_str(&dt, t);
	sprintf(s, "%s %s  %s  %s\n\n", d, t, weekday_name(dt.wd), tz_name(tz_get()));
	cons_putstr0(cons, s);
	cons_newline(cons);
	return;
}

void cmd_part(struct CONSOLE *cons)
{
	struct PART *p;
	char s[96];
	int i, n;

	part_scan();
	n = part_count();
	sprintf(s, "disk %dMB, %d partition(s)\n", (int) (disk_sectors() * 512 / (1024 * 1024)), n);
	cons_putstr0(cons, s);
	for (i = 0; i < n; i++) {
		p = part_get(i);
		sprintf(s, " %d: type %02X  %dMB  LBA %d\n", i + 1, p->type,
			(int) (p->sectors * 512 / (1024 * 1024)), (int) p->lba);
		cons_putstr0(cons, s);
	}
	cons_newline(cons);
	return;
}

/* ================= debug:????????? ================= */
static int dbg_hexval(int c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

static void dbg_puthex(struct CONSOLE *cons, unsigned int v, int digits)
{
	char s[12];
	int i;
	for (i = digits - 1; i >= 0; i--) {
		s[i] = "0123456789abcdef"[v & 15];
		v = v >> 4;
	}
	s[digits] = 0;
	cons_putstr0(cons, s);
	return;
}

static void dbg_putdec(struct CONSOLE *cons, int v)
{
	char s[12];
	int i = 0, neg = 0;
	if (v < 0) {
		neg = 1;
		v = -v;
	}
	if (v == 0) {
		s[i++] = '0';
	}
	while (v > 0) {
		s[i++] = '0' + (v % 10);
		v = v / 10;
	}
	if (neg != 0) {
		s[i++] = '-';
	}
	while (i > 0) {
		i--;
		cons_putchar(cons, s[i], 1);
	}
	return;
}

void cmd_debug(struct CONSOLE *cons, char *arg)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct TASK *task;
	unsigned int addr = 0, n = 8, total;
	int i, k, v, got = 0;
	char *p = arg;

	if (p != 0) {
		while (*p == ' ') {
			p++;
		}
		if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
			p += 2;
		}
		while ((v = dbg_hexval(*p)) >= 0) {
			addr = addr * 16 + v;
			p++;
			got = 1;
		}
		while (*p == ' ') {
			p++;
		}
		if (*p >= '0' && *p <= '9') {
			n = 0;
			while (*p >= '0' && *p <= '9') {
				n = n * 10 + (*p - '0');
				p++;
			}
		}
	}
	if (got == 0) {
		/* ?? */
		cons_putstr0(cons, "--- kernel ---\n");
		cons_putstr0(cons, "bootinfo  = ");
		dbg_puthex(cons, ADR_BOOTINFO, 8);
		cons_putstr0(cons, "\nshtctl    = ");
		dbg_puthex(cons, (unsigned int) shtctl, 8);
		cons_putstr0(cons, "  layers=");
		dbg_putdec(cons, (shtctl != 0) ? shtctl->top : 0);
		cons_putstr0(cons, "\nsysfifo   = ");
		dbg_puthex(cons, *((int *) 0x0fec), 8);
		cons_putstr0(cons, "\nmemman    = ");
		dbg_puthex(cons, MEMMAN_ADDR, 8);
		total = memtotal_get();
		cons_putstr0(cons, "\nmem total = ");
		dbg_putdec(cons, (int) (total / 1024));
		cons_putstr0(cons, " KB   free = ");
		dbg_putdec(cons, memman_total(memman) / 1024);
		cons_putstr0(cons, " KB\n");
		cons_putstr0(cons, "--- tasks ---\n");
		for (i = 0; i < 16; i++) {
			task = &taskctl->tasks0[i];
			if (task != 0 && task->flags != 0) {
				cons_putstr0(cons, "  #");
				dbg_putdec(cons, i);
				cons_putstr0(cons, "  ");
				cons_putstr0(cons, task->name);
				cons_putstr0(cons, "  flags=");
				dbg_puthex(cons, task->flags, 4);
				cons_putstr0(cons, "  eip=");
				dbg_puthex(cons, task->tss.eip, 8);
				cons_putstr0(cons, "\n");
			}
		}
		cons_putstr0(cons, "usage: debug ADDR [LINES]   e.g. debug 0x270000 4\n\n");
		return;
	}
	if (n > 64) {
		n = 64;
	}
	/* hex dump:?? 16 ?? */
	for (k = 0; k < (int) n; k++) {
		unsigned char *q = (unsigned char *) addr;
		int base = k * 16;
		cons_putstr0(cons, "  ");
		dbg_puthex(cons, addr + base, 8);
		cons_putstr0(cons, "  ");
		for (i = 0; i < 16; i++) {
			dbg_puthex(cons, q[base + i], 2);
			cons_putstr0(cons, " ");
		}
		cons_putstr0(cons, " |");
		for (i = 0; i < 16; i++) {
			v = q[base + i];
			if (v >= 0x20 && v < 0x7f) {
				cons_putchar(cons, v, 1);
			} else {
				cons_putchar(cons, '.', 1);
			}
		}
		cons_putstr0(cons, "|\n");
	}
	cons_newline(cons);
	return;
}
/* ---------------- ??:play / beep / vol / mute ---------------- */
void cmd_play(struct CONSOLE *cons, char *cmdline)
{
	unsigned char *p;
	int size, i;
	char name[16];
	char msg[48];

	for (i = 0; i < 15 && cmdline[5 + i] != 0 && cmdline[5 + i] != ' '; i++) {
		name[i] = cmdline[5 + i];
	}
	name[i] = 0;
	if (name[0] == 0) {
		cons_putstr0(cons, "usage: play FILE.WAV\n\n");
		return;
	}
	p = f32_readname(name, &size);
	if (p == 0) {
		cons_putstr0(cons, "file not found.\n\n");
		return;
	}
	cons_putstr0(cons, "playing ");
	cons_putstr0(cons, name);
	cons_putstr0(cons, " ...\n");
	msg[0] = 0;
	if (sound_play_wav(p, size, msg, 47) != 0) {
		cons_putstr0(cons, "done.\n\n");
	} else {
		cons_putstr0(cons, msg);
		cons_putstr0(cons, "\n\n");
	}
	return;
}

void cmd_vol(struct CONSOLE *cons, char *cmdline)
{
	int v = 0, i, has = 0, k;
	char s[48];

	for (i = 3; cmdline[i] != 0; i++) {
		if (cmdline[i] >= '0' && cmdline[i] <= '9') {
			v = v * 10 + (cmdline[i] - '0');
			has = 1;
			if (v > 999) {
				v = 999;
			}
		}
	}
	if (has != 0) {
		sound_set_vol(v);
	}
	s[0] = 0;
	uicat(s, "volume: ");
	k = sound_get_vol();
	s[8] = '0' + (k / 100) % 10;
	/* ??????? sprintf ?? */
	{
		char n[8];
		int m = 0;
		if (k >= 100) {
			n[m] = '0' + (k / 100) % 10;
			m++;
		}
		if (k >= 10) {
			n[m] = '0' + (k / 10) % 10;
			m++;
		}
		n[m] = '0' + k % 10;
		m++;
		n[m] = 0;
		s[0] = 0;
		uicat(s, "volume = ");
		uicat(s, n);
		uicat(s, " %   mute = ");
		uicat(s, sound_get_mute() ? "on" : "off");
		uicat(s, "   sound card: ");
		uicat(s, sound_ready() ? "SB16 ready" : "not found");
	}
	cons_putstr0(cons, s);
	cons_putstr0(cons, "\n\n");
	return;
}
/* ---------------- ??:smb ?? / ftp ??? ---------------- */
void cmd_smb(struct CONSOLE *cons, char *cmdline)
{
	char host[64], share[32], file[64];
	char out[512];
	char msg[64];
	int i, j, k, r;

	file[0] = 0;
	/* ???????? */
	for (i = 0; i < 60 && cmdline[4 + i] != 0 && cmdline[4 + i] != ' '; i++) {
		host[i] = cmdline[4 + i];
	}
	host[i] = 0;
	if (host[0] == 0) {
		cons_putstr0(cons, "usage: smb HOST [SHARE] [FILE]\n\n");
		return;
	}
	/* ???????????? music */
	j = 4 + i + 1;
	for (i = 0; i < 30 && cmdline[j + i] != 0 && cmdline[j + i] != ' '; i++) {
		share[i] = cmdline[j + i];
	}
	share[i] = 0;
	if (share[0] == 0) {
		strcpy(share, "music");
	}
	/* ???????????????????????? */
	k = j + i + 1;
	for (i = 0; i < 62 && cmdline[k + i] != 0 && cmdline[k + i] != ' '; i++) {
		file[i] = cmdline[k + i];
	}
	file[i] = 0;
	cons_putstr0(cons, "SMB2 login ");
	cons_putstr0(cons, host);
	cons_putstr0(cons, "\\");
	cons_putstr0(cons, share);
	if (file[0] != 0) { cons_putstr0(cons, "\\"); cons_putstr0(cons, file); }
	cons_putstr0(cons, " ...\n");
	out[0] = 0;
	msg[0] = 0;
	r = smb2_login(host, "Home", "123456789@q.com-", share, file, 0, 0, out, 511, msg, 63);
	cons_putstr0(cons, out);
	if (r == 0) {
		cons_putstr0(cons, "  ");
		cons_putstr0(cons, msg);
		cons_putstr0(cons, "\n");
	}
	cons_newline(cons);
	return;
}

/* smbput HOST SHARE FILE TEXT...
 * ? SMB2 ? FILE_OVERWRITE_IF ?? FILE?????????? CLOSE?
 * share ??????????????? FILE ????TEXT ?????????? 200 ??? */
void cmd_smbput(struct CONSOLE *cons, char *cmdline)
{
	char host[64], share[32], file[64], text[200];
	char out[512], msg[64];
	int p, i, r, tl;

	host[0] = share[0] = file[0] = text[0] = 0;
	p = 7;					/* ?? "smbput " */
	for (i = 0; i < 60 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { host[i] = cmdline[p++]; }
	host[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 30 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { share[i] = cmdline[p++]; }
	share[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 60 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { file[i] = cmdline[p++]; }
	file[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 199 && cmdline[p] != 0; i++) { text[i] = cmdline[p++]; }
	text[i] = 0;
	tl = i;

	if (host[0] == 0 || share[0] == 0 || file[0] == 0 || text[0] == 0) {
		cons_putstr0(cons, "usage: smbput HOST SHARE FILE TEXT...\n\n");
		return;
	}
	cons_putstr0(cons, "SMB WRITE ");
	cons_putstr0(cons, host);
	cons_putstr0(cons, " ");
	cons_putstr0(cons, share);
	cons_putstr0(cons, "/");
	cons_putstr0(cons, file);
	cons_newline(cons);
	r = smb2_login(host, "Home", "123456789@q.com-", share, file, text, tl,
		       out, 511, msg, 63);
	cons_putstr0(cons, out);
	if (msg[0] != 0) {
		cons_putstr0(cons, "\n  msg: ");
		cons_putstr0(cons, msg);
	}
	if (r == 0) {
		cons_putstr0(cons, "\n  failed: see msg above");
	}
	cons_newline(cons);
	return;
}

/* smbputf HOST SHARE RFILE LFILE
 * ??????????? LFILE ?????????? RFILE?? 4KB ????
 * ??????????????????????????/?????? */
void cmd_smbputf(struct CONSOLE *cons, char *cmdline)
{
	char host[64], share[32], rfile[64], lfile[64];
	char out[512], msg[64];
	unsigned char *data;
	int p, i, r, size = 0, alloc;

	host[0] = share[0] = rfile[0] = lfile[0] = 0;
	p = 8;					/* ?? "smbputf " */
	for (i = 0; i < 60 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { host[i] = cmdline[p++]; }
	host[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 30 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { share[i] = cmdline[p++]; }
	share[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 60 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { rfile[i] = cmdline[p++]; }
	rfile[i] = 0;
	if (cmdline[p] == ' ') { p++; }
	for (i = 0; i < 60 && cmdline[p] != 0 && cmdline[p] != ' '; i++) { lfile[i] = cmdline[p++]; }
	lfile[i] = 0;

	if (host[0] == 0 || share[0] == 0 || rfile[0] == 0 || lfile[0] == 0) {
		cons_putstr0(cons, "usage: smbputf HOST SHARE RFILE LFILE\n\n");
		return;
	}
	data = f32_readname(lfile, &size);
	if (data == 0 || size <= 0) {
		cons_putstr0(cons, "local file not found or empty: ");
		cons_putstr0(cons, lfile);
		cons_putstr0(cons, "\n\n");
		return;
	}
	alloc = (size + 4095) & ~0xfff;
	if (size > 512 * 1024) {
		cons_putstr0(cons, "file too big (max 512KB)\n\n");
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) data, alloc);
		return;
	}
	cons_putstr0(cons, "SMB UPLOAD ");
	cons_putstr0(cons, host);
	cons_putstr0(cons, " ");
	cons_putstr0(cons, share);
	cons_putstr0(cons, "/");
	cons_putstr0(cons, rfile);
	cons_putstr0(cons, " <- ");
	cons_putstr0(cons, lfile);
	cons_newline(cons);
	out[0] = 0;
	msg[0] = 0;
	r = smb2_login(host, "Home", "123456789@q.com-", share, rfile, (char *) data, size,
		       out, 511, msg, 63);
	cons_putstr0(cons, out);
	if (msg[0] != 0) {
		cons_putstr0(cons, "\n  msg: ");
		cons_putstr0(cons, msg);
	}
	if (r == 0) {
		cons_putstr0(cons, "\n  failed: see msg above");
	}
	cons_newline(cons);
	memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) data, alloc);
	return;
}

void cmd_ftpget(struct CONSOLE *cons, char *cmdline)
{
	char host[64];
	char out[1024];
	char msg[64];
	int i, r;

	for (i = 0; i < 60 && cmdline[7 + i] != 0 && cmdline[7 + i] != ' '; i++) {
		host[i] = cmdline[7 + i];
	}
	host[i] = 0;
	if (host[0] == 0) {
		cons_putstr0(cons, "usage: ftpget HOST\n\n");
		return;
	}
	cons_putstr0(cons, "FTP LIST ");
	cons_putstr0(cons, host);
	cons_putstr0(cons, " ...\n");
	out[0] = 0;
	msg[0] = 0;
	r = ftp_list_dir(host, 0, out, 1023, msg, 63);
	if (r != 0) {
		cons_putstr0(cons, out);
		cons_putstr0(cons, "\n");
	}
	cons_putstr0(cons, msg);
	cons_putstr0(cons, "\n\n");
	return;
}


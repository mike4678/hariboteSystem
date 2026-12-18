#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.1 zh patch for haribote sources"""
import io
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HB = os.path.join(ROOT, "haribote")

FAIL = []


def patch(fname, pairs):
    path = os.path.join(HB, fname)
    with io.open(path, "r", encoding="latin-1", newline="") as f:
        src = f.read()
    src = src.replace("\r\n", "\n")
    for old, new in pairs:
        if old not in src:
            FAIL.append("%s: MISS -> %s" % (fname, old.strip().splitlines()[0][:70]))
            continue
        src = src.replace(old, new, 1)
    with io.open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write(src)


# ---------------- bootpack.c ----------------
boot = []

# 1. 启动画面消息支持中文
boot.append((
    '''	if (msg != 0) {
		vtext(v, w, bx, by + 26, COL8_c6c6c6, 1, msg);
	}''',
    '''	if (msg != 0) {
		if (cn_ready() != 0) {
			putcn8_asc(v, w, bx, by + 26, COL8_c6c6c6, msg);
		} else {
			vtext(v, w, bx, by + 26, COL8_c6c6c6, 1, msg);
		}
	}'''))

# 2. 桌面水印位置
boot.append((
    '	putfonts8_asc(buf, w, w - 10 - 8 * 8, h - 28 - 24, RGB6(0, 1, 3), "MyOS 2.0");',
    '	putfonts8_asc(buf, w, w - 16 - cn_strwidth("MyOS 2.0"), h - TASKBAR_H - 26, RGB6(0, 2, 4), "MyOS 2.0");'))

# 3. 任务栏：中文按钮 + 自适应宽度 + 中文运行时间
boot.append((
    '	static char *names[4] = { "Console", "Files", "Tasks", "Mode" };',
    '	static char *names[4] = { L_TB_CONS, L_TB_FILES, L_TB_TASKS, L_TB_MODE };'))
boot.append((
    '''		len = 0;
		while (names[i][len] != 0) len++;
		tb_btn[tb_nbtn].x0 = x;
		tb_btn[tb_nbtn].x1 = x + len * 8 + 18;
		tb_btn[tb_nbtn].id = ids[i];
		boxfill8(buf, w, COL8_6c6c6c, x, y0 + 4, tb_btn[tb_nbtn].x1, h - 6);
		boxfill8(buf, w, COL8_a0a0a0, x, y0 + 4, tb_btn[tb_nbtn].x1, y0 + 5);
		putfonts8_asc(buf, w, x + 9, y0 + 9, COL8_ffffff, names[i]);''',
    '''		len = cn_strwidth(names[i]);
		tb_btn[tb_nbtn].x0 = x;
		tb_btn[tb_nbtn].x1 = x + len + 18;
		tb_btn[tb_nbtn].id = ids[i];
		boxfill8(buf, w, COL8_6c6c6c, x, y0 + 3, tb_btn[tb_nbtn].x1, h - 4);
		boxfill8(buf, w, COL8_a0a0a0, x, y0 + 3, tb_btn[tb_nbtn].x1, y0 + 4);
		putcn8_asc(buf, w, x + 9, y0 + 6, COL8_ffffff, names[i]);'''))
boot.append((
    '''	/* 右侧信息 */
	s[0] = 'M'; s[1] = 'y'; s[2] = 'O'; s[3] = 'S'; s[4] = ' ';
	s[5] = '2'; s[6] = '.'; s[7] = '0'; s[8] = ' '; s[9] = ' ';
	s[10] = 'u'; s[11] = 'p'; s[12] = ' ';
	s[13] = '0' + uptime_10 / 600 % 10;
	s[14] = '0' + uptime_10 / 60 % 10;
	s[15] = ':';
	s[16] = '0' + uptime_10 / 10 % 6;
	s[17] = '0' + uptime_10 % 10;
	s[18] = 0;
	putfonts8_asc(buf, w, w - 19 * 8 - 10, y0 + 9, COL8_c6c6c6, s);''',
    '''	/* right side info: MyOS 2.0 uptime mm:ss */
	{
		char *pre = "MyOS 2.0 " L_UP " ";
		i = 0;
		while (pre[i] != 0) {
			s[i] = pre[i];
			i++;
		}
		s[i + 0] = '0' + uptime_10 / 600 % 10;
		s[i + 1] = '0' + uptime_10 / 60 % 10;
		s[i + 2] = ':';
		s[i + 3] = '0' + uptime_10 / 10 % 6;
		s[i + 4] = '0' + uptime_10 % 10;
		s[i + 5] = 0;
		putcn8_asc(buf, w, w - cn_strwidth(s) - 12, y0 + 6, COL8_c6c6c6, s);
	}'''))

# 4. 启动画面阶段：挂载后加载中文字库
boot.append((
    '''	splash_show(75, "Mounting FAT32 file system ...");
	splash_wait(18);''',
    '''	splash_show(75, "Mounting FAT32 file system ...");
	splash_wait(12);
	cn_init();
	splash_show(85, L_SPL6);
	splash_wait(14);
	splash_show(95, L_SPL7);
	splash_wait(10);'''))

# 5. 控制台窗口标题
boot.append((
    '	make_window8(buf, 480, 240, "console", 0);\n	buf_cons = buf;',
    '	make_window8(buf, 480, 240, L_WIN_CONS, 0);\n	buf_cons = buf;'))

# 6. E0 方向键：先吃掉 0xE0 前缀，再按扫描码分发，避免被当成数字键
boot.append((
    '''				if (256 <= i && i <= 511) { /* 键盘数据 */''',
    '''				if (i == 256 + 0xe0) {	/* extended key prefix (arrows) */
					key_e0 = 1;
					continue;
				}
				if (key_e0 != 0) {
					key_e0 = 0;
					if ((i == 256 + 0x48 || i == 256 + 0x50 ||
							i == 256 + 0x4b || i == 256 + 0x4d) &&
							key_win != 0 && (key_win->flags & 0x60) != 0 &&
							key_win->task != 0) {
						fifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));
					}
					continue;
				}
				if (256 <= i && i <= 511) { /* 键盘数据 */'''))
boot.append((
    '''				/* GUI 窗口：把方向键也送进去 */
				if (s[0] == 0 && key_win != 0 && (key_win->flags & 0x40) != 0 && key_win->task != 0) {
					if (i == 256 + 0x48 || i == 256 + 0x50 ||
							i == 256 + 0x4b || i == 256 + 0x4d) {
						fifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));
					}
				}
''',
    ''))
boot.append((
    '	int key_shift = 0, key_leds = (binfo->leds >> 4) & 7, keycmd_wait = -1;',
    '	int key_shift = 0, key_leds = (binfo->leds >> 4) & 7, keycmd_wait = -1, key_e0 = 0;'))

patch("bootpack.c", boot)

# ---------------- window.c ----------------
patch("window.c", [(
    '	putfonts8_asc(buf, xsize, 24, 4, tc, title);',
    '	putcn8_asc(buf, xsize, 24, 4, tc, title);')])

# ---------------- console.c ----------------
cons = []
cons.append((
    '		cons_putstr0(&cons, "MyOS 2.0  FAT32 boot disk  (GUI / PE32 / NTFS)\\n");',
    '		cons_putstr0(&cons, L_BOOT "\\n");'))
cons.append((
    '			cons_putstr0(&cons, "ATA master ok, FAT32 mounted\\n");',
    '			cons_putstr0(&cons, L_ATAOK "\\n");'))
cons.append((
    '			cons_putstr0(&cons, "FAT32 not mounted!\\n");',
    '			cons_putstr0(&cons, L_NOFAT "\\n");'))
cons.append((
    '		cons_putstr0(&cons, "help: dir df type write del files tasks view mode\\n");',
    '		cons_putstr0(&cons, L_HELP1 "\\n");\n\t\tcons_putstr0(&cons, L_HELP2 "\\n");\n\t\tcons_putstr0(&cons, L_HELP3 "\\n");'))
cons.append((
    '		cons_putstr0(&cons, "run: ");',
    '		cons_putstr0(&cons, L_RUN);'))
cons.append((
    '''	cons_putstr0(cons, "dir  df  type F  write F T  del F\\n");
	cons_putstr0(cons, "files tasks          - open GUI window\\n");
	cons_putstr0(cons, "view F               - text viewer\\n");
	cons_putstr0(cons, "mode 800 600         - change resolution\\n");
	cons_putstr0(cons, "X.EXE                - run PE32 program\\n");
	cons_putstr0(cons, "ntfs  ntfsdir  ntfscat F  - NTFS volume\\n");
	cons_putstr0(cons, "mem  cls  start A  ncst A  exit\\n");''',
    '''	cons_putstr0(cons, L_HELP1 "\\n");
	cons_putstr0(cons, L_HELP2 "\\n");
	cons_putstr0(cons, L_HELP3 "\\n");
	cons_putstr0(cons, "mem  cls  start A  ncst A  exit\\n");'''))
# 中英混排输出
cons.append((
    '''void cons_putstr0(struct CONSOLE *cons, char *s)
{
	for (; *s != 0; s++) {
		cons_putchar(cons, *s, 1);
	}
	return;
}''',
    '''void cons_putcn(struct CONSOLE *cons, int b1, int b2)
{
	char t[3];
	if (cons->cur_x > 8 + (CONS_W(cons) - 32)) {
		cons_newline(cons);
	}
	t[0] = b1;
	t[1] = b2;
	t[2] = 0;
	if (cons->sht != 0) {
		putcn8_asc_sht(cons->sht, cons->cur_x, cons->cur_y, COL8_FFFFFF, COL8_000000, t, 2);
	}
	cons->cur_x += 16;
	if (cons->cur_x > 8 + (CONS_W(cons) - 24)) {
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
}'''))
# 应用绘制中文
cons.append((
    '		putfonts8_asc(sht->buf, sht->bxsize, esi, edi, eax, (char *) ebp + ds_base);',
    '		putcn8_asc(sht->buf, sht->bxsize, esi, edi, eax, (char *) ebp + ds_base);'))
patch("console.c", cons)

# ---------------- ui.c ----------------
ui = []
ui.append((
    '	setname(task->name, title);',
    '	setname(task->name, "app");'))
# 文件管理器表头
ui.append((
    '''	boxfill8(sht->buf, sht->bxsize, COL8_3c3c3c, 8, 28, FM_W - 9, 42);
	putfonts8_asc_sht(sht, 12, 30, COL8_ffffff, COL8_3c3c3c, "NAME", 4);
	putfonts8_asc_sht(sht, 260, 30, COL8_ffffff, COL8_3c3c3c, "SIZE", 4);
	putfonts8_asc_sht(sht, 340, 30, COL8_ffffff, COL8_3c3c3c, "TYPE", 4);''',
    '''	boxfill8(sht->buf, sht->bxsize, COL8_3c3c3c, 8, 26, FM_W - 9, 44);
	putcn8_asc_sht(sht, 12, 28, COL8_ffffff, COL8_3c3c3c, L_FM_NAME, 0);
	putcn8_asc_sht(sht, 260, 28, COL8_ffffff, COL8_3c3c3c, L_FM_SIZE, 0);
	putcn8_asc_sht(sht, 340, 28, COL8_ffffff, COL8_3c3c3c, L_FM_TYPE, 0);'''))
# 文件管理器状态栏
ui.append((
    '	putfonts8_asc_sht(d->sht, 10, FM_H - 20, COL8_c6c6c6, COL8_3c3c3c, msg, 60);',
    '	putcn8_asc_sht(d->sht, 10, FM_H - 24, COL8_c6c6c6, COL8_3c3c3c, msg, 0);'))
ui.append((
    '	fm_statusbar(&d, "Up/Down  Enter=run  V=view  R=refresh  Esc=close");',
    '	fm_statusbar(&d, L_FM_KEYS);'))
ui.append((
    '	sht = gui_open((int) &fm_task, "Files - FAT32", FM_W, FM_H, 0, 0, &task);',
    '	sht = gui_open((int) &fm_task, L_WIN_FM, FM_W, FM_H, 0, 0, &task);'))
# 任务管理器表头
ui.append((
    '''	boxfill8(sht->buf, sht->bxsize, COL8_3c3c3c, 8, 28, TM_W - 9, 42);
	putfonts8_asc_sht(sht, 12, 30, COL8_ffffff, COL8_3c3c3c, "ID", 2);
	putfonts8_asc_sht(sht, 44, 30, COL8_ffffff, COL8_3c3c3c, "NAME", 4);
	putfonts8_asc_sht(sht, 164, 30, COL8_ffffff, COL8_3c3c3c, "LV", 2);
	putfonts8_asc_sht(sht, 204, 30, COL8_ffffff, COL8_3c3c3c, "PRI", 3);
	putfonts8_asc_sht(sht, 254, 30, COL8_ffffff, COL8_3c3c3c, "STATE", 5);
	putfonts8_asc_sht(sht, 344, 30, COL8_ffffff, COL8_3c3c3c, "TSS", 3);''',
    '''	boxfill8(sht->buf, sht->bxsize, COL8_3c3c3c, 8, 26, TM_W - 9, 44);
	putcn8_asc_sht(sht, 12, 28, COL8_ffffff, COL8_3c3c3c, L_TM_ID, 0);
	putcn8_asc_sht(sht, 44, 28, COL8_ffffff, COL8_3c3c3c, L_TM_NAME, 0);
	putcn8_asc_sht(sht, 164, 28, COL8_ffffff, COL8_3c3c3c, L_TM_LV, 0);
	putcn8_asc_sht(sht, 204, 28, COL8_ffffff, COL8_3c3c3c, L_TM_PRI, 0);
	putcn8_asc_sht(sht, 254, 28, COL8_ffffff, COL8_3c3c3c, L_TM_STATE, 0);
	putcn8_asc_sht(sht, 344, 28, COL8_ffffff, COL8_3c3c3c, L_TM_TSS, 0);'''))
# 任务状态文字
ui.append((
    '''		if (task->flags == 2) {
			putfonts8_asc_sht(sht, 254, y, COL8_00ff00, COL8_000000, "RUN ", 4);
		} else {
			putfonts8_asc_sht(sht, 254, y, COL8_ffff00, COL8_000000, "SLEEP", 5);
		}''',
    '''		if (task->flags == 2) {
			putcn8_asc_sht(sht, 254, y, COL8_00ff00, COL8_000000, L_TM_RUN, 0);
		} else {
			putcn8_asc_sht(sht, 254, y, COL8_ffff00, COL8_000000, L_TM_SLEEP, 0);
		}'''))
ui.append((
    '''	/* 底部：内存 */
	sprintf(s, "tasks %d   mem free %dKB / total %dMB   largest %dKB",
		n, memman_total(memman) / 1024, (int) (memtotal_get() / (1024 * 1024)),
		(int) (memman->maxfrees));
	putfonts8_asc_sht(sht, 10, TM_H - 20, COL8_c6c6c6, COL8_3c3c3c, s, 60);''',
    '''	/* 底部：内存 */
	sprintf(s, "tasks %d  free %dKB / %dMB", n, memman_total(memman) / 1024,
		(int) (memtotal_get() / (1024 * 1024)));
	putfonts8_asc_sht(sht, 10, TM_H - 22, COL8_c6c6c6, COL8_3c3c3c, s, 40);'''))
ui.append((
    '	gui_open((int) &tm_task, "Task Manager", TM_W, TM_H, 0, 0, &task);',
    '	gui_open((int) &tm_task, L_WIN_TM, TM_W, TM_H, 0, 0, &task);'))
ui.append((
    '	gui_open((int) &view_task, "View", VW_W, VW_H, 0, nm, &task);',
    '	gui_open((int) &view_task, L_WIN_VIEW, VW_W, VW_H, 0, nm, &task);'))
ui.append((
    '		putfonts8_asc_sht(sht, 20, 40, COL8_ff0000, COL8_000000, "file not found or too big", 24);',
    '		putcn8_asc_sht(sht, 20, 40, COL8_ff0000, COL8_000000, L_VIEW_NF, 0);'))
patch("ui.c", ui)

# ---------------- bootpack.h ----------------
with io.open(os.path.join(HB, "bootpack.h"), "r", encoding="latin-1") as f:
    h = f.read()
if "lang.h" not in h:
    h = h.replace('#include "bootpack.h"', '#include "bootpack.h"')
    h = h + '\n#include "lang.h"\n'
if "putcn8_asc" not in h:
    h += '''
/* cn.c : CJK bitmap font */
extern unsigned char *cn_font;
void cn_init(void);
int cn_ready(void);
int cn_is_lead(unsigned char c);
int cn_strwidth(char *s);
int putcn8_asc(unsigned char *buf, int xsize, int x, int y, int col, char *s);
void putcn8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l);
void cons_putcn(struct CONSOLE *cons, int b1, int b2);
'''
with io.open(os.path.join(HB, "bootpack.h"), "w", encoding="latin-1", newline="\n") as f:
    f.write(h)

# ---------------- Makefile ----------------
with io.open(os.path.join(HB, "Makefile"), "r", encoding="latin-1") as f:
    mk = f.read()
if "cn.obj" not in mk:
    mk = mk.replace("ui.obj pe.obj ntfs.obj", "ui.obj pe.obj ntfs.obj cn.obj")
with io.open(os.path.join(HB, "Makefile"), "w", encoding="latin-1", newline="") as f:
    f.write(mk)

print("patched")
for m in FAIL:
    print("WARN", m)
sys.exit(0 if not FAIL else 1)


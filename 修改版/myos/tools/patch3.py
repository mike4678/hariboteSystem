#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.3 补丁：任务管理器中文化（任务名/类型/底部内存信息）。"""
import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def rw(path, pairs):
    p = os.path.join(ROOT, path)
    s = io.open(p, encoding="utf-8").read()
    for old, new in pairs:
        if old not in s:
            print("MISS", path, repr(old[:50]))
            continue
        s = s.replace(old, new, 1)
        print("HIT ", path, repr(old[:40]))
    tmp = p + ".tmp"
    io.open(tmp, "w", encoding="utf-8", newline="\n").write(s)
    os.replace(tmp, p)


# 1. 语言表
rw("tools/mklang.py", [(
    '    "TM_TSS": "栈",',
    '    "TM_TSS": "类型",\n'
    '    "TM_TSK": "任务",\n'
    '    "TM_FREE": "空闲",\n'
    '    "TM_TOTAL": "总内存",\n'
    '    "C_KERNEL": "内核",\n'
    '    "C_TASK": "任务",\n'
    '    "C_CONS": "控制台",\n'
    '    "C_APP": "程序",',
)])

# 2. ui.c 辅助函数
rw("haribote/ui.c", [(
    '''int uilower(int c)''',
    '''void uicat(char *d, char *s)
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

int uilower(int c)''',
)])

# 3. 任务名与类型列
rw("haribote/ui.c", [(
    '''		uipad(nm, task->name, 12);
		putfonts8_asc_sht(sht, 44, y, COL8_ffffff, COL8_000000, nm, 12);''',
    '''		(void) nm;
		putcn8_asc_sht(sht, 44, y, COL8_ffffff, COL8_000000, tm_name(task->name), 0);''',
), (
    '''		if (task->tss.ss0 != 0) {
			putfonts8_asc_sht(sht, 344, y, COL8_00ffff, COL8_000000, "app", 3);
		} else {
			putfonts8_asc_sht(sht, 344, y, COL8_808080, COL8_000000, "sys", 3);
		}''',
    '''		putcn8_asc_sht(sht, 340, y, (task->tss.ss0 != 0) ? COL8_00ffff : COL8_808080,
			COL8_000000, tm_name(task->name), 0);''',
)])

# 4. 底部信息中文化
rw("haribote/ui.c", [(
    '''	sprintf(s, "tasks %d   mem free %dKB / total %dMB   largest %dKB",
		n, memman_total(memman) / 1024, (int) (memtotal_get() / (1024 * 1024)),
		(int) (memman->maxfrees));
	putfonts8_asc_sht(sht, 10, TM_H - 20, COL8_c6c6c6, COL8_3c3c3c, s, 60);''',
    '''	s[0] = 0;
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
	putcn8_asc_sht(sht, 10, TM_H - 20, COL8_c6c6c6, COL8_3c3c3c, s, 0);''',
)])

print("done")

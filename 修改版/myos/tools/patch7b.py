# -*- coding: utf-8 -*-
"""v7 patch B: bootpack.c 任务栏 / 开始菜单 / 桌面图标 / 窗口动作 / 关机"""
import io
import os

P = r'E:\OSDev\myos\haribote\bootpack.c'
s = io.open(P, encoding='latin-1', newline='').read()
N0 = len(s)


def once(t):
    assert s.count(t) == 1, ('NOT UNIQUE', t[:70], s.count(t))


def func_span(text, sig):
    i = text.index(sig)
    b = text.index('{', i)
    depth = 0
    k = b
    while True:
        c = text[k]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                break
        k += 1
    return i, k + 1


# ---------- 1. 任务栏按钮表扩容 ----------
key = 'struct TBTN {\n\tint x0, x1, id;\n};\nstatic struct TBTN tb_btn[8];'
once(key)
s = s.replace(key,
              'struct TBTN {\n\tint x0, x1, id;\n\tstruct SHEET *sht;\n};\n'
              'static struct TBTN tb_btn[32];', 1)

key = 'static struct SHEET *sht_back_g = 0;'
once(key)
s = s.replace(key, key + '\nstatic struct SHEET *key_win_g = 0;\nstatic struct SHEET *sht_mouse_g = 0;', 1)

# ---------- 2. 桌面图标 9 -> 10 ----------
key = '#define DI_N\t9'
once(key)
s = s.replace(key, '#define DI_N\t10', 1)

key = '\t{ 128, 280, 8 }\t\t/* \xcd\xf8\xc2\xe7 */\n};'
if s.count(key) != 1:
    # 注释字节可能不同，改用宽松锚点
    i = s.index('\t{ 128, 280, 8 }')
    j = s.index('\n};', i)
    s = s[:i] + '\t{ 128, 280, 8 },\t/* net */\n\t{ 128, 368, 10 }\t/* registry */' + s[j + 1:]
else:
    s = s.replace(key,
                  '\t{ 128, 280, 8 },\t/* net */\n\t{ 128, 368, 10 }\t/* registry */\n};', 1)

key = '\tif (id == 9) return L_DI_PAINT;\n'
once(key)
s = s.replace(key, key + '\tif (id == 10) return L_DI_REG;\n', 1)

# dicon_icon：在 id==9 分支后追加 id==10
key = '\t} else if (id == 9) {\t\t/* '
i = s.index(key)
b = s.index('{', i)
depth = 0
k = b
while True:
    c = s[k]
    if c == '{':
        depth += 1
    elif c == '}':
        depth -= 1
        if depth == 0:
            break
    k += 1
reg_icon = (
    ' else if (id == 10) {\t\t/* registry */\n'
    '\t\tboxfill8(buf, w, COL8_000000, x + 2, y + 3, x + 29, y + 28);\n'
    '\t\tboxfill8(buf, w, COL8_ffffff, x + 3, y + 4, x + 28, y + 27);\n'
    '\t\tboxfill8(buf, w, COL8_000080, x + 3, y + 4, x + 28, y + 9);\n'
    '\t\tboxfill8(buf, w, COL8_ffffff, x + 5, y + 6, x + 15, y + 7);\n'
    '\t\tboxfill8(buf, w, COL8_c6c6c6, x + 6, y + 13, x + 10, y + 14);\n'
    '\t\tboxfill8(buf, w, COL8_0080ff, x + 13, y + 13, x + 25, y + 14);\n'
    '\t\tboxfill8(buf, w, COL8_c6c6c6, x + 6, y + 18, x + 10, y + 19);\n'
    '\t\tboxfill8(buf, w, COL8_0080ff, x + 13, y + 18, x + 25, y + 19);\n'
    '\t\tboxfill8(buf, w, COL8_c6c6c6, x + 6, y + 23, x + 10, y + 24);\n'
    '\t\tboxfill8(buf, w, COL8_0080ff, x + 13, y + 23, x + 22, y + 24);\n'
    '\t}'
)
s = s[:k + 1] + reg_icon + s[k + 1:]

# ---------- 3. 水印 ----------
s = s.replace('"MyOS 2.0");', '"MyOS 7.0");')
s = s.replace('cn_strwidth("MyOS 2.0")', 'cn_strwidth("MyOS 7.0")')

# ---------- 4. 开始菜单 11 -> 13 ----------
key = '#define SM_N\t11'
once(key)
s = s.replace(key, '#define SM_N\t13', 1)

i, k = func_span(s, 'static char *sm_label(int i)\n{')
sm_label_new = (
    'static char *sm_label(int i)\n'
    '{\n'
    '\tswitch (i) {\n'
    '\tcase 1: return L_TB_CONS;\n'
    '\tcase 2: return L_TB_FILES;\n'
    '\tcase 3: return L_TB_TASKS;\n'
    '\tcase 4: return L_DI_DISK;\n'
    '\tcase 5: return L_DI_CP;\n'
    '\tcase 6: return L_DI_DEV;\n'
    '\tcase 7: return L_DI_TIME;\n'
    '\tcase 8: return L_SM_LANG;\n'
    '\tcase 9: return L_SM_MODE;\n'
    '\tcase 10: return L_SM_NET;\n'
    '\tcase 12: return L_SM_ABOUT;\n'
    '\tcase 13: return L_SM_SHUT;\n'
    '\t}\n'
    '\treturn L_DI_PAINT;\n'
    '}'
)
s = s[:i] + sm_label_new + s[k:]

i, k = func_span(s, 'static void sm_draw(void)\n{')
sm_draw_new = (
    'static void sm_draw(void)\n'
    '{\n'
    '\tunsigned char *buf = sm_sht->buf;\n'
    '\tint i, y;\n'
    '\n'
    '\tboxfill8(buf, SM_W, COL8_ffffff, 0, 0, SM_W - 1, SM_H - 1);\n'
    '\tboxfill8(buf, SM_W, COL8_000080, 0, 0, SM_W - 1, SM_HEAD - 1);\n'
    '\tboxfill8(buf, SM_W, COL8_0080ff, 8, 8, 15, 15);\n'
    '\tboxfill8(buf, SM_W, COL8_00ffff, 17, 8, 24, 15);\n'
    '\tboxfill8(buf, SM_W, COL8_00ff00, 8, 17, 15, 24);\n'
    '\tboxfill8(buf, SM_W, COL8_ffff00, 17, 17, 24, 24);\n'
    '\tputcn8_asc(buf, SM_W, 32, 7, COL8_ffffff, L_SM_VER);\n'
    '\n'
    '\tfor (i = 1; i <= SM_N; i++) {\n'
    '\t\ty = SM_HEAD + (i - 1) * SM_IH;\n'
    '\t\tif (i == SM_N) {\n'
    '\t\t\tboxfill8(buf, SM_W, COL8_848484, 8, y + 1, SM_W - 9, y + 1);\n'
    '\t\t\tboxfill8(buf, SM_W, COL8_ffffff, 8, y + 2, SM_W - 9, y + 2);\n'
    '\t\t}\n'
    '\t\tboxfill8(buf, SM_W, COL8_c6c6c6, 8, y + 5, 23, y + 20);\n'
    '\t\tboxfill8(buf, SM_W, COL8_ffffff, 9, y + 6, 22, y + 19);\n'
    '\t\tif (i == SM_N) {\n'
    '\t\t\tboxfill8(buf, SM_W, COL8_ff0000, 11, y + 8, 20, y + 17);\n'
    '\t\t\tputcn8_asc(buf, SM_W, 32, y + 5, COL8_ff0000, sm_label(i));\n'
    '\t\t} else {\n'
    '\t\t\tboxfill8(buf, SM_W, COL8_0080ff, 11, y + 8, 20, y + 17);\n'
    '\t\t\tputcn8_asc(buf, SM_W, 32, y + 5, COL8_000000, sm_label(i));\n'
    '\t\t}\n'
    '\t}\n'
    '\tboxfill8(buf, SM_W, COL8_848484, 0, 0, SM_W - 1, 0);\n'
    '\tboxfill8(buf, SM_W, COL8_848484, 0, 0, 0, SM_H - 1);\n'
    '\tboxfill8(buf, SM_W, COL8_000000, SM_W - 2, 2, SM_W - 1, SM_H - 1);\n'
    '\tboxfill8(buf, SM_W, COL8_000000, 2, SM_H - 2, SM_W - 1, SM_H - 1);\n'
    '\treturn;\n'
    '}'
)
s = s[:i] + sm_draw_new + s[k:]

i, k = func_span(s, 'static void sm_action(int i)\n{')
old = s[i:k]
j = old.rindex('\t} else if (i == 11) {')
tail = (
    '\t} else if (i == 11) {\n'
    '\t\tui_open_paint();\n'
    '\t} else if (i == 12) {\n'
    '\t\tui_open_about();\n'
    '\t} else if (i == 13) {\n'
    '\t\tkernel_shutdown();\n'
    '\t}\n'
    '\treturn;\n'
    '}'
)
# 把从 "} else if (i == 11) {" 到函数结尾整体替换
s = s[:i] + old[:j] + tail + s[k:]

# ---------- 5. 桌面图标动作 + 新增函数 ----------
i, k = func_span(s, 'static void desktop_action(int id)\n{')
old = s[i:k]
j = old.rindex('\t} else if (id == 9) {')
tail = (
    '\t} else if (id == 9) {\n'
    '\t\tui_open_paint();\n'
    '\t} else if (id == 10) {\n'
    '\t\tui_open_registry();\n'
    '\t}\n'
    '\treturn;\n'
    '}'
)
newfuncs = (
    '\n\n'
    '/* ---- window maximize / restore (GUI windows only) ---- */\n'
    'static void gui_toggle_max(struct SHEET *sht)\n'
    '{\n'
    '\tstruct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;\n'
    '\tstruct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;\n'
    '\tint nw, nh;\n'
    '\tunsigned char *nb;\n'
    '\n'
    '\tif ((sht->flags & 0x40) == 0) {\n'
    '\t\treturn;\n'
    '\t}\n'
    '\tif (sht->maxed != 0) {\n'
    '\t\tnw = sht->norm_w;\n'
    '\t\tnh = sht->norm_h;\n'
    '\t} else {\n'
    '\t\tsht->norm_w = sht->bxsize;\n'
    '\t\tsht->norm_h = sht->bysize;\n'
    '\t\tsht->norm_x = sht->vx0;\n'
    '\t\tsht->norm_y = sht->vy0;\n'
    '\t\tnw = binfo->scrnx;\n'
    '\t\tnh = binfo->scrny - TASKBAR_H;\n'
    '\t}\n'
    '\tnb = (unsigned char *) memman_alloc_4k(memman, nw * nh);\n'
    '\tmemman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize);\n'
    '\tsht->buf = nb;\n'
    '\tsheet_setbuf(sht, nb, nw, nh, -1);\n'
    '\tsht->maxed = (sht->maxed != 0) ? 0 : 1;\n'
    '\tif (sht->maxed != 0) {\n'
    '\t\tsheet_slide(sht, 0, 0);\n'
    '\t} else {\n'
    '\t\tsheet_slide(sht, sht->norm_x, sht->norm_y);\n'
    '\t}\n'
    '\tmake_window8(sht->buf, sht->bxsize, sht->bysize, sht->title, 1);\n'
    '\tsheet_updown(sht, shtctl_g->top);\n'
    '\tif (sht_mouse_g != 0) {\n'
    '\t\tsheet_updown(sht_mouse_g, shtctl_g->top);\n'
    '\t}\n'
    '\tif (sht->task != 0) {\n'
    '\t\tsht->task->win_w = sht->bxsize;\n'
    '\t\tsht->task->win_h = sht->bysize;\n'
    '\t\tfifo32_put(&sht->task->fifo, 0x2003);\n'
    '\t}\n'
    '\tsheet_refresh(sht, 0, 0, sht->bxsize, sht->bysize);\n'
    '\treturn;\n'
    '}\n'
    '\n'
    '/* ---- desktop right-click menu ---- */\n'
    'static void desktop_menu(int mx, int my)\n'
    '{\n'
    '\tstatic char *items[8];\n'
    '\tstatic int ids[8];\n'
    '\tint n = 0;\n'
    '\n'
    '\titems[n] = L_MN_REFRESH;\tids[n] = 1; n++;\n'
    '\titems[n] = L_TB_FILES;\t\tids[n] = 2; n++;\n'
    '\titems[n] = L_TB_CONS;\t\tids[n] = 3; n++;\n'
    '\titems[n] = L_MN_PAINT;\t\tids[n] = 4; n++;\n'
    '\titems[n] = L_MN_TASKS;\t\tids[n] = 5; n++;\n'
    '\titems[n] = L_MN_DISPLAY;\tids[n] = 6; n++;\n'
    '\titems[n] = L_MN_ABOUT;\t\tids[n] = 7; n++;\n'
    '\titems[n] = L_MN_SHUT;\t\tids[n] = 8; n++;\n'
    '\tmenu_pop(mx, my, items, ids, n, 0);\n'
    '\treturn;\n'
    '}\n'
    '\n'
    'void desktop_menu_action(int id)\n'
    '{\n'
    '\tstruct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;\n'
    '\tstruct SHEET *c;\n'
    '\n'
    '\tif (id == 1) {\n'
    '\t\tdesktop_draw();\n'
    '\t\tsheet_refresh(sht_back_g, 0, 0, binfo->scrnx, binfo->scrny);\n'
    '\t\ttaskbar_draw();\n'
    '\t} else if (id == 2) {\n'
    '\t\tui_open_files();\n'
    '\t} else if (id == 3) {\n'
    '\t\tc = open_console(shtctl_g, memtotal_g);\n'
    '\t\tsetname(c->task->name, "console");\n'
    '\t\tsheet_slide(c, 160, 80);\n'
    '\t\tsheet_updown(c, shtctl_g->top + 1);\n'
    '\t\tfifo32_put((struct FIFO32 *) *((int *) 0x0fec), 5000 + (int) (c - shtctl_g->sheets0));\n'
    '\t} else if (id == 4) {\n'
    '\t\tui_open_paint();\n'
    '\t} else if (id == 5) {\n'
    '\t\tui_open_tasks();\n'
    '\t} else if (id == 6) {\n'
    '\t\tui_open_panel();\n'
    '\t} else if (id == 7) {\n'
    '\t\tui_open_about();\n'
    '\t} else if (id == 8) {\n'
    '\t\tkernel_shutdown();\n'
    '\t}\n'
    '\treturn;\n'
    '}\n'
    '\n'
    '/* ---- shutdown ---- */\n'
    'void kernel_shutdown(void)\n'
    '{\n'
    '\tstruct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;\n'
    '\tint w = binfo->scrnx, h = binfo->scrny, t0;\n'
    '\n'
    '\tio_cli();\n'
    '\tboxfill8(binfo->vram, w, COL8_000000, 0, 0, w - 1, h - 1);\n'
    '\tputcn8_asc(binfo->vram, w, w / 2 - 80, h / 2 - 16, COL8_ffffff, L_SHUT_MSG);\n'
    '\tputcn8_asc(binfo->vram, w, w / 2 - 60, h / 2 + 12, COL8_c6c6c6, L_SHUT_BYE);\n'
    '\tt0 = tick10_g;\n'
    '\twhile (tick10_g - t0 < 120) {\n'
    '\t\tio_sti();\n'
    '\t\tio_hlt();\n'
    '\t}\n'
    '\tio_cli();\n'
    '\tio_out16(0x604, 0x2000);\t/* QEMU ACPI PM1a */\n'
    '\tio_out16(0xb004, 0x2000);\t/* old QEMU / Bochs */\n'
    '\tio_out16(0x8900, 0x0001);\t/* Bochs debug shutdown */\n'
    '\tfor (;;) {\n'
    '\t\tio_hlt();\n'
    '\t}\n'
    '\treturn;\n'
    '}'
)
s = s[:i] + old[:j] + tail + newfuncs + s[k:]

# ---------- 6. taskbar_draw / taskbar_click ----------
i, k = func_span(s, 'void taskbar_draw(void)\n{')
ts = (
    'static void title_set(struct SHEET *sht, char *t)\n'
    '{\n'
    '\tint i;\n'
    '\tfor (i = 0; t[i] != 0 && i < 27; i++) {\n'
    '\t\tsht->title[i] = t[i];\n'
    '\t}\n'
    '\tsht->title[i] = 0;\n'
    '\treturn;\n'
    '}\n'
    '\n'
)
tb_new = (
    'void taskbar_draw(void)\n'
    '{\n'
    '\tstruct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;\n'
    '\tunsigned char *buf = sht_back_g->buf;\n'
    '\tint w = binfo->scrnx, h = binfo->scrny;\n'
    '\tint y0 = h - TASKBAR_H;\n'
    '\tint i, x, len, bx1;\n'
    '\tchar *t;\n'
    '\n'
    '\tvfill(buf, w, 0, y0, w - 1, h - 1, COL8_3c3c3c);\n'
    '\tvfill(buf, w, 0, y0, w - 1, y0 + 1, COL8_848484);\n'
    '\tvfill(buf, w, 0, h - 1, w - 1, h - 1, COL8_000000);\n'
    '\n'
    '\ttb_nbtn = 0;\n'
    '\t/* start button */\n'
    '\ttb_btn[0].x0 = 4;\n'
    '\ttb_btn[0].x1 = 72;\n'
    '\ttb_btn[0].id = 10;\n'
    '\ttb_btn[0].sht = 0;\n'
    '\tboxfill8(buf, w, RGB6(0, 4, 1), 4, y0 + 3, 72, h - 4);\n'
    '\tboxfill8(buf, w, RGB6(0, 5, 2), 5, y0 + 4, 71, y0 + 4);\n'
    '\tboxfill8(buf, w, RGB6(0, 2, 0), 5, h - 5, 71, h - 5);\n'
    '\tboxfill8(buf, w, COL8_0080ff, 10, y0 + 8, 15, y0 + 13);\n'
    '\tboxfill8(buf, w, COL8_00ffff, 17, y0 + 8, 22, y0 + 13);\n'
    '\tboxfill8(buf, w, COL8_ffff00, 10, y0 + 15, 15, y0 + 20);\n'
    '\tboxfill8(buf, w, COL8_00ff00, 17, y0 + 15, 22, y0 + 20);\n'
    '\tputcn8_asc(buf, w, 28, y0 + 6, COL8_ffffff, L_TB_START);\n'
    '\ttb_nbtn = 1;\n'
    '\n'
    '\t/* one button per open window */\n'
    '\tx = 80;\n'
    '\tif (shtctl_g != 0) {\n'
    '\t\tfor (i = 1; i <= shtctl_g->top && tb_nbtn < 30; i++) {\n'
    '\t\t\tstruct SHEET *s = shtctl_g->sheets[i];\n'
    '\t\t\tif (s == 0) {\n'
    '\t\t\t\tcontinue;\n'
    '\t\t\t}\n'
    '\t\t\tif ((s->flags & 0x60) == 0) {\n'
    '\t\t\t\tcontinue;\n'
    '\t\t\t}\n'
    '\t\t\tt = s->title;\n'
    '\t\t\tif (t[0] == 0) {\n'
    '\t\t\t\tt = ((s->flags & 0x20) != 0) ? L_WIN_CONS : L_TB_FILES;\n'
    '\t\t\t}\n'
    '\t\t\tlen = cn_strwidth(t) + 20;\n'
    '\t\t\tif (len > 150) {\n'
    '\t\t\t\tlen = 150;\n'
    '\t\t\t}\n'
    '\t\t\tif (x + len > w - 124) {\n'
    '\t\t\t\tbreak;\n'
    '\t\t\t}\n'
    '\t\t\tbx1 = x + len;\n'
    '\t\t\tboxfill8(buf, w, COL8_6c6c6c, x, y0 + 3, bx1, h - 4);\n'
    '\t\t\tboxfill8(buf, w, COL8_a0a0a0, x, y0 + 3, bx1, y0 + 4);\n'
    '\t\t\tif (s->height < 0) {\n'
    '\t\t\t\tputcn8_asc(buf, w, x + 9, y0 + 6, COL8_848484, t);\n'
    '\t\t\t} else if (s == key_win_g) {\n'
    '\t\t\t\tboxfill8(buf, w, COL8_000080, x, y0 + 3, x + 2, h - 4);\n'
    '\t\t\t\tputcn8_asc(buf, w, x + 9, y0 + 6, COL8_ffffff, t);\n'
    '\t\t\t} else {\n'
    '\t\t\t\tputcn8_asc(buf, w, x + 9, y0 + 6, COL8_c6c6c6, t);\n'
    '\t\t\t}\n'
    '\t\t\ttb_btn[tb_nbtn].x0 = x;\n'
    '\t\t\ttb_btn[tb_nbtn].x1 = bx1;\n'
    '\t\t\ttb_btn[tb_nbtn].id = 100 + (int) (s - shtctl_g->sheets0);\n'
    '\t\t\ttb_btn[tb_nbtn].sht = s;\n'
    '\t\t\ttb_nbtn++;\n'
    '\t\t\tx = bx1 + 4;\n'
    '\t\t}\n'
    '\t}\n'
    '\n'
    '\t/* clock at right */\n'
    '\ttimebar_draw();\n'
    '\tsheet_refresh(sht_back_g, 0, y0, w, h);\n'
    '\treturn;\n'
    '}'
)
s = s[:i] + ts + tb_new + s[k:]

i, k = func_span(s, 'static void taskbar_click(int mx, int my)\n{')
tc_new = (
    'static void taskbar_click(int mx, int my)\n'
    '{\n'
    '\tstruct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;\n'
    '\tstruct SHEET *s;\n'
    '\tint i;\n'
    '\n'
    '\tif (my < binfo->scrny - TASKBAR_H) {\n'
    '\t\treturn;\n'
    '\t}\n'
    '\tfor (i = 0; i < tb_nbtn; i++) {\n'
    '\t\tif (tb_btn[i].x0 <= mx && mx <= tb_btn[i].x1) {\n'
    '\t\t\tif (tb_btn[i].id == 10) {\n'
    '\t\t\t\tif (sm_vis != 0) {\n'
    '\t\t\t\t\tsm_close();\n'
    '\t\t\t\t} else {\n'
    '\t\t\t\t\tsm_open();\n'
    '\t\t\t\t}\n'
    '\t\t\t} else if (tb_btn[i].id == 20) {\n'
    '\t\t\t\tui_open_time();\n'
    '\t\t\t} else if (tb_btn[i].id >= 100) {\n'
    '\t\t\t\ts = tb_btn[i].sht;\n'
    '\t\t\t\tif (s == 0) {\n'
    '\t\t\t\t\treturn;\n'
    '\t\t\t\t}\n'
    '\t\t\t\tif (s->height < 0) {\n'
    '\t\t\t\t\tsheet_updown(s, shtctl_g->top);\n'
    '\t\t\t\t\tif (sht_mouse_g != 0) {\n'
    '\t\t\t\t\t\tsheet_updown(sht_mouse_g, shtctl_g->top);\n'
    '\t\t\t\t\t}\n'
    '\t\t\t\t\tfifo32_put((struct FIFO32 *) *((int *) 0x0fec),\n'
    '\t\t\t\t\t\t5000 + (int) (s - shtctl_g->sheets0));\n'
    '\t\t\t\t} else if (s == key_win_g) {\n'
    '\t\t\t\t\tsheet_updown(s, -1);\n'
    '\t\t\t\t} else {\n'
    '\t\t\t\t\tfifo32_put((struct FIFO32 *) *((int *) 0x0fec),\n'
    '\t\t\t\t\t\t5000 + (int) (s - shtctl_g->sheets0));\n'
    '\t\t\t\t}\n'
    '\t\t\t\ttaskbar_draw();\n'
    '\t\t\t}\n'
    '\t\t\treturn;\n'
    '\t\t}\n'
    '\t}\n'
    '\treturn;\n'
    '}'
)
s = s[:i] + tc_new + s[k:]

# ---------- 7. keywin off/on ----------
key = ('void keywin_off(struct SHEET *key_win)\n{\n'
       '\tkey_win->flags &= ~0x200;\n'
       '\tchange_wtitle8(key_win, 0);\n')
once(key)
s = s.replace(key, key + '\tif (key_win_g == key_win) {\n\t\tkey_win_g = 0;\n\t}\n', 1)

key = ('void keywin_on(struct SHEET *key_win)\n{\n'
       '\tkey_win->flags |= 0x200;\n')
once(key)
s = s.replace(key, key + '\tkey_win_g = key_win;\n', 1)

# ---------- 8. 鼠标层 / 注册表初始化 / 控制台标题 ----------
key = '\tsheet_setbuf(sht_mouse, buf_mouse, 16, 16, 99);\n'
once(key)
s = s.replace(key, key + '\tsht_mouse_g = sht_mouse;\n', 1)

key = '\tcn_init();\n'
once(key)
s = s.replace(key, '\tcn_init();\n\treg_init();\n', 1)

key = '\tsht->task = open_constask(sht, memtotal);\n\tsht->flags |= 0x20;\n'
once(key)
s = s.replace(key, key + '\ttitle_set(sht, L_WIN_CONS);\n', 1)

key = '\tsht->task = open_constask_cmd(sht, memtotal_g, c);\n\tsht->flags |= 0x20;\n'
once(key)
s = s.replace(key, key + '\ttitle_set(sht, L_WIN_CONS);\n', 1)

# ---------- 原子写入 ----------
tmp = P + '.new'
io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
os.replace(tmp, P)
print('bootpack.c patched', N0, '->', len(s))

# -*- coding: utf-8 -*-
"""v7 patch A: bootpack.c 鼠标/窗口按钮/右键菜单接线 + ui.c 任务栏刷新"""
import io

P = r'E:\OSDev\myos\haribote\bootpack.c'
s = io.open(P, encoding='latin-1', newline='').read()


def once(t):
    assert s.count(t) == 1, (t[:60], s.count(t))


# ---------- A. 右键菜单 ----------
anchor = 'if ((mdec.btn & 0x01) != 0) {'
once(anchor)
i = s.index(anchor)
ls = s.rfind('\n', 0, i) + 1
ind = s[ls:i]
rblk = (
    'if ((mdec.btn & 0x02) != 0) {\n'
    + ind + '\tif (rbtn_down == 0) {\n'
    + ind + '\t\tint hit = 0;\n'
    + ind + '\t\trbtn_down = 1;\n'
    + ind + '\t\tif (menu_visible() != 0) {\n'
    + ind + '\t\t\tmenu_pick(mx, my);\n'
    + ind + '\t\t} else if (sm_vis != 0) {\n'
    + ind + '\t\t\tsm_close();\n'
    + ind + '\t\t} else if (my < binfo->scrny - TASKBAR_H) {\n'
    + ind + '\t\t\tfor (j = shtctl->top; j > 0; j--) {\n'
    + ind + '\t\t\t\tsht = shtctl->sheets[j];\n'
    + ind + '\t\t\t\tif (sht == sht_mouse) {\n'
    + ind + '\t\t\t\t\tcontinue;\n'
    + ind + '\t\t\t\t}\n'
    + ind + '\t\t\t\tx = mx - sht->vx0;\n'
    + ind + '\t\t\t\ty = my - sht->vy0;\n'
    + ind + '\t\t\t\tif (0 <= x && x < sht->bxsize && 0 <= y && y < sht->bysize) {\n'
    + ind + '\t\t\t\t\tif (sht->buf[y * sht->bxsize + x] != sht->col_inv) {\n'
    + ind + '\t\t\t\t\t\thit = 1;\n'
    + ind + '\t\t\t\t\t\tif ((sht->flags & 0x40) != 0 && sht->task != 0) {\n'
    + ind + '\t\t\t\t\t\t\tio_cli();\n'
    + ind + '\t\t\t\t\t\t\tfifo32_put(&sht->task->fifo, 0x2004);\n'
    + ind + '\t\t\t\t\t\t\tfifo32_put(&sht->task->fifo, x);\n'
    + ind + '\t\t\t\t\t\t\tfifo32_put(&sht->task->fifo, y);\n'
    + ind + '\t\t\t\t\t\t\tio_sti();\n'
    + ind + '\t\t\t\t\t\t}\n'
    + ind + '\t\t\t\t\t\tbreak;\n'
    + ind + '\t\t\t\t\t}\n'
    + ind + '\t\t\t\t}\n'
    + ind + '\t\t\t}\n'
    + ind + '\t\t\tif (hit == 0) {\n'
    + ind + '\t\t\t\tdesktop_menu(mx, my);\n'
    + ind + '\t\t\t}\n'
    + ind + '\t\t}\n'
    + ind + '\t}\n'
    + ind + '} else {\n'
    + ind + '\trbtn_down = 0;\n'
    + ind + '}\n'
    + ind
)
s = s[:i] + rblk + s[i:]

# ---------- B. 左键时先处理弹出菜单 ----------
i0 = s.index('btn_down = 1;\n') + len('btn_down = 1;\n')
j = s.index('mmx = -1;', i0)
ls = s.rfind('\n', 0, j) + 1
ind2 = s[ls:j]
k = s.index('if (sm_vis != 0) {', j)
menu_int = (
    'if (menu_visible() != 0) {\n'
    + ind2 + '\tmenu_pick(mx, my);\n'
    + ind2 + '} else '
)
s = s[:k] + menu_int + s[k:]

# ---------- C. 三个标题栏按钮 ----------
key = 'if (sht->bxsize - 21 <= x && x < sht->bxsize - 5 && 5 <= y && y < 19) {'
once(key)
i = s.index(key)
ls = s.rfind('\n', 0, i) + 1
ind = s[ls:i]
b0 = s.index('{', i)
depth = 0
k = b0
while True:
    if s[k] == '{':
        depth += 1
    elif s[k] == '}':
        depth -= 1
        if depth == 0:
            break
    k += 1
old = s[i:k + 1]
inner = old[old.index('{') + 1:old.rindex('}')].strip('\n')
# 去掉 inner 末尾缩进
inner = inner.rstrip()
new = (
    'if (5 <= y && y < 19 && sht->bxsize - 51 <= x && x < sht->bxsize - 5) {\n'
    + ind + '\tif (x >= sht->bxsize - 36) {\n'
    + ind + '\t\t/* maximize / restore */\n'
    + ind + '\t\tgui_toggle_max(sht);\n'
    + ind + '\t} else if (x >= sht->bxsize - 21) {\n'
    + inner + '\n'
    + ind + '\t} else {\n'
    + ind + '\t\t/* minimize */\n'
    + ind + '\t\tsheet_updown(sht, -1);\n'
    + ind + '\t\ttaskbar_draw();\n'
    + ind + '\t}\n'
    + ind + '}'
)
s = s[:i] + new + s[k + 1:]

# ---------- D. GUI 点击转发：排除三按钮区域 ----------
key = '!(sht->bxsize - 21 <= x && x < sht->bxsize - 5 && 5 <= y && y < 19)'
once(key)
s = s.replace(key, '!(5 <= y && y < 19 && sht->bxsize - 51 <= x)', 1)

# ---------- E. title_set + 控制台标题 ----------
anchor = 'void taskbar_draw(void)\n{'
once(anchor)
ts = (
    'static void title_set(struct SHEET *sht, char *t)\n'
    '{\n'
    '\tint i;\n'
    '\tfor (i = 0; t[i] != 0 && i < 27; i++) {\n'
    '\t\tsht->title[i] = t[i];\n'
    '\t}\n'
    '\tsht->title[i] = 0;\n'
    '\treturn;\n'
    '}\n\n'
)
s = s.replace(anchor, ts + anchor, 1)

key = '\tsht->task = open_constask(sht, memtotal);\n\tsht->flags |= 0x20;\n'
once(key)
s = s.replace(key, '\tsht->task = open_constask(sht, memtotal);\n\t'
              'sht->flags |= 0x20;\n\ttitle_set(sht, L_WIN_CONS);\n', 1)

key = '\tsht->task = open_constask_cmd(sht, memtotal_g, c);\n\tsht->flags |= 0x20;\n'
once(key)
s = s.replace(key, '\tsht->task = open_constask_cmd(sht, memtotal_g, c);\n\t'
              'sht->flags |= 0x20;\n\ttitle_set(sht, L_WIN_CONS);\n', 1)

# ---------- F. 记录鼠标图层 + 注册表初始化 ----------
key = '\tsheet_setbuf(sht_mouse, buf_mouse, 16, 16, 99);\n'
once(key)
s = s.replace(key, key + '\tsht_mouse_g = sht_mouse;\n', 1)

key = '\tcn_init();\n'
once(key)
s = s.replace(key, '\tcn_init();\n\treg_init();\n', 1)

io.open(P, 'w', encoding='latin-1', newline='').write(s)
print('bootpack.c patched, size', len(s))

# ---------- G. ui.c: 打开窗口后刷新任务栏 ----------
P2 = r'E:\OSDev\myos\haribote\ui.c'
u = io.open(P2, encoding='latin-1', newline='').read()
key = '\tsheet_updown(sht, shtctl->top + 1);\n'
assert u.count(key) >= 1
i = u.index(key)
u = u[:i] + key + '\ttaskbar_draw();\n' + u[i + len(key):]
io.open(P2, 'w', encoding='latin-1', newline='').write(u)
print('ui.c patched, size', len(u))


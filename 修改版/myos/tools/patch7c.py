# -*- coding: utf-8 -*-
"""v7 patch C: mouse loop (right-click menu / 3 title buttons / menu intercept) + ui.c refresh"""
import io
import os

P = r'E:\OSDev\myos\haribote\bootpack.c'
s = io.open(P, encoding='latin-1', newline='').read()
N0 = len(s)


def once(t):
    assert s.count(t) == 1, ('NOT UNIQUE', t[:70], s.count(t))


# ---------- 0. rbtn_down ----------
key = 'int j, x, y, mmx = -1, mmy = -1, mmx2 = 0, btn_down = 0;'
once(key)
s = s.replace(key, 'int j, x, y, mmx = -1, mmy = -1, mmx2 = 0, btn_down = 0, rbtn_down = 0;', 1)

# ---------- A. right-click block before left-click ----------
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

# ---------- B. intercept popup menu on left button ----------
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

# ---------- C. three title-bar buttons ----------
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
inner = old[old.index('{') + 1:old.rindex('}')].strip('\n').rstrip()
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

# ---------- D. GUI click forwarding: exclude 3 buttons ----------
key = '!(sht->bxsize - 21 <= x && x < sht->bxsize - 5 && 5 <= y && y < 19)'
once(key)
s = s.replace(key, '!(5 <= y && y < 19 && sht->bxsize - 51 <= x)', 1)

tmp = P + '.new'
io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
os.replace(tmp, P)
print('bootpack.c mouse patched', N0, '->', len(s))

# ---------- E. ui.c: refresh taskbar after opening a window ----------
P2 = r'E:\OSDev\myos\haribote\ui.c'
u = io.open(P2, encoding='latin-1', newline='').read()
if '\ttaskbar_draw();\n' not in u:
    key = '\tsheet_updown(sht, shtctl->top + 1);\n'
    assert u.count(key) >= 1
    i = u.index(key)
    u = u[:i] + key + '\ttaskbar_draw();\n' + u[i + len(key):]
    tmp = P2 + '.new'
    io.open(tmp, 'w', encoding='latin-1', newline='').write(u)
    os.replace(tmp, P2)
    print('ui.c patched')
else:
    print('ui.c already patched')

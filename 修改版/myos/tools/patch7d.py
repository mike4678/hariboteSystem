# -*- coding: utf-8 -*-
"""v7 patch D: 0x2003 redraw hooks, taskbar refresh on focus, menu under cursor, paint no-max"""
import io
import os

# ---------- ui2.c : every window task redraws itself on 0x2003 ----------
P = r'E:\OSDev\myos\haribote\ui2.c'
s = io.open(P, encoding='latin-1', newline='').read()
n = 0
pos = 0
if 'msg == 0x2003' in s:
    print('ui2.c: already patched')
    pos = len(s)
while True:
    i = s.find('msg == U2_LANG) {', pos)
    if i < 0:
        break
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
    body = s[b:k]
    ls = s.rfind('\n', 0, i) + 1
    ind = s[ls:i]
    # the closing brace line indentation
    ls2 = s.rfind('\n', 0, k) + 1
    ind2 = s[ls2:k]
    # last draw call inside the block
    call = None
    for line in body.split('\n'):
        t = line.strip()
        if '_draw(' in t and t.endswith(';'):
            call = t
    if call is None or 'paint_canvas' in body:
        pos = k + 1
        continue
    ins = (' else if (msg == 0x2003) {\n'
           + ind2 + '\t\t' + call + '\n'
           + ind2 + '}')
    s = s[:k + 1] + ins + s[k + 1:]
    pos = k + 1 + len(ins)
    n += 1
tmp = P + '.new'
io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
os.replace(tmp, P)
print('ui2.c: %d redraw hooks added' % n)

# ---------- bootpack.c ----------
P = r'E:\OSDev\myos\haribote\bootpack.c'
s = io.open(P, encoding='latin-1', newline='').read()

key = ('\tif (sht->maxed != 0) {\n'
       '\t\tnw = sht->norm_w;\n')
assert s.count(key) == 1, s.count(key)
s = s.replace(key,
              '\tif ((sht->flags & 0x400) != 0) {\n'
              '\t\treturn;\t\t\t/* window declares itself not maximizable */\n'
              '\t}\n' + key, 1)

i = s.index('sheet_updown(sht2, shtctl->top);')
ls = s.rfind('\n', 0, i) + 1
ind = s[ls:i]
j = s.index('\n', i)
if 'taskbar_draw' not in s[j:j + 40]:
    s = s[:j] + '\n' + ind + 'taskbar_draw();' + s[j:]

tmp = P + '.new'
io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
os.replace(tmp, P)
print('bootpack.c ok')

# ---------- menu.c : keep the cursor above the popup ----------
P = r'E:\OSDev\myos\haribote\menu.c'
s = io.open(P, encoding='latin-1', newline='').read()
key = '\tsheet_updown(mn_sht, shtctl->top + 1);\n'
assert s.count(key) == 1
s = s.replace(key,
              '\tif (shtctl->top >= 2) {\n'
              '\t\tsheet_updown(mn_sht, shtctl->top - 1);\t/* keep cursor on top */\n'
              '\t} else {\n'
              '\t\tsheet_updown(mn_sht, shtctl->top);\n'
              '\t}\n', 1)
tmp = P + '.new'
io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
os.replace(tmp, P)
print('menu.c ok')

# ---------- ui.c : paint window is not maximizable ----------
P = r'E:\OSDev\myos\haribote\ui.c'
s = io.open(P, encoding='latin-1', newline='').read()
key = ('void ui_open_paint(void)\n{\n'
       '\tstruct TASK *task;\n'
       '\tgui_open((int) &paint_task, L_WIN_PAINT, PW_W, PW_H, 0, 0, &task);\n')
if s.count(key) == 1:
    s = s.replace(key,
                  'void ui_open_paint(void)\n{\n'
                  '\tstruct TASK *task;\n'
                  '\tstruct SHEET *sht;\n'
                  '\tsht = gui_open((int) &paint_task, L_WIN_PAINT, PW_W, PW_H, 0, 0, &task);\n'
                  '\tsht->flags |= 0x400;\n', 1)
    tmp = P + '.new'
    io.open(tmp, 'w', encoding='latin-1', newline='').write(s)
    os.replace(tmp, P)
    print('ui.c paint ok')
else:
    print('ui.c: ui_open_paint not in ui.c (%d)' % s.count(key))

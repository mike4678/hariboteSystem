import io, re

p = r'E:\OSDev\myos\haribote\ui2.c'
s = io.open(p, 'r', encoding='utf-8').read()


def cut(s, sig):
    i = s.find(sig)
    if i < 0:
        return s, False
    # 回退到行首
    ls = s.rfind('\n', 0, i) + 1
    # 找到函数体起始 '{'
    b = s.find('{', i)
    depth = 0
    j = b
    while j < len(s):
        c = s[j]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                break
        j += 1
    e = s.find('\n', j) + 1
    return s[:ls] + s[e:], True


for sig in ['static void ab_draw(struct SHEET *sht)', 'void about_task(struct SHEET *sht', 'void ui_open_about(void)']:
    s, ok = cut(s, sig)
    print(sig, ok)

io.open(p, 'w', encoding='utf-8').write(s)

mk = r'E:\OSDev\myos\haribote\Makefile'
b = io.open(mk, 'rb').read()
if b'about.obj' not in b:
    b = b.replace(b'pci.obj drvreg.obj', b'pci.obj drvreg.obj about.obj', 1)
io.open(mk, 'wb').write(b)
print('makefile ok')

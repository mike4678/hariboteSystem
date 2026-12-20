# -*- coding: utf-8 -*-
import io, re

ROOT = r"E:\OSDev\myos\haribote"

def rd(n):
    with io.open(ROOT + "\\" + n, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()

def wr(n, s):
    with io.open(ROOT + "\\" + n, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(s)

def sx(s, pat, rep, name):
    new, n = re.subn(pat, rep, s, count=1, flags=re.S)
    if n != 1:
        print("MISS " + name)
    return new

g = rd("graphic.c")
g = sx(g, r"for \(y = y0; y <= y1; y\+\+\)[ \t]*\{[^}]*?vram\[y \* xsize \+ x\] = c;[ \t]*\n[ \t]*\}",
       "for (y = y0; y <= y1; y++) {\n\t\tunsigned int *row = (unsigned int *) (vram + (y * xsize + x0) * 4);\n\t\tfor (x = 0; x <= x1 - x0; x++)\n\t\t\trow[x] = (unsigned int) c;\n\t}", "boxfill body")
g = sx(g, r"if \(cursor\[y\]\[x\] == '\*'\) \{[ \t]*\n[ \t]*mouse\[y \* 16 \+ x\] = COL8_000000;",
       "if (cursor[y][x] == '*') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_000000;", "cur star")
g = sx(g, r"if \(cursor\[y\]\[x\] == 'O'\) \{[ \t]*\n[ \t]*mouse\[y \* 16 \+ x\] = COL8_FFFFFF;",
       "if (cursor[y][x] == 'O') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_FFFFFF;", "cur O")
g = sx(g, r"if \(cursor\[y\]\[x\] == '\.'\) \{[ \t]*\n[ \t]*mouse\[y \* 16 \+ x\] = bc;",
       "if (cursor[y][x] == '.') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = (unsigned int) bc;", "cur dot")
wr("graphic.c", g)

c = rd("cn.c")
c = sx(c, r"buf\[o \+ j \* xsize \+ k\] = col;", "((unsigned int *) buf)[o + j * xsize + k] = (unsigned int) col;", "cn w1")
c = sx(c, r"buf\[o \+ j \* xsize \+ 8 \+ k\] = col;", "((unsigned int *) buf)[o + j * xsize + 8 + k] = (unsigned int) col;", "cn w2")
wr("cn.c", c)

k = rd("console.c")
k = sx(k, r"sht->buf\[sht->bxsize \* edi \+ esi\] = eax;", "((unsigned int *) sht->buf)[sht->bxsize * edi + esi] = (unsigned int) eax;", "cons eax")
k = sx(k, r"sht->buf\[\(y >> 10\) \* sht->bxsize \+ \(x >> 10\)\] = col;", "((unsigned int *) sht->buf)[(y >> 10) * sht->bxsize + (x >> 10)] = (unsigned int) col;", "cons col")
wr("console.c", k)
print("done2")

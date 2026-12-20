# -*- coding: utf-8 -*-
import io, re

P = r"E:\OSDev\myos\haribote\graphic.c"
with io.open(P, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
    g = f.read()

def sx(s, pat, rep, name):
    new, n = re.subn(pat, rep, s, count=1, flags=re.S)
    if n != 1:
        print("MISS " + name)
    return new

nl = r"\r?\n"
g = sx(g, r"for \(y = y0; y <= y1; y\+\+\)[ \t]*\{" + nl + r"[ \t]*for \(x = x0; x <= x1; x\+\+\)" + nl + r"[ \t]*vram\[y \* xsize \+ x\] = c;" + nl + r"[ \t]*\}",
       "for (y = y0; y <= y1; y++) {" + nl + "\t\tunsigned int *row = (unsigned int *) (vram + (y * xsize + x0) * 4);" + nl + "\t\tfor (x = 0; x <= x1 - x0; x++)" + nl + "\t\t\trow[x] = (unsigned int) c;" + nl + "\t}", "boxfill body")
g = sx(g, r"if \(cursor\[y\]\[x\] == '\*'\) \{" + nl + r"[ \t]*mouse\[y \* 16 \+ x\] = COL8_000000;",
       "if (cursor[y][x] == '*') {" + nl + "\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_000000;", "star")
g = sx(g, r"if \(cursor\[y\]\[x\] == 'O'\) \{" + nl + r"[ \t]*mouse\[y \* 16 \+ x\] = COL8_FFFFFF;",
       "if (cursor[y][x] == 'O') {" + nl + "\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_FFFFFF;", "O")
g = sx(g, r"if \(cursor\[y\]\[x\] == '\.'\) \{" + nl + r"[ \t]*mouse\[y \* 16 \+ x\] = bc;",
       "if (cursor[y][x] == '.') {" + nl + "\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = (unsigned int) bc;", "dot")

with io.open(P, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
    f.write(g)
print("done3")

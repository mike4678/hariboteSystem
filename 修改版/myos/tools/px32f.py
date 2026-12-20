# -*- coding: utf-8 -*-
import io, re

R = r"E:\OSDev\myos\haribote\\"

def rd(n):
    with io.open(R + n, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()

def wr(n, s):
    with io.open(R + n, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(s)

def fn_replace(s, head, new, name):
    pat = re.escape(head) + r".*?\r?\n\}\r?\n"
    out, n = re.subn(pat, new, s, count=1, flags=re.S)
    if n != 1:
        print("MISS " + name)
    return out

new_pf = """void putfont8(char *vram, int xsize, int x, int y, int c, char *font)
{
\tint i;
\tunsigned int *p, cc;
\tchar d;
\tcc = (unsigned int) c;
\tfor (i = 0; i < 16; i++) {
\t\tp = (unsigned int *) (vram + ((y + i) * xsize + x) * 4);
\t\td = font[i];
\t\tif ((d & 0x80) != 0) { p[0] = cc; }
\t\tif ((d & 0x40) != 0) { p[1] = cc; }
\t\tif ((d & 0x20) != 0) { p[2] = cc; }
\t\tif ((d & 0x10) != 0) { p[3] = cc; }
\t\tif ((d & 0x08) != 0) { p[4] = cc; }
\t\tif ((d & 0x04) != 0) { p[5] = cc; }
\t\tif ((d & 0x02) != 0) { p[6] = cc; }
\t\tif ((d & 0x01) != 0) { p[7] = cc; }
\t}
\treturn;
}
"""

new_pb = """void putblock8_8(char *vram, int vxsize, int pxsize,
\tint pysize, int px0, int py0, char *buf, int bxsize)
{
\tint x, y;
\tunsigned int *d, *s;
\tfor (y = 0; y < pysize; y++) {
\t\td = (unsigned int *) (vram + ((py0 + y) * vxsize + px0) * 4);
\t\ts = (unsigned int *) (buf + (y * bxsize) * 4);
\t\tfor (x = 0; x < pxsize; x++) {
\t\t\td[x] = s[x];
\t\t}
\t}
\treturn;
}
"""

g = rd("graphic.c")
g = fn_replace(g, "void putfont8(char *vram, int xsize, int x, int y, char c, char *font)", new_pf.replace("\n", "\r\n" if "\r\n" in g else "\n"), "putfont8")
g = fn_replace(g, "void putblock8_8(char *vram, int vxsize, int pxsize,", new_pb.replace("\n", "\r\n" if "\r\n" in g else "\n"), "putblock8")
wr("graphic.c", g)

h = rd("bootpack.h")
h = h.replace("void boxfill8(unsigned char *vram, int xsize, unsigned char c, int x0, int y0, int x1, int y1);",
              "void boxfill8(unsigned char *vram, int xsize, int c, int x0, int y0, int x1, int y1);")
h = h.replace("void putfont8(char *vram, int xsize, int x, int y, char c, char *font);",
              "void putfont8(char *vram, int xsize, int x, int y, int c, char *font);")
h = h.replace("void putfonts8_asc(char *vram, int xsize, int x, int y, char c, unsigned char *s);",
              "void putfonts8_asc(char *vram, int xsize, int x, int y, int c, unsigned char *s);")
wr("bootpack.h", h)

w = rd("window.c")
w = w.replace("\tchar c;\n", "\tint c;\n")
w = w.replace("\tchar c, tc_new, tbc_new, tc_old, tbc_old, *buf = sht->buf;",
              "\tint c, tc_new, tbc_new, tc_old, tbc_old;\n\tchar *buf = sht->buf;")
wr("window.c", w)
print("ok")

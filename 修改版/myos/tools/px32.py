# -*- coding: utf-8 -*-
"""把绘制层从 8bpp 调色板切换到 32bpp XRGB（一次性质检脚本）"""
import io, re, sys

ROOT = r"E:\OSDev\myos\haribote"

def rd(n):
    with io.open(ROOT + "\\" + n, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()

def wr(n, s):
    with io.open(ROOT + "\\" + n, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(s)

def sub1(s, pat, rep, name):
    new, n = re.subn(pat, rep, s, count=1, flags=re.S)
    if n != 1:
        print("MISS %s : %s" % (name, pat[:60]))
    return new

# ---------------- graphic.c ----------------
g = rd("graphic.c")
g = sub1(g, r"void boxfill8\(unsigned char \*vram, int xsize, unsigned char c,",
         "void boxfill8(unsigned char *vram, int xsize, int c,", "boxfill sig")
g = sub1(g, r"\tfor \(y = y0; y <= y1; y\+\+\) \{\n\t\tfor \(x = x0; x <= x1; x\+\+\)\n\t\t\tvram\[y \* xsize \+ x\] = c;\n\t\}",
         "\tfor (y = y0; y <= y1; y++) {\n\t\tunsigned int *row = (unsigned int *) (vram + (y * xsize + x0) * 4);\n\t\tfor (x = 0; x <= x1 - x0; x++)\n\t\t\trow[x] = (unsigned int) c;\n\t}", "boxfill body")

new_putfont8 = """void putfont8(char *vram, int xsize, int x, int y, int c, char *font)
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
g = re.sub(r"void putfont8\(char \*vram, int xsize, int x, int y, char c, char \*font\).*?\n\}\n",
           new_putfont8, g, count=1, flags=re.S)
g = sub1(g, r"void putfonts8_asc\(char \*vram, int xsize, int x, int y, char c, unsigned char \*s\)",
         "void putfonts8_asc(char *vram, int xsize, int x, int y, int c, unsigned char *s)", "putascii sig")
g = sub1(g, r"void init_mouse_cursor8\(char \*mouse, char bc\)", "void init_mouse_cursor8(char *mouse, int bc)", "cursor sig")
g = sub1(g, r"\t\t\tif \(cursor\[y\]\[x\] == '\*'\) \{\n\t\t\t\tmouse\[y \* 16 \+ x\] = COL8_000000;",
         "\t\t\tif (cursor[y][x] == '*') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_000000;", "cur star")
g = sub1(g, r"\t\t\tif \(cursor\[y\]\[x\] == 'O'\) \{\n\t\t\t\tmouse\[y \* 16 \+ x\] = COL8_FFFFFF;",
         "\t\t\tif (cursor[y][x] == 'O') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = COL8_FFFFFF;", "cur O")
g = sub1(g, r"\t\t\tif \(cursor\[y\]\[x\] == '\.'\) \{\n\t\t\t\tmouse\[y \* 16 \+ x\] = bc;",
         "\t\t\tif (cursor[y][x] == '.') {\n\t\t\t\t((unsigned int *) mouse)[y * 16 + x] = (unsigned int) bc;", "cur dot")
new_block = """void putblock8_8(char *vram, int vxsize, int pxsize,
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
g = re.sub(r"void putblock8_8\(char \*vram, int vxsize, int pxsize,.*?\n\}\n", new_block, g, count=1, flags=re.S)
wr("graphic.c", g)

# ---------------- gdi.c ----------------
d = rd("gdi.c")
d = sub1(d, r"\treturn 16 \+ \(r / 51\) \+ \(g / 51\) \* 6 \+ \(b / 51\) \* 36;",
         "\treturn 0xFF000000 | (r << 16) | (g << 8) | b;", "gdi_rgb")
d = sub1(d, r"static void gdi_unrgb\(int c, int \*pr, int \*pg, int \*pb\)\n\{\n\tint i;\n\n\tif \(c < 16\) \{\n\t\t\*pr = 0;\n\t\t\*pg = 0;\n\t\t\*pb = 0;\n\t\treturn;\n\t\}\n\ti = c - 16;\n\t\*pr = \(i % 6\) \* 51;\n\t\*pg = \(\(i / 6\) % 6\) \* 51;\n\t\*pb = \(i / 36\) \* 51;\n\treturn;\n\}",
         "static void gdi_unrgb(int c, int *pr, int *pg, int *pb)\n{\n\t*pr = (c >> 16) & 0xff;\n\t*pg = (c >> 8) & 0xff;\n\t*pb = c & 0xff;\n\treturn;\n}", "gdi_unrgb")
d = sub1(d, r"\tif \(dc->xor != 0\) \{\n\t\ts->buf\[wy \* s->bxsize \+ wx\] \^= \(unsigned char\) dc->pen;\n\t\} else \{\n\t\ts->buf\[wy \* s->bxsize \+ wx\] = \(unsigned char\) dc->pen;\n\t\}",
         "\tif (dc->xor != 0) {\n\t\t((unsigned int *) s->buf)[wy * s->bxsize + wx] ^= (unsigned int) dc->pen;\n\t} else {\n\t\t((unsigned int *) s->buf)[wy * s->bxsize + wx] = (unsigned int) dc->pen;\n\t}", "gdi_pset")
d = sub1(d, r"\t\tif \(dc->xor != 0\) \{\n\t\t\ts->buf\[wy \* s->bxsize \+ wx\] \^= \(unsigned char\) dc->pen;\n\t\t\} else \{\n\t\t\ts->buf\[wy \* s->bxsize \+ wx\] = \(unsigned char\) dc->pen;\n\t\t\}",
         "\t\tif (dc->xor != 0) {\n\t\t\t((unsigned int *) s->buf)[wy * s->bxsize + wx] ^= (unsigned int) dc->pen;\n\t\t} else {\n\t\t\t((unsigned int *) s->buf)[wy * s->bxsize + wx] = (unsigned int) dc->pen;\n\t\t}", "gdi_hline")
d = sub1(d, r"void gdi_blit\(struct GDIDC \*dc, int x, int y, unsigned char \*src, int sw, int sh, int transparent\)\n\{\n\tint i, j, c;\n\n\tfor \(j = 0; j < sh; j\+\+\) \{\n\t\tfor \(i = 0; i < sw; i\+\+\) \{\n\t\t\tc = src\[j \* sw \+ i\];",
         "void gdi_blit(struct GDIDC *dc, int x, int y, unsigned char *src, int sw, int sh, int transparent)\n{\n\tint i, j;\n\tunsigned int c;\n\n\tfor (j = 0; j < sh; j++) {\n\t\tfor (i = 0; i < sw; i++) {\n\t\t\tc = ((unsigned int *) src)[j * sw + i];", "gdi_blit")
d = sub1(d, r"\t\t\tif \(transparent >= 0 && c == transparent\) \{",
         "\t\t\tif (transparent >= 0 && (int) c == transparent) {", "gdi_blit tr")
d = sub1(d, r"\t\t\tdc->pen = c;", "\t\t\tdc->pen = (int) c;", "gdi_blit pen")
wr("gdi.c", d)

# ---------------- cn.c ----------------
c = rd("cn.c")
c = sub1(c, r"\t\t\t\t\to = \(y \* xsize\) \+ x \+ w;", "\t\t\t\t\to = (y * xsize) + x + w;", "cn o")
c = sub1(c, r"\t\t\t\t\t\t\t\tbuf\[o \+ j \* xsize \+ k\] = col;", "\t\t\t\t\t\t\t\t((unsigned int *) buf)[o + j * xsize + k] = (unsigned int) col;", "cn w1")
c = sub1(c, r"\t\t\t\t\t\t\t\tbuf\[o \+ j \* xsize \+ 8 \+ k\] = col;", "\t\t\t\t\t\t\t\t((unsigned int *) buf)[o + j * xsize + 8 + k] = (unsigned int) col;", "cn w2")
wr("cn.c", c)

# ---------------- font.c ----------------
f = rd("font.c")
f = sub1(f, r"\tbuf\[x \+ y \* xsize\] = \(unsigned char\) col;", "\t((unsigned int *) buf)[x + y * xsize] = (unsigned int) col;", "font putpix")
wr("font.c", f)

# ---------------- window.c / console.c / bootpack.c 的零散像素写 ----------------
def px(name, pat, rep):
    s = rd(name)
    s = sub1(s, pat, rep, name)
    wr(name, s)

px("window.c", r"\t\tbuf\[\(y1 - t\) \* xsize \+ \(x1 - t\)\] = COL8_FFFFFF;", "\t\t((unsigned int *) buf)[(y1 - t) * xsize + (x1 - t)] = COL8_FFFFFF;")
px("window.c", r"\t\tbuf\[\(y1 - t \+ 1\) \* xsize \+ \(x1 - t\)\] = COL8_848484;", "\t\t((unsigned int *) buf)[(y1 - t + 1) * xsize + (x1 - t)] = COL8_848484;")
px("window.c", r"\t\tbuf\[\(y0 \+ y\) \* xsize \+ \(x0 \+ x\)\] = c;", "\t\t((unsigned int *) buf)[(y0 + y) * xsize + (x0 + x)] = (unsigned int) c;")
px("window.c", r"\t\tbuf\[y \* xsize \+ x\] = c;", "\t\t((unsigned int *) buf)[y * xsize + x] = (unsigned int) c;")

px("console.c", r"\t\t\t\t\tsheet->buf\[x \+ y \* sheet->bxsize\] = sheet->buf\[x \+ \(y \+ 16\) \* sheet->bxsize\];",
   "\t\t\t\t\t((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = ((unsigned int *) sheet->buf)[x + (y + 16) * sheet->bxsize];")
px("console.c", r"\t\t\t\t\tsheet->buf\[x \+ y \* sheet->bxsize\] = COL8_000000;",
   "\t\t\t\t\t((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = COL8_000000;")
px("console.c", r"\t\t\tsheet->buf\[x \+ y \* sheet->bxsize\] = COL8_000000;",
   "\t\t\t((unsigned int *) sheet->buf)[x + y * sheet->bxsize] = COL8_000000;")
px("console.c", r"\t\t\t\tsht->buf\[sht->bxsize \* edi \+ esi\] = eax;",
   "\t\t\t\t((unsigned int *) sht->buf)[sht->bxsize * edi + esi] = (unsigned int) eax;")
px("console.c", r"\t\t\t\tsht->buf\[\(y >> 10\) \* sht->bxsize \+ \(x >> 10\)\] = col;",
   "\t\t\t\t((unsigned int *) sht->buf)[(y >> 10) * sht->bxsize + (x >> 10)] = (unsigned int) col;")

px("bootpack.c", r"\t\tbuf\[y \* w \+ x\] = c;", "\t\t((unsigned int *) buf)[y * w + x] = (unsigned int) c;")
px("bootpack.c", r"\t\tbuf\[y \* w \+ x\] = RGB6\(0, lv \+ 1, 5 - lv\);", "\t\t((unsigned int *) buf)[y * w + x] = RGB6(0, lv + 1, 5 - lv);")
px("bootpack.c", r"\t\tbuf\[y \* w \+ x\] = COL8_ffffff;", "\t\t((unsigned int *) buf)[y * w + x] = COL8_ffffff;")
px("bootpack.c", r"\t\tbuf\[y \* w \+ x\] = COL8_848484;", "\t\t((unsigned int *) buf)[y * w + x] = COL8_848484;")

print("done")

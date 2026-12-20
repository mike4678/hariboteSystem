# -*- coding: utf-8 -*-
import io, re

R = r"E:\OSDev\myos\haribote\\"

def rd(n):
    with io.open(R + n, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()

def wr(n, s):
    with io.open(R + n, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(s)

def rep(s, a, b, name, cnt=1):
    if a not in s:
        print("MISS " + name)
        return s
    return s.replace(a, b, cnt)

b = rd("bootpack.c")
b = rep(b, "memman_alloc_4k(memman, SM_W * SM_H)", "memman_alloc_4k(memman, SM_W * SM_H * 4)", "sm")
b = rep(b, "nb = (unsigned char *) memman_alloc_4k(memman, nw * nh);", "nb = (unsigned char *) memman_alloc_4k(memman, nw * nh * 4);", "resize alloc1")
b = rep(b, "nb = (unsigned char *) memman_alloc_4k(memman, nw * nh);", "nb = (unsigned char *) memman_alloc_4k(memman, nw * nh * 4);", "resize alloc2")
b = rep(b, "memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize);", "memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize * 4);", "resize free")
b = rep(b, "sht_back_g->buf = (unsigned char *) memman_alloc_4k(memman, w * h);", "sht_back_g->buf = (unsigned char *) memman_alloc_4k(memman, w * h * 4);", "desktop buf")
b = rep(b, "buf_back  = (unsigned char *) memman_alloc_4k(memman, binfo->scrnx * binfo->scrny);", "buf_back  = (unsigned char *) memman_alloc_4k(memman, binfo->scrnx * binfo->scrny * 4);", "buf_back")
b = rep(b, "memman_alloc_4k(memman, 480 * 240)", "memman_alloc_4k(memman, 480 * 240 * 4)", "480x240 a")
b = rep(b, "memman_alloc_4k(memman, 480 * 240)", "memman_alloc_4k(memman, 480 * 240 * 4)", "480x240 b")
b = rep(b, "memman_free_4k(memman, (int) sht2->buf, sht2->bxsize * sht2->bysize);", "memman_free_4k(memman, (int) sht2->buf, sht2->bxsize * sht2->bysize * 4);", "sht2 free")
b = rep(b, "int size = sht->bxsize * sht->bysize;", "int size = sht->bxsize * sht->bysize * 4;", "size var")
b = rep(b, "memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize);", "memman_free_4k(memman, (int) sht->buf, sht->bxsize * sht->bysize * 4);", "free 3")
b = rep(b, "unsigned char *buf_back, buf_mouse[256];", "unsigned char *buf_back, buf_mouse[256 * 4];", "buf_mouse")
b = rep(b, "sheet_setbuf(sht_mouse, buf_mouse, 16, 16, 99);", "sheet_setbuf(sht_mouse, buf_mouse, 16, 16, -1);", "mouse cinv")
b = rep(b, "init_mouse_cursor8(buf_mouse, COL8_008484);", "init_mouse_cursor8(buf_mouse, -1);", "mouse bc")
wr("bootpack.c", b)

u = rd("ui.c")
u = rep(u, "unsigned char *buf = (unsigned char *) memman_alloc_4k(memman, w * h);", "unsigned char *buf = (unsigned char *) memman_alloc_4k(memman, w * h * 4);", "gui buf")
wr("ui.c", u)

m = rd("menu.c")
m = rep(m, "memman_alloc_4k(memman, MN_WMAX * MN_HMAX)", "memman_alloc_4k(memman, MN_WMAX * MN_HMAX * 4)", "menu buf")
wr("menu.c", m)
print("sizes ok")

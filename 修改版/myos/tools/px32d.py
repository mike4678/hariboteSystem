# -*- coding: utf-8 -*-
import io, re

P = r"E:\OSDev\myos\haribote\sheet.c"
with io.open(P, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
    s = f.read()

nl = "\r\n" if "\r\n" in s else "\n"

new_map = """void sheet_refreshmap(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0)
{
\tint h, bx, by, vx, vy, bx0, by0, bx1, by1, sid;
\tunsigned char *map = ctl->map;
\tunsigned int *buf, cinv;
\tstruct SHEET *sht;
\tif (vx0 < 0) { vx0 = 0; }
\tif (vy0 < 0) { vy0 = 0; }
\tif (vx1 > ctl->xsize) { vx1 = ctl->xsize; }
\tif (vy1 > ctl->ysize) { vy1 = ctl->ysize; }
\tfor (h = h0; h <= ctl->top; h++) {
\t\tsht = ctl->sheets[h];
\t\tsid = sht - ctl->sheets0;
\t\tbuf = (unsigned int *) sht->buf;
\t\tcinv = (unsigned int) sht->col_inv;
\t\tbx0 = vx0 - sht->vx0;
\t\tby0 = vy0 - sht->vy0;
\t\tbx1 = vx1 - sht->vx0;
\t\tby1 = vy1 - sht->vy0;
\t\tif (bx0 < 0) { bx0 = 0; }
\t\tif (by0 < 0) { by0 = 0; }
\t\tif (bx1 > sht->bxsize) { bx1 = sht->bxsize; }
\t\tif (by1 > sht->bysize) { by1 = sht->bysize; }
\t\tif (sht->col_inv == -1) {
\t\t\t/* 没有透明色：整块直接标记 */
\t\t\tfor (by = by0; by < by1; by++) {
\t\t\t\tvy = sht->vy0 + by;
\t\t\t\tfor (bx = bx0; bx < bx1; bx++) {
\t\t\t\t\tvx = sht->vx0 + bx;
\t\t\t\t\tmap[vy * ctl->xsize + vx] = sid;
\t\t\t\t}
\t\t\t}
\t\t} else {
\t\t\t/* 按 32 位像素比对透明色（0xFFFFFFFF） */
\t\t\tfor (by = by0; by < by1; by++) {
\t\t\t\tvy = sht->vy0 + by;
\t\t\t\tfor (bx = bx0; bx < bx1; bx++) {
\t\t\t\t\tvx = sht->vx0 + bx;
\t\t\t\t\tif (buf[by * sht->bxsize + bx] != cinv) {
\t\t\t\t\t\tmap[vy * ctl->xsize + vx] = sid;
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t}
\t}
\treturn;
}
"""

new_sub = """void sheet_refreshsub(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0, int h1)
{
\tint h, bx, by, vx, vy, bx0, by0, bx1, by1, sid;
\tunsigned char *vram = ctl->vram, *map = ctl->map;
\tunsigned int *buf, *vrow;
\tstruct SHEET *sht;
\tif (vx0 < 0) { vx0 = 0; }
\tif (vy0 < 0) { vy0 = 0; }
\tif (vx1 > ctl->xsize) { vx1 = ctl->xsize; }
\tif (vy1 > ctl->ysize) { vy1 = ctl->ysize; }
\tfor (h = h0; h <= h1; h++) {
\t\tsht = ctl->sheets[h];
\t\tbuf = (unsigned int *) sht->buf;
\t\tsid = sht - ctl->sheets0;
\t\tbx0 = vx0 - sht->vx0;
\t\tby0 = vy0 - sht->vy0;
\t\tbx1 = vx1 - sht->vx0;
\t\tby1 = vy1 - sht->vy0;
\t\tif (bx0 < 0) { bx0 = 0; }
\t\tif (by0 < 0) { by0 = 0; }
\t\tif (bx1 > sht->bxsize) { bx1 = sht->bxsize; }
\t\tif (by1 > sht->bysize) { by1 = sht->bysize; }
\t\tfor (by = by0; by < by1; by++) {
\t\t\tvy = sht->vy0 + by;
\t\t\tvrow = (unsigned int *) (vram + (vy * ctl->xsize) * 4);
\t\t\tfor (bx = bx0; bx < bx1; bx++) {
\t\t\t\tvx = sht->vx0 + bx;
\t\t\t\tif (map[vy * ctl->xsize + vx] == sid) {
\t\t\t\t\tvrow[vx] = buf[by * sht->bxsize + bx];
\t\t\t\t}
\t\t\t}
\t\t}
\t}
\treturn;
}
"""

s = re.sub(r"void sheet_refreshmap\(struct SHTCTL \*ctl.*?\n\}\r?\n", new_map.replace("\n", nl), s, count=1, flags=re.S)
s = re.sub(r"void sheet_refreshsub\(struct SHTCTL \*ctl.*?\n\}\r?\n", new_sub.replace("\n", nl), s, count=1, flags=re.S)

with io.open(P, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
    f.write(s)
print("sheet ok")

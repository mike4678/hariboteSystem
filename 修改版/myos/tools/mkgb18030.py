#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""mkgb18030.py - 生成 GB18030 双字节全量 16x16 点阵字库（离线数据底座，#71）。

产物 assets/GB18030.FNT 布局（小端，供内核/dwm 下一轮接线读取）：
  0   magic   4B  "GBF1"
  4   version u16 = 1
  6   glyph_count u16
  8   cell_w u8, cell_h u8, index_entry u16
  12  reserved 4B
  16  Index 区：每项 4B = code(u16, b1<<8|b2) + glyph_index(u16)，按 code 升序
  16 + n*4  Glyph 区：32B/字，顺序与 Index 对应

说明：本轮只生成离线数据，运行时查找接线（cn.c / dwm.c / 堆扩容）在下一轮；
现有 GB2312 区位路径保持不变，未接线前不影响当前镜像。
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "GB18030.FNT")
FONT_CANDIDATES = [
    r"C:\Windows\Fonts\simsun.ttc",
    r"C:\Windows\Fonts\simhei.ttf",
    r"C:\Windows\Fonts\msyh.ttc",
]
THRESH = 96
CELL = 16
GLYPH_BYTES = CELL * 2  # 每行 hi+lo，16 行


def pick_font():
    for p in FONT_CANDIDATES:
        if os.path.exists(p):
            return p
    return None


def render(font, ch):
    img = Image.new("L", (CELL, CELL), 0)
    dr = ImageDraw.Draw(img)
    dr.text((0, 0), ch, fill=255, font=font)
    px = img.load()
    glyph = bytearray(GLYPH_BYTES)
    ink = 0
    for y in range(CELL):
        hi = 0
        lo = 0
        for x in range(CELL):
            if px[x, y] >= THRESH:
                if x < 8:
                    hi |= 0x80 >> x
                else:
                    lo |= 0x80 >> (x - 8)
                ink += 1
        glyph[y * 2] = hi
        glyph[y * 2 + 1] = lo
    return glyph, ink


def main():
    fp = pick_font()
    if not fp:
        print("no CJK font found", file=sys.stderr)
        return 1
    font = ImageFont.truetype(fp, CELL)

    items = []  # (code, glyph)
    skipped = 0
    for b1 in range(0x81, 0xFF):
        for b2 in list(range(0x40, 0x7F)) + list(range(0x80, 0xFF)):
            raw = bytes([b1, b2])
            try:
                ch = raw.decode("gb18030")
            except UnicodeDecodeError:
                continue
            if len(ch) != 1:
                continue
            glyph, ink = render(font, ch)
            if ink == 0:
                skipped += 1
                continue
            items.append(((b1 << 8) | b2, glyph))

    items.sort(key=lambda t: t[0])
    n = len(items)
    if n > 65535:
        print("too many glyphs: %d" % n, file=sys.stderr)
        return 1

    out = bytearray()
    out += b"GBF1"
    out += (1).to_bytes(2, "little")
    out += n.to_bytes(2, "little")
    out += bytes([CELL, CELL])
    out += (4).to_bytes(2, "little")   # index entry bytes
    out += (0).to_bytes(4, "little")   # reserved, header = 16 bytes
    for i, (code, _) in enumerate(items):
        out += code.to_bytes(2, "little")
        out += i.to_bytes(2, "little")
    for _, glyph in items:
        out += glyph

    open(OUT, "wb").write(bytes(out))
    print("font  : %s" % fp)
    print("out   : %s" % OUT)
    print("glyphs: %d (blank skipped %d)" % (n, skipped))
    print("size  : %d bytes (glyphs %d, index %d)" %
          (len(out), n * GLYPH_BYTES, n * 4))
    return 0


if __name__ == "__main__":
    sys.exit(main())

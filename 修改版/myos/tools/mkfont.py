#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 HZK16 风格的中文 16x16 点阵字库（GB2312，8178 个槽位，32 字节/字）。

用法：
    python tools/mkfont.py assets/HZK16.FNT
    python tools/mkfont.py --preview 控制台文件 a.png
"""
import sys
import os

from PIL import Image, ImageDraw, ImageFont

FONT = r"C:\Windows\Fonts\simhei.ttf"
SIZE = 16
SLOTS = 87 * 94                     # 0xA1..0xF7 × 0xA1..0xFE
BYTES = SLOTS * 32
DY = -1                             # 垂直微调


def glyph_bits(font, ch):
    im = Image.new("1", (16, 16), 0)
    d = ImageDraw.Draw(im)
    d.text((0, DY), ch, font=font, fill=1)
    px = im.load()
    out = bytearray(32)
    for row in range(16):
        b1 = b2 = 0
        for col in range(8):
            if px[col, row]:
                b1 |= 0x80 >> col
        for col in range(8):
            if px[8 + col, row]:
                b2 |= 0x80 >> col
        out[row * 2] = b1
        out[row * 2 + 1] = b2
    return bytes(out)


def build(out_path):
    font = ImageFont.truetype(FONT, SIZE)
    buf = bytearray(BYTES)
    n = 0
    for lead in range(0xA1, 0xF8):
        for trail in range(0xA1, 0xFF):
            try:
                ch = bytes([lead, trail]).decode("gb2312")
            except Exception:
                continue
            base = ((lead - 0xA1) * 94 + (trail - 0xA1)) * 32
            buf[base:base + 32] = glyph_bits(font, ch)
            n += 1
    with open(out_path, "wb") as f:
        f.write(buf)
    print("glyphs=%d  size=%d -> %s" % (n, len(buf), out_path))


def preview(text, out_path):
    font = ImageFont.truetype(FONT, SIZE)
    w = 18 * len(text) + 8
    im = Image.new("RGB", (w, 24), (0, 0, 0))
    for i, ch in enumerate(text):
        bits = glyph_bits(font, ch)
        px = im.load()
        for row in range(16):
            for col in range(16):
                if bits[row * 2 + col // 8] & (0x80 >> (col % 8)):
                    px[4 + i * 18 + col, 4 + row] = (255, 255, 255)
    im = im.resize((w * 3, 72), Image.NEAREST)
    im.save(out_path)
    print("preview ->", out_path)


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "--preview":
        preview(sys.argv[2], sys.argv[3])
    else:
        out = sys.argv[1] if len(sys.argv) > 1 else "HZK16.FNT"
        os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
        build(out)

#!/usr/bin/env python3
"""mkhzk.py - 用系统宋体生成标准布局的 HZK16.FNT（GB2312 全字库，16x16 点阵）

标准 HZK16 布局：从 0xA1A1 起到 0xF7FE，索引 = ((b1-0xA1)*94 + (b2-0xA1)) * 32
本脚本用 simsun.ttc 逐个字符渲染到位图，保证和内核 cn.c 的偏移公式完全一致。
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

OUT = r'E:\OSDev\myos\assets\HZK16.FNT'
FONT_CANDIDATES = [
    r'C:\Windows\Fonts\simsun.ttc',
    r'C:\Windows\Fonts\simhei.ttf',
    r'C:\Windows\Fonts\msyh.ttc',
]


def pick_font():
    for p in FONT_CANDIDATES:
        if os.path.exists(p):
            return p
    return None


def main():
    fp = pick_font()
    if not fp:
        print('no CJK font found', file=sys.stderr)
        return 1
    font = ImageFont.truetype(fp, 16)
    img = Image.new('L', (16, 16), 0)
    dr = ImageDraw.Draw(img)
    b1s = list(range(0xA1, 0xF8))
    b2s = list(range(0xA1, 0xFF))
    out = bytearray()
    ink_sum = 0
    ink_n = 0
    dense = 0
    for b1 in b1s:
        for b2 in b2s:
            try:
                ch = bytes([b1, b2]).decode('gb18030')
            except UnicodeDecodeError:
                ch = None
            dr.rectangle([0, 0, 15, 15], fill=0)
            if ch is not None:
                try:
                    dr.text((0, 0), ch, fill=255, font=font)
                except Exception:
                    pass
            px = img.load()
            ink = 0
            glyph = bytearray(32)
            for y in range(16):
                hi = 0
                lo = 0
                for x in range(16):
                    if px[x, y] >= 96:
                        if x < 8:
                            hi |= 0x80 >> x
                        else:
                            lo |= 0x80 >> (x - 8)
                        ink += 1
                glyph[y * 2] = hi
                glyph[y * 2 + 1] = lo
            out += glyph
            if ink:
                ink_sum += ink
                ink_n += 1
            if ink > 60:
                dense += 1
    open(OUT, 'wb').write(bytes(out))
    print('font  : %s' % fp)
    print('out   : %s (%d bytes, %d glyphs)' % (OUT, len(out), len(out) // 32))
    print('ink   : avg %.1f px over %d inked glyphs, dense(>60px) %d' % (
        (ink_sum / ink_n if ink_n else 0), ink_n, dense))
    return 0


if __name__ == '__main__':
    sys.exit(main())

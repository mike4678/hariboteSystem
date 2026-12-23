#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""mk_u2g.py - 生成 U2G.TBL（Unicode -> GBK 映射表）

Joliet 光盘的目录项用 UCS-2 存文件名，而 MyOS 的字库按 GBK 编码点阵，
需要一张 UCS-2 -> GBK 的表把中文名变成可绘制的 GBK 串。表放在启动卷根
目录，内核首次挂载 Joliet 卷时懒加载（内核镜像空间不够，不能内嵌）。

格式（小端）：
  +0   "U2G1"
  +4   u32 count
  +8   count x { u16 unicode, u16 gbk }  按 unicode 升序

用法: python tools\\mk_u2g.py [--out assets/U2G.TBL]
"""
import argparse
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

RANGES = [
    (0x2010, 0x206F),   # 引号、破折号、省略号
    (0x3000, 0x303F),   # 中文标点
    (0x4E00, 0x9FA5),   # CJK 统一汉字
    (0xFF00, 0xFFEF),   # 全角字符
]


def build():
    pairs = []
    for lo, hi in RANGES:
        for cp in range(lo, hi + 1):
            ch = chr(cp)
            try:
                b = ch.encode('gbk')
            except UnicodeEncodeError:
                continue
            if len(b) == 2 and b[0] >= 0x81:
                pairs.append((cp, (b[0] << 8) | b[1]))
    pairs.sort()
    out = bytearray(b'U2G1')
    out += struct.pack('<I', len(pairs))
    for cp, g in pairs:
        out += struct.pack('<HH', cp, g)
    return bytes(out), len(pairs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(ROOT, 'assets', 'U2G.TBL'))
    a = ap.parse_args()
    data, n = build()
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, 'wb') as f:
        f.write(data)
    print('u2g   : %s  %d code points, %d bytes' % (a.out, n, len(data)))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

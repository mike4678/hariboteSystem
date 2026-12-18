#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.1b: 在 bootpack.c 里插入 E0 方向键处理（纯 ASCII 锚点，字节安全）。"""
import io
import os

HB = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "haribote")
path = os.path.join(HB, "bootpack.c")
with io.open(path, "r", encoding="latin-1", newline="") as f:
    src = f.read().replace("\r\n", "\n")

anchor = "\t\t\tif (256 <= i && i <= 511) {"
if "i == 256 + 0xe0" in src:
    print("already patched")
    raise SystemExit(0)

ins = """\t\t\tif (i == 256 + 0xe0) {\t/* extended key prefix (arrows) */
\t\t\t\t\tkey_e0 = 1;
\t\t\t\t\tcontinue;
\t\t\t\t}
\t\t\t\tif (key_e0 != 0) {
\t\t\t\t\tkey_e0 = 0;
\t\t\t\t\tif ((i == 256 + 0x48 || i == 256 + 0x50 ||
\t\t\t\t\t\t\ti == 256 + 0x4b || i == 256 + 0x4d) &&
\t\t\t\t\t\t\tkey_win != 0 && (key_win->flags & 0x60) != 0 &&
\t\t\t\t\t\t\tkey_win->task != 0) {
\t\t\t\t\t\tfifo32_put(&key_win->task->fifo, 0x1000 + (i - 256));
\t\t\t\t\t}
\t\t\t\t\tcontinue;
\t\t\t\t}
"""
if src.count(anchor) != 1:
    print("anchor count", src.count(anchor))
    raise SystemExit(1)
src = src.replace(anchor, ins + anchor, 1)
with io.open(path, "w", encoding="latin-1", newline="\n") as f:
    f.write(src)
print("e0 patch ok")


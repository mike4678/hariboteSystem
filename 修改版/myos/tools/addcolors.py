#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""append extra COL8_ aliases + lang.h include + cn prototypes to bootpack.h"""
import io
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HB = os.path.join(ROOT, "haribote")
HP = os.path.join(HB, "bootpack.h")


def read(p):
    with io.open(p, "r", encoding="latin-1", newline="") as f:
        return f.read().replace("\r\n", "\n")


def lvl(v):
    return int(round(v / 51.0))


header = read(HP)
used = set()
for fn in os.listdir(HB):
    if fn.endswith((".c", ".h")):
        used |= set(re.findall(r"COL8_[0-9a-fA-F]{6}\b", read(os.path.join(HB, fn))))

defined = set(re.findall(r"#define\s+(COL8_\w+)", header))
missing = sorted(u for u in used if u not in defined)

add = []
for name in missing:
    hexs = name[5:]
    if hexs.lower() == "000000":
        add.append("#define %s\t\t0" % name)
        continue
    if hexs.lower() == "ffffff":
        add.append("#define %s\t\t7" % name)
        continue
    r = lvl(int(hexs[0:2], 16))
    g = lvl(int(hexs[2:4], 16))
    b = lvl(int(hexs[4:6], 16))
    add.append("#define %s\tRGB6(%d, %d, %d)" % (name, r, g, b))

header += "\n/* ---- extra colors (lowercase aliases on 6x6x6 cube) ---- */\n" + "\n".join(add) + "\n"

if '#include "lang.h"' not in header:
    header += '\n#include "lang.h"\n\nvoid cn_init(void);\nint cn_ready(void);\nint cn_is_lead(unsigned char c);\nint cn_strwidth(char *s);\nint putcn8_asc(unsigned char *buf, int xsize, int x, int y, int col, char *s);\nvoid putcn8_asc_sht(struct SHEET *sht, int x, int y, int c, int b, char *s, int l);\nvoid cons_putcn(struct CONSOLE *cons, int b1, int b2);\n'

tmp = HP + ".tmp"
with io.open(tmp, "w", encoding="latin-1", newline="\n") as f:
    f.write(header)
os.replace(tmp, HP)
print("added colors:", len(add))
print("\n".join(add[:8]))

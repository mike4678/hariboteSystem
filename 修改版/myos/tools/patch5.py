#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.4 续：修正剩余的索引偏移与 . / .. 过滤（按实际缩进）。"""
import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
p = os.path.join(ROOT, "haribote", "ntfs.c")
s = io.open(p, encoding="utf-8").read()

pairs = [
    ("\t\tif (0x10 + eoff + elen <= vlen) {\n"
     "\t\t\tntfs_scan_index(v + 0x10 + eoff, elen, out, max, &n);\n"
     "\t\t}",
     "\t\tif (elen > 0 && eoff + elen <= vlen) {\n"
     "\t\t\tntfs_scan_index(v + eoff, elen, out, max, &n);\n"
     "\t\t}"),
    ("\t\t\t\tif (0x20 + eoff + elen <= ntfs_irsize) {\n"
     "\t\t\t\t\tntfs_scan_index(ntfs_rec + 0x20 + eoff, elen, out, max, &n);\n"
     "\t\t\t\t}",
     "\t\t\t\tif (elen > 0 && eoff + elen <= ntfs_irsize) {\n"
     "\t\t\t\t\tntfs_scan_index(ntfs_rec + 0x18 + eoff, elen, out, max, &n);\n"
     "\t\t\t\t}"),
    ("\t\t\t\to->name[nl] = 0;\n"
     "\t\t\t\t(*pn)++;",
     "\t\t\t\to->name[nl] = 0;\n"
     "\t\t\t\tif (!(nl == 1 && o->name[0] == '.') &&\n"
     "\t\t\t\t\t\t!(nl == 2 && o->name[0] == '.' && o->name[1] == '.')) {\n"
     "\t\t\t\t\t(*pn)++;\n"
     "\t\t\t\t}"),
]

for old, new in pairs:
    if old in s:
        s = s.replace(old, new, 1)
        print("HIT ", repr(old[:38]))
    else:
        print("MISS", repr(old[:38]))

tmp = p + ".tmp"
io.open(tmp, "w", encoding="utf-8", newline="\n").write(s)
os.replace(tmp, p)
print("done")

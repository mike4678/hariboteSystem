#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.4 修正 NTFS 索引解析（INDEX_ROOT / INDX 偏移、目录位、系统文件过滤）。"""
import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
p = os.path.join(ROOT, "haribote", "ntfs.c")
s = io.open(p, encoding="utf-8").read()

pairs = [
    # INDEX_ROOT：entries offset 相对索引头起点
    ("""			if (0x10 + eoff + elen <= vlen) {
				ntfs_scan_index(v + 0x10 + eoff, elen, out, max, &n);
			}""",
     """			if (elen > 0 && eoff + elen <= vlen) {
				ntfs_scan_index(v + eoff, elen, out, max, &n);
			}"""),
    # INDX 块：索引头在 0x18
    ("""					if (0x20 + eoff + elen <= ntfs_irsize) {
						ntfs_scan_index(ntfs_rec + 0x20 + eoff, elen, out, max, &n);
					}""",
     """					if (elen > 0 && eoff + elen <= ntfs_irsize) {
						ntfs_scan_index(ntfs_rec + 0x18 + eoff, elen, out, max, &n);
					}"""),
    # 跳过末项与带子节点的索引指针
    ("\t\tif ((flags & 2) == 0) {", "\t\tif ((flags & 3) == 0) {"),
    # 过滤 DOS 短名与 $ 系统文件
    ("			if (nl > 0 && nl < 63 && klen >= 0x42 + nl * 2 && *pn < max) {",
     "			if (nl > 0 && nl < 63 && klen >= 0x42 + nl * 2 && *pn < max &&\n"
     "\t\t\t\t\tfn[0x41] != 2 && fn[0x42] != '$') {"),
    # 跳过 . 与 ..
    ("""					o->name[nl] = 0;
					(*pn)++;""",
     """					o->name[nl] = 0;
					if (!(nl == 1 && o->name[0] == '.') &&
							!(nl == 2 && o->name[0] == '.' && o->name[1] == '.')) {
						(*pn)++;
					}"""),
    # 目录位是 0x10000000
    ("""		if ((ent[i].flags & 2) != 0) {
			continue;			/* 目录（这里只列文件） */
		}""",
     """		if ((ent[i].flags & 0x10000000) != 0) {
			continue;			/* 目录（这里只列文件） */
		}"""),
    ("""		if ((ent[i].flags & 2) == 0 && ncmpi(ent[i].name, name, 40) == 0) {""",
     """		if ((ent[i].flags & 0x10000000) == 0 && ncmpi(ent[i].name, name, 40) == 0) {"""),
]

for old, new in pairs:
    if old in s:
        s = s.replace(old, new, 1)
        print("HIT ", repr(old[:45]))
    else:
        print("MISS", repr(old[:45]))

tmp = p + ".tmp"
io.open(tmp, "w", encoding="utf-8", newline="\n").write(s)
os.replace(tmp, p)
print("done")

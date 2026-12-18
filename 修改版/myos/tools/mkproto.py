#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""rebuild v2 additions of bootpack.h (colors, TASK members, prototypes)."""
import io
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HB = os.path.join(ROOT, "haribote")

SKIP = {"if", "for", "while", "switch", "return", "else", "do", "case", "sizeof", "typedef"}
TYPEHEAD = ("void", "int", "char", "unsigned", "short", "long", "struct", "const", "static")


def read(p):
    with io.open(p, "r", encoding="latin-1", newline="") as f:
        return f.read().replace("\r\n", "\n")


def funcs(text):
    out = []
    lines = text.split("\n")
    i = 0
    while i < len(lines):
        ln = lines[i]
        if ln and not ln[0].isspace() and not ln.startswith(("/*", "*", "#", "//", "}")):
            m = re.match(r"^([A-Za-z_][\w \t\*]*?)\s*\**\s*([A-Za-z_]\w*)\s*\(", ln)
            if m and m.group(1).split()[0] in TYPEHEAD and m.group(2) not in SKIP \
                    and not ln.lstrip().startswith("static"):
                buf = ln
                j = i
                while buf.count("(") > buf.count(")") and j + 1 < len(lines) and j - i < 8:
                    j += 1
                    buf += "\n" + lines[j]
                head = buf.split("{")[0].strip()
                if head.count("(") == head.count(")") and ")" in head:
                    head = re.sub(r"\s+", " ", head)
                    out.append(head + ";")
                i = j + 1
                continue
        i += 1
    return out


def main():
    header = read(os.path.join(HB, "bootpack.h"))

    if "win_w" not in header:
        old = "\tunsigned char langmode, langbyte1;\n};"
        new = "\tunsigned char langmode, langbyte1;\n\tchar name[12];\n\tint win_w, win_h;\n};"
        if old in header:
            header = header.replace(old, new, 1)
        else:
            print("WARN: TASK struct anchor miss")

    if "RGB6" not in header:
        header += "\n/* 6x6x6 palette cube (16..231) */\n#define RGB6(r, g, b)\t(16 + (r) + (g) * 6 + (b) * 36)\n"

    have = set(re.findall(r"\b([A-Za-z_]\w*)\s*\(", header))
    protos = []
    seen = set()
    for fn in sorted(os.listdir(HB)):
        if not fn.endswith(".c") or fn == "cn.c":
            continue
        for p in funcs(read(os.path.join(HB, fn))):
            name = re.search(r"([A-Za-z_]\w*)\s*\(", p).group(1)
            if name in have or name in seen:
                continue
            seen.add(name)
            protos.append("/* %s */ %s" % (fn, p))
    if protos:
        header += "\n/* ---- v2 auto prototypes ---- */\n" + "\n".join(protos) + "\n"

    tmp = os.path.join(HB, "bootpack.h.tmp")
    with io.open(tmp, "w", encoding="latin-1", newline="\n") as f:
        f.write(header)
    os.replace(tmp, os.path.join(HB, "bootpack.h"))
    print("protos:", len(protos))


if __name__ == "__main__":
    main()

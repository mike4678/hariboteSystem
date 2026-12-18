#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.5：控制台按 GBK 打印文件内容（type / ntfscat）。"""
import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
p = os.path.join(ROOT, "haribote", "console.c")
s = io.open(p, encoding="utf-8").read()

# 1) 新增 cons_putmem，放在 cmd_type 之前
helper = (
    "/* 按 GBK 打印一段内存（汉字 16px，ASCII 8px） */\n"
    "void cons_putmem(struct CONSOLE *cons, unsigned char *p, int size)\n"
    "{\n"
    "\tint i = 0;\n"
    "\twhile (i < size) {\n"
    "\t\tif (p[i] >= 0x81 && i + 1 < size) {\n"
    "\t\t\tcons_putcn(cons, p[i], p[i + 1]);\n"
    "\t\t\ti += 2;\n"
    "\t\t} else if (p[i] != 0x0d) {\n"
    "\t\t\tcons_putchar(cons, p[i], 1);\n"
    "\t\t\ti++;\n"
    "\t\t} else {\n"
    "\t\t\ti++;\n"
    "\t\t}\n"
    "\t}\n"
    "\treturn;\n"
    "}\n"
    "\n"
)
anchor = "void cmd_type(struct CONSOLE *cons, char *cmdline)"
if anchor in s:
    s = s.replace(anchor, helper + anchor, 1)
    print("HIT helper")

# 2) type 命令改为 cons_putmem
old = ("\tfor (i = 0; i < size; i++) {\n"
       "\t\tif (p[i] != 0x0d) {\n"
       "\t\t\tcons_putchar(cons, p[i], 1);\n"
       "\t\t}\n"
       "\t}\n")
new = "\tcons_putmem(cons, p, size);\n"
if old in s:
    s = s.replace(old, new, 1)
    print("HIT type")
else:
    print("MISS type")

# 3) ntfscat 改为 cons_putmem
old2 = ("\tfor (i = 0; i < size && i < 3000; i++) {\n"
        "\t\tif (p[i] == 0x0a) {\n"
        "\t\t\tcons_putchar(cons, 0x0a, 1);\n"
        "\t\t} else if (p[i] != 0x0d) {\n"
        "\t\t\tcons_putchar(cons, p[i], 1);\n"
        "\t\t}\n"
        "\t}\n")
new2 = "\tcons_putmem(cons, p, (size < 3000) ? size : 3000);\n"
if old2 in s:
    s = s.replace(old2, new2, 1)
    print("HIT ntfscat")
else:
    print("MISS ntfscat")

tmp = p + ".tmp"
io.open(tmp, "w", encoding="utf-8", newline="\n").write(s)
os.replace(tmp, p)
print("done")

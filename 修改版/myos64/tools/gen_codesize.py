# -*- coding: utf-8 -*-
"""Rebuild the 64-bit code-size section of MyOS-代码量统计.md for Alpha 1.79.

Line counts are LF-counted (blank lines and comments included), which is the
口径 the document promises; the previous version used Measure-Object -Line and
silently dropped every empty line.
"""
import io
import os

ROOT = r"E:\OSDev\myos64"
MD = r"E:\OSDev\OSBuild\MyOS-代码量统计.md"
EXTS = (".c", ".h", ".asm", ".ps1", ".py", ".bat")
SKIP_DIRS = {"obj", "shots"}
SKIP_NAMES = {"hankaku_data.h", "trampoline_data.h"}


def count_lines(path):
    with io.open(path, "r", encoding="utf-8", errors="replace", newline="") as f:
        text = f.read()
    n = text.count("\n")
    if text and not text.endswith("\n"):
        n += 1
    return n


rows = []
for dirpath, dirnames, filenames in os.walk(ROOT):
    dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
    for name in filenames:
        if not name.lower().endswith(EXTS) or name in SKIP_NAMES or ".bak" in name:
            continue
        full = os.path.join(dirpath, name)
        rel = os.path.relpath(full, ROOT)
        rows.append((rel, count_lines(full)))
rows.sort()
total = sum(n for _, n in rows)

by_dir = {}
for rel, n in rows:
    d = rel.split(os.sep)[0] if len(rel.split(os.sep)) > 1 else "(root)"
    c, s = by_dir.get(d, (0, 0))
    by_dir[d] = (c + 1, s + n)

out = []
out.append("## 64 位线代码量（2026-12-23，Alpha 1.79，含空行与注释，逐文件 LF 计数）\n")
out.append("| 文件 | 行数 |")
out.append("|---|---|")
for rel, n in rows:
    out.append("| myos64\\%s | %s |" % (rel.replace(os.sep, "\\"), format(n, ",")))
out.append("")
detail = "、".join(
    "`%s` %d 文件 %s 行" % (k, by_dir[k][0], format(by_dir[k][1], ","))
    for k in sorted(by_dir)
)
out.append(
    "**合计（不含 hankaku_data.h / trampoline_data.h / obj 下生成物）：%s 行 / %d 文件**（逐目录可复核：%s）。"
    % (format(total, ","), len(rows), detail)
)
out.append("")
out.append(
    "**逐轮增量**（1.79 相对 1.78，同一 LF 口径）：`wm.c` 1,661→**%s**（+%s，M4a 桌面壳层整章：桌面图标 / 任务栏 / RTC 时钟 / 开始菜单 / 记事本 / 文件管理器 / 键盘路由 / 壳层自检）；`wm.h` 39→**%s**；`kmain.c` 566→**%s**（版本串 1.79、M4 启动块、`wm_key` 路由、`WM_DUMP` 开关）；`ps2.c` 492→**%s**（中断里排空输出缓冲，修丢键）；`console.c` 92→**%s**（`kputs_u` + 持锁期间屏蔽 IF）；`asm64.asm` 800→**%s**（`cpu_irq_save/restore`）；`tools` 新增 `shelltest.ps1` 109 行（M4 键鼠端到端脚本）；`smoke64.ps1` 把 `Shell PASS` 加进门槛。"
    % (
        format(dict(rows)["kernel\\wm.c"], ","),
        format(dict(rows)["kernel\\wm.c"] - 1661, ","),
        format(dict(rows)["kernel\\wm.h"], ","),
        format(dict(rows)["kernel\\kmain.c"], ","),
        format(dict(rows)["kernel\\ps2.c"], ","),
        format(dict(rows)["kernel\\console.c"], ","),
        format(dict(rows)["kernel\\asm64.asm"], ","),
    )
)
out.append(
    "**1.78 的 10,634 行 / 68 文件作废**：那是 `Measure-Object -Line` 的结果（不计空行），同口径重算为 13,606 行；本轮 1.79 按逐文件 LF 计数得 %s 行 / %d 文件，差额（+%s）几乎全部来自 `wm.c` 的 M4a 新增。"
    % (format(total, ","), len(rows), format(total - 13606, ","))
)
out.append("")
section = "\n".join(out)

with io.open(MD, "r", encoding="utf-8", newline="") as f:
    md = f.read()

start = md.index("## 64 位线代码量")
end = md.index("- 本轮（Alpha 1.77，64 位 M2 收尾）")
md = md[:start] + section + "\n" + md[end:]

with io.open(MD, "w", encoding="utf-8", newline="") as f:
    f.write(md)

print("files", len(rows), "lines", total)
print(detail)

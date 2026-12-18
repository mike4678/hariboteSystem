#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""MyOS 9.0 : 生成带导出表的 DLL 与带导入表的 EXE（PE32）

用法:
    python mkdll.py                # 生成 exe/mydll.dll 与 exe/import.exe

约定:
    .text 节 RVA 0x1000, 代码 ORG 0（MyOS 用户段基址 = 映像+0x1000）
    DLL 导出 my_add/my_mul/my_strlen，位于代码偏移 0/16/32
    EXE 的 IAT 位于 RVA 0x2000
"""
import os
import struct

FILE_ALIGN = 0x200
SECT_ALIGN = 0x1000
IMAGE_BASE = 0x400000
TEXT_RVA = 0x1000
DATA_RVA = 0x2000

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
EXE = os.path.join(ROOT, "exe")


def build(code, data, entry_rva, image_size, ddir, chars, sec_name):
    """code -> .text, data -> 第二节（.edata / .idata）"""
    nsec = 2
    raw1 = (len(code) + FILE_ALIGN - 1) // FILE_ALIGN * FILE_ALIGN
    raw2 = (len(data) + FILE_ALIGN - 1) // FILE_ALIGN * FILE_ALIGN
    assert raw1 <= FILE_ALIGN, "text too big"

    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<H", dos, 2, 0x90)
    struct.pack_into("<I", dos, 0x3C, 0x40)

    coff = struct.pack("<4sHHIIIHH", b"PE\0\0", 0x014C, nsec, 0, 0, 0, 0x00E0, chars)

    opt = bytearray(0xE0)
    struct.pack_into("<H", opt, 0x00, 0x010B)
    opt[0x02] = 1
    struct.pack_into("<I", opt, 0x04, raw1)              # SizeOfCode
    struct.pack_into("<I", opt, 0x08, raw2)              # SizeOfInitializedData
    struct.pack_into("<I", opt, 0x10, entry_rva)         # AddressOfEntryPoint
    struct.pack_into("<I", opt, 0x14, TEXT_RVA)          # BaseOfCode
    struct.pack_into("<I", opt, 0x1C, IMAGE_BASE)
    struct.pack_into("<I", opt, 0x20, SECT_ALIGN)
    struct.pack_into("<I", opt, 0x24, FILE_ALIGN)
    struct.pack_into("<H", opt, 0x28, 4)
    struct.pack_into("<H", opt, 0x30, 4)
    struct.pack_into("<I", opt, 0x38, image_size)
    struct.pack_into("<I", opt, 0x3C, FILE_ALIGN)
    struct.pack_into("<H", opt, 0x44, 3)                 # console
    struct.pack_into("<I", opt, 0x48, 0x100000)
    struct.pack_into("<I", opt, 0x4C, 0x1000)
    struct.pack_into("<I", opt, 0x50, 0x100000)
    struct.pack_into("<I", opt, 0x54, 0x1000)
    struct.pack_into("<I", opt, 0x5C, 16)
    for i, (rva, sz) in enumerate(ddir):
        struct.pack_into("<II", opt, 0x60 + i * 8, rva, sz)

    sh1 = bytearray(40)
    sh1[0:8] = b".text\0\0\0"
    struct.pack_into("<I", sh1, 8, len(code))
    struct.pack_into("<I", sh1, 12, TEXT_RVA)
    struct.pack_into("<I", sh1, 16, raw1)
    struct.pack_into("<I", sh1, 20, FILE_ALIGN)
    struct.pack_into("<I", sh1, 36, 0x60000020)

    sh2 = bytearray(40)
    sh2[0:8] = sec_name.ljust(8, b"\0")
    struct.pack_into("<I", sh2, 8, len(data))
    struct.pack_into("<I", sh2, 12, DATA_RVA)
    struct.pack_into("<I", sh2, 16, raw2)
    struct.pack_into("<I", sh2, 20, FILE_ALIGN + raw1)
    struct.pack_into("<I", sh2, 36, 0x40000040)          # init data | read

    head = bytes(dos) + coff + bytes(opt) + bytes(sh1) + bytes(sh2)
    head = head.ljust(FILE_ALIGN, b"\0")
    assert len(head) == FILE_ALIGN
    body = code.ljust(raw1, b"\0") + data.ljust(raw2, b"\0")
    return head + body


def build_dll():
    code = open(os.path.join(EXE, "mydll.bin"), "rb").read()
    edata = bytearray(0x100)

    EXP, FUN, NAM, ORD, STR, MOD = 0x00, 0x28, 0x34, 0x40, 0x46, 0x5E
    names = [(0x00, b"my_add"), (0x10, b"my_mul"), (0x20, b"my_strlen")]
    # 名字表
    p = STR
    name_rvas = []
    for off, nm in names:
        name_rvas.append(DATA_RVA + p)
        edata[p:p + len(nm) + 1] = nm + b"\0"
        p += len(nm) + 1
    # 模块名
    edata[MOD:MOD + 10] = b"MYDLL.DLL\0"
    # 导出目录
    struct.pack_into("<IIHHIIIIIII", edata, EXP,
                     0, 0, 0, 0,
                     DATA_RVA + MOD, 1, len(names), len(names),
                     DATA_RVA + FUN, DATA_RVA + NAM, DATA_RVA + ORD)
    for i, (off, nm) in enumerate(names):
        struct.pack_into("<I", edata, FUN + i * 4, TEXT_RVA + off)
        struct.pack_into("<I", edata, NAM + i * 4, name_rvas[i])
        struct.pack_into("<H", edata, ORD + i * 2, i)

    size = DATA_RVA + SECT_ALIGN
    data = build(code, bytes(edata), TEXT_RVA, size,
                 [(DATA_RVA, ORD + len(names) * 2)], 0x2102, b".edata")
    out = os.path.join(EXE, "mydll.dll")
    open(out, "wb").write(data)
    print("%s: %d bytes (image %d)" % (out, len(data), size))


def build_import():
    code = open(os.path.join(EXE, "import_pe.bin"), "rb").read()
    idata = bytearray(0x100)

    IAT, DESC, ILT, NM, DLLN = 0x00, 0x0C, 0x34, 0x44, 0x64
    names = [b"my_add", b"my_mul", b"my_strlen"]
    p = NM
    thunk_rvas = []
    for nm in names:
        thunk_rvas.append(DATA_RVA + p)
        struct.pack_into("<H", idata, p, 0)
        idata[p + 2:p + 2 + len(nm) + 1] = nm + b"\0"
        p += (2 + len(nm) + 1 + 1) & ~1
    idata[DLLN:DLLN + 10] = b"MYDLL.DLL\0"

    for i, t in enumerate(thunk_rvas):
        struct.pack_into("<I", idata, ILT + i * 4, t)
        struct.pack_into("<I", idata, IAT + i * 4, t)
    struct.pack_into("<IIIII", idata, DESC,
                     DATA_RVA + ILT, 0, 0, DATA_RVA + DLLN, DATA_RVA + IAT)

    size = DATA_RVA + SECT_ALIGN
    dlen = DLLN + 10
    data = build(code, bytes(idata), TEXT_RVA, size,
                 [(0, 0), (DATA_RVA + DESC, dlen - DESC)], 0x0102, b".idata")
    out = os.path.join(EXE, "import.exe")
    open(out, "wb").write(data)
    print("%s: %d bytes (image %d)" % (out, len(data), size))


if __name__ == "__main__":
    build_dll()
    build_import()

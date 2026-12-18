#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把 nask 汇编出来的平坦二进制包装成最小 PE32 映像。

用法: python mkpex.py code.bin hello.exe

生成的 PE:
  - 机器类型 i386, 一个 .text 节, 入口 RVA 0x1000
  - 无导入表, 无重定位表（要求代码位置无关）
  - ImageBase 0x400000, 但 MyOS 加载时会自己决定装载地址
"""

import struct
import sys

FILE_ALIGN = 0x200
SECT_ALIGN = 0x1000
TEXT_RVA = 0x1000
IMAGE_BASE = 0x400000


def main():
    if len(sys.argv) < 3:
        print("usage: mkpex.py code.bin out.exe")
        return 1
    code = open(sys.argv[1], "rb").read()
    outname = sys.argv[2]

    raw_size = (len(code) + FILE_ALIGN - 1) // FILE_ALIGN * FILE_ALIGN
    virt_size = (len(code) + SECT_ALIGN - 1) // SECT_ALIGN * SECT_ALIGN
    image_size = TEXT_RVA + virt_size

    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<H", dos, 2, 0x90)
    struct.pack_into("<I", dos, 0x3c, 0x40)          # e_lfanew

    coff = struct.pack(
        "<4sHHIIIHH",
        b"PE\0\0",
        0x014c,      # i386
        1,           # 节数
        0,           # 时间戳
        0, 0,        # 符号表
        0x00E0,      # 可选头大小
        0x0102,      # EXECUTABLE_IMAGE | 32BIT_MACHINE
    )

    opt = bytearray(0xE0)
    struct.pack_into("<H", opt, 0x00, 0x010B)        # PE32
    opt[0x02] = 1
    struct.pack_into("<I", opt, 0x04, raw_size)      # SizeOfCode
    struct.pack_into("<I", opt, 0x08, 0)             # SizeOfInitializedData
    struct.pack_into("<I", opt, 0x0C, 0)             # SizeOfUninitializedData
    struct.pack_into("<I", opt, 0x10, TEXT_RVA)      # AddressOfEntryPoint
    struct.pack_into("<I", opt, 0x14, TEXT_RVA)      # BaseOfCode
    struct.pack_into("<I", opt, 0x18, 0)             # BaseOfData
    struct.pack_into("<I", opt, 0x1C, IMAGE_BASE)
    struct.pack_into("<I", opt, 0x20, SECT_ALIGN)
    struct.pack_into("<I", opt, 0x24, FILE_ALIGN)
    struct.pack_into("<H", opt, 0x28, 4)             # OS 版本
    struct.pack_into("<H", opt, 0x2A, 0)
    struct.pack_into("<H", opt, 0x2C, 0)
    struct.pack_into("<H", opt, 0x2E, 0)
    struct.pack_into("<H", opt, 0x30, 4)             # 子系统版本
    struct.pack_into("<H", opt, 0x32, 0)
    struct.pack_into("<I", opt, 0x34, 0)
    struct.pack_into("<I", opt, 0x38, image_size)    # SizeOfImage
    struct.pack_into("<I", opt, 0x3C, FILE_ALIGN)    # SizeOfHeaders
    struct.pack_into("<I", opt, 0x40, 0)             # CheckSum
    struct.pack_into("<H", opt, 0x44, 3)             # Subsystem = console
    struct.pack_into("<H", opt, 0x46, 0)
    struct.pack_into("<I", opt, 0x48, 0x100000)      # 栈保留
    struct.pack_into("<I", opt, 0x4C, 0x1000)
    struct.pack_into("<I", opt, 0x50, 0x100000)      # 堆保留
    struct.pack_into("<I", opt, 0x54, 0x1000)
    struct.pack_into("<I", opt, 0x58, 0)
    struct.pack_into("<I", opt, 0x5C, 16)            # NumberOfRvaAndSizes
    # 数据目录全部为 0（无导入/无重定位）

    sh = bytearray(40)
    sh[0:8] = b".text\0\0\0"
    struct.pack_into("<I", sh, 8, len(code))         # VirtualSize
    struct.pack_into("<I", sh, 12, TEXT_RVA)         # VirtualAddress
    struct.pack_into("<I", sh, 16, raw_size)         # SizeOfRawData
    struct.pack_into("<I", sh, 20, FILE_ALIGN)       # PointerToRawData
    struct.pack_into("<I", sh, 24, 0)
    struct.pack_into("<I", sh, 28, 0)
    struct.pack_into("<H", sh, 32, 0)
    struct.pack_into("<H", sh, 34, 0)
    struct.pack_into("<I", sh, 36, 0x60000020)       # code|execute|read

    head = bytes(dos) + coff + bytes(opt) + bytes(sh)
    head = head.ljust(FILE_ALIGN, b"\0")
    body = code.ljust(raw_size, b"\0")
    data = head + body
    open(outname, "wb").write(data)
    print("%s: %d bytes (code %d, image %d)" % (outname, len(data), len(code), image_size))
    return 0


if __name__ == "__main__":
    sys.exit(main())

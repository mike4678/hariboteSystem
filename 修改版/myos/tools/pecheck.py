#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""离线校验 MyOS 的 PE32 解析逻辑（与 haribote/pe.c 一一对应）

用法: python tools/pecheck.py exe/mydll.dll [exe/import.exe ...]
"""
import struct
import sys


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def parse(path):
    b = open(path, "rb").read()
    lf = u32(b, 0x3C)
    assert b[lf:lf + 4] == b"PE\0\0", "no PE sig"
    nsec = u16(b, lf + 6)
    optsz = u16(b, lf + 20)
    opt = lf + 24
    magic = u16(b, opt)
    entry = u32(b, opt + 0x10)
    imgbase = u32(b, opt + 0x1C)
    soi = u32(b, opt + 0x38)
    sh = opt + optsz
    secs = []
    for i in range(nsec):
        o = sh + i * 40
        name = b[o:o + 8].rstrip(b"\0").decode()
        vs = u32(b, o + 8)
        va = u32(b, o + 12)
        rs = u32(b, o + 16)
        rp = u32(b, o + 20)
        secs.append((name, va, vs, rs, rp))

    img = bytearray(soi)
    shdrs = u32(b, opt + 0x3C)
    img[0:shdrs] = b[0:shdrs]
    for name, va, vs, rs, rp in secs:
        n = min(rs, vs)
        img[va:va + n] = b[rp:rp + n]

    exp = u32(img, opt + 0x60) if soi else 0
    imp = u32(img, opt + 0x68) if soi else 0
    print("%s: magic=%#x entry=%#x imagebase=%#x SizeOfImage=%#x" %
          (path, magic, entry, imgbase, soi))
    print("  sections:", ", ".join("%s@%#x(%#x)" % (n, va, vs) for n, va, vs, rs, rp in secs))

    if exp:
        nfun = u32(img, exp + 0x14)
        nnam = u32(img, exp + 0x18)
        afun = u32(img, exp + 0x1C)
        anam = u32(img, exp + 0x20)
        aord = u32(img, exp + 0x24)
        mod = img[u32(img, exp + 0x0C):].split(b"\0")[0].decode()
        print("  EXPORT dir @%#x  module=%s  funcs=%d names=%d" % (exp, mod, nfun, nnam))
        for i in range(nnam):
            nm = img[u32(img, anam + i * 4):].split(b"\0")[0].decode()
            ordv = u16(img, aord + i * 2)
            rva = u32(img, afun + ordv * 4)
            print("    %-10s -> RVA %#x" % (nm, rva))
    if imp:
        off = 0
        while True:
            oft = u32(img, imp + off)
            nmr = u32(img, imp + off + 12)
            ft = u32(img, imp + off + 16)
            if nmr == 0 and ft == 0:
                break
            dll = img[nmr:].split(b"\0")[0].decode()
            print("  IMPORT dir @%#x  dll=%s  ILT=%#x IAT=%#x" % (imp, dll, oft, ft))
            i = 0
            while True:
                th = u32(img, oft + i * 4)
                if th == 0:
                    break
                nm = img[th + 2:].split(b"\0")[0].decode()
                print("    %-10s <= hint/name @%#x" % (nm, th))
                i += 1
            off += 20
    return 0


if __name__ == "__main__":
    for p in sys.argv[1:]:
        parse(p)

#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""解析根目录索引（INDEX_ROOT + INDEX_ALLOCATION）。"""
import struct

img = open("assets/ntfs.part", "rb").read()
csize, recsize, irsize = 4096, 1024, 4096
MFT_LCN = 4


def raw(lcn, off, size):
    s = lcn * csize + off
    return img[s:s + size]


def fixup(r, size):
    uo, uc = struct.unpack_from("<HH", r, 4)
    if uo <= 0 or uo + uc * 2 > size or uc < 2:
        return bytes(r)
    r = bytearray(r)
    for i in range(1, uc):
        o = i * 512 - 2
        if o + 1 >= size:
            break
        r[o] = r[uo + i * 2]
        r[o + 1] = r[uo + i * 2 + 1]
    return bytes(r)


def attrs(r):
    i = struct.unpack_from("<H", r, 0x14)[0]
    while i + 8 < recsize:
        t, l = struct.unpack_from("<II", r, i)
        if l <= 0 or i + l > recsize or t == 0xFFFFFFFF:
            break
        yield t, i, l
        i += l


def runs(b):
    out, i, vcn, lcn = [], 0, 0, 0
    while i < len(b) and b[i] != 0:
        lb, ob = b[i] & 0xF, (b[i] >> 4) & 0xF
        i += 1
        if lb == 0 or ob == 0 or i + lb + ob > len(b):
            break
        ln = int.from_bytes(b[i:i + lb], "little")
        off = int.from_bytes(b[i + lb:i + lb + ob], "little", signed=True)
        lcn += off
        out.append((vcn, lcn, ln))
        vcn += ln
        i += lb + ob
    return out


def rec(n):
    ofs = n * recsize
    vcn, off = divmod(ofs, csize)
    return fixup(raw(MFT_LCN + vcn, off, recsize), recsize)


r5 = rec(5)
print("rec5 ok", r5[0:4])
for t, i, l in attrs(r5):
    print(" attr %08x len %3d nonres %d" % (t, l, r5[i + 8]))

t, i, l = [x for x in attrs(r5) if x[0] == 0x90][0]
vlen, voff = struct.unpack_from("<IH", r5, i + 0x10)
v = r5[i + voff:i + voff + vlen]
eoff, elen = struct.unpack_from("<II", v, 0x10)
print("INDEX_ROOT eoff=%d elen=%d" % (eoff, elen))


def walk(base, tag):
    off = 0
    while off + 0x10 <= len(base):
        el, klen, flags = struct.unpack_from("<HHI", base, off + 8)
        if el == 0:
            break
        if flags & 2:
            print("  %s end entry flags=%d" % (tag, flags))
        elif klen >= 0x42:
            fn = base[off + 0x10:off + 0x10 + klen]
            nl = fn[0x40]
            print("  %s file %-20s size=%d" % (
                tag, fn[0x42:0x42 + nl * 2].decode("utf-16-le", "replace"),
                struct.unpack_from("<Q", fn, 0x30)[0]))
        else:
            print("  %s idxptr len=%d" % (tag, el))
        off += el


walk(v[eoff:eoff + elen], "root")

a = [x for x in attrs(r5) if x[0] == 0xA0]
if a:
    t, i, l = a[0]
    print("A0 nonres", r5[i + 8])
    if r5[i + 8]:
        rl = struct.unpack_from("<H", r5, i + 0x20)[0]
        real = struct.unpack_from("<Q", r5, i + 0x30)[0]
        rr = runs(r5[i + rl:i + l])
        print(" A0 real=%d runs=%s" % (real, rr))
        for k in range(min(real // irsize, 4)):
            vcn = k * (irsize // csize)
            lcn = None
            for v0, l0, n0 in rr:
                if v0 <= vcn < v0 + n0:
                    lcn = l0 + vcn - v0
                    break
            if lcn is None:
                break
            blk = fixup(raw(lcn, 0, irsize), irsize)
            bo = struct.unpack_from("<I", blk, 0x18)[0]
            be = struct.unpack_from("<I", blk, 0x1C)[0]
            print(" block %d sig=%s eoff=%d elen=%d" % (k, blk[0:4], bo, be))
            walk(blk[0x18 + bo:0x18 + bo + be], "blk%d" % k)

#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""离线调试 ntfs.c 的解析逻辑：直接读 assets/ntfs.part。"""
import struct
import sys

p = sys.argv[1] if len(sys.argv) > 1 else "assets/ntfs.part"
img = open(p, "rb").read()

bs = img[0:512]
print("OEM", bs[3:11])
bps = struct.unpack_from("<H", bs, 0x0B)[0]
spc = bs[0x0D]
csize = bps * spc
mft_lcn = struct.unpack_from("<I", bs, 0x30)[0]
c1 = struct.unpack_from("<b", bs, 0x40)[0]
c2 = struct.unpack_from("<b", bs, 0x44)[0]
recsize = c1 * csize if c1 > 0 else 1 << (-c1)
irsize = c2 * csize if c2 > 0 else 1 << (-c2)
print("bps=%d spc=%d csize=%d mft_lcn=%d recsize=%d irsize=%d" % (bps, spc, csize, mft_lcn, recsize, irsize))


def raw(lcn, off, size):
    start = lcn * csize + off
    return img[start:start + size]


def fixup(r, size):
    uo, uc = struct.unpack_from("<HH", r, 4)
    if uo <= 0 or uo + uc * 2 > size or uc < 2:
        return r
    r = bytearray(r)
    for i in range(1, uc):
        o = i * 512 - 2
        if o + 1 >= size:
            break
        r[o] = r[uo + i * 2]
        r[o + 1] = r[uo + i * 2 + 1]
    return bytes(r)


rec = fixup(raw(mft_lcn, 0, recsize), recsize)
print("sig", rec[0:4])


def attrs(r, rsize):
    ao = struct.unpack_from("<H", r, 0x14)[0]
    i = ao
    while i + 8 < rsize:
        t, l = struct.unpack_from("<II", r, i)
        if l <= 0 or i + l > rsize or t == 0xFFFFFFFF:
            break
        yield t, i, l
        i += l


def parse_runs(b):
    runs = []
    i = 0
    vcn = 0
    lcn = 0
    while i < len(b) and b[i] != 0:
        lb = b[i] & 0xF
        ob = (b[i] >> 4) & 0xF
        i += 1
        if lb == 0 or ob == 0 or i + lb + ob > len(b):
            break
        ln = int.from_bytes(b[i:i + lb], "little")
        off = int.from_bytes(b[i + lb:i + lb + ob], "little", signed=True)
        lcn += off
        runs.append((vcn, lcn, ln))
        vcn += ln
        i += lb + ob
    return runs


for t, i, l in attrs(rec, recsize):
    print("attr %08x len %d nonres %d" % (t, l, rec[i + 8]))
a = [(t, i, l) for (t, i, l) in attrs(rec, recsize) if t == 0x80][0]
rl = struct.unpack_from("<H", rec, a[1] + 0x20)[0]
runs = parse_runs(rec[a[1] + rl:a[1] + a[2]])
print("MFT runs", runs[:5])


def vcn2lcn(vcn):
    for v, l, n in runs:
        if v <= vcn < v + n:
            return l + (vcn - v)
    return None


def read_rec(n):
    ofs = n * recsize
    vcn, off = divmod(ofs, csize)
    lcn = vcn2lcn(vcn)
    if lcn is None:
        return None
    return fixup(raw(lcn, off, recsize), recsize)


r5 = read_rec(5)
print("rec5 sig", r5[0:4], "flags", hex(struct.unpack_from("<H", r5, 0x16)[0]))
for t, i, l in attrs(r5, recsize):
    print("  attr %08x len %d nonres %d" % (t, l, r5[i + 8]))

ir = [x for x in attrs(r5, recsize) if x[0] == 0x90]
if ir:
    t, i, l = ir[0]
    vlen, voff = struct.unpack_from("<IH", r5, i + 0x10)
    v = r5[i + voff:i + voff + vlen]
    eoff, elen = struct.unpack_from("<II", v, 0x10)
    print("INDEX_ROOT vlen=%d eoff=%d elen=%d first16=%s" % (vlen, eoff, elen, v[:16].hex()))
    base = v[0x10 + eoff:0x10 + eoff + elen]
    off = 0
    while off + 0x10 <= len(base):
        elen2, klen, flags = struct.unpack_from("<HHI", base, off + 8)
        print("  entry elen=%d klen=%d flags=%d" % (elen2, klen, flags))
        if elen2 == 0:
            break
        if not (flags & 2):
            fn = base[off + 0x10:off + 0x10 + klen]
            nl = fn[0x40]
            print("    name", fn[0x42:0x42 + nl * 2].decode("utf-16-le", "replace"),
                  "size", struct.unpack_from("<Q", fn, 0x30)[0])
        off += elen2

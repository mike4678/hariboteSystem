#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""检查 MyOS 磁盘镜像的分区表（MBR / GPT），并校验 GPT 的 CRC32。

用法: python gptcheck.py myos-gpt.img
"""
import struct
import sys
import uuid
import zlib

SECTOR = 512


def crc(b):
    return zlib.crc32(b) & 0xFFFFFFFF


def show_mbr(d):
    print("MBR entries:")
    for i in range(4):
        e = d[446 + i * 16:446 + i * 16 + 16]
        typ = e[4]
        if typ == 0:
            continue
        lba, n = struct.unpack_from("<II", e, 8)
        print("  [%d] boot=%02X type=%02X lba=%d sectors=%d" % (i, e[0], typ, lba, n))


def check_gpt(d):
    hdr = d[1 * SECTOR:2 * SECTOR]
    if hdr[0:8] != b"EFI PART":
        print("no GPT header at LBA1")
        return False
    hs = struct.unpack_from("<I", hdr, 12)[0]
    want = struct.unpack_from("<I", hdr, 16)[0]
    tmp = bytearray(hdr[:hs])
    struct.pack_into("<I", tmp, 16, 0)
    got = crc(bytes(tmp))
    print("GPT header: size=%d crc=%08X calc=%08X %s" % (hs, want, got, "OK" if got == want else "BAD"))
    my_lba, alt_lba = struct.unpack_from("<QQ", hdr, 24)
    first_u, last_u = struct.unpack_from("<QQ", hdr, 40)
    ent_lba = struct.unpack_from("<Q", hdr, 72)[0]
    num, esz = struct.unpack_from("<II", hdr, 80)
    ecrc = struct.unpack_from("<I", hdr, 88)[0]
    print("  my=%d alt=%d first=%d last=%d ent_lba=%d num=%d size=%d" %
          (my_lba, alt_lba, first_u, last_u, ent_lba, num, esz))
    ents = d[ent_lba * SECTOR:ent_lba * SECTOR + num * esz]
    print("  entries crc=%08X calc=%08X %s" % (ecrc, crc(ents), "OK" if crc(ents) == ecrc else "BAD"))
    for i in range(num):
        e = ents[i * esz:(i + 1) * esz]
        if e[0:16] == b"\0" * 16:
            continue
        first, last = struct.unpack_from("<QQ", e, 32)
        name = e[56:128].decode("utf-16-le", "replace").rstrip("\0")
        print("  #%d %s first=%d last=%d (%d sec) name=%r" %
              (i, uuid.UUID(bytes_le=bytes(e[0:16])), first, last, last - first + 1, name))
    # backup
    bak = d[alt_lba * SECTOR:alt_lba * SECTOR + SECTOR]
    if bak[0:8] == b"EFI PART":
        tmp = bytearray(bak[:hs])
        bw = struct.unpack_from("<I", bak, 16)[0]
        struct.pack_into("<I", tmp, 16, 0)
        print("backup header at %d: crc %s" % (alt_lba, "OK" if crc(bytes(tmp)) == bw else "BAD"))
        bent = struct.unpack_from("<Q", bak, 72)[0]
        bents = d[bent * SECTOR:bent * SECTOR + num * esz]
        print("  backup entries at %d: crc %s" % (bent, "OK" if crc(bents) == ecrc else "BAD"))
    else:
        print("backup header missing")
        return False
    return got == want and crc(ents) == ecrc


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "myos-gpt.img"
    d = open(path, "rb").read()
    print("image: %s (%.1f MB, %d sectors)" % (path, len(d) / 1048576.0, len(d) // SECTOR))
    show_mbr(d)
    print()
    ok = check_gpt(d)
    print("\nRESULT:", "GPT OK" if ok else "GPT problem")


if __name__ == "__main__":
    main()

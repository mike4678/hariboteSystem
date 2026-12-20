#!/usr/bin/env python3
"""mkiso.py - 生成 MyOS 安装光盘 ISO（El Torito 无仿真引导）

ISO 结构：
  LBA 0-15   系统区（全 0）
  LBA 16     主卷描述符 (PVD)
  LBA 17     引导记录卷描述符 (El Torito)
  LBA 18     卷描述符结束符
  LBA 19     引导目录 (boot catalog)
  LBA 20     cdBOOT 引导镜像（4 个 2048 字节扇区）
  LBA 24     根目录记录（1 扇区）
  LBA 40+    整块硬盘镜像（原样拷贝，安装程序逐块写到硬盘 0）

用法：
  python tools\\mkiso.py [--disk myos.img] [--boot cdboot.bin] [--out myos-install.iso]
"""
import argparse
import os
import struct
import sys

SEC = 2048
BOOT_LBA = 20
BOOT_SECS = 4
ROOT_LBA = 24
PVD_LBA = 16
BRVD_LBA = 17
TERM_LBA = 18
CAT_LBA = 19
SRC_LBA = 40


def both16(v):
    return struct.pack('<H', v) + struct.pack('>H', v)


def both32(v):
    return struct.pack('<I', v) + struct.pack('>I', v)


def dirrec(lba, size, is_dir, name=b'\x00'):
    r = bytearray(34)
    r[0] = 34
    r[2:10] = both32(lba)
    r[10:18] = both32(size)
    r[25] = 0x02 if is_dir else 0x00
    r[28:32] = both16(1)
    r[32] = 1
    r[33] = len(name)
    return bytes(r) + name


def build_pvd(total_blocks):
    p = bytearray(SEC)
    p[0] = 1
    p[1:6] = b'CD001'
    p[6] = 1
    p[8:40] = b' '*32
    p[40:72] = b'MYOS_2026'.ljust(32)
    p[80:88] = both32(total_blocks)
    p[120:124] = both16(1)
    p[124:128] = both16(1)
    p[128:132] = both16(SEC)
    p[132:140] = both32(0)
    p[140:144] = struct.pack('<I', 1)
    p[148:152] = struct.pack('<I', 1)
    rec = dirrec(ROOT_LBA, SEC, True)
    p[156:156+len(rec)] = rec
    p[881] = 1
    return bytes(p)


def build_brvd():
    b = bytearray(SEC)
    b[0] = 0
    b[1:6] = b'CD001'
    b[6] = 1
    b[7:31] = b'EL TORITO SPECIFICATION'
    b[71:75] = struct.pack('<I', CAT_LBA)
    return bytes(b)


def build_term():
    t = bytearray(SEC)
    t[0] = 0xFF
    t[1:6] = b'CD001'
    t[6] = 1
    return bytes(t)


def build_catalog():
    c = bytearray(SEC)
    # 校验条目
    e = bytearray(32)
    e[0] = 0x01
    e[1] = 0x00
    e[4:28] = b'MyOS 2026 Setup CD'.ljust(24)
    e[0x1E] = 0x55
    e[0x1F] = 0xAA
    s = sum(struct.unpack('<16H', bytes(e))) & 0xFFFF
    e[0x1C:0x1E] = struct.pack('<H', (0x10000 - s) & 0xFFFF)
    c[0:32] = e
    # 初始/默认条目：无仿真，装载段 0x07C0，4 个扇区
    d = bytearray(32)
    d[0] = 0x88
    d[1] = 0x00
    d[2:4] = struct.pack('<H', 0x07C0)
    d[4] = 0
    d[6:8] = struct.pack('<H', BOOT_SECS)
    d[8:12] = struct.pack('<I', BOOT_LBA)
    c[32:64] = d
    return bytes(c)


def build_rootdir():
    r = bytearray(SEC)
    self_rec = dirrec(ROOT_LBA, SEC, True, b'\x00')
    par_rec = dirrec(ROOT_LBA, SEC, True, b'\x01')
    r[0:len(self_rec)] = self_rec
    r[len(self_rec):len(self_rec)+len(par_rec)] = par_rec
    return bytes(r)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--disk', default=r'E:\OSDev\myos\myos.img')
    ap.add_argument('--boot', default=r'E:\OSDev\myos\tools\cdboot.bin')
    ap.add_argument('--out', default=r'E:\OSDev\myos\myos-install.iso')
    a = ap.parse_args()

    disk = open(a.disk, 'rb').read()
    rem = len(disk) % SEC
    if rem:
        disk += b'\x00' * (SEC - rem)
    nblocks = len(disk) // SEC
    if nblocks * 4 > 0xFFFFFFFF:
        print('disk too big for CHS-free LBA', file=sys.stderr)
        return 1

    boot = open(a.boot, 'rb').read()
    if len(boot) > BOOT_SECS * SEC:
        print('boot image too big: %d' % len(boot), file=sys.stderr)
        return 1
    boot = boot.ljust(BOOT_SECS * SEC, b'\x00')

    total = SRC_LBA + nblocks
    out = bytearray(total * SEC)
    out[PVD_LBA*SEC:(PVD_LBA+1)*SEC] = build_pvd(total)
    out[BRVD_LBA*SEC:(BRVD_LBA+1)*SEC] = build_brvd()
    out[TERM_LBA*SEC:(TERM_LBA+1)*SEC] = build_term()
    out[CAT_LBA*SEC:(CAT_LBA+1)*SEC] = build_catalog()
    out[ROOT_LBA*SEC:(ROOT_LBA+1)*SEC] = build_rootdir()
    out[BOOT_LBA*SEC:(BOOT_LBA+BOOT_SECS)*SEC] = boot
    out[SRC_LBA*SEC:] = disk

    with open(a.out, 'wb') as f:
        f.write(out)
    print('iso   : %s' % a.out)
    print('size  : %d bytes (%.1f MB)' % (len(out), len(out)/1048576.0))
    print('blocks: %d  (src_lba=%d, boot_lba=%d, boot %d B)' % (nblocks, SRC_LBA, BOOT_LBA, len(boot)))
    return 0


if __name__ == '__main__':
    sys.exit(main())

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
PVD_LBA = 16
BRVD_LBA = 17
SVD_LBA = 18
TERM_LBA = 19
CAT_LBA = 20
BOOT_LBA = 21
BOOT_SECS = 4
ROOT_LBA = 25
README_LBA = 26
JROOT_LBA = 27
JSUB_LBA = 28
JREADME_LBA = 29
JCH_LBA = 30
JEXE_LBA = 31
SRC_LBA = 40

# Joliet names are UCS-2 code points, kept as hex here so this builder stays
# pure ASCII: JCH_NAME = 'install-notes.txt' with Chinese characters,
# JSUB_NAME = the folder name ('driver' with Chinese characters).
def ju(text):
    return ''.join(chr(int(x, 16)) for x in text.split())


JCH_NAME = ju('5B89 88C5 8BF4 660E 002E 0074 0078 0074')
JSUB_NAME = ju('9A71 52A8')


def both16(v):
    return struct.pack('<H', v) + struct.pack('>H', v)


def both32(v):
    return struct.pack('<I', v) + struct.pack('>I', v)


def dirrec(lba, size, is_dir, name=b'\x00'):
    # ISO9660 directory record: 33 byte header, then the file identifier,
    # padded so that the total length is even.  (The old builder kept the
    # total length at 34 and stored the identifier length one byte off, so
    # readers that follow the spec -- including MyOS itself -- saw only the
    # first record of every directory.)
    n = len(name)
    total = 33 + n
    if total % 2:
        total += 1
    r = bytearray(total)
    r[0] = total
    r[2:10] = both32(lba)
    r[10:18] = both32(size)
    r[25] = 0x02 if is_dir else 0x00
    r[28:32] = both16(1)
    r[32] = n
    r[33:33+n] = name
    return bytes(r)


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


def jname(text, versioned=False):
    """Joliet identifier: UCS-2 big endian; files carry a version suffix"""
    if versioned:
        text = text + ';1'
    return text.encode('utf-16-be')


def build_svd(total_blocks):
    p = bytearray(SEC)
    p[0] = 2                       # supplementary volume descriptor
    p[1:6] = b'CD001'
    p[6] = 1
    p[8:40] = b' '*32
    vid = 'MYOS_2026'.encode('utf-16-be')[:32]
    p[40:40+len(vid)] = vid
    p[80:88] = both32(total_blocks)
    p[88:91] = b'%/@'              # Joliet level 3
    p[120:124] = both16(1)
    p[124:128] = both16(1)
    p[128:132] = both16(SEC)
    p[132:140] = both32(0)
    p[140:144] = struct.pack('<I', 1)
    p[148:152] = struct.pack('<I', 1)
    rec = dirrec(JROOT_LBA, SEC, True)
    p[156:156+len(rec)] = rec
    p[881] = 1
    return bytes(p)


def build_jroot(img_len, ch_len, exe_len):
    r = bytearray(SEC)
    recs = [
        dirrec(JROOT_LBA, SEC, True),
        dirrec(JROOT_LBA, SEC, True),
        dirrec(JCH_LBA, ch_len, False, jname(JCH_NAME, True)),
        dirrec(SRC_LBA, img_len, False, jname('MYOS.IMG', True)),
        dirrec(JSUB_LBA, SEC, True, jname(JSUB_NAME)),
        dirrec(JEXE_LBA, exe_len, False, jname('HELLO.EXE', True)),
    ]
    off = 0
    for rec in recs:
        r[off:off+len(rec)] = rec
        off += len(rec)
    return bytes(r)


def build_jsub():
    r = bytearray(SEC)
    recs = [
        dirrec(JSUB_LBA, SEC, True),
        dirrec(JROOT_LBA, SEC, True),
        dirrec(JREADME_LBA, SEC, False, jname('README.TXT', True)),
    ]
    off = 0
    for rec in recs:
        r[off:off+len(rec)] = rec
        off += len(rec)
    return bytes(r)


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


def readme_text(disk_bytes):
    lines = [
        'MyOS 2026 install disc',
        '======================',
        '',
        'MYOS.IMG   raw disk image, written block by block by the installer.',
        '           the disc also carries a Joliet tree, so long file names',
        '           (including Chinese ones) show up in the file manager.',
        '           size: %d bytes' % disk_bytes,
        'README.TXT this file',
        '',
        'Boot the disc and the installer copies MYOS.IMG onto hard disk 0.',
        'Inside MyOS the disc shows up as a read-only ISO9660 volume:',
        '  cdrom            - drive and volume info',
        '  isols [path]     - list a directory',
        '  isocat <file>    - print a text file',
        '',
    ]
    return ('\r\n'.join(lines)).encode('ascii', 'replace')


def build_rootdir(readme_len, img_len, exe_len):
    r = bytearray(SEC)
    recs = [
        dirrec(ROOT_LBA, SEC, True, b'\x00'),
        dirrec(ROOT_LBA, SEC, True, b'\x01'),
        dirrec(README_LBA, readme_len, False, b'README.TXT;1'),
        dirrec(SRC_LBA, img_len, False, b'MYOS.IMG;1'),
        dirrec(JEXE_LBA, exe_len, False, b'HELLO.EXE;1'),
    ]
    off = 0
    for rec in recs:
        r[off:off+len(rec)] = rec
        off += len(rec)
    return bytes(r)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--disk', default=r'E:\OSDev\myos\myos.img')
    ap.add_argument('--boot', default=r'E:\OSDev\myos\tools\cdboot.bin')
    ap.add_argument('--out', default=r'E:\OSDev\myos\myos-install.iso')
    ap.add_argument('--exe', default=r'E:\OSDev\myos\exe\hello.exe')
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
    out[SVD_LBA*SEC:(SVD_LBA+1)*SEC] = build_svd(total)
    out[TERM_LBA*SEC:(TERM_LBA+1)*SEC] = build_term()
    out[CAT_LBA*SEC:(CAT_LBA+1)*SEC] = build_catalog()
    readme = readme_text(len(disk))
    if len(readme) > SEC:
        readme = readme[:SEC]
    jch = ('MyOS 2026 Joliet sample.\r\n'
           'This file lives in a Joliet tree; the file NAME is Chinese,\r\n'
           'decoded through U2G.TBL and drawn with the GBK font.\r\n').encode('ascii')
    jrm = readme[:SEC]
    exe = open(a.exe, 'rb').read()
    if len(exe) > SEC:
        exe = exe[:SEC]
    exe_len = len(exe)
    exe = exe.ljust(SEC, b'\x00')
    out[ROOT_LBA*SEC:(ROOT_LBA+1)*SEC] = build_rootdir(len(readme), len(disk), exe_len)
    out[JROOT_LBA*SEC:(JROOT_LBA+1)*SEC] = build_jroot(len(disk), len(jch), exe_len)
    out[JEXE_LBA*SEC:(JEXE_LBA+1)*SEC] = exe
    out[JSUB_LBA*SEC:(JSUB_LBA+1)*SEC] = build_jsub()
    out[JREADME_LBA*SEC:JREADME_LBA*SEC+len(jrm)] = jrm
    out[JCH_LBA*SEC:JCH_LBA*SEC+len(jch)] = jch
    out[README_LBA*SEC:README_LBA*SEC+len(readme)] = readme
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

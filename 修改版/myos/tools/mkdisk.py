#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""MyOS 硬盘镜像生成器

用法:  python mkdisk.py [--vhd]

流程:
  1. 建立 64MB 磁盘镜像 (MBR + 一个 FAT32 主分区)
  2. 写入 FAT32 的 BPB / FSInfo / 双份 FAT / 根目录
  3. 把 haribote.sys 放在数据区最前面的连续簇里，并把它的 LBA 与扇区数
     回填进分区引导扇区(VBR)的磁盘地址包
  4. --vhd 时额外生成固定 VHD (可直接在 Windows 资源管理器里挂载)
"""

import os
import struct
import sys
import time
import uuid
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

SECTOR = 512
DISK_SECTORS = 192 * 1024 * 1024 // SECTOR    # 192MB（末尾留出空闲区，用于演示新建分区）
PART_START = 2048
RESERVED = 32
NUM_FATS = 2
SPC = 1                                        # 每簇 1 扇区 = 512B
PART_SECTORS = 129024                          # FAT32 分区 63MB
PART2_START = 133120                           # NTFS 分区起点（1MB 对齐）
PART2_SECTORS = 122880                         # NTFS 分区 60MB
NTFS_PART = "assets/ntfs.part"                 # 由 tools/mkntfs.sh 生成

# 引导扇区内固定位置（与 ipl32.nas 一致）
DAP_OFF = 0x1B0

FILES = [
    ("HARIBOTE.SYS", "haribote/haribote.sys"),
    ("HZK16.FNT",    "assets/HZK16.FNT"),
    ("HELLO.EXE",    "exe/hello.exe"),
    ("MYDLL.DLL",    "exe/mydll.dll"),
    ("IMPORT.EXE",   "exe/import.exe"),
    ("A.HRB",        "a/a.hrb"),
    ("HELLO3.HRB",   "hello3/hello3.hrb"),
    ("HELLO4.HRB",   "hello4/hello4.hrb"),
    ("HELLO5.HRB",   "hello5/hello5.hrb"),
    ("WINHELO.HRB",  "winhelo/winhelo.hrb"),
    ("WINHELO2.HRB", "winhelo2/winhelo2.hrb"),
    ("WINHELO3.HRB", "winhelo3/winhelo3.hrb"),
    ("STAR1.HRB",    "star1/star1.hrb"),
    ("STARS.HRB",    "stars/stars.hrb"),
    ("STARS2.HRB",   "stars2/stars2.hrb"),
    ("LINES.HRB",    "lines/lines.hrb"),
    ("WALK.HRB",     "walk/walk.hrb"),
    ("NOODLE.HRB",   "noodle/noodle.hrb"),
    ("BEEPDOWN.HRB", "beepdown/beepdown.hrb"),
    ("COLOR.HRB",    "color/color.hrb"),
    ("COLOR2.HRB",   "color2/color2.hrb"),
    ("SOSU.HRB",     "sosu/sosu.hrb"),
    ("SOSU2.HRB",    "sosu2/sosu2.hrb"),
    ("SOSU3.HRB",    "sosu3/sosu3.hrb"),
    ("TYPE.HRB",     "type/type.hrb"),
    ("IROHA.HRB",    "iroha/iroha.hrb"),
    ("CHKLANG.HRB",  "chklang/chklang.hrb"),
    ("NOTREC.HRB",   "notrec/notrec.hrb"),
    ("BBALL.HRB",    "bball/bball.hrb"),
    ("INVADER.HRB",  "invader/invader.hrb"),
    ("CALC.HRB",     "calc/calc.hrb"),
    ("TVIEW.HRB",    "tview/tview.hrb"),
    ("MMLPLAY.HRB",  "mmlplay/mmlplay.hrb"),
    ("GVIEW.HRB",    "gview/gview.hrb"),
    ("KIRAKIRA.MML", "mmldata/kirakira.mml"),
    ("FUJISAN.MML",  "mmldata/fujisan.mml"),
    ("DAIGO.MML",    "mmldata/daigo.mml"),
    ("DAIKU.MML",    "mmldata/daiku.mml"),
    ("FUJISAN.JPG",  "pictdata/fujisan.jpg"),
    ("NIGHT.BMP",    "pictdata/night.bmp"),
    ("NIHONGO.FNT",  "nihongo/nihongo.fnt"),
]

README = (
    "MyOS 8.0  -  30 days OS core + FAT32 + GPT\r\n"
    "\r\n"
    "This volume is a real FAT32 partition on a 128MB ATA disk.\r\n"
    "Boot chain: MBR -> FAT32 VBR -> haribote.sys -> kernel.\r\n"
    "The kernel talks to the disk with ATA PIO (LBA28) and mounts\r\n"
    "this FAT32 volume itself: dir / df / type / write / del all\r\n"
    "go through the FAT32 driver, including writing the FAT and\r\n"
    "directory entries back to disk.\r\n"
    "\r\n"
    "The kernel also understands GPT (GUID Partition Table):\r\n"
    "header + entry CRC32, 128 entries, backup header/array at the\r\n"
    "end of the disk, and it can convert an MBR disk to GPT from\r\n"
    "the Disk Management window.\r\n"
    "\r\n"
    "You can mount this image in Windows and see the same files.\r\n"
)

GPT_TYPE_BASIC = "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7"
GPT_TYPE_LINUX = "0FC63DAF-8483-4772-8E79-3D69D8477DE4"


def gpt_guid(s):
    """GPT 里的 GUID 是混合端序：前三段小端，后两段大端（= UUID.bytes_le）"""
    return uuid.UUID(s).bytes_le


def build_gpt_structures(put, total_sectors, linux_part=None):
    """写 GPT 主头(LBA1) + 项数组(LBA2..33) + 备份项数组 + 备份头(最后扇区)"""
    ent = bytearray(128 * 128)

    def set_ent(i, type_guid, first, last, name):
        off = i * 128
        ent[off:off + 16] = gpt_guid(type_guid)
        ent[off + 16:off + 32] = uuid.uuid4().bytes_le
        struct.pack_into("<Q", ent, off + 32, first)
        struct.pack_into("<Q", ent, off + 40, last)
        nm = name.encode("utf-16-le")[:72]
        ent[off + 56:off + 56 + len(nm)] = nm

    set_ent(0, GPT_TYPE_BASIC, PART_START, PART_START + PART_SECTORS - 1, "MYOS-FAT32")
    set_ent(1, GPT_TYPE_BASIC, PART2_START, PART2_START + PART2_SECTORS - 1, "MYOS-NTFS")
    if linux_part:
        set_ent(2, GPT_TYPE_LINUX, linux_part[0], linux_part[1], "MYOS-LINUX")

    ent_crc = zlib.crc32(bytes(ent)) & 0xFFFFFFFF
    disk_guid = uuid.uuid4().bytes_le
    backup_lba = total_sectors - 1
    ent_lba = 2
    ent_bak_lba = backup_lba - 32
    first_usable = 34
    last_usable = total_sectors - 34

    def mk_hdr(my_lba, alt_lba, entl):
        h = bytearray(512)
        h[0:8] = b"EFI PART"
        struct.pack_into("<I", h, 8, 0x00010000)
        struct.pack_into("<I", h, 12, 92)
        struct.pack_into("<I", h, 16, 0)
        struct.pack_into("<Q", h, 24, my_lba)
        struct.pack_into("<Q", h, 32, alt_lba)
        struct.pack_into("<Q", h, 40, first_usable)
        struct.pack_into("<Q", h, 48, last_usable)
        h[56:72] = disk_guid
        struct.pack_into("<Q", h, 72, entl)
        struct.pack_into("<I", h, 80, 128)
        struct.pack_into("<I", h, 84, 128)
        struct.pack_into("<I", h, 88, ent_crc)
        struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])) & 0xFFFFFFFF)
        return h

    put(1, mk_hdr(1, backup_lba, ent_lba))
    put(ent_lba, bytes(ent))
    put(ent_bak_lba, bytes(ent))
    put(backup_lba, mk_hdr(backup_lba, 1, ent_bak_lba))
    return ent_crc


def calc_geometry():
    """迭代求 FAT 大小与簇数"""
    fatsz = 1
    while True:
        data = PART_SECTORS - RESERVED - NUM_FATS * fatsz
        clusters = data // SPC
        need = ((clusters + 2) * 4 + SECTOR - 1) // SECTOR
        if need <= fatsz:
            break
        fatsz = need
    clusters = (PART_SECTORS - RESERVED - NUM_FATS * fatsz) // SPC
    return fatsz, clusters


def name83(name):
    base, _, ext = name.partition(".")
    return (base.ljust(8)[:8] + ext.ljust(3)[:3]).encode("ascii")


class Fat32Image:
    def __init__(self):
        self.fatsz, self.clusters = calc_geometry()
        self.data_lba = PART_START + RESERVED + NUM_FATS * self.fatsz
        self.fat = [0] * (self.fatsz * 128)
        self.fat[0] = 0x0FFFFFF8
        self.fat[1] = 0x0FFFFFFF
        self.entries = []          # (name83, attr, cluster, size)
        self.next_free = 2

    def alloc(self, nclust):
        if self.next_free + nclust > self.clusters + 2:
            raise RuntimeError("disk full")
        first = self.next_free
        for i in range(nclust):
            cl = first + i
            self.fat[cl] = (cl + 1) if i != nclust - 1 else 0x0FFFFFFF
        self.next_free += nclust
        return first

    def add_file(self, name, data, attr=0x20):
        nclust = (len(data) + SECTOR * SPC - 1) // (SECTOR * SPC)
        first = self.alloc(nclust) if nclust else 0
        self.entries.append((name83(name), attr, first, len(data)))
        return first, nclust, data

    def add_dir(self, name, nclust):
        first = self.alloc(nclust)
        self.entries.append((name83(name), 0x10, first, 0))
        return first

    def cluster_lba(self, cl):
        return self.data_lba + (cl - 2) * SPC


def build(gpt_mode=False):
    img = Fat32Image()

    # 根目录先分配（簇 2 起）
    root_cluster = 2
    root_nclust = 4
    assert img.next_free == 2
    img.add_dir("", root_nclust)
    img.entries.pop()          # 根目录本身不写目录项

    # 内核：紧跟根目录，连续存放，供引导扇区直接按扇区读
    kern = open(os.path.join(ROOT, "haribote", "haribote.sys"), "rb").read()
    kern_sectors = (len(kern) + SECTOR - 1) // SECTOR
    if kern_sectors > 900:
        raise RuntimeError("kernel too big: %d sectors" % kern_sectors)
    kern_cluster = img.alloc(kern_sectors)
    kern_lba = img.cluster_lba(kern_cluster)
    img.entries.append((name83("HARIBOTE.SYS"), 0x20, kern_cluster, len(kern)))

    # 其余文件
    blobs = [(kern_cluster, kern)]
    for name, rel in FILES[1:]:
        path = os.path.join(ROOT, rel)
        if not os.path.exists(path):
            print("  skip missing", rel)
            continue
        data = open(path, "rb").read()
        first, nclust, data = img.add_file(name, data)
        blobs.append((first, data))

    # README
    data = README.encode("ascii")
    first, nclust, data = img.add_file("README.TXT", data)
    blobs.append((first, data))

    # ---------- 组装镜像 ----------
    total = DISK_SECTORS * SECTOR
    buf = bytearray(total)

    def put(lba, data):
        off = lba * SECTOR
        buf[off:off + len(data)] = data

    # MBR
    mbr = bytearray(open(os.path.join(ROOT, "haribote", "mbr.bin"), "rb").read())
    mbr = mbr.ljust(SECTOR, b"\0")
    # 分区表
    def chs(lba):
        c = lba // (255 * 63)
        h = (lba // 63) % 255
        s = lba % 63 + 1
        return bytes([h, (s & 0x3F) | ((c >> 2) & 0xC0), c & 0xFF])

    p = bytearray(16)
    p[0] = 0x80
    p[1:4] = chs(PART_START)
    p[4] = 0x0C                        # FAT32 LBA
    p[5:8] = chs(PART_START + PART_SECTORS - 1)
    struct.pack_into("<I", p, 8, PART_START)
    struct.pack_into("<I", p, 12, PART_SECTORS)
    mbr[446:462] = p

    if gpt_mode:
        # GPT 布局：分区1 留在第一个槽位（MyOS 的 MBR 固定读第一项来引导），
        # 第二个槽位放 0xEE 保护项覆盖整盘。
        p = bytearray(16)
        p[1:4] = chs(1)
        p[4] = 0xEE
        p[5:8] = chs(min(DISK_SECTORS - 1, 0xFFFFFFFE))
        struct.pack_into("<I", p, 8, 1)
        struct.pack_into("<I", p, 12, min(DISK_SECTORS - 1, 0xFFFFFFFF))
        mbr[462:478] = p
        mbr[510:512] = b"\x55\xAA"
        put(0, mbr)
        # 3 号分区只占 2MB（Linux FS，仅用于展示 GPT 类型名），
        # 后面 60 多 MB 留空，方便在磁盘管理里演示"新建分区"。
        linux_part = (PART2_START + PART2_SECTORS, PART2_START + PART2_SECTORS + 4095)
        ent_crc = build_gpt_structures(put, DISK_SECTORS, linux_part)
        print("gpt    : entries crc %08X, backup at LBA %d" % (ent_crc, DISK_SECTORS - 1))
    else:
        # 第二个分区：NTFS (0x07)，内容来自 assets/ntfs.part
        p = bytearray(16)
        p[0] = 0x00
        p[1:4] = chs(PART2_START)
        p[4] = 0x07
        p[5:8] = chs(PART2_START + PART2_SECTORS - 1)
        struct.pack_into("<I", p, 8, PART2_START)
        struct.pack_into("<I", p, 12, PART2_SECTORS)
        mbr[462:478] = p
        mbr[510:512] = b"\x55\xAA"
        put(0, mbr)

    # VBR (分区引导扇区)
    vbr = bytearray(open(os.path.join(ROOT, "haribote", "ipl32.bin"), "rb").read())
    vbr = vbr.ljust(SECTOR, b"\0")
    struct.pack_into("<I", vbr, 28, PART_START)      # 隐藏扇区
    struct.pack_into("<I", vbr, 32, PART_SECTORS)    # 分区总扇区
    struct.pack_into("<I", vbr, 36, img.fatsz)       # 每 FAT 扇区数
    # 引导参数 (DAP)：分段循环读取，每段最多 127 扇区
    struct.pack_into("<H", vbr, DAP_OFF + 2, min(kern_sectors, 127))
    struct.pack_into("<H", vbr, DAP_OFF + 6, 0x1000)     # 缓冲段
    struct.pack_into("<I", vbr, DAP_OFF + 8, kern_lba)
    struct.pack_into("<I", vbr, DAP_OFF + 16, kern_sectors)  # 剩余总数
    put(PART_START, vbr)

    # FSInfo
    fsinfo = bytearray(SECTOR)
    struct.pack_into("<I", fsinfo, 0, 0x41615252)
    struct.pack_into("<I", fsinfo, 484, 0x61417272)
    free = sum(1 for i in range(2, img.clusters + 2) if img.fat[i] == 0)
    struct.pack_into("<I", fsinfo, 488, free)
    struct.pack_into("<I", fsinfo, 492, img.next_free)
    struct.pack_into("<I", fsinfo, 508, 0xAA550000)
    put(PART_START + 1, fsinfo)
    put(PART_START + 6, vbr)          # 备份引导扇区
    put(PART_START + 7, fsinfo)

    # FAT x2
    fatbytes = bytearray(img.fatsz * SECTOR)
    for i, v in enumerate(img.fat):
        if i * 4 + 4 > len(fatbytes):
            break
        struct.pack_into("<I", fatbytes, i * 4, v)
    put(PART_START + RESERVED, fatbytes)
    put(PART_START + RESERVED + img.fatsz, fatbytes)

    # 根目录项
    d = bytearray()
    for nm, attr, cl, size in img.entries:
        e = bytearray(32)
        e[0:11] = nm
        e[11] = attr
        struct.pack_into("<H", e, 20, (cl >> 16) & 0xFFFF)
        struct.pack_into("<H", e, 26, cl & 0xFFFF)
        struct.pack_into("<I", e, 28, size)
        d += e
    put(img.cluster_lba(root_cluster), bytes(d))

    # 文件数据
    for first, data in blobs:
        if first == 0 or not data:
            continue
        put(img.cluster_lba(first), data)

    # NTFS 分区内容（由 tools/mkntfs.sh 在 Linux 下生成）
    npart = os.path.join(ROOT, NTFS_PART)
    if os.path.exists(npart):
        nd = open(npart, "rb").read()
        put(PART2_START, nd[:PART2_SECTORS * SECTOR])
        print("ntfs   : %d bytes at LBA %d" % (min(len(nd), PART2_SECTORS * SECTOR), PART2_START))
    else:
        print("ntfs   : missing %s (partition stays empty)" % NTFS_PART)

    return bytes(buf), img, kern_sectors, kern_lba


def make_vhd(img_bytes, path):
    """固定 VHD = 原始数据 + 512 字节页脚"""
    size = len(img_bytes)
    heads, secs = 16, 63
    cyls = (size // SECTOR + heads * secs - 1) // (heads * secs)

    footer = bytearray(SECTOR)
    footer[0:8] = b"conectix"
    struct.pack_into(">I", footer, 8, 2)             # features
    struct.pack_into(">I", footer, 12, 0x00010000)   # version
    struct.pack_into(">Q", footer, 16, 0xFFFFFFFFFFFFFFFF)  # data offset
    stamp = int(time.time()) - 946684800
    struct.pack_into(">I", footer, 24, stamp)
    footer[28:32] = b"myos"
    struct.pack_into(">I", footer, 32, 0x00010000)
    footer[36:40] = b"Wi2k"
    struct.pack_into(">Q", footer, 40, size)
    struct.pack_into(">Q", footer, 48, size)
    footer[56:58] = struct.pack(">H", cyls)
    footer[58] = heads
    footer[59] = secs
    struct.pack_into(">I", footer, 60, 2)            # fixed
    footer[68:84] = os.urandom(16)
    chk = (~sum(footer)) & 0xFFFFFFFF
    struct.pack_into(">I", footer, 64, chk)

    with open(path, "wb") as f:
        f.write(img_bytes)
        f.write(footer)


def main():
    gpt_mode = "--gpt" in sys.argv
    img_bytes, img, kern_sectors, kern_lba = build(gpt_mode)
    out_img = os.path.join(ROOT, "myos-gpt.img" if gpt_mode else "myos.img")
    with open(out_img, "wb") as f:
        f.write(img_bytes)
    print("kernel : %d sectors at LBA %d" % (kern_sectors, kern_lba))
    print("fat    : %d sectors/FAT, %d clusters, data at LBA %d"
          % (img.fatsz, img.clusters, img.data_lba))
    print("table  : %s" % ("GPT" if gpt_mode else "MBR"))
    print("image  : %s (%.1f MB)" % (out_img, len(img_bytes) / 1048576))
    if "--vhd" in sys.argv:
        out_vhd = os.path.join(ROOT, "myos-gpt.vhd" if gpt_mode else "myos.vhd")
        make_vhd(img_bytes, out_vhd)
        print("vhd    : %s" % out_vhd)


if __name__ == "__main__":
    main()



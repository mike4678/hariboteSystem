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

# 根目录文件：[(8.3 名, 相对路径)]（内核 SystemKernel.exe 单独写入，见 build()）
ROOT_FILES = [
    ("GB18030.FNT", "assets/GB18030.FNT"),
    ("U2G.TBL",     "assets/U2G.TBL"),
    ("HZK16.FNT",    "assets/HZK16.FNT"),
    ("WALL.BMP",     "assets/WALL.BMP"),
    ("TEST.JPG",     "assets/TEST.JPG"),
    ("TEST.WAV",     "assets/TEST.WAV"),
    ("FILE2.FNT",    "assets/FONT2.FNT"),
    ("U.TXT", "assets/U.TXT"),
    ("UPLOAD.TXT", "assets/UPLOAD.TXT"),
    ("UPDATE.PKG", "assets/UPDATE.PKG"),
    ("WALL1.JPG",    "assets/WALL1.JPG"),
    ("NIHONGO.FNT",  "nihongo/nihongo.fnt"),
    ("KIRAKIRA.MML", "mmldata/kirakira.mml"),
    ("FUJISAN.MML",  "mmldata/fujisan.mml"),
    ("DAIGO.MML",    "mmldata/daigo.mml"),
    ("DAIKU.MML",    "mmldata/daiku.mml"),
    ("FUJISAN.JPG",  "pictdata/fujisan.jpg"),
    ("NIGHT.BMP",    "pictdata/night_.bmp"),
    ("GVIEW.EXE",    "gview/gview.exe"),
]

# 子目录文件：{目录路径: [(8.3 名, 相对路径)]}
DIR_FILES = {
    "SYSTEM": [
        ("HELLO.EXE",  "exe/hello.exe"),
        ("IMPORT.EXE", "exe/import.exe"),
        ("MYDLL.DLL",  "exe/mydll.dll"),
        ("DWM.EXE",    "dwm/dwm.exe"),
    ],
    "USERFOLDER/ADMIN/DESKTOP": [
        ("A.EXE",        "a/a.exe"),
        ("HELLO3.EXE",   "hello3/hello3.exe"),
        ("HELLO4.EXE",   "hello4/hello4.exe"),
        ("HELLO5.EXE",   "hello5/hello5.exe"),
        ("WINHELO.EXE",  "winhelo/winhelo.exe"),
        ("WINHELO2.EXE", "winhelo2/winhelo2.exe"),
        ("WINHELO3.EXE", "winhelo3/winhelo3.exe"),
        ("STAR1.EXE",    "star1/star1.exe"),
        ("STARS.EXE",    "stars/stars.exe"),
        ("STARS2.EXE",   "stars2/stars2.exe"),
        ("LINES.EXE",    "lines/lines.exe"),
        ("WALK.EXE",     "walk/walk.exe"),
        ("NOODLE.EXE",   "noodle/noodle.exe"),
        ("BEEPDOWN.EXE", "beepdown/beepdown.exe"),
        ("COLOR.EXE",    "color/color.exe"),
        ("COLOR2.EXE",   "color2/color2.exe"),
        ("SOSU.EXE",     "sosu/sosu.exe"),
        ("SOSU2.EXE",    "sosu2/sosu2.exe"),
        ("SOSU3.EXE",    "sosu3/sosu3.exe"),
        ("TYPE.EXE",     "type/type.exe"),
        ("IROHA.EXE",    "iroha/iroha.exe"),
        ("CHKLANG.EXE",  "chklang/chklang.exe"),
        ("NOTREC.EXE",   "notrec/notrec.exe"),
        ("BBALL.EXE",    "bball/bball.exe"),
        ("INVADER.EXE",  "invader/invader.exe"),
        ("CALC.EXE",     "calc/calc.exe"),
        ("TVIEW.EXE",    "tview/tview.exe"),
        ("MMLPLAY.EXE",  "mmlplay/mmlplay.exe"),
        # 硬限制 7：记事本对外名字与 Windows 一致（NOTEPAD.EXE 是合法 8.3，无需短名截断）。
        # 构建产物仍叫 note.exe，只有盘上的用户可见名要求同名。
        ("NOTEPAD.EXE",  "note/note.exe"),
    ],
}

README = (
    "MyOS 8.0  -  30 days OS core + FAT32 + GPT\r\n"
    "\r\n"
    "This volume is a real FAT32 partition on a 128MB ATA disk.\r\n"
    "Boot chain: MBR -> FAT32 VBR -> SystemKernel.exe -> kernel.\r\n"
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
        self.next_free = 2
        # 目录树：路径 -> 簇号；簇号 -> 目录项 [(name83, attr, cluster, size)]
        self.dir_clu = {"/": 2}
        self.dir_ent = {2: []}

    def alloc(self, nclust):
        if self.next_free + nclust > self.clusters + 2:
            raise RuntimeError("disk full")
        first = self.next_free
        for i in range(nclust):
            cl = first + i
            self.fat[cl] = (cl + 1) if i != nclust - 1 else 0x0FFFFFFF
        self.next_free += nclust
        return first

    def ensure_dir(self, path):
        """逐级取/建目录；返回目录起始簇。目录项里补 '.' 和 '..'。"""
        key = path.strip("/")
        if key == "":
            return self.dir_clu["/"]
        if key in self.dir_clu:
            return self.dir_clu[key]
        parts = [p for p in key.split("/") if p]
        parent = self.dir_clu["/"]
        acc = ""
        for part in parts:
            acc = part if acc == "" else acc + "/" + part
            if acc not in self.dir_clu:
                first = self.alloc(2)
                self.dir_clu[acc] = first
                self.dir_ent[first] = [(".", 0x10, first, 0),
                                       ("..", 0x10, parent, 0)]
                self.dir_ent[parent].append((name83(part), 0x10, first, 0))
            parent = self.dir_clu[acc]
        return self.dir_clu[key]

    def add_file(self, name, data, attr=0x20, path="/"):
        clu = self.ensure_dir(path)
        nclust = (len(data) + SECTOR * SPC - 1) // (SECTOR * SPC)
        first = self.alloc(nclust) if nclust else 0
        self.dir_ent[clu].append((name83(name), attr, first, len(data)))
        return first, nclust, data

    def add_dir(self, name, nclust, path="/"):
        clu = self.ensure_dir(path.rstrip("/") + "/" + name) if path != "/" else self.ensure_dir("/" + name)
        return clu

    def cluster_lba(self, cl):
        return self.data_lba + (cl - 2) * SPC


def build(gpt_mode=False):
    img = Fat32Image()

    # 根目录先占 4 簇（簇 2 起），内核紧随其后
    root_cluster = 2
    img.alloc(4)
    assert img.next_free == 6

    # 内核：连续存放，供引导扇区直接按扇区读
    kern = open(os.path.join(ROOT, "haribote", "SystemKernel.exe"), "rb").read()
    kern_sectors = (len(kern) + SECTOR - 1) // SECTOR
    if kern_sectors > 1148:
        # 引导扇区把内核流式读到 0x10000 起；1148 扇区终点 0x9F800，仍在 EBDA(0x9FC00) 之下
        raise RuntimeError("kernel too big: %d sectors" % kern_sectors)
    kern_cluster = img.alloc(kern_sectors)
    kern_lba = img.cluster_lba(kern_cluster)
    img.dir_ent[root_cluster].append((name83("SYSTEMK~1.EXE"), 0x20, kern_cluster, len(kern)))

    blobs = [(kern_cluster, kern)]

    def mount(name, rel, path):
        p = os.path.join(ROOT, rel)
        if not os.path.exists(p):
            print("  skip missing", rel)
            return
        data = open(p, "rb").read()
        first, _, data = img.add_file(name, data, path=path)
        blobs.append((first, data))

    # 根目录其余文件
    for name, rel in ROOT_FILES:
        mount(name, rel, "/")

    # 子目录文件
    for path, files in DIR_FILES.items():
        for name, rel in files:
            mount(name, rel, path)

    # #52 目录规约：内核文件 / 图片 / 控制面板项（.cpl）分目录存放
    img.ensure_dir("SYSTEM/KERNEL")
    img.ensure_dir("SYSTEM/IMAGE")
    img.ensure_dir("SYSTEM/CONTROL")

    # README 挂根目录
    data = README.encode("ascii")
    first, _, data = img.add_file("README.TXT", data, path="/")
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

    # 各目录项（含 '.' / '..'），写回各自目录簇
    def make_entry(nm11, attr, cl, size):
        e = bytearray(32)
        # 名字必须正好 11 字节：整段赋值长度不等会把 entry 撑长，导致后续目录项错位
        e[0:11] = (nm11 + b"           ")[:11]
        e[11] = attr
        struct.pack_into("<H", e, 20, (cl >> 16) & 0xFFFF)
        struct.pack_into("<H", e, 26, cl & 0xFFFF)
        struct.pack_into("<I", e, 28, size)
        return bytes(e)

    for path, clu in img.dir_clu.items():
        d = bytearray()
        for nm, attr, fcl, size in img.dir_ent[clu]:
            if nm == ".":
                d += make_entry(b".           ", 0x10, clu, 0)
            elif nm == "..":
                d += make_entry(b"..          ", 0x10, fcl, 0)
            else:
                d += make_entry(nm, attr, fcl, size)
        put(img.cluster_lba(clu), bytes(d))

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
    outdir = ROOT
    for i, a in enumerate(sys.argv):
        if a == "--outdir" and i + 1 < len(sys.argv):
            outdir = sys.argv[i + 1]
        elif a.startswith("--outdir="):
            outdir = a.split("=", 1)[1]
    os.makedirs(outdir, exist_ok=True)
    img_bytes, img, kern_sectors, kern_lba = build(gpt_mode)
    img_name = "myos-gpt.img" if gpt_mode else "myos.img"
    out_img = os.path.join(outdir, img_name)
    with open(out_img, "wb") as f:
        f.write(img_bytes)
    print("kernel : %d sectors at LBA %d" % (kern_sectors, kern_lba))
    print("fat    : %d sectors/FAT, %d clusters, data at LBA %d"
          % (img.fatsz, img.clusters, img.data_lba))
    print("table  : %s" % ("GPT" if gpt_mode else "MBR"))
    print("image  : %s (%.1f MB)" % (out_img, len(img_bytes) / 1048576))
    if "--vhd" in sys.argv:
        vhd_name = "myos-gpt.vhd" if gpt_mode else "myos.vhd"
        out_vhd = os.path.join(outdir, vhd_name)
        make_vhd(img_bytes, out_vhd)
        print("vhd    : %s" % out_vhd)


if __name__ == "__main__":
    main()



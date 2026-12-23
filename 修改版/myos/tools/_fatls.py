import struct

p = r'E:\OSDev\myos\myos.img'
f = open(p, 'rb')
mbr = f.read(512)
parts = []
for i in range(4):
    e = mbr[446 + i * 16: 446 + (i + 1) * 16]
    if e[4] != 0:
        lba = struct.unpack('<I', e[8:12])[0]
        cnt = struct.unpack('<I', e[12:16])[0]
        parts.append((i + 1, e[4], lba, cnt))
print('parts', parts)

def rd(off, n):
    f.seek(off)
    return f.read(n)

pi, ptype, lba, cnt = parts[0]
base = lba * 512
bs = rd(base, 512)
bps = struct.unpack('<H', bs[11:13])[0]
spc = bs[13]
rsvd = struct.unpack('<H', bs[14:16])[0]
nfat = bs[16]
spf = struct.unpack('<I', bs[36:40])[0]
rootclus = struct.unpack('<I', bs[44:48])[0]
print('bps', bps, 'spc', spc, 'rsvd', rsvd, 'nfat', nfat, 'spf', spf, 'root', rootclus)
datastart = base + (rsvd + nfat * spf) * bps
def cluster_off(c):
    return datastart + (c - 2) * spc * bps

def lfn_short(ent):
    name = ent[0:8].decode('latin-1').rstrip()
    ext = ent[8:11].decode('latin-1').rstrip()
    return name + ('.' + ext if ext else '')

def listdir(cl):
    cur = cl
    out = []
    lfn = ''
    while True:
        data = rd(cluster_off(cur), spc * bps)
        for i in range(0, len(data), 32):
            e = data[i:i + 32]
            if e[0] == 0x00:
                return out
            if e[0] == 0xE5:
                lfn = ''
                continue
            attr = e[11]
            if attr == 0x0F:
                part = e[1:11].decode('utf-16-le', 'ignore').replace('\uffff', '')
                lfn = part + lfn
                continue
            if attr & 0x08:
                lfn = ''
                continue
            size = struct.unpack('<I', e[28:32])[0]
            out.append((lfn or lfn_short(e), lfn_short(e), attr, size))
            lfn = ''
        cur += 1
        if cur - 2 > 200:
            return out

ents = listdir(rootclus)
print('root entries', len(ents))
for n, s, a, sz in ents:
    print(repr(n), s, 'DIR' if a & 0x10 else sz)

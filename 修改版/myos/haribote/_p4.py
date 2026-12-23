import os

p = r'E:\OSDev\myos\haribote\console.c'
s = open(p, 'rb').read()
n = 0
pairs = [
    (b'atapi_ready(', b'blk_cd_ready('),
    (b'atapi_media_check(', b'blk_cd_check('),
    (b'atapi_media_present(', b'blk_cd_media('),
    (b'atapi_media_gen(', b'blk_cd_gen('),
    (b'atapi_blocks(', b'blk_cd_blocks('),
    (b'atapi_model(', b'blk_cd_model('),
    (b'atapi_eject(', b'blk_cd_eject('),
    (b'atapi_load(', b'blk_cd_load('),
]
for a, b in pairs:
    n += s.count(a)
    s = s.replace(a, b)
tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('replaced', n)

p2 = r'E:\OSDev\myos\haribote\cdrom.c'
s = open(p2, 'rb').read()
print('cdrom atapi_model', s.count(b'atapi_model('))
s = s.replace(b'atapi_model(', b'blk_cd_model(')
tmp = p2 + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p2)

# FAT32 consumers go through the block device layer
for f in ('file.c', 'ntfs.c', 'part.c'):
    q = r'E:\OSDev\myos\haribote\\' + f
    t = open(q, 'rb').read()
    c1 = t.count(b'ata_readsect(')
    c2 = t.count(b'ata_writesect(')
    t = t.replace(b'ata_readsect(', b'blk_readsect(').replace(b'ata_writesect(', b'blk_writesect(')
    tmp = q + '.tmp'
    open(tmp, 'wb').write(t)
    os.replace(tmp, q)
    print(f, c1, c2)

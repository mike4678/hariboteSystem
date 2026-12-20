"""PE32+ -> flat memory image (for loading our own kernel at ImageBase)."""
import sys, struct

src, dst = sys.argv[1], sys.argv[2]
d = open(src, 'rb').read()

pe = struct.unpack_from('<I', d, 0x3c)[0]
if d[pe:pe+4] != b'PE\0\0':
    raise SystemExit('not a PE file')

nsec = struct.unpack_from('<H', d, pe + 6)[0]
opt_size = struct.unpack_from('<H', d, pe + 20)[0]
opt = pe + 24

magic = struct.unpack_from('<H', d, opt)[0]
if magic != 0x20b:
    raise SystemExit('not PE32+ (magic=%x)' % magic)

entry_rva = struct.unpack_from('<I', d, opt + 16)[0]
image_base = struct.unpack_from('<Q', d, opt + 24)[0]
size_image = struct.unpack_from('<I', d, opt + 56)[0]
size_headers = struct.unpack_from('<I', d, opt + 60)[0]

img = bytearray(size_image)
img[:size_headers] = d[:size_headers]

sec = opt + opt_size
for i in range(nsec):
    o = sec + i * 40
    name = d[o:o+8].rstrip(b'\0').decode(errors='replace')
    vsize, va, rawsize, rawptr = struct.unpack_from('<IIII', d, o + 8)
    if rawsize:
        img[va:va + rawsize] = d[rawptr:rawptr + rawsize]
    print('  section %-8s va=0x%06x vsize=0x%06x raw=0x%06x' % (name, va, vsize, rawsize))

open(dst, 'wb').write(img)
print('IMAGE_BASE=0x%x' % image_base)
print('ENTRY_RVA=0x%x' % entry_rva)
print('ENTRY_VA=0x%x' % (image_base + entry_rva))
print('SIZE_IMAGE=%d' % size_image)

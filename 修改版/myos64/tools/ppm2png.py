import sys, zlib, struct

def read_ppm(path):
    data = open(path, 'rb').read()
    # parse header tokens
    idx = 0
    toks = []
    while len(toks) < 4:
        while idx < len(data) and data[idx] in b' \t\r\n':
            idx += 1
        st = idx
        while idx < len(data) and data[idx] not in b' \t\r\n':
            idx += 1
        toks.append(data[st:idx])
    idx += 1
    w = int(toks[1]); h = int(toks[2])
    return w, h, data[idx:]

def write_png(path, w, h, rgb):
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw += rgb[y*stride:(y+1)*stride]
    def chunk(typ, payload):
        c = struct.pack('>I', len(payload)) + typ + payload
        c += struct.pack('>I', zlib.crc32(typ + payload) & 0xffffffff)
        return c
    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(bytes(raw), 6))
    png += chunk(b'IEND', b'')
    open(path, 'wb').write(png)

if __name__ == '__main__':
    src, dst = sys.argv[1], sys.argv[2]
    w, h, rgb = read_ppm(src)
    write_png(dst, w, h, rgb)
    print('ok %dx%d -> %s' % (w, h, dst))

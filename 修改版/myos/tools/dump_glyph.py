import re

src = open(r'E:\OSDev\myos\haribote\cnfont.c', 'rb').read().decode('latin1')

# keys
i = src.find('cnf_key')
seg = src[i:src.find('};', i)]
keys = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', seg)]

# data
j = src.find('cnf_data')
seg2 = src[j:src.find('};', j)]
data = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', seg2)]
print('keys', len(keys), 'data bytes', len(data), 'expect', len(keys) * 32)

targets = [0xC3DC, 0xC2EB, 0xB5C7, 0xC2BC]
for t in targets:
    if t not in keys:
        print(hex(t), 'MISSING')
        continue
    k = keys.index(t)
    glyph = data[k * 32:(k + 1) * 32]
    print('==== key', hex(t), 'idx', k, 'bytes', len(glyph))
    for row in range(16):
        b1 = glyph[row * 2]
        b2 = glyph[row * 2 + 1]
        bits = (b1 << 8) | b2
        line = ''.join('#' if (bits >> (15 - c)) & 1 else '.' for c in range(16))
        print(line)

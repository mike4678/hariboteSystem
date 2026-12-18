import re, sys

def conv(m):
    v = m.group(1)
    r = int(v[0:2], 16); g = int(v[2:4], 16); b = int(v[4:6], 16)
    return "gdi_rgb(%d,%d,%d)" % (r, g, b)

for f in sys.argv[1:]:
    s = open(f, encoding='utf-8').read()
    n = re.sub(r'0x([0-9a-fA-F]{6})(?![0-9a-fA-F])', conv, s)
    open(f, 'w', encoding='utf-8', newline='\n').write(n)
    print(f, "converted", n.count("gdi_rgb("))

import re, sys

path = r'E:\OSDev\myos\haribote\bootpack.map'
target = int(sys.argv[1], 16) if len(sys.argv) > 1 else 0x6a73

txt = open(path, 'r', encoding='latin-1').read()
syms = []
for line in txt.split('\n'):
    m = re.match(r'^\s*([0-9a-fA-F]{4,8})\s+(\S+)\s*$', line)
    if m:
        syms.append((int(m.group(1), 16), m.group(2)))
syms = [s for s in syms if s[0] < 0x200000]
syms.sort()

prev = None
nxt = None
for a, n in syms:
    if a <= target:
        prev = (a, n)
    else:
        if nxt is None:
            nxt = (a, n)
print('near 0x%x -> %s (offset +0x%x)' % (target, prev, target - prev[0]) if prev else 'none')
print('next ->', nxt)

import os

p = r'E:\OSDev\myos\haribote\mouse.c'
lines = open(p, 'rb').read().split(b'\n')
out = []
removed = 0
for i, ln in enumerate(lines):
    t = ln.strip()
    if t.endswith(b'*/') and b'/*' not in t and i < 100:
        removed += 1
        continue
    out.append(ln)
open(p + '.tmp', 'wb').write(b'\n'.join(out))
os.replace(p + '.tmp', p)
print('removed', removed)

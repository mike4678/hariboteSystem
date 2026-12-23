import os

p = r'E:\OSDev\myos\haribote\mouse.c'
s = open(p, 'rb').read()
lines = s.split(b'\n')
out = []
removed = 0
for ln in lines:
    t = ln.strip()
    if t.startswith(b'\xd6\xd0\xb6\xcf\xba\xcd') and t.endswith(b'*/'):
        removed += 1
        continue
    out.append(ln)
s = b'\n'.join(out)
tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('removed', removed)

import os, re

p = r'E:\OSDev\myos\haribote\iso.c'
s = open(p, 'rb').read()
lines = s.split(b'\n')
n = 0
out = []
for ln in lines:
    t = ln.lstrip()
    if not (t.startswith(b'*') or t.startswith(b'/*') or t.startswith(b'//')):
        new = ln
        new = new.replace(b'atapi_ready(', b'blk_cd_ready(')
        new = new.replace(b'atapi_media_present(', b'blk_cd_media(')
        new = new.replace(b'atapi_media_check(', b'blk_cd_check(')
        new = new.replace(b'atapi_media_gen(', b'blk_cd_gen(')
        new = new.replace(b'atapi_read(', b'blk_cd_read(')
        new = new.replace(b'atapi_load(', b'blk_cd_load(')
        new = new.replace(b'atapi_model(', b'blk_cd_model(')
        if new != ln:
            n += 1
        ln = new
    out.append(ln)
s = b'\n'.join(out)
tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('lines changed', n)
print('left atapi_', s.count(b'atapi_'))

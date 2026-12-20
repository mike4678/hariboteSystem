import re, sys

src = open(r'E:\OSDev\myos\haribote\lang.c', 'rb').read()
body = src.split(b'char *lang_tab')[1]
start = body.find(b'{')
first = body[start:body.find(b'},', start)]
items = re.findall(rb'"([^"]*)"(?:\s*"([^"]*)")*', first)
# fallback: 按行切
lines = [l for l in first.split(b'\n') if b'"' in l]
def decode(line):
    return b''.join(re.findall(rb'"([^"]*)"', line))

for idx in (364, 369, 370, 372):
    if idx < len(lines):
        b = decode(lines[idx])
        try:
            t = b.decode('gbk')
        except Exception:
            t = repr(b)
        print(idx, repr(b), '->', t)
    else:
        print(idx, 'out of range', len(lines))

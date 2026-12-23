import os
os.chdir(r'E:\OSDev\myos\haribote')
f = 'ui2.c'
raw = open(f, 'rb').read()
old = b'Alpha 1.78'
n = raw.count(old)
raw = raw.replace(old, b'Alpha 1.79')
tmp = f + '.tmp'
open(tmp, 'wb').write(raw)
os.replace(tmp, f)
print(f, n)

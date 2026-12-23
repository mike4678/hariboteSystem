import os, re

p = r'E:\OSDev\myos\haribote\mouse.c'
s = open(p, 'rb').read()

a = s.index(b'\tmousedata0 = data0;')
a = s.index(b'\n', a) + 1
b = s.index(b'\t/* Re-open the auxiliary')
s = s[:a] + s[b:]

# the stray duplicated comment line, if still there
s = s.replace(b'\t/* kbc_read_out: wait for the 8042 output buffer and take one byte */\r\n', b'')

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')

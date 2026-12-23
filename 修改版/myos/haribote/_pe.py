import os

p = r'E:\OSDev\myos\haribote\mouse.c'
s = open(p, 'rb').read()
old = b'\t * drains 0x60 in batches, and an interrupt handler sharing the same byte\r\n'
assert s.count(old) == 1, s.count(old)
new = (b'\t * drains 0x60 in batches, and an interrupt handler sharing the same byte\r\n'
       b'\t * stream made the pointer jump and dropped button packets. */\r\n')
s = s.replace(old, new)
open(p + '.tmp', 'wb').write(s)
os.replace(p + '.tmp', p)
print('ok')

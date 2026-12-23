import os

p = r'E:\OSDev\myos\haribote\mouse.c'
s = open(p, 'rb').read()
old = b'\t * drains 0x60 in batches, and an interrupt handler sharing the same byte\n\tkbc_flush_out();'
assert s.count(old) == 1, s.count(old)
new = (b'\t * drains 0x60 in batches, and an interrupt handler sharing the same byte\n'
       b'\t * stream made the pointer jump and dropped button packets. */\n\tkbc_flush_out();')
s = s.replace(old, new)
open(p + '.tmp', 'wb').write(s)
os.replace(p + '.tmp', p)
print('ok')

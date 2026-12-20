import io

p = r'E:\OSDev\myos\haribote\console.c'
b = io.open(p, 'rb').read()
old = b'cons_putstr0(cons, L_BOOT);'
assert old in b, 'anchor'
new = b'cons_putstr0(cons, "MyOS Alpha 1.23  FAT32 / NTFS / MBR+GPT / PE");'
b = b.replace(old, new, 1)
b = b.replace(b'Alpha 1.22', b'Alpha 1.23')
io.open(p, 'wb').write(b)
print('banner ok')

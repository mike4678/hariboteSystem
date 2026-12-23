import os

# ---- bootpack.c: register the block layer, then probe AHCI before legacy IDE
p = r'E:\OSDev\myos\haribote\bootpack.c'
s = open(p, 'rb').read()
old = (b'\tsplash_show(80, "Probing ATAPI CD-ROM ...");\r\n\r\n\tsplash_wait(20);\r\n\r\n'
       b'\tatapi_init();\r\n\r\n\tiso_mount();')
assert s.count(old) == 1, s.count(old)
new = (b'\tsplash_show(80, "Probing CD-ROM (AHCI / ATAPI) ...");\r\n\r\n\tsplash_wait(20);\r\n\r\n'
       b'\tblk_init();\r\n\r\n\tahci_init();\r\n\r\n\tatapi_init();\r\n\r\n\tiso_mount();')
s = s.replace(old, new, 1)
tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('bootpack ok')

# ---- Makefile: compile the two new modules
m = r'E:\OSDev\myos\haribote\Makefile'
s = open(m, 'rb').read()
old = b'ata.obj atapi.obj iso.obj'
assert s.count(old) == 1
s = s.replace(old, b'ata.obj atapi.obj blkdev.obj ahci.obj iso.obj', 1)
tmp = m + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, m)
print('makefile ok')

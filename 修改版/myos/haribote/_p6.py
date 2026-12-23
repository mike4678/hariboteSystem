import os

for f in ('bootpack.h', 'pci.c', 'ahci.c'):
    p = r'E:\OSDev\myos\haribote\\' + f
    s = open(p, 'rb').read()
    c = s.count(b'pci_cfg_wr(')
    s = s.replace(b'pci_cfg_wr(', b'pci_cfg_write(')
    tmp = p + '.tmp'
    open(tmp, 'wb').write(s)
    os.replace(tmp, p)
    print(f, c)

import os

p = r'E:\OSDev\myos\haribote\bootpack.c'
s = open(p, 'rb').read()

old = (b'\tsplash_show(55, "Detecting ATA disk (PIO mode) ...");\r\n\r\n\tsplash_wait(45);\r\n\r\n'
       b'\tf32_dbg_ata = ata_init();\r\n\r\n'
       b'\tf32_dbg_lba = binfo->disk_lba;\r\n\r\n\tf32_mount(binfo->disk_lba);')
assert s.count(old) == 1, s.count(old)
new = (b'\tsplash_show(55, "Detecting storage (ATA / AHCI) ...");\r\n\r\n\tsplash_wait(45);\r\n\r\n'
       b'\tf32_dbg_ata = ata_init();\r\n\r\n'
       b'\t/* Alpha 1.80: the SATA machine has no IDE channel at 0x1F0, so the\n'
       b'\t * block device layer has to pick a disk (and a CD) before FAT32\n'
       b'\t * and ISO9660 are mounted */\r\n'
       b'\tblk_init();\r\n\r\n\tahci_init();\r\n\r\n'
       b'\tf32_dbg_lba = binfo->disk_lba;\r\n\r\n\tf32_mount(binfo->disk_lba);')
s = s.replace(old, new, 1)

old2 = (b'\tsplash_wait(20);\r\n\r\n\tblk_init();\r\n\r\n\tahci_init();\r\n\r\n\tatapi_init();\r\n\r\n\tiso_mount();')
assert s.count(old2) == 1, s.count(old2)
new2 = b'\tsplash_wait(20);\r\n\r\n\tatapi_init();\r\n\r\n\tiso_mount();'
s = s.replace(old2, new2, 1)

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')

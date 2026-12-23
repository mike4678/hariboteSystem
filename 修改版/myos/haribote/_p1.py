import os

p = r'E:\OSDev\myos\haribote\bootpack.h'
s = open(p, 'rb').read()

anchor = b'int atapi_init(void);\r\n'
assert s.count(anchor) == 1, s.count(anchor)

ins = b'''/* Alpha 1.80: unified block device layer (blkdev.c) */
#define BLK_DISK\t0
#define BLK_CDROM\t1
struct BLKDEV {
\tchar name[8];
\tint type;
\tint bs;
\tint ready;
\tint (*probe)(void);
\tint (*media)(void);
\tunsigned int (*blocks)(void);
\tunsigned int (*gen)(void);
\tint (*read)(unsigned int lba, unsigned char *buf, int n);
\tint (*write)(unsigned int lba, unsigned char *buf, int n);
\tvoid (*model)(char *out);
\tint (*eject)(void);
\tint (*load)(void);
\tint (*sense)(void);
\tint (*check)(void);
};
int blk_init(void);
int blk_register(struct BLKDEV *d);
int blk_count(void);
struct BLKDEV *blk_at(int i);
struct BLKDEV *blk_cd(void);
struct BLKDEV *blk_disk(void);
int blk_cd_ready(void);
int blk_cd_media(void);
unsigned int blk_cd_blocks(void);
unsigned int blk_cd_gen(void);
int blk_cd_check(void);
int blk_cd_read(unsigned int lba, unsigned char *buf, int n);
void blk_cd_model(char *out);
int blk_cd_eject(void);
int blk_cd_load(void);
int blk_cd_sense(void);
int blk_readsect(unsigned int lba, unsigned char *buf);
int blk_writesect(unsigned int lba, unsigned char *buf);
unsigned int blk_disk_blocks(void);
void blk_disk_model(char *out);
/* Alpha 1.80: AHCI / SATA ATAPI (ahci.c) */
int ahci_init(void);
int ahci_ready(void);
/* ata.c helpers used by blkdev */
int ata_ready(void);
unsigned int ata_sectors(void);
/* pci.c: config space write */
void pci_cfg_wr(int i, int off, unsigned int v);
'''

s = s.replace(anchor, ins.replace(b'\n', b'\r\n') + anchor, 1)

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')

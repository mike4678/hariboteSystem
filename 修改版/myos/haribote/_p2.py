import os

p = r'E:\OSDev\myos\haribote\atapi.c'
s = open(p, 'rb').read()

# 1. the blkdev registration helper, placed just before atapi_init()
anchor = b'int atapi_init(void)\n'
assert s.count(anchor) == 1
helper = b'''static struct BLKDEV atapi_blk;

/* Alpha 1.80: publish the legacy IDE drive through the block device layer */
static void at_register(void)
{
\tatapi_blk.name[0] = 'c';
\tatapi_blk.name[1] = 'd';
\tatapi_blk.name[2] = 'i';
\tatapi_blk.name[3] = 'd';
\tatapi_blk.name[4] = 'e';
\tatapi_blk.name[5] = 0;
\tatapi_blk.type = BLK_CDROM;
\tatapi_blk.bs = AT_SECTOR;
\tatapi_blk.ready = 1;
\tatapi_blk.probe = atapi_ready;
\tatapi_blk.media = atapi_media_present;
\tatapi_blk.blocks = atapi_blocks;
\tatapi_blk.gen = atapi_media_gen;
\tatapi_blk.read = atapi_read;
\tatapi_blk.write = 0;
\tatapi_blk.model = atapi_model;
\tatapi_blk.eject = atapi_eject;
\tatapi_blk.load = atapi_load;
\tatapi_blk.sense = atapi_last_sense;
\tatapi_blk.check = atapi_media_check;
\tblk_register(&atapi_blk);
\treturn;
}

'''
s = s.replace(anchor, helper + anchor, 1)

# 2. register once the media check has run
a2 = b'\t\t\tmr = atapi_media_check();\n'
assert s.count(a2) == 1
s = s.replace(a2, a2 + b'\t\t\tat_register();\n', 1)

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')

/* blk.h : one block-device registry for every storage transport (Alpha 1.82)
 *
 * D2's whole point: the ISO9660 layer, the file manager and (later) the drive
 * letter table must not know whether the sector came back over a legacy IDE
 * channel, an AHCI port or USB MSC. Drivers register a `struct blkdev` here and
 * everybody above talks in (device, lba, one sector).
 */
#ifndef MYOS_BLK_H
#define MYOS_BLK_H
#include "types.h"

#define BLK_MAX      8
#define BLK_NAME_LEN 8
#define BLK_MODEL_LEN 41

struct blkdev;

struct blk_ops {
    int (*read)(struct blkdev *d, u32 lba, void *buf);   /* one sector */
    int (*media_check)(struct blkdev *d);                /* 0 = media present */
    int (*eject)(struct blkdev *d);
    int (*load)(struct blkdev *d);
};

struct blkdev {
    char  name[BLK_NAME_LEN];      /* "CD0", "CD1", "HD0" -- what logs and the
                                      drive letter table will show */
    char  model[BLK_MODEL_LEN];
    char  transport[8];            /* "ide", "ahci" */
    u32   sec_size;                /* bytes per sector (2048 for optical) */
    u32   blocks;                  /* capacity in sectors, 0 = no media */
    u32   gen;                     /* media generation, bumped on insert/eject */
    u32   reads;                   /* sectors served, for the boot log */
    int   media;
    int   removable;
    int   optical;
    void *ctx;                     /* driver private (cdrom instance / port) */
    const struct blk_ops *ops;
};

void  blk_init(void);
struct blkdev *blk_new(const char *name, const char *model, const char *transport,
                       u32 sec_size, int optical, int removable, void *ctx,
                       const struct blk_ops *ops);
int   blk_read(struct blkdev *d, u32 lba, void *buf);
int   blk_media_check(struct blkdev *d);
void  blk_bump_gen(struct blkdev *d);
int   blk_count(void);
struct blkdev *blk_get(int i);
struct blkdev *blk_find(const char *name);
struct blkdev *blk_first_optical(void);   /* first optical device, media or not */
void  blk_dump(void);

#endif

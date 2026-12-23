/* blk.c : block-device registry (Alpha 1.82, D2) */
#include "blk.h"
#include "kstring.h"
#include "console.h"

static struct blkdev *blk_tab[BLK_MAX];
static int blk_n;

void blk_init(void)
{
    int i;

    for (i = 0; i < BLK_MAX; i++) {
        blk_tab[i] = 0;
    }
    blk_n = 0;
}

struct blkdev *blk_new(const char *name, const char *model, const char *transport,
                       u32 sec_size, int optical, int removable, void *ctx,
                       const struct blk_ops *ops)
{
    static struct blkdev pool[BLK_MAX];
    struct blkdev *d;

    if (blk_n >= BLK_MAX) {
        return 0;
    }
    d = &pool[blk_n];
    kmemset(d, 0, sizeof(*d));
    kstrcpy(d->name, name, BLK_NAME_LEN);
    kstrcpy(d->model, model ? model : "", BLK_MODEL_LEN);
    kstrcpy(d->transport, transport ? transport : "", 8);
    d->sec_size  = sec_size;
    d->optical   = optical;
    d->removable = removable;
    d->ctx       = ctx;
    d->ops       = ops;
    d->gen       = 1;
    blk_tab[blk_n++] = d;
    return d;
}

int blk_read(struct blkdev *d, u32 lba, void *buf)
{
    int rc;

    if (d == 0 || d->ops == 0 || d->ops->read == 0) {
        return -1;
    }
    if (d->media == 0) {
        return -2;
    }
    if (d->blocks != 0 && lba >= d->blocks) {
        return -3;
    }
    rc = d->ops->read(d, lba, buf);
    if (rc == 0) {
        d->reads++;
    }
    return rc;
}

int blk_media_check(struct blkdev *d)
{
    int rc;

    if (d == 0 || d->ops == 0 || d->ops->media_check == 0) {
        return -1;
    }
    rc = d->ops->media_check(d);
    if (rc != 0 && d->media != 0) {
        d->media = 0;
        d->blocks = 0;
        d->gen++;
    }
    return rc;
}

void blk_bump_gen(struct blkdev *d)
{
    if (d != 0) {
        d->gen++;
    }
}

int blk_count(void)              { return blk_n; }
struct blkdev *blk_get(int i)    { return (i >= 0 && i < blk_n) ? blk_tab[i] : 0; }

struct blkdev *blk_find(const char *name)
{
    int i;

    for (i = 0; i < blk_n; i++) {
        if (kstrcmp(blk_tab[i]->name, name) == 0) {
            return blk_tab[i];
        }
    }
    return 0;
}

struct blkdev *blk_first_optical(void)
{
    int i;

    for (i = 0; i < blk_n; i++) {
        if (blk_tab[i]->optical != 0) {
            return blk_tab[i];
        }
    }
    return 0;
}

void blk_dump(void)
{
    int i;
    struct blkdev *d;

    if (blk_n == 0) {
        kprintf("BLK             : no block devices\n");
        return;
    }
    for (i = 0; i < blk_n; i++) {
        d = blk_tab[i];
        kprintf("BLK             : %s %s %s sec=%u blocks=%u media=%d gen=%u reads=%u\n",
                d->name, d->transport, d->model, d->sec_size, d->blocks,
                d->media, d->gen, d->reads);
    }
}

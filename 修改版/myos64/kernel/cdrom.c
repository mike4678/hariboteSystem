/* cdrom.c : ATAPI (IDE/SATA-in-IDE-mode CD-ROM) packet driver, PIO (Alpha 1.81)
 *
 * Ported from the 32-bit mainline's atapi.c, minus the block-device registry
 * (the 64-bit tree has no blk layer yet -- D2 brings it, and this driver is
 * what will register there). Everything stays channel-polled on purpose: the
 * 64-bit IRQ router currently owns only IRQ1/IRQ12 for PS/2, and a polling
 * PACKET path is what made the 32-bit line reliable on real firmware.
 *
 * Hard-won rules carried over verbatim:
 *   1. Never decide "this is a CD" from the LBA1=0x14 / LBA2=0xEB signature.
 *      QEMU's IDE model leaves the signature registers at 0 until a packet
 *      command is issued, so a real disc would be skipped. The test is whether
 *      IDENTIFY PACKET DEVICE (0xA1) hands back 256 words with DRQ set and a
 *      printable model string.
 *   2. Writing PACKET clears ERR and re-opens the packet phase. Without that
 *      first step a REQUEST SENSE after an error never delivers its 18 bytes,
 *      so the caller can never learn that the tray is empty (ASC 0x3A).
 *   3. A READ(10) always moves 2048 bytes, so file readers must copy out of a
 *      full-sector scratch buffer -- reading straight into a short caller
 *      buffer smashes the stack.
 */
#include "cdrom.h"
#include "blk.h"
#include "asm64.h"

#define AT_DATA   0
#define AT_ERROR  1
#define AT_FEAT   1
#define AT_SECCNT 2
#define AT_LBA0   3
#define AT_LBA1   4
#define AT_LBA2   5
#define AT_DRIVE  6
#define AT_STAT   7
#define AT_CMD    7

#define AT_BSY  0x80
#define AT_DRDY 0x40
#define AT_DRQ  0x08
#define AT_ERR  0x01

static u16  at_base;
static int  at_drive = -1;
static int  at_ok;
static int  at_media;
static u32  at_gen = 1;
static u32  at_blocks;
static char at_model_buf[41];
static int  at_last_key;
static int  at_last_asc;
static int  at_last_ascq;

static u8 at_in(int reg)              { return io_inb((u16) (at_base + reg)); }
static void at_out(int reg, u8 v)     { io_outb((u16) (at_base + reg), v); }

/* --- D2: this driver also publishes itself in the block registry --------- */
static struct blkdev *cd_bdev;

static void at_sync(struct blkdev *d)
{
    d->blocks = at_blocks;
    d->media  = at_media;
    d->gen    = at_gen;
}

static int bop_read(struct blkdev *d, u32 lba, void *buf)
{
    int rc = cd_read(lba, buf);

    at_sync(d);
    return rc;
}

static int bop_media(struct blkdev *d)
{
    int rc = cd_media_check();

    at_sync(d);
    return rc;
}

static int bop_eject(struct blkdev *d)
{
    int rc = cd_eject();

    at_sync(d);
    return rc;
}

static int bop_load(struct blkdev *d)
{
    int rc = cd_load();

    at_sync(d);
    return rc;
}

static const struct blk_ops at_blk_ops = {
    bop_read, bop_media, bop_eject, bop_load
};

static void at_delay400(void)
{
    int i;
    for (i = 0; i < 32; i++) {
        (void) io_inb((u16) (at_base + 0x206));   /* alternate status */
    }
}

/* wait for (status & mask) == val once BSY drops; -1 on error/timeout */
static int at_wait(int mask, int val, int loops)
{
    int i, st;

    for (i = 0; i < loops; i++) {
        st = at_in(AT_STAT);
        if ((st & AT_BSY) == 0) {
            if ((st & AT_ERR) != 0 && (mask & AT_DRQ) != 0) {
                return -1;
            }
            if ((st & mask) == val) {
                return 0;
            }
        }
    }
    return -1;
}

static void at_select(int drive)
{
    at_out(AT_DRIVE, (u8) ((drive & 1) ? 0xb0 : 0xa0));
    at_delay400();
}

/* out one 12 byte CDB as six words (low byte first, as the data port expects) */
static void at_out_cdb(const u8 *c)
{
    int i;
    for (i = 0; i < 12; i += 2) {
        io_outw((u16) (at_base + AT_DATA), (u16) (c[i] | (c[i + 1] << 8)));
    }
}

static void at_in_words(void *buf, int words)
{
    u16 *p = (u16 *) buf;
    int i;
    for (i = 0; i < words; i++) {
        p[i] = io_inw((u16) (at_base + AT_DATA));
    }
}

static void at_zero(u8 *c, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        c[i] = 0;
    }
}

/* REQUEST SENSE: keep key/asc/ascq so "no medium" (0x3A) is distinguishable */
static void at_sense(void)
{
    u8 cmd[12], buf[18];
    int i;

    at_zero(cmd, 12);
    cmd[0] = 0x03;
    cmd[4] = 18;
    at_select(at_drive);
    at_out(AT_FEAT, 0);
    at_out(AT_SECCNT, 0);
    at_out(AT_LBA0, 0);
    at_out(AT_LBA1, 18);
    at_out(AT_LBA2, 0);
    at_out(AT_CMD, 0xa0);                /* PACKET clears ERR */
    if (at_wait(AT_DRQ, AT_DRQ, 200000) != 0) {
        return;
    }
    at_out_cdb(cmd);
    if (at_wait(AT_DRQ, AT_DRQ, 2000000) != 0) {
        (void) at_in(AT_STAT);
        return;
    }
    at_in_words(buf, 9);
    at_last_key  = buf[2] & 0x0f;
    at_last_asc  = buf[12];
    at_last_ascq = buf[13];
    for (i = 0; i < 18; i++) { (void) i; }
}

/* hand one 12 byte CDB to the device; pull `bytes` back when bytes > 0 */
static int at_packet(const u8 *cmd, u8 *buf, int bytes)
{
    int i, st;

    if (at_ok == 0) {
        return -1;
    }
    at_select(at_drive);
    if (at_wait(AT_DRDY, AT_DRDY, 400000) != 0) {
        return -1;
    }
    at_out(AT_FEAT, 0);
    at_out(AT_SECCNT, 0);
    at_out(AT_LBA0, 0);
    at_out(AT_LBA1, (u8) ((bytes > 0) ? (bytes & 0xff) : 0));
    at_out(AT_LBA2, (u8) ((bytes > 0) ? ((bytes >> 8) & 0xff) : 0));
    at_out(AT_CMD, 0xa0);
    if (at_wait(AT_DRQ, AT_DRQ, 400000) != 0) {
        at_sense();
        return -2;
    }
    at_out_cdb(cmd);
    if (bytes <= 0) {
        for (i = 0; i < 400000; i++) {
            st = at_in(AT_STAT);
            if ((st & AT_BSY) == 0) {
                if ((st & AT_ERR) != 0) {
                    at_sense();
                    return -3;
                }
                return 0;
            }
        }
        return -4;
    }
    if (at_wait(AT_DRQ, AT_DRQ, 2000000) != 0) {
        at_sense();
        return -5;
    }
    at_in_words(buf, bytes / 2);
    if ((bytes & 1) != 0) {
        buf[bytes - 1] = (u8) (io_inw((u16) (at_base + AT_DATA)) & 0xff);
    }
    for (i = 0; i < 400000; i++) {
        st = at_in(AT_STAT);
        if ((st & AT_BSY) == 0 && (st & AT_DRQ) == 0) {
            if ((st & AT_ERR) != 0) {
                at_sense();
                return -6;
            }
            return 0;
        }
    }
    return 0;
}

int cd_ready(void)          { return at_ok; }
int cd_media(void)          { return at_media; }
u32 cd_gen(void)            { return at_gen; }
u32 cd_blocks(void)         { return at_blocks; }
int cd_sense_asc(void)      { return at_last_asc; }

void cd_model(char *out, int max)
{
    int i = 0;

    while (i < 40 && i < max - 1 && at_model_buf[i] != 0) {
        out[i] = at_model_buf[i];
        i++;
    }
    out[i] = 0;
    while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
        out[i - 1] = 0;
        i--;
    }
}

static int at_start_stop(int start, int eject)
{
    u8 c[12];

    at_zero(c, 12);
    c[0] = 0x1b;
    c[4] = (u8) ((start != 0) ? 0x01 : 0x00);
    if (eject != 0) {
        c[4] |= 0x02;
    }
    return at_packet(c, 0, 0);
}

static int at_prevent(int prevent)
{
    u8 c[12];

    at_zero(c, 12);
    c[0] = 0x1e;
    c[4] = (u8) ((prevent != 0) ? 0x01 : 0x00);
    return at_packet(c, 0, 0);
}

static int at_capacity(u32 *pblocks)
{
    u8 cmd[12], buf[8];
    u32 last;

    at_zero(cmd, 12);
    cmd[0] = 0x25;
    if (at_packet(cmd, buf, 8) != 0) {
        return -1;
    }
    last = ((u32) buf[0] << 24) | ((u32) buf[1] << 16) |
           ((u32) buf[2] << 8) | (u32) buf[3];
    *pblocks = last + 1;
    return 0;
}

int cd_media_check(void)
{
    u8 c[12];
    u32 blk = 0, old = at_blocks;
    int was = at_media;
    int rt = 0, tr;

    if (at_ok == 0) {
        at_media = 0;
        return -1;
    }
    at_zero(c, 12);
    c[0] = 0x00;                        /* TEST UNIT READY */
    for (tr = 0; tr < 3; tr++) {
        rt = at_packet(c, 0, 0);
        if (rt == 0) {
            break;
        }
        at_delay400();
    }
    if (rt != 0 || at_capacity(&blk) != 0 || blk == 0) {
        at_media = 0;
        at_blocks = 0;
        if (was != 0) {
            at_gen++;
        }
        return -2;
    }
    if (was == 0 || blk != old) {
        at_gen++;
    }
    at_blocks = blk;
    at_media = 1;
    return 0;
}

static int at_probe(u16 base, int drive)
{
    int i, w, st, nz = 0, pc = 0, w0 = 0;

    at_base = base;
    at_drive = drive;
    at_ok = 0;
    at_select(drive);
    at_delay400();
    st = at_in(AT_STAT);
    kprintf("CD: ch=0x%x drv=%d st=0x%x\n", (u32) base, drive, (u32) st);
    if (st == 0 || st == 0xff) {
        return -1;                      /* nothing wired on this drive */
    }
    at_out(AT_SECCNT, 0);
    at_out(AT_LBA0, 0);
    at_out(AT_LBA1, 0);
    at_out(AT_LBA2, 0);
    at_out(AT_CMD, 0xa1);               /* IDENTIFY PACKET DEVICE */
    if (at_wait(AT_DRQ, AT_DRQ, 600000) != 0) {
        return -3;                      /* a plain ATA disk aborts this */
    }
    for (i = 0; i < 256; i++) {
        w = (int) io_inw((u16) (at_base + AT_DATA));
        if (i == 0) {
            w0 = w;
        }
        if (w != 0 && w != 0xffff) {
            nz++;
        }
        if (i >= 27 && i <= 46) {       /* model string, byte swapped words */
            at_model_buf[(i - 27) * 2]     = (char) ((w >> 8) & 0xff);
            at_model_buf[(i - 27) * 2 + 1] = (char) (w & 0xff);
        }
    }
    at_model_buf[40] = 0;
    for (i = 0; i < 40 && at_model_buf[i] != 0; i++) {
        if (at_model_buf[i] >= 0x20 && at_model_buf[i] < 0x7f) {
            pc++;
        }
    }
    kprintf("CD: id w0=0x%x nz=%d pc=%d\n", (u32) w0, nz, pc);
    if (nz < 8 || pc < 4) {
        return -4;                      /* floating channel */
    }
    at_ok = 1;
    return 0;
}

int cd_init(void)
{
    static const u16 bases[2] = { 0x1f0, 0x170 };
    int ch, d, r, i, mr;

    at_ok = 0;
    at_media = 0;
    at_blocks = 0;
    at_drive = -1;
    for (i = 0; i < 41; i++) {
        at_model_buf[i] = 0;
    }
    for (ch = 0; ch < 2; ch++) {
        for (d = 0; d < 2; d++) {
            if (at_probe(bases[ch], d) != 0) {
                continue;
            }
            at_prevent(0);              /* never fight the eject button */
            mr = cd_media_check();
            kprintf("CD              : atapi ch=%d drv=%d", ch, d);
            cd_bdev = blk_new("CD0", at_model_buf, "ide", ISO_SEC, 1, 1, 0, &at_blk_ops);
            if (cd_bdev != 0) {
                at_sync(cd_bdev);
            }
            if (mr != 0) {
                kprintf(" no disc (asc=0x%x)\n", (u32) at_last_asc);
                return 0;
            }
            kprintf(" blocks=%u\n", at_blocks);
            return 0;
        }
    }
    kprintf("CD              : no atapi device\n");
    return -1;
}

static int at_read10(u32 lba, u8 *buf)
{
    u8 cmd[12];

    at_zero(cmd, 12);
    cmd[0] = 0x28;                      /* READ(10) */
    cmd[2] = (u8) ((lba >> 24) & 0xff);
    cmd[3] = (u8) ((lba >> 16) & 0xff);
    cmd[4] = (u8) ((lba >> 8) & 0xff);
    cmd[5] = (u8) (lba & 0xff);
    cmd[8] = 1;                         /* one 2048B block */
    return at_packet(cmd, buf, ISO_SEC);
}

int cd_read(u32 lba, void *buf)
{
    int tries;

    if (at_ok == 0) {
        return -1;
    }
    for (tries = 0; tries < 2; tries++) {
        if (at_read10(lba, (u8 *) buf) == 0) {
            return 0;
        }
        kprintf("CD: read retry lba=%u asc=0x%x\n", lba, (u32) at_last_asc);
        if (cd_media_check() != 0) {
            return -3;                  /* disc gone: stop hammering */
        }
    }
    return -2;
}

int cd_eject(void)
{
    if (at_ok == 0) {
        return -1;
    }
    at_prevent(0);
    at_start_stop(0, 1);
    at_media = 0;
    at_blocks = 0;
    at_gen++;
    return 0;
}

int cd_load(void)
{
    if (at_ok == 0) {
        return -1;
    }
    at_start_stop(1, 1);                /* START=1 + LoEj=1 closes the tray */
    at_media = 0;
    at_gen++;
    return cd_media_check();
}

/* blkdev.c : unified block device layer (Alpha 1.80)
 *
 * Before this file every consumer talked to one concrete transport: the FAT32
 * code called ata_readsect(), the ISO9660 code called atapi_read().  Adding a
 * second controller class (AHCI/SATA) would have meant a second set of call
 * sites, and a USB stick would need a third.
 *
 * blkdev gives each storage object a small ops table and keeps the devices in
 * one registry, classified as BLK_DISK (512 byte sectors, writable) or
 * BLK_CDROM (2048 byte sectors, read only, removable).  Filesystems only ask
 * for "the disk" or "the optical drive", never for a specific controller, so
 * a disc behind legacy IDE PIO and a disc behind AHCI are interchangeable, and
 * a future USB MSC stick just registers as another BLK_DISK.
 */
#include "bootpack.h"

static struct BLKDEV *blk_tab[8];
static int blk_n = 0;
static struct BLKDEV *blk_cd_cur = 0;
static struct BLKDEV *blk_disk_cur = 0;

/* register a device; the first one of its class wins, except that a drive
 * which already holds a disc takes precedence over an empty one */
int blk_register(struct BLKDEV *d)
{
	int i;

	if (d == 0 || blk_n >= 8) {
		return -1;
	}
	for (i = 0; i < blk_n; i++) {
		if (blk_tab[i] == d) {
			return 0;
		}
	}
	blk_tab[blk_n] = d;
	blk_n++;
	if (d->type == BLK_CDROM) {
		if (blk_cd_cur == 0) {
			blk_cd_cur = d;
		} else if (blk_cd_cur->media != 0 && blk_cd_cur->media() == 0 &&
			   d->media != 0 && d->media() != 0) {
			blk_cd_cur = d;
		}
	} else if (blk_disk_cur == 0) {
		blk_disk_cur = d;
	} else if (blk_disk_cur->probe != 0 && blk_disk_cur->probe() == 0 &&
		   d->probe != 0 && d->probe() != 0) {
		/* the disk registered first is not really there (a SATA only
		 * machine has no legacy IDE channel): take the live one */
		blk_disk_cur = d;
	}
	return 0;
}

int blk_count(void)
{
	return blk_n;
}

struct BLKDEV *blk_at(int i)
{
	if (i < 0 || i >= blk_n) {
		return 0;
	}
	return blk_tab[i];
}

struct BLKDEV *blk_cd(void)
{
	return blk_cd_cur;
}

struct BLKDEV *blk_disk(void)
{
	return blk_disk_cur;
}

/* ---- optical drive front end: iso.c and the UI use only these ---- */

int blk_cd_ready(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->ready == 0) {
		return 0;
	}
	return 1;
}

int blk_cd_media(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->media == 0) {
		return 0;
	}
	return blk_cd_cur->media();
}

unsigned int blk_cd_blocks(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->blocks == 0) {
		return 0;
	}
	return blk_cd_cur->blocks();
}

unsigned int blk_cd_gen(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->gen == 0) {
		return 0;
	}
	return blk_cd_cur->gen();
}

int blk_cd_check(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->check == 0) {
		return -1;
	}
	return blk_cd_cur->check();
}

int blk_cd_read(unsigned int lba, unsigned char *buf, int n)
{
	if (blk_cd_cur == 0 || blk_cd_cur->read == 0) {
		return -1;
	}
	return blk_cd_cur->read(lba, buf, n);
}

void blk_cd_model(char *out)
{
	out[0] = 0;
	if (blk_cd_cur != 0 && blk_cd_cur->model != 0) {
		blk_cd_cur->model(out);
	}
	return;
}

int blk_cd_eject(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->eject == 0) {
		return -1;
	}
	return blk_cd_cur->eject();
}

int blk_cd_load(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->load == 0) {
		return -1;
	}
	return blk_cd_cur->load();
}

int blk_cd_sense(void)
{
	if (blk_cd_cur == 0 || blk_cd_cur->sense == 0) {
		return 0;
	}
	return blk_cd_cur->sense();
}

/* ---- disk front end: FAT32 / NTFS / partition code use these ----
 * Everything that used to call ata_readsect()/ata_writesect() now goes
 * through here, so a USB stick registered as BLK_DISK would be read by the
 * very same filesystem code. */

int blk_readsect(unsigned int lba, unsigned char *buf)
{
	if (blk_disk_cur != 0 && blk_disk_cur->read != 0) {
		return blk_disk_cur->read(lba, buf, 1);
	}
	return ata_readsect(lba, buf);
}

int blk_writesect(unsigned int lba, unsigned char *buf)
{
	if (blk_disk_cur != 0 && blk_disk_cur->write != 0) {
		return blk_disk_cur->write(lba, buf, 1);
	}
	return ata_writesect(lba, buf);
}

unsigned int blk_disk_blocks(void)
{
	if (blk_disk_cur == 0 || blk_disk_cur->blocks == 0) {
		return 0;
	}
	return blk_disk_cur->blocks();
}

void blk_disk_model(char *out)
{
	out[0] = 0;
	if (blk_disk_cur != 0 && blk_disk_cur->model != 0) {
		blk_disk_cur->model(out);
	}
	return;
}

/* the ATA disk backend: registered once, right after ata_init() */
static int blk_ata_read(unsigned int lba, unsigned char *buf, int n)
{
	return ata_reads_n(0, lba, buf, n);
}

static int blk_ata_write(unsigned int lba, unsigned char *buf, int n)
{
	return ata_writes_n(0, lba, buf, n);
}

static int blk_ata_ready(void)
{
	return (ata_ready() != 0) ? 1 : 0;
}

static struct BLKDEV blk_hd0;

int blk_init(void)
{
	int i;

	blk_n = 0;
	blk_cd_cur = 0;
	blk_disk_cur = 0;
	for (i = 0; i < 8; i++) {
		blk_tab[i] = 0;
	}
	blk_hd0.name[0] = 'h';
	blk_hd0.name[1] = 'd';
	blk_hd0.name[2] = '0';
	blk_hd0.name[3] = 0;
	blk_hd0.type = BLK_DISK;
	blk_hd0.bs = 512;
	blk_hd0.ready = 1;
	blk_hd0.probe = blk_ata_ready;
	blk_hd0.media = 0;
	blk_hd0.blocks = ata_sectors;
	blk_hd0.gen = 0;
	blk_hd0.read = blk_ata_read;
	blk_hd0.write = blk_ata_write;
	blk_hd0.model = ata_model;
	blk_hd0.eject = 0;
	blk_hd0.load = 0;
	blk_hd0.sense = 0;
	blk_hd0.check = 0;
	blk_register(&blk_hd0);
	return 0;
}

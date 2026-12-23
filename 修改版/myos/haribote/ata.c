/* MyOS ATA PIO 硬盘驱动 (LBA28, primary master / slave 双盘) */

#include "bootpack.h"

#define ATA_DATA	0x1f0
#define ATA_ERR		0x1f1
#define ATA_SECCNT	0x1f2
#define ATA_LBA0	0x1f3
#define ATA_LBA1	0x1f4
#define ATA_LBA2	0x1f5
#define ATA_DRIVE	0x1f6
#define ATA_STAT	0x1f7
#define ATA_CMD		0x1f7
#define ATA_ALT		0x3f6

#define ST_BSY		0x80
#define ST_DRDY		0x40
#define ST_DRQ		0x08
#define ST_ERR		0x01

/* 累计磁盘读写字节（任务管理器性能页采样用） */
unsigned int ata_rd_bytes = 0;
unsigned int ata_wr_bytes = 0;

static void ata_delay(void)
{
	int i;
	for (i = 0; i < 16; i++) {
		io_in8(ATA_ALT);
	}
	return;
}

/* 等待 BSY 清零 */
static int ata_wait_ready(void)
{
	int i, st;
	for (i = 0; i < 2000000; i++) {
		st = io_in8(ATA_STAT);
		if ((st & ST_BSY) == 0) {
			return 0;
		}
	}
	return -1;
}

/* 等待 DRQ 置位（数据可读写） */
static int ata_wait_drq(void)
{
	int i, st;
	for (i = 0; i < 2000000; i++) {
		st = io_in8(ATA_STAT);
		if ((st & ST_BSY) == 0) {
			if ((st & ST_ERR) != 0) {
				return -1;
			}
			if ((st & ST_DRQ) != 0) {
				return 0;
			}
		}
	}
	return -1;
}

/* 选择设备并设置 LBA / 扇区数 */
static int ata_sel(int drive, unsigned int lba, int nsec)
{
	if (ata_wait_ready() != 0) {
		return -1;
	}
	io_out8(ATA_DRIVE, ((drive & 1) ? 0xf0 : 0xe0) | ((lba >> 24) & 0x0f));
	ata_delay();
	io_out8(ATA_SECCNT, nsec & 0xff);
	io_out8(ATA_LBA0, lba & 0xff);
	io_out8(ATA_LBA1, (lba >> 8) & 0xff);
	io_out8(ATA_LBA2, (lba >> 16) & 0xff);
	return 0;
}

unsigned int ata_total_sectors = 0;
static char ata_model_buf[41];

/* 检测指定盘（drive 0=master 1=slave），成功返回 0 并给出容量 */
int ata_init_d(int drive, unsigned int *psectors)
{
	int i, st, w;
	unsigned int sec = 0;

	io_out8(ATA_DRIVE, (drive & 1) ? 0xf0 : 0xe0);
	ata_delay();
	io_out8(ATA_SECCNT, 0);
	io_out8(ATA_LBA0, 0);
	io_out8(ATA_LBA1, 0);
	io_out8(ATA_LBA2, 0);
	io_out8(ATA_CMD, 0xec);		/* IDENTIFY */
	st = io_in8(ATA_STAT);
	if (st == 0) {
		return -1;				/* 没有设备 */
	}
	for (i = 0; i < 2000000; i++) {
		st = io_in8(ATA_STAT);
		if ((st & ST_BSY) == 0) {
			break;
		}
	}
	if ((st & ST_ERR) != 0) {
		return -1;
	}
	if ((st & ST_DRQ) != 0) {
		for (i = 0; i < 256; i++) {
			w = io_in16(ATA_DATA) & 0xffff;
			if (i == 60) {
				sec = w;
			} else if (i == 61) {
				sec |= ((unsigned int) w) << 16;
			} else if (drive == 0 && i >= 27 && i <= 46) {
				ata_model_buf[(i - 27) * 2] = (w >> 8) & 0xff;
				ata_model_buf[(i - 27) * 2 + 1] = w & 0xff;
			}
		}
	}
	if (ata_wait_ready() != 0) {
		return -1;
	}
	if (psectors != 0) {
		*psectors = sec;
	}
	return 0;
}

int ata_init(void)
{
	return ata_init_d(0, &ata_total_sectors);
}

void ata_model(char *out)
{
	int i = 0;
	while (i < 40 && ata_model_buf[i] != 0) {
		out[i] = ata_model_buf[i];
		i++;
	}
	out[i] = 0;
	while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
		i--;
		out[i] = 0;
	}
	return;
}

/* 多扇区读（n <= 128） */
int ata_reads_n(int drive, unsigned int lba, unsigned char *buf, int n)
{
	int i;

	if (n <= 0 || n > 128) {
		return -1;
	}
	if (ata_sel(drive, lba, n) != 0) {
		return -1;
	}
	io_out8(ATA_CMD, 0x20);		/* READ SECTORS */
	for (i = 0; i < n; i++) {
		if (ata_wait_drq() != 0) {
			return -1;
		}
		io_insw(ATA_DATA, buf + i * 512, 256);
	}
	if (ata_wait_ready() != 0) {
		return -1;
	}
	ata_rd_bytes += n * 512;
	return 0;
}

/* 多扇区写（n <= 128） */
int ata_writes_n(int drive, unsigned int lba, unsigned char *buf, int n)
{
	int i;

	if (n <= 0 || n > 128) {
		return -1;
	}
	if (ata_sel(drive, lba, n) != 0) {
		return -1;
	}
	io_out8(ATA_CMD, 0x30);		/* WRITE SECTORS */
	for (i = 0; i < n; i++) {
		if (ata_wait_drq() != 0) {
			return -1;
		}
		io_outsw(ATA_DATA, buf + i * 512, 256);
	}
	if (ata_wait_ready() != 0) {
		return -1;
	}
	io_out8(ATA_CMD, 0xe7);		/* FLUSH CACHE */
	if (ata_wait_ready() != 0) {
		return -1;
	}
	ata_wr_bytes += n * 512;
	return 0;
}

int ata_readsect(unsigned int lba, unsigned char *buf)
{
	return ata_reads_n(0, lba, buf, 1);
}

int ata_writesect(unsigned int lba, unsigned char *buf)
{
	return ata_writes_n(0, lba, buf, 1);
}


/* Alpha 1.80: accessors for the block device layer (blkdev.c) */
int ata_ready(void)
{
	return (ata_total_sectors != 0) ? 1 : 0;
}

unsigned int ata_sectors(void)
{
	return ata_total_sectors;
}

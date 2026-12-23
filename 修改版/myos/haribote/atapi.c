/* atapi.c : ATAPI (IDE CD-ROM / DVD) packet driver, PIO mode (Alpha 1.79)
 *
 * The ATA driver in ata.c speaks plain ATA (READ/WRITE SECTORS) and only
 * touches the primary channel.  An optical drive answers the PACKET command
 * set instead: the host hands the device a 12 byte SCSI command block and
 * the data comes back on the same data port, 2048 bytes per CD sector.
 *
 * 1.79 adds the removable media side of the story:
 *   - atapi_media_check()  TEST UNIT READY + READ CAPACITY, so an empty
 *     drive reports "no medium" quickly instead of timing out mid read;
 *   - atapi_media_gen()    a generation counter bumped whenever the disc
 *     appears, disappears or changes capacity -- the ISO layer uses it to
 *     drop every cached sector after a disc swap;
 *   - atapi_read()         retries once and re-checks the medium, then
 *     fails with a clear code instead of returning half a sector;
 *   - sense key / ASC / ASCQ are kept so callers can distinguish
 *     "no disc" (0x3A) from a real media error.
 */
#include "bootpack.h"

#define AT_DATA		0
#define AT_ERROR	1
#define AT_FEAT		1
#define AT_SECCNT	2
#define AT_LBA0		3
#define AT_LBA1		4
#define AT_LBA2		5
#define AT_DRIVE	6
#define AT_STAT		7
#define AT_CMD		7

#define AT_BSY		0x80
#define AT_DRDY		0x40
#define AT_DRQ		0x08
#define AT_ERR		0x01

#define AT_SECTOR	2048		/* cd sector handed to the fs layer */

#define AT_SENSE_NOMEDIA	0x3a	/* NOT READY / medium not present */

static int at_base = 0;			/* i/o base of the channel in use */
static int at_drive = -1;		/* 0 master, 1 slave */
static int at_ok = 0;			/* packet device found */
static int at_media = 0;		/* disc inside */
static unsigned int at_gen = 1;		/* media generation (bumped on change) */
static unsigned int at_blocks = 0;	/* last lba + 1 */
static char at_model_buf[41];
static int at_last_key = 0;
static int at_last_asc = 0;
static int at_last_ascq = 0;

static int at_in(int reg)
{
	return io_in8(at_base + reg);
}

static void at_out(int reg, int v)
{
	io_out8(at_base + reg, v);
	return;
}

static void at_delay400(void)
{
	int i;
	for (i = 0; i < 32; i++) {
		io_in8(at_base + 0x206);	/* alternate status / control */
	}
	return;
}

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
	at_out(AT_DRIVE, (drive & 1) ? 0xb0 : 0xa0);
	at_delay400();
	return;
}

/* ask the device what went wrong (REQUEST SENSE) and keep key/asc/ascq */
static void at_sense(void)
{
	unsigned char cmd[12];
	unsigned char buf[18];
	int i;

	for (i = 0; i < 12; i++) {
		cmd[i] = 0;
	}
	cmd[0] = 0x03;			/* REQUEST SENSE */
	cmd[4] = 18;			/* allocation length */
	at_select(at_drive);
	/* Writing the PACKET command clears ERR and re-opens the packet
	 * phase.  Without this the device stays in the error state and
	 * never hands the sense bytes over, so the caller can never learn
	 * that the tray is empty or that the medium changed. */
	at_out(AT_FEAT, 0);
	at_out(AT_SECCNT, 0);
	at_out(AT_LBA0, 0);
	at_out(AT_LBA1, 18);
	at_out(AT_LBA2, 0);
	at_out(AT_CMD, 0xa0);
	if (at_wait(AT_DRQ, AT_DRQ, 200000) != 0) {
		return;
	}
	io_outsw(at_base + AT_DATA, cmd, 6);
	if (at_wait(AT_DRQ, AT_DRQ, 2000000) != 0) {
		(void) at_in(AT_STAT);
		return;
	}
	io_insw(at_base + AT_DATA, buf, 9);
	at_last_key = buf[2] & 0x0f;
	at_last_asc = buf[12];
	at_last_ascq = buf[13];
	return;
}

/* hand one command block to the device and pull `bytes` back (may be 0) */
static int at_packet(unsigned char *cmd, unsigned char *buf, int bytes)
{
	int i, words, st;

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
	at_out(AT_LBA1, (bytes > 0) ? ((bytes & 0xff)) : 0);
	at_out(AT_LBA2, (bytes > 0) ? ((bytes >> 8) & 0xff) : 0);
	at_out(AT_CMD, 0xa0);			/* PACKET */
	if (at_wait(AT_DRQ, AT_DRQ, 400000) != 0) {
		at_sense();
		return -2;
	}
	io_outsw(at_base + AT_DATA, cmd, 6);	/* 12 byte cdb */
	if (bytes <= 0) {
		/* command with no data phase: wait for it to finish */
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
	words = bytes / 2;
	if (at_wait(AT_DRQ, AT_DRQ, 2000000) != 0) {
		at_sense();
		return -5;
	}
	io_insw(at_base + AT_DATA, buf, words);
	if ((bytes & 1) != 0) {
		/* odd byte count: drain the last word, keep the low byte */
		buf[bytes - 1] = io_in16(at_base + AT_DATA) & 0xff;
	}
	/* wait until the device releases the bus */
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

int atapi_ready(void)
{
	return at_ok;
}

int atapi_media_present(void)
{
	return at_media;
}

int atapi_media_check(void);

/* poll the drive so a swap is seen at the first refresh, not the second */
unsigned int atapi_media_gen(void)
{
	if (at_ok != 0) {
		atapi_media_check();
	}
	return at_gen;
}

unsigned int atapi_blocks(void)
{
	return at_blocks;
}

void atapi_model(char *out)
{
	int i = 0;

	while (i < 40 && at_model_buf[i] != 0) {
		out[i] = at_model_buf[i];
		i++;
	}
	out[i] = 0;
	while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
		out[i - 1] = 0;
		i--;
	}
	return;
}

int atapi_last_sense(void)
{
	return at_last_asc;
}

int atapi_last_key(void)
{
	return at_last_key;
}

/* zap the cdb helper */
static void at_zero(unsigned char *c, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		c[i] = 0;
	}
	return;
}

/* START STOP UNIT: start / stop the spindle (load / eject the tray) */
static int at_start_stop(int start, int eject)
{
	unsigned char c[12];

	at_zero(c, 12);
	c[0] = 0x1b;
	c[4] = (start != 0) ? 0x01 : 0x00;
	if (eject != 0) {
		c[4] |= 0x02;			/* LoEj */
	}
	return at_packet(c, 0, 0);
}

/* PREVENT ALLOW MEDIUM REMOVAL: prevent=0 lets the user press eject */
static int at_prevent(int prevent)
{
	unsigned char c[12];

	at_zero(c, 12);
	c[0] = 0x1e;
	c[4] = (prevent != 0) ? 0x01 : 0x00;
	return at_packet(c, 0, 0);
}

/* READ CAPACITY(10): 8 byte reply, last lba + block length */
static int at_capacity(unsigned int *pblocks)
{
	unsigned char cmd[12], buf[8];
	unsigned int last;

	at_zero(cmd, 12);
	cmd[0] = 0x25;
	if (at_packet(cmd, buf, 8) != 0) {
		return -1;
	}
	last = ((unsigned int) buf[0] << 24) | ((unsigned int) buf[1] << 16) |
	       ((unsigned int) buf[2] << 8) | (unsigned int) buf[3];
	*pblocks = last + 1;
	return 0;
}

/* Re-read the medium state: 0 = a readable disc is in the drive.
 * Bumps the generation counter whenever the state or the capacity changes,
 * so every cache above us (iso.c and the UI) can invalidate on swap. */
int atapi_media_check(void)
{
	unsigned char c[12];
	unsigned int blk = 0, old = at_blocks;
	int was = at_media;
	int rt = 0, tr;

	if (at_ok == 0) {
		at_media = 0;
		return -1;
	}
	at_zero(c, 12);
	c[0] = 0x00;				/* TEST UNIT READY */
	for (tr = 0; tr < 3; tr++) {
		rt = at_packet(c, 0, 0);
		if (rt == 0) {
			break;
		}
		at_delay400();
	}
	if (rt != 0) {
		at_media = 0;
		at_blocks = 0;
		if (was != 0) {
			at_gen++;
		}
		return -1;
	}
	if (at_capacity(&blk) != 0 || blk == 0) {
		at_media = 0;
		at_blocks = 0;
		if (was != 0) {
			at_gen++;
		}
		return -2;
	}
	if (was == 0 || blk != old) {
		at_gen++;			/* disc inserted or swapped */
	}
	at_blocks = blk;
	at_media = 1;
	return 0;
}

/* identify packet device on one channel/drive; 0 on success */
static int at_probe(int base, int drive)
{
	int i, w, st;
	int s0, s1, s2, s3;

	at_base = base;
	at_drive = drive;
	at_ok = 0;
	at_select(drive);
	at_delay400();
	st = at_in(AT_STAT);
	dbg_str("CD: ch=");
	dbg_hex((unsigned int) base);
	dbg_str(" drv=");
	dbg_dec(drive);
	dbg_str(" st=");
	dbg_hex((unsigned int) st);
	dbg_str("\r\n");
	if (st == 0 || st == 0xff) {
		return -1;			/* nothing on this drive */
	}
	/* the atapi signature sits in the chs registers before any command */
	s0 = at_in(AT_SECCNT) & 0xff;
	s1 = at_in(AT_LBA0) & 0xff;
	s2 = at_in(AT_LBA1) & 0xff;
	s3 = at_in(AT_LBA2) & 0xff;
	(void) s0; (void) s1; (void) s2; (void) s3;
	/* the signature registers are a hint only: several firmwares (and
	 * qemu's ide model) report zeros until a packet command is issued, so
	 * the real test is whether IDENTIFY PACKET DEVICE hands back data. */
	at_out(AT_SECCNT, 0);
	at_out(AT_LBA0, 0);
	at_out(AT_LBA1, 0);
	at_out(AT_LBA2, 0);
	at_out(AT_CMD, 0xa1);		/* IDENTIFY PACKET DEVICE */
	if (at_wait(AT_DRQ, AT_DRQ, 600000) != 0) {
		return -3;		/* an ata disk aborts the packet command */
	}
	{
		int nz = 0, pc = 0, w0 = 0;
		for (i = 0; i < 256; i++) {
			w = io_in16(at_base + AT_DATA) & 0xffff;
			if (i == 0) {
				w0 = w;
			}
			if (w != 0 && w != 0xffff) {
				nz++;
			}
			if (i >= 27 && i <= 46) {
				at_model_buf[(i - 27) * 2] = (w >> 8) & 0xff;
				at_model_buf[(i - 27) * 2 + 1] = w & 0xff;
			}
		}
		at_model_buf[40] = 0;
		for (i = 0; i < 40 && at_model_buf[i] != 0; i++) {
			if (at_model_buf[i] >= 0x20 && at_model_buf[i] < 0x7f) {
				pc++;
			}
		}
		dbg_str("CD: id w0=");
		dbg_hex((unsigned int) w0);
		dbg_str(" nz=");
		dbg_dec(nz);
		dbg_str(" pc=");
		dbg_dec(pc);
		dbg_str("\r\n");
		/* a real packet device answers with a printable model string and
		 * a mostly non-zero identify block; a floating channel does not */
		if (nz < 8 || pc < 4) {
			return -4;
		}
	}
	at_ok = 1;
	return 0;
}

static struct BLKDEV atapi_blk;

/* Alpha 1.80: publish the legacy IDE drive through the block device layer */
static void at_register(void)
{
	atapi_blk.name[0] = 'c';
	atapi_blk.name[1] = 'd';
	atapi_blk.name[2] = 'i';
	atapi_blk.name[3] = 'd';
	atapi_blk.name[4] = 'e';
	atapi_blk.name[5] = 0;
	atapi_blk.type = BLK_CDROM;
	atapi_blk.bs = AT_SECTOR;
	atapi_blk.ready = 1;
	atapi_blk.probe = atapi_ready;
	atapi_blk.media = atapi_media_present;
	atapi_blk.blocks = atapi_blocks;
	atapi_blk.gen = atapi_media_gen;
	atapi_blk.read = atapi_read;
	atapi_blk.write = 0;
	atapi_blk.model = atapi_model;
	atapi_blk.eject = atapi_eject;
	atapi_blk.load = atapi_load;
	atapi_blk.sense = atapi_last_sense;
	atapi_blk.check = atapi_media_check;
	blk_register(&atapi_blk);
	return;
}

int atapi_init(void)
{
	static const int bases[2] = { 0x1f0, 0x170 };
	int ch, d, r, i, mr;

	at_ok = 0;
	at_media = 0;
	at_blocks = 0;
	for (i = 0; i < 41; i++) {
		at_model_buf[i] = 0;
	}
	for (ch = 0; ch < 2; ch++) {
		for (d = 0; d < 2; d++) {
			r = at_probe(bases[ch], d);
			if (r != 0) {
				continue;
			}
			at_base = bases[ch];
			at_drive = d;
			at_ok = 1;
			/* never fight the user over the eject button */
			at_prevent(0);
			mr = atapi_media_check();
			at_register();
			dbg_str("CD: atapi ch=");
			dbg_dec(ch);
			dbg_str(" drv=");
			dbg_dec(d);
			if (mr != 0) {
				dbg_str(" no disc\r\n");
				return 0;	/* device is there, just empty */
			}
			dbg_str(" blocks=");
			dbg_dec((int) at_blocks);
			dbg_str("\r\n");
			return 0;
		}
	}
	at_ok = 0;
	dbg_str("CD: no atapi device\r\n");
	return -1;
}

/* one READ(10) pass; 0 ok, <0 transport error */
static int at_read10(unsigned int lba, unsigned char *buf, int n)
{
	unsigned char cmd[12];
	int k;

	for (k = 0; k < n; k++) {
		at_zero(cmd, 12);
		cmd[0] = 0x28;			/* READ(10) */
		cmd[2] = ((lba + (unsigned int) k) >> 24) & 0xff;
		cmd[3] = ((lba + (unsigned int) k) >> 16) & 0xff;
		cmd[4] = ((lba + (unsigned int) k) >> 8) & 0xff;
		cmd[5] = (lba + (unsigned int) k) & 0xff;
		cmd[7] = 0;
		cmd[8] = 1;			/* one block */
		if (at_packet(cmd, buf + k * AT_SECTOR, AT_SECTOR) != 0) {
			return -2;
		}
	}
	return 0;
}

/* read n 2048 byte sectors (CD sector size)
 * returns 0 ok, -1 no device / bad args, -2 media error, -3 disc removed */
int atapi_read(unsigned int lba, unsigned char *buf, int n)
{
	int r, tries;

	if (at_ok == 0 || n <= 0) {
		return -1;
	}
	for (tries = 0; tries < 2; tries++) {
		r = at_read10(lba, buf, n);
		if (r == 0) {
			return 0;
		}
		dbg_str("CD: read retry lba=");
		dbg_dec((int) lba);
		dbg_str(" asc=");
		dbg_hex((unsigned int) at_last_asc);
		dbg_str("\r\n");
		if (atapi_media_check() != 0) {
			return -3;		/* no disc any more: stop hammering */
		}
	}
	return -2;
}

/* eject / reload helpers (console "cdeject" and the disc browser use them) */
int atapi_eject(void)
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

int atapi_load(void)
{
	if (at_ok == 0) {
		return -1;
	}
	/* START=1 + LoEj=1 is the "load / close the tray" form; a bare
	 * START=1 only spins the motor and leaves the tray open. */
	at_start_stop(1, 1);
	at_media = 0;
	at_gen++;
	return atapi_media_check();
}

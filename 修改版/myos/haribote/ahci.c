/* ahci.c : AHCI (SATA) host controller, ATAPI optical + ATA disk (Alpha 1.80)
 *
 * The legacy driver in atapi.c talks to the two IDE channels at 0x1F0/0x170.
 * Machines built after ~2007 usually expose no IDE channel at all: the only
 * storage controller is an AHCI HBA, and both the hard disk and the DVD drive
 * hang off its SATA ports.  Without this file such a machine shows no C: and
 * no E: at all.
 *
 * What is implemented here is the minimal, polled (no interrupt) path:
 *   - find the controller by PCI class 01/06/01, map BAR5 (the ABAR);
 *   - walk PxPI, classify every port whose SSTS says the link is up by its
 *     device signature (0xEB140101 ATAPI, 0x00000101 ATA);
 *   - give each used port a command list, a received-FIS area and one
 *     command table, then start the port engine;
 *   - IDENTIFY PACKET DEVICE (0xA1) / IDENTIFY DEVICE (0xEC) to prove the
 *     device answers and to read model + capacity;
 *   - optical: run the same SCSI command set the IDE driver uses (TEST UNIT
 *     READY, READ CAPACITY, READ(10) 2048 bytes, START STOP, PREVENT ALLOW,
 *     REQUEST SENSE) by wrapping each CDB in an ATA PACKET (0xA0) with the
 *     ATAPI bit set in the command header;
 *   - disk: READ/WRITE DMA EXT (0x25/0x35) with 48 bit LBAs and 512 byte
 *     sectors, so a SATA-only machine still gets a writable C:;
 *   - register both with blkdev, so iso.c, file.c and the file manager see
 *     them exactly like the legacy IDE devices.
 *
 * Everything is identity mapped (pg.c maps 0xC0000000-0xFFFFFFFF uncached),
 * so a physical address is just its virtual address and the PRDT entries can
 * point straight at kernel buffers.
 */
#include "bootpack.h"

/* generic host control */
#define AH_CAP		0x00
#define AH_GHC		0x04
#define AH_IS		0x08
#define AH_PI		0x0c
#define AH_VS		0x10
#define AH_P0		0x100
#define AH_PSZ		0x80

/* port registers */
#define P_CLB		0x00
#define P_CLBU		0x04
#define P_FB		0x08
#define P_FBU		0x0c
#define P_IS		0x10
#define P_IE		0x14
#define P_CMD		0x18
#define P_TFD		0x20
#define P_SIG		0x24
#define P_SSTS		0x28
#define P_SCTL		0x2c
#define P_SERR		0x30
#define P_SACT		0x34
#define P_CI		0x38

#define CMD_ST		0x00000001
#define CMD_SUD		0x00000002
#define CMD_POD		0x00000004
#define CMD_CLO		0x00000008
#define CMD_FRE		0x00000010
#define CMD_CR		0x00008000
#define CMD_FR		0x00004000

#define TFD_ERR		0x01
#define TFD_DRQ		0x08
#define TFD_BSY		0x80

#define IS_TFES		0x40000000	/* task file error */

#define SIG_ATAPI	0xeb140101u
#define SIG_ATA		0x00000101u

static unsigned char *ah_mmio = 0;
static unsigned int ah_pb = 0;		/* port register base of the current port */
static unsigned int ah_mem = 0;		/* 4 KB scratch block of the current port */
static unsigned int ah_cl = 0;		/* command list (1 KB) */
static unsigned int ah_fis = 0;		/* received FIS (256 B) */
static unsigned int ah_ct = 0;		/* command table (128 B + PRDT) */

static unsigned int ah_pmem[32];

/* optical drive state */
static int ah_cd_port = -1;
static int ah_ok = 0;
static int ah_media = 0;
static int ah_media_known = 0;
static unsigned int ah_blocks = 0;
static unsigned int ah_gen = 1;
static int ah_key = 0;
static int ah_asc = 0;
static char ah_model_buf[41];
static struct BLKDEV ah_blk;

/* disk state */
static int ah_hd_port = -1;
static int ah_hd_ok = 0;
static unsigned int ah_hd_blocks = 0;
static char ah_hd_model[41];
static struct BLKDEV ah_hd_blk;

static unsigned int ah_r(unsigned int off)
{
	return *(volatile unsigned int *) (ah_mmio + off);
}

static void ah_w(unsigned int off, unsigned int v)
{
	*(volatile unsigned int *) (ah_mmio + off) = v;
	return;
}

static unsigned int ah_pr(unsigned int off)
{
	return ah_r(ah_pb + off);
}

static void ah_pw(unsigned int off, unsigned int v)
{
	ah_w(ah_pb + off, v);
	return;
}

/* point the register and buffer globals at one port */
static void ah_use(int p)
{
	ah_pb = AH_P0 + (unsigned int) p * AH_PSZ;
	ah_mem = ah_pmem[p];
	ah_cl = ah_mem;
	ah_fis = ah_mem + 0x400;
	ah_ct = ah_mem + 0x500;
	return;
}

static void ah_delay(void)
{
	int i;
	for (i = 0; i < 1000; i++) {
		(void) ah_pr(P_TFD);
	}
	return;
}

/* stop the port DMA engines so CLB/FB can be reprogrammed */
static int ah_stop(void)
{
	unsigned int v;
	int i;

	v = ah_pr(P_CMD);
	ah_pw(P_CMD, v & ~(CMD_ST | CMD_FRE));
	for (i = 0; i < 100000; i++) {
		v = ah_pr(P_CMD);
		if ((v & (CMD_CR | CMD_FR)) == 0) {
			return 0;
		}
	}
	return -1;
}

static int ah_start(void)
{
	unsigned int v;
	int i;

	v = ah_pr(P_CMD);
	ah_pw(P_CMD, v | CMD_FRE);
	v = ah_pr(P_CMD);
	ah_pw(P_CMD, v | CMD_ST);
	for (i = 0; i < 100000; i++) {
		v = ah_pr(P_CMD);
		if ((v & CMD_CR) != 0) {
			return 0;
		}
	}
	return -1;
}

/* Build one command in slot 0 and poll PxCI until the HBA retires it.
 *   cmd     ATA command byte (0xA0 packet, 0xA1/0xEC identify, 0x25/0x35 rw)
 *   atapi   1 = set the ATAPI bit in the header and copy cdb to ACMD
 *   cdb     12 byte SCSI block, or 0
 *   buf     data buffer (identity mapped physical), or 0
 *   bytes   transfer length; for ATAPI it is also the cylinder limit
 *   lba     starting sector (ATA disk commands)
 *   nsec    sector count (ATA disk commands)
 *   wr      1 = host to device
 * Returns 0 on success, <0 on a transport or task file error. */
static int ah_run(int cmd, int atapi, unsigned char *cdb, unsigned char *buf,
		  int bytes, unsigned int lba, int nsec, int wr)
{
	unsigned int *cl = (unsigned int *) ah_cl;
	unsigned char *ct = (unsigned char *) ah_ct;
	unsigned int *prd;
	unsigned int st;
	int i, prdtl;

	if (ah_mmio == 0 || ah_mem == 0) {
		return -1;
	}
	prdtl = (bytes > 0) ? 1 : 0;

	for (i = 0; i < 8; i++) {
		cl[i] = 0;
	}
	cl[0] = 5u | (atapi ? 0x20u : 0u) | (wr ? 0x40u : 0u) |
		(((unsigned int) prdtl) << 16);
	cl[1] = 0;
	cl[2] = ah_ct;
	cl[3] = 0;

	for (i = 0; i < 0x80; i++) {
		ct[i] = 0;
	}
	ct[0] = 0x27;				/* H2D register FIS */
	ct[1] = 0x80;				/* C = 1: command register update */
	ct[2] = (unsigned char) cmd;
	ct[3] = 0;				/* features: PIO, no DMA setup */
	ct[4] = (unsigned char) (lba & 0xff);
	/* ATAPI takes its transfer length from the cylinder registers, exactly
	 * like the legacy driver does on 0x1F4/0x1F5; an ATA disk uses them as
	 * LBA bits 8..23 and puts the count in the Count register below. */
	ct[5] = (unsigned char) (atapi ? (bytes & 0xff) : ((lba >> 8) & 0xff));
	ct[6] = (unsigned char) (atapi ? ((bytes >> 8) & 0xff) : ((lba >> 16) & 0xff));
	ct[7] = 0x40;				/* device/head: LBA */
	if (atapi == 0 && nsec > 0) {
		ct[8] = (unsigned char) ((lba >> 24) & 0xff);
		ct[12] = (unsigned char) (nsec & 0xff);
		ct[13] = (unsigned char) ((nsec >> 8) & 0xff);
	}

	if (atapi != 0 && cdb != 0) {
		for (i = 0; i < 12; i++) {
			ct[0x40 + i] = cdb[i];
		}
	}
	if (bytes > 0) {
		prd = (unsigned int *) (ct + 0x80);
		prd[0] = ((unsigned int) buf) & 0xfffffffc;
		prd[1] = 0;
		prd[2] = 0;
		prd[3] = ((unsigned int) (bytes - 1)) & 0x3fffff;
	}

	ah_pw(P_IS, 0xffffffff);
	ah_pw(P_SERR, 0xffffffff);
	ah_pw(P_CI, 1);

	st = 1;
	for (i = 0; i < 40000000; i++) {
		st = ah_pr(P_CI);
		if ((st & 1) == 0) {
			break;
		}
		if ((ah_pr(P_IS) & IS_TFES) != 0) {
			break;
		}
	}
	if ((st & 1) != 0) {
		ah_pw(P_CI, 0);
		return -2;			/* timed out */
	}
	st = ah_pr(P_TFD);
	if ((st & TFD_ERR) != 0) {
		return -3;
	}
	if ((ah_pr(P_IS) & IS_TFES) != 0) {
		return -4;
	}
	return 0;
}

static void ah_zero(unsigned char *c, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		c[i] = 0;
	}
	return;
}

/* ---- optical drive ---- */

/* REQUEST SENSE: keep key/asc so "no disc" can be told from a media error */
static void ah_sense(void)
{
	unsigned char cdb[12];
	unsigned char buf[18];

	ah_zero(cdb, 12);
	cdb[0] = 0x03;
	cdb[4] = 18;
	if (ah_run(0xa0, 1, cdb, buf, 18, 0, 0, 0) != 0) {
		return;
	}
	ah_key = buf[2] & 0x0f;
	ah_asc = buf[12];
	return;
}

/* wrap one CDB in a PACKET command */
static int ah_pkt(unsigned char *cdb, unsigned char *buf, int bytes)
{
	int r;

	r = ah_run(0xa0, 1, cdb, buf, bytes, 0, 0, 0);
	if (r != 0) {
		ah_sense();
	}
	return r;
}

/* READ CAPACITY(10): 8 byte reply, last lba + block length */
static int ah_capacity(unsigned int *pblocks)
{
	unsigned char cmd[12], buf[8];
	unsigned int last;

	ah_zero(cmd, 12);
	cmd[0] = 0x25;
	if (ah_pkt(cmd, buf, 8) != 0) {
		return -1;
	}
	last = ((unsigned int) buf[0] << 24) | ((unsigned int) buf[1] << 16) |
	       ((unsigned int) buf[2] << 8) | (unsigned int) buf[3];
	*pblocks = last + 1;
	return 0;
}

static int ah_start_stop(int start, int eject)
{
	unsigned char c[12];

	ah_zero(c, 12);
	c[0] = 0x1b;
	if (start != 0) {
		c[4] = 0x01;
	}
	if (eject != 0) {
		c[4] |= 0x02;
	}
	return ah_pkt(c, 0, 0);
}

static int ah_prevent(int prevent)
{
	unsigned char c[12];

	ah_zero(c, 12);
	c[0] = 0x1e;
	c[4] = (prevent != 0) ? 0x01 : 0x00;
	return ah_pkt(c, 0, 0);
}

/* TEST UNIT READY + READ CAPACITY, three tries to swallow UNIT ATTENTION */
static int ah_media_check(void)
{
	unsigned char c[12];
	unsigned int blk = 0, old = ah_blocks;
	int was = ah_media;
	int r = 0, tr;

	if (ah_ok == 0 || ah_cd_port < 0) {
		ah_media = 0;
		return -1;
	}
	ah_use(ah_cd_port);
	ah_zero(c, 12);
	c[0] = 0x00;
	for (tr = 0; tr < 3; tr++) {
		r = ah_pkt(c, 0, 0);
		if (r == 0) {
			break;
		}
		ah_delay();
	}
	if (r != 0) {
		ah_media = 0;
		ah_blocks = 0;
		if (was != 0 || ah_media_known == 0) {
			ah_gen++;
		}
		ah_media_known = 1;
		return -1;
	}
	if (ah_capacity(&blk) != 0 || blk == 0) {
		ah_media = 0;
		ah_blocks = 0;
		if (was != 0 || ah_media_known == 0) {
			ah_gen++;
		}
		ah_media_known = 1;
		return -2;
	}
	if (was == 0 || blk != old) {
		ah_gen++;
	}
	ah_blocks = blk;
	ah_media = 1;
	ah_media_known = 1;
	return 0;
}

/* one READ(10) pass over n 2048 byte sectors */
static int ah_read10(unsigned int lba, unsigned char *buf, int n)
{
	unsigned char cmd[12];
	int k;

	for (k = 0; k < n; k++) {
		ah_zero(cmd, 12);
		cmd[0] = 0x28;
		cmd[2] = ((lba + (unsigned int) k) >> 24) & 0xff;
		cmd[3] = ((lba + (unsigned int) k) >> 16) & 0xff;
		cmd[4] = ((lba + (unsigned int) k) >> 8) & 0xff;
		cmd[5] = (lba + (unsigned int) k) & 0xff;
		cmd[8] = 1;
		if (ah_pkt(cmd, buf + k * 2048, 2048) != 0) {
			return -1;
		}
	}
	return 0;
}

static int ah_drv_read(unsigned int lba, unsigned char *buf, int n)
{
	int r, tries;

	if (ah_ok == 0 || n <= 0) {
		return -1;
	}
	ah_use(ah_cd_port);
	for (tries = 0; tries < 2; tries++) {
		r = ah_read10(lba, buf, n);
		if (r == 0) {
			return 0;
		}
		if (ah_media_check() != 0) {
			return -3;
		}
	}
	return -2;
}

static int ah_drv_ready(void)
{
	return ah_ok;
}

static int ah_drv_media(void)
{
	return ah_media;
}

static unsigned int ah_drv_blocks(void)
{
	return ah_blocks;
}

/* The generation counter is what iso_sync() compares to decide whether the
 * mounted volume is still the disc that is in the drive, so it must poll the
 * drive: a swapped disc has to be noticed on the very first refresh, before
 * the stale root directory of the previous volume is used again. */
static unsigned int ah_drv_gen(void)
{
	if (ah_ok != 0 && ah_cd_port >= 0) {
		ah_media_check();
	}
	return ah_gen;
}

static void ah_drv_model(char *out)
{
	int i = 0;

	while (i < 40 && ah_model_buf[i] != 0) {
		out[i] = ah_model_buf[i];
		i++;
	}
	out[i] = 0;
	while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
		out[i - 1] = 0;
		i--;
	}
	return;
}

static int ah_drv_eject(void)
{
	if (ah_ok == 0 || ah_cd_port < 0) {
		return -1;
	}
	ah_use(ah_cd_port);
	ah_prevent(0);
	ah_start_stop(0, 1);
	ah_media = 0;
	ah_blocks = 0;
	ah_gen++;
	return 0;
}

static int ah_drv_load(void)
{
	if (ah_ok == 0 || ah_cd_port < 0) {
		return -1;
	}
	ah_use(ah_cd_port);
	ah_start_stop(1, 1);
	ah_media = 0;
	ah_gen++;
	return ah_media_check();
}

static int ah_drv_sense(void)
{
	return ah_asc;
}

static int ah_drv_check(void)
{
	if (ah_cd_port < 0) {
		return -1;
	}
	ah_use(ah_cd_port);
	return ah_media_check();
}

/* ---- ATA disk on a SATA port ---- */

static int ah_hd_read(unsigned int lba, unsigned char *buf, int n)
{
	int done = 0, chunk;

	if (ah_hd_ok == 0 || n <= 0) {
		return -1;
	}
	ah_use(ah_hd_port);
	while (done < n) {
		chunk = n - done;
		if (chunk > 64) {
			chunk = 64;
		}
		if (ah_run(0x25, 0, 0, buf + done * 512, chunk * 512,
			   lba + (unsigned int) done, chunk, 0) != 0) {
			return -2;
		}
		done += chunk;
	}
	return 0;
}

static int ah_hd_write(unsigned int lba, unsigned char *buf, int n)
{
	int done = 0, chunk;

	if (ah_hd_ok == 0 || n <= 0) {
		return -1;
	}
	ah_use(ah_hd_port);
	while (done < n) {
		chunk = n - done;
		if (chunk > 64) {
			chunk = 64;
		}
		if (ah_run(0x35, 0, 0, buf + done * 512, chunk * 512,
			   lba + (unsigned int) done, chunk, 1) != 0) {
			return -2;
		}
		done += chunk;
	}
	return 0;
}

static void ah_hd_model_out(char *out)
{
	int i = 0;

	while (i < 40 && ah_hd_model[i] != 0) {
		out[i] = ah_hd_model[i];
		i++;
	}
	out[i] = 0;
	while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
		out[i - 1] = 0;
		i--;
	}
	return;
}

static int ah_hd_probe(void)
{
	return ah_hd_ok;
}

static unsigned int ah_hd_size(void)
{
	return ah_hd_blocks;
}

/* IDENTIFY PACKET DEVICE (0xA1) or IDENTIFY DEVICE (0xEC).
 * Also proves the port really drives the device class it claims. */
static int ah_identify(int port, int cmd, char *model, unsigned int *psec)
{
	unsigned char buf[512];
	unsigned int sec = 0, l48;
	int i, w, nz = 0, pc = 0;

	ah_use(port);
	if (ah_run(cmd, 0, 0, buf, 512, 0, 0, 0) != 0) {
		return -1;
	}
	for (i = 0; i < 256; i++) {
		w = ((int) buf[i * 2 + 1] << 8) | (int) buf[i * 2];
		if (w != 0 && w != 0xffff) {
			nz++;
		}
		if (i >= 27 && i <= 46) {
			model[(i - 27) * 2] = buf[i * 2 + 1];
			model[(i - 27) * 2 + 1] = buf[i * 2];
		}
		if (i == 60) {
			sec = (unsigned int) w;
		}
		if (i == 61) {
			sec |= ((unsigned int) w) << 16;
		}
		if (i == 100) {
			sec = (unsigned int) w;
		}
		if (i == 101) {
			sec |= ((unsigned int) w) << 16;
		}
		if (i == 102) {
			l48 = ((unsigned int) w) << 16;
			sec |= l48 << 16;
		}
	}
	model[40] = 0;
	for (i = 0; i < 40 && model[i] != 0; i++) {
		if (model[i] >= 0x20 && model[i] < 0x7f) {
			pc++;
		}
	}
	dbg_str("AHCI: id port=");
	dbg_dec(port);
	dbg_str(" nz=");
	dbg_dec(nz);
	dbg_str(" pc=");
	dbg_dec(pc);
	dbg_str(" sec=");
	dbg_dec((int) sec);
	dbg_str("\r\n");
	if (nz < 8 || pc < 4) {
		return -2;
	}
	if (psec != 0) {
		*psec = sec;
	}
	return 0;
}

/* program one port: buffers and engine */
static int ah_port_start(int port)
{
	unsigned int sig, ssts, a;

	ah_use(port);
	sig = ah_pr(P_SIG);
	ssts = ah_pr(P_SSTS);
	dbg_str("AHCI: port ");
	dbg_dec(port);
	dbg_str(" sig=");
	dbg_hex(sig);
	dbg_str(" ssts=");
	dbg_hex(ssts & 0xfff);
	dbg_str("\r\n");
	if ((ssts & 0x0f) != 3) {
		return -2;			/* link down: nothing attached */
	}
	if (sig != SIG_ATAPI && sig != SIG_ATA) {
		return -1;
	}
	ah_pmem[port] = memman_alloc_high_4k((struct MEMMAN *) MEMMAN_ADDR, 0x1000);
	if (ah_pmem[port] == 0) {
		return -3;
	}
	for (a = 0; a < 0x400; a += 4) {
		*(volatile unsigned int *) (ah_pmem[port] + a) = 0;
	}
	ah_use(port);
	if (ah_stop() != 0) {
		return -4;
	}
	ah_pw(P_CLB, ah_cl);
	ah_pw(P_CLBU, 0);
	ah_pw(P_FB, ah_fis);
	ah_pw(P_FBU, 0);
	ah_pw(P_IS, 0xffffffff);
	ah_pw(P_IE, 0);
	ah_pw(P_SERR, 0xffffffff);
	ah_pw(P_CMD, ah_pr(P_CMD) | CMD_POD | CMD_SUD);
	if (ah_start() != 0) {
		return -5;
	}
	ah_delay();
	return 0;
}

int ahci_ready(void)
{
	return ah_ok;
}

int ahci_init(void)
{
	unsigned int id, cls, bar, cmd, cap, pi, ghc;
	int i, n, p, nports, r, hit = 0;

	ah_ok = 0;
	ah_hd_ok = 0;
	ah_cd_port = -1;
	ah_hd_port = -1;
	ah_media = 0;
	ah_media_known = 0;
	ah_blocks = 0;
	ah_mmio = 0;
	for (i = 0; i < 41; i++) {
		ah_model_buf[i] = 0;
		ah_hd_model[i] = 0;
	}
	for (i = 0; i < 32; i++) {
		ah_pmem[i] = 0;
	}
	n = pci_count();
	for (i = 0; i < n; i++) {
		if (pci_get(i, &id, &cls, &bar) != 0) {
			continue;
		}
		if (((cls >> 24) & 0xff) != 0x01) {
			continue;
		}
		if (((cls >> 16) & 0xff) != 0x06) {
			continue;
		}
		if (((cls >> 8) & 0xff) != 0x01) {
			continue;		/* not an AHCI programming interface */
		}
		bar = pci_cfg_reg(i, 0x24);
		if (bar == 0 || bar == 0xffffffff || (bar & 1) != 0) {
			continue;
		}
		if ((bar & 0x4) != 0 && pci_cfg_reg(i, 0x28) != 0) {
			continue;		/* 64 bit BAR above 4 GB */
		}
		bar &= 0xfffffff0;
		if (bar < 0x10000) {
			continue;
		}
		cmd = pci_cfg_reg(i, 0x04);
		if ((cmd & 0x6) != 0x6) {
			pci_cfg_write(i, 0x04, cmd | 0x6);	/* mem + bus master */
		}
		ah_mmio = (unsigned char *) bar;
		cap = ah_r(AH_CAP);
		ghc = ah_r(AH_GHC);
		if ((ghc & 0x80000000u) == 0) {
			ah_w(AH_GHC, ghc | 0x80000000u);	/* AHCI enable */
		}
		pi = ah_r(AH_PI);
		nports = (int) ((cap & 0x1f) + 1);
		if (nports > 32) {
			nports = 32;
		}
		dbg_str("AHCI: abar=");
		dbg_hex(bar);
		dbg_str(" cap=");
		dbg_hex(cap);
		dbg_str(" pi=");
		dbg_hex(pi);
		dbg_str(" vs=");
		dbg_hex(ah_r(AH_VS));
		dbg_str("\r\n");

		for (p = 0; p < nports && p < 32; p++) {
			if ((pi & (1u << p)) == 0) {
				continue;
			}
			r = ah_port_start(p);
			if (r != 0) {
				continue;
			}
			ah_use(p);
			if (ah_pr(P_SIG) == SIG_ATAPI && ah_cd_port < 0) {
				r = ah_identify(p, 0xa1, ah_model_buf, 0);
				if (r != 0) {
					continue;
				}
				ah_cd_port = p;
				ah_ok = 1;
				ah_prevent(0);
				r = ah_media_check();
				dbg_str("AHCI: atapi port=");
				dbg_dec(p);
				if (r != 0) {
					dbg_str(" no disc asc=");
					dbg_hex((unsigned int) ah_asc);
					dbg_str("\r\n");
				} else {
					dbg_str(" blocks=");
					dbg_dec((int) ah_blocks);
					dbg_str("\r\n");
				}
				ah_blk.name[0] = 'c';
				ah_blk.name[1] = 'd';
				ah_blk.name[2] = 'a';
				ah_blk.name[3] = 'h';
				ah_blk.name[4] = 0;
				ah_blk.type = BLK_CDROM;
				ah_blk.bs = 2048;
				ah_blk.ready = 1;
				ah_blk.probe = ah_drv_ready;
				ah_blk.media = ah_drv_media;
				ah_blk.blocks = ah_drv_blocks;
				ah_blk.gen = ah_drv_gen;
				ah_blk.read = ah_drv_read;
				ah_blk.write = 0;
				ah_blk.model = ah_drv_model;
				ah_blk.eject = ah_drv_eject;
				ah_blk.load = ah_drv_load;
				ah_blk.sense = ah_drv_sense;
				ah_blk.check = ah_drv_check;
				blk_register(&ah_blk);
				hit = 1;
				continue;
			}
			if (ah_pr(P_SIG) == SIG_ATA && ah_hd_port < 0) {
				r = ah_identify(p, 0xec, ah_hd_model, &ah_hd_blocks);
				if (r != 0 || ah_hd_blocks == 0) {
					continue;
				}
				ah_hd_port = p;
				ah_hd_ok = 1;
				dbg_str("AHCI: ata port=");
				dbg_dec(p);
				dbg_str(" blocks=");
				dbg_dec((int) ah_hd_blocks);
				dbg_str("\r\n");
				ah_hd_blk.name[0] = 'h';
				ah_hd_blk.name[1] = 'd';
				ah_hd_blk.name[2] = 'a';
				ah_hd_blk.name[3] = 'h';
				ah_hd_blk.name[4] = 0;
				ah_hd_blk.type = BLK_DISK;
				ah_hd_blk.bs = 512;
				ah_hd_blk.ready = 1;
				ah_hd_blk.probe = ah_hd_probe;
				ah_hd_blk.media = 0;
				ah_hd_blk.blocks = ah_hd_size;
				ah_hd_blk.gen = 0;
				ah_hd_blk.read = ah_hd_read;
				ah_hd_blk.write = ah_hd_write;
				ah_hd_blk.model = ah_hd_model_out;
				ah_hd_blk.eject = 0;
				ah_hd_blk.load = 0;
				ah_hd_blk.sense = 0;
				ah_hd_blk.check = 0;
				blk_register(&ah_hd_blk);
				hit = 1;
			}
		}
	}
	if (hit == 0) {
		ah_ok = 0;
		dbg_str("AHCI: no usable device\r\n");
		return -1;
	}
	return 0;
}

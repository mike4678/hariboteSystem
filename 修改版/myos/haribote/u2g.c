/* u2g.c : Unicode -> GBK table for Joliet file names (Alpha 1.79)
 *
 * The font layer (cn.c) draws GBK encoded strings, but Joliet directory
 * records carry UCS-2 names.  A full mapping table is far too large to live
 * in the kernel image (the image is streamed in below 0x9FC00 and only has a
 * few sectors spare), so the table ships as U2G.TBL on the boot volume and is
 * loaded on the first Joliet mount.
 *
 * File format (little endian):
 *   +0   "U2G1"
 *   +4   u32 count
 *   +8   count x { u16 unicode, u16 gbk } sorted by unicode
 * Only code points that map to a two byte GBK sequence are stored; ASCII is
 * handled directly by the caller and everything else degrades to '?'.
 */
#include "bootpack.h"

#define U2G_MAX		26000

static unsigned char *u2g_tbl = 0;
static int u2g_n = 0;

static unsigned int u2g_rd16(unsigned char *p)
{
	return ((unsigned int) p[0]) | ((unsigned int) p[1] << 8);
}

static unsigned int u2g_rd32(unsigned char *p)
{
	return u2g_rd16(p) | (u2g_rd16(p + 2) << 16);
}

/* 0 = loaded (or already loaded), <0 = table missing / bad */
int u2g_load(void)
{
	unsigned char *p;
	int sz = 0;
	unsigned int n;

	if (u2g_tbl != 0) {
		return 0;
	}
	p = f32_readname("U2G.TBL", &sz);
	if (p == 0 || sz < 8) {
		dbg_str("U2G: table missing\r\n");
		return -1;
	}
	if (p[0] != 'U' || p[1] != '2' || p[2] != 'G' || p[3] != '1') {
		dbg_str("U2G: bad magic\r\n");
		return -2;
	}
	n = u2g_rd32(p + 4);
	if (n == 0 || n > U2G_MAX || (unsigned int) sz < 8 + n * 4) {
		dbg_str("U2G: bad size\r\n");
		return -3;
	}
	u2g_tbl = p;
	u2g_n = (int) n;
	dbg_str("U2G: table entries=");
	dbg_dec((int) n);
	dbg_str("\r\n");
	return 0;
}

int u2g_ready(void)
{
	return (u2g_tbl != 0) ? 1 : 0;
}

/* GBK code (b1<<8|b2) for one UCS-2 code point, 0 when unmapped */
unsigned int u2g(unsigned int uc)
{
	unsigned char *e;
	int lo = 0, hi = u2g_n - 1, mid;
	unsigned int v;

	if (u2g_tbl == 0) {
		return 0;
	}
	while (lo <= hi) {
		mid = (lo + hi) / 2;
		e = u2g_tbl + 8 + mid * 4;
		v = u2g_rd16(e);
		if (v == uc) {
			return u2g_rd16(e + 2);
		}
		if (v < uc) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	return 0;
}

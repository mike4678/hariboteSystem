/* iso.c : ISO9660 (CD-ROM) read-only filesystem (Alpha 1.79)
 *
 * Serves the disc tree with the same "path in, entries / bytes out" shape
 * the FAT32 layer uses, so the shell, the disc browser and the file manager
 * can browse a disc without new plumbing.
 *
 * 1.79 changes:
 *   - Joliet: the supplementary volume descriptor is preferred when present,
 *     so long / Chinese file names survive instead of degrading to 8.3.
 *     UCS-2 names are converted to GBK through U2G.TBL (loaded lazily from
 *     the boot volume); characters with no GBK code fall back to '?'.
 *   - media generation: iso_sync() re-mounts (or drops the volume) whenever
 *     atapi_media_gen() moved, so ejecting or swapping a disc never serves
 *     stale directory or file bytes.
 *   - iso_list_ent() fills the file manager's FAT32ENT rows directly, which
 *     keeps the 128 entry list on the caller's existing buffer.
 */
#include "bootpack.h"

#define ISO_SEC		2048

static int iso_ok = 0;
static int iso_jol = 0;			/* using the Joliet tree */
static unsigned int iso_root_lba = 0;
static unsigned int iso_root_size = 0;
static unsigned int iso_blocks = 0;
static char iso_vid[33];
static unsigned char iso_buf[ISO_SEC];
static unsigned int iso_gen = 0;	/* media generation of the mounted disc */

static unsigned int iso_le32(unsigned char *p)
{
	return (unsigned int) p[0] | ((unsigned int) p[1] << 8) |
	       ((unsigned int) p[2] << 16) | ((unsigned int) p[3] << 24);
}

static char iso_up(char c)
{
	if (c >= 'a' && c <= 'z') {
		return (char) (c - 'a' + 'A');
	}
	return c;
}

int iso_ready(void)
{
	return iso_ok;
}

int iso_joliet(void)
{
	return iso_jol;
}

unsigned int iso_total_blocks(void)
{
	return iso_blocks;
}

void iso_volume_id(char *out)
{
	int i;
	for (i = 0; i < 32 && iso_vid[i] != 0; i++) {
		out[i] = iso_vid[i];
	}
	out[i] = 0;
	while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
		out[i - 1] = 0;
		i--;
	}
	return;
}

/* decode one identifier byte range into a GBK display name.
 * joliet identifiers are UCS-2 big endian, plain ones are 8 bit chars. */
static int iso_dec_name(unsigned char *id, int len, char *out, int max)
{
	int i, k = 0;

	if (len <= 0) {
		out[0] = 0;
		return 0;
	}
	if (iso_jol != 0) {
		for (i = 0; i + 1 < len && k < max - 2; i += 2) {
			unsigned int uc = ((unsigned int) id[i] << 8) | id[i + 1];
			if (uc == 0) {
				break;
			}
			if (uc == ';') {
				break;			/* strip the ";1" version */
			}
			if (uc < 0x80) {
				out[k++] = (char) uc;
			} else {
				unsigned int g = u2g(uc);
				if (g != 0) {
					out[k++] = (char) ((g >> 8) & 0xff);
					out[k++] = (char) (g & 0xff);
				} else {
					out[k++] = '?';
				}
			}
		}
	} else {
		for (i = 0; i < len && k < max - 1; i++) {
			if (id[i] == ';') {
				break;
			}
			out[k++] = (char) id[i];
		}
	}
	out[k] = 0;
	while (k > 0 && (out[k - 1] == '.' || out[k - 1] == ' ')) {
		out[k - 1] = 0;
		k--;
	}
	return k;
}

/* copy one directory record's name into out, dropping ";1" and the '.'/..' */
static void iso_name(unsigned char *rec, char *out, int max)
{
	int len = rec[32];

	if (len == 1 && (rec[33] == 0 || rec[33] == 1)) {
		out[0] = 0;			/* self / parent */
		return;
	}
	if (iso_jol != 0 && len == 2 && rec[33] == 0 && (rec[34] == 0 || rec[34] == 1)) {
		out[0] = 0;			/* self / parent in UCS-2 */
		return;
	}
	iso_dec_name(rec + 33, len, out, max);
	return;
}

static int iso_name_eq(char *a, char *b)
{
	int i = 0;
	while (a[i] != 0 && b[i] != 0) {
		if (iso_up(a[i]) != iso_up(b[i])) {
			return 0;
		}
		i++;
	}
	return (a[i] == 0 && b[i] == 0) ? 1 : 0;
}

/* pick the descriptor that describes the tree we want to use */
static void iso_take_desc(unsigned char *d)
{
	int i;

	iso_blocks = iso_le32(d + 80);
	iso_root_lba = iso_le32(d + 156 + 2);
	iso_root_size = iso_le32(d + 156 + 10);
	for (i = 0; i < 32; i++) {
		iso_vid[i] = (char) d[40 + i];
	}
	iso_vid[32] = 0;
	if (iso_jol != 0) {
		/* the Joliet volume id is UCS-2: decode it for the title bar */
		char tmp[33];
		iso_dec_name(d + 40, 32, tmp, 33);
		for (i = 0; i < 32; i++) {
			iso_vid[i] = tmp[i];
			if (tmp[i] == 0) {
				break;
			}
		}
		iso_vid[32] = 0;
	}
	return;
}

int iso_mount(void)
{
	unsigned char *d;
	int i, lba;
	int have_pvd = 0;

	iso_ok = 0;
	iso_jol = 0;
	if (blk_cd_ready() == 0) {
		return -1;
	}
	if (blk_cd_media() == 0) {
		if (blk_cd_check() != 0) {
			iso_gen = blk_cd_gen();
			return -2;
		}
	}
	if (blk_cd_read(16, iso_buf, 1) != 0) {
		dbg_str("ISO: cannot read pvd\r\n");
		iso_gen = blk_cd_gen();
		return -2;
	}
	d = iso_buf;
	if (d[0] != 1 || d[1] != 'C' || d[2] != 'D' || d[3] != '0' || d[4] != '0' || d[5] != '1') {
		dbg_str("ISO: no iso9660 pvd\r\n");
		iso_gen = blk_cd_gen();
		return -3;
	}
	have_pvd = 1;
	iso_jol = 0;
	iso_take_desc(iso_buf);
	/* look for a Joliet supplementary descriptor right after the primary */
	for (lba = 17; lba < 32; lba++) {
		if (blk_cd_read((unsigned int) lba, iso_buf, 1) != 0) {
			break;
		}
		if (iso_buf[0] == 255) {
			break;			/* terminator */
		}
		if (iso_buf[0] != 2) {
			continue;
		}
		if (iso_buf[1] != 'C' || iso_buf[2] != 'D' || iso_buf[3] != '0' ||
		    iso_buf[4] != '0' || iso_buf[5] != '1') {
			continue;
		}
		if (iso_buf[88] == '%' && iso_buf[89] == '/' &&
		    (iso_buf[90] == '@' || iso_buf[90] == 'E' || iso_buf[90] == 'C')) {
			iso_jol = 1;
			u2g_load();		/* GBK table for the names */
			iso_take_desc(iso_buf);
			break;
		}
	}
	if (have_pvd == 0) {
		iso_gen = blk_cd_gen();
		return -3;
	}
	iso_ok = 1;
	iso_gen = blk_cd_gen();
	dbg_str("ISO: mounted vol=");
	{
		char v[33];
		iso_volume_id(v);
		dbg_str(v);
	}
	dbg_str(" blocks=");
	dbg_dec((int) iso_blocks);
	dbg_str(" root=");
	dbg_dec((int) iso_root_lba);
	dbg_str(" joliet=");
	dbg_dec(iso_jol);
	dbg_str("\r\n");
	return 0;
}

/* Called before any disc access: re-mount after an insert / swap / eject.
 * Returns 1 when a readable volume is mounted, 0 when the drive is empty,
 * negative on an unreadable disc. */
int iso_sync(void)
{
	if (blk_cd_ready() == 0) {
		iso_ok = 0;
		return -1;
	}
	if (iso_ok != 0 && iso_gen == blk_cd_gen()) {
		return 1;
	}
	if (blk_cd_check() != 0) {
		/* empty drive: one explicit load attempt, then report no disc */
		if (blk_cd_load() != 0) {
			iso_ok = 0;
			iso_gen = blk_cd_gen();
			return 0;
		}
	}
	if (iso_mount() != 0) {
		return -1;
	}
	return (iso_ok != 0) ? 1 : -1;
}

/* walk one component inside a directory; returns 0 and fills lba/size/isdir */
static int iso_step(unsigned int dir_lba, unsigned int dir_size, char *want,
		    unsigned int *plba, unsigned int *psize, int *pdir)
{
	unsigned int s, off;
	int len;
	char nm[80];

	if (dir_size == 0 || dir_size > 0x00400000) {
		return -1;
	}
	for (s = 0; s < (dir_size + ISO_SEC - 1) / ISO_SEC; s++) {
		if (blk_cd_read(dir_lba + s, iso_buf, 1) != 0) {
			return -1;
		}
		off = 0;
		while (off + 34 <= ISO_SEC) {
			len = iso_buf[off];
			if (len == 0) {
				break;			/* rest of the sector is padding */
			}
			if (len < 34 || off + (unsigned int) len > ISO_SEC) {
				break;
			}
			iso_name(iso_buf + off, nm, 79);
			if (nm[0] != 0 && iso_name_eq(nm, want) != 0) {
				*plba = iso_le32(iso_buf + off + 2);
				*psize = iso_le32(iso_buf + off + 10);
				*pdir = (iso_buf[off + 25] & 0x02) ? 1 : 0;
				return 0;
			}
			off += (unsigned int) len;
		}
	}
	return -2;
}

/* resolve a path (backslash or slash, leading sep optional) */
int iso_resolve(char *path, unsigned int *plba, unsigned int *psize, int *pdir)
{
	unsigned int lba = iso_root_lba, size = iso_root_size;
	int dir = 1;
	char comp[80];
	int i = 0, k = 0;

	if (iso_ok == 0) {
		return -1;
	}
	while (path[i] == '\\' || path[i] == '/') {
		i++;
	}
	if (path[i] == 0) {
		*plba = lba;
		*psize = size;
		*pdir = 1;
		return 0;
	}
	for (;;) {
		comp[k] = path[i];
		if (path[i] == '\\' || path[i] == '/' || path[i] == 0) {
			comp[k] = 0;
			if (k > 0) {
				if (dir == 0) {
					return -2;	/* a file cannot hold entries */
				}
				if (iso_step(lba, size, comp, &lba, &size, &dir) != 0) {
					return -3;
				}
			}
			k = 0;
			if (path[i] == 0) {
				break;
			}
		} else {
			k++;
			if (k >= 79) {
				return -4;
			}
		}
		i++;
	}
	*plba = lba;
	*psize = size;
	*pdir = dir;
	return 0;
}

/* list a directory; returns entry count, fills names like "NAME.EXT" */
int iso_list(char *path, struct ISOENT *out, int max)
{
	unsigned int lba, size, s, off, elba, esize;
	int dir, len, n = 0;
	char nm[80];

	if (iso_resolve(path, &lba, &size, &dir) != 0) {
		return -1;
	}
	if (dir == 0) {
		return -2;
	}
	for (s = 0; s < (size + ISO_SEC - 1) / ISO_SEC && n < max; s++) {
		if (blk_cd_read(lba + s, iso_buf, 1) != 0) {
			return -3;
		}
		off = 0;
		while (off + 34 <= ISO_SEC && n < max) {
			len = iso_buf[off];
			if (len == 0 || len < 34 || off + (unsigned int) len > ISO_SEC) {
				break;
			}
			iso_name(iso_buf + off, nm, 79);
			if (nm[0] != 0) {
				int k;
				for (k = 0; k < 63 && nm[k] != 0; k++) {
					out[n].name[k] = nm[k];
				}
				out[n].name[k] = 0;
				elba = iso_le32(iso_buf + off + 2);
				esize = iso_le32(iso_buf + off + 10);
				out[n].lba = elba;
				out[n].size = esize;
				out[n].dir = (iso_buf[off + 25] & 0x02) ? 1 : 0;
				n++;
			}
			off += (unsigned int) len;
		}
	}
	return n;
}

/* same listing, but shaped for the file manager's FAT32ENT rows */
int iso_list_ent(char *path, struct FAT32ENT *out, int max)
{
	unsigned int lba, size, s, off, elba, esize;
	int dir, len, n = 0;
	char nm[80];

	if (iso_resolve(path, &lba, &size, &dir) != 0) {
		return -1;
	}
	if (dir == 0) {
		return -2;
	}
	for (s = 0; s < (size + ISO_SEC - 1) / ISO_SEC && n < max; s++) {
		if (blk_cd_read(lba + s, iso_buf, 1) != 0) {
			return -3;
		}
		off = 0;
		while (off + 34 <= ISO_SEC && n < max) {
			int k;
			len = iso_buf[off];
			if (len == 0 || len < 34 || off + (unsigned int) len > ISO_SEC) {
				break;
			}
			iso_name(iso_buf + off, nm, 79);
			if (nm[0] != 0) {
				for (k = 0; k < 63 && nm[k] != 0; k++) {
					out[n].name[k] = nm[k];
				}
				out[n].name[k] = 0;
				elba = iso_le32(iso_buf + off + 2);
				esize = iso_le32(iso_buf + off + 10);
				out[n].cluster = elba;
				out[n].size = esize;
				out[n].attr = (iso_buf[off + 25] & 0x02) ? 0x10 : 0x20;
				/* dates: 7 byte recording date at +18 (y-1900 m d h m s gmt) */
				{
					unsigned char *rd = iso_buf + off + 18;
					unsigned int y = 1900 + rd[0];
					out[n].mdate = ((y - 1980) << 9) | ((unsigned int) rd[1] << 5) | rd[2];
					out[n].mtime = ((unsigned int) rd[3] << 11) | ((unsigned int) rd[4] << 5) | (rd[5] / 2);
					out[n].cdate = out[n].mdate;
					out[n].ctime = out[n].mtime;
					out[n].adate = out[n].mdate;
				}
				n++;
			}
			off += (unsigned int) len;
		}
	}
	return n;
}

/* read a whole file (capped at maxlen); returns bytes read or negative */
int iso_read(char *path, unsigned char *buf, int maxlen, int *psize)
{
	unsigned int lba, size;
	int dir, n;

	if (iso_resolve(path, &lba, &size, &dir) != 0) {
		return -1;
	}
	if (dir != 0) {
		return -2;
	}
	n = (int) size;
	if (n > maxlen) {
		n = maxlen;
	}
	if (n > 0) {
		/* read sector by sector into a scratch block and copy out only the
		   bytes the caller asked for -- reading straight into the caller's
		   buffer smashes short ones, because ATAPI always moves 2048 bytes */
		static unsigned char rd[ISO_SEC];
		int s, off = 0, secs = (n + ISO_SEC - 1) / ISO_SEC;
		for (s = 0; s < secs; s++) {
			int chunk = n - off, k;
			if (chunk > ISO_SEC) {
				chunk = ISO_SEC;
			}
			if (blk_cd_read(lba + (unsigned int) s, rd, 1) != 0) {
				return -3;
			}
			for (k = 0; k < chunk; k++) {
				buf[off + k] = rd[k];
			}
			off += chunk;
		}
	}
	if (psize != 0) {
		*psize = (int) size;
	}
	return n;
}

/* Load a whole file into a 4KB aligned heap block (caller frees with alloc).
 * Returns 0 when the path is missing or the read failed midway. */
unsigned char *iso_load(char *path, int *psize, int *palloc)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned int lba, size;
	int dir, alloc, got;
	unsigned char *p;

	{
		int rr = iso_resolve(path, &lba, &size, &dir);
		if (rr != 0 || dir != 0) {
			return 0;
		}
	}
	alloc = (int) ((size + 4095) & 0xfffff000);
	if (alloc <= 0) {
		alloc = 4096;
	}
	p = (unsigned char *) memman_alloc_4k(memman, (unsigned int) alloc);
	if (p == 0) {
		return 0;
	}
	got = iso_read(path, p, (int) size, 0);
	if (got < 0) {
		memman_free_4k(memman, (int) p, (unsigned int) alloc);
		return 0;
	}
	if (psize != 0) {
		*psize = got;
	}
	if (palloc != 0) {
		*palloc = alloc;
	}
	return p;
}

/* decimal number -> tail of dst (used by the shell commands) */
char *iso_fmt_num(char *dst, unsigned int v)
{
	char t[12];
	int i = 0, k;

	if (v == 0) {
		t[i++] = '0';
	}
	while (v > 0 && i < 11) {
		t[i++] = (char) ('0' + (v % 10));
		v /= 10;
	}
	for (k = 0; k < i; k++) {
		dst[k] = t[i - 1 - k];
	}
	dst[i] = 0;
	return dst;
}

/* boot-time proof that the whole chain (atapi -> iso9660) really works */
void iso_boot_dump(void)
{
	struct ISOENT ent[8];
	char m[41];
	int n, i;

	if (iso_ok == 0) {
		return;
	}
	blk_cd_model(m);
	dbg_str("ISO: drive=");
	dbg_str(m);
	dbg_str("\r\n");
	n = iso_list("", ent, 8);
	if (n < 0) {
		dbg_str("ISO: root unreadable ");
		dbg_dec(n);
		dbg_str("\r\n");
		return;
	}
	dbg_str("ISO: root entries=");
	dbg_dec(n);
	dbg_str("\r\n");
	for (i = 0; i < n; i++) {
		dbg_str("ISO:   ");
		dbg_str(ent[i].name);
		dbg_str(ent[i].dir ? " <DIR> " : " ");
		dbg_dec((int) ent[i].size);
		dbg_str("\r\n");
	}
	/* read the first bytes of the first file: end to end proof */
	for (i = 0; i < n; i++) {
		unsigned char fb[65];
		int got, sz, k;
		if (ent[i].dir != 0) {
			continue;
		}
		got = iso_read(ent[i].name, fb, 64, &sz);
		if (got <= 0) {
			dbg_str("ISO: read failed ");
			dbg_dec(got);
			dbg_str("\r\n");
			break;
		}
		fb[got] = 0;
		for (k = 0; k < got; k++) {
			if (fb[k] < 0x20 || fb[k] > 0x7e) {
				fb[k] = '.';
			}
		}
		dbg_str("ISO: head of ");
		dbg_str(ent[i].name);
		dbg_str(" = ");
		dbg_str((char *) fb);
		dbg_str("\r\n");
		break;
	}
	return;
}

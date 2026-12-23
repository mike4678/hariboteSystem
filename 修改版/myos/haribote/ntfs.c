/* MyOS 2.0 : NTFS 只读驱动（最小实现：列出根目录 + 读取文件） */

#include "bootpack.h"
#include <stdio.h>

static unsigned int ntfs_lba = 0;		/* 分区起始 LBA */
static int ntfs_ok = 0;
static int ntfs_bps = 512;			/* 每扇区字节 */
static int ntfs_spc = 1;			/* 每簇扇区 */
static int ntfs_csize = 512;			/* 簇字节 */
static unsigned int ntfs_mft_lcn = 0;
static int ntfs_recsize = 1024;
static int ntfs_irsize = 1024;			/* 索引缓冲大小 */

#define NTFS_MAXRUN	64
static unsigned int n_run_vcn[NTFS_MAXRUN];
static unsigned int n_run_lcn[NTFS_MAXRUN];
static unsigned int n_run_len[NTFS_MAXRUN];
static int n_run = 0;

static unsigned char ntfs_sec[512];
static unsigned char ntfs_rec[4096];
static unsigned char ntfs_cl[8192];

static unsigned int nu16(unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

static unsigned int nu32(unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

static unsigned int nu64lo(unsigned char *p)
{
	return nu32(p);
}

static void ncopy(unsigned char *d, unsigned char *s, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		d[i] = s[i];
	}
	return;
}

static int ncmpi(char *a, char *b, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		int x = a[i], y = b[i];
		if ('A' <= x && x <= 'Z') x += 0x20;
		if ('A' <= y && y <= 'Z') y += 0x20;
		if (x != y) {
			return 1;
		}
		if (x == 0) {
			return 0;
		}
	}
	return 0;
}

/* 读一个簇到 buf */
static int ntfs_read_cluster(unsigned int lcn, unsigned char *buf)
{
	int i;
	unsigned int lba = ntfs_lba + lcn * ntfs_spc;
	for (i = 0; i < ntfs_spc; i++) {
		if (blk_readsect(lba + i, buf + i * 512) != 0) {
			return -1;
		}
	}
	if (ntfs_bps != 512) {
		return -1;			/* 只支持 512 字节扇区 */
	}
	return 0;
}

/* 从某个 LCN 的偏移处读 len 字节 */
static int ntfs_read_raw(unsigned int lcn, int off, unsigned char *buf, int len)
{
	int done = 0;
	unsigned int lba;
	int sofs;
	if (off >= ntfs_csize) {
		lcn += off / ntfs_csize;
		off = off % ntfs_csize;
	}
	while (done < len) {
		lba = ntfs_lba + lcn * ntfs_spc + off / 512;
		sofs = off % 512;
		if (blk_readsect(lba, ntfs_sec) != 0) {
			return -1;
		}
		{
			int n = 512 - sofs;
			if (n > len - done) {
				n = len - done;
			}
			ncopy(buf + done, ntfs_sec + sofs, n);
			done += n;
			off += n;
		}
		if (off >= ntfs_csize) {
			off -= ntfs_csize;
			lcn++;
		}
	}
	return 0;
}

/* 修正记录（update sequence） */
static void ntfs_fixup(unsigned char *rec, int size)
{
	int uo = nu16(rec + 4);
	int uc = nu16(rec + 6);
	int i, off;
	unsigned char *usn = rec + uo;
	if (uo <= 0 || uo + uc * 2 > size || uc < 2) {
		return;
	}
	for (i = 1; i < uc; i++) {
		off = i * 512 - 2;
		if (off + 1 >= size) {
			break;
		}
		rec[off]     = usn[i * 2];
		rec[off + 1] = usn[i * 2 + 1];
	}
	return;
}

/* 解析 runlist，填充 n_run_* */
static int ntfs_parse_runs(unsigned char *p, int maxlen)
{
	int i = 0, idx = 0;
	unsigned int vcn = 0, lcn = 0;
	while (i < maxlen && p[i] != 0 && idx < NTFS_MAXRUN) {
		int lb = p[i] & 0x0f;
		int ob = (p[i] >> 4) & 0x0f;
		unsigned int len = 0, off = 0;
		int k;
		i++;
		if (lb == 0 || ob == 0 || i + lb + ob > maxlen) {
			break;
		}
		for (k = 0; k < lb; k++) {
			len |= ((unsigned int) p[i + k]) << (8 * k);
		}
		for (k = 0; k < ob; k++) {
			off |= ((unsigned int) p[i + lb + k]) << (8 * k);
		}
		/* 符号扩展 */
		if (ob < 4 && (off & (1 << (ob * 8 - 1))) != 0) {
			off |= 0xffffffff << (ob * 8);
		}
		lcn += off;
		i += lb + ob;
		n_run_vcn[idx] = vcn;
		n_run_lcn[idx] = lcn;
		n_run_len[idx] = len;
		vcn += len;
		idx++;
	}
	n_run = idx;
	return idx;
}

/* VCN -> LCN */
static unsigned int ntfs_vcn2lcn(unsigned int vcn, int *pok)
{
	int i;
	for (i = 0; i < n_run; i++) {
		if (vcn >= n_run_vcn[i] && vcn < n_run_vcn[i] + n_run_len[i]) {
			*pok = 1;
			return n_run_lcn[i] + (vcn - n_run_vcn[i]);
		}
	}
	*pok = 0;
	return 0;
}

/* 读取 MFT 记录 n 到 ntfs_rec */
static int ntfs_read_rec(unsigned int n)
{
	unsigned int ofs = n * ntfs_recsize;
	unsigned int vcn = ofs / ntfs_csize;
	int off = ofs % ntfs_csize;
	int ok;
	unsigned int lcn = ntfs_vcn2lcn(vcn, &ok);
	if (ok == 0) {
		return -1;
	}
	if (ntfs_read_raw(lcn, off, ntfs_rec, ntfs_recsize) != 0) {
		return -1;
	}
	ntfs_fixup(ntfs_rec, ntfs_recsize);
	return 0;
}

/* 在记录里找属性，返回属性头指针，*plen 为属性长度 */
static unsigned char *ntfs_attr(unsigned char *rec, int type, int *plen)
{
	int ao = nu16(rec + 0x14);
	int i = ao;
	while (i + 8 < ntfs_recsize) {
		int t = nu32(rec + i);
		int l = nu32(rec + i + 4);
		if (l <= 0 || i + l > ntfs_recsize) {
			break;
		}
		if (t == 0xffffffff) {
			break;
		}
		if (t == type) {
			*plen = l;
			return rec + i;
		}
		i += l;
	}
	return 0;
}

int ntfs_ready(void)
{
	return ntfs_ok;
}

/* 找第 2 个分区（类型 0x07）并挂载 */
int ntfs_mount(unsigned int part_lba)
{
	unsigned char *p;
	int i;

	if (ntfs_ok != 0) {
		return 0;
	}
	if (part_lba == 0) {
		/* 读 MBR，扫描分区表 */
		if (blk_readsect(0, ntfs_sec) != 0) {
			return -1;
		}
		part_lba = 0;
		for (i = 0; i < 4; i++) {
			unsigned char *e = ntfs_sec + 0x1be + i * 16;
			if (e[4] == 0x07) {
				part_lba = nu32(e + 8);
				break;
			}
		}
		if (part_lba == 0) {
			return -1;
		}
	}
	if (blk_readsect(part_lba, ntfs_sec) != 0) {
		return -1;
	}
	if (ntfs_sec[3] != 'N' || ntfs_sec[4] != 'T' || ntfs_sec[5] != 'F' ||
			ntfs_sec[6] != 'S') {
		return -1;
	}
	ntfs_lba = part_lba;
	ntfs_bps = nu16(ntfs_sec + 0x0b);
	ntfs_spc = ntfs_sec[0x0d];
	if (ntfs_bps != 512 || ntfs_spc == 0 || ntfs_spc > 128) {
		return -2;
	}
	ntfs_csize = ntfs_bps * ntfs_spc;
	ntfs_mft_lcn = nu32(ntfs_sec + 0x30);
	{
		signed char c = (signed char) ntfs_sec[0x40];
		if (c > 0) {
			ntfs_recsize = c * ntfs_csize;
		} else {
			ntfs_recsize = 1 << (-c);
		}
		c = (signed char) ntfs_sec[0x44];
		if (c > 0) {
			ntfs_irsize = c * ntfs_csize;
		} else {
			ntfs_irsize = 1 << (-c);
		}
	}
	if (ntfs_recsize < 512 || ntfs_recsize > 4096) {
		return -3;
	}
	if (ntfs_csize > 8192) {
		return -3;
	}

	/* 记录 0 = $MFT，取得其 $DATA 的 runlist */
	if (ntfs_read_raw(ntfs_mft_lcn, 0, ntfs_rec, ntfs_recsize) != 0) {
		return -4;
	}
	ntfs_fixup(ntfs_rec, ntfs_recsize);
	if (ntfs_rec[0] != 'F' || ntfs_rec[1] != 'I' || ntfs_rec[2] != 'L' ||
			ntfs_rec[3] != 'E') {
		return -4;
	}
	{
		int alen = 0;
		unsigned char *a = ntfs_attr(ntfs_rec, 0x80, &alen);
		if (a == 0) {
			return -5;
		}
		if (a[8] == 0) {
			return -5;		/* 常驻的 $MFT 不可能 */
		}
		ntfs_parse_runs(a + nu16(a + 0x20), alen - nu16(a + 0x20));
	}
	if (n_run == 0) {
		return -6;
	}
	ntfs_ok = 1;
	return 0;
}

/* 读根目录索引，回调式收集 */
struct NENT {
	int rec;
	unsigned int size;
	int flags;
	char name[64];
};

/* 解析一个索引项链，返回收集到的数量 */
static int ntfs_scan_index(unsigned char *base, int len, struct NENT *out, int max, int *pn)
{
	int off = 0;
	while (off + 0x10 <= len) {
		unsigned char *e = base + off;
		int elen = nu16(e + 8);
		int klen = nu16(e + 0x0a);
		int flags = nu16(e + 0x0c);
		if (elen <= 0 || off + elen > len) {
			break;
		}
		if ((flags & 3) == 0) {			/* 不是最后一项 */
			unsigned char *fn = e + 0x10;
			int nl = fn[0x40];
			unsigned int ref = nu32(e) & 0xffff;
			int i;
			if (nl > 0 && nl < 63 && klen >= 0x42 + nl * 2 && *pn < max &&
					fn[0x41] != 2 && fn[0x42] != '$') {
				struct NENT *o = out + (*pn);
				o->rec = ref;
				o->size = nu32(fn + 0x30);
				o->flags = nu32(fn + 0x38);
				for (i = 0; i < nl; i++) {
					o->name[i] = fn[0x42 + i * 2];	/* 只取低字节（ANSI） */
				}
				o->name[nl] = 0;
				if (!(nl == 1 && o->name[0] == '.') &&
						!(nl == 2 && o->name[0] == '.' && o->name[1] == '.')) {
					(*pn)++;
				}
			}
		}
		off += elen;
	}
	return 0;
}

/* 读取根目录全部条目 */
static int ntfs_root(struct NENT *out, int max)
{
	int n = 0, alen = 0;
	unsigned char *a;
	int i;

	if (ntfs_read_rec(5) != 0) {
		return -1;
	}
	if (ntfs_rec[0x16] != 0 && (nu16(ntfs_rec + 0x16) & 2) == 0) {
		/* 不是目录，理论上不会发生 */
	}

	/* 1) INDEX_ROOT */
	a = ntfs_attr(ntfs_rec, 0x90, &alen);
	if (a != 0) {
		int vlen = nu32(a + 0x10);
		int voff = nu16(a + 0x14);
		unsigned char *v = a + voff;
		int eoff = nu32(v + 0x10);
		int elen = nu32(v + 0x14);
		if (elen > 0 && eoff + elen <= vlen) {
			ntfs_scan_index(v + eoff, elen, out, max, &n);
		}
	}

	/* 2) INDEX_ALLOCATION（根目录较大时） */
	a = ntfs_attr(ntfs_rec, 0xA0, &alen);
	if (a != 0 && n < max && a[8] != 0) {
		int rloff = nu16(a + 0x20);
		unsigned int real = nu32(a + 0x30);
		unsigned int nrec = real / ntfs_irsize;
		unsigned int r;
		unsigned int save_vcn[NTFS_MAXRUN], save_lcn[NTFS_MAXRUN], save_len[NTFS_MAXRUN];
		int save_n = n_run;
		for (i = 0; i < n_run && i < NTFS_MAXRUN; i++) {
			save_vcn[i] = n_run_vcn[i];
			save_lcn[i] = n_run_lcn[i];
			save_len[i] = n_run_len[i];
		}
		ntfs_parse_runs(a + rloff, alen - rloff);
		for (r = 0; r < nrec && n < max; r++) {
			unsigned int ofs = r * ntfs_irsize;
			unsigned int vcn = ofs / ntfs_csize;
			int off = ofs % ntfs_csize;
			int ok;
			unsigned int lcn = ntfs_vcn2lcn(vcn, &ok);
			if (ok == 0) {
				break;
			}
			if (ntfs_irsize > 4096) {
				break;
			}
			if (ntfs_read_raw(lcn, off, ntfs_rec, ntfs_irsize) != 0) {
				break;
			}
			ntfs_fixup(ntfs_rec, ntfs_irsize);
			{
				int eoff = nu32(ntfs_rec + 0x18);
				int elen = nu32(ntfs_rec + 0x1c);
				if (elen > 0 && eoff + elen <= ntfs_irsize) {
					ntfs_scan_index(ntfs_rec + 0x18 + eoff, elen, out, max, &n);
				}
			}
		}
		n_run = save_n;
		for (i = 0; i < save_n; i++) {
			n_run_vcn[i] = save_vcn[i];
			n_run_lcn[i] = save_lcn[i];
			n_run_len[i] = save_len[i];
		}
	}
	return n;
}

int ntfs_list(char *out, int maxlen)
{
	struct NENT ent[40];
	int n, i, len = 0, k;
	char num[12];

	if (ntfs_ok == 0) {
		if (ntfs_mount(0) != 0) {
			return -1;
		}
	}
	n = ntfs_root(ent, 40);
	if (n < 0) {
		return -1;
	}
	k = 0;
	{
		char *h = "NTFS read-only volume, root entries:\n";
		while (h[k] != 0 && len < maxlen - 1) {
			out[len++] = h[k++];
		}
	}
	for (i = 0; i < n && len < maxlen - 30; i++) {
		int j = 0;
		if ((ent[i].flags & 0x10000000) != 0) {
			continue;			/* 目录（这里只列文件） */
		}
		while (ent[i].name[j] != 0 && j < 12 && len < maxlen - 2) {
			out[len++] = ent[i].name[j];
			j++;
		}
		while (j < 13 && len < maxlen - 2) {
			out[len++] = ' ';
			j++;
		}
		{
			unsigned int v = ent[i].size;
			int m = 0;
			if (v == 0) {
				num[m++] = '0';
			}
			while (v > 0) {
				num[m++] = '0' + (v % 10);
				v /= 10;
			}
			while (m > 0 && len < maxlen - 2) {
				out[len++] = num[--m];
			}
		}
		out[len++] = '\n';
	}
	out[len] = 0;
	return n;
}

unsigned char *ntfs_readfile(char *name, int *psize)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct NENT ent[40];
	unsigned char *buf, *a;
	int n, i, alen = 0, rec = -1;

	if (ntfs_ok == 0) {
		if (ntfs_mount(0) != 0) {
			return 0;
		}
	}
	n = ntfs_root(ent, 40);
	for (i = 0; i < n; i++) {
		if ((ent[i].flags & 0x10000000) == 0 && ncmpi(ent[i].name, name, 40) == 0) {
			rec = ent[i].rec;
			break;
		}
	}
	if (rec < 0) {
		return 0;
	}
	if (ntfs_read_rec(rec) != 0) {
		return 0;
	}
	a = ntfs_attr(ntfs_rec, 0x80, &alen);
	if (a == 0) {
		return 0;
	}
	if (a[8] == 0) {				/* 常驻 */
		int vlen = nu32(a + 0x10);
		int voff = nu16(a + 0x14);
		buf = (unsigned char *) memman_alloc_4k(memman, vlen + 16);
		if (buf == 0) {
			return 0;
		}
		ncopy(buf, a + voff, vlen);
		*psize = vlen;
		return buf;
	} else {					/* 非驻留 */
		unsigned int real = nu32(a + 0x30);
		int rloff = nu16(a + 0x20);
		unsigned int done = 0, vcn = 0;
		int ok;
		if (real == 0 || real > 4 * 1024 * 1024) {
			return 0;
		}
		buf = (unsigned char *) memman_alloc_4k(memman, real + 16);
		if (buf == 0) {
			return 0;
		}
		ntfs_parse_runs(a + rloff, alen - rloff);
		while (done < real) {
			unsigned int lcn = ntfs_vcn2lcn(vcn, &ok);
			int n2;
			if (ok == 0) {
				break;
			}
			if (ntfs_read_cluster(lcn, ntfs_cl) != 0) {
				break;
			}
			n2 = ntfs_csize;
			if (done + n2 > real) {
				n2 = real - done;
			}
			ncopy(buf + done, ntfs_cl, n2);
			done += n2;
			vcn++;
		}
		*psize = done;
		return buf;
	}
}

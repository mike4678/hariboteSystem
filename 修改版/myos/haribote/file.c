/* MyOS FAT32 文件系统驱动
 *  - 通过 ATA PIO 直接读写分区，不再把磁盘镜像读进内存
 *  - 支持：挂载、根目录遍历、按簇链读取、创建/写入/删除文件
 */

#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define CLUST_END	0x0ffffff8

struct FAT32 {
	unsigned int part;
	unsigned int fat_lba;
	unsigned int data_lba;
	unsigned int fatsz;
	unsigned int root;
	unsigned int cwd;
	unsigned int maxclus;
	unsigned int freeclus;
	int spc;
	int ok;
	unsigned char *fatmap;
};

static struct FAT32 fs;
static unsigned char secbuf[512];
static unsigned char secbuf2[512];

/* 调试用：把挂载过程中的关键数值暴露给控制台显示 */
unsigned int f32_dbg[8];
unsigned int f32_dbg_ata;
unsigned int f32_dbg_lba;

static unsigned int rd16(unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

static unsigned int rd32(unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | (((unsigned int) p[3]) << 24);
}

static unsigned int f32_clba(unsigned int cl)
{
	return fs.data_lba + (cl - 2) * fs.spc;
}

static unsigned int f32_fatget(unsigned int cl)
{
	unsigned int *p = (unsigned int *) fs.fatmap;
	if (cl >= fs.fatsz * 128) {
		return CLUST_END;
	}
	return p[cl] & 0x0fffffff;
}

/* 写簇链，同时更新两份 FAT */
static int f32_fatset(unsigned int cl, unsigned int val)
{
	unsigned int *p = (unsigned int *) fs.fatmap;
	unsigned int s;
	unsigned char *b;
	if (cl >= fs.fatsz * 128) {
		return -1;
	}
	p[cl] = (p[cl] & 0xf0000000) | (val & 0x0fffffff);
	s = cl / 128;
	b = fs.fatmap + s * 512;
	if (ata_writesect(fs.fat_lba + s, b) != 0) {
		return -1;
	}
	if (ata_writesect(fs.fat_lba + fs.fatsz + s, b) != 0) {
		return -1;
	}
	return 0;
}

static char upchar(char c)
{
	if ('a' <= c && c <= 'z') {
		return c - 0x20;
	}
	return c;
}

/* "name.ext" -> 11 字节 8.3 名称 */
static void make83(char *dst, char *name)
{
	int i, j;
	for (i = 0; i < 11; i++) {
		dst[i] = ' ';
	}
	j = 0;
	for (i = 0; name[i] != 0 && name[i] != '.' && j < 8; i++) {
		dst[j++] = upchar(name[i]);
	}
	if (name[i] == '.') {
		i++;
		for (j = 8; name[i] != 0 && j < 11; i++) {
			dst[j++] = upchar(name[i]);
		}
	}
	return;
}

static void name83str(char *dst, unsigned char *src)
{
	int i, j = 0;
	for (i = 0; i < 8; i++) {
		if (src[i] == ' ') {
			break;
		}
		dst[j++] = src[i];
	}
	if (src[8] != ' ') {
		dst[j++] = '.';
		for (i = 8; i < 11; i++) {
			if (src[i] == ' ') {
				break;
			}
			dst[j++] = src[i];
		}
	}
	dst[j] = 0;
	return;
}

/* ---- LFN 长目录项（#42/#41 前置） ---- */

/* LFN 项校验和（MS 算法，对 11 字节短名） */
static unsigned char lfn_checksum(unsigned char *s83)
{
	unsigned char sum = 0;
	int i;
	for (i = 0; i < 11; i++) {
		sum = (unsigned char) (((sum & 1) << 7) + (sum >> 1) + s83[i]);
	}
	return sum;
}

/* 把一个 LFN 项的 13 个字符按序号展开到单字节缓冲（UTF-16 高字节丢弃） */
static void lfn_decode(char *buf, int max, unsigned char *e)
{
	int seq, k, i;
	unsigned char c;
	seq = e[0] & 0x3f;
	if (seq == 0) {
		return;
	}
	k = (seq - 1) * 13;
	for (i = 0; i < 5; i++) {			/* off 1-10 */
		c = e[1 + i * 2];
		if (k < max - 1) { buf[k] = (c != 0 && c != 0xff) ? c : ' '; }
		k++;
	}
	for (i = 0; i < 6; i++) {			/* off 14-25 */
		c = e[14 + i * 2];
		if (k < max - 1) { buf[k] = (c != 0 && c != 0xff) ? c : ' '; }
		k++;
	}
	for (i = 0; i < 2; i++) {			/* off 28-29 */
		c = e[28 + i * 2];
		if (k < max - 1) { buf[k] = (c != 0 && c != 0xff) ? c : ' '; }
		k++;
	}
	return;
}

/* 去掉长名尾部的填充空格与 0xff */
static void lfn_rstrip(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	while (n > 0 && (s[n - 1] == ' ' || (unsigned char) s[n - 1] == 0xff)) {
		s[--n] = 0;
	}
	return;
}

/* 大小写不敏感比较（单字节） */
static int name_ci_eq(char *a, char *b)
{
	while (*a != 0 || *b != 0) {
		if (upchar(*a) != upchar(*b)) {
			return 0;
		}
		a++;
		b++;
	}
	return 1;
}

/* 判断长名是否本身就是合法 8.3（无需 LFN 组） */
static int name_is_83(char *name)
{
	char nm[11], back[13];
	make83(nm, name);
	name83str(back, (unsigned char *) nm);
	return name_ci_eq(back, name);
}

int f32_mount(unsigned int part_lba)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned int bps, rsvd, nfats, tot, i;

	fs.ok = 0;
	fs.part = part_lba;
	if (ata_readsect(part_lba, secbuf) != 0) {
		f32_dbg[0] = 0xdead;
		return -1;
	}
	f32_dbg[1] = secbuf[510];
	f32_dbg[2] = secbuf[511];
	if (secbuf[510] != 0x55 || secbuf[511] != 0xaa) {
		return -1;
	}
	bps   = rd16(secbuf + 11);
	fs.spc = secbuf[13];
	rsvd  = rd16(secbuf + 14);
	nfats = secbuf[16];
	fs.fatsz = rd32(secbuf + 36);
	tot   = rd32(secbuf + 32);
	fs.root = rd32(secbuf + 44);
	f32_dbg[3] = bps;
	f32_dbg[4] = fs.fatsz;
	f32_dbg[5] = fs.root;
	f32_dbg[6] = tot;
	f32_dbg[7] = fs.spc;
	if (bps != 512 || fs.fatsz == 0 || fs.spc < 1 || fs.root < 2) {
		return -1;
	}
	fs.fat_lba  = part_lba + rsvd;
	fs.data_lba = part_lba + rsvd + nfats * fs.fatsz;
	fs.maxclus  = (tot - rsvd - nfats * fs.fatsz) / fs.spc + 1;

	fs.fatmap = (unsigned char *) memman_alloc_4k(memman, fs.fatsz * 512);
	if (fs.fatmap == 0) {
		return -1;
	}
	for (i = 0; i < fs.fatsz; i++) {
		if (ata_readsect(fs.fat_lba + i, fs.fatmap + i * 512) != 0) {
			return -1;
		}
	}

	fs.freeclus = 0;
	for (i = 2; i < fs.maxclus + 2; i++) {
		if (f32_fatget(i) == 0) {
			fs.freeclus++;
		}
	}
	fs.cwd = fs.root;
	fs.ok = 1;
	return 0;
}

int f32_ready(void)
{
	return fs.ok;
}

int f32_list(struct FAT32ENT *list, int max)
{
	return f32_list_at(fs.root, list, max);
}

/* 列某个目录（dircl 起始簇）里的项 */
int f32_list_at(unsigned int dircl, struct FAT32ENT *list, int max)
{
	unsigned int cl = dircl;
	char lfn[64];
	int cnt = 0, s, off;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
	lfn[0] = 0;
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return (cnt > max) ? max : cnt;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00) {
					return (cnt > max) ? max : cnt;
				}
				if (e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f) {
					lfn_decode(lfn, 64, e);		/* LFN 长名项 */
					continue;
				}
				if ((e[11] & 0x08) != 0) {
					continue;
				}
				if (e[0] == '.' && (e[1] == ' ' || (e[1] == '.' && e[2] == ' '))) {
					lfn[0] = 0;
					continue;		/* skip "." and ".." entries */
				}
				if (cnt < max) {
					if (lfn[0] != 0) {
						lfn_rstrip(lfn);
						strncpy(list[cnt].name, lfn, 63);
						list[cnt].name[63] = 0;
					} else {
						name83str(list[cnt].name, e);
					}
					list[cnt].attr = e[11];
					list[cnt].cluster = (rd16(e + 20) << 16) | rd16(e + 26);
					list[cnt].size = rd32(e + 28);
					list[cnt].ctime = rd16(e + 14);
					list[cnt].cdate = rd16(e + 16);
					list[cnt].adate = rd16(e + 18);
					list[cnt].mtime = rd16(e + 22);
					list[cnt].mdate = rd16(e + 24);
				}
				lfn[0] = 0;
				cnt++;
			}
		}
		cl = f32_fatget(cl);
	}
	return (cnt > max) ? max : cnt;
}

/* 名字 -> 11 字节 8.3（支持 "." 与 ".."） */
static void make83x(char *dst, char *name)
{
	int i;
	if (name[0] == '.' && name[1] == 0) {
		for (i = 0; i < 11; i++) dst[i] = ' ';
		dst[0] = '.';
		return;
	}
	if (name[0] == '.' && name[1] == '.' && name[2] == 0) {
		for (i = 0; i < 11; i++) dst[i] = ' ';
		dst[0] = '.';
		dst[1] = '.';
		return;
	}
	make83(dst, name);
	return;
}

/* 在指定目录里按名字查找（out 可以为 0；返回 1 = 找到）。
 * 同时匹配长名（LFN 拼回）与 8.3 短名，大小写不敏感。 */
int f32_find_at(unsigned int dircl, char *name, struct FAT32ENT *out)
{
	unsigned int cl = dircl;
	char lfn[64], dn[64], target83[11];
	int s, off, i, hit;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
	make83x(target83, name);
	lfn[0] = 0;
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return 0;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00) {
					return 0;
				}
				if (e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f) {
					lfn_decode(lfn, 64, e);
					continue;
				}
				if ((e[11] & 0x08) != 0) {
					continue;
				}
				if (lfn[0] != 0) {
					lfn_rstrip(lfn);
					strncpy(dn, lfn, 63);
					dn[63] = 0;
				} else {
					name83str(dn, e);
				}
				lfn[0] = 0;
				hit = name_ci_eq(dn, name);
				if (hit == 0) {			/* 再比 8.3 短名 */
					hit = 1;
					for (i = 0; i < 11; i++) {
						if (upchar(e[i]) != upchar(target83[i])) {
							hit = 0;
							break;
						}
					}
				}
				if (hit != 0) {
					if (out != 0) {
						strncpy(out->name, dn, 63);
						out->name[63] = 0;
						out->attr = e[11];
						out->cluster = (rd16(e + 20) << 16) | rd16(e + 26);
						out->size = rd32(e + 28);
						out->ctime = rd16(e + 14);
						out->cdate = rd16(e + 16);
						out->adate = rd16(e + 18);
						out->mtime = rd16(e + 22);
						out->mdate = rd16(e + 24);
					}
					return 1;
				}
			}
		}
		cl = f32_fatget(cl);
	}
	return 0;
}

/* 修改目录项属性位：attr_mask 置位的位按 attr_val 覆盖，其余保留。返回 1=成功。 */
int f32_set_attr_at(unsigned int dircl, char *name, int attr_mask, int attr_val)
{
	unsigned int cl = dircl;
	char lfn[64], dn[64], target83[11];
	int s, off, i, hit;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
	make83x(target83, name);
	lfn[0] = 0;
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return 0;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00) {
					return 0;
				}
				if (e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f) {
					lfn_decode(lfn, 64, e);
					continue;
				}
				if ((e[11] & 0x08) != 0) {
					continue;
				}
				if (lfn[0] != 0) {
					lfn_rstrip(lfn);
					strncpy(dn, lfn, 63);
					dn[63] = 0;
				} else {
					name83str(dn, e);
				}
				lfn[0] = 0;
				hit = name_ci_eq(dn, name);
				if (hit == 0) {
					hit = 1;
					for (i = 0; i < 11; i++) {
						if (upchar(e[i]) != upchar(target83[i])) {
							hit = 0;
							break;
						}
					}
				}
				if (hit != 0) {
					unsigned char na = (unsigned char)((e[11] & ~attr_mask) | (attr_val & attr_mask));
					e[11] = na;
					if (ata_writesect(f32_clba(cl) + s, secbuf) != 0) {
						return 0;
					}
					return 1;
				}
			}
		}
		cl = f32_fatget(cl);
	}
	return 0;
}

/* 统计目录里的有效项（不含 "." / ".."），用于判断目录是否为空 */
int f32_count_at(unsigned int dircl)
{
	unsigned int cl = dircl;
	int cnt = 0, s, off;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return cnt;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00) {
					return cnt;
				}
				if (e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f || (e[11] & 0x08) != 0) {
					continue;
				}
				if (e[0] == '.' && (e[1] == ' ' || (e[1] == '.' && e[2] == ' '))) {
					continue;
				}
				cnt++;
			}
		}
		cl = f32_fatget(cl);
	}
	return cnt;
}

unsigned int f32_cwd(void)
{
	return fs.cwd;
}

unsigned int f32_root(void)
{
	return fs.root;
}

int f32_chdir(unsigned int cl)
{
	struct FAT32ENT e;
	if (fs.ok == 0) {
		return -1;
	}
	if (cl == 0) {
		fs.cwd = fs.root;
		return 0;
	}
	/* 允许传 cluster：至少第一扇区要能读出来 */
	if (ata_readsect(f32_clba(cl), secbuf) != 0) {
		return -1;
	}
	fs.cwd = cl;
	return 0;
}

/* ---- 多级目录路径解析（#40） ---- */

static int f32_sep(char c)
{
	return c == '/' || c == '\\' || c == ':';
}

/* 解析目录路径到末级簇；create=1 时缺失的中间目录自动补建。
 * 支持根（空路径）、盘符前缀（C:）、/ 与 \ 分隔。
 * 找不到、或某段是文件而非目录时返回 0。 */
unsigned int f32_resolve(char *path, int create)
{
	unsigned int cur = fs.root;
	struct FAT32ENT e;
	char seg[13];
	int i, j;

	if (fs.ok == 0) {
		return 0;
	}
	if (path == 0 || path[0] == 0) {
		return cur;
	}
	i = 0;
	if (path[1] == ':') {			/* 跳过盘符 C: */
		i = 2;
	}
	while (path[i] != 0) {
		j = 0;
		while (path[i] != 0 && !f32_sep(path[i])) {
			if (j < 12) {
				seg[j++] = path[i];
			}
			i++;
		}
		while (f32_sep(path[i])) {
			i++;
		}
		seg[j] = 0;
		if (seg[0] == 0 || strcmp(seg, ".") == 0) {
			continue;
		}
		if (strcmp(seg, "..") == 0) {
			continue;		/* 根内不向上回退；父目录解析由调用方控制 */
		}
		if (f32_find_at(cur, seg, &e) != 0) {
			if ((e.attr & 0x10) == 0) {
				return 0;	/* 该名字被普通文件占用 */
			}
			cur = e.cluster;
		} else {
			if (create == 0) {
				return 0;
			}
			if (f32_mkdir_at(cur, seg) != 0) {
				return 0;
			}
			if (f32_find_at(cur, seg, &e) == 0) {
				return 0;
			}
			cur = e.cluster;
		}
	}
	return cur;
}

/* 按路径创建多级目录（中间目录一并补建）；0 成功，-1 失败 */
int f32_mkdir_path(char *path)
{
	unsigned int cl = f32_resolve(path, 1);
	return cl >= 2 ? 0 : -1;
}

/* 按完整路径创建文件：最后一段为文件名，父目录按路径解析（不自动建父目录）。
 * 0 成功；负返回沿用 f32_create_at 错误码。 */
int f32_create_path(char *path, char *data, unsigned int size)
{
	char buf[128], parent[128], fname[13];
	char *p, *slash;
	unsigned int pcl;

	if (path == 0 || path[0] == 0) {
		return -1;
	}
	strncpy(buf, path, 127);
	buf[127] = 0;
	if (buf[1] == ':') {
		strncpy(buf, buf + 2, 125);
		buf[125] = 0;
	}
	slash = 0;
	for (p = buf; *p != 0; p++) {
		if (f32_sep(*p)) {
			slash = p;
		}
	}
	if (slash != 0) {
		*slash = 0;
		strncpy(parent, buf, 127);
		strncpy(fname, slash + 1, 12);
	} else {
		parent[0] = 0;
		strncpy(fname, buf, 12);
	}
	fname[12] = 0;
	pcl = f32_resolve(parent, 0);
	if (pcl < 2) {
		return -1;
	}
	return f32_create_at(pcl, fname, data, size);
}


struct FAT32ENT *f32_find(char *name)
{
	static struct FAT32ENT ent;
	unsigned int cl = fs.root;
	char target[11];
	int s, off, i, hit;

	make83(target, name);
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return 0;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00) {
					return 0;
				}
				if (e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f) {
					continue;
				}
				if ((e[11] & 0x08) != 0) {
					continue;
				}
				hit = 1;
				for (i = 0; i < 11; i++) {
					if (e[i] != target[i]) {
						hit = 0;
						break;
					}
				}
				if (hit != 0) {
					name83str(ent.name, e);
					ent.attr = e[11];
					ent.cluster = (rd16(e + 20) << 16) | rd16(e + 26);
					ent.size = rd32(e + 28);
					ent.ctime = rd16(e + 14);
					ent.cdate = rd16(e + 16);
					ent.adate = rd16(e + 18);
					ent.mtime = rd16(e + 22);
					ent.mdate = rd16(e + 24);
					return &ent;
				}
			}
		}
		cl = f32_fatget(cl);
	}
	return 0;
}

/* 去掉 .exe 后缀（不区分大小写），就地写回 dst */
static void strip_exe(char *dst, char *src, int max)
{
	int i = 0, n = 0;
	while (src[i] != 0 && n < max - 1) {
		dst[n++] = src[i];
		i++;
	}
	dst[n] = 0;
	if (n >= 4 && dst[n - 4] == '.' &&
		upchar(dst[n - 3]) == 'E' && upchar(dst[n - 2]) == 'X' && upchar(dst[n - 1]) == 'E') {
		dst[n - 4] = 0;
	}
}

static int exe_match(char *ent_name, char *base)
{
	char a[16], b[16];
	strip_exe(a, ent_name, 16);
	strip_exe(b, base, 16);
	return name_ci_eq(a, b);
}

static int f32_search_rec(unsigned int cl, char *base, struct FAT32ENT *out, int depth)
{
	struct FAT32ENT list[48];
	int n, i;

	if (depth > 3 || cl < 2 || cl >= CLUST_END) {
		return 0;
	}
	n = f32_list_at(cl, list, 48);
	for (i = 0; i < n; i++) {
		if ((list[i].attr & 0x10) != 0) {
			if (f32_search_rec(list[i].cluster, base, out, depth + 1) != 0) {
				return 1;
			}
		} else if (exe_match(list[i].name, base) != 0) {
			*out = list[i];
			return 1;
		}
	}
	return 0;
}

/* 在全局变量 systempath 指定的目录及其子目录下查找程序（控制台 PATH 搜索）。
 * systempath 支持分号分隔的多个目录（如 "SYSTEM;UTIL"），逐段搜索。 */
/* 规整 PATH 单段：去掉首尾分隔符/空白，折叠连续分隔符，丢弃空段/纯点段 */
static void path_trim(char *dst, char *src, int max)
{
	int i = 0, j = 0;
	if (dst == 0 || max <= 0) { return; }
	while (src[i] != 0 && (src[i] == '/' || src[i] == '\\' || src[i] == ' ')) { i++; }
	while (src[i] != 0 && j < max - 1) {
		if (src[i] == '/' || src[i] == '\\') {
			if (j > 0 && dst[j - 1] != '/') { dst[j++] = '/'; }
			i++; continue;
		}
		dst[j++] = src[i++];
	}
	while (j > 0 && (dst[j - 1] == '/' || dst[j - 1] == '.')) { j--; }
	dst[j] = 0;
	return;
}

struct FAT32ENT *f32_search_path(char *base, struct FAT32ENT *out)
{
	char *sp, *seg, save;
	unsigned int cl;

	if (out == 0) {
		return 0;
	}
	sp = reg_get("systempath");
	if (sp == 0 || sp[0] == 0) {
		sp = "SYSTEM";
	}
	seg = sp;
	while (seg != 0 && *seg != 0) {
		char *semi = seg;
		while (*semi != 0 && *semi != ';') {
			semi++;
		}
		save = *semi;
		*semi = 0;
		char segbuf[64];
		path_trim(segbuf, seg, sizeof(segbuf));
		cl = (segbuf[0] != 0) ? f32_resolve(segbuf, 0) : 0;
		if (cl >= 2) {
			if (f32_search_rec(cl, base, out, 0) != 0) {
				*semi = save;
				return out;
			}
		}
		*semi = save;
		seg = (save == 0) ? 0 : semi + 1;
	}
	return 0;
}

unsigned char *f32_read(struct FAT32ENT *e, int *psize)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned int cl, size, done, chunk;
	int alloc, n, size2;
	unsigned char *buf, *buf2;

	if (e == 0) {
		return 0;
	}
	size = e->size;
	alloc = (int) ((size + 4095) & 0xfffff000);
	if (alloc == 0) {
		alloc = 4096;
	}
	buf = (unsigned char *) memman_alloc_4k(memman, alloc);
	if (buf == 0) {
		return 0;
	}
	*psize = size;
	done = 0;
	cl = e->cluster;
	while (cl >= 2 && cl < CLUST_END && done < size) {
		for (n = 0; n < fs.spc && done < size; n++) {
			if (ata_readsect(f32_clba(cl) + n, secbuf2) != 0) {
				return buf;
			}
			chunk = size - done;
			if (chunk > 512) {
				chunk = 512;
			}
			memcpy(buf + done, secbuf2, chunk);
			done += chunk;
		}
		cl = f32_fatget(cl);
	}

	/* 与教材 file_loadfile2 一致：支持 OSASK 压缩文件 (OSASKCMP)，例如 nihongo.fnt */
	if (size >= 17) {
		size2 = tek_getsize(buf);
		if (size2 > 0) {
			buf2 = (unsigned char *) memman_alloc_4k(memman, size2);
			if (buf2 != 0) {
				tek_decomp(buf, (char *) buf2, size2);
				memman_free_4k(memman, (int) buf, alloc);
				buf = buf2;
				*psize = size2;
			}
		}
	}
	return buf;
}

int f32_ok(void)
{
	return (fs.maxclus > 0) ? 1 : 0;
}

unsigned char *f32_readname(char *name, int *psize)
{
	return f32_read(f32_find(name), psize);
}

/* 从指定目录读一个文件 */
unsigned char *f32_read_at(unsigned int dircl, char *name, int *psize)
{
	struct FAT32ENT ent;
	if (f32_find_at(dircl, name, &ent) == 0) {
		return 0;
	}
	return f32_read(&ent, psize);
}

static unsigned int alloc_chain(int need)
{
	unsigned int first = 0, prev = 0, cl;
	int got = 0;

	for (cl = 2; cl < fs.maxclus + 2 && got < need; cl++) {
		if (f32_fatget(cl) != 0) {
			continue;
		}
		if (first == 0) {
			first = cl;
		}
		if (prev != 0) {
			f32_fatset(prev, cl);
		}
		prev = cl;
		got++;
	}
	if (first == 0) {
		return 0;
	}
	f32_fatset(prev, 0x0fffffff);
	return first;
}

static void zero_chain(unsigned int cl)
{
	int i;

	while (cl >= 2 && cl < CLUST_END) {
		for (i = 0; i < 512; i++) {
			secbuf2[i] = 0;
		}
		for (i = 0; i < fs.spc; i++) {
			ata_writesect(f32_clba(cl) + i, secbuf2);
		}
		cl = f32_fatget(cl);
	}
	return;
}

static int free_chain(unsigned int cl)
{
	unsigned int next;
	int n = 0;

	while (cl >= 2 && cl < CLUST_END) {
		next = f32_fatget(cl);
		if (f32_fatset(cl, 0) != 0) {
			return -1;
		}
		cl = next;
		n++;
	}
	return n;
}

static int find_slot_at(unsigned int dircl, unsigned int *pcl, int *psec, int *poff)
{
	unsigned int cl = dircl, last = 0, newcl;
	int s, off;

	if (dircl < 2) {
		return -1;
	}
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return -1;
			}
			for (off = 0; off < 512; off += 32) {
				if (secbuf[off] == 0x00 || secbuf[off] == 0xe5) {
					*pcl = cl;
					*psec = s;
					*poff = off;
					return 0;
				}
			}
		}
		last = cl;
		cl = f32_fatget(cl);
	}
	newcl = alloc_chain(1);
	if (newcl == 0) {
		return -1;
	}
	f32_fatset(last, newcl);
	zero_chain(newcl);
	*pcl = newcl;
	*psec = 0;
	*poff = 0;
	return 0;
}

/* ---- LFN 落盘辅助 ---- */

struct SLOT {
	unsigned int cl;
	int sec, off;
};

/* LFN 字符槽在 32B 目录项内的字节偏移（13 个 UTF-16 字符） */
static const int LFN_OFF[13] = {
	1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30
};

/* 长名需要的 LFN 项数（单字节长度按 UTF-16 等价折算） */
static int lfn_count(char *name)
{
	int n = 0;
	while (name[n] != 0) {
		n++;
	}
	return (n + 12) / 13;
}

/* 填充一个 LFN 项；seq 从 1 开始，nseg 为总段数，cksum 基于短名 11 字节 */
static void lfn_encode(unsigned char *e, int seq, int nseg, char *name, unsigned char cksum)
{
	int k, i;
	memset(e, 0, 32);
	e[0] = (unsigned char) (seq | (seq == nseg ? 0x40 : 0));
	e[11] = 0x0f;
	e[13] = cksum;
	k = (seq - 1) * 13;
	for (i = 0; i < 13; i++) {
		unsigned char c = (name[k] != 0) ? (unsigned char) name[k] : 0xff;
		e[LFN_OFF[i]] = c;
		e[LFN_OFF[i] + 1] = (c == 0xff) ? 0xff : 0;
		k++;
	}
	return;
}

/* 在目录里找 need 个连续可用目录项（0x00/0xe5），不足则扩簇 */
static int find_slots_at(unsigned int dircl, int need, struct SLOT *slots)
{
	unsigned int cl = dircl, last = 0, newcl;
	int s, off, n = 0;

	if (dircl < 2) {
		return -1;
	}
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc && n < need; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return -1;
			}
			for (off = 0; off < 512 && n < need; off += 32) {
				if (secbuf[off] == 0x00 || secbuf[off] == 0xe5) {
					slots[n].cl = cl;
					slots[n].sec = s;
					slots[n].off = off;
					n++;
				}
			}
		}
		last = cl;
		cl = f32_fatget(cl);
	}
	if (n < need) {
		newcl = alloc_chain(need - n);
		if (newcl == 0) {
			return -1;
		}
		f32_fatset(last, newcl);
		zero_chain(newcl);
		for (s = 0; s < fs.spc && n < need; s++) {
			for (off = 0; off < 512 && n < need; off += 32) {
				slots[n].cl = newcl;
				slots[n].sec = s;
				slots[n].off = off;
				n++;
			}
		}
	}
	return n == need ? 0 : -1;
}

/* 扫描目录里是否已存在该 8.3 短名（仅比短名项，不看 LFN） */
static int shortname_taken(unsigned int dircl, unsigned char *nm83)
{
	unsigned int cl = dircl;
	int s, off, i, hit;

	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return 0;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *e = secbuf + off;
				if (e[0] == 0x00 || e[0] == 0xe5) {
					continue;
				}
				if ((e[11] & 0x0f) == 0x0f || (e[11] & 0x08) != 0) {
					continue;
				}
				hit = 1;
				for (i = 0; i < 11; i++) {
					if (upchar(e[i]) != upchar(nm83[i])) {
						hit = 0;
						break;
					}
				}
				if (hit != 0) {
					return 1;
				}
			}
		}
		cl = f32_fatget(cl);
	}
	return 0;
}

/* 由长名生成 8.3 短名，冲突时递增 ~N；out11 为 11 字节短名 */
static void make83_unique(unsigned int dircl, char *name, char *out11)
{
	char base[11], ext[4], mname[9];
	int i, j, n, til;
	char *dot = 0;

	for (i = 0; name[i] != 0; i++) {
		if (name[i] == '.') {
			dot = name + i;
		}
	}
	/* 拆主名 / 扩展名 */
	if (dot != 0) {
		n = (int) (dot - name);
		for (i = 0; i < n && i < 8; i++) {
			mname[i] = upchar(name[i]);
		}
		mname[i] = 0;
		for (j = 0; dot[j + 1] != 0 && j < 3; j++) {
			ext[j] = upchar(dot[j + 1]);
		}
		ext[j] = 0;
	} else {
		for (i = 0; name[i] != 0 && i < 8; i++) {
			mname[i] = upchar(name[i]);
		}
		mname[i] = 0;
		ext[0] = 0;
	}
	for (til = 1; til <= 9; til++) {
		for (i = 0; i < 11; i++) {
			base[i] = ' ';
		}
		if (til == 1 && strlen(mname) <= 8 && ext[0] == 0) {
			strncpy(base, mname, 8);
		} else if (til == 1 && strlen(mname) <= 6 && ext[0] != 0) {
			strncpy(base, mname, 6);
			base[8] = ext[0];
			if (ext[1] != 0) base[9] = ext[1];
			if (ext[2] != 0) base[10] = ext[2];
		} else {
			/* 前 5 字符 + ~N */
			for (i = 0; i < 5 && mname[i] != 0; i++) {
				base[i] = mname[i];
			}
			base[5] = '~';
			base[6] = (char) ('0' + til);
			base[7] = ' ';
			base[8] = ext[0];
			if (ext[1] != 0) base[9] = ext[1];
			if (ext[2] != 0) base[10] = ext[2];
		}
		if (!shortname_taken(dircl, (unsigned char *) base)) {
			strncpy(out11, base, 11);
			return;
		}
	}
	strncpy(out11, base, 11);
	return;
}

/* 在 dircl 目录里创建一个文件（data 可以为 0） */
int f32_create_at(unsigned int dircl, char *name, char *data, unsigned int size)
{
	unsigned int slot_cl, first = 0, cl, done, chunk;
	int slot_sec, slot_off, need, i, n;
	char nm[11];
	static struct SLOT slots[16];
	int use_lfn = !name_is_83(name);
	int nseg = use_lfn ? lfn_count(name) : 0;

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	if (f32_find_at(dircl, name, 0) != 0) {
		return -3;
	}
	if (use_lfn != 0) {
		make83_unique(dircl, name, nm);
		if (find_slots_at(dircl, nseg + 1, slots) != 0) {
			return -1;
		}
	} else {
		make83x(nm, name);
		if (find_slot_at(dircl, &slots[0].cl, &slots[0].sec, &slots[0].off) != 0) {
			return -1;
		}
	}
	need = (int) ((size + 511) / 512);
	if (need > 0) {
		first = alloc_chain(need);
		if (first == 0) {
			return -1;
		}
		cl = first;
		done = 0;
		while (cl >= 2 && cl < CLUST_END && done < size) {
			for (n = 0; n < fs.spc && done < size; n++) {
				for (i = 0; i < 512; i++) {
					secbuf2[i] = 0;
				}
				chunk = size - done;
				if (chunk > 512) {
					chunk = 512;
				}
				memcpy(secbuf2, data + done, chunk);
				if (ata_writesect(f32_clba(cl) + n, secbuf2) != 0) {
					return -1;
				}
				done += chunk;
			}
			cl = f32_fatget(cl);
		}
	}

	if (use_lfn != 0) {
		unsigned char cksum = lfn_checksum((unsigned char *) nm);
		for (i = 0; i < nseg; i++) {
			slot_cl = slots[i].cl;
			slot_sec = slots[i].sec;
			slot_off = slots[i].off;
			if (ata_readsect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
			lfn_encode(secbuf + slot_off, i + 1, nseg, name, cksum);
			if (ata_writesect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
		}
	}

	{
		struct SLOT *s = use_lfn ? &slots[nseg] : &slots[0];
		if (ata_readsect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
		{
			unsigned char *e = secbuf + s->off;
			for (i = 0; i < 32; i++) {
				e[i] = 0;
			}
			for (i = 0; i < 11; i++) {
				e[i] = nm[i];
			}
			e[11] = 0x20;
			e[20] = (first >> 16) & 0xff;
			e[21] = (first >> 24) & 0xff;
			e[26] = first & 0xff;
			e[27] = (first >> 8) & 0xff;
			e[28] = size & 0xff;
			e[29] = (size >> 8) & 0xff;
			e[30] = (size >> 16) & 0xff;
			e[31] = (size >> 24) & 0xff;
		}
		if (ata_writesect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
	}
	fs.freeclus -= need;
	return 0;
}

int f32_create(char *name, char *data, unsigned int size)
{
	return f32_create_at(fs.root, name, data, size);
}

/* 新建目录：分配一个簇，写入 "." 和 ".."，再在父目录加一项 */
int f32_mkdir_at(unsigned int dircl, char *name)
{
	unsigned int newcl, slot_cl;
	int slot_sec, slot_off, i;
	char nm[11];
	static struct SLOT slots[16];
	int use_lfn = !name_is_83(name);
	int nseg = use_lfn ? lfn_count(name) : 0;

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	if (f32_find_at(dircl, name, 0) != 0) {
		return -3;
	}
	newcl = alloc_chain(1);
	if (newcl == 0) {
		return -1;
	}
	zero_chain(newcl);
	/* 目录内容：".", ".." */
	if (ata_readsect(f32_clba(newcl), secbuf2) != 0) {
		return -1;
	}
	for (i = 0; i < 64; i++) {
		secbuf2[i] = 0;
	}
	/* "." */
	for (i = 0; i < 11; i++) {
		secbuf2[i] = ' ';
	}
	secbuf2[0] = '.';
	secbuf2[11] = 0x10;
	secbuf2[20] = (newcl >> 16) & 0xff;
	secbuf2[21] = (newcl >> 24) & 0xff;
	secbuf2[26] = newcl & 0xff;
	secbuf2[27] = (newcl >> 8) & 0xff;
	/* ".." */
	for (i = 0; i < 11; i++) {
		secbuf2[32 + i] = ' ';
	}
	secbuf2[32] = '.';
	secbuf2[33] = '.';
	secbuf2[32 + 11] = 0x10;
	secbuf2[32 + 20] = (dircl >> 16) & 0xff;
	secbuf2[32 + 21] = (dircl >> 24) & 0xff;
	secbuf2[32 + 26] = dircl & 0xff;
	secbuf2[32 + 27] = (dircl >> 8) & 0xff;
	if (ata_writesect(f32_clba(newcl), secbuf2) != 0) {
		return -1;
	}

	/* 父目录里的项 */
	if (use_lfn != 0) {
		unsigned char cksum;
		make83_unique(dircl, name, nm);
		if (find_slots_at(dircl, nseg + 1, slots) != 0) {
			return -1;
		}
		cksum = lfn_checksum((unsigned char *) nm);
		for (i = 0; i < nseg; i++) {
			slot_cl = slots[i].cl;
			slot_sec = slots[i].sec;
			slot_off = slots[i].off;
			if (ata_readsect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
			lfn_encode(secbuf + slot_off, i + 1, nseg, name, cksum);
			if (ata_writesect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
		}
	} else {
		make83x(nm, name);
		if (find_slot_at(dircl, &slots[0].cl, &slots[0].sec, &slots[0].off) != 0) {
			return -1;
		}
	}

	{
		struct SLOT *s = use_lfn ? &slots[nseg] : &slots[0];
		if (ata_readsect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
		{
			unsigned char *e = secbuf + s->off;
			for (i = 0; i < 32; i++) {
				e[i] = 0;
			}
			for (i = 0; i < 11; i++) {
				e[i] = nm[i];
			}
			e[11] = 0x10;
			e[20] = (newcl >> 16) & 0xff;
			e[21] = (newcl >> 24) & 0xff;
			e[26] = newcl & 0xff;
			e[27] = (newcl >> 8) & 0xff;
		}
		if (ata_writesect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
	}
	fs.freeclus -= 1;
	return 0;
}

/* 删除 dircl 里的文件或空目录：0 成功，-2 不存在，-4 目录非空 */
int f32_delete_at(unsigned int dircl, char *name)
{
	struct FAT32ENT ent;
	unsigned int cl = dircl, target;
	static struct SLOT lfn_slots[16];
	static char lfn[64], dn[64];
	char target83[11];
	int s, off, i, hit, isdir, lfn_n, k;

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	if (f32_find_at(dircl, name, &ent) == 0) {
		return -2;
	}
	target = ent.cluster;
	isdir = (ent.attr & 0x10) != 0;
	if (isdir != 0 && f32_count_at(target) > 0) {
		return -4;
	}
	make83x(target83, name);
	lfn_n = 0;
	lfn[0] = 0;
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return -1;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *p = secbuf + off;
				if (p[0] == 0x00) {
					return -2;
				}
				if (p[0] == 0xe5) {
					continue;
				}
				if ((p[11] & 0x0f) == 0x0f) {
					if (lfn_n < 16) {
						lfn_slots[lfn_n].cl = cl;
						lfn_slots[lfn_n].sec = s;
						lfn_slots[lfn_n].off = off;
						lfn_n++;
					}
					lfn_decode(lfn, 64, p);
					continue;
				}
				if ((p[11] & 0x08) != 0) {
					continue;
				}
				if (lfn[0] != 0) {
					lfn_rstrip(lfn);
					strncpy(dn, lfn, 63);
					dn[63] = 0;
				} else {
					name83str(dn, p);
				}
				lfn[0] = 0;
				hit = name_ci_eq(dn, name);
				if (hit == 0) {
					hit = 1;
					for (i = 0; i < 11; i++) {
						if (upchar(p[i]) != upchar(target83[i])) {
							hit = 0;
							break;
						}
					}
				}
				if (hit != 0) {
					/* 连带清除前置 LFN 组 */
					for (k = 0; k < lfn_n; k++) {
						if (ata_readsect(f32_clba(lfn_slots[k].cl) + lfn_slots[k].sec, secbuf) != 0) {
							return -1;
						}
						secbuf[lfn_slots[k].off] = 0xe5;
						if (ata_writesect(f32_clba(lfn_slots[k].cl) + lfn_slots[k].sec, secbuf) != 0) {
							return -1;
						}
					}
					if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
						return -1;
					}
					secbuf[off] = 0xe5;
					ata_writesect(f32_clba(cl) + s, secbuf);
					if (target >= 2) {
						i = free_chain(target);
						if (i > 0) {
							fs.freeclus += i;
						}
					}
					return 0;
				}
				lfn_n = 0;
			}
		}
		cl = f32_fatget(cl);
	}
	return -2;
}

/* 摘除目录项（LFN + 短名标 0xe5），保留数据簇链；0 成功，-2 不存在 */
static int f32_unlink_at(unsigned int dircl, char *name)
{
	unsigned int cl = dircl;
	static struct SLOT lfn_slots[16];
	static char lfn[64], dn[64];
	char target83[11];
	int s, off, i, hit, lfn_n, k;

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	make83x(target83, name);
	lfn_n = 0;
	lfn[0] = 0;
	while (cl >= 2 && cl < CLUST_END) {
		for (s = 0; s < fs.spc; s++) {
			if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
				return -1;
			}
			for (off = 0; off < 512; off += 32) {
				unsigned char *p = secbuf + off;
				if (p[0] == 0x00) {
					return -2;
				}
				if (p[0] == 0xe5) {
					continue;
				}
				if ((p[11] & 0x0f) == 0x0f) {
					if (lfn_n < 16) {
						lfn_slots[lfn_n].cl = cl;
						lfn_slots[lfn_n].sec = s;
						lfn_slots[lfn_n].off = off;
						lfn_n++;
					}
					lfn_decode(lfn, 64, p);
					continue;
				}
				if ((p[11] & 0x08) != 0) {
					continue;
				}
				if (lfn[0] != 0) {
					lfn_rstrip(lfn);
					strncpy(dn, lfn, 63);
					dn[63] = 0;
				} else {
					name83str(dn, p);
				}
				lfn[0] = 0;
				hit = name_ci_eq(dn, name);
				if (hit == 0) {
					hit = 1;
					for (i = 0; i < 11; i++) {
						if (upchar(p[i]) != upchar(target83[i])) {
							hit = 0;
							break;
						}
					}
				}
				if (hit != 0) {
					for (k = 0; k < lfn_n; k++) {
						if (ata_readsect(f32_clba(lfn_slots[k].cl) + lfn_slots[k].sec, secbuf) != 0) {
							return -1;
						}
						secbuf[lfn_slots[k].off] = 0xe5;
						if (ata_writesect(f32_clba(lfn_slots[k].cl) + lfn_slots[k].sec, secbuf) != 0) {
							return -1;
						}
					}
					if (ata_readsect(f32_clba(cl) + s, secbuf) != 0) {
						return -1;
					}
					secbuf[off] = 0xe5;
					ata_writesect(f32_clba(cl) + s, secbuf);
					return 0;
				}
				lfn_n = 0;
			}
		}
		cl = f32_fatget(cl);
	}
	return -2;
}

/* 在 dircl 写入一个目录项，复用已有簇链（rename 用，不分配/搬运数据）。0 成功 */
static int f32_mkentry(unsigned int dircl, char *name, unsigned int cluster,
	unsigned int size, unsigned char attr,
	unsigned int ctime, unsigned int cdate, unsigned int adate,
	unsigned int mtime, unsigned int mdate)
{
	int use_lfn = !name_is_83(name);
	int nseg = use_lfn ? lfn_count(name) : 0;
	char nm[11];
	static struct SLOT slots[16];
	int i, slot_cl, slot_sec, slot_off;

	if (dircl < 2) {
		return -1;
	}
	if (use_lfn != 0) {
		unsigned char cksum;
		make83_unique(dircl, name, nm);
		if (find_slots_at(dircl, nseg + 1, slots) != 0) {
			return -1;
		}
		cksum = lfn_checksum((unsigned char *) nm);
		for (i = 0; i < nseg; i++) {
			slot_cl = slots[i].cl;
			slot_sec = slots[i].sec;
			slot_off = slots[i].off;
			if (ata_readsect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
			lfn_encode(secbuf + slot_off, i + 1, nseg, name, cksum);
			if (ata_writesect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
				return -1;
			}
		}
	} else {
		make83x(nm, name);
		if (find_slot_at(dircl, &slots[0].cl, &slots[0].sec, &slots[0].off) != 0) {
			return -1;
		}
	}
	{
		struct SLOT *s = use_lfn ? &slots[nseg] : &slots[0];
		unsigned char *e;
		if (ata_readsect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
		e = secbuf + s->off;
		for (i = 0; i < 32; i++) {
			e[i] = 0;
		}
		for (i = 0; i < 11; i++) {
			e[i] = nm[i];
		}
		e[11] = attr;
		e[20] = (cluster >> 16) & 0xff;
		e[21] = (cluster >> 24) & 0xff;
		e[26] = cluster & 0xff;
		e[27] = (cluster >> 8) & 0xff;
		e[28] = size & 0xff;
		e[29] = (size >> 8) & 0xff;
		e[30] = (size >> 16) & 0xff;
		e[31] = (size >> 24) & 0xff;
		e[14] = ctime & 0xff;  e[15] = (ctime >> 8) & 0xff;
		e[16] = cdate & 0xff;  e[17] = (cdate >> 8) & 0xff;
		e[18] = adate & 0xff;  e[19] = (adate >> 8) & 0xff;
		e[22] = mtime & 0xff;  e[23] = (mtime >> 8) & 0xff;
		e[24] = mdate & 0xff;  e[25] = (mdate >> 8) & 0xff;
		if (ata_writesect(f32_clba(s->cl) + s->sec, secbuf) != 0) {
			return -1;
		}
	}
	return 0;
}

/* 重命名 dircl 里的目录项；保留数据簇链与时间/属性。
 * 0 成功；-1 系统错误；-2 名字非法；-3 旧名不存在；-4 新名重名。 */
int f32_rename_at(unsigned int dircl, char *oldname, char *newname)
{
	struct FAT32ENT ent;
	int i, rc;

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	if (newname == 0 || newname[0] == 0) {
		return -2;
	}
	for (i = 0; newname[i] != 0; i++) {
		if (newname[i] == '/' || newname[i] == '\\' || newname[i] == ':') {
			return -2;
		}
	}
	if (i > 63) {
		return -2;
	}
	if (f32_find_at(dircl, oldname, &ent) == 0) {
		return -3;
	}
	if (f32_find_at(dircl, newname, 0) != 0) {
		return -4;
	}
	if (f32_unlink_at(dircl, oldname) != 0) {
		return -1;
	}
	rc = f32_mkentry(dircl, newname, ent.cluster, ent.size, (unsigned char) ent.attr,
		ent.ctime, ent.cdate, ent.adate, ent.mtime, ent.mdate);
	if (rc != 0) {
		/* 尽力回滚：写回旧名，避免目录项丢失 */
		f32_mkentry(dircl, oldname, ent.cluster, ent.size, (unsigned char) ent.attr,
			ent.ctime, ent.cdate, ent.adate, ent.mtime, ent.mdate);
		return -1;
	}
	return 0;
}

/* 递归复制：把 src_parent 下名为 name 的项复制到 dst_parent。
 * 目录递归整棵子树；文件按簇链读回复写。0 成功，负为错误码。 */
int f32_copy_entry(unsigned int src_parent, unsigned int dst_parent, char *name)
{
	struct FAT32ENT src, dst, list[128];
	unsigned int src_cl, dst_cl;
	int n, i, rc, size, alloc;
	unsigned char *data;

	if (f32_find_at(src_parent, name, &src) == 0) {
		return -2;
	}
	src_cl = src.cluster;
	if ((src.attr & 0x10) != 0) {
		rc = f32_mkdir_at(dst_parent, name);
		if (rc != 0) {
			return rc;
		}
		if (f32_find_at(dst_parent, name, &dst) == 0) {
			return -1;
		}
		dst_cl = dst.cluster;
		n = f32_list_at(src_cl, list, 128);
		for (i = 0; i < n; i++) {
			rc = f32_copy_entry(src_cl, dst_cl, list[i].name);
			if (rc != 0) {
				return rc;
			}
		}
		return 0;
	}
	data = f32_read_at(src_parent, name, &size);
	if (data == 0) {
		return -1;
	}
	rc = f32_create_at(dst_parent, name, (char *) data, size);
	alloc = (size + 4095) & 0xfffff000;
	if (alloc == 0) {
		alloc = 4096;
	}
	memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) data, alloc);
	return rc;
}

/* 根目录版（旧接口） */
int f32_delete(char *name)
{
	return f32_delete_at(fs.root, name);
}


void f32_info(char *s)
{
	int mb = (int) ((fs.maxclus * 512 * fs.spc) / (1024 * 1024));
	sprintf(s, "filesystem FAT32\ncluster    %dB\nfree/total %d/%d\nsize       %dMB\n\n",
		(int) (512 * fs.spc), (int) fs.freeclus, (int) fs.maxclus, mb);
	return;
}

/* 磁盘管理用：o[0]=簇字节 o[1]=空闲簇 o[2]=总簇 o[3]=分区起始 LBA */
void f32_stat(unsigned int *o)
{
	o[0] = 512 * fs.spc;
	o[1] = fs.freeclus;
	o[2] = fs.maxclus;
	o[3] = fs.part;
	return;
}

/* 运行期切换挂载的分区 */
int f32_remount(unsigned int lba)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	if (fs.fatmap != 0) {
		memman_free_4k(memman, (int) fs.fatmap, fs.fatsz * 512);
		fs.fatmap = 0;
	}
	fs.ok = 0;
	return f32_mount(lba);
}

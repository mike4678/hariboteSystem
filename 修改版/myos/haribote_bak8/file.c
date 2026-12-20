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
	int cnt = 0, s, off;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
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
					continue;
				}
				if ((e[11] & 0x08) != 0) {
					continue;
				}
				if (e[0] == '.' && (e[1] == ' ' || (e[1] == '.' && e[2] == ' '))) {
					continue;		/* skip "." and ".." entries */
				}
				if (cnt < max) {
					name83str(list[cnt].name, e);
					list[cnt].attr = e[11];
					list[cnt].cluster = (rd16(e + 20) << 16) | rd16(e + 26);
					list[cnt].size = rd32(e + 28);
				}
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

/* 在指定目录里按名字查找（out 可以为 0；返回 1 = 找到） */
int f32_find_at(unsigned int dircl, char *name, struct FAT32ENT *out)
{
	unsigned int cl = dircl;
	char target[11];
	int s, off, i, hit;

	if (fs.ok == 0 || dircl < 2) {
		return 0;
	}
	make83x(target, name);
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
					if (out != 0) {
						name83str(out->name, e);
						out->attr = e[11];
						out->cluster = (rd16(e + 20) << 16) | rd16(e + 26);
						out->size = rd32(e + 28);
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
					return &ent;
				}
			}
		}
		cl = f32_fatget(cl);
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

/* 在 dircl 目录里创建一个文件（data 可以为 0） */
int f32_create_at(unsigned int dircl, char *name, char *data, unsigned int size)
{
	unsigned int slot_cl, first = 0, cl, done, chunk;
	int slot_sec, slot_off, need, i, n;
	char nm[11];

	if (fs.ok == 0 || dircl < 2) {
		return -1;
	}
	if (f32_find_at(dircl, name, 0) != 0) {
		return -3;
	}
	make83x(nm, name);
	if (find_slot_at(dircl, &slot_cl, &slot_sec, &slot_off) != 0) {
		return -1;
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

	if (ata_readsect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
		return -1;
	}
	{
		unsigned char *e = secbuf + slot_off;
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
	if (ata_writesect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
		return -1;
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
	if (find_slot_at(dircl, &slot_cl, &slot_sec, &slot_off) != 0) {
		return -1;
	}
	if (ata_readsect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
		return -1;
	}
	{
		unsigned char *e = secbuf + slot_off;
		make83x(nm, name);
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
	if (ata_writesect(f32_clba(slot_cl) + slot_sec, secbuf) != 0) {
		return -1;
	}
	fs.freeclus -= 1;
	return 0;
}

/* 删除 dircl 里的文件或空目录：0 成功，-2 不存在，-4 目录非空 */
int f32_delete_at(unsigned int dircl, char *name)
{
	struct FAT32ENT ent;
	unsigned int cl = dircl, target;
	int s, off, i, hit, isdir;
	char nm[11];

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
	make83x(nm, name);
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
				if ((p[11] & 0x0f) == 0x0f || (p[11] & 0x08) != 0) {
					continue;
				}
				hit = 1;
				for (i = 0; i < 11; i++) {
					if (p[i] != nm[i]) {
						hit = 0;
						break;
					}
				}
				if (hit != 0) {
					p[0] = 0xe5;
					ata_writesect(f32_clba(cl) + s, secbuf);
					if (target >= 2) {
						i = free_chain(target);
						if (i > 0) {
							fs.freeclus += i;
						}
					}
					return 0;
				}
			}
		}
		cl = f32_fatget(cl);
	}
	return -2;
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

/* MyOS 分区表：MBR + GPT(GUID Partition Table) 读写，简易 FAT32 格式化
 *
 * MBR: LBA0 的 4 个 16 字节条目
 * GPT: LBA0 保护性 MBR(0xEE) + LBA1 头("EFI PART") + LBA2.. 项数组(128 x 128B)
 *      末尾 32 扇区备份项数组 + 最后 1 扇区备份头，头和项数组都带 CRC32
 */

#include "bootpack.h"

#define PART_MAX	8
#define MIN_PART_SEC	16384		/* 8MB，分区最小尺寸 */
#define ALIGN_SEC	2048		/* 1MB 对齐 */

#define GPT_ENT_SEC	32		/* 128 项 x 128B / 512B */

unsigned int disk_sectors(void);

static struct PART parts[PART_MAX];
static int nparts = 0;
static int scheme = 0;			/* 0 = MBR, 1 = GPT */
static int gpt_ok = 0;			/* 头 CRC 与项 CRC 都通过 */
static unsigned char pbuf[512];
static unsigned char ebuf[128];

/* GPT 头字段 */
static int g_hdr_ok = 0;
static unsigned int g_ent_lba = 2;
static unsigned int g_backup_lba = 0;
static unsigned int g_first_usable = 34;
static unsigned int g_last_usable = 0;
static unsigned int g_num_ent = 128;
static unsigned int g_ent_sz = 128;
static unsigned int g_ent_crc = 0;
static unsigned char g_disk_guid[16];

static unsigned int prd32(unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | (((unsigned int) p[3]) << 24);
}

static void pwr32(unsigned char *p, unsigned int v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
	return;
}

static void zero_buf(unsigned char *b, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		b[i] = 0;
	}
	return;
}

static void copy_buf(unsigned char *d, unsigned char *s, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		d[i] = s[i];
	}
	return;
}

/* ---------- CRC32（IEEE 802.3，反射，polynomial 0xedb88320） ---------- */
static unsigned int crc32_buf(unsigned int crc, unsigned char *p, int n)
{
	int i, k;

	for (i = 0; i < n; i++) {
		crc ^= p[i];
		for (k = 0; k < 8; k++) {
			crc = (crc >> 1) ^ (0xedb88320 & (0 - (crc & 1)));
		}
	}
	return crc;
}

/* ---------- 文件系统探测（只读第一个扇区） ---------- */
static int probe_fs(unsigned int lba)
{
	if (lba == 0) {
		return 0;
	}
	if (ata_readsect(lba, pbuf) != 0) {
		return 0;
	}
	if (pbuf[510] != 0x55 || pbuf[511] != 0xaa) {
		return 0;
	}
	if (pbuf[3] == 'N' && pbuf[4] == 'T' && pbuf[5] == 'F' && pbuf[6] == 'S') {
		return 0x07;			/* NTFS */
	}
	if (pbuf[82] == 'F' && pbuf[83] == 'A' && pbuf[84] == 'T') {
		return 0x0c;			/* FAT32 */
	}
	if (pbuf[54] == 'F' && pbuf[55] == 'A' && pbuf[56] == 'T') {
		return 0x0c;			/* FAT12/16 也算 FAT */
	}
	return 0;
}

/* ---------- GPT 类型 GUID 判定 ---------- */
static int gtype_used(unsigned char *g)
{
	int i;
	for (i = 0; i < 16; i++) {
		if (g[i] != 0) {
			return 1;
		}
	}
	return 0;
}

/* 给界面用的简短类型名（技术术语，不翻译） */
char *part_typename(int i)
{
	unsigned char *g;

	if (i < 0 || i >= nparts) {
		return "";
	}
	if (!parts[i].gpt) {
		return "MBR";
	}
	g = parts[i].gtype;
	if (g[0] == 0xa2 && g[1] == 0xa0 && g[2] == 0xd0 && g[3] == 0xeb) {
		return "Basic Data";
	}
	if (g[0] == 0x28 && g[1] == 0x73 && g[2] == 0x2a && g[3] == 0xc1) {
		return "EFI System";
	}
	if (g[0] == 0xaf && g[1] == 0x3d && g[2] == 0xc6 && g[3] == 0x0f) {
		return "Linux FS";
	}
	if (g[0] == 0x6d && g[1] == 0xfd && g[2] == 0x57 && g[3] == 0x06) {
		return "Linux Swap";
	}
	return "Unknown";
}

/* 未知类型时按 GUID 猜一个 MBR 类型字节 */
static int gtype_mbr(unsigned char *g)
{
	if (g[0] == 0x28 && g[1] == 0x73 && g[2] == 0x2a && g[3] == 0xc1) {
		return 0xef;			/* EFI System */
	}
	if (g[0] == 0xa2 && g[1] == 0xa0 && g[2] == 0xd0 && g[3] == 0xeb) {
		return 0x0c;			/* Microsoft Basic Data */
	}
	return 0x83;				/* 其它按 Linux 数据分区 */
}

/* UTF-16LE 分区名 → ASCII（非 ASCII 用 '?'，最多 23 字符） */
static void gpt_name(unsigned char *e, char *out)
{
	int i, j = 0;
	unsigned int c;

	for (i = 0; i < 36 && j < 23; i++) {
		c = e[56 + i * 2] | (e[56 + i * 2 + 1] << 8);
		if (c == 0) {
			break;
		}
		if (c < 0x20 || c > 0x7e) {
			out[j] = '?';
		} else {
			out[j] = (char) c;
		}
		j++;
	}
	out[j] = 0;
	return;
}

/* ---------- GPT 读写 ---------- */
static int gpt_get_ent(unsigned int idx, unsigned char *out)
{
	unsigned int lba, off;
	int i;

	if (idx >= g_num_ent) {
		return -1;
	}
	lba = g_ent_lba + (idx * g_ent_sz) / 512;
	off = (idx * g_ent_sz) % 512;
	if (ata_readsect(lba, pbuf) != 0) {
		return -1;
	}
	for (i = 0; i < 128; i++) {
		out[i] = pbuf[off + i];
	}
	return 0;
}

static int gpt_put_ent(unsigned int idx, unsigned char *ent)
{
	unsigned int lba, off;
	int i;

	if (idx >= g_num_ent) {
		return -1;
	}
	lba = g_ent_lba + (idx * g_ent_sz) / 512;
	off = (idx * g_ent_sz) % 512;
	if (ata_readsect(lba, pbuf) != 0) {
		return -1;
	}
	for (i = 0; i < 128; i++) {
		pbuf[off + i] = ent[i];
	}
	return ata_writesect(lba, pbuf);
}

static unsigned int gpt_calc_ent_crc(void)
{
	unsigned int crc = 0xffffffff, total, i, n;

	total = g_num_ent * g_ent_sz;
	if (total == 0 || total > GPT_ENT_SEC * 512) {
		return 0xffffffff;
	}
	for (i = 0; i < total; i += 512) {
		if (ata_readsect(g_ent_lba + i / 512, pbuf) != 0) {
			return 0xffffffff;
		}
		n = total - i;
		if (n > 512) {
			n = 512;
		}
		crc = crc32_buf(crc, pbuf, n);
	}
	return crc ^ 0xffffffff;
}

/* 读 LBA1 的头。返回 0 成功，-1 不是 GPT，-2 头 CRC 错（字段仍可用） */
static int gpt_read_hdr(void)
{
	unsigned int hs, want, calc, i;

	if (ata_readsect(1, pbuf) != 0) {
		return -1;
	}
	if (!(pbuf[0] == 'E' && pbuf[1] == 'F' && pbuf[2] == 'I' && pbuf[3] == ' ' &&
	      pbuf[4] == 'P' && pbuf[5] == 'A' && pbuf[6] == 'R' && pbuf[7] == 'T')) {
		return -1;
	}
	hs = prd32(pbuf + 12);
	if (hs < 92 || hs > 512) {
		return -1;
	}
	want = prd32(pbuf + 16);
	pwr32(pbuf + 16, 0);
	calc = crc32_buf(0xffffffff, pbuf, hs) ^ 0xffffffff;
	pwr32(pbuf + 16, want);
	g_hdr_ok = (calc == want) ? 1 : 0;

	g_ent_lba = prd32(pbuf + 72);
	g_backup_lba = prd32(pbuf + 32);
	g_first_usable = prd32(pbuf + 40);
	g_last_usable = prd32(pbuf + 48);
	g_num_ent = prd32(pbuf + 80);
	g_ent_sz = prd32(pbuf + 84);
	g_ent_crc = prd32(pbuf + 88);
	if (g_num_ent == 0 || g_num_ent > 128) {
		g_num_ent = 128;
	}
	if (g_ent_sz != 128) {
		g_ent_sz = 128;
	}
	if (g_ent_lba == 0) {
		g_ent_lba = 2;
	}
	if (g_last_usable == 0) {
		g_last_usable = disk_sectors() - 34;
	}
	for (i = 0; i < 16; i++) {
		g_disk_guid[i] = pbuf[56 + i];
	}
	if (g_hdr_ok) {
		return 0;
	}
	return -2;
}

static void gpt_collect(void)
{
	unsigned int idx, lba, end;
	unsigned int crc;
	int i;
	struct PART *p;

	crc = gpt_calc_ent_crc();
	gpt_ok = (g_hdr_ok && crc == g_ent_crc) ? 1 : 0;

	for (idx = 0; idx < g_num_ent; idx++) {
		if (nparts >= PART_MAX) {
			break;
		}
		if (gpt_get_ent(idx, ebuf) != 0) {
			break;
		}
		if (!gtype_used(ebuf)) {
			continue;
		}
		lba = prd32(ebuf + 32);
		end = prd32(ebuf + 40);
		if (end < lba) {
			continue;
		}
		p = &parts[nparts];
		p->used = 1;
		p->gpt = 1;
		p->boot = 0;
		p->lba = lba;
		p->sectors = end - lba + 1;
		for (i = 0; i < 16; i++) {
			p->gtype[i] = ebuf[i];
		}
		gpt_name(ebuf, p->name);
		p->type = probe_fs(lba);
		if (p->type == 0) {
			p->type = gtype_mbr(ebuf);
		}
		nparts++;
	}
	return;
}

/* ---------- 扫描 ---------- */
int part_scan(void)
{
	int i, hasee, r;
	unsigned char *e;

	nparts = 0;
	scheme = 0;
	gpt_ok = 0;
	g_hdr_ok = 0;
	g_ent_lba = 2;
	g_num_ent = 128;
	g_ent_sz = 128;
	for (i = 0; i < PART_MAX; i++) {
		parts[i].used = 0;
		parts[i].gpt = 0;
		parts[i].name[0] = 0;
	}

	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	if (pbuf[510] != 0x55 || pbuf[511] != 0xaa) {
		return -1;
	}

	hasee = 0;
	for (i = 0; i < 4; i++) {
		if (pbuf[446 + i * 16 + 4] == 0xee) {
			hasee = 1;
		}
	}
	if (hasee) {
		r = gpt_read_hdr();
		if (r == 0 || r == -2) {
			scheme = 1;
			gpt_collect();
			return nparts;
		}
	}

	/* MBR */
	for (i = 0; i < 4; i++) {
		e = pbuf + 446 + i * 16;
		if (e[4] == 0 || e[4] == 0xee) {
			continue;
		}
		parts[nparts].used = 1;
		parts[nparts].gpt = 0;
		parts[nparts].boot = (e[0] == 0x80) ? 1 : 0;
		parts[nparts].type = e[4];
		parts[nparts].lba = prd32(e + 8);
		parts[nparts].sectors = prd32(e + 12);
		nparts++;
	}
	return nparts;
}

int part_count(void)
{
	return nparts;
}

struct PART *part_get(int i)
{
	if (i < 0 || i >= nparts) {
		return 0;
	}
	return &parts[i];
}

int part_scheme(void)
{
	return scheme;
}

int part_gpt_ok(void)
{
	return gpt_ok;
}

unsigned int disk_sectors(void)
{
	if (ata_total_sectors == 0) {
		return 262144;			/* 兜底 128MB */
	}
	return ata_total_sectors;
}

/* ---------- 找空闲区 ---------- */
static unsigned int find_free_mbr(unsigned int *psec)
{
	unsigned int cur = ALIGN_SEC, end, best = 0, bestlen = 0, len;
	unsigned int slba[PART_MAX], ssec[PART_MAX];
	int i, j, n = 0;

	end = disk_sectors();
	for (i = 0; i < nparts; i++) {
		slba[n] = parts[i].lba;
		ssec[n] = parts[i].sectors;
		n++;
	}
	for (i = 0; i < n; i++) {
		for (j = i + 1; j < n; j++) {
			if (slba[j] < slba[i]) {
				unsigned int t = slba[i];
				slba[i] = slba[j];
				slba[j] = t;
				t = ssec[i];
				ssec[i] = ssec[j];
				ssec[j] = t;
			}
		}
	}
	for (i = 0; i <= n; i++) {
		unsigned int nxt = (i < n) ? slba[i] : end;
		if (nxt > end) {
			nxt = end;
		}
		if (nxt > cur) {
			len = nxt - cur;
			if (len > bestlen) {
				bestlen = len;
				best = cur;
			}
		}
		if (i < n) {
			cur = slba[i] + ssec[i];
			cur = (cur + ALIGN_SEC - 1) & ~(ALIGN_SEC - 1);
		}
	}
	if (bestlen < MIN_PART_SEC) {
		return 0;
	}
	*psec = bestlen;
	return best;
}

static unsigned int find_free_gpt(unsigned int *psec)
{
	unsigned int cur, end, best = 0, bestlen = 0, len;
	unsigned int slba[PART_MAX], ssec[PART_MAX];
	int i, j, n = 0;

	cur = g_first_usable;
	if (cur < ALIGN_SEC) {
		cur = ALIGN_SEC;
	}
	end = g_last_usable;
	if (end == 0 || end > disk_sectors()) {
		end = disk_sectors() - GPT_ENT_SEC - 2;
	}
	for (i = 0; i < nparts; i++) {
		slba[n] = parts[i].lba;
		ssec[n] = parts[i].sectors;
		n++;
	}
	for (i = 0; i < n; i++) {
		for (j = i + 1; j < n; j++) {
			if (slba[j] < slba[i]) {
				unsigned int t = slba[i];
				slba[i] = slba[j];
				slba[j] = t;
				t = ssec[i];
				ssec[i] = ssec[j];
				ssec[j] = t;
			}
		}
	}
	for (i = 0; i <= n; i++) {
		unsigned int nxt = (i < n) ? slba[i] : end;
		if (nxt > end) {
			nxt = end;
		}
		if (nxt > cur) {
			len = nxt - cur;
			if (len > bestlen) {
				bestlen = len;
				best = cur;
			}
		}
		if (i < n) {
			cur = slba[i] + ssec[i];
			cur = (cur + ALIGN_SEC - 1) & ~(ALIGN_SEC - 1);
		}
	}
	if (bestlen < MIN_PART_SEC) {
		return 0;
	}
	*psec = bestlen;
	return best;
}

/* ---------- 简易 FAT32 格式化 ---------- */
static int wr_sect(unsigned int lba, unsigned char *b)
{
	return ata_writesect(lba, b);
}

static int fmt_fat32(unsigned int lba, unsigned int secs)
{
	unsigned int spc = 1, rsvd = 32, nfats = 2, fatsz, clusters, i;
	unsigned int fat0, fat1;
	unsigned char *b = pbuf;

	if (secs < MIN_PART_SEC) {
		return -1;
	}
	while ((secs / spc) > 32000) {
		spc *= 2;
	}
	fatsz = 16;
	for (i = 0; i < 4; i++) {
		clusters = (secs - rsvd - nfats * fatsz) / spc;
		fatsz = (clusters + 2) * 4 / 512 + 1;
	}
	clusters = (secs - rsvd - nfats * fatsz) / spc;
	if (clusters < 16) {
		return -1;
	}

	/* 引导扇区 */
	zero_buf(b, 512);
	b[0] = 0xeb; b[1] = 0x58; b[2] = 0x90;
	b[3] = 'M'; b[4] = 'Y'; b[5] = 'O'; b[6] = 'S'; b[7] = '8'; b[8] = '.'; b[9] = '0'; b[10] = ' ';
	b[11] = 0x00; b[12] = 0x02;
	b[13] = spc;
	b[14] = rsvd & 0xff; b[15] = rsvd >> 8;
	b[16] = nfats;
	b[17] = 0; b[18] = 0;
	b[19] = 0; b[20] = 0;
	b[21] = 0xf8;
	b[22] = 0; b[23] = 0;
	b[24] = 63; b[25] = 0;
	b[26] = 255; b[27] = 0;
	pwr32(b + 28, lba);
	pwr32(b + 32, secs);
	pwr32(b + 36, fatsz);
	pwr32(b + 40, 0);
	pwr32(b + 44, 2);
	b[48] = 1; b[49] = 0;
	b[50] = 6; b[51] = 0;
	b[64] = 0x80;
	b[66] = 0x29;
	pwr32(b + 67, 0x4d594f53);
	b[71] = 'M'; b[72] = 'Y'; b[73] = 'O'; b[74] = 'S'; b[75] = ' ';
	b[76] = ' '; b[77] = ' '; b[78] = ' '; b[79] = ' '; b[80] = ' '; b[81] = ' ';
	b[82] = 'F'; b[83] = 'A'; b[84] = 'T'; b[85] = '3'; b[86] = '2'; b[87] = ' ';
	b[88] = ' '; b[89] = ' ';
	b[510] = 0x55; b[511] = 0xaa;
	if (wr_sect(lba, b) != 0) {
		return -1;
	}

	/* FSInfo */
	zero_buf(b, 512);
	pwr32(b + 0, 0x41615252);
	pwr32(b + 484, 0x61417272);
	pwr32(b + 488, clusters - 1);
	pwr32(b + 492, 3);
	b[508] = 0x55; b[509] = 0xaa; b[510] = 0x55; b[511] = 0xaa;
	if (wr_sect(lba + 1, b) != 0) {
		return -1;
	}

	/* FAT 两份清零 */
	fat0 = lba + rsvd;
	fat1 = fat0 + fatsz;
	zero_buf(b, 512);
	for (i = 0; i < fatsz; i++) {
		if (wr_sect(fat0 + i, b) != 0) {
			return -1;
		}
		if (wr_sect(fat1 + i, b) != 0) {
			return -1;
		}
	}
	zero_buf(b, 512);
	pwr32(b + 0, 0x0ffffff8);
	pwr32(b + 4, 0x0fffffff);
	pwr32(b + 8, 0x0fffffff);
	if (wr_sect(fat0, b) != 0) {
		return -1;
	}
	if (wr_sect(fat1, b) != 0) {
		return -1;
	}
	/* 根目录簇 */
	zero_buf(b, 512);
	if (wr_sect(lba + rsvd + nfats * fatsz, b) != 0) {
		return -1;
	}
	return 0;
}

/* ---------- MBR 条目改写 ---------- */
static int write_entry(int slot, int type, unsigned int lba, unsigned int secs)
{
	unsigned char *e;

	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	e = pbuf + 446 + slot * 16;
	if (type == 0) {
		zero_buf(e, 16);
	} else {
		zero_buf(e, 16);
		e[0] = 0x00;
		e[1] = 0xfe; e[2] = 0xff; e[3] = 0xff;
		e[4] = type;
		e[5] = 0xfe; e[6] = 0xff; e[7] = 0xff;
		pwr32(e + 8, lba);
		pwr32(e + 12, secs);
	}
	pbuf[510] = 0x55;
	pbuf[511] = 0xaa;
	if (ata_writesect(0, pbuf) != 0) {
		return -1;
	}
	return 0;
}

/* ---------- GPT 写头 / 同步 ---------- */
static int gpt_write_hdr(unsigned int cur, unsigned int alt, unsigned int ent)
{
	unsigned int i;

	zero_buf(pbuf, 512);
	pbuf[0] = 'E'; pbuf[1] = 'F'; pbuf[2] = 'I'; pbuf[3] = ' ';
	pbuf[4] = 'P'; pbuf[5] = 'A'; pbuf[6] = 'R'; pbuf[7] = 'T';
	pwr32(pbuf + 8, 0x00010000);
	pwr32(pbuf + 12, 92);
	pwr32(pbuf + 16, 0);
	pwr32(pbuf + 24, cur);
	pwr32(pbuf + 32, alt);
	pwr32(pbuf + 40, g_first_usable);
	pwr32(pbuf + 48, g_last_usable);
	for (i = 0; i < 16; i++) {
		pbuf[56 + i] = g_disk_guid[i];
	}
	pwr32(pbuf + 72, ent);
	pwr32(pbuf + 80, g_num_ent);
	pwr32(pbuf + 84, g_ent_sz);
	pwr32(pbuf + 88, g_ent_crc);
	pwr32(pbuf + 16, crc32_buf(0xffffffff, pbuf, 92) ^ 0xffffffff);
	return ata_writesect(cur, pbuf);
}

/* 重算项 CRC，写主头、备份项数组、备份头 */
static int gpt_sync(void)
{
	unsigned int crc, i;

	crc = gpt_calc_ent_crc();
	if (crc == 0xffffffff) {
		return -1;
	}
	g_ent_crc = crc;
	if (g_backup_lba > GPT_ENT_SEC) {
		for (i = 0; i < GPT_ENT_SEC; i++) {
			if (ata_readsect(g_ent_lba + i, pbuf) != 0) {
				return -1;
			}
			if (ata_writesect(g_backup_lba - GPT_ENT_SEC + i, pbuf) != 0) {
				return -1;
			}
		}
	}
	if (gpt_write_hdr(1, g_backup_lba, g_ent_lba) != 0) {
		return -1;
	}
	if (g_backup_lba > GPT_ENT_SEC) {
		if (gpt_write_hdr(g_backup_lba, 1, g_backup_lba - GPT_ENT_SEC) != 0) {
			return -1;
		}
	}
	return 0;
}

/* 让一个空 GUID 变成唯一（用 lba + 序号扰动，够用） */
static void make_guid(unsigned char *g, unsigned int seed)
{
	int i;
	unsigned int x = seed * 2654435761u + 0x9e3779b9u;

	for (i = 0; i < 16; i++) {
		x = x * 1103515245u + 12345u;
		g[i] = (x >> 16) & 0xff;
	}
	g[7] = (g[7] & 0x0f) | 0x40;		/* version 4 */
	g[8] = (g[8] & 0x3f) | 0x80;		/* variant */
	return;
}

/* ---------- 新建 / 格式化 / 删除 / 挂载 ---------- */
int part_create(void)
{
	unsigned int lba, secs, idx;
	int i, slot = -1;

	part_scan();
	if (nparts >= PART_MAX) {
		return -1;
	}

	if (scheme == 1) {
		lba = find_free_gpt(&secs);
		if (lba == 0) {
			return -1;
		}
		for (idx = 0; idx < g_num_ent; idx++) {
			if (gpt_get_ent(idx, ebuf) != 0) {
				return -1;
			}
			if (!gtype_used(ebuf)) {
				break;
			}
		}
		if (idx >= g_num_ent) {
			return -1;
		}
		if (fmt_fat32(lba, secs) != 0) {
			return -1;
		}
		/* Microsoft Basic Data */
		zero_buf(ebuf, 128);
		ebuf[0] = 0xa2; ebuf[1] = 0xa0; ebuf[2] = 0xd0; ebuf[3] = 0xeb;
		ebuf[4] = 0xe5; ebuf[5] = 0xb9; ebuf[6] = 0x33; ebuf[7] = 0x44;
		ebuf[8] = 0x87; ebuf[9] = 0xc0; ebuf[10] = 0x68; ebuf[11] = 0xb6;
		ebuf[12] = 0xb7; ebuf[13] = 0x26; ebuf[14] = 0x99; ebuf[15] = 0xc7;
		make_guid(ebuf + 16, lba);
		pwr32(ebuf + 32, lba);
		pwr32(ebuf + 40, lba + secs - 1);
		ebuf[56] = 'M'; ebuf[57] = 0;
		ebuf[58] = 'y'; ebuf[59] = 0;
		ebuf[60] = 'O'; ebuf[61] = 0;
		ebuf[62] = 'S'; ebuf[63] = 0;
		if (gpt_put_ent(idx, ebuf) != 0) {
			return -1;
		}
		if (gpt_sync() != 0) {
			return -1;
		}
		part_scan();
		return 0;
	}

	if (nparts >= 4) {
		return -1;
	}
	lba = find_free_mbr(&secs);
	if (lba == 0) {
		return -1;
	}
	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	for (i = 0; i < 4; i++) {
		if (pbuf[446 + i * 16 + 4] == 0) {
			slot = i;
			break;
		}
	}
	if (slot < 0) {
		return -1;
	}
	if (fmt_fat32(lba, secs) != 0) {
		return -1;
	}
	if (write_entry(slot, 0x0c, lba, secs) != 0) {
		return -1;
	}
	part_scan();
	return 0;
}

int part_format(int i)
{
	struct PART *p;

	part_scan();
	if (i < 0 || i >= nparts) {
		return -1;
	}
	p = &parts[i];
	if (fmt_fat32(p->lba, p->sectors) != 0) {
		return -1;
	}
	return 0;
}

int part_delete(int i)
{
	unsigned char *e;
	unsigned int idx;

	part_scan();
	if (i < 0 || i >= nparts) {
		return -1;
	}

	if (scheme == 1) {
		if (!parts[i].gpt) {
			return -1;
		}
		/* 找到它在项数组里的下标（按起始 LBA 匹配） */
		for (idx = 0; idx < g_num_ent; idx++) {
			if (gpt_get_ent(idx, ebuf) != 0) {
				return -1;
			}
			if (gtype_used(ebuf) && prd32(ebuf + 32) == parts[i].lba) {
				break;
			}
		}
		if (idx >= g_num_ent) {
			return -1;
		}
		zero_buf(ebuf, 128);
		if (gpt_put_ent(idx, ebuf) != 0) {
			return -1;
		}
		if (gpt_sync() != 0) {
			return -1;
		}
		part_scan();
		return 0;
	}

	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	e = pbuf + 446 + i * 16;
	zero_buf(e, 16);
	pbuf[510] = 0x55;
	pbuf[511] = 0xaa;
	if (ata_writesect(0, pbuf) != 0) {
		return -1;
	}
	part_scan();
	return 0;
}

int part_mount(int i)
{
	struct PART *p;

	part_scan();
	if (i < 0 || i >= nparts) {
		return -1;
	}
	p = &parts[i];
	if (p->type != 0x0c && p->type != 0x0b) {
		return -1;			/* 只支持 FAT32 */
	}
	if (f32_remount(p->lba) != 0) {
		return -1;
	}
	return 0;
}

/* ---------- MBR -> GPT 转换 ---------- */
int part_togpt(void)
{
	unsigned int i, idx, lba, secs, total, slot;
	int n;
	unsigned int slba[4], ssec[4], stype[4];
	unsigned char *e;

	part_scan();
	if (scheme == 1) {
		return 1;			/* 已经是 GPT */
	}
	if (nparts <= 0) {
		return -1;
	}
	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	n = 0;
	for (i = 0; i < 4; i++) {
		e = pbuf + 446 + i * 16;
		if (e[4] == 0 || e[4] == 0xee) {
			continue;
		}
		slba[n] = prd32(e + 8);
		ssec[n] = prd32(e + 12);
		stype[n] = e[4];
		n++;
		if (n >= 4) {
			break;
		}
	}
	if (n == 0) {
		return -1;
	}

	total = disk_sectors();
	g_ent_lba = 2;
	g_num_ent = 128;
	g_ent_sz = 128;
	g_backup_lba = total - 1;
	g_first_usable = 34;
	g_last_usable = total - GPT_ENT_SEC - 2;
	g_ent_crc = 0;
	for (i = 0; i < 16; i++) {
		g_disk_guid[i] = 0x4d;		/* 'M' 'y' 'O' 'S' ... 固定头 */
	}
	g_disk_guid[0] = 'M'; g_disk_guid[1] = 'y';
	g_disk_guid[2] = 'O'; g_disk_guid[3] = 'S';
	g_disk_guid[4] = 'D'; g_disk_guid[5] = 'i';
	g_disk_guid[6] = 's'; g_disk_guid[7] = 'k';
	g_disk_guid[8] = (total >> 0) & 0xff;
	g_disk_guid[9] = (total >> 8) & 0xff;
	g_disk_guid[10] = (total >> 16) & 0xff;
	g_disk_guid[11] = (total >> 24) & 0xff;
	g_disk_guid[12] = 0x8a; g_disk_guid[13] = 0x2d;
	g_disk_guid[14] = 0x43; g_disk_guid[15] = 0x11;

	/* 清空主项数组 + 备份项数组 */
	zero_buf(pbuf, 512);
	for (i = 0; i < GPT_ENT_SEC; i++) {
		if (ata_writesect(g_ent_lba + i, pbuf) != 0) {
			return -1;
		}
		if (ata_writesect(g_backup_lba - GPT_ENT_SEC + i, pbuf) != 0) {
			return -1;
		}
	}
	/* 写分区项 */
	for (i = 0; i < (unsigned int) n; i++) {
		lba = slba[i];
		secs = ssec[i];
		zero_buf(ebuf, 128);
		if (stype[i] == 0x07) {
			/* Microsoft Basic Data (NTFS 内容) */
			ebuf[0] = 0xa2; ebuf[1] = 0xa0; ebuf[2] = 0xd0; ebuf[3] = 0xeb;
			ebuf[4] = 0xe5; ebuf[5] = 0xb9; ebuf[6] = 0x33; ebuf[7] = 0x44;
			ebuf[8] = 0x87; ebuf[9] = 0xc0; ebuf[10] = 0x68; ebuf[11] = 0xb6;
			ebuf[12] = 0xb7; ebuf[13] = 0x26; ebuf[14] = 0x99; ebuf[15] = 0xc7;
		} else {
			ebuf[0] = 0xa2; ebuf[1] = 0xa0; ebuf[2] = 0xd0; ebuf[3] = 0xeb;
			ebuf[4] = 0xe5; ebuf[5] = 0xb9; ebuf[6] = 0x33; ebuf[7] = 0x44;
			ebuf[8] = 0x87; ebuf[9] = 0xc0; ebuf[10] = 0x68; ebuf[11] = 0xb6;
			ebuf[12] = 0xb7; ebuf[13] = 0x26; ebuf[14] = 0x99; ebuf[15] = 0xc7;
		}
		make_guid(ebuf + 16, lba);
		pwr32(ebuf + 32, lba);
		pwr32(ebuf + 40, lba + secs - 1);
		ebuf[56] = 'M'; ebuf[57] = 0;
		ebuf[58] = 'y'; ebuf[59] = 0;
		ebuf[60] = 'O'; ebuf[61] = 0;
		ebuf[62] = 'S'; ebuf[63] = 0;
		idx = i;
		if (gpt_put_ent(idx, ebuf) != 0) {
			return -1;
		}
	}

	/* 保护性 MBR：保留原有引导代码，只重写分区表
	   slot0 = hybrid 0x0C（mbr.nas 固定读第一项，必须放在这里才能继续引导）
	   slot1 = 0xEE 保护项，覆盖整盘 */
	if (ata_readsect(0, pbuf) != 0) {
		return -1;
	}
	for (i = 446; i < 510; i++) {
		pbuf[i] = 0;
	}
	e = pbuf + 446 + 16;
	e[0] = 0x00;
	e[1] = 0x00; e[2] = 0x02; e[3] = 0x00;
	e[4] = 0xee;
	e[5] = 0xff; e[6] = 0xff; e[7] = 0xff;
	pwr32(e + 8, 1);
	pwr32(e + 12, (total > 0xffffffffUL) ? 0xffffffffUL : total - 1);
	e = pbuf + 446;
	for (i = 0; i < (unsigned int) n; i++) {
		if (stype[i] == 0x0c || stype[i] == 0x0b) {
			e[0] = 0x80;
			e[1] = 0xfe; e[2] = 0xff; e[3] = 0xff;
			e[4] = 0x0c;
			e[5] = 0xfe; e[6] = 0xff; e[7] = 0xff;
			pwr32(e + 8, slba[i]);
			pwr32(e + 12, ssec[i]);
			break;
		}
	}
	pbuf[510] = 0x55;
	pbuf[511] = 0xaa;
	if (ata_writesect(0, pbuf) != 0) {
		return -1;
	}

	if (gpt_sync() != 0) {
		return -1;
	}
	part_scan();
	if (scheme != 1) {
		return -1;
	}
	return 0;
}

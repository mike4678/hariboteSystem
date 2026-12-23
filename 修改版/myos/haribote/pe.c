/* MyOS 10.0 : PE32 加载器 —— EXE / DLL，支持导入表(INT/IAT)与导出表(EAT) */

#include "bootpack.h"
#include <stdio.h>
#include <string.h>

static unsigned int pe_u16(unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

static unsigned int pe_u32(unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

static void pe_st32(unsigned char *p, unsigned int v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
	return;
}

static void pe_zero(unsigned char *p, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		p[i] = 0;
	}
	return;
}

/* 大小写不敏感比较（DLL 名），最多 15 字符 */
static int pe_same(char *a, char *b)
{
	int i, x, y;
	for (i = 0; i < 15; i++) {
		x = a[i];
		y = b[i];
		if ('a' <= x && x <= 'z') {
			x -= 32;
		}
		if ('a' <= y && y <= 'z') {
			y -= 32;
		}
		if (x != y) {
			return 0;
		}
		if (x == 0) {
			return 1;
		}
	}
	return 1;
}

/* 精确比较（导出函数名） */
static int pe_streq(char *a, char *b)
{
	int i;
	for (i = 0; i < 63; i++) {
		if (a[i] != b[i]) {
			return 0;
		}
		if (a[i] == 0) {
			return 1;
		}
	}
	return 0;
}

/* ---------------- DLL 模块表 ---------------- */

#define PE_MAXMOD	8
#define PE_MAXDEPTH	8

struct PE_MOD {
	int used;
	int loading;
	int bound;
	unsigned char *img;		/* 映像线性基址 */
	int total;			/* memman 分配大小 */
	int sizeofimage;
	char name[16];			/* 例如 "MYDLL.DLL" */
};
static struct PE_MOD pe_mod[PE_MAXMOD];

static void pe_free_all_mods(void)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int i;

	for (i = 0; i < PE_MAXMOD; i++) {
		if (pe_mod[i].used != 0) {
			memman_free_4k(memman, (int) pe_mod[i].img, pe_mod[i].total);
			pe_mod[i].used = 0;
		}
	}
	return;
}

/* 把一个 PE 文件（EXE 或 DLL）映射到新内存，只做头/节/重定位 */
static unsigned char *pe_map(unsigned char *p, int size, int *p_total, int *p_soi)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *pe, *opt, *sh, *img;
	int lfanew, nsec, optsz, imagebase, soi, sizeheaders, ddir;
	int rel_rva = 0, rel_sz = 0, i, k, n, total, va, vsize, rawsize, rawptr;

	if (size < 0x40 || p[0] != 'M' || p[1] != 'Z') {
		return 0;
	}
	lfanew = pe_u32(p + 0x3c);
	if (lfanew <= 0 || lfanew + 24 > size) {
		return 0;
	}
	pe = p + lfanew;
	if (pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) {
		return 0;
	}
	nsec  = pe_u16(pe + 6);
	optsz = pe_u16(pe + 20);
	opt   = pe + 24;
	if (lfanew + 24 + optsz > size || optsz < 0x60 || pe_u16(opt) != 0x10b) {
		return 0;
	}
	imagebase   = pe_u32(opt + 0x1c);
	soi         = pe_u32(opt + 0x38);
	sizeheaders = pe_u32(opt + 0x3c);
	ddir        = pe_u32(opt + 0x5c);
	if (soi <= 0 || soi > 32 * 1024 * 1024) {
		return 0;
	}
	if (lfanew + 24 + optsz + nsec * 40 > size) {
		return 0;
	}
	if (ddir >= 6) {
		rel_rva = pe_u32(opt + 0x60 + 5 * 8);
		rel_sz  = pe_u32(opt + 0x60 + 5 * 8 + 4);
	}

	total = soi + 0x40000;
	img = (unsigned char *) memman_alloc_4k(memman, total);
	if (img == 0) {
		return 0;
	}
	pe_zero(img, total);

	k = (sizeheaders < size) ? sizeheaders : size;
	if (k > soi) {
		k = soi;
	}
	for (i = 0; i < k; i++) {
		img[i] = p[i];
	}

	for (i = 0; i < nsec; i++) {
		sh = opt + optsz + i * 40;
		vsize   = pe_u32(sh + 8);
		va      = pe_u32(sh + 12);
		rawsize = pe_u32(sh + 16);
		rawptr  = pe_u32(sh + 20);
		if (va < 0 || va + vsize > soi) {
			continue;
		}
		n = (rawsize < vsize) ? rawsize : vsize;
		if (rawptr + n > size) {
			n = size - rawptr;
		}
		if (n < 0) {
			continue;
		}
		for (k = 0; k < n; k++) {
			img[va + k] = p[rawptr + k];
		}
	}

	/* HIGHLOW 重定位 */
	if (rel_rva != 0 && rel_sz != 0 && imagebase != (unsigned int) img) {
		int off = 0;
		unsigned int delta = (unsigned int) img - imagebase;
		while (off + 8 <= rel_sz && rel_rva + off + 8 <= soi) {
			unsigned char *blk = img + rel_rva + off;
			int page = pe_u32(blk);
			int bsz  = pe_u32(blk + 4);
			if (bsz < 8) {
				break;
			}
			for (k = 8; k + 2 <= bsz; k += 2) {
				int e = pe_u16(blk + k);
				int type = e >> 12;
				int ofs = e & 0xfff;
				if (type == 3) {
					unsigned char *t = img + page + ofs;
					unsigned int v = pe_u32(t);
					pe_st32(t, v + delta);
				}
			}
			off += bsz;
		}
	}
	*p_total = total;
	*p_soi = soi;
	return img;
}

/* 在映像里按名字查导出函数的 RVA，找不到返回 -1 */
static int pe_export_rva(unsigned char *img, int soi, char *name)
{
	unsigned char *pe, *opt, *ed;
	int exp_rva, nfun, nnam, afun, anam, aord, i, nrva, ord;

	pe = img + pe_u32(img + 0x3c);
	opt = pe + 24;
	if (pe_u32(opt + 0x5c) < 1) {
		return -1;
	}
	exp_rva = pe_u32(opt + 0x60);
	if (exp_rva == 0 || exp_rva + 40 > soi) {
		return -1;
	}
	ed = img + exp_rva;
	nfun = pe_u32(ed + 0x14);
	nnam = pe_u32(ed + 0x18);
	afun = pe_u32(ed + 0x1c);
	anam = pe_u32(ed + 0x20);
	aord = pe_u32(ed + 0x24);
	if (nnam > 256) {
		nnam = 256;
	}
	for (i = 0; i < nnam; i++) {
		nrva = pe_u32(img + anam + i * 4);
		if (nrva <= 0 || nrva >= soi) {
			continue;
		}
		if (pe_streq((char *) (img + nrva), name) != 0) {
			ord = pe_u16(img + aord + i * 2);
			if (ord >= nfun) {
				return -1;
			}
			return pe_u32(img + afun + ord * 4);
		}
	}
	return -1;
}

/* ����Ų鵼������ RVA���Ҳ������� -1 */
static int pe_export_ord(unsigned char *img, int soi, unsigned int ord)
{
	unsigned char *pe, *opt, *ed;
	int nfun, afun;

	pe = img + pe_u32(img + 0x3c);
	opt = pe + 24;
	if (pe_u32(opt + 0x5c) < 1) {
		return -1;
	}
	ed = img + pe_u32(opt + 0x60);
	if (ed < img || ed + 0x28 > img + soi) {
		return -1;
	}
	nfun = pe_u32(ed + 0x14);
	afun = pe_u32(ed + 0x1c);
	if (ord >= (unsigned int) nfun) {
		return -1;
	}
	if (afun == 0 || afun + 4 > soi) {
		return -1;
	}
	return pe_u32(img + afun + ord * 4);
}

/* ��ԴĿ¼���� dir_rva �°� id ��Ŀȡ OffsetToData��0=δ�ҵ�����λ=1 ��Ŀ¼��=0 ������Ŀ */
static int pe_res_entry(unsigned char *img, int soi, int dir_rva, int id)
{
	int nent, i, name_off, off;
	unsigned char *dir;

	if (dir_rva <= 0 || dir_rva + 16 > soi) {
		return 0;
	}
	dir = img + dir_rva;
	nent = pe_u16(dir + 12) + pe_u16(dir + 14);
	if (nent > 256) {
		nent = 256;
	}
	for (i = 0; i < nent; i++) {
		unsigned char *e = dir + 16 + i * 8;
		if (e + 8 > img + soi) {
			break;
		}
		name_off = pe_u32(e);
		off = pe_u32(e + 4);
		if ((name_off & 0x80000000) == 0) {
			if ((int)(name_off & 0xffff) == id) {
				return off;
			}
		}
	}
	return 0;
}

/* ������Դ����Ŀ¼��type -> name -> id����ȡ����������Ŀ���ɹ����� 0 */
int pe_find_resource(unsigned char *img, int soi, int type_id, int res_id,
						 unsigned int *out_rva, unsigned int *out_size)
{
	unsigned char *pe, *opt, *de;
	int res_rva, res_sz, l1, l2, l3, data_off;

	if (soi <= 0 || soi > 32 * 1024 * 1024) {
		return -1;
	}
	pe = img + pe_u32(img + 0x3c);
	if (pe_u32(pe + 0x5c) < 3) {
		return -1;
	}
	opt = pe + 24;
	res_rva = pe_u32(opt + 0x60 + 2 * 8);
	res_sz  = pe_u32(opt + 0x60 + 2 * 8 + 4);
	if (res_rva == 0 || res_sz == 0 || res_rva + res_sz > soi) {
		return -1;
	}
	l1 = pe_res_entry(img, soi, res_rva, type_id);
	if (l1 == 0 || (l1 & 0x80000000) == 0) {
		return -1;
	}
	l1 = res_rva + (l1 & 0x7fffffff);
	l2 = pe_res_entry(img, soi, l1, res_id);
	if (l2 == 0 || (l2 & 0x80000000) == 0) {
		return -1;
	}
	l2 = res_rva + (l2 & 0x7fffffff);
	l3 = pe_res_entry(img, soi, l2, res_id);
	if (l3 == 0 || (l3 & 0x80000000) != 0) {
		return -1;
	}
	if (l3 + 16 > soi) {
		return -1;
	}
	de = img + l3;
	data_off = pe_u32(de);
	if (data_off == 0 || data_off + pe_u32(de + 4) > soi) {
		return -1;
	}
	*out_rva = (unsigned int) data_off;
	*out_size = pe_u32(de + 4);
	return 0;
}

/* Win32 系统 DLL：MyOS 不提供其 API */
static int pe_is_win32(char *n)
{
	static char *w[6] = {
		"KERNEL32.DLL", "USER32.DLL", "GDI32.DLL", "ADVAPI32.DLL", "MSVCRT.DLL", "NTDLL.DLL"
	};
	int i;
	for (i = 0; i < 6; i++) {
		if (pe_same(n, w[i]) != 0) {
			return 1;
		}
	}
	return 0;
}

/* 加载 DLL（已加载则直接返回） */
static struct PE_MOD *pe_load_module(char *dllname, int depth)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *p, *img;
	int size = 0, total = 0, soi = 0, i, r;

	if (depth >= PE_MAXDEPTH) {
		return 0;
	}
	for (i = 0; i < PE_MAXMOD; i++) {
		if (pe_mod[i].used != 0 && pe_same(pe_mod[i].name, dllname) != 0) {
			if (pe_mod[i].loading != 0) {
				return 0;
			}
			return &pe_mod[i];
		}
	}
	p = f32_readname(dllname, &size);
	if (p == 0) {
		return 0;
	}
	img = pe_map(p, size, &total, &soi);
	memman_free_4k(memman, (int) p, size);
	if (img == 0) {
		return 0;
	}
	for (i = 0; i < PE_MAXMOD; i++) {
		if (pe_mod[i].used == 0) {
			pe_mod[i].used = 1;
			pe_mod[i].loading = 1;
			pe_mod[i].bound = 0;
			pe_mod[i].img = img;
			pe_mod[i].total = total;
			pe_mod[i].sizeofimage = soi;
			pe_mod[i].name[0] = 0;
			{
				int k;
				for (k = 0; k < 15 && dllname[k] != 0; k++) {
					pe_mod[i].name[k] = dllname[k];
				}
				pe_mod[i].name[k] = 0;
			}
			r = pe_bind_imports(img, soi, 0x1000, depth + 1);
			if (r < 0) {
				pe_mod[i].used = 0;
				memman_free_4k(memman, (int) img, total);
				return 0;
			}
			pe_mod[i].loading = 0;
			pe_mod[i].bound = 1;
			return &pe_mod[i];
		}
	}
	memman_free_4k(memman, (int) img, total);
	return 0;
}

/* 绑定导入表：把 IAT 填成 DLL 函数的“EXE 段内偏移” */
static int pe_bind_imports(unsigned char *img, int soi, int userbase_off, int depth)
{
	unsigned char *pe, *opt, *d;
	int imp_rva, imp_sz, off, i, oft, ft, name_rva, rva;
	unsigned int th, v, thunk_rva;
	struct PE_MOD *mod;
	char *dllname;

	if (depth >= PE_MAXDEPTH) {
		return -12;
	}
	pe = img + pe_u32(img + 0x3c);
	opt = pe + 24;
	if (pe_u32(opt + 0x5c) < 2) {
		return 0;
	}
	imp_rva = pe_u32(opt + 0x68);
	imp_sz  = pe_u32(opt + 0x6c);
	if (imp_rva == 0 || imp_rva + 20 > soi) {
		return 0;
	}
	if (imp_sz > 0x10000) {
		imp_sz = 0x10000;
	}
	d = img + imp_rva;
	for (off = 0; off + 20 <= imp_sz; off += 20) {
		oft      = pe_u32(d + off);
		name_rva = pe_u32(d + off + 12);
		ft       = pe_u32(d + off + 16);
		if (name_rva == 0 && ft == 0) {
			break;
		}
		if (name_rva <= 0 || name_rva >= soi) {
			return -10;
		}
		dllname = (char *) (img + name_rva);
		if (pe_is_win32(dllname) != 0) {
			return -6;
		}
		mod = pe_load_module(dllname, depth);
		if (mod == 0) {
			return -8;
		}
		if (oft == 0) {
			oft = ft;
		}
		for (i = 0; i < 64; i++) {
			if (oft + i * 4 + 4 > soi) {
				return -10;
			}
			th = pe_u32(img + oft + i * 4);
			if (th == 0) {
				break;
			}
			if (ft + i * 4 + 4 > soi) {
				return -10;
			}
			if ((th & 0x80000000) != 0) {
				/* ����ŵ��� */
				rva = pe_export_ord(mod->img, mod->sizeofimage, th & 0xffff);
			} else {
				thunk_rva = th & 0x7fffffff;
				if (thunk_rva + 2 > soi) {
					return -10;
				}
				rva = pe_export_rva(mod->img, mod->sizeofimage, (char *) (img + thunk_rva + 2));
			}
			if (rva < 0) {
				return -10;
			}
			v = (unsigned int) ((mod->img + rva) - (img + userbase_off));
			pe_st32(img + ft + i * 4, v);
		}
	}
	return 0;
}

/* 应用退出后的清理（与 cmd_app 保持一致） */
/* invoke each DLL entry (reason=1 = DLL_PROCESS_ATTACH); stdcall via nas stub */
static void pe_invoke_dllmains(void)
{
	int i, entry, lfanew;
	struct PE_MOD *mod;

	for (i = 0; i < PE_MAXMOD; i++) {
		mod = &pe_mod[i];
		if (mod->used == 0) {
			continue;
		}
		lfanew = pe_u32(mod->img + 0x3c);
		entry = pe_u32(mod->img + lfanew + 24 + 0x10);
		if (entry == 0 || entry >= mod->sizeofimage) {
			continue;
		}
		pe_call_dllmain((unsigned int) mod->img + entry,
						 (unsigned int) mod->img, 1, 0);
	}
	return;
}

static void pe_cleanup(struct TASK *task, int *img, int size)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHTCTL *shtctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct SHEET *sht;
	int i;

	for (i = 0; i < MAX_SHEETS; i++) {
		sht = &(shtctl->sheets0[i]);
		if ((sht->flags & 0x11) == 0x11 && sht->task == task) {
			sheet_free(sht);
		}
	}
	for (i = 0; i < 8; i++) {
		if (task->fhandle[i].buf != 0) {
			memman_free_4k(memman, (int) task->fhandle[i].buf, task->fhandle[i].size);
			task->fhandle[i].buf = 0;
		}
	}
	timer_cancelall(&task->fifo);
	if (img != 0) {
		memman_free_4k(memman, (int) img, size);
	}
	pe_free_all_mods();		/* 本次进程载入的 DLL 一并释放 */
	task->langbyte1 = 0;
	return;
}

/* 返回 0 = 成功执行完毕，<0 = 错误码 */
int pe_exec(unsigned char *p, int size, struct TASK *task, struct CONSOLE *cons)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *img;
	int lfanew, nsec, optsz, entry, sizeofimage, imp_rva = 0, imp_sz = 0, ddir;
	int i, total, soi, r, g, base;

	if (size < 0x40 || p[0] != 'M' || p[1] != 'Z') {
		return -1;
	}
	lfanew = pe_u32(p + 0x3c);
	if (lfanew <= 0 || lfanew + 0x40 > size) {
		return -2;
	}
	if (p[lfanew] != 'P' || p[lfanew + 1] != 'E' || p[lfanew + 2] != 0 || p[lfanew + 3] != 0) {
		return -2;
	}
	nsec  = pe_u16(p + lfanew + 6);
	optsz = pe_u16(p + lfanew + 20);
	if (lfanew + 24 + optsz > size || optsz < 0x60) {
		return -3;
	}
	if (pe_u16(p + lfanew + 24) != 0x10b) {		/* 0x20b = PE32+，不支持 */
		return -4;
	}
	entry       = pe_u32(p + lfanew + 24 + 0x10);
	sizeofimage = pe_u32(p + lfanew + 24 + 0x38);
	ddir        = pe_u32(p + lfanew + 24 + 0x5c);
	if (sizeofimage <= 0 || sizeofimage > 32 * 1024 * 1024) {
		return -5;
	}
	if (entry >= sizeofimage) {
		return -5;
	}
	if (ddir >= 2) {
		imp_rva = pe_u32(p + lfanew + 24 + 0x68);
		imp_sz  = pe_u32(p + lfanew + 24 + 0x6c);
	}

	img = pe_map(p, size, &total, &soi);
	if (img == 0) {
		return -7;
	}

	/* 导入表：加载 DLL 并填 IAT */
	if (imp_rva != 0 && imp_sz != 0) {
		g = pe_bind_imports(img, sizeofimage, 0x1000, 0);
		if (g < 0) {
			memman_free_4k(memman, (int) img, total);
			pe_free_all_mods();
			return g;
		}
	}

	/* 用户段：ORG 0 的程序对应 RVA 0x1000，所以段基址 = img + 0x1000，
	   段限 4GB 以便直接 call 到另一个映像里的 DLL 函数 */
	pe_invoke_dllmains();
	base = (int) img + 0x1000;
	task->ds_base = base;
	set_segmdesc(task->ldt + 0, 0xffffffff, base, AR_CODE32_ER + 0x60);
	set_segmdesc(task->ldt + 1, 0xffffffff, base, AR_DATA32_RW + 0x60);
	r = 0;
	start_app(0, 0 * 8 + 4, sizeofimage + 0x3e000, 1 * 8 + 4, &(task->tss.esp0));

	pe_cleanup(task, (int *) img, total);
	(void) cons;
	(void) i;
	return r;
}

/* �����У�run xxx.exe / ֱ������ xxx.exe / E:\DIR\APP.EXE */
int cmd_exe(struct CONSOLE *cons, char *cmdline)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task = task_now();
	unsigned char *p = 0;
	char name[80], rp[96], cl[4];
	int i, k, size = 0, alloc = 0, r, dot = 0, iso = 0;

	task_set_cmdline(task, cmdline);

	i = 0;
	while (cmdline[i] == ' ' || cmdline[i] == '\t') {
		i++;
	}
	k = 0;
	while (cmdline[i] > ' ' && k < 78) {
		name[k++] = cmdline[i++];
	}
	name[k] = 0;
	if (k == 0) {
		return -1;
	}
	for (i = 0; i < k; i++) {
		if (name[i] == '.') {
			dot = 1;
		}
	}
	if (dot == 0 && k < 74) {
		name[k++] = '.';
		name[k++] = 'E';
		name[k++] = 'X';
		name[k++] = 'E';
		name[k] = 0;
	}
	/* "E:\DIR\APP.EXE": read the image straight off the mounted disc so a
	   program can run from CD without copying it to the hard disk first */
	if (name[1] == ':' && (name[2] == '\\' || name[2] == '/')) {
		int j = 0, m = 3;
		drv_cd_letter(cl);
		if (name[0] == cl[0] || name[0] == (char) (cl[0] - 'A' + 'a')) {
			iso = 1;
		}
		while (name[m] != 0 && j < 95) {
			rp[j++] = name[m++];
		}
		rp[j] = 0;
		if (iso == 0) {
			cons_putstr0(cons, "No volume mounted at that drive letter.\n\n");
			return -1;
		}
		if (iso_sync() <= 0) {
			cons_putstr0(cons, "CD-ROM: please insert a disc.\n\n");
			return -1;
		}
		p = iso_load(rp, &size, &alloc);
		if (p == 0) {
			cons_putstr0(cons, "exe not found on disc: ");
			cons_putstr0(cons, name);
			cons_putstr0(cons, "\n\n");
			return 0;
		}
	} else {
		p = f32_readname(name, &size);
		if (p == 0) {
			cons_putstr0(cons, "exe not found: ");
			cons_putstr0(cons, name);
			cons_putstr0(cons, "\n\n");
			return 0;
		}
		alloc = size;
	}
	/* flat ӳ�����ֽ� 0x00 + "Hari"������ PE32������ cmd_app ���� */
	if (p[0] == 0x00 && strncmp((char *) p + 4, "Hari", 4) == 0) {
		memman_free_4k(memman, (int) p, (unsigned int) alloc);
		return -11;
	}
	r = pe_exec(p, size, task, cons);
	memman_free_4k(memman, (int) p, (unsigned int) alloc);
	if (r == -6) {
		cons_putstr0(cons, "This PE imports Win32 system DLLs (KERNEL32/USER32/...),");
		cons_putstr0(cons, "\nwhich MyOS does not emulate. Only MyOS DLLs (.DLL) are supported.\n");
	} else if (r == -8) {
		cons_putstr0(cons, "PE import error: required .DLL was not found in the current folder.\n");
	} else if (r == -9) {
		cons_putstr0(cons, "PE import error: ordinal imports are not supported (use names).\n");
	} else if (r == -10) {
		cons_putstr0(cons, "PE import error: exported function not found in the DLL.\n");
	} else if (r == -12) {
		cons_putstr0(cons, "PE import error: dependency cycle or import chain too deep.\n");
	} else if (r < 0) {
		cons_putstr0(cons, "Not a valid PE32 image (error ");
		{
			char s[8];
			s[0] = '-';
			s[1] = '0' + (-r);
			s[2] = 0;
			cons_putstr0(cons, s);
		}
		cons_putstr0(cons, ").\n");
	}
	cons_newline(cons);
	return 0;
}


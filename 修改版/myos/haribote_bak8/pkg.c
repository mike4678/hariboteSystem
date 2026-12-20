/* pkg.c : 安装软件 / 系统更新 / 安装字体（运行时换字库） */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define PKG_NAME	"UPDATE.PKG"
#define PKG_HDR		8
#define PKG_ENT		16

static int p_upper(int c)
{
	if (c >= 'a' && c <= 'z') {
		return c - 32;
	}
	return c;
}

/* 8.3 化：文件名转大写，去掉前导空格 */
static void p_name(char *src, char *dst)
{
	int i = 0, k = 0;

	while (src[i] == ' ') {
		i++;
	}
	while (src[i] != 0 && src[i] != ' ' && k < 12) {
		dst[k++] = p_upper(src[i++]);
	}
	dst[k] = 0;
	return;
}

/* ---------------- 安装字体：把 FNT 载入内存当字库 ---------------- */
int font_install(char *name)
{
	int sz = 0;
	unsigned char *p;

	p = f32_readname(name, &sz);
	if (p == 0) {
		return -1;
	}
	if (sz < 200000) {					/* HZK16 至少 87*94*32 */
		return -2;
	}
	cn_font = p;
	cn_font_size = sz;
	desktop_refresh_all();
	return 0;
}

void cmd_fontinst(struct CONSOLE *cons, char *line)
{
	char name[16], s[80];
	int i = 0, rc;

	/* font            -> 查询
	 * font install F  -> 安装
	 */
	while (line[i] != 0 && line[i] != ' ') {
		i++;
	}
	while (line[i] == ' ') {
		i++;
	}
	if (line[i] == 0) {
		sprintf(s, "font: loaded=%d bytes, embedded glyphs=%d\n", cn_font_size, cn_embedded());
		cons_putstr0(cons, s);
		cons_putstr0(cons, "usage: font install HZK16.FNT\n");
		cons_newline(cons);
		return;
	}
	if (strncmp(line + i, "install ", 8) == 0) {
		p_name(line + i + 8, name);
		rc = font_install(name);
		if (rc == 0) {
			sprintf(s, "font installed: %s (%d bytes), desktop refreshed\n", name, cn_font_size);
		} else if (rc == -2) {
			sprintf(s, "font rejected: %s too small (need >=200000 bytes)\n", name);
		} else {
			sprintf(s, "font not found: %s\n", name);
		}
		cons_putstr0(cons, s);
		cons_newline(cons);
		return;
	}
	cons_putstr0(cons, "usage: font  |  font install FILE.FNT\n");
	cons_newline(cons);
	return;
}

/* ---------------- 安装软件：复制到 \APPS + 注册表登记 ---------------- */
int pkg_install(char *name, int *psize)
{
	char up[16];
	struct FAT32ENT ent, de;
	unsigned int root, dircl;
	unsigned char *p;
	int sz = 0;

	p_name(name, up);
	if (up[0] == 0) {
		return -1;
	}
	root = f32_root();
	if (f32_find_at(root, up, &ent) == 0) {
		return -2;						/* 源文件不存在 */
	}
	p = f32_read(&ent, &sz);
	if (p == 0) {
		return -3;
	}
	if (f32_find_at(root, "APPS", &de) == 0) {
		if (f32_mkdir_at(root, "APPS") != 0) {
			return -4;
		}
		if (f32_find_at(root, "APPS", &de) == 0) {
			return -4;
		}
	}
	dircl = de.cluster;
	if (f32_find_at(dircl, up, &ent) != 0) {
		f32_delete_at(dircl, up);
	}
	if (f32_create_at(dircl, up, (char *) p, (unsigned int) sz) != 0) {
		return -5;
	}
	{
		char key[20];
		int q;
		key[0] = 'a'; key[1] = 'p'; key[2] = 'p'; key[3] = '.';
		for (q = 0; up[q] != 0 && q < 15; q++) {
			key[4 + q] = up[q];
		}
		key[4 + q] = 0;
		reg_set(key, up);				/* 登记：app.<NAME> = <NAME> */
	}
	reg_save();
	if (psize != 0) {
		*psize = sz;
	}
	return 0;
}

void cmd_setup(struct CONSOLE *cons, char *rest)
{
	char s[96];
	int sz = 0, rc;

	rc = pkg_install(rest, &sz);
	if (rc == 0) {
		cons_putstr0(cons, "setup: installed ");
		p_name(rest, s);
		cons_putstr0(cons, s);
		sprintf(s, " -> \\APPS  (%d bytes), registered\n", sz);
		log_put("setup: app installed");
	} else if (rc == -2) {
		cons_putstr0(cons, "setup: source file not found.\n");
	} else if (rc == -4) {
		cons_putstr0(cons, "setup: cannot create \\APPS.\n");
	} else {
		sprintf(s, "setup: failed (%d)\n", rc);
		cons_putstr0(cons, s);
	}
	cons_newline(cons);
	return;
}

void cmd_apps(struct CONSOLE *cons)
{
	char s[64];
	int i, n = 0;

	cons_putstr0(cons, "installed applications (\\APPS):\n");
	for (i = 0; i < reg_count(); i++) {
		char *k = reg_key(i);
		if (k[0] == 'a' && k[1] == 'p' && k[2] == 'p' && k[3] == '.') {
			sprintf(s, "  %-12s -> APPS\\%s\n", k + 4, reg_val(i));
			cons_putstr0(cons, s);
			n++;
		}
	}
	sprintf(s, "%d application(s)\n", n);
	cons_putstr0(cons, s);
	cons_newline(cons);
	return;
}

/* ---------------- 系统更新：应用 UPDATE.PKG ----------------
 * 格式：'MUPK' + count(4LE) + [name[12] + size(4LE) + data]...
 */
int pkg_update(int *papplied, int *pbytes)
{
	unsigned char *p;
	int sz = 0, n, i, off, cnt = 0, tot = 0, s;
	char name[13];

	p = f32_readname(PKG_NAME, &sz);
	if (p == 0 || sz < PKG_HDR) {
		return -1;
	}
	if (p[0] != 'M' || p[1] != 'U' || p[2] != 'P' || p[3] != 'K') {
		return -2;
	}
	n = p[4] | (p[5] << 8) | (p[6] << 16) | ((unsigned int) p[7] << 24);
	off = PKG_HDR;
	for (i = 0; i < n; i++) {
		if (off + PKG_ENT > sz) {
			break;
		}
		for (s = 0; s < 12; s++) {
			name[s] = p[off + s];
		}
		name[12] = 0;
		s = p[off + 12] | (p[off + 13] << 8) | (p[off + 14] << 16) | ((unsigned int) p[off + 15] << 24);
		off += PKG_ENT;
		if (s < 0 || off + s > sz) {
			break;
		}
		if (f32_find(name) != 0) {
			f32_delete(name);
		}
		if (f32_create(name, (char *) (p + off), (unsigned int) s) == 0) {
			cnt++;
			tot += s;
		}
		off += s;
	}
	if (papplied != 0) {
		*papplied = cnt;
	}
	if (pbytes != 0) {
		*pbytes = tot;
	}
	reg_set("sys.updated", "1");
	reg_save();
	return 0;
}

void cmd_update(struct CONSOLE *cons)
{
	char s[96];
	int rc, n = 0, b = 0;

	cons_putstr0(cons, "checking UPDATE.PKG ...\n");
	rc = pkg_update(&n, &b);
	if (rc == 0) {
		sprintf(s, "update applied: %d file(s), %d bytes.  Reboot to finish.\n", n, b);
		cons_putstr0(cons, s);
		log_put("update applied");
	} else if (rc == -1) {
		cons_putstr0(cons, "no UPDATE.PKG on disk.\n");
	} else {
		cons_putstr0(cons, "UPDATE.PKG is corrupt (bad header).\n");
	}
	cons_newline(cons);
	return;
}

/* 供 assoc.c 的 "FONT" 关联使用 */
int font_install_prog(char *name)
{
	return font_install(name);
}

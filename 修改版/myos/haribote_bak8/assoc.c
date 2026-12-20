/* assoc.c : 文件关联（注册表 assoc.<EXT> = 处理程序）+ open 命令 */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

struct ASSOC_DEF {
	char *ext;
	char *prog;
};

/* 内置默认关联，可被注册表 assoc.<EXT> 覆盖 */
static struct ASSOC_DEF assoc_def[] = {
	{ "TXT", "VIEW" },
	{ "LOG", "VIEW" },
	{ "INI", "VIEW" },
	{ "BAT", "VIEW" },
	{ "CSV", "VIEW" },
	{ "BMP", "IMG"  },
	{ "JPG", "IMG"  },
	{ "JPE", "IMG"  },
	{ "WAV", "PLAY" },
	{ "EXE", "RUN"  },
	{ "HRB", "RUN"  },
	{ "FNT", "FONT" },
	{ "DLL", "INFO" }
};
#define ASSOC_N		(int) (sizeof(assoc_def) / sizeof(assoc_def[0]))

static int a_upper(int c)
{
	if (c >= 'a' && c <= 'z') {
		return c - 32;
	}
	return c;
}

/* 取扩展名（大写，不带点）；没有扩展名返回 0 */
static int assoc_ext(char *name, char *ext)
{
	int i, k = -1;

	for (i = 0; name[i] != 0 && i < 40; i++) {
		if (name[i] == '.') {
			k = i;
		}
	}
	if (k < 0 || name[k + 1] == 0) {
		ext[0] = 0;
		return 0;
	}
	k++;
	for (i = 0; i < 4 && name[k + i] != 0; i++) {
		ext[i] = a_upper(name[k + i]);
	}
	ext[i] = 0;
	return 1;
}

/* 查关联：注册表优先，其次内置表；都没有返回 "ASK" */
char *assoc_prog(char *name)
{
	char ext[6], key[24], *v;
	int i;

	if (assoc_ext(name, ext) == 0) {
		return "ASK";
	}
	key[0] = 'a'; key[1] = 's'; key[2] = 's'; key[3] = 'o'; key[4] = 'c'; key[5] = '.';
	for (i = 0; i < 4 && ext[i] != 0; i++) {
		key[6 + i] = ext[i];
	}
	key[6 + i] = 0;
	v = reg_get(key);
	if (v != 0 && v[0] != 0) {
		return v;
	}
	for (i = 0; i < ASSOC_N; i++) {
		if (strcmp(ext, assoc_def[i].ext) == 0) {
			return assoc_def[i].prog;
		}
	}
	return "ASK";
}

/* 按关联启动文件；返回 0 成功 */
int assoc_open(struct CONSOLE *cons, char *name)
{
	char *prog = assoc_prog(name);
	int sz = 0;
	unsigned char *p;

	if (strcmp(prog, "VIEW") == 0) {
		ui_open_view(name);
		return 0;
	}
	if (strcmp(prog, "IMG") == 0) {
		ui_open_image(name);
		return 0;
	}
	if (strcmp(prog, "PLAY") == 0) {
		p = f32_readname(name, &sz);
		if (p == 0) {
			return -1;
		}
		sound_play_wav(p, sz, 0, 0);
		return 0;
	}
	if (strcmp(prog, "RUN") == 0) {
		return cmd_exe(cons, name) ? 0 : -1;
	}
	if (strcmp(prog, "FONT") == 0) {
		return font_install(name);
	}
	if (strcmp(prog, "INFO") == 0) {
		cons_putstr0(cons, "DLL - run a program that imports it.\n");
		return 0;
	}
	return -2;
}

void cmd_assoc(struct CONSOLE *cons, char *line)
{
	char ext[6], key[24], *v, s[64];
	int i, k;

	if (strcmp(line, "assoc") == 0) {
		cons_putstr0(cons, "EXT  -> PROGRAM  (registry overrides shown with *)\n");
		for (i = 0; i < ASSOC_N; i++) {
			key[0] = 'a'; key[1] = 's'; key[2] = 's'; key[3] = 'o'; key[4] = 'c'; key[5] = '.';
			for (k = 0; k < 3 && assoc_def[i].ext[k] != 0; k++) {
				key[6 + k] = assoc_def[i].ext[k];
			}
			key[6 + k] = 0;
			v = reg_get(key);
			sprintf(s, "%-4s -> %-6s %s\n", assoc_def[i].ext,
					(v != 0 && v[0] != 0) ? v : assoc_def[i].prog,
					(v != 0 && v[0] != 0) ? "*" : "");
			cons_putstr0(cons, s);
		}
		cons_newline(cons);
		return;
	}
	/* assoc .EXT=PROG 或 assoc EXT=PROG */
	i = 6;
	while (line[i] == ' ') {
		i++;
	}
	if (line[i] == '.') {
		i++;
	}
	k = 0;
	while (line[i] != 0 && line[i] != '=' && k < 4) {
		ext[k++] = a_upper(line[i++]);
	}
	ext[k] = 0;
	if (ext[0] == 0) {
		cons_putstr0(cons, "usage: assoc  |  assoc .TXT=VIEW\n");
		cons_newline(cons);
		return;
	}
	if (line[i] != '=') {
		sprintf(s, ".%s -> %s\n", ext, assoc_prog("X."));
		cons_putstr0(cons, s);
		cons_newline(cons);
		return;
	}
	i++;
	key[0] = 'a'; key[1] = 's'; key[2] = 's'; key[3] = 'o'; key[4] = 'c'; key[5] = '.';
	for (k = 0; ext[k] != 0; k++) {
		key[6 + k] = ext[k];
	}
	key[6 + k] = 0;
	reg_set(key, line + i);
	reg_save();
	sprintf(s, ".%s = %s (saved)\n", ext, line + i);
	cons_putstr0(cons, s);
	cons_newline(cons);
	return;
}

void cmd_open(struct CONSOLE *cons, char *name)
{
	char up[18], s[64];
	int i, rc;

	i = 0;
	while (name[i] == ' ') {
		i++;
	}
	name += i;
	for (i = 0; name[i] != 0 && i < 17; i++) {
		up[i] = a_upper(name[i]);
	}
	up[i] = 0;
	if (up[0] == 0) {
		cons_putstr0(cons, "usage: open FILE.TXT\n");
		cons_newline(cons);
		return;
	}
	sprintf(s, "open %s  ->  ", up);
	cons_putstr0(cons, s);
	cons_putstr0(cons, assoc_prog(up));
	cons_putstr0(cons, "\n");
	rc = assoc_open(cons, up);
	if (rc == -1) {
		cons_putstr0(cons, "file not found or program failed.\n");
	} else if (rc == -2) {
		cons_putstr0(cons, "no association.  set one: assoc .EXT=VIEW\n");
	}
	cons_newline(cons);
	return;
}

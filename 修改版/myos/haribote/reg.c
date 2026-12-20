/* MyOS 注册表
 *  - 键值对保存在 FAT32 根目录的 REG.DAT（纯文本：每行 key=value）
 *  - 内存里是一张表，reg_save() 时才落盘
 *  - 用途：语言 / 时区 / 分辨率 / 用户名 / 启动次数 等持久化设置
 */

#include "bootpack.h"

#define REG_MAX		40
#define REG_KL		20
#define REG_VL		48

struct REGENT {
	char key[REG_KL];
	char val[REG_VL];
};

static struct REGENT reg[REG_MAX];
static int reg_n = 0;
static char reg_buf[4096];

static int rlen(char *s)
{
	int i = 0;
	while (s[i] != 0) {
		i++;
	}
	return i;
}

static void rcpy(char *d, char *s, int max)
{
	int i;
	for (i = 0; i < max - 1 && s[i] != 0; i++) {
		d[i] = s[i];
	}
	d[i] = 0;
	return;
}

static int rcmp(char *a, char *b)
{
	int i = 0;
	while (a[i] != 0 && a[i] == b[i]) {
		i++;
	}
	return (int) (unsigned char) a[i] - (int) (unsigned char) b[i];
}

static int rfind(char *key)
{
	int i;
	for (i = 0; i < reg_n; i++) {
		if (rcmp(reg[i].key, key) == 0) {
			return i;
		}
	}
	return -1;
}

char *reg_get(char *key)
{
	int i = rfind(key);
	if (i < 0) {
		return 0;
	}
	return reg[i].val;
}

int reg_geti(char *key, int def)
{
	char *v = reg_get(key);
	int n = 0, i = 0;

	if (v == 0) {
		return def;
	}
	while (v[i] == ' ') {
		i++;
	}
	while ('0' <= v[i] && v[i] <= '9') {
		n = n * 10 + (v[i] - '0');
		i++;
	}
	return n;
}

int reg_set(char *key, char *val)
{
	int i = rfind(key);

	if (i < 0) {
		if (reg_n >= REG_MAX) {
			return -1;
		}
		i = reg_n;
		rcpy(reg[i].key, key, REG_KL);
		reg_n++;
	}
	rcpy(reg[i].val, val, REG_VL);
	return 0;
}

int reg_count(void)
{
	return reg_n;
}

char *reg_key(int i)
{
	if (i < 0 || i >= reg_n) {
		return "";
	}
	return reg[i].key;
}

char *reg_val(int i)
{
	if (i < 0 || i >= reg_n) {
		return "";
	}
	return reg[i].val;
}

/* 展开值里的 %KEY% 占位：替换为注册表中 KEY 的当前值；未命中则保留原样 */
void reg_expand(char *src, char *dst, int max)
{
	int i = 0, o = 0, j, k;
	char key[REG_KL];
	char *v;
	if (dst == 0 || max <= 0) { return; }
	while (src[i] != 0 && o < max - 1) {
		if (src[i] == '%') {
			k = i + 1; j = 0;
			while (src[k] != 0 && src[k] != '%' && j < REG_KL - 1) {
				key[j++] = src[k++];
			}
			key[j] = 0;
			if (src[k] == '%' && j > 0) {
				v = reg_get(key);
				if (v != 0) {
					while (*v != 0 && o < max - 1) { dst[o++] = *v++; }
				}
				i = k + 1;
				continue;
			}
		}
		dst[o++] = src[i++];
	}
	dst[o] = 0;
	return;
}

/* 整张表写成 REG.DAT */
int reg_save(void)
{
	int i, n = 0, k, l;

	if (f32_ready() == 0) {
		return -1;
	}
	for (i = 0; i < reg_n; i++) {
		l = rlen(reg[i].key);
		if (n + l + rlen(reg[i].val) + 3 >= 4000) {
			break;
		}
		for (k = 0; k < l; k++) {
			reg_buf[n++] = reg[i].key[k];
		}
		reg_buf[n++] = '=';
		l = rlen(reg[i].val);
		for (k = 0; k < l; k++) {
			reg_buf[n++] = reg[i].val[k];
		}
		reg_buf[n++] = 0x0a;
	}
	if (f32_find("REG.DAT") != 0) {
		f32_delete("REG.DAT");
	}
	if (f32_create("REG.DAT", reg_buf, (unsigned int) n) != 0) {
		return -1;
	}
	return 0;
}

/* 启动时加载：读 REG.DAT -> 内存表；没有就写一份缺省值 */
void reg_init(void)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *p = 0;
	int size = 0, i, k, alloc;
	char key[REG_KL], val[REG_VL], t[12];

	reg_n = 0;
	if (f32_ready() != 0) {
		p = f32_readname("REG.DAT", &size);
	}
	if (p != 0) {
		i = 0;
		while (i < size) {
			k = 0;
			while (i < size && p[i] != '\n' && p[i] != '=' && k < REG_KL - 1) {
				key[k++] = p[i++];
			}
			key[k] = 0;
			if (i < size && p[i] == '=') {
				i++;
				k = 0;
				while (i < size && p[i] != '\n' && k < REG_VL - 1) {
					val[k++] = p[i++];
				}
				val[k] = 0;
				if (key[0] != 0 && reg_n < REG_MAX) {
					rcpy(reg[reg_n].key, key, REG_KL);
					rcpy(reg[reg_n].val, val, REG_VL);
					reg_n++;
				}
			}
			while (i < size && p[i] != '\n') {
				i++;
			}
			if (i < size) {
				i++;
			}
		}
		alloc = (int) ((size + 4095) & 0xfffff000);
		if (alloc == 0) {
			alloc = 4096;
		}
		memman_free_4k(memman, (int) p, alloc);
	}

	/* 缺省值 */
	if (reg_get("SYS.USER") == 0) reg_set("SYS.USER", "user");
	if (reg_get("SYS.HOST") == 0) reg_set("SYS.HOST", "MyOS-PC");
	if (reg_get("SYS.LANG") == 0) reg_set("SYS.LANG", "0");
	if (reg_get("SYS.TZ") == 0) reg_set("SYS.TZ", "0");
	if (reg_get("SYS.RES") == 0) reg_set("SYS.RES", "1024x768");
	if (reg_get("SYS.VER") == 0) reg_set("SYS.VER", "8.0");
	if (reg_get("SYS.BUILD") == 0) reg_set("SYS.BUILD", "2026-12-18");
	/* 全局变量：控制台 PATH 搜索目录（对应 c:\system，含其子目录） */
	if (reg_get("systempath") == 0) reg_set("systempath", "SYSTEM");

	/* 启动次数 +1 */
	i = reg_geti("SYS.BOOT", 0) + 1;
	k = 0;
	if (i >= 100) {
		t[k++] = '0' + (i / 100) % 10;
	}
	if (i >= 10) {
		t[k++] = '0' + (i / 10) % 10;
	}
	t[k++] = '0' + i % 10;
	t[k] = 0;
	reg_set("SYS.BOOT", t);
	reg_save();
	return;
}

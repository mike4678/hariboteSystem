/* log.c : 系统日志 + 内存转储 */
#include "bootpack.h"

#define LOG_FILE	"LOG.TXT"
#define LOG_MAX		(8 * 1024)

static int lg_slen(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

/* 追加一行到 LOG.TXT（FAT32 没有 append，读出来重写） */
int log_put(char *s)
{
	unsigned char *old;
	char *nb;
	int sz = 0, n, ln, total, i;

	old = f32_readname(LOG_FILE, &sz);
	if (sz > LOG_MAX) {
		sz = LOG_MAX;
	}
	ln = lg_slen(s);
	total = sz + ln + 2;
	nb = (char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, total);
	if (nb == 0) {
		return -1;
	}
	for (i = 0; i < sz; i++) {
		nb[i] = (char) old[i];
	}
	if (sz > 0 && nb[sz - 1] != '\n') {
		nb[sz++] = '\n';
	}
	for (i = 0; i < ln; i++) {
		nb[sz + i] = s[i];
	}
	sz += ln;
	nb[sz++] = '\n';

	f32_delete(LOG_FILE);
	n = f32_create(LOG_FILE, nb, sz);
	/* 简化：不归还临时缓冲（每次最多几 KB，日志写入次数有限） */
	(void) total;
	return n;
}

/* 把前 n KB 内存写到 CRASH.DMP（模拟蓝屏内存转储） */
int log_dump(int kb)
{
	unsigned char *p;
	int sz;

	if (kb <= 0 || kb > 16384) {
		kb = 4096;
	}
	sz = kb * 1024;
	p = (unsigned char *) 0x10000;
	f32_delete("CRASH.DMP");
	return f32_create("CRASH.DMP", (char *) p, sz);
}

/* 读日志到屏幕（返回内容指针，调用方释放） */
unsigned char *log_read(int *psz)
{
	return f32_readname(LOG_FILE, psz);
}

/* MyOS 系统信息层：CMOS 实时时钟 / 时区 / 界面语言 */

#include "bootpack.h"

int lang_cur = 0;

/* ---------------- 语言 ---------------- */
int lang_get(void)
{
	return lang_cur;
}

void lang_set(int l)
{
	if (l < 0) {
		l = 0;
	}
	if (l > 1) {
		l = 1;
	}
	lang_cur = l;
	return;
}

/* ---------------- CMOS RTC ---------------- */

#define CMOS_ADDR	0x70
#define CMOS_DATA	0x71

static int cmos_read(int reg)
{
	io_out8(CMOS_ADDR, reg);
	return io_in8(CMOS_DATA);
}

static int bcd2bin(int v)
{
	return (v & 0x0f) + (v >> 4) * 10;
}

/* 读主板时钟（不处理时区），返回 0 成功 */
int rtc_read(struct DATETIME *dt)
{
	int i, stb, s, mi, h, d, mo, y, wd;

	for (i = 0; i < 100000; i++) {
		if ((cmos_read(0x0a) & 0x80) == 0) {
			break;
		}
	}
	stb = cmos_read(0x0b);
	s  = cmos_read(0x00);
	mi = cmos_read(0x02);
	h  = cmos_read(0x04);
	wd = cmos_read(0x06);
	d  = cmos_read(0x07);
	mo = cmos_read(0x08);
	y  = cmos_read(0x09);

	if ((stb & 0x04) == 0) {		/* BCD */
		s  = bcd2bin(s);
		mi = bcd2bin(mi);
		h  = bcd2bin(h & 0x7f) + ((h & 0x80) != 0 ? 12 : 0);
		d  = bcd2bin(d);
		mo = bcd2bin(mo);
		y  = bcd2bin(y);
		wd = bcd2bin(wd);
	} else if ((stb & 0x02) == 0) {	/* 12 小时制 */
		if ((h & 0x80) != 0) {
			h = (h & 0x7f) + 12;
		}
	}
	if (h >= 24) {
		h = h % 24;
	}
	if (y < 70) {
		y += 2000;
	} else if (y < 100) {
		y += 1900;
	}
	if (mo < 1 || mo > 12 || d < 1 || d > 31) {
		return -1;
	}
	dt->y = y;
	dt->mo = mo;
	dt->d = d;
	dt->h = h;
	dt->mi = mi;
	dt->s = s;
	dt->wd = (wd + 6) % 7;		/* CMOS 1=周日 → 0=周日, 1=周一 ... 6=周六 */
	return 0;
}

/* ---------------- 时区 ---------------- */

static int tz_off[TZ_N] = { 480, 540, 600, 240, 180, 60, 0, -300, -480 };
static int tz_idx = 0;

int tz_count(void)
{
	return TZ_N;
}

int tz_get(void)
{
	return tz_idx;
}

void tz_set(int i)
{
	if (i < 0 || i >= TZ_N) {
		return;
	}
	tz_idx = i;
	return;
}

int tz_offset(int i)
{
	if (i < 0 || i >= TZ_N) {
		return 0;
	}
	return tz_off[i];
}

char *tz_name(int i)
{
	switch (i) {
	case 0: return L_TZ0;
	case 1: return L_TZ1;
	case 2: return L_TZ2;
	case 3: return L_TZ3;
	case 4: return L_TZ4;
	case 5: return L_TZ5;
	case 6: return L_TZ6;
	case 7: return L_TZ7;
	case 8: return L_TZ8;
	}
	return L_TZ0;
}

char *weekday_name(int wd)
{
	switch (wd) {
	case 0: return L_WD6;		/* 周日 */
	case 1: return L_WD0;
	case 2: return L_WD1;
	case 3: return L_WD2;
	case 4: return L_WD3;
	case 5: return L_WD4;
	case 6: return L_WD5;
	}
	return L_WD0;
}

static int days_in_month(int y, int mo)
{
	static int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (mo < 1 || mo > 12) {
		return 31;
	}
	if (mo == 2) {
		if ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0)) {
			return 29;
		}
	}
	return dm[mo - 1];
}

static void dt_normalize(struct DATETIME *dt)
{
	while (dt->mi >= 60) {
		dt->mi -= 60;
		dt->h++;
	}
	while (dt->mi < 0) {
		dt->mi += 60;
		dt->h--;
	}
	while (dt->h >= 24) {
		dt->h -= 24;
		dt->d++;
		dt->wd = (dt->wd + 1) % 7;
	}
	while (dt->h < 0) {
		dt->h += 24;
		dt->d--;
		dt->wd = (dt->wd + 6) % 7;
	}
	while (dt->d > days_in_month(dt->y, dt->mo)) {
		dt->d -= days_in_month(dt->y, dt->mo);
		dt->mo++;
		if (dt->mo > 12) {
			dt->mo = 1;
			dt->y++;
		}
	}
	while (dt->d < 1) {
		dt->mo--;
		if (dt->mo < 1) {
			dt->mo = 12;
			dt->y--;
		}
		dt->d += days_in_month(dt->y, dt->mo);
	}
	return;
}

/* 主板时钟当作 UTC+8（QEMU -localtime），换算到当前时区 */
void time_now(struct DATETIME *dt)
{
	struct DATETIME r;
	int diff;

	if (rtc_read(&r) != 0) {
		r.y = 2026; r.mo = 1; r.d = 1;
		r.h = 0; r.mi = 0; r.s = 0; r.wd = 4;
	}
	diff = tz_off[tz_idx] - 480;
	r.mi += diff;
	dt_normalize(&r);
	*dt = r;
	return;
}

/* "2026-12-18" */
void dt_date_str(struct DATETIME *dt, char *s)
{
	s[0] = '0' + (dt->y / 1000) % 10;
	s[1] = '0' + (dt->y / 100) % 10;
	s[2] = '0' + (dt->y / 10) % 10;
	s[3] = '0' + dt->y % 10;
	s[4] = '-';
	s[5] = '0' + dt->mo / 10;
	s[6] = '0' + dt->mo % 10;
	s[7] = '-';
	s[8] = '0' + dt->d / 10;
	s[9] = '0' + dt->d % 10;
	s[10] = 0;
	return;
}

/* "09:05:30" */
void dt_time_str(struct DATETIME *dt, char *s)
{
	s[0] = '0' + dt->h / 10;
	s[1] = '0' + dt->h % 10;
	s[2] = ':';
	s[3] = '0' + dt->mi / 10;
	s[4] = '0' + dt->mi % 10;
	s[5] = ':';
	s[6] = '0' + dt->s / 10;
	s[7] = '0' + dt->s % 10;
	s[8] = 0;
	return;
}

/* ---------------- CPUID:x86-64 ????? / ?? / ??? ---------------- */
void cpu_id32(unsigned int leaf, unsigned int *out);

int cpu_longmode(void)
{
	unsigned int r[4];

	cpu_id32(0x80000000, r);
	if (r[0] < 0x80000001) {
		return 0;
	}
	cpu_id32(0x80000001, r);
	if ((r[3] & 0x20000000) != 0) {			/* EDX bit29 = LM */
		return 1;
	}
	return 0;
}

int cpu_nx(void)
{
	unsigned int r[4];

	cpu_id32(0x80000000, r);
	if (r[0] < 0x80000001) {
		return 0;
	}
	cpu_id32(0x80000001, r);
	if ((r[3] & 0x00100000) != 0) {			/* EDX bit20 = NX */
		return 1;
	}
	return 0;
}

void cpu_vendor(char *out)
{
	unsigned int r[4];

	cpu_id32(0, r);
	memcpy(out, &r[1], 4);
	memcpy(out + 4, &r[3], 4);
	memcpy(out + 8, &r[2], 4);
	out[12] = 0;
	return;
}

void cpu_brand(char *out)
{
	unsigned int r[4];
	char buf[52];
	int i, k, n;

	cpu_id32(0x80000000, r);
	if (r[0] < 0x80000004) {
		out[0] = 0;
		return;
	}
	for (i = 0; i < 3; i++) {
		cpu_id32(0x80000002 + i, r);
		memcpy(buf + i * 16, r, 16);
	}
	buf[48] = 0;
	k = 0;
	while (k < 48 && buf[k] == ' ') {
		k++;
	}
	n = 0;
	for (i = k; i < 48 && buf[i] != 0; i++) {
		out[n] = buf[i];
		n++;
	}
	while (n > 0 && out[n - 1] == ' ') {
		n--;
	}
	out[n] = 0;
	return;
}
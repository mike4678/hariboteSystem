/* ntp.c : SNTP 客户端 + CMOS RTC 写回（系统时间与时钟服务器同步） */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define NTP_SRC_PORT	12345
#define NTP_DST_PORT	123
#define NTP_EPOCH_DIFF	2208988800U		/* 1900-01-01 -> 1970-01-01 */

static int ntp_got = 0;
static unsigned int ntp_sec = 0;			/* NTP 秒（1900 起，UTC） */

static unsigned int be32(unsigned char *p)
{
	return ((unsigned int) p[0] << 24) | ((unsigned int) p[1] << 16) |
			((unsigned int) p[2] << 8) | (unsigned int) p[3];
}

/* 收到服务器应答（由 net.c 的 udp_input 调用） */
void ntp_input(unsigned char *p, int len)
{
	unsigned int mode;

	if (len < 48) {
		return;
	}
	mode = p[0] & 0x07;
	if (mode != 4 && mode != 5) {			/* server / broadcast */
		return;
	}
	if (p[1] == 0) {						/* kiss-o'-death / 未同步 */
		return;
	}
	ntp_sec = be32(p + 40);					/* transmit timestamp */
	ntp_got = 1;
	return;
}

/* 天数 -> 年月日（Howard Hinnant 算法） */
static void civil_from_days(int z, int *py, int *pm, int *pd)
{
	int era, y, m, d;
	unsigned doe, yoe, doy, mp;

	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = (unsigned) (z - era * 146097);
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = (int) yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = (int) (doy - (153 * mp + 2) / 5 + 1);
	m = (int) mp + (mp < 10 ? 3 : -9);
	*py = y + (m <= 2);
	*pm = m;
	*pd = d;
	return;
}

static void unix_to_dt(unsigned int unix, struct DATETIME *dt)
{
	int days, y, mo, d;
	unsigned int sod;

	days = (int) (unix / 86400U);
	sod = unix % 86400U;
	civil_from_days(days, &y, &mo, &d);
	dt->y = y;
	dt->mo = mo;
	dt->d = d;
	dt->h = sod / 3600;
	dt->mi = (sod / 60) % 60;
	dt->s = sod % 60;
	dt->wd = (days + 4) % 7;				/* 0=周日 */
	if (dt->wd < 0) {
		dt->wd += 7;
	}
	return;
}

static void dt_add_min(struct DATETIME *dt, int mins)
{
	int h;

	h = dt->h * 60 + dt->mi + mins;
	while (h >= 1440) {
		h -= 1440;
		dt->d++;
	}
	if (h >= 0) {
		dt->h = h / 60;
		dt->mi = h % 60;
	}
	return;
}
/* ---------------- CMOS RTC 写回 ---------------- */
static int cmos_rd(int reg)
{
	io_out8(0x70, reg);
	return io_in8(0x71);
}

static void cmos_wr(int reg, int v)
{
	io_out8(0x70, reg);
	io_out8(0x71, v);
}

static int to_bcd(int v)
{
	return ((v / 10) << 4) | (v % 10);
}

/* 把 dt 写进主板时钟（保持原有的 BCD/二进制模式） */
void rtc_write(struct DATETIME *dt)
{
	int b, bcd;

	b = cmos_rd(0x0b);
	bcd = ((b & 0x04) == 0);
	cmos_wr(0x0b, b | 0x80);				/* SET = 1，停止走时 */
	cmos_wr(0x00, bcd ? to_bcd(dt->s) : dt->s);
	cmos_wr(0x02, bcd ? to_bcd(dt->mi) : dt->mi);
	cmos_wr(0x04, bcd ? to_bcd(dt->h) : dt->h);
	cmos_wr(0x07, bcd ? to_bcd(dt->d) : dt->d);
	cmos_wr(0x08, bcd ? to_bcd(dt->mo) : dt->mo);
	cmos_wr(0x09, bcd ? to_bcd(dt->y % 100) : (dt->y % 100));
	cmos_wr(0x06, dt->wd + 1);				/* CMOS 1=周日 */
	cmos_wr(0x0b, b & 0x7f);				/* SET = 0 */
	return;
}

/* ---------------- 同步主流程 ----------------
 * 返回 0 成功；-1 网卡没起来；-2 ARP 失败；-3 超时无应答
 * 主板时钟按“UTC+8”存放（与 sys.c 的 time_now 约定一致），
 * 所以把 NTP 的 UTC 加 8 小时再写回。
 */
int ntp_sync(unsigned int ip, int port, int timeout_ms, struct DATETIME *pout)
{
	unsigned char pkt[48];
	int i, t0;
	unsigned int unix;
	struct DATETIME dt;

	if (net_ready == 0) {
		return -1;
	}
	if (net_arp(ip, 800) == 0) {
		return -2;
	}
	for (i = 0; i < 48; i++) {
		pkt[i] = 0;
	}
	pkt[0] = 0x1b;							/* LI=0 VN=3 Mode=3(client) */
	pkt[40] = 0x4d;							/* 随便一个非零 orig 时间戳 */
	pkt[41] = 0x59;
	ntp_got = 0;
	if (port <= 0) {
		port = NTP_DST_PORT;
	}
	if (net_udp_send(ip, NTP_SRC_PORT, port, pkt, 48) == 0) {
		return -2;
	}
	t0 = tick10_get();
	while (tick10_get() - t0 < timeout_ms) {
		net_service();
		if (ntp_got != 0) {
			break;
		}
	}
	if (ntp_got == 0) {
		return -3;
	}
	unix = ntp_sec - NTP_EPOCH_DIFF;
	unix_to_dt(unix + 480 * 60, &dt);		/* UTC -> UTC+8 (CST) */
	rtc_write(&dt);
	if (pout != 0) {
		*pout = dt;
	}
	return 0;
}

/* console: timesync [SERVER|IP] */
void cmd_timesync(struct CONSOLE *cons, char *line)
{
	char host[32], s[120], d1[12], t1[10], d2[12], t2[10];
	struct DATETIME before, after;
	unsigned int ip = 0;
	int i = 8, k = 0, rc, port = 0;

	while (line[i] == ' ') {
		i++;
	}
	while (line[i] != 0 && line[i] != ' ' && k < 31) {
		host[k++] = line[i++];
	}
	host[k] = 0;
	if (line[i] == ' ') {
		while (line[i] == ' ') {
			i++;
		}
		while (line[i] >= '0' && line[i] <= '9') {
			port = port * 10 + (line[i] - '0');
			i++;
		}
	}
	if (net_ready == 0) {
		cons_putstr0(cons, "timesync: network is not up (run dhcp first).\n");
		cons_newline(cons);
		return;
	}
	if (host[0] == 0) {
		ip = net_gw;						/* 默认用网关（QEMU 里就是宿主机） */
	} else {
		ip = net_parse_ip(host);
		if (ip == 0 && net_resolve(host, &ip) == 0) {
			cons_putstr0(cons, "timesync: cannot resolve server name.\n");
			cons_newline(cons);
			return;
		}
	}
	rtc_read(&before);
	dt_date_str(&before, d1);
	dt_time_str(&before, t1);
	sprintf(s, "timesync: server %s , before %s %s ...\n", host[0] ? host : "(gateway)", d1, t1);
	cons_putstr0(cons, s);
	rc = ntp_sync(ip, port, 4000, &after);
	if (rc != 0) {
		if (rc == -1) {
			cons_putstr0(cons, "timesync: nic not ready.\n");
		} else if (rc == -2) {
			cons_putstr0(cons, "timesync: no arp reply from server.\n");
		} else {
			cons_putstr0(cons, "timesync: no reply (timeout).\n");
		}
		cons_newline(cons);
		return;
	}
	dt_date_str(&after, d2);
	dt_time_str(&after, t2);
	sprintf(s, "timesync: OK, RTC set to %s %s (UTC+8)\n", d2, t2);
	cons_putstr0(cons, s);
	timebar_draw();
	cmd_time(cons);
	cons_newline(cons);
	return;
}

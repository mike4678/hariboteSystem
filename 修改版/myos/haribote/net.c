/* MyOS 4.1  网络：RTL8139 驱动 + ARP / IPv4 / ICMP / UDP / TCP + DHCP / DNS / HTTP */

#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define NET_RSIZE	(8192 + 16)		/* RTL8139 8K 接收环 */
#define NET_MAXPK	1600

/* ---------------- 状态 ---------------- */
int net_ready;					/* 1 = 网卡已就绪 */
int net_dhcp_ok;				/* 1 = DHCP 拿到地址 */
static unsigned short nio;		/* RTL8139 I/O 基址 */
unsigned char net_mac[6];
unsigned int net_ip, net_mask, net_gw, net_dns;
unsigned int net_tx_pk, net_rx_pk, net_tx_by, net_rx_by;

static unsigned char *rxbuf;	/* 接收环（物理连续） */
static unsigned char *txbuf;	/* 发送缓冲（4 字节对齐，TSAD 用） */
static unsigned int rx_pos;
static unsigned int arp_ip;
static unsigned char arp_mac[6];
static int arp_ok;
static unsigned int net_seed = 0x1234abcd;
static int in_service;
static int tx_dbg;
static int tx_desc;				/* 发送描述符轮转 0..3 */
static int rx_dbg;

/* TCP 会话 */
struct TCPCONN {
	unsigned int sport, dport, peer;
	unsigned int seq, ack;
	int state;					/* 0 空闲 1 SYN 已发 2 已连接 3 结束 */
	unsigned char *buf;
	int len, max;
};
static struct TCPCONN tcp_c[2];
static struct TCPCONN *tc = &tcp_c[0];

/* 每连接常驻接收缓冲。net_service() 在主循环/其它任务里也会被调用，响应完全可能在
 * 两次 tcp_read() 之间到达；以前 tc->buf 只挂在 tcp_read 内部，其余时刻到达的数据被
 * 静默丢掉、而 ACK 还前进了，服务器认为已送达不再重传——这正是 SMB 随机"发出去没回音"
 * 的根因。改成常驻缓冲后，数据先落在环里，tcp_read 再取走。 */
#define TCP_RB_SIZE	8300
static unsigned char tcp_rb[2][TCP_RB_SIZE];

#define tcp_sport (tc->sport)
#define tcp_dport (tc->dport)
#define tcp_peer  (tc->peer)
#define tcp_seq   (tc->seq)
#define tcp_ack   (tc->ack)
#define tcp_state (tc->state)
#define tcp_buf   (tc->buf)
#define tcp_len   (tc->len)
#define tcp_max   (tc->max)

/* DNS */
static unsigned int dns_id;
static int dns_state;			/* 0 等 1 成功 -1 失败 */
static unsigned int dns_res;

/* ICMP */
static int icmp_state;			/* 0 等 1 收到 */

/* ---------------- 串口调试（QEMU -serial） ---------------- */
void serial_init(void)
{
	io_out8(0x3f9, 0x00);
	io_out8(0x3fb, 0x80);
	io_out8(0x3f8, 0x01);
	io_out8(0x3f9, 0x00);
	io_out8(0x3fb, 0x03);
	io_out8(0x3fa, 0xc7);
	io_out8(0x3fc, 0x03);
	return;
}

static void ser_ch(char c)
{
	int t;
	for (t = 0; t < 10000; t++) {
		if ((io_in8(0x3fd) & 0x20) != 0) {
			break;
		}
	}
	io_out8(0x3f8, c);
	return;
}

void ndbg(char *s)
{
	while (*s != 0) {
		if (*s == '\n') {
			ser_ch('\r');
		}
		ser_ch(*s++);
	}
	return;
}

static void ndbg_ip(char *tag, unsigned int ip)
{
	char s[24];
	ndbg(tag);
	sprintf(s, "%d.%d.%d.%d", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
	ndbg(s);
	return;
}

/* ---------------- 工具 ---------------- */
static unsigned int be16(unsigned char *p)
{
	return ((unsigned int) p[0] << 8) | p[1];
}

static unsigned int be32(unsigned char *p)
{
	return ((unsigned int) p[0] << 24) | ((unsigned int) p[1] << 16) |
		((unsigned int) p[2] << 8) | p[3];
}

static void put16(unsigned char *p, unsigned int v)
{
	p[0] = v >> 8;
	p[1] = v & 255;
	return;
}

static void put32(unsigned char *p, unsigned int v)
{
	p[0] = (v >> 24) & 255;
	p[1] = (v >> 16) & 255;
	p[2] = (v >> 8) & 255;
	p[3] = v & 255;
	return;
}

static unsigned int rnd(void)
{
	net_seed = net_seed * 1103515245 + 12345;
	return (net_seed >> 16) & 0x7fff;
}

static unsigned int ck_add(unsigned char *p, int len, unsigned int sum)
{
	int i;
	for (i = 0; i + 1 < len; i += 2) {
		sum += ((unsigned int) p[i] << 8) | p[i + 1];
	}
	if (i < len) {
		sum += (unsigned int) p[i] << 8;
	}
	return sum;
}

static unsigned int ck_fin(unsigned int sum)
{
	while ((sum >> 16) != 0) {
		sum = (sum & 0xffff) + (sum >> 16);
	}
	return (~sum) & 0xffff;
}

void net_ip_str(char *d, unsigned int ip)
{
	sprintf(d, "%d.%d.%d.%d", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
	return;
}

unsigned int net_parse_ip(char *s)
{
	unsigned int v = 0, n = 0;
	int i, part = 0;
	for (i = 0; ; i++) {
		if (s[i] >= '0' && s[i] <= '9') {
			v = v * 10 + (s[i] - '0');
			if (v > 255) {
				return 0;
			}
		} else if (s[i] == '.' || s[i] == 0) {
			if (part > 3) {
				return 0;
			}
			n |= v << (24 - part * 8);
			part++;
			v = 0;
			if (s[i] == 0) {
				break;
			}
		} else {
			return 0;
		}
	}
	if (part != 4) {
		return 0;
	}
	return n;
}

/* ---------------- PCI ---------------- */
static unsigned int pci_rd(int bus, int dev, int fn, int off)
{
	io_out32(0xcf8, 0x80000000 | (bus << 16) | (dev << 11) | (fn << 8) | (off & 0xfc));
	return (unsigned int) io_in32(0xcfc);
}

static void pci_wr(int bus, int dev, int fn, int off, unsigned int v)
{
	io_out32(0xcf8, 0x80000000 | (bus << 16) | (dev << 11) | (fn << 8) | (off & 0xfc));
	io_out32(0xcfc, v);
	return;
}

/* ---------------- RTL8139 ---------------- */
static int nic_reset(void)
{
	int t;
	io_out8(nio + 0x52, 0x00);		/* CONFIG1：上电 */
	io_out8(nio + 0x37, 0x10);		/* CR：软复位 */
	for (t = 0; t < 100000; t++) {
		if ((io_in8(nio + 0x37) & 0x10) == 0) {
			break;
		}
	}
	if (t >= 100000) {
		return 0;
	}
	return 1;
}

static int nic_send(unsigned char *buf, int len)
{
	int t, d, guard;
	unsigned int v = 0;

	if (net_ready == 0 || len <= 0 || len > 1792) {
		return 0;
	}
	if (len < 60) {							/* 以太网最小帧 */
		memset(buf + len, 0, 60 - len);
		len = 60;
	}
	/* QEMU 的 rtl8139 在发送完成后把 TSD 写成 OWN=1|TOK=1|长度，
	 * 而真硬件是 OWN=0|TOK=1。只按 OWN 判"忙"会误判成一直忙、
	 * 转 4 圈后又硬写进总线上的描述符，帧被悄悄丢掉——这就是发几帧后
	 * 网卡"没声音"的根因。这里 OWN=0 或 TOK=1 都算空闲。 */
	d = tx_desc & 3;
	for (guard = 0; guard < 8; guard++) {
		v = io_in32(nio + 0x10 + d * 4);
		if ((v & 0x8000) == 0 || (v & 0x2000) != 0) {
			break;
		}
		d = (d + 1) & 3;					/* 这个还在网卡手里，换下一个 */
	}
	memcpy(txbuf + d * 2048, buf, len);
	/* TCR 只在初始化时设一次；以前每帧写 0x03000700（高位是保留位），
	 * 连续大帧时行卡偶发不置 TOK、帧根本没发出去，别再动它。 */
	io_out32(nio + 0x20 + d * 4, (unsigned int) (txbuf + d * 2048));	/* TSAD */
	io_out32(nio + 0x10 + d * 4, (unsigned int) len);	/* OWN=0：交给网卡发送 */
	for (t = 0; t < 2000000; t++) {			/* 等发送完成 */
		v = io_in32(nio + 0x10 + d * 4);
		if ((v & 0x2000) != 0) {			/* TOK */
			break;
		}
		if ((v & 0x4000) != 0) {			/* TUN：发送被中断 */
			break;
		}
	}
	if ((v & 0x2000) == 0 && (v & 0x8000) != 0) {
		char s[64];
		sprintf(s, "tx no tok: tsd=%x len=%d\n", v, len);
		ndbg(s);
	}
	tx_desc = (d + 1) & 3;
	net_tx_pk++;
	net_tx_by += len;
	if (tx_dbg < 3) {
		char s[80];
		sprintf(s, "tx: ok d=%d len=%d tsd=%x\n", d, len, v);
		ndbg(s);
		tx_dbg++;
	}
	return 1;
}

/* ---------------- 协议栈前置声明 ---------------- */
static void net_handle(unsigned char *pkt, int len);
static void arp_input(unsigned char *p, int len);
static void ip_input(unsigned char *p, int len);
static void icmp_input(unsigned char *p, int len, unsigned int src);
static void udp_input(unsigned char *p, int len, unsigned int src);
static void tcp_input(unsigned char *p, int len, unsigned int src);
static void tcp_input2(unsigned char *p, int len, unsigned int src,
		unsigned int sport, unsigned int dport, unsigned int seq,
		unsigned int ack, unsigned int flags, unsigned int hlen);
void dhcp_input(unsigned char *p, int len);
void dns_input(unsigned char *p, int len);
static void dhcp_request(unsigned int server);
static void tcp_send_seg(unsigned int flags, unsigned int seq, unsigned int ack,
		unsigned char *data, int len);

static int eth_send(unsigned char *dst, unsigned int type, unsigned char *data, int len)
{
	unsigned char buf[NET_MAXPK];

	if (len + 14 > NET_MAXPK) {
		return 0;
	}
	memcpy(buf, dst, 6);
	memcpy(buf + 6, net_mac, 6);
	put16(buf + 12, type);
	memcpy(buf + 14, data, len);
	if (len + 14 < 60) {					/* 以太网最小帧 */
		memset(buf + 14 + len, 0, 60 - 14 - len);
		return nic_send(buf, 60);
	}
	return nic_send(buf, len + 14);
}

static void arp_request(unsigned int ip)
{
	unsigned char p[28];
	put16(p + 0, 1);
	put16(p + 2, 0x0800);
	p[4] = 6;
	p[5] = 4;
	put16(p + 6, 1);					/* request */
	memcpy(p + 8, net_mac, 6);
	put32(p + 14, net_ip);
	memset(p + 18, 0, 6);
	put32(p + 24, ip);
	eth_send((unsigned char *) "\xff\xff\xff\xff\xff\xff", 0x0806, p, 28);
	return;
}

/* 组 IP 包并发出；成功返回 1 */
static int ip_send(unsigned int dst, unsigned char proto, unsigned char *payload, int len)
{
	unsigned char pkt[NET_MAXPK];
	unsigned char mac[6];
	unsigned int sum;

	if (len + 20 > 1500) {
		return 0;
	}
	/* 目的 MAC */
	if (dst == 0xffffffffu) {						/* 广播（DHCP 用） */
		mac[0] = mac[1] = mac[2] = mac[3] = mac[4] = mac[5] = 0xff;
	} else if (net_ip != 0 && (dst & net_mask) == (net_ip & net_mask)) {
		if (dst == arp_ip && arp_ok != 0) {
			memcpy(mac, arp_mac, 6);
		} else {
			return -1;					/* 需要先 ARP */
		}
	} else {
		if (net_gw != 0 && net_gw == arp_ip && arp_ok != 0) {
			memcpy(mac, arp_mac, 6);
		} else {
			return -1;
		}
	}
	pkt[0] = 0x45;
	pkt[1] = 0x00;
	put16(pkt + 2, len + 20);
	put16(pkt + 4, (unsigned int) (rnd() & 0xffff));
	put16(pkt + 6, 0x0000);
	pkt[8] = 64;
	pkt[9] = proto;
	pkt[10] = 0;
	pkt[11] = 0;
	put32(pkt + 12, net_ip);
	put32(pkt + 16, dst);
	sum = ck_fin(ck_add(pkt, 20, 0));
	put16(pkt + 10, sum);
	memcpy(pkt + 20, payload, len);
	return eth_send(mac, 0x0800, pkt, len + 20);
}

static void icmp_send(unsigned int dst, unsigned char type, unsigned char code,
		unsigned int idseq, unsigned char *data, int dlen)
{
	unsigned char p[NET_MAXPK];
	unsigned int sum;

	memset(p, 0, 8);
	p[0] = type;
	p[1] = code;
	put16(p + 4, (idseq >> 16) & 0xffff);
	put16(p + 6, idseq & 0xffff);
	if (dlen > 0) {
		memcpy(p + 8, data, dlen);
	}
	sum = ck_fin(ck_add(p, 8 + dlen, 0));
	put16(p + 2, sum);
	ip_send(dst, 1, p, 8 + dlen);
	return;
}

/* ---------------- 接收 ---------------- */
/* 诊断：把网卡寄存器和接收环前 32 字节打出来 */
void net_diag(char *out, int max)
{
	int i, n = 0;
	char t[96];
	if (net_ready == 0) {
		return;
	}
	sprintf(t, "CR=%02x ISR=%04x IMR=%04x RCR=%08x RBSTART=%08x CAPR=%04x\n",
		io_in8(nio + 0x37), io_in16(nio + 0x3e), io_in16(nio + 0x3c),
		io_in32(nio + 0x44), io_in32(nio + 0x30), io_in16(nio + 0x38));
	for (i = 0; t[i] != 0 && n < max - 1; i++) {
		out[n++] = t[i];
	}
	sprintf(t, "rx_pos=%d rxbuf=%08x txbuf=%08x\n", rx_pos, (unsigned int) rxbuf, (unsigned int) txbuf);
	for (i = 0; t[i] != 0 && n < max - 1; i++) {
		out[n++] = t[i];
	}
	sprintf(t, "ring:");
	for (i = 0; t[i] != 0 && n < max - 1; i++) {
		out[n++] = t[i];
	}
	for (i = 0; i < 32 && n < max - 4; i++) {
		sprintf(t, " %02x", rxbuf[i]);
		out[n++] = t[1]; out[n++] = t[2]; out[n++] = t[3];
	}
	out[n] = 0;
	return;
}

void net_service(void)
{
	unsigned char pkt[NET_MAXPK];
	unsigned short st, len;
	unsigned int i, n;

	if (net_ready == 0 || in_service != 0) {
		return;
	}
	in_service = 1;
	for (n = 0; n < 32; n++) {					/* 一次最多处理 32 帧 */
		if ((io_in8(nio + 0x37) & 0x01) != 0) {	/* BUFE：环空 */
			break;
		}
		st = (unsigned short) (rxbuf[rx_pos] | (rxbuf[rx_pos + 1] << 8));
		len = (unsigned short) (rxbuf[rx_pos + 2] | (rxbuf[rx_pos + 3] << 8));
		if ((st & 0x01) == 0 || len < 8 || len > NET_RSIZE - 4) {
			/* 这不是合法帧：停下等待，不回卷指针 */
			break;
		}
		if (len - 4 <= NET_MAXPK) {
			for (i = 0; i < (unsigned int) (len - 4); i++) {
				pkt[i] = rxbuf[(rx_pos + 4 + i) % NET_RSIZE];
			}
			net_rx_pk++;
			net_rx_by += len - 4;
			net_handle(pkt, len - 4);
		}
		rx_pos = (rx_pos + len + 4 + 3) & ~3u;
		if (rx_pos >= NET_RSIZE) {
			rx_pos -= NET_RSIZE;
		}
		if (rx_pos + 4 > NET_RSIZE) {
			rx_pos = 0;					/* 帧头不能跨环端 */
		}
		/* CAPR 是环内偏移，必须落在 0..NET_RSIZE-1。回卷后 rx_pos 会小于 16，
		 * 老代码 (rx_pos-16)&0xffff 会写进 0xFFFF 附近，网卡据此认为"已读到环尾"，
		 * 从此不再产生接收——表现就是收发几轮后 RX 永久静默。这里夹到 0。 */
		{
			int capr = rx_pos - 16;
			if (capr < 0) {
				capr = 0;
			}
			io_out16(nio + 0x38, (unsigned short) capr);	/* CAPR */
		}
	}
	in_service = 0;
	return;
}

static void net_handle(unsigned char *pkt, int len)
{
	unsigned int type;

	if (len < 14) {
		return;
	}
	if (rx_dbg < 6) {
		char s[80];
		sprintf(s, "rx: len=%d type=%x dst=%x:%x\n", len, be16(pkt + 12), pkt[0], pkt[1]);
		ndbg(s);
		rx_dbg++;
	}
	if (pkt[0] != 0xff || pkt[1] != 0xff) {			/* 不是广播就看目的地址 */
		if (memcmp(pkt, net_mac, 6) != 0) {
			if (rx_dbg <= 8) {
				ndbg("rx: not for me\n");
				rx_dbg++;
			}
			return;
		}
	}
	type = be16(pkt + 12);
	if (type == 0x0806) {
		arp_input(pkt + 14, len - 14);
	} else if (type == 0x0800) {
		ip_input(pkt + 14, len - 14);
	}
	return;
}

static void arp_input(unsigned char *p, int len)
{
	unsigned int op, sip, tip;
	unsigned char smac[6];

	if (len < 28) {
		return;
	}
	op = be16(p + 6);
	sip = be32(p + 14);
	tip = be32(p + 24);
	memcpy(smac, p + 8, 6);
	if (op == 1 && tip == net_ip && net_ip != 0) {	/* 别人问我们：回 ARP */
		unsigned char r[28];
		put16(r + 0, 1);
		put16(r + 2, 0x0800);
		r[4] = 6;
		r[5] = 4;
		put16(r + 6, 2);
		memcpy(r + 8, net_mac, 6);
		put32(r + 14, net_ip);
		memcpy(r + 18, smac, 6);
		put32(r + 24, sip);
		eth_send(smac, 0x0806, r, 28);
	}
	if (op == 2 || op == 1) {						/* 记下对方的 MAC */
		if (sip == net_gw || sip == net_dns || arp_ok == 0 || sip == arp_ip) {
			arp_ip = sip;
			memcpy(arp_mac, smac, 6);
			arp_ok = 1;
		}
	}
	return;
}

static void ip_input(unsigned char *p, int len)
{
	unsigned int ihl, proto, src, dst, tot;

	unsigned int sum;

	if (len < 20) {
		return;
	}
	if ((p[0] >> 4) != 4) {
		return;
	}
	ihl = (p[0] & 0x0f) * 4;
	if (ihl < 20 || ihl > (unsigned int) len) {
		return;
	}
	tot = be16(p + 2);
	if (tot > (unsigned int) len) {
		tot = len;
	}
	proto = p[9];
	src = be32(p + 12);
	dst = be32(p + 16);
	if (dst != 0xffffffffu && dst != 0 && net_ip != 0 && dst != net_ip &&
			dst != (net_ip | ~net_mask) && (dst >> 28) != 0xe) {
		return;									/* 不是我们的包（组播/广播除外） */
	}
	(void) sum;
	if (proto == 1) {
		icmp_input(p + ihl, tot - ihl, src);
	} else if (proto == 17) {
		udp_input(p + ihl, tot - ihl, src);
	} else if (proto == 6) {
		tcp_input(p + ihl, tot - ihl, src);
	}
	return;
}

static void icmp_input(unsigned char *p, int len, unsigned int src)
{
	unsigned int type;

	if (len < 8) {
		return;
	}
	type = p[0];
	if (type == 8) {							/* echo request：回 echo reply */
		unsigned char tmp[NET_MAXPK];
		unsigned int sum;
		memcpy(tmp, p, len);
		tmp[0] = 0;
		tmp[1] = 0;
		sum = ck_fin(ck_add(tmp, len, 0));
		put16(tmp + 2, sum);
		ip_send(src, 1, tmp, len);
		return;
	}
	if (type == 0) {							/* echo reply */
		icmp_state = 1;
	}
	return;
}

static void udp_input(unsigned char *p, int len, unsigned int src)
{
	unsigned int sport, dport, ulen;

	if (len < 8) {
		return;
	}
	sport = be16(p);
	dport = be16(p + 2);
	ulen = be16(p + 4);
	if (ulen < 8 || ulen > (unsigned int) len) {
		ulen = len;
	}
	if (dport == 68) {							/* DHCP */
		dhcp_input(p + 8, ulen - 8);
	} else if (sport == 53) {					/* DNS */
		dns_input(p + 8, ulen - 8);
	} else if (dport == 12345 || sport == 123) {		/* SNTP */
		ntp_input(p + 8, ulen - 8);
	}
	return;
}

static void tcp_input(unsigned char *p, int len, unsigned int src)
{
	unsigned int sport, dport, seq, ack, flags, hlen, dlen;

	if (len < 20) {
		return;
	}
	sport = be16(p);
	dport = be16(p + 2);
	seq = be32(p + 4);
	ack = be32(p + 8);
	flags = p[13];
	hlen = (p[12] >> 4) * 4;
	if (hlen < 20 || hlen > (unsigned int) len) {
		return;
	}
	{
		struct TCPCONN *save = tc;
		int k, hit = -1;
		for (k = 0; k < 2; k++) {
			if (tcp_c[k].state != 0 && sport == tcp_c[k].dport && dport == tcp_c[k].sport && src == tcp_c[k].peer) {
				hit = k;
				break;
			}
		}
		if (hit < 0) {
			return;
		}
		tc = &tcp_c[hit];
		tcp_input2(p, len, src, sport, dport, seq, ack, flags, hlen);
		tc = save;
	}
	return;
}

static void tcp_input2(unsigned char *p, int len, unsigned int src,
		unsigned int sport, unsigned int dport, unsigned int seq,
		unsigned int ack, unsigned int flags, unsigned int hlen)
{
	unsigned int dlen;

	dlen = len - hlen;
	if (tcp_state == 1) {						/* 等 SYN+ACK */
		if ((flags & 0x12) == 0x12) {
			tcp_ack = seq + 1;
			tcp_seq = ack;
			tcp_state = 2;
			tcp_send_seg(0x10, tcp_seq, tcp_ack, 0, 0);	/* ACK */
		} else if ((flags & 0x04) != 0) {		/* RST */
			tcp_state = 3;
		}
		return;
	}
	if (tcp_state != 2) {
		char s[64];
		sprintf(s, "rx while state=%d flags=%02x\n", tcp_state, flags);
		ndbg(s);
		return;
	}
	if ((flags & 0x04) != 0) {					/* RST：对端已经放弃这条连接 */
		ndbg("rx rst from peer\n");
		tcp_state = 3;
		return;
	}
	if (dlen > 0) {
		if (seq != tcp_ack) {
			char s[96];
			sprintf(s, "rx oob: exp=%u got=%u dlen=%u\n", tcp_ack, seq, dlen);
			ndbg(s);
		}
		if (seq == tcp_ack) {
			if (tcp_len + (int) dlen <= tcp_max) {
				memcpy(tcp_buf + tcp_len, p + hlen, dlen);
				tcp_len += dlen;
			} else if (tcp_len < tcp_max) {
				int room = tcp_max - tcp_len;
				memcpy(tcp_buf + tcp_len, p + hlen, room);
				tcp_len = tcp_max;
			}
			tcp_ack += dlen;
		}
		tcp_send_seg(0x10, tcp_seq, tcp_ack, 0, 0);
	}
	if ((flags & 0x01) != 0) {					/* FIN */
		ndbg("rx fin from peer\n");
		tcp_ack += 1;
		tcp_send_seg(0x10, tcp_seq, tcp_ack, 0, 0);
		tcp_state = 3;
	}
	return;
}

/* ---------------- 发送：ARP / ICMP / UDP / TCP ---------------- */
int net_arp(unsigned int ip, int wait_ms)
{
	int t0;
	/* 外网段：NAT 下网关代答，应 ARP 解析网关 MAC，而不是目标外网 IP */
	if (net_gw != 0 && (ip & net_mask) != (net_ip & net_mask)) {
		ip = net_gw;
	}
	if (ip == arp_ip && arp_ok != 0) {
		return 1;
	}
	arp_request(ip);
	t0 = tick10_get();
	while (tick10_get() - t0 < wait_ms) {
		net_service();
		if (arp_ip == ip && arp_ok != 0) {
			return 1;
		}
	}
	return 0;
}

static int udp_send(unsigned int dst, unsigned int sport, unsigned int dport,
		unsigned char *data, int len);

/* 对外：UDP 发送（NTP 等协议用） */
int net_udp_send(unsigned int dst, unsigned int sport, unsigned int dport,
		unsigned char *data, int len)
{
	return udp_send(dst, sport, dport, data, len);
}

static int udp_send(unsigned int dst, unsigned int sport, unsigned int dport,
		unsigned char *data, int len)
{
	unsigned char p[NET_MAXPK];
	put16(p, sport);
	put16(p + 2, dport);
	put16(p + 4, len + 8);
	put16(p + 6, 0);
	memcpy(p + 8, data, len);
	return ip_send(dst, 17, p, len + 8);
}

static void tcp_send_seg(unsigned int flags, unsigned int seq, unsigned int ack,
		unsigned char *data, int len)
{
	unsigned char p[NET_MAXPK];
	unsigned int sum, hlen = 20;

	put16(p, tcp_sport);
	put16(p + 2, tcp_dport);
	put32(p + 4, seq);
	put32(p + 8, ack);
	p[12] = (20 / 4) << 4;
	p[13] = flags;
	put16(p + 14, 8192);						/* 窗口 */
	put16(p + 16, 0);
	put16(p + 18, 0);
	if (len > 0) {
		memcpy(p + 20, data, len);
	}
	/* 伪首部校验 */
	{
		unsigned char ph[12];
		put32(ph, net_ip);
		put32(ph + 4, tcp_peer);
		ph[8] = 0;
		ph[9] = 6;
		put16(ph + 10, len + hlen);
		sum = ck_add(ph, 12, 0);
	}
	put16(p + 16, 0);
	sum = ck_add(p, hlen + len, sum);
	put16(p + 16, ck_fin(sum));
	ip_send(tcp_peer, 6, p, hlen + len);
	return;
}

/* ---------------- DHCP ---------------- */
static int dhcp_state;			/* 0 空闲 1 已发 DISCOVER 2 已发 REQUEST 3 完成 */

void dhcp_input(unsigned char *p, int len)
{
	unsigned int op, yiaddr, xid, server = 0;
	unsigned char *o;
	int i, n;
	unsigned int mask = 0, gw = 0, dns = 0;

	if (len < 240) {
		return;
	}
	op = p[0];
	if (op != 2) {
		return;
	}
	xid = be32(p + 4);
	(void) xid;
	yiaddr = be32(p + 16);
	server = be32(p + 20);							/* siaddr */
	o = p + 240;
	n = len - 240;
	mask = 0; gw = 0; dns = 0;
	i = 0;
	while (i < n) {
		int code = o[i];
		int l;
		if (code == 255) {
			break;
		}
		if (code == 0) {
			i++;
			continue;
		}
		l = o[i + 1];
		if (code == 1 && l == 4) {
			mask = be32(o + i + 2);
		} else if (code == 3 && l >= 4) {
			gw = be32(o + i + 2);
		} else if (code == 6 && l >= 4) {
			dns = be32(o + i + 2);
		} else if (code == 54 && l >= 4) {
			server = be32(o + i + 2);				/* DHCP 服务器标识 */
		} else if (code == 53 && l == 1) {
			if (rx_dbg < 12) {
				char s[48];
				sprintf(s, "dhcp: msg=%d st=%d\n", o[i + 2], dhcp_state);
				ndbg(s);
				rx_dbg++;
			}
			if (o[i + 2] == 2 && dhcp_state == 1) {	/* OFFER */
				net_ip = yiaddr;
				if (mask != 0) net_mask = mask;
				if (gw != 0) net_gw = gw;
				if (dns != 0) net_dns = dns;
				if (net_mask == 0) net_mask = 0xffffff00;
				dhcp_state = 2;
				dhcp_request(server ? server : yiaddr);
			} else if (o[i + 2] == 5 && dhcp_state == 2) {	/* ACK */
				net_ip = yiaddr;
				if (mask != 0) net_mask = mask;
				if (gw != 0) net_gw = gw;
				if (dns != 0) net_dns = dns;
				if (net_mask == 0) net_mask = 0xffffff00;
				if (net_gw == 0) net_gw = (net_ip & net_mask) | 2;	/* NAT 网关默认 .2 */
				if (net_dns == 0) net_dns = (net_ip & net_mask) | 3;
				dhcp_state = 3;
				net_dhcp_ok = 1;
				ndbg("dhcp: ACK ");
				ndbg_ip("ip=", net_ip);
				ndbg_ip(" gw=", net_gw);
				ndbg("\n");
			}
		}
		i += 2 + l;
	}
	return;
}

static void dhcp_send(int type)
{
	unsigned char p[300];
	int i;

	memset(p, 0, sizeof(p));
	p[0] = 1;					/* BOOTREQUEST */
	p[1] = 1;					/* ethernet */
	p[2] = 6;
	p[3] = 0;
	put32(p + 4, 0x4d594f53);	/* xid "MYOS" */
	put16(p + 8, 0);
	put16(p + 10, 0x8000);		/* 广播标志 */
	put32(p + 12, 0);
	put32(p + 16, 0);
	memcpy(p + 28, net_mac, 6);
	put32(p + 236, 0x63825363);
	i = 240;
	p[i++] = 53;
	p[i++] = 1;
	p[i++] = type;
	p[i++] = 55;
	p[i++] = 3;
	p[i++] = 1;
	p[i++] = 3;
	p[i++] = 6;
	p[i++] = 255;
	udp_send(0xffffffffu, 68, 67, p, i);
	if (type == 1) {
		dhcp_state = 1;
	}
	ndbg("dhcp: udp out\n");
	return;
}

static void dhcp_request(unsigned int server)
{
	unsigned char p[300];
	int i;

	memset(p, 0, sizeof(p));
	p[0] = 1;
	p[1] = 1;
	p[2] = 6;
	put32(p + 4, 0x4d594f53);
	put16(p + 10, 0x8000);		/* 广播标志 */
	memcpy(p + 28, net_mac, 6);
	put32(p + 236, 0x63825363);
	i = 240;
	p[i++] = 53;
	p[i++] = 1;
	p[i++] = 3;			/* REQUEST */
	p[i++] = 50;
	p[i++] = 4;
	put32(p + i, net_ip);
	i += 4;
	p[i++] = 54;
	p[i++] = 4;
	put32(p + i, server);
	i += 4;
	p[i++] = 255;
	udp_send(0xffffffffu, 68, 67, p, i);
	dhcp_state = 2;
	return;
}

int net_dhcp(void)
{
	int t0, last, guard;

	if (net_ready == 0) {
		return 0;
	}
	dhcp_state = 0;
	dhcp_send(1);
	ndbg("dhcp: discover sent\n");
	t0 = tick10_get();
	last = t0;
	guard = 0;
	while (tick10_get() - t0 < 300) {			/* 最多 3 秒 */
		net_service();
		if (dhcp_state == 3) {
			return 1;
		}
		if (dhcp_state == 1 && tick10_get() - last > 100) {
			last = tick10_get();
			dhcp_send(1);
			ndbg("dhcp: retry\n");
		}
		if (++guard > 4000000) {
			break;								/* 节拍不动时的兜底 */
		}
	}
	/* 退回 QEMU slirp 默认地址 */
	if (net_ip == 0) {
		net_ip = 0x0a00020f;
		net_mask = 0xffffff00;
		net_gw = 0x0a000202;
		net_dns = 0x0a000203;
	}
	ndbg("dhcp: timeout, static fallback\n");
	{
		char s[64];
		sprintf(s, "rx: total=%d\n", net_rx_pk);
		ndbg(s);
	}
	return 0;
}

/* ---------------- DNS ---------------- */
void dns_input(unsigned char *p, int len)
{
	unsigned int id, flags, an, i, qd;
	unsigned int ip = 0;

	if (len < 12) {
		return;
	}
	id = be16(p);
	if (id != (dns_id & 0xffff)) {
		return;
	}
	flags = be16(p + 2);
	if ((flags & 0x8000) == 0) {
		return;
	}
	qd = be16(p + 4);
	an = be16(p + 6);
	i = 12;
	while (qd > 0 && i < (unsigned int) len) {	/* 跳过问题段 */
		while (i < (unsigned int) len && p[i] != 0) {
			if ((p[i] & 0xc0) == 0xc0) {
				i += 2;
				break;
			}
			i += p[i] + 1;
		}
		if (i < (unsigned int) len && p[i] == 0) {
			i++;
		}
		i += 4;
		qd--;
	}
	while (an > 0 && i + 12 < (unsigned int) len) {
		unsigned int type, rdlen;
		if ((p[i] & 0xc0) == 0xc0) {
			i += 2;
		} else {
			while (i < (unsigned int) len && p[i] != 0) {
				i += p[i] + 1;
			}
			i++;
		}
		if (i + 10 > (unsigned int) len) {
			break;
		}
		type = be16(p + i);
		rdlen = be16(p + i + 8);
		i += 10;
		if (type == 1 && rdlen == 4 && i + 4 <= (unsigned int) len) {
			ip = be32(p + i);
			dns_res = ip;
			dns_state = 1;
			return;
		}
		i += rdlen;
		an--;
	}
	dns_state = -1;
	return;
}

int net_resolve(char *name, unsigned int *pip)
{
	unsigned char p[512];
	int i = 12, l = 0, n;
	int t0, tries;

	if (net_ready == 0) {
		return 0;
	}
	if (net_dns == 0) {
		net_dns = 0x0a000203;
	}
	dns_id = rnd() & 0xffff;
	put16(p, dns_id);
	put16(p + 2, 0x0100);
	put16(p + 4, 1);
	put16(p + 6, 0);
	put16(p + 8, 0);
	put16(p + 10, 0);
	while (name[l] != 0 && i < 400) {			/* 域名转标签 */
		char lab[64];
		int k = 0;
		while (name[l] != 0 && name[l] != '.' && k < 63) {
			lab[k++] = name[l++];
		}
		p[i++] = k;
		for (n = 0; n < k; n++) {
			p[i++] = lab[n];
		}
		if (name[l] == '.') {
			l++;
		}
	}
	p[i++] = 0;
	put16(p + i, 1);
	put16(p + i + 2, 1);
	i += 4;

	for (tries = 0; tries < 3; tries++) {
		dns_state = 0;
		if (net_arp(net_dns, 1000) == 0) {		/* 先解析 DNS 服务器 MAC */
			ndbg("dns: arp fail\n");
			continue;
		}
		udp_send(net_dns, 40000 + (rnd() & 0xfff), 53, p, i);
		ndbg("dns: query sent\n");
		t0 = tick10_get();
		while (tick10_get() - t0 < 200) {		/* 2 秒 */
			net_service();
			if (dns_state != 0) {
				break;
			}
		}
		if (dns_state == 1) {
			*pip = dns_res;
			return 1;
		}
	}
	return 0;
}

/* ---------------- HTTP（TCP 客户端） ---------------- */
int net_http(char *host, char *path, unsigned int ip, int port, unsigned char *out, int max, int *plen)
{
	unsigned char req[512];
	int rl, t0, i, hdr_end = -1;
	char hostip[20];

	if (net_ready == 0) {
		return 0;
	}
	net_ip_str(hostip, ip);
	if (net_arp(ip, 1000) == 0) {
		ndbg("http: arp fail\n");
		return 0;
	}
	tcp_peer = ip;
	tcp_dport = (port > 0 && port < 65536) ? port : 80;
	tcp_sport = 49000 + (rnd() & 0x3ff);
	tcp_seq = rnd() * 60000 + 12345;
	tcp_ack = 0;
	tcp_buf = out;
	tcp_len = 0;
	tcp_max = max;
	tcp_state = 1;
	tcp_send_seg(0x02, tcp_seq, 0, 0, 0);		/* SYN */
	t0 = tick10_get();
	while (tick10_get() - t0 < 300) {			/* 3 秒握手 */
		net_service();
		if (tcp_state == 2) {
			break;
		}
		if (tcp_state == 3) {
			return 0;
		}
	}
	if (tcp_state != 2) {
		ndbg("http: connect timeout\n");
		tcp_state = 0;
		return 0;
	}
	rl = 0;
	{
		char tmp[300];
		sprintf(tmp, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: MyOS/4.1\r\nAccept: */*\r\nConnection: close\r\n\r\n",
			path, host);
		for (rl = 0; tmp[rl] != 0 && rl < 300; rl++) {
			req[rl] = tmp[rl];
		}
	}
	tcp_send_seg(0x18, tcp_seq, tcp_ack, req, rl);	/* PSH|ACK */
	tcp_seq += rl;
	t0 = tick10_get();
	while (tick10_get() - t0 < 600) {			/* 6 秒收数据 */
		net_service();
		if (tcp_state == 3) {
			break;
		}
		if (tcp_len >= tcp_max) {
			break;
		}
	}
	tcp_state = 0;
	if (tcp_len <= 0) {
		return 0;
	}
	/* 跳过响应头 */
	for (i = 0; i + 3 < tcp_len; i++) {
		if (out[i] == '\r' && out[i + 1] == '\n' && out[i + 2] == '\r' && out[i + 3] == '\n') {
			hdr_end = i + 4;
			break;
		}
	}
	if (hdr_end < 0) {
		*plen = tcp_len;
		return 2;								/* 只有头，没有正文 */
	}
	for (i = hdr_end; i < tcp_len; i++) {
		out[i - hdr_end] = out[i];
	}
	*plen = tcp_len - hdr_end;
	return 1;
}

/* ---------------- 通用 TCP 客户端（2 路，FTP / SMB / Telnet 用） ---------------- */
int tcp_connect(int slot, unsigned int ip, int port)
{
	int t0;

	if (slot < 0 || slot > 1 || net_ready == 0) {
		return 0;
	}
	tcp_c[slot].state = 0;
	if (net_arp(ip, 1000) == 0) {
		return 0;
	}
	tc = &tcp_c[slot];
	tc->peer = ip;
	tc->dport = port;
	tc->sport = 49152 + slot * 1024 + (rnd() & 0x3ff);
	tc->seq = rnd() * 60000 + 12345;
	tc->ack = 0;
	tc->buf = tcp_rb[slot];
	tc->max = TCP_RB_SIZE;
	tc->len = 0;
	tc->state = 1;
	tcp_send_seg(0x02, tc->seq, 0, 0, 0);
	t0 = tick10_get();
	while (tick10_get() - t0 < 400) {
		net_service();
		if (tc->state == 2) {
			return 1;
		}
		if (tc->state == 3) {
			tc->state = 0;
			return 0;
		}
	}
	tc->state = 0;
	return 0;
}

int tcp_write(int slot, unsigned char *d, int n)
{
	int off = 0, seg;

	if (slot < 0 || slot > 1) {
		return 0;
	}
	tc = &tcp_c[slot];
	if (tc->state != 2) {
		char s[64];
		sprintf(s, "tw drop: state=%d n=%d\n", tc->state, n);
		ndbg(s);
		return 0;
	}
	/* 单段上限 1400（避免超过以太网 MTU）。以前超出部分被静默截断，
	 * 大块写（SMB WRITE 4KB 分块）会变成残帧、服务器只等不答；这里改成分段发送。 */
	while (off < n) {
		seg = n - off;
		if (seg > 1400) {
			seg = 1400;
		}
		tcp_send_seg(0x18, tc->seq, tc->ack, d + off, seg);
		tc->seq += seg;
		off += seg;
	}
	return 1;
}

/* 取/设当前发送序号：上层重传时必须用原序号重发，否则服务器看到序号跳跃会丢弃。 */
unsigned int tcp_seq_get(int slot)
{
	if (slot < 0 || slot > 1) {
		return 0;
	}
	return tcp_c[slot].seq;
}

void tcp_seq_set(int slot, unsigned int v)
{
	if (slot < 0 || slot > 1) {
		return;
	}
	tcp_c[slot].seq = v;
}

/* 读：out 作为接收缓冲；收到数据后若 100ms 无新数据即返回 */
int tcp_read(int slot, unsigned char *out, int max, int ms, int *got)
{
	int t0, last, lastt, n, i;
	long spins;

	*got = 0;
	if (slot < 0 || slot > 1) {
		return 0;
	}
	tc = &tcp_c[slot];
	if (tc->state != 2) {
		return 0;
	}
	if (tc->buf == 0) {						/* 兜底：没走 tcp_connect 的路径 */
		tc->buf = tcp_rb[slot];
		tc->max = TCP_RB_SIZE;
	}
	if (tc->len > 0) {						/* 缓冲里已有整帧，直接交出去 */
		n = tc->len;
		if (n > max) {
			n = max;
		}
		for (i = 0; i < n; i++) {
			out[i] = tcp_buf[i];
		}
		tcp_consume(slot, n);
		*got = n;
		return 1;
	}
	t0 = tick10_get();
	lastt = t0;
	last = 0;
	/* tick10_g 只在主循环里累加：主循环被占住时会停走，光靠它计时会死等。
	 * 这里再挂一个自旋上限兜底，保证无论 tick 是否推进都能退出。 */
	spins = 0;
	while (tick10_get() - t0 < ms) {
		spins++;
		/* 4M≈150ms、60M≈2.2s（实测 26M 次/秒）；正常响应 ~170ms，留足余量 */
		if (spins > 60000000) {
			char s[80];
			sprintf(s, "tcp_read spin out rx=%d tx=%d len=%d\n", net_rx_pk, net_tx_pk, tc->len);
			ndbg(s);
			break;
		}
		net_service();
		if (tc->len != last) {
			last = tc->len;
			lastt = tick10_get();
		}
		if (tc->len >= tc->max) {
			break;
		}
		if (tc->state == 3) {
			break;
		}
		if (tc->len > 0 && tick10_get() - lastt >= 10) {
			break;
		}
	}
	n = tc->len;
	if (n > max) {
		n = max;
	}
	for (i = 0; i < n; i++) {
		out[i] = tcp_buf[i];
	}
	tcp_consume(slot, n);
	*got = n;
	return 1;
}

/* 消费已读数据的前 n 字节 */
void tcp_consume(int slot, int n)
{
	int i;

	if (slot < 0 || slot > 1) {
		return;
	}
	tc = &tcp_c[slot];
	if (n <= 0 || n > tc->len) {
		return;
	}
	for (i = n; i < tc->len; i++) {
		tc->buf[i - n] = tc->buf[i];
	}
	tc->len -= n;
	return;
}

void tcp_close(int slot)
{
	if (slot < 0 || slot > 1) {
		return;
	}
	tc = &tcp_c[slot];
	if (tc->state == 2) {
		tcp_send_seg(0x11, tc->seq, tc->ack, 0, 0);		/* FIN|ACK */
	}
	tc->state = 0;
	return;
}

int tcp_state_get(int slot)
{
	if (slot < 0 || slot > 1) {
		return 0;
	}
	return tcp_c[slot].state;
}
/* ---------------- ping ---------------- */
int net_ping(unsigned int ip, int timeout_ms, unsigned int *pms)
{
	int t0;
	unsigned int t1, t2;
	unsigned char data[32];
	int i;

	if (net_ready == 0) {
		return 0;
	}
	if (net_arp(ip, 800) == 0) {
		return 0;
	}
	for (i = 0; i < 32; i++) {
		data[i] = 'a' + (i % 26);
	}
	icmp_state = 0;
	t1 = tick10_get();
	icmp_send(ip, 8, 0, (0x4d59 << 16) | (rnd() & 0xffff), data, 32);
	t0 = tick10_get();
	while (tick10_get() - t0 < timeout_ms) {
		net_service();
		if (icmp_state == 1) {
			t2 = tick10_get();
			*pms = (t2 - t1) * 10;
			return 1;
		}
	}
	return 0;
}

/* ---------------- 初始化 ---------------- */
int net_init(struct MEMMAN *memman)
{
	int bus, dev, fn, found = 0;
	unsigned int bar, cmd;

	net_ready = 0;
	net_dhcp_ok = 0;
	net_tx_pk = net_rx_pk = net_tx_by = net_rx_by = 0;
	arp_ok = 0;
	serial_init();

	{
		int cr = crypt_selftest();
		int nr = ntlm_selftest();
		char cs[48];
		sprintf(cs, "crypt: md5=%d md4=%d hmac=%d  ntlm: ntlm=%d ntv2=%d\n",
			cr & 1, (cr >> 1) & 1, (cr >> 2) & 1, nr & 1, (nr >> 1) & 1);
		ndbg(cs);
	}

	rxbuf = (unsigned char *) memman_alloc_4k(memman, NET_RSIZE + 2048);
	txbuf = (unsigned char *) memman_alloc_4k(memman, 8192);
	if (rxbuf == 0 || txbuf == 0) {
		return 0;
	}
	memset(rxbuf, 0, NET_RSIZE);
	memset(txbuf, 0, 8192);

	for (bus = 0; bus < 4 && found == 0; bus++) {
		for (dev = 0; dev < 32 && found == 0; dev++) {
			for (fn = 0; fn < 2; fn++) {
				unsigned int id = pci_rd(bus, dev, fn, 0);
				if (id == 0xffffffff || (id & 0xffff) == 0xffff) {
					continue;
				}
				/* 10EC:8139 = RTL8139，10EC:8029 = NE2000（暂不支持） */
				if ((id & 0xffff) == 0x10ec && ((id >> 16) & 0xffff) == 0x8139) {
					bar = pci_rd(bus, dev, fn, 0x10);
					if ((bar & 1) == 0) {
						continue;			/* 只支持 I/O 空间 */
					}
					nio = (unsigned short) (bar & 0xfffc);
					cmd = pci_rd(bus, dev, fn, 0x04);
					pci_wr(bus, dev, fn, 0x04, cmd | 0x5);	/* I/O + bus master */
					found = 1;
					break;
				}
			}
		}
	}
	if (found == 0) {
		ndbg("net: no RTL8139 found\n");
		return 0;
	}
	ndbg("net: RTL8139 found\n");
	if (nic_reset() == 0) {
		ndbg("net: reset failed\n");
		return 0;
	}
	{
		int i;
		for (i = 0; i < 6; i++) {
			net_mac[i] = (unsigned char) io_in8(nio + i);
		}
	}
	rx_pos = 0;
	io_out32(nio + 0x30, (unsigned int) rxbuf);		/* RBSTART */
	io_out16(nio + 0x3c, 0x0000);					/* 关闭中断，轮询 */
	io_out32(nio + 0x44, 0x0000000f);				/* RCR: AB|AM|APM|AR, 8K+16，不 WRAP */
	io_out16(nio + 0x3e, 0xffff);					/* 清 ISR */
	io_out32(nio + 0x40, 0x00000700);				/* TCR：IFG=3, MXDMA=7（只在初始化写一次） */
	io_out8(nio + 0x37, 0x0c);						/* CR: RE|TE */
	net_ip = net_mask = net_gw = net_dns = 0;
	net_ready = 1;
	ndbg("net: up, mac=");
	{
		char s[24];
		sprintf(s, "%x:%x:%x:%x:%x:%x", net_mac[0], net_mac[1], net_mac[2], net_mac[3], net_mac[4], net_mac[5]);
		ndbg(s);
		ndbg("\n");
	}
	return 1;
}

/* 网络守护任务：开机后 DHCP，然后持续收包 */
void net_task(void)
{
	task_fpu_restore_now();	/* first entry: clears TS, loads own x87 state */
	static char s_out[512], s_msg[64];
	ndbg("net: daemon start\n");
	net_dhcp();
	ndbg("net: daemon running\n");
	/* 调试取证：DHCP 完成后后台跑一次 SMB；请求/响应帧经 smb2_send/recv 串口转储
	 * 注意：与手敲 smb/smbput 共用同一 TCP 槽（slot 0），同时开两个会话会互相踩乱，
	 * 因此默认关闭，需要取证时把下面的 0 改成 1。 */
	if (0) {
		smb2_login("192.168.2.50", "Home", "123456789@q.com-", "music", "artisan",
			   0, 0, s_out, 511, s_msg, 63);
	}
	for (;;) {
		net_service();
		io_stihlt();
	}
	return;
}

void net_start(struct MEMMAN *memman)
{
	struct TASK *task;
	int *buf;

	if (net_ready == 0) {
		return;
	}
	task = task_alloc();
	buf = (int *) memman_alloc_4k(memman, 128 * 4);
	task->cons_stack = memman_alloc_4k(memman, 32 * 1024);
	task->tss.esp = task->cons_stack + 32 * 1024 - 16;
	task->tss.eip = (int) &net_task;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	fifo32_init(&task->fifo, 128, buf, task);
	setname(task->name, "net");
	/* 1.76: keep the net daemon on the kernel task level.  At level 2 this
	 * for(;;) helper starved the level 9 kernel task, so the login screen was
	 * created but the main loop (desktop build, focus handling) never ran
	 * again whenever an rtl8139 was present. */
	task_run(task, MAX_TASKLEVELS - 1, 1);
	return;
}

/* MyOS 10.0 : 网络应用 —— 多标签网页浏览器 / FTP 客户端 / SSH-Telnet 终端
 * 全部基于 net.c 的 TCP 客户端（tcp_connect / tcp_write / tcp_read）。 */
#include "bootpack.h"

#define U2_CLICK	0x2000
#define U2_CLOSE	4

/* ===================================================================
 *  多标签网页浏览器
 * =================================================================== */
#define BR_W		720
#define BR_H		540
#define BR_TAB_Y	26
#define BR_TAB_H	22
#define BR_ADR_Y	50
#define BR_ADR_H	20
#define BR_BODY_Y	74
#define BR_ST_H		18
#define BR_MAXPAGE	4096
#define BR_NTAB		3

struct BR {
	struct SHEET *sht;
	char addr[80];
	int naddr;
	int editing;
	int tab;
	int scroll;
	int loading;
	char msg[48];
	char *page[BR_NTAB];
	int plen[BR_NTAB];
	char url[BR_NTAB][64];
};

static int br_low(int c)
{
	if ('A' <= c && c <= 'Z') {
		return c + 0x20;
	}
	return c;
}

/* HTML → 纯文本 */
static int br_strip(char *in, int inlen, char *out, int omax)
{
	int i = 0, o = 0, intag = 0, sp = 0, c;
	char *t;

	while (i < inlen && o < omax - 2) {
		c = in[i] & 0xff;
		if (intag != 0) {
			if (c == '>') {
				intag = 0;
			}
			i++;
			continue;
		}
		if (c == '<') {
			t = in + i + 1;
			if ((br_low(t[0]) == 'b' && br_low(t[1]) == 'r') ||
					(br_low(t[0]) == 'p' && (t[1] == '>' || t[1] == ' ')) ||
					(t[0] == '/' && (br_low(t[1]) == 'p' || br_low(t[1]) == 'd' ||
						br_low(t[1]) == 't' || br_low(t[1]) == 'h' || br_low(t[1]) == 'l')) ||
					(br_low(t[0]) == 'd' && br_low(t[1]) == 'i') ||
					(br_low(t[0]) == 't' && br_low(t[1]) == 'r') ||
					(br_low(t[0]) == 'l' && br_low(t[1]) == 'i') ||
					(br_low(t[0]) == 'h' && '1' <= t[1] && t[1] <= '6')) {
				if (o > 0 && out[o - 1] != '\n') {
					out[o] = '\n';
					o++;
				}
			}
			intag = 1;
			i++;
			continue;
		}
		if (c == '&') {
			if (in[i + 1] == 'a' && in[i + 2] == 'm' && in[i + 3] == 'p') {
				out[o] = '&';
				o++;
				i += 5;
				continue;
			}
			if (in[i + 1] == 'l' && in[i + 2] == 't') {
				out[o] = '<';
				o++;
				i += 4;
				continue;
			}
			if (in[i + 1] == 'g' && in[i + 2] == 't') {
				out[o] = '>';
				o++;
				i += 4;
				continue;
			}
			if (in[i + 1] == 'n' && in[i + 2] == 'b') {
				out[o] = ' ';
				o++;
				i += 6;
				continue;
			}
		}
		if (c == '\r') {
			i++;
			continue;
		}
		if (c == '\n' || c == '\t') {
			c = ' ';
		}
		if (c == ' ') {
			if (sp != 0) {
				i++;
				continue;
			}
			sp = 1;
		} else {
			sp = 0;
		}
		if (c < 0x20 || c > 0x7e) {
			i++;
			continue;
		}
		out[o] = c;
		o++;
		i++;
	}
	out[o] = 0;
	return o;
}

static void br_msg(struct BR *d, char *s)
{
	int i;
	for (i = 0; i < 46 && s[i] != 0; i++) {
		d->msg[i] = s[i];
	}
	d->msg[i] = 0;
	return;
}

static void br_draw(struct BR *d)
{
	struct SHEET *sht = d->sht;
	unsigned char *buf = sht->buf;
	int w = BR_W;
	int i, x, y, tx, ty, li, sk, cw, col, k;
	char s[128];
	char s2[160];
	char *p;

	boxfill8(buf, w, COL8_c6c6c6, 0, 20, w - 1, BR_H - 1);
	/* 标签栏 */
	for (i = 0; i < BR_NTAB; i++) {
		tx = 6 + i * 124;
		if (i == d->tab) {
			boxfill8(buf, w, COL8_ffffff, tx, BR_TAB_Y, tx + 118, BR_TAB_Y + BR_TAB_H - 2);
			boxfill8(buf, w, COL8_000080, tx, BR_TAB_Y, tx + 118, BR_TAB_Y + 2);
		} else {
			boxfill8(buf, w, COL8_a0a0a0, tx, BR_TAB_Y + 3, tx + 118, BR_TAB_Y + BR_TAB_H - 2);
		}
		s[0] = 'T';
		s[1] = 'a';
		s[2] = 'b';
		s[3] = ' ';
		s[4] = '0' + i + 1;
		s[5] = 0;
		putfonts8_asc(buf, w, tx + 8, BR_TAB_Y + 5, COL8_000000, s);
		if (d->url[i][0] != 0) {
			for (x = 0; x < 10 && d->url[i][x] != 0 && d->url[i][x] != '/'; x++) {
				s[x] = d->url[i][x];
			}
			s[x] = 0;
			putfonts8_asc(buf, w, tx + 44, BR_TAB_Y + 5, COL8_3c3c3c, s);
		}
	}
	/* 地址栏 */
	boxfill8(buf, w, COL8_ffffff, 6, BR_ADR_Y, w - 74, BR_ADR_Y + BR_ADR_H);
	boxfill8(buf, w, COL8_848484, 6, BR_ADR_Y, w - 74, BR_ADR_Y);
	putfonts8_asc(buf, w, 10, BR_ADR_Y + 5, COL8_000000, d->addr);
	if (d->editing != 0) {
		x = 10 + d->naddr * 8;
		boxfill8(buf, w, COL8_000000, x, BR_ADR_Y + 4, x + 1, BR_ADR_Y + 14);
	}
	boxfill8(buf, w, COL8_a0a0a0, w - 66, BR_ADR_Y, w - 8, BR_ADR_Y + BR_ADR_H);
	putfonts8_asc(buf, w, w - 52, BR_ADR_Y + 5, COL8_000000, "Go");
	/* 正文 */
	boxfill8(buf, w, COL8_ffffff, 6, BR_BODY_Y, w - 8, BR_H - BR_ST_H - 4);
	p = d->page[d->tab];
	if (p == 0 || d->plen[d->tab] == 0) {
		putfonts8_asc(buf, w, 16, BR_BODY_Y + 12, COL8_848484,
			"Type a URL like  http://example.com/  then press Enter");
		putfonts8_asc(buf, w, 16, BR_BODY_Y + 28, COL8_848484,
			"Tab 1-3 = multi tabs   Up/Down = scroll   Backspace = edit");
	} else {
		cw = (w - 24) / 8;
		li = 0;
		sk = d->scroll;
		ty = BR_BODY_Y + 6;
		i = 0;
		while (p[i] != 0 && ty < BR_H - BR_ST_H - 12) {
			if (li < sk) {
				/* 跳过本行 */
				while (p[i] != 0 && p[i] != '\n') {
					i++;
				}
				if (p[i] == '\n') {
					i++;
				}
				li++;
				continue;
			}
			k = 0;
			col = 0;
			while (p[i] != 0 && p[i] != '\n' && col < cw) {
				s2[k] = p[i];
				k++;
				col++;
				i++;
			}
			s2[k] = 0;
			putfonts8_asc(buf, w, 12, ty, COL8_000000, s2);
			ty += 14;
			li++;
			if (p[i] == '\n') {
				i++;
			}
		}
	}
	/* 状态栏 */
	boxfill8(buf, w, COL8_c6c6c6, 0, BR_H - BR_ST_H, w - 1, BR_H - 1);
	putfonts8_asc(buf, w, 8, BR_H - BR_ST_H + 4, COL8_3c3c3c, d->msg);
	sheet_refresh(sht, 0, 20, w, BR_H);
	return;
}
/* 打开一个 URL */
static int br_goto(struct BR *d, char *url)
{
	char host[48], path[64];
	int i, k, ip, plen, r, port = 80;
	char *p;

	/* 解析 http://host[:port]/path */
	i = 0;
	if (url[0] == 'h' && url[1] == 't' && url[2] == 't' && url[3] == 'p') {
		i = 4;
		if (url[4] == 's') {
			i = 5;
		}
		if (url[i] == ':' && url[i + 1] == '/' && url[i + 2] == '/') {
			i += 3;
		}
	}
	k = 0;
	host[0] = 0;
	while (url[i] != 0 && url[i] != '/' && url[i] != ':' && k < 46) {
		host[k] = url[i];
		k++;
		i++;
	}
	host[k] = 0;
	if (url[i] == ':') {
		i++;
		port = 0;
		while ('0' <= url[i] && url[i] <= '9') {
			port = port * 10 + (url[i] - '0');
			i++;
		}
	}
	if (url[i] == '/') {
		k = 0;
		while (url[i] != 0 && k < 62) {
			path[k] = url[i];
			k++;
			i++;
		}
		path[k] = 0;
	} else {
		path[0] = '/';
		path[1] = 0;
	}
	if (host[0] == 0) {
		br_msg(d, "bad url");
		return 0;
	}
	if ('0' <= host[0] && host[0] <= '9') {
		ip = net_parse_ip(host);
	} else {
		br_msg(d, "resolving ...");
		br_draw(d);
		ip = 0;
		if (net_resolve(host, &ip) == 0) {
			br_msg(d, "dns failed");
			return 0;
		}
	}
	br_msg(d, "loading ...");
	br_draw(d);
	/* 释放旧页面 */
	if (d->page[d->tab] != 0) {
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) d->page[d->tab], BR_MAXPAGE);
		d->page[d->tab] = 0;
	}
	d->plen[d->tab] = 0;
	{
		unsigned char *raw = (unsigned char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, BR_MAXPAGE);
		char *txt = (char *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, BR_MAXPAGE);
		if (raw == 0 || txt == 0) {
			br_msg(d, "out of memory");
			return 0;
		}
		r = net_http(host, path, ip, port, raw, BR_MAXPAGE - 1, &plen);
		if (r == 0) {
			br_msg(d, "http failed (no network / host down)");
			memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) raw, BR_MAXPAGE);
			memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) txt, BR_MAXPAGE);
			return 0;
		}
		br_strip((char *) raw, plen, txt, BR_MAXPAGE - 1);
		memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) raw, BR_MAXPAGE);
		d->page[d->tab] = txt;
		{ int n2 = 0; while (txt[n2] != 0 && n2 < BR_MAXPAGE - 1) { n2++; } d->plen[d->tab] = n2; }
		d->url[d->tab][0] = 0;
		{
			char t[64];
			int n = 0;
			while (url[n] != 0 && n < 63) {
				t[n] = url[n];
				n++;
			}
			t[n] = 0;
			for (n = 0; n < 63 && t[n] != 0; n++) {
				d->url[d->tab][n] = t[n];
			}
			d->url[d->tab][n] = 0;
		}
		br_msg(d, "done");
	}
	d->scroll = 0;
	return 1;
}

void browser_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct BR d;
	int msg, x, y, i, c;
	char s[80];

	(void) dummy;
	(void) arg;
	d.sht = sht;
	d.naddr = 0;
	d.addr[0] = 0;
	d.tab = 0;
	d.scroll = 0;
	d.editing = 1;
	d.loading = 0;
	d.msg[0] = 0;
	for (i = 0; i < BR_NTAB; i++) {
		d.page[i] = 0;
		d.plen[i] = 0;
		d.url[i][0] = 0;
	}
	task->cons = 0;
	br_msg(&d, "ready");
	br_draw(&d);
	/* 打开即加载默认页（无需键盘即可看到效果） */
	{
		char *home = "http://example.com/";
		int hn = 0;
		while (home[hn] != 0 && hn < 62) {
			d.addr[hn] = home[hn];
			hn++;
		}
		d.addr[hn] = 0;
		d.naddr = hn;
		br_goto(&d, d.addr);
		br_draw(&d);
	}

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();
		if (msg == U2_CLICK) {
			io_cli();
			x = fifo32_get(&task->fifo);
			y = fifo32_get(&task->fifo);
			io_sti();
			if (BR_TAB_Y <= y && y <= BR_TAB_Y + BR_TAB_H) {
				for (i = 0; i < BR_NTAB; i++) {
					if (6 + i * 124 <= x && x < 6 + i * 124 + 118) {
						d.tab = i;
						d.scroll = 0;
						d.editing = 0;
						br_draw(&d);
						break;
					}
				}
			} else if (BR_ADR_Y <= y && y <= BR_ADR_Y + BR_ADR_H) {
				d.editing = 1;
				br_draw(&d);
			} else if (y >= BR_BODY_Y && y < BR_H - BR_ST_H) {
				d.editing = 0;
				br_draw(&d);
			}
		} else if (msg == 0x1000 + 0x48) {		/* Up */
			if (d.scroll > 0) {
				d.scroll--;
				br_draw(&d);
			}
		} else if (msg == 0x1000 + 0x50) {		/* Down */
			d.scroll++;
			br_draw(&d);
		} else if (msg == 256 + 0x0d || msg == 256 + 0x0a) {	/* Enter */
			if (d.editing != 0 && d.naddr > 0) {
				char u[80];
				for (i = 0; i <= d.naddr && i < 79; i++) {
					u[i] = d.addr[i];
				}
				u[i] = 0;
				br_goto(&d, u);
				br_draw(&d);
			}
		} else if (256 <= msg && msg <= 511) {
			c = msg - 256;
			if (d.editing != 0) {
				if (c == 8) {
					if (d.naddr > 0) {
						d.naddr--;
						d.addr[d.naddr] = 0;
					}
				} else if (0x20 <= c && c <= 0x7e && d.naddr < 76) {
					d.addr[d.naddr] = c;
					d.naddr++;
					d.addr[d.naddr] = 0;
				}
				br_draw(&d);
			}
		} else if (msg == U2_CLOSE) {
			for (i = 0; i < BR_NTAB; i++) {
				if (d.page[i] != 0) {
					memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) d.page[i], BR_MAXPAGE);
					d.page[i] = 0;
				}
			}
			gui_close_self(sht);
		} else if (msg == 0x3000) {
			br_draw(&d);
		}
	}
	return;
}

void ui_open_browser(void)
{
	struct TASK *task;
	gui_open((int) &browser_task, "Web Browser", BR_W, BR_H, 0, 0, &task);
	return;
}

/* ===================================================================
 *  FTP 客户端
 * =================================================================== */
#define FT_W		660
#define FT_H		500
#define FT_TXT_MAX	4096

struct FT {
	struct SHEET *sht;
	char host[64];
	int nhost;
	int editing;
	char text[FT_TXT_MAX];
	int tlen;
	char msg[48];
};

static char fl[2048];
static int fllen = 0;

static void ft_add(struct FT *d, char *s)
{
	int i;
	for (i = 0; s[i] != 0 && d->tlen < FT_TXT_MAX - 2; i++) {
		d->text[d->tlen] = s[i];
		d->tlen++;
	}
	d->text[d->tlen] = 0;
	return;
}

static void ft_draw(struct FT *d)
{
	struct SHEET *sht = d->sht;
	unsigned char *buf = sht->buf;
	int w = FT_W;
	int i, x, ty, li, k, cw, col;
	char s[128];
	char *p;

	boxfill8(buf, w, COL8_c6c6c6, 0, 20, w - 1, FT_H - 1);
	boxfill8(buf, w, COL8_ffffff, 6, 26, w - 74, 46);
	putfonts8_asc(buf, w, 10, 31, COL8_000000, d->host);
	if (d->editing != 0) {
		x = 10 + d->nhost * 8;
		boxfill8(buf, w, COL8_000000, x, 30, x + 1, 42);
	}
	boxfill8(buf, w, COL8_a0a0a0, w - 66, 26, w - 8, 46);
	putfonts8_asc(buf, w, w - 58, 31, COL8_000000, "List");
	boxfill8(buf, w, COL8_ffffff, 6, 50, w - 8, FT_H - 24);
	p = d->text;
	if (d->tlen == 0) {
		putfonts8_asc(buf, w, 14, 58, COL8_848484, "Type host (e.g. ftp.gnu.org) then Enter");
	} else {
		cw = (w - 24) / 8;
		ty = 56;
		i = 0;
		li = 0;
		while (p[i] != 0 && ty < FT_H - 30) {
			k = 0;
			col = 0;
			while (p[i] != 0 && p[i] != '\n' && col < cw) {
				s[k] = p[i];
				k++;
				col++;
				i++;
			}
			s[k] = 0;
			putfonts8_asc(buf, w, 12, ty, COL8_000000, s);
			ty += 14;
			if (p[i] == '\n') {
				i++;
			}
			li++;
		}
	}
	boxfill8(buf, w, COL8_c6c6c6, 0, FT_H - 20, w - 1, FT_H - 1);
	putfonts8_asc(buf, w, 8, FT_H - 16, COL8_3c3c3c, d->msg);
	sheet_refresh(sht, 0, 20, w, FT_H);
	return;
}

static int ftp_fill(int slot, int ms)
{
	unsigned char tmp[1000];
	int got, i;

	if (fllen >= 2000) {
		return 0;
	}
	got = 0;
	tcp_read(slot, tmp, 1000, ms, &got);
	for (i = 0; i < got && fllen < 2047; i++) {
		fl[fllen] = tmp[i];
		fllen++;
	}
	return got;
}

static int ftp_line(int slot, char *out, int max, int ms)
{
	int i, n, tries;

	for (tries = 0; tries < 10; tries++) {
		for (i = 0; i < fllen; i++) {
			if (fl[i] == '\n') {
				n = 0;
				while (n < i && n < max - 1) {
					out[n] = fl[n];
					n++;
				}
				out[n] = 0;
				if (n > 0 && out[n - 1] == '\r') {
					out[n - 1] = 0;
				}
				for (n = i + 1; n < fllen; n++) {
					fl[n - i - 1] = fl[n];
				}
				fllen -= i + 1;
				return 1;
			}
		}
		if (ftp_fill(slot, ms) <= 0) {
			if (tcp_state_get(slot) == 3) {
				break;
			}
		}
	}
	return 0;
}

static int ftp_sendcmd(int slot, char *cmd, char *resp, int rmax, int ms)
{
	int n;

	n = 0;
	while (cmd[n] != 0) {
		n++;
	}
	tcp_write(slot, (unsigned char *) cmd, n);
	return ftp_line(slot, resp, rmax, ms);
}

/* 连服务器并列目录：out 是输出缓冲 */
int ftp_list_dir(char *host, char *dir, char *out, int omax, char *msg, int msz)
{
	unsigned int ip, dip;
	int port, i, r, code, n;
	char line[300], cmd[300];
	int om;

	if (msg != 0 && msz > 0) {
		msg[0] = 0;
	}
	if (net_ready == 0) {
		uicat(msg, "no network");
		return 0;
	}
	ip = 0;
	if ('0' <= host[0] && host[0] <= '9') {
		ip = net_parse_ip(host);
	} else if (net_resolve(host, &ip) == 0) {
		uicat(msg, "dns failed");
		return 0;
	}
	fllen = 0;
	if (tcp_connect(0, ip, 21) == 0) {
		uicat(msg, "connect 21 failed");
		return 0;
	}
	if (ftp_line(0, line, 300, 2000) == 0) {
		uicat(msg, "no greeting");
		tcp_close(0);
		return 0;
	}
	if (msg != 0) {
		uicat(msg, line);
	}
	ftp_sendcmd(0, "USER anonymous\r\n", line, 300, 2000);
	ftp_sendcmd(0, "PASS myos@myos\r\n", line, 300, 2000);
	code = (line[0] - '0') * 100 + (line[1] - '0') * 10 + (line[2] - '0');
	if (code != 230 && code != 202) {
		uicat(msg, " login failed");
		tcp_close(0);
		return 0;
	}
	ftp_sendcmd(0, "TYPE I\r\n", line, 300, 1500);
	ftp_sendcmd(0, "PASV\r\n", line, 300, 2000);
	/* 解析 227 (h1,h2,h3,h4,p1,p2) */
	dip = 0;
	port = 0;
	{
		int v[6], nv = 0, cur = 0, have = 0;
		for (i = 0; line[i] != 0 && nv < 6; i++) {
			if ('0' <= line[i] && line[i] <= '9') {
				cur = cur * 10 + (line[i] - '0');
				have = 1;
			} else if (have != 0) {
				v[nv] = cur;
				nv++;
				cur = 0;
				have = 0;
			}
		}
		if (nv < 6) {
			uicat(msg, " pasv parse failed");
			tcp_close(0);
			return 0;
		}
		dip = (v[0] << 24) | (v[1] << 16) | (v[2] << 8) | v[3];
		port = v[4] * 256 + v[5];
	}
	if (dip == 0 || port == 0) {
		uicat(msg, " pasv null");
		tcp_close(0);
		return 0;
	}
	if (tcp_connect(1, dip, port) == 0) {
		uicat(msg, " data connect failed");
		tcp_close(0);
		return 0;
	}
	/* LIST */
	n = 0;
	cmd[n++] = 'L';
	cmd[n++] = 'I';
	cmd[n++] = 'S';
	cmd[n++] = 'T';
	if (dir != 0 && dir[0] != 0 && dir[0] != '/') {
		cmd[n++] = ' ';
		for (i = 0; dir[i] != 0 && n < 280; i++) {
			cmd[n++] = dir[i];
		}
	}
	cmd[n++] = 0x0d;
	cmd[n++] = 0x0a;
	cmd[n] = 0;
	tcp_write(0, (unsigned char *) cmd, n);
	ftp_line(0, line, 300, 2000);		/* 150 */
	/* 读数据连接 */
	om = 0;
	for (i = 0; i < 20; i++) {
		int got = 0;
		r = tcp_read(1, (unsigned char *) out + om, omax - om - 1, 1500, &got);
		if (got <= 0) {
			break;
		}
		om += got;
		if (om >= omax - 1) {
			break;
		}
		if (tcp_state_get(1) == 3) {
			break;
		}
	}
	out[om] = 0;
	tcp_close(1);
	ftp_line(0, line, 300, 2000);		/* 226 */
	ftp_sendcmd(0, "QUIT\r\n", line, 300, 800);
	tcp_close(0);
	if (om == 0) {
		uicat(msg, " empty listing");
		return 0;
	}
	uicat(msg, " ok, ");
	{
		char t[12];
		uinum(t, om);
		uicat(msg, t);
		uicat(msg, " bytes");
	}
	return 1;
}

void ftp_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct FT *d;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int msg, x, y, i, c;
	char s[80];

	(void) dummy;
	(void) arg;
	d = (struct FT *) memman_alloc_4k(memman, sizeof(struct FT));
	if (d == 0) {
		gui_close_self(sht);
		return;
	}
	d->sht = sht;
	d->nhost = 0;
	d->host[0] = 0;
	d->editing = 1;
	d->tlen = 0;
	d->text[0] = 0;
	d->msg[0] = 0;
	task->cons = 0;
	{
		char *h = "ftp.gnu.org";
		for (i = 0; h[i] != 0; i++) {
			d->host[i] = h[i];
		}
		d->host[i] = 0;
		d->nhost = i;
	}
	{
		char *m = "type host then Enter";
		for (i = 0; m[i] != 0; i++) {
			d->msg[i] = m[i];
		}
		d->msg[i] = 0;
	}
	ft_draw(d);
	/* 打开即列一次默认服务器 */
	{
		static char out[2048];
		char m[48];
		d->tlen = 0;
		d->text[0] = 0;
		ft_add(d, "GET LISTING FROM ");
		ft_add(d, d->host);
		ft_add(d, "\n\n");
		ft_draw(d);
		m[0] = 0;
		if (ftp_list_dir(d->host, 0, out, 2047, m, 47) != 0) {
			ft_add(d, out);
		} else {
			ft_add(d, "-- failed --\n");
		}
		d->msg[0] = 0;
		for (i = 0; i < 46 && m[i] != 0; i++) {
			d->msg[i] = m[i];
		}
		d->msg[i] = 0;
		ft_draw(d);
	}

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();
		if (msg == U2_CLICK) {
			io_cli();
			x = fifo32_get(&task->fifo);
			y = fifo32_get(&task->fifo);
			io_sti();
			if (26 <= y && y <= 46) {
				if (x >= FT_W - 66) {
					/* List 按钮 */
					msg = 256 + 0x0d;
				} else {
					d->editing = 1;
					ft_draw(d);
					continue;
				}
			} else {
				d->editing = 0;
				ft_draw(d);
				continue;
			}
		}
		if (msg == 256 + 0x0d || msg == 256 + 0x0a) {
			static char out[2048];
			char m[48];
			d->tlen = 0;
			d->text[0] = 0;
			ft_add(d, "GET LISTING FROM ");
			ft_add(d, d->host);
			ft_add(d, "\n\n");
			ft_draw(d);
			m[0] = 0;
			if (ftp_list_dir(d->host, 0, out, 2047, m, 47) != 0) {
				ft_add(d, out);
				ft_add(d, "\n");
			} else {
				ft_add(d, "-- failed --\n");
			}
			d->msg[0] = 0;
			for (i = 0; i < 46 && m[i] != 0; i++) {
				d->msg[i] = m[i];
			}
			d->msg[i] = 0;
			ft_draw(d);
		} else if (256 <= msg && msg <= 511) {
			c = msg - 256;
			if (d->editing != 0) {
				if (c == 8) {
					if (d->nhost > 0) {
						d->nhost--;
						d->host[d->nhost] = 0;
					}
				} else if (0x20 <= c && c <= 0x7e && d->nhost < 60) {
					d->host[d->nhost] = c;
					d->nhost++;
					d->host[d->nhost] = 0;
				}
				ft_draw(d);
			}
		} else if (msg == U2_CLOSE) {
			memman_free_4k(memman, (unsigned int) d, sizeof(struct FT));
			gui_close_self(sht);
		}
	}
	return;
}

void ui_open_ftp(void)
{
	struct TASK *task;
	gui_open((int) &ftp_task, "FTP Client", FT_W, FT_H, 0, 0, &task);
	return;
}
/* ===================================================================
 *  SSH / Telnet 终端（SSH 只做协议横幅与端口探测，Telnet 可交互）
 * =================================================================== */
#define SH_W		660
#define SH_H		460
#define SH_TXT_MAX	2048

struct SH {
	struct SHEET *sht;
	char host[64];
	int nhost;
	int port;
	int connected;
	int editing;
	char text[SH_TXT_MAX];
	int tlen;
	char msg[48];
};

static void sh_add(struct SH *d, char *s)
{
	int i;
	for (i = 0; s[i] != 0 && d->tlen < SH_TXT_MAX - 2; i++) {
		d->text[d->tlen] = s[i];
		d->tlen++;
	}
	d->text[d->tlen] = 0;
	return;
}

static void sh_draw(struct SH *d)
{
	struct SHEET *sht = d->sht;
	unsigned char *buf = sht->buf;
	int w = SH_W;
	int i, x, y, ty, k, cw, col;
	char s[128];
	char t[16];
	char *p;

	boxfill8(buf, w, COL8_c6c6c6, 0, 20, w - 1, SH_H - 1);
	boxfill8(buf, w, COL8_ffffff, 6, 26, w - 80, 46);
	putfonts8_asc(buf, w, 10, 31, COL8_000000, d->host);
	if (d->editing != 0) {
		x = 10 + d->nhost * 8;
		boxfill8(buf, w, COL8_000000, x, 30, x + 1, 42);
	}
	boxfill8(buf, w, COL8_a0a0a0, w - 72, 26, w - 8, 46);
	putfonts8_asc(buf, w, w - 64, 31, COL8_000000, "Connect");
	/* 终端区 */
	boxfill8(buf, w, COL8_000000, 6, 50, w - 8, SH_H - 24);
	p = d->text;
	if (d->tlen == 0) {
		putfonts8_asc(buf, w, 14, 58, COL8_848484, "host:port  (default port 22 = SSH, 23 = Telnet)");
	} else {
		cw = (w - 24) / 8;
		ty = 56;
		i = 0;
		while (p[i] != 0 && ty < SH_H - 30) {
			k = 0;
			col = 0;
			while (p[i] != 0 && p[i] != '\n' && col < cw) {
				s[k] = p[i];
				k++;
				col++;
				i++;
			}
			s[k] = 0;
			y = ty;
			if (s[0] != 0) {
				putfonts8_asc(buf, w, 12, y, COL8_00ff00, s);
			}
			ty += 14;
			if (p[i] == '\n') {
				i++;
			}
		}
	}
	boxfill8(buf, w, COL8_c6c6c6, 0, SH_H - 20, w - 1, SH_H - 1);
	putfonts8_asc(buf, w, 8, SH_H - 16, COL8_3c3c3c, d->msg);
	sheet_refresh(sht, 0, 20, w, SH_H);
	return;
}

/* 连接并读横幅 */
static int sh_connect(struct SH *d)
{
	unsigned int ip;
	int got, i, n;
	char tmp[600];
	char s[80];

	d->connected = 0;
	d->tlen = 0;
	d->text[0] = 0;
	if (net_ready == 0) {
		sh_add(d, "no network (run dhcp first)\n");
		return 0;
	}
	/* 解析 host[:port] */
	{
		char h[64];
		int port = 0, k = 0, hasp = 0;
		for (i = 0; d->host[i] != 0 && k < 60; i++) {
			if (d->host[i] == ':' && hasp == 0) {
				hasp = 1;
				continue;
			}
			if (hasp != 0) {
				if ('0' <= d->host[i] && d->host[i] <= '9') {
					port = port * 10 + (d->host[i] - '0');
				}
			} else {
				h[k] = d->host[i];
				k++;
			}
		}
		h[k] = 0;
		if (port == 0) {
			port = 22;
		}
		d->port = port;
		ip = 0;
		if ('0' <= h[0] && h[0] <= '9') {
			ip = net_parse_ip(h);
		} else if (net_resolve(h, &ip) == 0) {
			sh_add(d, "dns failed: ");
			sh_add(d, h);
			sh_add(d, "\n");
			return 0;
		}
		sh_add(d, "connecting ");
		sh_add(d, h);
		sh_add(d, " ...\n");
		sh_draw(d);
		if (tcp_connect(0, ip, port) == 0) {
			sh_add(d, "connection refused / timeout\n");
			return 0;
		}
	}
	d->connected = 1;
	sh_add(d, "connected. remote banner:\n");
	got = 0;
	tcp_read(0, (unsigned char *) tmp, 560, 1200, &got);
	if (got > 0) {
		tmp[got] = 0;
		sh_add(d, tmp);
		if (tmp[got - 1] != '\n') {
			sh_add(d, "\n");
		}
	} else {
		sh_add(d, "(no banner)\n");
	}
	if (d->port == 22) {
		sh_add(d, "\nNOTE: full SSH needs AES/SHA2 crypto which MyOS 10.0\n");
		sh_add(d, "does not have. Only the protocol banner is shown.\n");
		sh_add(d, "Use port 23 (Telnet) for a real interactive session.\n");
	} else {
		sh_add(d, "\nTelnet mode: type to send. Enter = CR.\n");
	}
	return 1;
}

void ssh_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	struct SH *d;
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TIMER *timer;
	int msg, x, y, i, c, got;
	char tmp[400];

	(void) dummy;
	(void) arg;
	d = (struct SH *) memman_alloc_4k(memman, sizeof(struct SH));
	if (d == 0) {
		gui_close_self(sht);
		return;
	}
	d->sht = sht;
	d->editing = 1;
	d->connected = 0;
	d->port = 22;
	d->tlen = 0;
	d->text[0] = 0;
	d->msg[0] = 0;
	task->cons = 0;
	{
		char *h = "telehack.com:23";
		for (i = 0; h[i] != 0; i++) {
			d->host[i] = h[i];
		}
		d->host[i] = 0;
		d->nhost = i;
	}
	{
		char *m = "Enter = connect";
		for (i = 0; m[i] != 0; i++) {
			d->msg[i] = m[i];
		}
		d->msg[i] = 0;
	}
	timer = timer_alloc();
	timer_init(timer, &task->fifo, 2);
	timer_settime(timer, 200);
	sh_draw(d);
	sh_connect(d);
	sh_draw(d);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
			continue;
		}
		msg = fifo32_get(&task->fifo);
		io_sti();
		if (msg == 2) {
			if (d->connected != 0) {
				got = 0;
				tcp_read(0, (unsigned char *) tmp, 380, 20, &got);
				if (got > 0) {
					tmp[got] = 0;
					sh_add(d, tmp);
					sh_draw(d);
				}
				if (tcp_state_get(0) == 3) {
					sh_add(d, "\n-- connection closed --\n");
					d->connected = 0;
					sh_draw(d);
				}
			}
		} else if (msg == U2_CLICK) {
			io_cli();
			x = fifo32_get(&task->fifo);
			y = fifo32_get(&task->fifo);
			io_sti();
			if (26 <= y && y <= 46) {
				if (x >= SH_W - 72) {
					msg = 256 + 0x0d;
				} else {
					d->editing = 1;
					sh_draw(d);
					continue;
				}
			} else {
				d->editing = 0;
				sh_draw(d);
				continue;
			}
		}
		if (msg == 256 + 0x0d) {
			if (d->connected == 0) {
				sh_connect(d);
			} else {
				tcp_write(0, (unsigned char *) "\r\n", 2);
			}
			sh_draw(d);
		} else if (256 <= msg && msg <= 511) {
			c = msg - 256;
			if (d->connected != 0) {
				unsigned char ch = c;
				tcp_write(0, &ch, 1);
			} else if (d->editing != 0) {
				if (c == 8) {
					if (d->nhost > 0) {
						d->nhost--;
						d->host[d->nhost] = 0;
					}
				} else if (0x20 <= c && c <= 0x7e && d->nhost < 60) {
					d->host[d->nhost] = c;
					d->nhost++;
					d->host[d->nhost] = 0;
				}
				sh_draw(d);
			}
		} else if (msg == U2_CLOSE) {
			if (d->connected != 0) {
				tcp_close(0);
			}
			memman_free_4k(memman, (unsigned int) d, sizeof(struct SH));
			gui_close_self(sht);
		}
	}
	return;
}

void ui_open_ssh(void)
{
	struct TASK *task;
	gui_open((int) &ssh_task, "SSH / Telnet", SH_W, SH_H, 0, 0, &task);
	return;
}

/* ===================================================================
 *  SMB2 协议探测（NEGOTIATE）—— 报告服务器是否支持 SMB 及方言
 * =================================================================== */
int smb_probe(char *host, char *out, int omax, char *msg, int msz)
{
	unsigned char req[256];
	unsigned char rsp[1024];
	unsigned int ip;
	int i, n, got, port, st, dia, sm, cnt;

	if (msg != 0 && msz > 0) {
		msg[0] = 0;
	}
	out[0] = 0;
	if (net_ready == 0) {
		uicat(msg, "no network");
		return 0;
	}
	ip = 0;
	if ('0' <= host[0] && host[0] <= '9') {
		ip = net_parse_ip(host);
	} else if (net_resolve(host, &ip) == 0) {
		uicat(msg, "dns failed");
		return 0;
	}
	port = 445;
	if (tcp_connect(0, ip, port) == 0) {
		uicat(msg, "connect 445 failed");
		return 0;
	}
	/* NetBIOS session header */
	n = 0;
	req[n++] = 0;
	req[n++] = 0;
	req[n++] = 0;
	req[n++] = 160;			/* 长度占位（下面修正） */
	/* SMB2 header */
	req[n++] = 0xfe;
	req[n++] = 'S';
	req[n++] = 'M';
	req[n++] = 'B';
	{
		int h = n;
		for (i = 0; i < 60; i++) {
			req[n++] = 0;
		}
		req[h] = 64;					/* StructureSize */
	}
	/* Negotiate request body */
	{
		int b = n;
		req[b + 0] = 36;				/* StructureSize */
		req[b + 1] = 0;
		req[b + 2] = 2;					/* DialectCount */
		req[b + 3] = 0;
		req[b + 4] = 1;					/* SecurityMode = signing enabled */
		req[b + 5] = 0;
		req[b + 6] = 0;
		req[b + 7] = 0;
		for (i = 8; i < 24; i++) {		/* Capabilities + ClientGuid */
			req[b + i] = 0;
		}
		req[b + 32] = 0x02;				/* SMB 2.0.2 */
		req[b + 33] = 0x02;
		req[b + 34] = 0x10;				/* SMB 2.1 */
		req[b + 35] = 0x02;
		n = b + 36;
	}
	/* 修正 NetBIOS 长度（后 3 字节，大端） */
	{
		int len = n - 4;
		req[1] = (len >> 16) & 0xff;
		req[2] = (len >> 8) & 0xff;
		req[3] = len & 0xff;
	}
	if (tcp_write(0, req, n) == 0) {
		uicat(msg, "send failed");
		tcp_close(0);
		return 0;
	}
	got = 0;
	tcp_read(0, rsp, 1000, 2000, &got);
	if (got < 68) {
		uicat(msg, "no smb2 reply");
		tcp_close(0);
		return 0;
	}
	/* 跳过 4 字节 NetBIOS 头 */
	{
		int o = 4;
		if (rsp[o] != 0xfe || rsp[o + 1] != 'S') {
			uicat(msg, "not smb2");
			tcp_close(0);
			return 0;
		}
		st = rsp[o + 8] | (rsp[o + 9] << 8) | (rsp[o + 10] << 16) | (rsp[o + 11] << 24);
		/* negotiate 响应 body 从 o+64 开始 */
		dia = rsp[o + 68] | (rsp[o + 69] << 8);
		sm = rsp[o + 70] | (rsp[o + 71] << 8);
		cnt = rsp[o + 72] | (rsp[o + 73] << 8);
		uicat(out, "SMB2 NEGOTIATE ok\n  status      = ");
		{
			char t[16];
			uinum(t, st);
			uicat(out, t);
		}
		uicat(out, "\n  dialect     = 0x");
		{
			char hx[8];
			int v = dia, k = 0;
			char *hd = "0123456789abcdef";
			hx[k++] = hd[(v >> 12) & 15];
			hx[k++] = hd[(v >> 8) & 15];
			hx[k++] = hd[(v >> 4) & 15];
			hx[k++] = hd[v & 15];
			hx[k] = 0;
			uicat(out, hx);
		}
		uicat(out, "\n  securityMode= ");
		{
			char t[16];
			uinum(t, sm);
			uicat(out, t);
		}
		uicat(out, "\n  secBuffers  = ");
		{
			char t[16];
			uinum(t, cnt);
			uicat(out, t);
		}
		uicat(out, "\n");
	}
	tcp_close(0);
	uicat(msg, "ok");
	return 1;
}

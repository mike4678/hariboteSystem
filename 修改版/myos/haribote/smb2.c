/* smb2.c : SMB2 客户端（NTLMv2 认证 + TreeConnect + 目录列举）
 *
 * 依赖 crypt.c（MD4/MD5/HMAC-MD5）与 ntlm.c（NTLM/NTv2 哈希）。
 * 帧布局对照 MS-SMB2 / MS-NLMP / MS-NRPC(SPNEGO)。
 *
 * 对外：
 *   int smb2_login(char *host, char *user, char *pass, char *share,
 *                  char *out, int omax, char *msg, int msz);
 * 返回 1=已登录并完成 TreeConnect；0=失败，细节写 msg/out。
 */
#include "bootpack.h"
#include <string.h>

/* ---------------- 小端写入 ---------------- */
static void w16(unsigned char *p, unsigned int v) { p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; }
static void w32(unsigned char *p, unsigned int v)
{
	p[0] = v & 0xff; p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff; p[3] = (v >> 24) & 0xff;
}
static void w64(unsigned char *p, unsigned long long v)
{
	int i;
	for (i = 0; i < 8; i++) { p[i] = (unsigned char) (v >> (8 * i)); }
}
static int r16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned int r32(const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}
static unsigned long long r64(const unsigned char *p)
{
	return (unsigned long long) r32(p) | ((unsigned long long) r32(p + 4) << 32);
}

/* 简单 LCG，生成 8 字节客户端挑战 */
static unsigned int g_lcg = 123456789u;
static void client_challenge(unsigned char out[8])
{
	int i;
	for (i = 0; i < 8; i++) {
		g_lcg = g_lcg * 1103515245u + 12345u;
		out[i] = (unsigned char) (g_lcg >> 16);
	}
}

/* ---------------- SPNEGO DER ---------------- */
/* 在 buf 写入 TLV(tag, content)，返回总长 */
static int der_tlv(unsigned char *buf, int tag, const unsigned char *c, int clen)
{
	int l;
	if (clen < 128) { buf[0] = (unsigned char) tag; buf[1] = (unsigned char) clen; l = 2; }
	else if (clen < 256) { buf[0] = (unsigned char) tag; buf[1] = 0x81; buf[2] = (unsigned char) clen; l = 3; }
	else { buf[0] = (unsigned char) tag; buf[1] = 0x82; buf[2] = (unsigned char) (clen >> 8); buf[3] = (unsigned char) clen; l = 4; }
	if (clen > 0) { memcpy(buf + l, c, clen); }
	return l + clen;
}

/* NTLM OID 1.3.6.1.4.1.311.2.2.10 */
static const unsigned char OID_NTLM[10] = {
	0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x02, 0x0a
};
/* SPNEGO OID 1.3.6.1.5.5.2 */
static const unsigned char OID_SPNEGO[6] = { 0x2b, 0x06, 0x01, 0x05, 0x05, 0x02 };

/* 把 NTLMSSP 报文包成 SPNEGO 令牌。
 * leg=1: GSSAPI 包裹的 NegTokenInit（0x60{0x06 OID_SPNEGO, a0{0x30{...}}}）
 * leg=3: 裸 NegTokenResp（0xa1{0x30{a2{0x04{ntlm}}}}}）
 * 返回写入字节数，<0 缓冲不足。
 */
static int spnego_wrap(int leg, const unsigned char *ntlm, int nlen,
		       unsigned char *out, int omax)
{
	unsigned char oidN[12], mechseq[20], mechtype[24], oct[320], mechtoken[330];
	unsigned char bodyinner[400], body[420], inner[400], gss[420];
	int m, s, t, q, mt, bl, innerlen, os, o;

	q = der_tlv(oct, 0x04, ntlm, nlen);			/* OCTET STRING */
	mt = der_tlv(mechtoken, 0xa2, oct, q);			/* A2 mechToken */

	if (leg == 1) {
		m = der_tlv(oidN, 0x06, OID_NTLM, sizeof(OID_NTLM));
		s = der_tlv(mechseq, 0x30, oidN, m);
		t = der_tlv(mechtype, 0xa0, mechseq, s);
		/* NegTokenInit: a0{ 30{ mechType(a0{30{OID}}), mechToken(a2{04}) } } */
		memcpy(bodyinner, mechtype, t);
		memcpy(bodyinner + t, mechtoken, mt);
		bl = der_tlv(body, 0x30, bodyinner, t + mt);
		innerlen = der_tlv(inner, 0xa0, body, bl);
		os = der_tlv(gss + 2, 0x06, OID_SPNEGO, sizeof(OID_SPNEGO));
		memcpy(gss + 2 + os, inner, innerlen);
		o = der_tlv(gss, 0x60, gss + 2, os + innerlen);
		if (omax < o) { return -1; }
		memcpy(out, gss, o);
		return o;
	}
	innerlen = der_tlv(inner, 0x30, mechtoken, mt);
	o = der_tlv(out, 0xa1, inner, innerlen);
	return o;
}

/* 解析 DER 长度，返回推进后的位置，长度写入 *out */
static int der_len(const unsigned char *p, int j, int *out)
{
	int n = p[j] & 0x7f;
	if (p[j] < 128) { *out = p[j]; return j + 1; }
	if (n == 1) { *out = p[j + 1]; return j + 2; }
	if (n == 2) { *out = (p[j + 1] << 8) | p[j + 2]; return j + 3; }
	*out = 0; return j + 1;
}

/* 从 NegTokenResp 缓冲中取出 NTLMSSP 报文，返回长度，-1 失败。
 * 结构 0xa1{0x30{ a0 negResult, a1 supportedMech, a2 responseToken{0x04} }}，
 * 需要跳过 a0/a1 兄弟元素定位到 a2。 */
static int spnego_unwrap(const unsigned char *buf, int blen,
			 unsigned char *ntlm, int nmax)
{
	const unsigned char *p = buf;
	int j = 0, qlen, ln;
	{ char t[16]; uinum(t, blen); ndbg("unwrap blen="); ndbg(t); }
	{ char t[16]; uinum(t, p[0]); ndbg(" p0="); ndbg(t); ndbg("\n"); }

	if (blen < 2 || p[0] != 0xa1) { return -1; }
	j = 1; j += (p[1] >= 128) ? 2 : 1;
	if (p[j] != 0x30) { return -1; }
	j += 1; j += (p[j] >= 128) ? 2 : 1;
	while (j < blen) {
		unsigned char tag = p[j];
		j += 1;
		j = der_len(p, j, &ln);
		if (tag == 0xa2) {
			if (p[j] != 0x04) { return -1; }
			j += 1;
			j = der_len(p, j, &qlen);
			if (qlen > nmax) { return -1; }
			memcpy(ntlm, p + j, qlen);
			return qlen;
		}
		j += ln;
	}
	return -1;
}

/* ---------------- NTLMSSP 报文 ---------------- */
#define NTLM_FLAGS 0xa0880205

/* Type1 协商报文；返回长度 */
static int ntlm_type1(unsigned char *out, int omax)
{
	int n = 0;
	if (omax < 40) { return -1; }
	memcpy(out + n, "NTLMSSP\x00", 8);
	w32(out + 8, 1);					/* MessageType @8 */
	w32(out + 12, NTLM_FLAGS);				/* NegotiateFlags @12 */
	/* DomainNameBuf / WorkstationBuf 全空 */
	w16(out + 16, 0); w16(out + 18, 0); w32(out + 20, 0);
	w16(out + 24, 0); w16(out + 26, 0); w32(out + 28, 0);
	return 32;
}

/* 解析 Type2 挑战：取 serverChallenge[8] 与 targetInfo（拷到 av_out）。
 * 返回 targetInfo 长度，-1 失败。
 */
static int ntlm_type2_parse(const unsigned char *t2, int t2len,
			    unsigned char chal[8], unsigned char *av_out, int avmax)
{
	unsigned int ti_off, ti_len;
	if (t2len < 40) { return -1; }
	if (memcmp(t2, "NTLMSSP\x00", 8) != 0) { return -1; }
	memcpy(chal, t2 + 24, 8);
	ti_len = r16(t2 + 40);
	ti_off = r32(t2 + 44);
	if (ti_len == 0 || ti_off + ti_len > (unsigned int) t2len) { return 0; }
	if (ti_len > (unsigned int) avmax) { return -1; }
	memcpy(av_out, t2 + ti_off, ti_len);
	return (int) ti_len;
}

/* 构造 Type3 认证报文。
 * ntlm=NTLM 哈希, nt v2=NTv2 哈希; chal=服务器挑战(8); av=目标信息(可空)。
 * 返回 Type3 长度。
 */
static int ntlm_type3(const unsigned char ntlm[16], const unsigned char ntv2[16],
		      const char *user, const char *domain,
		      const unsigned char chal[8], const unsigned char *av, int avlen,
		      unsigned char *out, int omax)
{
	unsigned char temp[300], ntproof[16], ntresp[300], lmresp[24];
	unsigned char cchal[8];
	int tlen = 0, nl = 0, ll = 0, ul = 0, dl = 0;
	unsigned char u16u[64], u16d[64];
	int i, n = 0;

	/* ---- 组装 v2 Blob ---- */
	client_challenge(cchal);
	temp[tlen++] = 0x01; temp[tlen++] = 0x01;
	temp[tlen++] = 0; temp[tlen++] = 0;			/* Reserved1 */
	temp[tlen++] = 0; temp[tlen++] = 0; temp[tlen++] = 0; temp[tlen++] = 0; /* Reserved2 */
	for (i = 0; i < 8; i++) { temp[tlen++] = 0; }	/* TimeStamp（用 0，服务器可接受） */
	memcpy(temp + tlen, cchal, 8); tlen += 8;
	temp[tlen++] = 0; temp[tlen++] = 0; temp[tlen++] = 0; temp[tlen++] = 0; /* Reserved */
	if (av != 0 && avlen > 0) {
		memcpy(temp + tlen, av, avlen); tlen += avlen;
	}
	/* ntProof = HMAC-MD5(ntv2, chal + temp) */
	{
		unsigned char hbuf[320];
		memcpy(hbuf, chal, 8);
		memcpy(hbuf + 8, temp, tlen);
		hmac_md5(ntv2, 16, hbuf, 8 + tlen, ntproof);
	}
	/* ntResp = ntProof + temp */
	memcpy(ntresp, ntproof, 16);
	memcpy(ntresp + 16, temp, tlen);
	nl = 16 + tlen;
	/* lmResp = HMAC-MD5(ntv2, chal + cchal) + cchal */
	{
		unsigned char lbuf[16];
		memcpy(lbuf, chal, 8);
		memcpy(lbuf + 8, cchal, 8);
		hmac_md5(ntv2, 16, lbuf, 16, lmresp);
		memcpy(lmresp + 16, cchal, 8);
		ll = 24;
	}

	/* UTF-16LE 用户名/域 */
	for (i = 0; user[i] != 0 && ul < 62; i++) { u16u[ul] = (unsigned char) user[i]; u16u[ul + 1] = 0; ul += 2; }
	for (i = 0; domain[i] != 0 && dl < 62; i++) { u16d[dl] = (unsigned char) domain[i]; u16d[dl + 1] = 0; dl += 2; }

	if (omax < 120 + nl + ll + ul + dl) { return -1; }

	memcpy(out + n, "NTLMSSP\x00", 8); n += 8;
	w32(out + 8, 3);					/* MessageType @8 */
	/* 数据段按 64 字节头部基准排布 */
	{
		unsigned char data[600];
		int dp = 0;
		unsigned int off_lm = 64, off_nt, off_dm, off_us;
		memcpy(data + dp, lmresp, ll); dp += ll;
		memcpy(data + dp, ntresp, nl); dp += nl;
		memcpy(data + dp, u16d, dl); dp += dl;
		memcpy(data + dp, u16u, ul); dp += ul;
		off_nt = off_lm + ll;
		off_dm = off_nt + nl;
		off_us = off_dm + dl;
		/* LmResponse @12: len/max/off */
		w16(out + 12, ll); w16(out + 14, ll); w32(out + 16, off_lm);
		/* NtResponse @20 */
		w16(out + 20, nl); w16(out + 22, nl); w32(out + 24, off_nt);
		/* DomainName @28 */
		w16(out + 28, dl); w16(out + 30, dl); w32(out + 32, off_dm);
		/* UserName @36 */
		w16(out + 36, ul); w16(out + 38, ul); w32(out + 40, off_us);
		/* Workstation @44 空 */
		w16(out + 44, 0); w16(out + 46, 0); w32(out + 48, 0);
		/* SessionKey @52 空 */
		w16(out + 52, 0); w16(out + 54, 0); w32(out + 56, 0);
		w32(out + 60, NTLM_FLAGS);			/* Flags @60 */
		memcpy(out + 64, data, dp);
		n = 64 + dp;
	}
	return n;
}

/* ---------------- SMB2 帧头与收发 ---------------- */
static int smb2_hdr(unsigned char *f, int cmd, unsigned long long sid,
		    unsigned int tid, unsigned long long msgid, int bodylen)
{
	memset(f, 0, 64);
	f[0] = 0xfe; f[1] = 'S'; f[2] = 'M'; f[3] = 'B';
	w16(f + 4, 64);					/* StructureSize */
	w16(f + 6, 1);					/* CreditCharge */
	w32(f + 8, 0);					/* Status @8 请求置 0 */
	w16(f + 12, cmd);				/* Command @12 */
	w16(f + 14, 127);				/* CreditRequestResponse @14 */
	w32(f + 16, 0);				/* Flags @16 */
	w32(f + 20, 0);				/* NextCommand @20 */
	w64(f + 24, msgid);				/* MessageId @24 */
	w32(f + 32, 0);				/* Reserved @32 */
	w32(f + 36, tid);				/* TreeId @36 */
	w64(f + 40, sid);				/* SessionId @40 */
	return 64 + bodylen;
}

/* 帧 hex 串口转储（真机取证：QEMU -serial file:trace.log，逐帧 diff） */
static char g_dump[3000];
static void smb_dump(const char *tag, const unsigned char *p, int n)
{
	static const char *h = "0123456789abcdef";
	int k = 0, i;
	if (tag != 0) {
		while (*tag != 0 && k < 2800) { g_dump[k++] = *tag++; }
	}
	g_dump[k++] = '\n';
	for (i = 0; i < n && k < 2980; i++) {
		g_dump[k++] = h[(p[i] >> 4) & 15];
		g_dump[k++] = h[p[i] & 15];
		g_dump[k++] = ' ';
	}
	g_dump[k++] = '\n';
	g_dump[k] = 0;
	ndbg(g_dump);
}

/* 会话级 MessageId 计数器。
 * SMB2 规定每个请求的 MessageId 必须唯一；Samba 遇到重复的 MessageId 会当成
 * 上一请求的重传直接丢弃、不回包，表现就是分块写第二块起永久超时。
 * 1..7 已固定用于 nego/leg1/leg3/tree/create/qdir/read，写循环从这里续号。 */
/* 注意：这里不能带初值。带初值的 64 位全局量会让 cc1 生成 ".quad"，gas2nask 不认。 */
static unsigned long long g_msgid;

/* 最近一次发出的帧，用于超时重发（QEMU 用户态 NAT 偶发丢包时的兜底）。
 * g_lastseq 是这一帧的发送起始序号：重传必须沿用，否则服务器按序号判为空洞丢弃。 */
static unsigned char g_lasttx[1600];
static int g_lastlen = 0;
static unsigned int g_lastseq = 0;

static int smb2_send(int slot, unsigned char *f, int total)
{
	/* NetBIOS 前缀和 SMB 报文合成一个 TCP 段发出：
	 * 分成两个段（4 字节 + 报文）时，Samba 偶尔会把这种碎段当异常直接 RST 掉。 */
	static unsigned char tx[8500];
	int i;

	if (total <= 0 || total + 4 > (int) sizeof(tx)) {
		return 0;
	}
	tx[0] = 0;
	tx[1] = (total >> 16) & 0xff;
	tx[2] = (total >> 8) & 0xff;
	tx[3] = total & 0xff;
	for (i = 0; i < total; i++) {
		tx[4 + i] = f[i];
	}
	if (total <= (int) sizeof(g_lasttx)) {
		memcpy(g_lasttx, f, total);
		g_lastlen = total;
		g_lastseq = tcp_seq_get(slot);
	} else {
		g_lastlen = 0;
	}
	if (tcp_write(slot, tx, total + 4) == 0) { return 0; }
	smb_dump("TX", f, total);
	return 1;
}

/* 收一个 SMB 报文，剥掉 4 字节 NetBIOS 长度前缀，使 rsp[0]=fe。
 * 返回 1 成功，0 失败；*got 回写消息长度。
 * 超时（一字节都没收到）时按原样重发上一帧，最多 3 次。 */
static int smb2_recv(int slot, unsigned char *rsp, int rmax, int *got)
{
	int i, tries = 0;

retry:
	if (tcp_read(slot, rsp, rmax, 6000, got) == 0) { return 0; }
	if (*got == 0) {
		if (g_lastlen > 0 && tries < 3) {
			tries++;
			ndbg("retx\n");
			/* 关键：把发送序号拨回这一帧的起点再重发，等价于 TCP 重传 */
			tcp_seq_set(slot, g_lastseq);
			smb2_send(slot, g_lasttx, g_lastlen);
			goto retry;
		}
		return 0;
	}
	if (*got < 4) { return 0; }
	for (i = 4; i < *got; i++) { rsp[i - 4] = rsp[i]; }
	*got -= 4;
	smb_dump("RX", rsp, *got);
	return 1;
}

/* SMB1 方言探测包（impacket negotiateSessionWildcard 实测字节，69 字节）。
 * 现代 SMB 服务器必须先收到这个 ff SMB 协商，才会接受后续 SMB2 协商；
 * 直连发 fe SMB2 协商会被直接重置连接。 */
static const unsigned char SMB1_NEGO[69] = {
	0xFF, 0x53, 0x4D, 0x42, 0x72, 0x00, 0x00, 0x00, 0x00, 0x18, 0x01, 0xC8,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x22, 0x00, 0x02,
	0x4E, 0x54, 0x20, 0x4C, 0x4D, 0x20, 0x30, 0x2E, 0x31, 0x32, 0x00, 0x02,
	0x53, 0x4D, 0x42, 0x20, 0x32, 0x2E, 0x30, 0x30, 0x32, 0x00, 0x02, 0x53,
	0x4D, 0x42, 0x20, 0x32, 0x2E, 0x3F, 0x3F, 0x3F, 0x00
};

static int smb1_wildcard(int slot, unsigned char *rsp, int rmax, int *got)
{
	if (smb2_send(slot, (unsigned char *) SMB1_NEGO, 69) == 0) { return 0; }
	return smb2_recv(slot, rsp, rmax, got);
}

/* 协商：返回 1 成功，填 dialect；0 失败 */
static int smb2_negotiate(int slot, unsigned char *rsp, int rmax, int *dialect)
{
	unsigned char req[256];
	int n, got;

	memset(req, 0, sizeof(req));
	/* MessageId 必须非 0：部分 Samba 版本对 msgId=0 的协商帧直接重置连接。
	 * 序列：协商 1 → leg1 2 → leg3 3 → TreeConnect 4 → Create 5 → QDir 6。 */
	n = smb2_hdr(req, 0, 0, 0, 1, 42);
	{
		int b = 64;
		unsigned char guid[16];
		w16(req + b, 36);				/* StructureSize */
		w16(req + b + 2, 1);				/* DialectCount（仅 2.1） */
		w16(req + b + 4, 1);				/* SecurityMode */
		w16(req + b + 6, 0);				/* Reserved */
		w32(req + b + 8, 0x40);			/* Capabilities */
		client_challenge(guid);
		client_challenge(guid + 8);
		memcpy(req + b + 12, guid, 16);		/* ClientGuid @12（impacket 布局） */
		/* ClientStartTime @28 保持 0 */
		w16(req + b + 36, 0x0210);			/* DialectRevisions[0] SMB 2.1 @36 */
		n = b + 38;
	}
	if (smb2_send(slot, req, n) == 0) { return 0; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return 0; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return 0; }
	if (got < 68) { return 0; }
	*dialect = r16(rsp + 68);
	return 1;
}

/* 会话设置：leg=1 发 Type1；leg=3 发 Type3。返回响应状态码，-1 读失败。
 * sid 入参（leg1 为 0），出参回写服务器 SessionId。
 * secblob 为已包好的 SPNEGO 令牌。
 */
static int smb2_session(int slot, int leg, unsigned long long *sid,
			const unsigned char *sec, int seclen,
			unsigned char *rsp, int rmax)
{
	unsigned char req[1100];
	int n, got, body, sec_off;
	unsigned int status;
	unsigned long long msgid = (leg == 1) ? 2ULL : 3ULL;

	memset(req, 0, sizeof(req));
	body = 24;					/* 固定段 24 字节 */
	sec_off = 64 + body;
	n = smb2_hdr(req, 1, *sid, 0, msgid, body + seclen);
	{
		int b = 64;
		w16(req + b, 25);				/* StructureSize */
		req[b + 2] = 0;				/* Flags */
		req[b + 3] = 1;				/* SecurityMode */
		w32(req + b + 4, 0);			/* Capabilities */
		w32(req + b + 8, 0);			/* Channel */
		w16(req + b + 12, sec_off);		/* SecurityBufferOffset */
		w16(req + b + 14, seclen);		/* SecurityBufferLength */
		w64(req + b + 16, 0);			/* PreviousSessionId */
		memcpy(req + sec_off, sec, seclen);
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	if (got < 68) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	status = r32(rsp + 8);
	/* 回写 SessionId（响应头 40 起 8 字节，全 64 位） */
	*sid = r64(rsp + 40);
	return (int) status;
}

/* 树连接：path = "\\server\share"。返回状态码，-1 失败。 */
static int smb2_tree(int slot, unsigned long long sid, unsigned int *tid,
		     const char *path, unsigned char *rsp, int rmax)
{
	unsigned char req[700];
	int n, got, blen, body, poff, i;
	unsigned int status;
	unsigned char up[400];

	blen = 0;
	for (i = 0; path[i] != 0 && blen < 398; i++) {
		up[blen] = (unsigned char) path[i]; up[blen + 1] = 0; blen += 2;
	}
	memset(req, 0, sizeof(req));
	body = 8;
	poff = 64 + body;
	n = smb2_hdr(req, 3, sid, 0, 4, body + blen);
	{
		int b = 64;
		w16(req + b, 9);			/* StructureSize */
		w16(req + b + 2, 0);			/* Reserved */
		w16(req + b + 4, poff);		/* PathOffset */
		w16(req + b + 6, blen);			/* PathLength */
		memcpy(req + poff, up, blen);
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	if (got < 68) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	status = r32(rsp + 8);
	*tid = r32(rsp + 36);
	return (int) status;
}

/* 打开文件/目录句柄（CREATE, Command 5）。
 * name 为空表示打开共享根目录。fid 回写 16 字节 FileID。返回状态码，-1 失败。
 * isdir：1=目录（CreateOptions=0x21），0=普通文件（0x40）。
 * disp：CreateDisposition，1=FILE_OPEN、5=FILE_OVERWRITE_IF（不存在则创建、存在则清空）。 */
static int smb2_create(int slot, unsigned long long sid, unsigned int tid,
		       const char *name, unsigned char *fid,
		       unsigned char *rsp, int rmax, int isdir, int disp)
{
	unsigned char req[700];
	int n, got, body, poff, nb, i;
	unsigned int status;
	unsigned char up[400];

	nb = 0;
	for (i = 0; name[i] != 0 && nb < 398; i++) {
		up[nb] = (unsigned char) name[i]; up[nb + 1] = 0; nb += 2;
	}
	memset(req, 0, sizeof(req));
	body = 56;
	poff = 64 + body;
	n = smb2_hdr(req, 5, sid, tid, 5, body + nb + 1);
	{
		int b = 64;
		w16(req + b, 57);			/* StructureSize */
		req[b + 2] = 0; req[b + 3] = 0;	/* SecurityFlags / Oplock */
		w32(req + b + 4, 2);			/* ImpersonationLevel = IMPERSONATE */
		w32(req + b + 24, 3);			/* DesiredAccess READ_DATA|WRITE_DATA */
		w32(req + b + 28, 128);			/* FileAttributes NORMAL */
		w32(req + b + 32, 1);			/* ShareAccess READ */
		w32(req + b + 36, disp);		/* CreateDisposition */
		/* 目录：DIR_FILE|SYNC_NONALERT(0x21)；普通文件：NON_DIRECTORY(0x40) */
		w32(req + b + 40, isdir ? 0x21 : 0x40);
		w16(req + b + 44, poff);		/* NameOffset */
		w16(req + b + 46, nb);			/* NameLength */
		w32(req + b + 48, 0);			/* CreateContextsOffset */
		w32(req + b + 52, 0);			/* CreateContextsLength */
		req[poff] = 0;
		if (nb > 0) { memcpy(req + poff, up, nb); }
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	{ char t[16]; uinum(t, got); ndbg("create got="); ndbg(t); ndbg("\n"); }
	if (got < 128) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	status = r32(rsp + 8);
	if (status == 0) { memcpy(fid, rsp + 128, 16); }
	return (int) status;
}

/* 列举目录（QUERY_DIRECTORY, Command 14）。fid 为打开的目录句柄，pattern 如 "*"。
 * 响应缓冲 rsp 回写目录数据；*off 回写数据起始（消息偏移），*dlen 回写数据长度。
 * 返回状态码，-1 失败。 */
static int smb2_qdir(int slot, unsigned long long sid, unsigned int tid,
		     const unsigned char *fid, const char *pattern,
		     unsigned char *rsp, int rmax, int *off, int *dlen)
{
	unsigned char req[700];
	int n, got, body, poff, pl, i;
	unsigned int status;
	unsigned char pb[64];

	pl = 0;
	for (i = 0; pattern[i] != 0 && pl < 62; i++) {
		pb[pl] = (unsigned char) pattern[i]; pb[pl + 1] = 0; pl += 2;
	}
	memset(req, 0, sizeof(req));
	body = 32;
	poff = 64 + body;
	n = smb2_hdr(req, 14, sid, tid, 6, body + pl);
	{
		int b = 64;
		w16(req + b, 33);			/* StructureSize */
		req[b + 2] = 2;				/* FileInformationClass = FULL_DIR */
		req[b + 3] = 0;			/* Flags */
		w32(req + b + 4, 0);			/* FileIndex */
		memcpy(req + b + 8, fid, 16);		/* FileID */
		w16(req + b + 24, poff);		/* FileNameOffset */
		w16(req + b + 26, pl);			/* FileNameLength */
		w32(req + b + 28, 65535);		/* OutputBufferLength */
		memcpy(req + poff, pb, pl);
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	if (got < 72) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	status = r32(rsp + 8);
	if (status == 0) {
		*off = r16(rsp + 66);
		*dlen = (int) r32(rsp + 68);
	}
	return (int) status;
}

/* 读文件（READ, Command 8）。fid 为打开句柄；offset 起始字节；rlen 期望长度；
 * buf 回写数据；*got 回写实际读到字节。返回状态码，-1 失败。 */
static int smb2_read(int slot, unsigned long long sid, unsigned int tid,
		     const unsigned char *fid, unsigned long long offset,
		     int rlen, unsigned char *buf, int bmax, int *got,
		     unsigned char *rsp, int rmax)
{
	unsigned char req[256];
	int n, dlen, st, doff;

	memset(req, 0, sizeof(req));
	/* 请求体必须 49 字节：StructureSize=49 的固定段 48 字节 + 末尾 1 字节 Buffer 占位。
	 * 只发 48 字节（漏掉 Buffer 占位）Samba 会按 body 长度校验失败回 0xc000000d
	 * INVALID_PARAMETER——这正是 read 长期卡 0xd 的直接原因（impacket 帧 113=64+49）。 */
	n = smb2_hdr(req, 8, sid, tid, 7, 49);
	{
		int b = 64;
		w16(req + b, 49);				/* StructureSize */
		req[b + 2] = 0x50; req[b + 3] = 0;	/* Padding / Reserved */
		w32(req + b + 4, rlen);			/* Length */
		w64(req + b + 8, offset);		/* Offset */
		memcpy(req + b + 16, fid, 16);		/* FileID */
		w32(req + b + 32, 0);			/* MinimumCount */
		w32(req + b + 36, 0);			/* Channel */
		w32(req + b + 40, 0);			/* RemainingBytes */
		w16(req + b + 44, 0); w16(req + b + 46, 0);
		req[b + 48] = 0;				/* Buffer 占位 1 字节 */
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, got) == 0) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	st = r32(rsp + 8);
	if (st == 0) {
		/* 响应体在 rsp[64] 起：StructureSize@64(2)、DataOffset@66(1)、DataLength@68(4)。
		 * DataOffset 的基准是 SMB2 头首字节（rsp[0]），不是 body 起点。
		 * 原实现误用 rsp[2]/rsp+4，取到的是 0x4D('M') 和 StructureSize+CreditCharge（65600）。 */
		doff = rsp[64 + 2];
		dlen = (int) r32(rsp + 64 + 4);
		if (doff < 64 || doff > *got) { doff = 0; dlen = 0; }
		if (dlen > *got - doff) { dlen = *got - doff; }
		if (dlen > bmax) { dlen = bmax; }
		if (dlen < 0) { dlen = 0; }
		if (dlen > 0) { memcpy(buf, rsp + doff, dlen); }
		*got = dlen;
	}
	return st;
}

/* 写文件（WRITE, Command 9）。data 为待写数据；dlen 长度；offset 起始字节。
 * 返回状态码，-1 失败。 */
static int smb2_write(int slot, unsigned long long sid, unsigned int tid,
		      const unsigned char *fid, unsigned long long offset,
		      const unsigned char *data, int dlen,
		      unsigned char *rsp, int rmax)
{
	/* 大缓冲区放静态区：局部 8KB 数组会让 cc1 生成 __alloca，本工具链不支持 */
	static unsigned char req[8300];
	int n, st, got, body = 48, doff;

	if (dlen > (int) sizeof(req) - 64 - body) { return -1; }
	memset(req, 0, sizeof(req));
	doff = 64 + body;
	n = smb2_hdr(req, 9, sid, tid, g_msgid++, body + dlen);
	{
		int b = 64;
		w16(req + b, 49);			/* StructureSize */
		w16(req + b + 2, doff);			/* DataOffset */
		w32(req + b + 4, dlen);			/* Length */
		w64(req + b + 8, offset);		/* Offset */
		memcpy(req + b + 16, fid, 16);		/* FileID */
		w32(req + b + 32, 0);			/* Channel */
		w32(req + b + 36, 0);			/* RemainingBytes */
		w16(req + b + 40, 0); w16(req + b + 42, 0);
		w32(req + b + 44, 0);			/* Flags */
		memcpy(req + doff, data, dlen);
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	st = r32(rsp + 8);
	return st;
}

/* 关闭句柄（CLOSE, Command 6）。
 * body 24 字节：StructureSize@0(2)、Flags@2(2)、Reserved@4(4)、FileID@8(16)。
 * 写操作必须 CLOSE：否则数据留在服务器打开表里，文件长度/内容要等会话断开才落定。 */
static int smb2_close(int slot, unsigned long long sid, unsigned int tid,
		      const unsigned char *fid, unsigned long long msgid,
		      unsigned char *rsp, int rmax)
{
	unsigned char req[160];
	int n, got, st;

	memset(req, 0, sizeof(req));
	n = smb2_hdr(req, 6, sid, tid, msgid, 24);
	{
		int b = 64;
		w16(req + b, 24);			/* StructureSize */
		w16(req + b + 2, 0);			/* Flags */
		w32(req + b + 4, 0);			/* Reserved */
		memcpy(req + b + 8, fid, 16);		/* FileID */
	}
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	if (rsp[0] != 0xfe || rsp[1] != 'S') { return -1; }
	st = r32(rsp + 8);
	{ char t[16]; uinum(t, st); ndbg("close st="); ndbg(t); ndbg("\n"); }
	return st;
}

/* 注销会话（LOGOFF, Command 2）。body 只有 StructureSize=4。 */
static int smb2_logoff(int slot, unsigned long long sid, unsigned long long msgid,
		       unsigned char *rsp, int rmax)
{
	unsigned char req[96];
	int n, got, st;

	memset(req, 0, sizeof(req));
	n = smb2_hdr(req, 2, sid, 0, msgid, 4);
	w16(req + 64, 4);
	if (smb2_send(slot, req, n) == 0) { return -1; }
	if (smb2_recv(slot, rsp, rmax, &got) == 0) { return -1; }
	st = r32(rsp + 8);
	{ char t[16]; uinum(t, st); ndbg("logoff st="); ndbg(t); ndbg("\n"); }
	return st;
}

/* ---------------- 顶层入口 ---------------- */
int smb2_login(char *host, char *user, char *pass, char *share, char *file,
	       char *puttext, int putlen,
	       char *out, int omax, char *msg, int msz)
{
	unsigned int ip, tid = 0;
	unsigned long long sid = 0;
	unsigned char rsp[1200];
	static unsigned char qrsp[4096], fid[16];
	int qoff = 0, qdlen = 0;
	unsigned char ntlm[16], ntv2[16];
	unsigned char av[300], chal[8];
	unsigned char t1[80], t3[600], spnego[500];
	int n1, n3, nsp, avlen, st, dia, wgot;
	char path[260];

	if (msg != 0 && msz > 0) { msg[0] = 0; }
	out[0] = 0;
	ndbg("smb: enter\n");
	if (net_ready == 0) { ndbg("smb: no net\n"); uicat(msg, "no network"); return 0; }

	if ('0' <= host[0] && host[0] <= '9') {
		ip = net_parse_ip(host);
	} else if (net_resolve(host, &ip) != 0) {
		/* 解析成功，ip 已回写 */
	} else {
		ndbg("smb: dns fail\n"); uicat(msg, "dns failed"); return 0;
	}

	if (tcp_connect(0, ip, 445) == 0) { ndbg("smb: connect fail\n"); uicat(msg, "connect 445 failed"); return 0; }
	ndbg("smb: connected\n");

	/* 1) SMB1 方言探测（服务器必须先收到它，才接受后续 SMB2 协商） */
	if (smb1_wildcard(0, rsp, sizeof(rsp), &wgot) == 0) {
		ndbg("smb1: fail\n"); uicat(msg, "smb1 nego failed"); tcp_close(0); return 0;
	}
	ndbg("smb1: ok\n");

	/* 2) SMB2 协商 */
	if (smb2_negotiate(0, rsp, sizeof(rsp), &dia) == 0) {
		ndbg("nego: fail\n"); uicat(msg, "negotiate failed"); tcp_close(0); return 0;
	}
	ndbg("nego: ok\n");

	/* 2) NTLM 派生 */
	ntlm_hash(pass, ntlm);
	ntv2_hash(ntlm, user, "", ntv2);

	/* 3) 会话第一步：Type1 */
	n1 = ntlm_type1(t1, sizeof(t1));
	nsp = spnego_wrap(1, t1, n1, spnego, sizeof(spnego));
	if (nsp < 0) { uicat(msg, "spnego1 overflow"); tcp_close(0); return 0; }
	st = smb2_session(0, 1, &sid, spnego, nsp, rsp, sizeof(rsp));
	{
		char t[16]; uinum(t, st); ndbg("s1 st="); ndbg(t); ndbg("\n");
	}
	if (st != 0xc0000016) {
		char t[16]; uinum(t, st);
		uicat(msg, "session1 st="); uicat(msg, t);
		tcp_close(0); return 0;
	}
	/* 解出 Type2（响应体：SessionFlags@2, SecurityBufferOffset@4, Length@6） */
	{
		unsigned char t2[600];
		unsigned int boff = r16(rsp + 64 + 4);
		unsigned int blen = r16(rsp + 64 + 6);
		ndbg("s2 boff="); { char t[16]; uinum(t, boff); ndbg(t); }
		ndbg(" blen="); { char t[16]; uinum(t, blen); } ndbg("\n");
		int l2 = spnego_unwrap(rsp + boff, (int) blen, t2, sizeof(t2));
		if (l2 < 0) { ndbg("unwrap t2 fail\n"); uicat(msg, "unwrap t2 failed"); tcp_close(0); return 0; }
		{ char t[16]; uinum(t, l2); ndbg("t2 len="); ndbg(t); ndbg("\n"); }
		avlen = ntlm_type2_parse(t2, l2, chal, av, sizeof(av));
		if (avlen < 0) { ndbg("parse t2 fail\n"); uicat(msg, "parse t2 failed"); tcp_close(0); return 0; }
		{ char t[16]; uinum(t, avlen); ndbg("avlen="); ndbg(t); ndbg("\n"); }
	}

	/* 4) 会话第二步：Type3 */
	n3 = ntlm_type3(ntlm, ntv2, user, "", chal, av, avlen, t3, sizeof(t3));
	{ char t[16]; uinum(t, n3); ndbg("type3 len="); ndbg(t); ndbg("\n"); }
	if (n3 < 0) { ndbg("type3 ovf\n"); uicat(msg, "type3 overflow"); tcp_close(0); return 0; }
	nsp = spnego_wrap(3, t3, n3, spnego, sizeof(spnego));
	{ char t[16]; uinum(t, nsp); ndbg("spnego3 len="); ndbg(t); ndbg("\n"); }
	if (nsp < 0) { ndbg("spnego3 ovf\n"); uicat(msg, "spnego3 overflow"); tcp_close(0); return 0; }
	st = smb2_session(0, 3, &sid, spnego, nsp, rsp, sizeof(rsp));
	{ char t[16]; uinum(t, st); ndbg("s3 st="); ndbg(t); ndbg("\n"); }
	if (st != 0) {
		char t[16]; uinum(t, st);
		uicat(msg, "session3 st="); uicat(msg, t);
		tcp_close(0); return 0;
	}

	/* 5) 树连接 */
	strcpy(path, "\\\\");
	strcat(path, host);
	strcat(path, "\\");
	strcat(path, share);
	st = smb2_tree(0, sid, &tid, path, rsp, sizeof(rsp));
	if (st != 0) {
		char t[16]; uinum(t, st);
		uicat(msg, "tree st="); uicat(msg, t);
		tcp_close(0); return 0;
	}

	if (puttext != 0) {
		/* 写模式：FILE_OVERWRITE_IF 打开（不存在则创建）→ WRITE → CLOSE */
		st = smb2_create(0, sid, tid, file, fid, rsp, sizeof(rsp), 0, 5);
		{ char t[16]; uinum(t, st); ndbg("wcreate st="); ndbg(t); ndbg("\n"); }
		if (st != 0) {
			uicat(out, "\n  (open st=");
			{ char t[16]; uinum(t, st); uicat(out, t); }
			uicat(out, ")");
		} else {
			/* 分块写：单帧 1024 字节（64+48+1024=1136 < MTU 上限 1400，保证一帧一段） */
			int off, chunk, err = 0;
			g_msgid = 8;					/* 写循环从 8 开始续号，避开前面 1..7 */
			for (off = 0; off < putlen; off += chunk) {
				chunk = putlen - off;
				if (chunk > 1024) { chunk = 1024; }
				st = smb2_write(0, sid, tid, fid, (unsigned long long) off,
						(const unsigned char *) (puttext + off), chunk,
						rsp, sizeof(rsp));
				{ char t[16]; uinum(t, st); ndbg("write st="); ndbg(t);
				  uinum(t, off); ndbg(" off="); ndbg(t); ndbg("\n"); }
				if (st != 0) { err = 1; break; }
			}
			if (err != 0) {
				uicat(out, "\n  (write st=");
				{ char t[16]; uinum(t, st); uicat(out, t); }
				uicat(out, ")");
			} else {
				char t[16];
				uicat(out, "\n  wrote "); uinum(t, putlen); uicat(out, t);
				uicat(out, " bytes -> "); uicat(out, file);
			}
			smb2_close(0, sid, tid, fid, g_msgid++, rsp, sizeof(rsp));
		}
	} else if (file != 0 && file[0] != 0) {
		/* 打开指定文件并读取前 200 字节（对齐服务器单次读上限） */
		static unsigned char fbuf[200];
		int got = 0, k;
		st = smb2_create(0, sid, tid, file, fid, rsp, sizeof(rsp), 0, 1);
		{ char t[16]; uinum(t, st); ndbg("create st="); ndbg(t); ndbg("\n"); }
		if (st != 0) {
			uicat(out, "\n  (open st=");
			{ char t[16]; uinum(t, st); uicat(out, t); }
			uicat(out, ")");
		} else {
			st = smb2_read(0, sid, tid, fid, 0, sizeof(fbuf), fbuf,
				       sizeof(fbuf), &got, rsp, sizeof(rsp));
			if (st != 0) {
				uicat(out, "\n  (read st=");
				{ char t[16]; uinum(t, st); uicat(out, t); }
				uicat(out, ")");
			} else {
				uicat(out, "\n  ---- "); uicat(out, file); uicat(out, " ----\n");
				for (k = 0; k < got; k++) {
					unsigned char c = fbuf[k];
					char ch[2];
					if (c >= 32 || c == 10 || c == 9 || c == 13) {
						ch[0] = (char) c; ch[1] = 0; uicat(out, ch);
					} else {
						ch[0] = '.'; ch[1] = 0; uicat(out, ch);
					}
				}
			}
			smb2_close(0, sid, tid, fid, 9ULL, rsp, sizeof(rsp));
		}
	} else {
		st = smb2_create(0, sid, tid, "", fid, rsp, sizeof(rsp), 1, 1);
		if (st == 0) {
			st = smb2_qdir(0, sid, tid, fid, "*", qrsp, sizeof(qrsp), &qoff, &qdlen);
			if (st == 0) {
				unsigned char *data = qrsp + qoff;
				int o = 0;
				while (o < qdlen) {
					int nxt = r32(data + o);
					int nlen = r32(data + o + 60);
					int attr = r32(data + o + 56);
					int k, no = o + 68;
					char nm[64];
					int nl = 0;
					for (k = 0; k < nlen / 2 && nl < 63; k++) {
						unsigned char c = data[no + k * 2];
						if (c >= 32) { nm[nl++] = (char) c; }
					}
					nm[nl] = 0;
					uicat(out, (attr & 0x10) ? "\n  [D] " : "\n  [F] ");
					uicat(out, nm);
					if (nxt == 0) { break; }
					o += nxt;
				}
			} else {
				uicat(out, "\n  (qdir st=");
				{ char t[16]; uinum(t, st); uicat(out, t); }
				uicat(out, ")");
			}
		} else {
			uicat(out, "\n  (open st=");
			{ char t[16]; uinum(t, st); uicat(out, t); }
			uicat(out, ")");
		}
	}

	uicat(out, "\n  dialect=0x");
	{
		char hd[9], h[5]; int v = dia, k = 0;
		char *d = "0123456789abcdef";
		h[k++] = d[(v >> 12) & 15]; h[k++] = d[(v >> 8) & 15];
		h[k++] = d[(v >> 4) & 15]; h[k++] = d[v & 15]; h[k] = 0;
		strcpy(hd, h); uicat(out, hd);
	}
	{
		char t[16];
		uinum(t, (unsigned int) sid); uicat(out, "\n  session="); uicat(out, t);
		uinum(t, tid); uicat(out, "\n  tree="); uicat(out, t);
	}
	uicat(msg, "ok");
	/* 收尾：LOGOFF 释放会话。不注销会在服务器侧留下悬挂会话与未关句柄，
	 * 反复调试会累积到 max sessions，后续请求直接被丢（表现为超时无响应）。 */
	smb2_logoff(0, sid, 10ULL, rsp, sizeof(rsp));
	tcp_close(0);
	return 1;
}

/* ntlm.c : NTLMv2 凭据派生（基于 crypt.c 的 MD4 / HMAC-MD5）
 *
 *  MS-NLMP 3.3.2 / 3.3.1:
 *   NTOWFv1(pw) = MD4(UTF-16LE(pw))                 -> NTLM 哈希（16 字节）
 *   NTOWFv2(u, pw, d) = HMAC-MD5(NTLM, UTF-16LE(upper(u)+d))
 *
 * 本模块只做哈希派生；NTLMSSP 报文与 SMB2 会话在 netapp.c。
 */
#include "bootpack.h"
#include <string.h>

/* 把 ASCII 串编码成 UTF-16LE 写入 out，返回字节数（不含尾 0 字） */
static int utf16le(const char *in, unsigned char *out, int omax)
{
	int i, o = 0;
	for (i = 0; in[i] != 0 && o + 1 < omax; i++) {
		out[o] = (unsigned char) in[i];
		out[o + 1] = 0;
		o += 2;
	}
	return o;
}

static char up(char c)
{
	if ('a' <= c && c <= 'z') {
		return c - 0x20;
	}
	return c;
}

/* NTLM 哈希 = MD4(UTF-16LE(口令)) */
void ntlm_hash(const char *password, unsigned char out16[16])
{
	unsigned char u16[256];
	int n = utf16le(password, u16, sizeof(u16));
	md4_digest(u16, n, out16);
	return;
}

/* NTv2 哈希 = HMAC-MD5(NTLM 哈希, UTF-16LE(用户名大写 + 域)) */
void ntv2_hash(const unsigned char ntlm[16], const char *user,
		const char *domain, unsigned char out16[16])
{
	unsigned char u16[256];
	int o = 0, i;
	for (i = 0; user[i] != 0 && o + 1 < (int) sizeof(u16); i++) {
		u16[o] = (unsigned char) up(user[i]);
		u16[o + 1] = 0;
		o += 2;
	}
	for (i = 0; domain[i] != 0 && o + 1 < (int) sizeof(u16); i++) {
		u16[o] = (unsigned char) domain[i];
		u16[o + 1] = 0;
		o += 2;
	}
	hmac_md5(ntlm, 16, u16, o, out16);
	return;
}

/* 自测：bit0=NTLM 哈希 bit1=NTv2 哈希，1=命中 impacket 基准 */
int ntlm_selftest(void)
{
	unsigned char ntlm[16], ntv2[16];
	static const unsigned char exp_ntlm[16] = {
		0x30, 0xb7, 0x0e, 0x96, 0xdd, 0xe1, 0xff, 0x57,
		0x45, 0x5d, 0x45, 0x30, 0x73, 0xca, 0x94, 0xbf
	};
	static const unsigned char exp_ntv2[16] = {
		0x57, 0x12, 0x2f, 0x1b, 0xd7, 0x73, 0x97, 0xa8,
		0xe8, 0x44, 0x34, 0x74, 0x86, 0x02, 0x4e, 0x22
	};
	int r = 0, i;

	ntlm_hash("123456789@q.com-", ntlm);
	for (i = 0; i < 16 && ntlm[i] == exp_ntlm[i]; i++) { }
	if (i == 16) { r |= 1; }

	ntv2_hash(ntlm, "Home", "", ntv2);
	for (i = 0; i < 16 && ntv2[i] == exp_ntv2[i]; i++) { }
	if (i == 16) { r |= 2; }

	return r;
}

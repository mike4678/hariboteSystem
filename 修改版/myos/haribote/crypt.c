/* crypt.c : 基础哈希原语 —— MD4 / MD5 / HMAC-MD5
 *
 * 用途：SMB NTLMv2 认证需要：
 *   - MD4(UTF-16LE 口令)            -> NTLM 哈希（16 字节）
 *   - HMAC-MD5(NTLM 哈希, ...)       -> NTv2 哈希 / 挑战响应
 * MD5 / MD4 实现分别对齐 RFC 1321 / RFC 1320。
 */
#include "bootpack.h"
#include <string.h>

static unsigned int rol(unsigned int x, int n)
{
	return (x << n) | (x >> (32 - n));
}

/* ================= MD5 (RFC 1321) ================= */

static const unsigned int MD5_K[64] = {
	0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee,
	0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
	0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
	0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
	0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
	0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
	0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
	0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
	0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
	0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
	0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
	0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
	0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
	0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
	0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
	0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};
static const unsigned char MD5_G[64] = {
	 0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15,
	 1,  6, 11,  0,  5, 10, 15,  4,  9, 14,  3,  8, 13,  2,  7, 12,
	 5,  8, 11, 14,  1,  4,  7, 10, 13,  0,  3,  6,  9, 12, 15,  2,
	 0,  7, 14,  5, 12,  3, 10,  1,  8, 15,  6, 13,  4, 11,  2,  9,
};
static const unsigned char MD5_S[64] = {
	 7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,
	 5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,
	 4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,
	 6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,
};

static void md5_compress(unsigned int state[4], const unsigned char *p)
{
	unsigned int M[16], a, b, c, d, f;
	int i;
	for (i = 0; i < 16; i++) {
		M[i] = (unsigned int) p[i * 4] |
			((unsigned int) p[i * 4 + 1] << 8) |
			((unsigned int) p[i * 4 + 2] << 16) |
			((unsigned int) p[i * 4 + 3] << 24);
	}
	a = state[0]; b = state[1]; c = state[2]; d = state[3];

	for (i = 0; i < 64; i++) {
		if (i < 16) {
			f = (b & c) | (~b & d);
		} else if (i < 32) {
			f = (b & d) | (c & ~d);
		} else if (i < 48) {
			f = b ^ c ^ d;
		} else {
			f = c ^ (b | ~d);
		}
		f = f + a + MD5_K[i] + M[MD5_G[i]];
		{
			unsigned int na = d, nd = c, nc = b;
			unsigned int nb = b + rol(f, MD5_S[i]);
			a = na; d = nd; c = nc; b = nb;
		}
	}
	state[0] += a; state[1] += b; state[2] += c; state[3] += d;
}

void md5_digest(const unsigned char *data, int len, unsigned char out[16])
{
	unsigned int state[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
	unsigned char pad[512];
	int i, nblocks;
	unsigned long long bits = (unsigned long long) len * 8;

	nblocks = (len + 8) / 64 + 1;
	memset(pad, 0, sizeof(pad));
	memcpy(pad, data, len);
	pad[len] = 0x80;
	for (i = 0; i < 8; i++) {
		pad[nblocks * 64 - 8 + i] = (unsigned char) ((bits >> (i * 8)) & 0xff);
	}
	for (i = 0; i < nblocks; i++) {
		md5_compress(state, pad + i * 64);
	}
	for (i = 0; i < 4; i++) {
		out[i * 4]     = (unsigned char) (state[i] & 0xff);
		out[i * 4 + 1] = (unsigned char) ((state[i] >> 8) & 0xff);
		out[i * 4 + 2] = (unsigned char) ((state[i] >> 16) & 0xff);
		out[i * 4 + 3] = (unsigned char) ((state[i] >> 24) & 0xff);
	}
}

/* ================= MD4 (RFC 1320) ================= */

#define F4(x, y, z)	(((x) & (y)) | (~(x) & (z)))
#define G4(x, y, z)	(((x) & (y)) | ((x) & (z)) | ((y) & (z)))
#define H4(x, y, z)	((x) ^ (y) ^ (z))
#define FF4(a, b, c, d, x, s) { \
	(a) += F4((b), (c), (d)) + (x); \
	(a) = rol((a), (s)); \
}
#define GG4(a, b, c, d, x, s) { \
	(a) += G4((b), (c), (d)) + (x) + 0x5a827999u; \
	(a) = rol((a), (s)); \
}
#define HH4(a, b, c, d, x, s) { \
	(a) += H4((b), (c), (d)) + (x) + 0x6ed9eba1u; \
	(a) = rol((a), (s)); \
}

static void md4_compress(unsigned int state[4], const unsigned char *p)
{
	unsigned int x[16], a, b, c, d;
	int i;
	for (i = 0; i < 16; i++) {
		x[i] = (unsigned int) p[i * 4] |
			((unsigned int) p[i * 4 + 1] << 8) |
			((unsigned int) p[i * 4 + 2] << 16) |
			((unsigned int) p[i * 4 + 3] << 24);
	}
	a = state[0]; b = state[1]; c = state[2]; d = state[3];

	/* Round 1 */
	FF4(a, b, c, d, x[ 0],  3); FF4(d, a, b, c, x[ 1],  7);
	FF4(c, d, a, b, x[ 2], 11); FF4(b, c, d, a, x[ 3], 19);
	FF4(a, b, c, d, x[ 4],  3); FF4(d, a, b, c, x[ 5],  7);
	FF4(c, d, a, b, x[ 6], 11); FF4(b, c, d, a, x[ 7], 19);
	FF4(a, b, c, d, x[ 8],  3); FF4(d, a, b, c, x[ 9],  7);
	FF4(c, d, a, b, x[10], 11); FF4(b, c, d, a, x[11], 19);
	FF4(a, b, c, d, x[12],  3); FF4(d, a, b, c, x[13],  7);
	FF4(c, d, a, b, x[14], 11); FF4(b, c, d, a, x[15], 19);
	/* Round 2 */
	GG4(a, b, c, d, x[ 0],  3); GG4(d, a, b, c, x[ 4],  5);
	GG4(c, d, a, b, x[ 8],  9); GG4(b, c, d, a, x[12], 13);
	GG4(a, b, c, d, x[ 1],  3); GG4(d, a, b, c, x[ 5],  5);
	GG4(c, d, a, b, x[ 9],  9); GG4(b, c, d, a, x[13], 13);
	GG4(a, b, c, d, x[ 2],  3); GG4(d, a, b, c, x[ 6],  5);
	GG4(c, d, a, b, x[10],  9); GG4(b, c, d, a, x[14], 13);
	GG4(a, b, c, d, x[ 3],  3); GG4(d, a, b, c, x[ 7],  5);
	GG4(c, d, a, b, x[11],  9); GG4(b, c, d, a, x[15], 13);
	/* Round 3 */
	HH4(a, b, c, d, x[ 0],  3); HH4(d, a, b, c, x[ 8],  9);
	HH4(c, d, a, b, x[ 4], 11); HH4(b, c, d, a, x[12], 15);
	HH4(a, b, c, d, x[ 2],  3); HH4(d, a, b, c, x[10],  9);
	HH4(c, d, a, b, x[ 6], 11); HH4(b, c, d, a, x[14], 15);
	HH4(a, b, c, d, x[ 1],  3); HH4(d, a, b, c, x[ 9],  9);
	HH4(c, d, a, b, x[ 5], 11); HH4(b, c, d, a, x[13], 15);
	HH4(a, b, c, d, x[ 3],  3); HH4(d, a, b, c, x[11],  9);
	HH4(c, d, a, b, x[ 7], 11); HH4(b, c, d, a, x[15], 15);

	state[0] += a; state[1] += b; state[2] += c; state[3] += d;
#undef FF4
#undef GG4
#undef HH4
#undef F4
#undef G4
#undef H4
}

void md4_digest(const unsigned char *data, int len, unsigned char out[16])
{
	unsigned int state[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
	unsigned char pad[512];
	int i, nblocks;
	unsigned long long bits = (unsigned long long) len * 8;

	nblocks = (len + 8) / 64 + 1;
	memset(pad, 0, sizeof(pad));
	memcpy(pad, data, len);
	pad[len] = 0x80;
	for (i = 0; i < 8; i++) {
		pad[nblocks * 64 - 8 + i] = (unsigned char) ((bits >> (i * 8)) & 0xff);
	}
	for (i = 0; i < nblocks; i++) {
		md4_compress(state, pad + i * 64);
	}
	for (i = 0; i < 4; i++) {
		out[i * 4]     = (unsigned char) (state[i] & 0xff);
		out[i * 4 + 1] = (unsigned char) ((state[i] >> 8) & 0xff);
		out[i * 4 + 2] = (unsigned char) ((state[i] >> 16) & 0xff);
		out[i * 4 + 3] = (unsigned char) ((state[i] >> 24) & 0xff);
	}
}

/* ================= HMAC-MD5 ================= */

void hmac_md5(const unsigned char *key, int klen,
		const unsigned char *data, int dlen, unsigned char out[16])
{
	unsigned char kpad[64], inner[512], inner_md[16];
	unsigned char outer[64 + 16];
	int i;

	memset(kpad, 0, 64);
	if (klen > 64) {
		md5_digest(key, klen, kpad);
	} else {
		memcpy(kpad, key, klen);
	}

	for (i = 0; i < 64; i++) {
		kpad[i] ^= 0x36;
	}
	memcpy(inner, kpad, 64);
	memcpy(inner + 64, data, dlen);
	md5_digest(inner, 64 + dlen, inner_md);

	for (i = 0; i < 64; i++) {
		kpad[i] ^= 0x36 ^ 0x5c;
	}
	memcpy(outer, kpad, 64);
	memcpy(outer + 64, inner_md, 16);
	md5_digest(outer, 64 + 16, out);
}

/* 自测：返回位掩码 bit0=MD5 bit1=MD4 bit2=HMAC-MD5，1=通过 */
int crypt_selftest(void)
{
	unsigned char md[16];
	int r = 0, i;
	static const unsigned char exp_md5[16] = {
		0x90, 0x01, 0x50, 0x98, 0x3c, 0xd2, 0x4f, 0xb0,
		0xd6, 0x96, 0x3f, 0x7d, 0x28, 0xe1, 0x7f, 0x72
	};
	static const unsigned char exp_md4[16] = {
		0x31, 0xd6, 0xcf, 0xe0, 0xd1, 0x6a, 0xe9, 0x31,
		0xb7, 0x3c, 0x59, 0xd7, 0xe0, 0xc0, 0x89, 0xc0
	};
	static const unsigned char exp_hmac[16] = {
		0x80, 0x07, 0x07, 0x13, 0x46, 0x3e, 0x77, 0x49,
		0xb9, 0x0c, 0x2d, 0xc2, 0x49, 0x11, 0xe2, 0x75
	};

	md5_digest((const unsigned char *) "abc", 3, md);
	for (i = 0; i < 16 && md[i] == exp_md5[i]; i++) { }
	if (i == 16) { r |= 1; }

	md4_digest((const unsigned char *) "", 0, md);
	for (i = 0; i < 16 && md[i] == exp_md4[i]; i++) { }
	if (i == 16) { r |= 2; }

	hmac_md5((const unsigned char *) "key", 3,
		(const unsigned char *) "The quick brown fox jumps over the lazy dog", 43, md);
	for (i = 0; i < 16 && md[i] == exp_hmac[i]; i++) { }
	if (i == 16) { r |= 4; }

	return r;
}

#include "kstring.h"

#ifdef _MSC_VER
/* let the compiler turn our loops into real memset/memcpy calls */
#pragma function(memset)
#pragma function(memcpy)
void *__cdecl memset(void *d, int c, unsigned long long n)
{
    unsigned char *p = (unsigned char *)d;
    while (n--) { *p++ = (unsigned char)c; }
    return d;
}
void *__cdecl memcpy(void *d, const void *s, unsigned long long n)
{
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    while (n--) { *dp++ = *sp++; }
    return d;
}
#endif

void *kmemset(void *d, int c, u32 n)
{
    u8 *p = (u8 *)d;
    while (n--) { *p++ = (u8)c; }
    return d;
}

void *kmemcpy(void *d, const void *s, u32 n)
{
    u8 *dp = (u8 *)d;
    const u8 *sp = (const u8 *)s;
    while (n--) { *dp++ = *sp++; }
    return d;
}

u32 kstrlen(const char *s)
{
    u32 n = 0;
    while (s[n]) { n++; }
    return n;
}

int kstrcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

void kstrcpy(char *d, const char *s, int max)
{
    int i = 0;
    while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

/* 32-bit unsigned -> string.  No 64-bit division. */
char *u32_to_str(u32 v, char *buf, int base)
{
    char tmp[40];
    int i = 0, j = 0;

    if (v == 0) {
        buf[0] = '0';
        buf[1] = 0;
        return buf;
    }
    while (v) {
        tmp[i++] = "0123456789abcdef"[v % (u32)base];
        v /= (u32)base;
    }
    while (i) { buf[j++] = tmp[--i]; }
    buf[j] = 0;
    return buf;
}

/* 64-bit -> string, splits into 32-bit halves (no 64-bit division). */
char *u64_to_str(u64 v, char *buf, int base)
{
    u32 hi = (u32)(v >> 32);
    u32 lo = (u32)(v & 0xffffffff);
    char tmp[24];
    int j = 0;
    int i;
    u32 h, l;

    if (hi == 0) {
        return u32_to_str(lo, buf, base);
    }
    h = hi;
    i = 0;
    while (h) { tmp[i++] = "0123456789abcdef"[h % (u32)base]; h /= (u32)base; }
    while (i) { buf[j++] = tmp[--i]; }

    if (base == 16) {
        for (i = 7; i >= 0; i--) { buf[j++] = "0123456789abcdef"[(lo >> (i * 4)) & 0xf]; }
    } else {
        i = 0;
        l = lo;
        while (l) { tmp[i++] = "0123456789"[l % (u32)base]; l /= (u32)base; }
        if (i == 0) { tmp[i++] = '0'; }
        while (i) { buf[j++] = tmp[--i]; }
    }
    buf[j] = 0;
    return buf;
}

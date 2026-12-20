#ifndef MYOS_KSTRING_H
#define MYOS_KSTRING_H
#include "types.h"

void *kmemset(void *d, int c, u32 n);
void *kmemcpy(void *d, const void *s, u32 n);
u32   kstrlen(const char *s);
int   kstrcmp(const char *a, const char *b);
char *u32_to_str(u32 v, char *buf, int base);
char *u64_to_str(u64 v, char *buf, int base);
void  kstrcpy(char *d, const char *s, int max);

#endif

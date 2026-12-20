#include "console.h"
#include "vga.h"
#include "serial.h"
#include "kstring.h"

#ifdef _MSC_VER
#include <stdarg.h>
typedef va_list my_va_list;
#define MY_VA_START(ap, fmt) va_start(ap, fmt)
#define MY_VA_ARG(ap, t)     va_arg(ap, t)
#define MY_VA_END(ap)        va_end(ap)
#else
typedef __builtin_va_list my_va_list;
#define MY_VA_START(ap, fmt) __builtin_va_start(ap, fmt)
#define MY_VA_ARG(ap, t)     __builtin_va_arg(ap, t)
#define MY_VA_END(ap)        __builtin_va_end(ap)
#endif

void kputs(const char *s)
{
    vga_puts(s);
    serial_puts(s);
}

void kclear(void)
{
    vga_clear();
}

void kcolor(u8 attr)
{
    vga_setcolor(attr);
}

void kprintf(const char *fmt, ...)
{
    my_va_list ap;
    char buf[40];

    MY_VA_START(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') {
            char c[2];
            c[0] = *fmt++;
            c[1] = 0;
            kputs(c);
            continue;
        }
        fmt++;
        switch (*fmt) {
        case 'd': {
            int v = MY_VA_ARG(ap, int);
            if (v < 0) { kputs("-"); v = -v; }
            kputs(u32_to_str((u32)v, buf, 10));
            break;
        }
        case 'u':
            kputs(u32_to_str(MY_VA_ARG(ap, unsigned int), buf, 10));
            break;
        case 'x':
            kputs(u32_to_str(MY_VA_ARG(ap, unsigned int), buf, 16));
            break;
        case 'p': {
            u64 v = MY_VA_ARG(ap, u64);
            kputs("0x");
            kputs(u64_to_str(v, buf, 16));
            break;
        }
        case 'c': {
            char c[2];
            c[0] = (char)MY_VA_ARG(ap, int);
            c[1] = 0;
            kputs(c);
            break;
        }
        case 's': {
            char *s = MY_VA_ARG(ap, char *);
            kputs(s ? s : "(null)");
            break;
        }
        case '%':
            kputs("%");
            break;
        default:
            kputs("?");
            break;
        }
        fmt++;
    }
    MY_VA_END(ap);
}

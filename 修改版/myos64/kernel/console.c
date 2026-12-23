#include "console.h"
#include "vga.h"
#include "serial.h"
#include "kstring.h"
#include "asm64.h"

/* Cross-core console serialisation: two cores printing at once interleave
   characters and corrupt the VGA cursor state. Interrupts are masked while the
   lock is held (cpu_irq_save/restore), otherwise an IRQ handler that prints on
   the same core self-deadlocks on the lock: measured, raising the spin budget
   instead of masking IF turned that collision into a hang at boot. */
static volatile u32 con_lockword = 0;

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

/* Raw writer: no lock. Only kprintf (which already holds the console lock)
   and kputs itself may call it. */
static void kputs_u(const char *s)
{
    vga_puts(s);
    serial_puts(s);
}

void kputs(const char *s)
{
    u64 fl = cpu_irq_save();

    con_lock(&con_lockword);
    kputs_u(s);
    con_unlock(&con_lockword);
    cpu_irq_restore(fl);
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

    u64 fl = cpu_irq_save();

    con_lock(&con_lockword);
    MY_VA_START(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') {
            char c[2];
            c[0] = *fmt++;
            c[1] = 0;
            kputs_u(c);
            continue;
        }
        fmt++;
        switch (*fmt) {
        case 'd': {
            int v = MY_VA_ARG(ap, int);
            if (v < 0) { kputs_u("-"); v = -v; }
            kputs_u(u32_to_str((u32)v, buf, 10));
            break;
        }
        case 'u':
            kputs_u(u32_to_str(MY_VA_ARG(ap, unsigned int), buf, 10));
            break;
        case 'x':
            kputs_u(u32_to_str(MY_VA_ARG(ap, unsigned int), buf, 16));
            break;
        case 'p': {
            u64 v = MY_VA_ARG(ap, u64);
            kputs_u("0x");
            kputs_u(u64_to_str(v, buf, 16));
            break;
        }
        case 'c': {
            char c[2];
            c[0] = (char)MY_VA_ARG(ap, int);
            c[1] = 0;
            kputs_u(c);
            break;
        }
        case 's': {
            char *s = MY_VA_ARG(ap, char *);
            kputs_u(s ? s : "(null)");
            break;
        }
        case '%':
            kputs_u("%");
            break;
        default:
            kputs_u("?");
            break;
        }
        fmt++;
    }
    MY_VA_END(ap);
    con_unlock(&con_lockword);
    cpu_irq_restore(fl);
}

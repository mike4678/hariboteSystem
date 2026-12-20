#include "vga.h"
#include "asm64.h"

#define VGA_MEM   ((volatile u16 *)0xB8000)
#define VGA_W     80
#define VGA_H     25

static int cur_x = 0;
static int cur_y = 0;
static u8  cur_attr = 0x0F;

static void update_hw_cursor(void)
{
    u16 pos = (u16)(cur_y * VGA_W + cur_x);
    io_outb(0x3D4, 0x0F);
    io_outb(0x3D5, (u8)(pos & 0xFF));
    io_outb(0x3D4, 0x0E);
    io_outb(0x3D5, (u8)(pos >> 8));
}

void vga_init(void)
{
    cur_x = 0;
    cur_y = 0;
    cur_attr = 0x0F;
}

void vga_clear(void)
{
    u16 blank = (u16)(' ' | ((u16)cur_attr << 8));
    for (int i = 0; i < VGA_W * VGA_H; i++) {
        VGA_MEM[i] = blank;
    }
    cur_x = 0;
    cur_y = 0;
    update_hw_cursor();
}

void vga_setcolor(u8 attr)
{
    cur_attr = attr;
}

u8 vga_attr(void)
{
    return cur_attr;
}

static void scroll_if_needed(void)
{
    if (cur_y < VGA_H) {
        return;
    }
    for (int y = 1; y < VGA_H; y++) {
        for (int x = 0; x < VGA_W; x++) {
            VGA_MEM[(y - 1) * VGA_W + x] = VGA_MEM[y * VGA_W + x];
        }
    }
    u16 blank = (u16)(' ' | ((u16)cur_attr << 8));
    for (int x = 0; x < VGA_W; x++) {
        VGA_MEM[(VGA_H - 1) * VGA_W + x] = blank;
    }
    cur_y = VGA_H - 1;
}

void vga_putc(char c)
{
    if (c == '\n') {
        cur_x = 0;
        cur_y++;
    } else if (c == '\r') {
        cur_x = 0;
    } else if (c == '\t') {
        cur_x = (cur_x + 8) & ~7;
        if (cur_x >= VGA_W) { cur_x = 0; cur_y++; }
    } else {
        VGA_MEM[cur_y * VGA_W + cur_x] = (u16)((u8)c | ((u16)cur_attr << 8));
        cur_x++;
        if (cur_x >= VGA_W) {
            cur_x = 0;
            cur_y++;
        }
    }
    scroll_if_needed();
    update_hw_cursor();
}

void vga_puts(const char *s)
{
    while (*s) { vga_putc(*s++); }
}

void vga_gotoxy(int x, int y)
{
    cur_x = x;
    cur_y = y;
    if (cur_x < 0) { cur_x = 0; }
    if (cur_y < 0) { cur_y = 0; }
    if (cur_x >= VGA_W) { cur_x = VGA_W - 1; }
    if (cur_y >= VGA_H) { cur_y = VGA_H - 1; }
    update_hw_cursor();
}

void vga_cursor(int visible)
{
    io_outb(0x3D4, 0x0A);
    if (visible) {
        io_outb(0x3D5, 0x0E);
        io_outb(0x3D4, 0x0B);
        io_outb(0x3D5, 0x0F);
    } else {
        io_outb(0x3D5, 0x20);
    }
}

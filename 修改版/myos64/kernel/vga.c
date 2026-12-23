#include "vga.h"
#include "fb.h"
#include "asm64.h"
#include "cursor.h"
#include "wm.h"

#define VGA_MEM   ((volatile u16 *)0xB8000)
#define VGA_W     80
#define VGA_H     25

#define GLYPH_W   8
#define GLYPH_H   16

static int cur_x = 0;
static int cur_y = 0;
static u8  cur_attr = 0x0F;

static int fb_active(void)
{
    return fb.ok != 0;
}

static void update_hw_cursor(void)
{
    if (fb_active()) {
        return;
    }
    u16 pos = (u16)(cur_y * VGA_W + cur_x);
    io_outb(0x3D4, 0x0F);
    io_outb(0x3D5, (u8)(pos & 0xFF));
    io_outb(0x3D4, 0x0E);
    io_outb(0x3D5, (u8)(pos >> 8));
}

void vga_init(void)
{
    fb_init();
    cur_x = 0;
    cur_y = 0;
    cur_attr = 0x0F;
    if (fb_active()) {
        fb_clear(0);
    }
}

void vga_clear(void)
{
    if (wm_console_active()) {
        wm_console_clear();
        cur_x = 0;
        cur_y = 0;
        return;
    }
    if (fb_active()) {
        fb_clear(0);
        cur_x = 0;
        cur_y = 0;
        return;
    }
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

static void fb_newline(void)
{
    int rows = fb.h / GLYPH_H;
    cur_x = 0;
    cur_y++;
    if (cur_y >= rows) {
        fb_scroll_up();
        cur_y = rows - 1;
        /* A scroll moved every pixel, so the whole screen has to go out. */
        if (fb_bb_ptr() != 0) {
            fb_present();
        }
    }
}

static void fb_putc(char c)
{
    int cols = fb.w / GLYPH_W;

    /* The pointer is composited into the same pixels the console writes, and a
       scroll shifts the whole screen. Park it before touching either, so the
       saved backdrop it restores is still what is really underneath. */
    cursor_hide();

    if (c == '\n') {
        fb_newline();
    } else if (c == '\r') {
        cur_x = 0;
    } else if (c == '\t') {
        cur_x = (cur_x + 8) & ~7;
        if (cur_x >= cols) {
            fb_newline();
        }
    } else {
        u16 px = (u16) (cur_x * GLYPH_W);
        u16 py = (u16) (cur_y * GLYPH_H);

        fb_draw_char(px, py, (u8)c, 7, 0);
        /* Only this cell changed: push 8x16 pixels instead of the whole
           framebuffer. This is what makes console output cheap on a 5 MB
           back buffer. */
        if (fb_bb_ptr() != 0) {
            fb_present_rect(px, py, GLYPH_W, GLYPH_H);
        }
        cur_x++;
        if (cur_x >= cols) {
            fb_newline();
        }
    }
    cursor_redraw();
}

static void text_putc(char c)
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
    if (cur_y >= VGA_H) {
        cur_y = VGA_H - 1;
    }
}

void vga_putc(char c)
{
    /* M3: once a window owns the terminal, characters are written into that
       window's text grid and the compositor pushes only the damaged cells. */
    if (wm_console_active()) {
        wm_console_putc(c);
        vga_getpos(&cur_x, &cur_y);
        return;
    }
    if (fb_active()) {
        fb_putc(c);
    } else {
        text_putc(c);
    }
    update_hw_cursor();
}

void vga_puts(const char *s)
{
    while (*s) { vga_putc(*s++); }
}

void vga_gotoxy(int x, int y)
{
    if (wm_console_active()) {
        wm_console_gotoxy(x, y);
        wm_console_getpos(&cur_x, &cur_y);
        return;
    }
    cur_x = x;
    cur_y = y;
    if (cur_x < 0) { cur_x = 0; }
    if (cur_y < 0) { cur_y = 0; }
    if (!fb_active()) {
        if (cur_x >= VGA_W) { cur_x = VGA_W - 1; }
        if (cur_y >= VGA_H) { cur_y = VGA_H - 1; }
    }
    update_hw_cursor();
}

/* Current text cursor, in character cells. The line editor needs it to know
   which row it is allowed to repaint. */
void vga_getpos(int *x, int *y)
{
    if (wm_console_active()) {
        wm_console_getpos(x, y);
        return;
    }
    if (x) { *x = cur_x; }
    if (y) { *y = cur_y; }
}

void vga_cursor(int visible)
{
    if (fb_active()) {
        return;
    }
    io_outb(0x3D4, 0x0A);
    if (visible) {
        io_outb(0x3D5, 0x0E);
        io_outb(0x3D4, 0x0B);
        io_outb(0x3D5, 0x0F);
    } else {
        io_outb(0x3D5, 0x20);
    }
}

#include "fb.h"
#include "kstring.h"
#include "mm.h"
#include "hankaku_data.h"

#define GLYPH_W 8
#define GLYPH_H 16

/* Boot loader VBE block at physical 0x600 (identity mapped in long mode):
 * +0 w u16, +2 h u16, +4 pitch u16, +6 bpp u16, +8 lfb u32, +0xc ok u16. */
static volatile u16 *boot16 = (volatile u16 *) 0x600;

struct fb_info fb;

/* Draw target. NULL back buffer = draw straight at the LFB (boot console). */
static u8 *bb;
static u8 *draw_base;

/* Legacy 16-colour palette, the same indices the text console passes as fg/bg
 * (7 = light gray on 0 = black). 8bpp writes the index, 32bpp the RGB. */
static const u32 pal16[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

void fb_init(void)
{
    fb.w     = boot16[0];
    fb.h     = boot16[1];
    fb.pitch = boot16[2];
    fb.bpp   = boot16[3];
    fb.lfb   = *(volatile u32 *) (0x600 + 8);
    fb.ok    = (fb.w > 0 && fb.h > 0 && fb.bpp > 0) ? 1 : 0;
    bb       = 0;
    draw_base = (u8 *) (uptr) fb.lfb;
}

u32 fb_bytespp(void)
{
    return (fb.bpp == 32) ? 4 : 1;
}

u32 fb_rgb(u8 idx)
{
    return pal16[idx & 0x0F];
}

/* ---------------------------- targets ------------------------------ */

int fb_bb_init(void)
{
    u32 bytes;
    if (!fb.ok || fb.bpp != 32) {
        return -1;                       /* back buffer is 32bpp only */
    }
    bytes = (u32) fb.pitch * fb.h;
    bb = (u8 *) kmalloc(bytes);
    if (bb == 0) {
        return -1;
    }
    kmemset(bb, 0, bytes);
    return 0;
}

u8 *fb_bb_ptr(void)
{
    return bb;
}

void fb_bb_begin(void)
{
    if (bb != 0) {
        draw_base = bb;
    }
}

void fb_lfb_begin(void)
{
    draw_base = (u8 *) (uptr) fb.lfb;
}

void fb_present_rect(u16 x, u16 y, u16 w, u16 h)
{
    u8 *lfb;
    u32 row, bytes;

    if (!fb.ok || bb == 0 || fb.bpp != 32) {
        return;
    }
    if (x >= fb.w || y >= fb.h) {
        return;
    }
    if ((u32) x + w > fb.w) { w = (u16) (fb.w - x); }
    if ((u32) y + h > fb.h) { h = (u16) (fb.h - y); }
    lfb   = (u8 *) (uptr) fb.lfb;
    bytes = (u32) w * 4;
    for (row = 0; row < h; row++) {
        kmemcpy(lfb + (uptr)(y + row) * fb.pitch + (uptr) x * 4,
                bb  + (uptr)(y + row) * fb.pitch + (uptr) x * 4, bytes);
    }
}

void fb_present(void)
{
    fb_present_rect(0, 0, fb.w, fb.h);
}

/* ---------------------------- pixels ------------------------------- */

static inline void put_px(u16 x, u16 y, u32 rgb)
{
    if (fb.bpp == 32) {
        *(u32 *) (draw_base + (uptr) y * fb.pitch + (uptr) x * 4) = rgb & 0x00FFFFFF;
    } else {
        draw_base[(uptr) y * fb.pitch + x] = (u8) rgb;
    }
}

static inline u32 get_px(u16 x, u16 y)
{
    if (fb.bpp == 32) {
        return *(u32 *) (draw_base + (uptr) y * fb.pitch + (uptr) x * 4) & 0x00FFFFFF;
    }
    return draw_base[(uptr) y * fb.pitch + x];
}

void fb_pixel(u16 x, u16 y, u32 rgb)
{
    if (!fb.ok || x >= fb.w || y >= fb.h) {

        return;
    }
    put_px(x, y, rgb);
}

u32 fb_pixel_get(u16 x, u16 y)
{
    if (!fb.ok || x >= fb.w || y >= fb.h) {
        return 0;
    }
    return get_px(x, y);
}

/* Write one pixel straight at the LFB, ignoring the back buffer. The software
   pointer uses this so it never pollutes the compositor's own image: erasing it
   is then a plain fb_present_rect() of the area it covered. */
void fb_lfb_pixel(u16 x, u16 y, u32 rgb)
{
    u8 *base;

    if (!fb.ok || x >= fb.w || y >= fb.h) {
        return;
    }
    base = (u8 *) (uptr) fb.lfb;
    if (fb.bpp == 32) {
        *(u32 *) (base + (uptr) y * fb.pitch + (uptr) x * 4) = rgb & 0x00FFFFFF;
    } else {
        base[(uptr) y * fb.pitch + x] = (u8) rgb;
    }
}

/* 8.8 fixed point alpha, /255 without a divide. */
static inline u32 mix(u32 dst, u32 src, u32 a)
{
    u32 r, g, b;
    u32 ia = 255 - a;
    r = ((((src >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * ia) + 128) / 255;
    g = ((((src >>  8) & 0xFF) * a + ((dst >>  8) & 0xFF) * ia) + 128) / 255;
    b = ((((src      ) & 0xFF) * a + ((dst      ) & 0xFF) * ia) + 128) / 255;
    return (r << 16) | (g << 8) | b;
}

void fb_fill_rect(u16 x, u16 y, u16 w, u16 h, u32 rgb)
{
    u32 xx, yy;

    if (!fb.ok) {
        return;
    }
    if (fb.bpp == 32) {
        for (yy = y; yy < (u32) y + h && yy < fb.h; yy++) {
            u32 *line = (u32 *) (draw_base + (uptr) yy * fb.pitch);
            for (xx = x; xx < (u32) x + w && xx < fb.w; xx++) {
                line[xx] = rgb & 0x00FFFFFF;
            }
        }
    } else {
        for (yy = y; yy < (u32) y + h && yy < fb.h; yy++) {
            u8 *line = draw_base + (uptr) yy * fb.pitch;
            for (xx = x; xx < (u32) x + w && xx < fb.w; xx++) {
                line[xx] = (u8) rgb;
            }
        }
    }
}

void fb_blend_rect(u16 x, u16 y, u16 w, u16 h, u32 rgb, u8 a)
{
    u32 xx, yy;

    if (!fb.ok || a == 0) {
        return;
    }
    if (a >= 255 || fb.bpp != 32) {
        fb_fill_rect(x, y, w, h, rgb);
        return;
    }
    for (yy = y; yy < (u32) y + h && yy < fb.h; yy++) {
        for (xx = x; xx < (u32) x + w && xx < fb.w; xx++) {
            put_px((u16) xx, (u16) yy, mix(get_px((u16) xx, (u16) yy), rgb, a));
        }
    }
}

void fb_vgrad(u16 x, u16 y, u16 w, u16 h, u32 top, u32 bottom)
{
    u32 row, r0, g0, b0, r1, g1, b1;

    if (!fb.ok || h == 0) {
        return;
    }
    r0 = (top >> 16) & 0xFF; g0 = (top >> 8) & 0xFF; b0 = top & 0xFF;
    r1 = (bottom >> 16) & 0xFF; g1 = (bottom >> 8) & 0xFF; b1 = bottom & 0xFF;
    for (row = 0; row < h && (u32) y + row < fb.h; row++) {
        u32 t = (h > 1) ? (row * 255) / (h - 1) : 0;
        u32 c = (((r0 * (255 - t) + r1 * t) / 255) << 16)
              | (((g0 * (255 - t) + g1 * t) / 255) << 8)
              |  ((b0 * (255 - t) + b1 * t) / 255);
        u32 xx;
        if (fb.bpp == 32) {
            u32 *line = (u32 *) (draw_base + (uptr)(y + row) * fb.pitch);
            for (xx = x; xx < (u32) x + w && xx < fb.w; xx++) {
                line[xx] = c;
            }
        } else {
            u8 *line = draw_base + (uptr)(y + row) * fb.pitch;
            for (xx = x; xx < (u32) x + w && xx < fb.w; xx++) {
                line[xx] = (u8) c;
            }
        }
    }
}

/* Rounded rectangle: one circle test per pixel in the four corner squares and
 * a linear coverage ramp over the last pixel, so the edge is antialiased
 * instead of stair-stepped. This is the primitive the Aero look needs. */
void fb_round_rect(u16 x, u16 y, u16 w, u16 h, u16 r, u32 rgb, u8 a)
{
    u32 yy;
    int r2;

    if (!fb.ok || w == 0 || h == 0) {
        return;
    }
    if (r == 0 || (u32) r * 2 > w || (u32) r * 2 > h) {
        if (a >= 255) {
            fb_fill_rect(x, y, w, h, rgb);
        } else {
            fb_blend_rect(x, y, w, h, rgb, a);
        }
        return;
    }
    r2 = (int) r;

    for (yy = 0; yy < h; yy++) {
        u32 row = (u32) y + yy;
        u32 xx;
        if (row >= fb.h) {
            break;
        }
        for (xx = 0; xx < w; xx++) {
            u32 col = (u32) x + xx;
            int dx = 0, dy = 0;
            int cov = 255;

            if (col >= fb.w) {
                break;
            }
            /* distance (negative = outside) to the nearest corner circle */
            if (xx < (u32) r2) {
                dx = (int) xx - r2;
            } else if (xx >= (u32) (w - r2)) {
                dx = (int) xx - (int) (w - r2 - 1);
            }
            if (yy < (u32) r2) {
                dy = (int) yy - r2;
            } else if (yy >= (u32) (h - r2)) {
                dy = (int) yy - (int) (h - r2 - 1);
            }
            if (dx != 0 || dy != 0) {
                int d2 = dx * dx + dy * dy;
                int rr = r2 * r2;
                int edge = rr - d2;
                if (edge < 0) {
                    /* within one pixel of the circle: partial coverage */
                    if (edge < -(2 * r2 + 1)) {
                        continue;            /* clearly outside */
                    }
                    cov = 255 - (int) ((-edge) * 255 / (2 * r2 + 1));
                    if (cov <= 0) {
                        continue;
                    }
                }
            }
            if (a >= 255 && cov >= 255) {
                put_px((u16) col, (u16) row, rgb);
            } else {
                u32 alpha = ((u32) a * (u32) cov) / 255;
                put_px((u16) col, (u16) row,
                       mix(get_px((u16) col, (u16) row), rgb, alpha));
            }
        }
    }
}

/* Text over translucent surfaces: only the glyph pixels are written, the
 * background is left alone (so a window title can sit on glass). */
void fb_text_rgb(u16 x, u16 y, const char *s, u32 fg)
{
    if (!fb.ok || s == 0) {
        return;
    }
    for (; *s != 0; s++) {
        u8 ch = (u8) *s;
        const u8 *g;
        int row, col;

        if ((u32) x + GLYPH_W > fb.w) {
            break;
        }
        if (ch >= 128) {
            ch = '?';
        }
        g = hankaku_bin + (u32) ch * 16;
        for (row = 0; row < GLYPH_H; row++) {
            u8 bits = g[row];
            for (col = 0; col < GLYPH_W; col++) {
                if (bits & (0x80 >> col)) {
                    if ((u32) y + row < fb.h) {
                        put_px((u16) (x + col), (u16) (y + row), fg);
                    }
                }
            }
        }
        x = (u16) (x + GLYPH_W);
    }
}


void fb_blit(u16 dx, u16 dy, const u32 *src, u16 sw, u16 sh)
{
    u32 yy, xx;

    if (!fb.ok || fb.bpp != 32 || src == 0) {
        return;
    }
    for (yy = 0; yy < sh; yy++) {
        u32 row = (u32) dy + yy;
        if (row >= fb.h) {
            break;
        }
        for (xx = 0; xx < sw; xx++) {
            u32 col = (u32) dx + xx;
            if (col >= fb.w) {
                break;
            }
            put_px((u16) col, (u16) row, src[yy * sw + xx]);
        }
    }
}

/* ------------------------- text console ---------------------------- */

void fb_clear(u8 bg)
{
    u32 bytes, i;

    if (!fb.ok) {
        return;
    }
    bytes = (u32) fb.pitch * fb.h;
    if (fb.bpp == 32) {
        u32 *p = (u32 *) draw_base;
        u32 c = fb_rgb(bg) & 0x00FFFFFF;
        for (i = 0; i < bytes / 4; i++) {
            p[i] = c;
        }
    } else {
        kmemset(draw_base, bg, bytes);
    }
}

/* Scroll the text console up one glyph row: rows 1..bottom move up, last row
 * cleared to background.  Source is above destination, so a forward copy is
 * safe. */
void fb_scroll_up(void)
{
    u8 *base;
    u32 rowbytes, copybytes;

    if (!fb.ok) {
        return;
    }
    base = draw_base;
    rowbytes  = (u32) fb.pitch * GLYPH_H;
    copybytes = (u32) fb.pitch * (fb.h - GLYPH_H);
    kmemcpy(base, base + rowbytes, copybytes);
    kmemset(base + (u32) fb.pitch * (fb.h - GLYPH_H), 0, rowbytes);
}

/* Draw one 8x16 ASCII glyph at pixel position (x, y). fg/bg are legacy palette
 * indices: on 8bpp they are written as indices (0 = black, 7 = light gray,
 * matching the old white-on-black text look), on 32bpp they are mapped to RGB. */
void fb_draw_char(u16 x, u16 y, u8 ch, u8 fg, u8 bg)
{
    const u8 *g;
    int row, col;

    if (!fb.ok) {
        return;
    }
    if (ch >= 128) {
        ch = '?';
    }
    if ((u32) x + GLYPH_W > fb.w || (u32) y + GLYPH_H > fb.h) {
        return;
    }
    g = hankaku_bin + (u32) ch * 16;

    if (fb.bpp == 32) {
        u32 cfg = fb_rgb(fg) & 0x00FFFFFF;
        u32 cbg = fb_rgb(bg) & 0x00FFFFFF;
        for (row = 0; row < GLYPH_H; row++) {
            u32 *line = (u32 *) (draw_base + (uptr)(y + row) * fb.pitch) + x;
            u8 bits = g[row];
            for (col = 0; col < GLYPH_W; col++) {
                line[col] = (bits & (0x80 >> col)) ? cfg : cbg;
            }
        }
    } else {
        for (row = 0; row < GLYPH_H; row++) {
            u8 bits = g[row];
            u8 *line = draw_base + (uptr)(y + row) * fb.pitch + x;
            for (col = 0; col < GLYPH_W; col++) {
                line[col] = (bits & (0x80 >> col)) ? fg : bg;
            }
        }
    }
}

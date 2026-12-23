#ifndef MYOS_FB_H
#define MYOS_FB_H
#include "types.h"

/* Linear framebuffer description, filled from the boot loader's VBE probe
 * block at physical 0x600 (see boot/head.asm). */
struct fb_info {
    u16  w;      /* X resolution in pixels  */
    u16  h;      /* Y resolution in pixels  */
    u16  pitch;  /* bytes per scanline      */
    u16  bpp;    /* bits per pixel (32 or 8)*/
    u32  lfb;    /* LFB physical base      */
    u16  ok;     /* 1 = VBE mode reported   */
};

extern struct fb_info fb;

void fb_init(void);
void fb_clear(u8 bg);
void fb_scroll_up(void);
void fb_draw_char(u16 x, u16 y, u8 ch, u8 fg, u8 bg);

/* ---- graphics base (Alpha 1.74) ----------------------------------------
   Colours are 0x00RRGGBB. On an 8bpp mode only the low byte is written, so a
   caller that has to work on both paths should pass palette indices through
   fb_rgb() first. Everything draws into the current target: the LFB, or the
   back buffer once fb_bb_init() ran and fb_bb_begin() selected it. */
u32  fb_bytespp(void);
u32  fb_rgb(u8 idx);
void fb_bb_begin(void);          /* draw into the back buffer */
u8  *fb_bb_ptr(void);            /* back buffer base (NULL = LFB target) */
void fb_lfb_begin(void);         /* draw straight at the LFB  */
int  fb_bb_init(void);           /* allocate the back buffer (needs the heap) */
void fb_present(void);           /* back buffer -> LFB, whole screen */
void fb_present_rect(u16 x, u16 y, u16 w, u16 h);

void fb_pixel(u16 x, u16 y, u32 rgb);
void fb_lfb_pixel(u16 x, u16 y, u32 rgb);   /* always the LFB, never the back buffer */
u32  fb_pixel_get(u16 x, u16 y);
void fb_fill_rect(u16 x, u16 y, u16 w, u16 h, u32 rgb);
void fb_blend_rect(u16 x, u16 y, u16 w, u16 h, u32 rgb, u8 a);
void fb_vgrad(u16 x, u16 y, u16 w, u16 h, u32 top, u32 bottom);
/* Rounded rectangle with a one-pixel antialiased edge. a = 255 is opaque. */
void fb_round_rect(u16 x, u16 y, u16 w, u16 h, u16 r, u32 rgb, u8 a);
void fb_blit(u16 dx, u16 dy, const u32 *src, u16 sw, u16 sh);
/* Glyph text with no background box (transparent over a blurred/glass fill). */
void fb_text_rgb(u16 x, u16 y, const char *s, u32 fg);

#endif

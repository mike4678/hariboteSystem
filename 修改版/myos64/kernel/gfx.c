#include "gfx.h"
#include "fb.h"

/* M1 · graphics base. Nothing here is a window manager yet: it proves the
 * pipeline the WM will stand on -- 32bpp LFB, a software back buffer, alpha
 * blending, antialiased rounded rectangles, and a present step that pushes the
 * buffer to the LFB. The silhouette is deliberately Aero-shaped (glass panel,
 * rounded corners, taskbar with translucency) so regressions are visible. */

#define GLASS_BODY   0x1E2A38
#define GLASS_TITLE  0x3E6FA8
#define TEXT_LIGHT   0xF2F6FA
#define TEXT_DIM     0xC2CCD8
#define TASKBAR_RGB  0x0B1626

/* One blend, checked against the arithmetic the compositor will rely on. */
static int test_blend(void)
{
    u32 before, after, want;
    u32 r, g, b, ia;

    fb_bb_begin();
    fb_fill_rect(8, 8, 8, 8, 0x204060);
    before = fb_pixel_get(10, 10);
    fb_blend_rect(10, 10, 1, 1, 0xFFFFFF, 128);
    after = fb_pixel_get(10, 10);

    ia = 255 - 128;
    r = (((0xFF * 128u) + (((before >> 16) & 0xFF) * ia) + 128) / 255) & 0xFF;
    g = (((0xFF * 128u) + (((before >>  8) & 0xFF) * ia) + 128) / 255) & 0xFF;
    b = (((0xFF * 128u) + (( before        & 0xFF) * ia) + 128) / 255) & 0xFF;
    want = (r << 16) | (g << 8) | b;
    return (after == want) ? 0 : 1;
}

/* Rounded corner must actually be transparent at the extreme corner and solid
 * at the centre of the panel. */
static int test_round(void)
{
    fb_bb_begin();
    fb_fill_rect(40, 40, 100, 100, 0x000000);
    fb_round_rect(40, 40, 100, 100, 20, 0xFF0000, 255);
    if (fb_pixel_get(41, 41) != 0x000000) {
        return 2;                     /* corner should stay background */
    }
    if (fb_pixel_get(90, 90) != 0xFF0000) {
        return 3;                     /* body must be solid */
    }
    return 0;
}

/* Back buffer -> LFB -> read back from the LFB itself (bypassing the buffer). */
static int test_present(void)
{
    fb_bb_begin();
    fb_fill_rect(200, 200, 16, 16, 0x00FF00);
    fb_present_rect(200, 200, 16, 16);
    fb_lfb_begin();
    if (fb_pixel_get(205, 205) != 0x00FF00) {
        return 4;
    }
    fb_bb_begin();
    return 0;
}

int gfx_selftest(void)
{
    int rc;

    if (!fb.ok) {
        return -1;
    }
    if (fb.bpp != 32) {
        return -2;                    /* only the 32bpp path is claimed */
    }
    if ((rc = test_blend()) != 0) {
        return rc;
    }
    if ((rc = test_round()) != 0) {
        return rc;
    }
    if ((rc = test_present()) != 0) {
        return rc;
    }
    fb_lfb_begin();                   /* console text keeps reaching the screen */
    return 0;
}


void gfx_desktop_preview(void)
{
    u16 w = fb.w;
    u16 h = fb.h;
    u16 px, py, pw, ph;
    u16 bar_h = 44;

    if (!fb.ok || fb.bpp != 32) {
        return;
    }
    fb_bb_begin();

    /* wallpaper: Vista-ish vertical gradient */
    fb_vgrad(0, 0, w, h, 0x0E2A47, 0x5E9BD1);

    /* main glass panel with a drop shadow */
    pw = (u16) (w * 3 / 5);
    ph = (u16) (h * 2 / 5);
    if (pw > 760) { pw = 760; }
    if (ph > 380) { ph = 380; }
    px = (u16) ((w - pw) / 2);
    py = (u16) (h / 6);

    fb_round_rect((u16) (px + 8), (u16) (py + 10), pw, ph, 18, 0x000000, 90);
    fb_round_rect(px, py, pw, ph, 18, GLASS_BODY, 205);
    fb_round_rect(px, py, pw, 46, 18, GLASS_TITLE, 165);
    fb_fill_rect(px, (u16) (py + 34), pw, 12, GLASS_TITLE);   /* square off */

    /* title bar text + rule */
    fb_text_rgb((u16) (px + 16), (u16) (py + 14), "MyOS  64-bit  Alpha 1.77", TEXT_LIGHT);
    fb_blend_rect(px, (u16) (py + 46), pw, 1, 0xFFFFFF, 70);

    /* body text: what the M1 pipeline now provides */
    fb_text_rgb((u16) (px + 20), (u16) (py + 66),
                "VBE 32bpp mode, software back buffer, alpha compositing:", TEXT_LIGHT);
    fb_text_rgb((u16) (px + 28), (u16) (py + 90), "fill / blend / vertical gradient", TEXT_DIM);
    fb_text_rgb((u16) (px + 28), (u16) (py + 110), "antialiased rounded rectangles", TEXT_DIM);
    fb_text_rgb((u16) (px + 28), (u16) (py + 130), "present: back buffer -> LFB", TEXT_DIM);
    fb_text_rgb((u16) (px + 28), (u16) (py + 150), "16-colour text palette mapped to RGB", TEXT_DIM);

    /* translucent card floating over the panel */
    fb_round_rect((u16) (px + pw - 250), (u16) (py + ph - 150), 230, 120, 14, 0xFFFFFF, 46);
    fb_round_rect((u16) (px + pw - 250), (u16) (py + ph - 150), 230, 120, 14, 0xFFFFFF, 18);
    fb_text_rgb((u16) (px + pw - 232), (u16) (py + ph - 132), "glass layer", TEXT_LIGHT);
    fb_text_rgb((u16) (px + pw - 232), (u16) (py + ph - 110), "alpha 46 over panel", TEXT_DIM);
    fb_text_rgb((u16) (px + pw - 232), (u16) (py + ph - 90), "alpha 18 double pass", TEXT_DIM);

    /* taskbar */
    fb_blend_rect(0, (u16) (h - bar_h), w, bar_h, TASKBAR_RGB, 205);
    fb_blend_rect(0, (u16) (h - bar_h), w, 1, 0xFFFFFF, 60);
    fb_round_rect(10, (u16) (h - bar_h + 8), 120, 28, 8, 0x2F6FA8, 190);
    fb_text_rgb(22, (u16) (h - bar_h + 14), "Start", TEXT_LIGHT);

    gfx_mode_stamp();
}

/* decimal stamp in the corner: shows the mode actually negotiated by the boot
 * loader, so a screenshot cannot be mistaken for a canned bitmap. */
static void text_u32(u16 x, u16 y, u32 v, u32 fg)
{
    char b[12];
    int i = 11;

    b[i] = 0;
    if (v == 0) {
        b[--i] = '0';
    }
    while (v != 0 && i > 0) {
        b[--i] = (char) ('0' + (v % 10));
        v /= 10;
    }
    fb_text_rgb(x, y, &b[i], fg);
}

void gfx_mode_stamp(void)
{
    u16 x = 12;

    fb_text_rgb(x, 12, "mode", TEXT_LIGHT);
    x = (u16) (x + 5 * 8);
    text_u32(x, 12, fb.w, TEXT_LIGHT);
    x = (u16) (x + 5 * 8);
    fb_text_rgb(x, 12, "x", TEXT_LIGHT);
    x = (u16) (x + 8);
    text_u32(x, 12, fb.h, TEXT_LIGHT);
    x = (u16) (x + 5 * 8);
    fb_text_rgb(x, 12, "x", TEXT_LIGHT);
    x = (u16) (x + 8);
    text_u32(x, 12, fb.bpp, TEXT_LIGHT);
    x = (u16) (x + 3 * 8);
    fb_text_rgb(x, 12, "pitch", TEXT_DIM);
    x = (u16) (x + 6 * 8);
    text_u32(x, 12, fb.pitch, TEXT_DIM);
}

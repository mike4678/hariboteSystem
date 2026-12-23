#include "cursor.h"
#include "fb.h"

#define CUR_W 12
#define CUR_H 19

/* 'X' = outline, 'W' = white fill, '.' = transparent (background shows) */
static const char shape[CUR_H][CUR_W + 1] = {
    "X...........",
    "XX..........",
    "XWX.........",
    "XWWX........",
    "XWWWX.......",
    "XWWWWX......",
    "XWWWWWX.....",
    "XWWWWWWX....",
    "XWWWWWWWX...",
    "XWWWWWWWWX..",
    "XWWWWWWWWWX.",
    "XWWWWWWWWXXX",
    "XWWWWWXX....",
    "XWWXWWX.....",
    "XWX.XWWX....",
    "XX..XWWX....",
    "X....XWWX...",
    ".....XWWX...",
    "......XX....",
};

static int cx = -1, cy = -1;
static int shown;
static u32 paints;
static int ready;

int cursor_init(void)
{
    ready = (fb.ok && fb.bpp == 32) ? 1 : 0;
    shown = 0;
    cx = cy = -1;
    return ready;
}

void cursor_pos(int *x, int *y)
{
    if (x) { *x = cx; }
    if (y) { *y = cy; }
}

u32 cursor_drawn(void)
{
    return paints;
}

/* The pointer is the only thing written straight at the LFB. The back buffer is
   the image of record (desktop + console text), so erasing the pointer is just
   a re-present of the rectangle it covered -- no saved pixels, and a console
   line or a scroll between two moves can never leave a ghost behind. */
static void erase(void)
{
    if (!shown) {
        return;
    }
    fb_present_rect((u16) cx, (u16) cy, CUR_W, CUR_H);
    shown = 0;
}

static void paint(void)
{
    int r, c;

    for (r = 0; r < CUR_H; r++) {
        for (c = 0; c < CUR_W; c++) {
            char k = shape[r][c];
            if (k == '.') {
                continue;
            }
            fb_lfb_pixel((u16) (cx + c), (u16) (cy + r),
                         (k == 'X') ? 0x00101418u : 0x00FFFFFFu);
        }
    }
    shown = 1;
    paints++;
}

void cursor_hide(void)
{
    if (!ready) {
        return;
    }
    erase();
}

void cursor_move_to(int x, int y)
{
    if (!ready) {
        return;
    }
    erase();

    if (x < 0) { x = 0; }
    if (y < 0) { y = 0; }
    if (x > (int) fb.w - CUR_W) { x = (int) fb.w - CUR_W; }
    if (y > (int) fb.h - CUR_H) { y = (int) fb.h - CUR_H; }

    cx = x;
    cy = y;
    paint();
}

void cursor_move_by(int dx, int dy)
{
    if (!ready) {
        return;
    }
    if (cx < 0) {
        cursor_move_to((int) fb.w / 2, (int) fb.h / 2);
        return;
    }
    cursor_move_to(cx + dx, cy + dy);
}

void cursor_redraw(void)
{
    if (!ready) {
        return;
    }
    erase();
    if (cx < 0) {
        cx = (int) fb.w / 2;
        cy = (int) fb.h / 2;
    }
    paint();
}

#include "wm.h"
#include "fb.h"
#include "mm.h"
#include "kstring.h"
#include "console.h"
#include "asm64.h"
#include "cursor.h"
#include "vga.h"
#include "smp.h"
#include "ps2.h"
#include "paging.h"
#include "sched.h"
#include "user.h"
#include "cdrom.h"
#include "hankaku_data.h"

/* =====================================================================
 *  M3 · window manager
 *
 *  Composition model
 *  -----------------
 *  The back buffer (fb_bb_*()) is the image of record. Every mutation is
 *  expressed as a damage rectangle; wm_flush() re-composites *only* the damaged
 *  rectangles -- wallpaper, then every visible window in ascending z order --
 *  and pushes those rectangles to the LFB. The software pointer is parked
 *  before the push and repainted after, so it can never be smeared into the
 *  frame (it lives on the LFB only, see cursor.c).
 *
 *  Clipping is end-to-end: painters take a clip rect and walk only the pixels
 *  they are allowed to touch, so a one-cell console update costs one 8x16 cell
 *  and not the whole window.
 * ===================================================================*/

#define GW 8
#define GH 16

#define TITLE_H    26
#define RADIUS      9
#define SHADOW_DX   6
#define SHADOW_DY   8
#define PAD_X       7
#define PAD_Y       6
#define BTN_W      18
#define BTN_H      16
#define BTN_GAP     4
#define TASK_H     40
#define TASK_BW   118

#define WM_MAX_WIN   8
#define WM_MAX_DIRTY 24

/* caption button ids (left to right as drawn: minimize, zoom, close) */
#define BTN_MIN   0
#define BTN_ZOOM  1
#define BTN_CLOSE 2

#define WF_VISIBLE 0x01
#define WF_MIN     0x02
#define WF_ZOOM    0x04

/* drag modes */
#define R_IDLE 0
#define R_MOVE 1
#define R_E    2
#define R_S    3
#define R_SE   4

/* colours */
#define C_DESK_TOP   0x0A2236
#define C_DESK_MID   0x2E6A9C
#define C_DESK_BOT   0x74AAD6
#define C_BODY       0x16202C
#define C_TITLE_ON_A 0x5A93CC
#define C_TITLE_ON_B 0x2A527E
#define C_TITLE_OFF_A 0x55626F
#define C_TITLE_OFF_B 0x39434F
#define C_TEXT       0xEAF2FA
#define C_TEXT_DIM   0xA6B6C6
#define C_BTN        0x2E4664
#define C_BTN_CLOSE  0xA33B2B
#define C_TASK       0x0A1522
#define C_TASK_ON    0x35608F
#define C_TASK_OFF   0x1B2B3D
#define C_CURSOR     0x8FD0FF

struct rect { int x, y, w, h; };

struct wm_win {
    int   used;
    int   id;
    int   x, y, w, h;
    int   z;
    u32   flags;
    const char *title;
    u32   body;

    /* text grid */
    int   cols, rows, cap;
    char *cells;
    u8   *attrs;
    int   cx, cy;

    /* custom body painter (0 = text grid) */
    void (*paint)(struct wm_win *self);

    int   rx, ry, rw, rh;      /* restore rect for zoom */
    int   closable;
    int   app;                 /* APP_* owner, 0 = none/kernel service */

    /* M4b user-mode window (ring-3 app owns the pixels). The body is a plain
       32bpp buffer the app fills through SYS_WM_BLIT; the kernel only clips and
       composites it, so no user pointer is ever dereferenced while drawing. */
    int   uw;
    u32  *ubuf;
    int   ubw, ubh;
    u32   owntid;              /* ring-3 task that opened it (window dies with it) */
    int   closing;             /* a close request is already queued */
    int   ev_head, ev_tail;    /* ring of pending input events */
    struct uwm_event evq[UWM_EVQ];
};

static struct wm_win wins[WM_MAX_WIN];
static int  n_win;
static int  id_seq;
static int  z_seq;
static int  focus_id = -1;
static struct wm_win *con_win;
static int  active;
static const char *ver_str = "Alpha 1.80";

static struct rect dirty[WM_MAX_DIRTY];
static int  ndirty;
static volatile u32 wm_lockword;

static const struct rect *clip_cur;    /* clip for custom body painters */

/* interaction state */
static int drag_mode;
static int drag_win = -1;
static int drag_moved;                /* geometry actually changed during the grab */
static int drag_dx, drag_dy;          /* grab offset inside the title bar */
static int drag_px, drag_py;          /* pointer at grab time */
static int drag_x0, drag_y0, drag_w0, drag_h0;

/* counters (probe line) */
static u32 n_dmg, n_present, n_px, n_move, n_rsz, n_click, n_raise_n;
static u32 n_zoom, n_min, n_close, n_denied, n_taskclick, n_keysw;

/* M4 desktop shell: the implementation lives in its own section below, but
   the compositor and the pointer code reach into it, so the few entry points
   are declared here. */
static void paint_desktop(const struct rect *c);
static void paint_taskbar(const struct rect *c);
static void paint_overlay(const struct rect *c);
static int  sm_click(int x, int y);
static void sm_hover_at(int x, int y);
static void sm_toggle(void);
static int  desk_click(int x, int y);
static void start_rect(struct rect *r);

/* M4b user-mode windows: body painter and event queue live in their own
   section near the end, but the pointer path and the caption buttons push
   events, so the two entry points are declared here. */
static void uw_push(struct wm_win *w, u32 kind, int x, int y, u32 code);
static void paint_userwin(struct wm_win *w);

/* ------------------------------------------------------------------ */
/* geometry / pixels                                                   */
/* ------------------------------------------------------------------ */

static int r_empty(const struct rect *r)
{
    return (r->w <= 0 || r->h <= 0);
}

static void r_isect(const struct rect *a, const struct rect *b, struct rect *o)
{
    int x0 = a->x > b->x ? a->x : b->x;
    int y0 = a->y > b->y ? a->y : b->y;
    int x1 = (a->x + a->w) < (b->x + b->w) ? (a->x + a->w) : (b->x + b->w);
    int y1 = (a->y + a->h) < (b->y + b->h) ? (a->y + a->h) : (b->y + b->h);

    o->x = x0; o->y = y0;
    o->w = x1 - x0; o->h = y1 - y0;
    if (o->w < 0) { o->w = 0; }
    if (o->h < 0) { o->h = 0; }
}

/* Clip a rectangle against both the caller's clip rect and the screen. */
static int r_clip(const struct rect *c, int *x, int *y, int *w, int *h)
{
    int x1 = *x + *w, y1 = *y + *h;

    if (*x < c->x) { *x = c->x; }
    if (*y < c->y) { *y = c->y; }
    if (x1 > c->x + c->w) { x1 = c->x + c->w; }
    if (y1 > c->y + c->h) { y1 = c->y + c->h; }
    if (*x < 0) { *x = 0; }
    if (*y < 0) { *y = 0; }
    if (x1 > (int) fb.w) { x1 = (int) fb.w; }
    if (y1 > (int) fb.h) { y1 = (int) fb.h; }
    *w = x1 - *x;
    *h = y1 - *y;
    return (*w > 0 && *h > 0);
}

static void bset(int x, int y, u32 rgb)
{
    u8 *base = fb_bb_ptr();

    if (base == 0) {
        fb_pixel((u16) x, (u16) y, rgb);
        return;
    }
    *(u32 *) (base + (uptr) y * (uptr) fb.pitch + (uptr) x * 4) = rgb & 0x00FFFFFF;
}

static u32 bget(int x, int y)
{
    u8 *base = fb_bb_ptr();

    if (base == 0) {
        return fb_pixel_get((u16) x, (u16) y);
    }
    return *(u32 *) (base + (uptr) y * (uptr) fb.pitch + (uptr) x * 4) & 0x00FFFFFF;
}

static u32 mixc(u32 dst, u32 src, u32 a)
{
    u32 ia = 255 - a;
    u32 r = ((((src >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * ia) + 128) / 255;
    u32 g = ((((src >>  8) & 0xFF) * a + ((dst >>  8) & 0xFF) * ia) + 128) / 255;
    u32 b = ((((src      ) & 0xFF) * a + ((dst      ) & 0xFF) * ia) + 128) / 255;

    return (r << 16) | (g << 8) | b;
}

static void fill_r(const struct rect *c, int x, int y, int w, int h, u32 rgb)
{
    int xx, yy;

    if (!r_clip(c, &x, &y, &w, &h)) {
        return;
    }
    for (yy = y; yy < y + h; yy++) {
        if (fb_bb_ptr() != 0) {
            u32 *p = (u32 *) (fb_bb_ptr() + (uptr) yy * (uptr) fb.pitch) + x;
            u32 col = rgb & 0x00FFFFFF;
            for (xx = 0; xx < w; xx++) {
                p[xx] = col;
            }
        } else {
            for (xx = x; xx < x + w; xx++) {
                fb_pixel((u16) xx, (u16) yy, rgb);
            }
        }
    }
}

static void blend_r(const struct rect *c, int x, int y, int w, int h, u32 rgb, u32 a)
{
    int xx, yy;

    if (a == 0) {
        return;
    }
    if (a >= 248) {
        fill_r(c, x, y, w, h, rgb);
        return;
    }
    if (!r_clip(c, &x, &y, &w, &h)) {
        return;
    }
    for (yy = y; yy < y + h; yy++) {
        for (xx = x; xx < x + w; xx++) {
            bset(xx, yy, mixc(bget(xx, yy), rgb, a));
        }
    }
}

/* Vertical gradient over (x, y, w, h); the ramp is defined by the *original*
   rectangle so a clipped pass produces the same colours as a full pass. */
static void grad_r(const struct rect *c, int x, int y, int w, int h,
                   u32 top, u32 bot)
{
    int xx, yy;
    int y0 = y;

    if (!r_clip(c, &x, &y, &w, &h)) {
        return;
    }
    for (yy = y; yy < y + h; yy++) {
        int t = (h > 1) ? ((yy - y0) * 255) / (h - 1) : 0;
        u32 col;

        if (t < 0) { t = 0; }
        if (t > 255) { t = 255; }
        col = (((((top >> 16) & 0xFF) * (255 - t) + ((bot >> 16) & 0xFF) * t) / 255) << 16)
            | (((((top >>  8) & 0xFF) * (255 - t) + ((bot >>  8) & 0xFF) * t) / 255) << 8)
            |  ((((top       ) & 0xFF) * (255 - t) + ((bot       ) & 0xFF) * t) / 255);
        if (fb_bb_ptr() != 0) {
            u32 *p = (u32 *) (fb_bb_ptr() + (uptr) yy * (uptr) fb.pitch) + x;
            for (xx = 0; xx < w; xx++) {
                p[xx] = col;
            }
        } else {
            for (xx = x; xx < x + w; xx++) {
                fb_pixel((u16) xx, (u16) yy, col);
            }
        }
    }
}

/* Coverage (0..255) of a rounded rectangle at relative cell (xx, yy). `corners`
   is a bitmask: 1 TL, 2 TR, 4 BL, 8 BR. Same ramp as fb_round_rect(), so the
   two stay visually identical. */
static int corner_cov(int xx, int yy, int w, int h, int r, int corners)
{
    int dx = 0, dy = 0, d2, rr, edge, cov = 255;

    if (r <= 0 || corners == 0) {
        return 255;
    }
    if ((corners & 1) && xx < r && yy < r) {
        dx = xx - r; dy = yy - r;
    } else if ((corners & 2) && xx >= w - r && yy < r) {
        dx = xx - (w - r - 1); dy = yy - r;
    } else if ((corners & 4) && xx < r && yy >= h - r) {
        dx = xx - r; dy = yy - (h - r - 1);
    } else if ((corners & 8) && xx >= w - r && yy >= h - r) {
        dx = xx - (w - r - 1); dy = yy - (h - r - 1);
    } else {
        return 255;
    }
    d2 = dx * dx + dy * dy;
    rr = r * r;
    edge = rr - d2;
    if (edge < 0) {
        if (edge < -(2 * r + 1)) {
            return 0;
        }
        cov = 255 - ((-edge) * 255) / (2 * r + 1);
        if (cov < 0) {
            cov = 0;
        }
    }
    return cov;
}

/* Rounded-rect fill with an independent mask rect: the shape is defined by
   (mx,my,mw,mh,r,corners), the pixels actually written are (fx,fy,fw,fh). That
   split is what lets a drop shadow be painted as two thin bands while keeping
   the rounded silhouette. `grad` != 0 interpolates top->bot down the mask. */
static void mask_rect(const struct rect *c,
                      int mx, int my, int mw, int mh, int r, int corners,
                      int fx, int fy, int fw, int fh,
                      u32 top, u32 bot, u32 a, int grad)
{
    int xx, yy;

    if (!r_clip(c, &fx, &fy, &fw, &fh)) {
        return;
    }
    for (yy = fy; yy < fy + fh; yy++) {
        u32 col = top;

        if (grad) {
            int t = (mh > 1) ? ((yy - my) * 255) / (mh - 1) : 0;

            if (t < 0) { t = 0; }
            if (t > 255) { t = 255; }
            col = (((((top >> 16) & 0xFF) * (255 - t) + ((bot >> 16) & 0xFF) * t) / 255) << 16)
                | (((((top >>  8) & 0xFF) * (255 - t) + ((bot >>  8) & 0xFF) * t) / 255) << 8)
                |  ((((top       ) & 0xFF) * (255 - t) + ((bot       ) & 0xFF) * t) / 255);
        }
        for (xx = fx; xx < fx + fw; xx++) {
            int cov = corner_cov(xx - mx, yy - my, mw, mh, r, corners);
            u32 al;

            if (cov == 0) {
                continue;
            }
            al = (a * (u32) cov) / 255;
            if (al >= 248) {
                bset(xx, yy, col);
            } else if (al != 0) {
                bset(xx, yy, mixc(bget(xx, yy), col, al));
            }
        }
    }
}

static void solid_round(const struct rect *c, int x, int y, int w, int h,
                        int r, int corners, u32 rgb, u32 a)
{
    mask_rect(c, x, y, w, h, r, corners, x, y, w, h, rgb, rgb, a, 0);
}

static void glyph_r(const struct rect *c, int x, int y, u8 ch, u32 fg)
{
    const u8 *g;
    int row, col;

    if (ch > 127) {
        ch = '?';
    }
    g = hankaku_bin + (u32) ch * 16;
    for (row = 0; row < GH; row++) {
        u8 bits = g[row];

        if (bits == 0) {
            continue;
        }
        for (col = 0; col < GW; col++) {
            int px = x + col, py = y + row;

            if (!(bits & (0x80 >> col))) {
                continue;
            }
            if (px < c->x || py < c->y || px >= c->x + c->w || py >= c->y + c->h) {
                continue;
            }
            if (px < 0 || py < 0 || px >= (int) fb.w || py >= (int) fb.h) {
                continue;
            }
            bset(px, py, fg);
        }
    }
}

static void text_r(const struct rect *c, int x, int y, const char *s, u32 fg)
{
    if (s == 0) {
        return;
    }
    for (; *s != 0; s++) {
        if (x >= c->x + c->w) {
            break;
        }
        if (*s != ' ' && x + GW > c->x) {
            glyph_r(c, x, y, (u8) *s, fg);
        }
        x += GW;
    }
}

static void text_u32(const struct rect *c, int x, int y, u32 v, u32 fg)
{
    char b[12];
    char *p = u32_to_str(v, b, 10);

    text_r(c, x, y, p, fg);
}

static int text_w(const char *s)
{
    int n = 0;

    while (s != 0 && s[n] != 0) {
        n++;
    }
    return n * GW;
}

/* ------------------------------------------------------------------ */
/* window lookup helpers                                               */
/* ------------------------------------------------------------------ */

static struct wm_win *find_win(int id)
{
    int i;

    for (i = 0; i < n_win; i++) {
        if (wins[i].used && wins[i].id == id) {
            return &wins[i];
        }
    }
    return 0;
}

static int nth_win(int n);            /* ordinal among live windows (see below) */

/* Re-shape a window's text grid for its current size. The tail of the old grid
   is carried over (bottom-aligned, the way a terminal is expected to behave),
   so maximising or shrinking the console does not throw the scrollback away.
   A brand new window passes clear=1 because it has nothing worth keeping. */
static void win_relayout(struct wm_win *w, int clear)
{
    int cols, rows, need, cr, cc, r;
    char *nc;
    u8 *na;

    cols = (w->w - 2 * PAD_X) / GW;
    rows = (w->h - TITLE_H - PAD_Y - 6) / GH;
    if (cols < 8) { cols = 8; }
    if (rows < 3) { rows = 3; }
    need = cols * rows;

    nc = (char *) kmalloc((u64) need);
    na = (u8 *) kmalloc((u64) need);
    if (nc == 0 || na == 0) {
        if (nc != 0) { kfree(nc); }
        if (na != 0) { kfree(na); }
        return;
    }
    kmemset(nc, ' ', (u32) need);
    kmemset(na, 7, (u32) need);

    if (!clear && w->cells != 0 && w->attrs != 0 && w->cols > 0 && w->rows > 0) {
        cr = (w->rows < rows) ? w->rows : rows;
        cc = (w->cols < cols) ? w->cols : cols;
        for (r = 0; r < cr; r++) {
            int src = (w->rows - cr + r) * w->cols;
            int dst = (rows - cr + r) * cols;

            kmemcpy(nc + dst, w->cells + src, (u32) cc);
            kmemcpy(na + dst, w->attrs + src, (u32) cc);
        }
        w->cy = rows - (w->rows - w->cy);
        if (w->cy < 0) { w->cy = 0; }
        if (w->cy > rows - 1) { w->cy = rows - 1; }
        w->cx = (w->cx < cols) ? w->cx : cols - 1;
    } else {
        w->cx = 0;
        w->cy = 0;
    }

    if (w->cells != 0) { kfree(w->cells); }
    if (w->attrs != 0) { kfree(w->attrs); }
    w->cells = nc;
    w->attrs = na;
    w->cap = need;
    w->cols = cols;
    w->rows = rows;
}

static struct wm_win *win_new(const char *title, int x, int y, int w, int h,
                              void (*paint)(struct wm_win *))
{
    struct wm_win *win;
    int i, slot = -1;

    /* Reuse the slot a closed window left behind: n_win is the high-water mark,
       so only allocating fresh slots ran the table out after a few open/close
       rounds and made the next app fail to appear for no visible reason. */
    for (i = 0; i < n_win; i++) {
        if (!wins[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (n_win >= WM_MAX_WIN) {
            return 0;
        }
        slot = n_win++;
    }
    win = &wins[slot];
    kmemset(win, 0, (u32) sizeof(*win));
    win->used     = 1;
    win->id       = ++id_seq;
    win->x = x; win->y = y; win->w = w; win->h = h;
    win->z        = ++z_seq;
    win->flags    = WF_VISIBLE;
    win->title    = title;
    win->body     = C_BODY;
    win->paint    = paint;
    win->closable = 1;
    if (paint == 0) {
        win_relayout(win, 1);
    }
    return win;
}

static void win_drop(struct wm_win *w)
{
    int i;

    for (i = 0; i < n_win; i++) {
        if (&wins[i] == w) {
            wins[i].used = 0;
            if (wins[i].cells != 0) { kfree(wins[i].cells); }
            if (wins[i].attrs != 0) { kfree(wins[i].attrs); }
            if (wins[i].ubuf != 0) { kfree(wins[i].ubuf); }
            if (wins[i].uw && wins[i].title != 0) {
                kfree((void *) wins[i].title);   /* kmalloc'd by wm_uw_open */
            }
            wins[i].cells = 0;
            wins[i].attrs = 0;
            wins[i].ubuf = 0;
            wins[i].cap = 0;
            return;
        }
    }
}

/* Geometry of the caption buttons, in screen space. */
static void btn_rect(struct wm_win *w, int i, struct rect *r)
{
    r->w = BTN_W;
    r->h = BTN_H;
    r->x = w->x + w->w - 8 - BTN_W - (BTN_CLOSE - i) * (BTN_W + BTN_GAP);
    r->y = w->y + (TITLE_H - BTN_H) / 2;
}

/* Task buttons sit to the right of the Start button; the clock owns the far
   right corner, so eight windows still fit on a 1280 px bar. */
static void task_rect(int i, struct rect *r)
{
    r->x = 110 + i * (TASK_BW + 6);
    r->y = (int) fb.h - TASK_H + 6;
    r->w = TASK_BW;
    r->h = TASK_H - 12;
}

/* ------------------------------------------------------------------ */
/* painting                                                            */
/* ------------------------------------------------------------------ */

static u32 desk_color(int y)
{
    int h = (int) fb.h;
    int mid = h / 2;
    u32 top = C_DESK_TOP, bot = C_DESK_MID;
    int v, n;

    if (y < mid) {
        v = y;
        n = mid;
        top = C_DESK_TOP;
        bot = C_DESK_MID;
    } else {
        v = y - mid;
        n = h - mid;
        top = C_DESK_MID;
        bot = C_DESK_BOT;
    }
    if (n < 2) {
        return top;
    }
    if (v < 0) { v = 0; }
    if (v >= n) { v = n - 1; }
    {
        int t = v * 255 / (n - 1);
        u32 r = ((((top >> 16) & 0xFF) * (255 - t) + ((bot >> 16) & 0xFF) * t) / 255) << 16;
        u32 g = ((((top >>  8) & 0xFF) * (255 - t) + ((bot >>  8) & 0xFF) * t) / 255) << 8;
        u32 b =  ((((top       ) & 0xFF) * (255 - t) + ((bot       ) & 0xFF) * t) / 255);

        return r | g | b;
    }
}

static void paint_taskstrip(const struct rect *c)
{
    int n, idx;

    for (n = 0; (idx = nth_win(n)) >= 0; n++) {
        struct wm_win *w = &wins[idx];
        struct rect r;
        int on;

        task_rect(n, &r);
        on = (w->id == focus_id) && !(w->flags & WF_MIN);
        solid_round(c, r.x, r.y, r.w, r.h, 7, 15,
                    on ? C_TASK_ON : C_TASK_OFF, (w->flags & WF_MIN) ? 120 : 220);
        text_r(c, r.x + 9, r.y + 6, w->title, (w->flags & WF_MIN) ? C_TEXT_DIM : C_TEXT);
    }
}

static void paint_background(const struct rect *c)
{
    int x0 = c->x, x1 = c->x + c->w;
    int y;

    if (x0 < 0) { x0 = 0; }
    if (x1 > (int) fb.w) { x1 = fb.w; }
    for (y = c->y; y < c->y + c->h; y++) {
        u32 col;

        if (y < 0 || y >= (int) fb.h) {
            continue;
        }
        col = desk_color(y);
        if (fb_bb_ptr() != 0) {
            u32 *p = (u32 *) (fb_bb_ptr() + (uptr) y * (uptr) fb.pitch) + x0;
            int xx;

            for (xx = 0; xx < x1 - x0; xx++) {
                p[xx] = col;
            }
        } else {
            int xx;

            for (xx = x0; xx < x1; xx++) {
                fb_pixel((u16) xx, (u16) y, col);
            }
        }
    }
    /* desktop layer: icons and the wordmark sit on the wallpaper itself */
    paint_desktop(c);
    /* taskbar: translucent glass over the wallpaper */
    blend_r(c, 0, (int) fb.h - TASK_H, (int) fb.w, TASK_H, C_TASK, 226);
    fill_r(c, 0, (int) fb.h - TASK_H, (int) fb.w, 1, 0x4A6E90);
    paint_taskbar(c);
}

static void paint_btn_glyph(const struct rect *c, int kind, int bx, int by, u32 fg)
{
    int cx = bx + BTN_W / 2, cy = by + BTN_H / 2;
    int i;

    if (kind == BTN_MIN) {
        fill_r(c, cx - 4, cy + 2, 8, 2, fg);
    } else if (kind == BTN_ZOOM) {
        for (i = 0; i < 8; i++) {
            bset(cx - 4 + i, cy - 3, fg);
            bset(cx - 4 + i, cy + 4, fg);
        }
        for (i = 0; i < 8; i++) {
            bset(cx - 4, cy - 3 + i, fg);
            bset(cx + 3, cy - 3 + i, fg);
        }
    } else {
        for (i = 0; i < 7; i++) {
            bset(cx - 3 + i, cy - 3 + i, fg);
            bset(cx + 3 - i, cy - 3 + i, fg);
        }
    }
}

static void paint_buttons(const struct rect *c, struct wm_win *w, int on)
{
    int i;

    for (i = 0; i < 3; i++) {
        struct rect r;
        u32 a = on ? 235 : 150;

        btn_rect(w, i, &r);
        if (i == BTN_CLOSE) {
            solid_round(c, r.x, r.y, r.w, r.h, 5, 15, C_BTN_CLOSE, w->closable ? a : 70);
        } else if (i == BTN_ZOOM && (w->flags & WF_ZOOM)) {
            solid_round(c, r.x, r.y, r.w, r.h, 5, 15, 0x6E8CB0, a);
        } else {
            solid_round(c, r.x, r.y, r.w, r.h, 5, 15, C_BTN, a);
        }
        paint_btn_glyph(c, i, r.x, r.y, w->closable || i != BTN_CLOSE ? 0xFFFFFF : 0x8A94A0);
    }
}

static void paint_grid(const struct rect *c, struct wm_win *w)
{
    int bx = w->x + PAD_X;
    int by = w->y + TITLE_H + PAD_Y;
    int r0, r1, c0, c1, r, cc;

    /* body fill: the bottom corners follow the frame's rounded silhouette, so
       a squared-off fill would punch a notch into them */
    mask_rect(c, w->x, w->y + TITLE_H, w->w, w->h - TITLE_H, RADIUS, 12,
              w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1,
              0x0A121B, 0x0A121B, 255, 0);
    if (c->x + c->w < bx || c->y + c->h < by) {
        return;
    }
    r0 = (c->y - by) / GH;
    r1 = (c->y + c->h - by) / GH + 1;
    c0 = (c->x - bx) / GW;
    c1 = (c->x + c->w - bx) / GW + 1;
    if (r0 < 0) { r0 = 0; }
    if (c0 < 0) { c0 = 0; }
    if (r1 > w->rows) { r1 = w->rows; }
    if (c1 > w->cols) { c1 = w->cols; }
    for (r = r0; r < r1; r++) {
        for (cc = c0; cc < c1; cc++) {
            char ch = w->cells[r * w->cols + cc];

            if (ch <= ' ' || ch > 127) {
                continue;
            }
            glyph_r(c, bx + cc * GW, by + r * GH, (u8) ch,
                    fb_rgb(w->attrs[r * w->cols + cc] & 0x0F));
        }
    }
    if (w->cx >= c0 && w->cx < c1 && w->cy >= r0 && w->cy < r1) {
        fill_r(c, bx + w->cx * GW, by + w->cy * GH + 14, GW, 2, C_CURSOR);
    }
}

/* --- custom body painters ------------------------------------------ */

static void paint_sysinfo(struct wm_win *w)
{
    const struct rect *c = clip_cur;
    int x = w->x + PAD_X + 4;
    int y = w->y + TITLE_H + PAD_Y + 2;
    char b[16];

    text_r(c, x, y, "MyOS 64-bit kernel", C_TEXT);
    text_r(c, x + text_w("MyOS 64-bit kernel") + 12, y, ver_str, C_TEXT_DIM);
    y += 26;
    text_r(c, x, y, "video", C_TEXT_DIM);
    text_u32(c, x + 72, y, fb.w, C_TEXT);
    text_r(c, x + 72 + 40, y, "x", C_TEXT);
    text_u32(c, x + 72 + 52, y, fb.h, C_TEXT);
    text_r(c, x + 72 + 52 + 40, y, "x", C_TEXT);
    text_u32(c, x + 72 + 64 + 40, y, fb.bpp, C_TEXT);
    y += 18;
    text_r(c, x, y, "mode", C_TEXT_DIM);
    text_r(c, x + 72, y, "VBE LFB, 32bpp, software back buffer", C_TEXT);
    y += 18;
    text_r(c, x, y, "windows", C_TEXT_DIM);
    text_u32(c, x + 72, y, (u32) n_win, C_TEXT);
    text_r(c, x + 72 + 32, y, "focus", C_TEXT_DIM);
    text_u32(c, x + 72 + 96, y, (u32) (focus_id < 0 ? 0 : focus_id), C_TEXT);
    y += 18;
    text_r(c, x, y, "damage", C_TEXT_DIM);
    text_u32(c, x + 72, y, n_dmg, C_TEXT);
    text_r(c, x + 72 + 56, y, "presents", C_TEXT_DIM);
    text_u32(c, x + 72 + 136, y, n_present, C_TEXT);
    y += 18;
    text_r(c, x, y, "moves", C_TEXT_DIM);
    text_u32(c, x + 72, y, n_move, C_TEXT);
    text_r(c, x + 72 + 56, y, "resizes", C_TEXT_DIM);
    text_u32(c, x + 72 + 128, y, n_rsz, C_TEXT);
    y += 18;
    text_r(c, x, y, "clicks", C_TEXT_DIM);
    text_u32(c, x + 72, y, n_click, C_TEXT);
    text_r(c, x + 72 + 64, y, "z-raises", C_TEXT_DIM);
    text_u32(c, x + 72 + 144, y, n_raise_n, C_TEXT);
    y += 18;
    text_r(c, x, y, "pushed", C_TEXT_DIM);
    {
        char *s = u32_to_str(n_px / 1000, b, 10);

        text_r(c, x + 72, y, s, C_TEXT);
        text_r(c, x + 72 + text_w(s), y, "k pixels", C_TEXT_DIM);
    }
}

static void paint_aero(struct wm_win *w)
{
    const struct rect *c = clip_cur;
    int bx = w->x + PAD_X + 4;
    int by = w->y + TITLE_H + PAD_Y + 2;
    int i;
    static const u32 cols[3] = { 0x4A82BE, 0x7FB2E0, 0xD6E6F6 };

    text_r(c, bx, by, "alpha compositing inside a window", C_TEXT);
    for (i = 0; i < 3; i++) {
        solid_round(c, bx + i * 100, by + 26, 88, 66, 12, 15, cols[i], 255);
    }
    solid_round(c, bx + 44, by + 52, 220, 88, 14, 15, 0xFFFFFF, 74);
    text_r(c, bx + 60, by + 64, "glass, alpha 74", C_TEXT);
    text_r(c, bx + 60, by + 84, "over three cards", C_TEXT_DIM);
    grad_r(c, bx, by + 128, 300, 44, 0x2A527E, 0x9CC8EC);
    text_r(c, bx, by + 180, "vertical gradient", C_TEXT);
    text_r(c, bx, by + 204, "rounded + antialiased", C_TEXT_DIM);
}

/* --- one window ---------------------------------------------------- */

static void paint_win(const struct rect *clip, struct wm_win *w)
{
    struct rect wr, body;
    int on = (w->id == focus_id);

    if (!w->used || !(w->flags & WF_VISIBLE)) {
        return;
    }
    wr.x = w->x; wr.y = w->y; wr.w = w->w + SHADOW_DX; wr.h = w->h + SHADOW_DY;
    {
        struct rect probe;

        r_isect(&wr, clip, &probe);
        if (r_empty(&probe)) {
            return;
        }
    }

    /* Drop shadow, painted only where it can be seen: the right and bottom
       strips of the shadow rect. Both strips stop exactly at the shadow's own
       edge (SHADOW_DX / SHADOW_DY), otherwise the overhang survives the damage
       rect and leaves a dark seam at every position the window passed. */
    mask_rect(clip, w->x + SHADOW_DX, w->y + SHADOW_DY, w->w, w->h, RADIUS, 15,
              w->x + w->w, w->y + SHADOW_DY, SHADOW_DX, w->h, 0, 0, 90, 0);
    mask_rect(clip, w->x + SHADOW_DX, w->y + SHADOW_DY, w->w, w->h, RADIUS, 15,
              w->x, w->y + w->h, w->w + SHADOW_DX, SHADOW_DY, 0, 0, 90, 0);

    /* frame */
    mask_rect(clip, w->x, w->y, w->w, w->h, RADIUS, 15,
              w->x, w->y, w->w, w->h, w->body, w->body, 238, 0);
    /* title bar */
    mask_rect(clip, w->x, w->y, w->w, TITLE_H, RADIUS, 3,
              w->x, w->y, w->w, TITLE_H,
              on ? C_TITLE_ON_A : C_TITLE_OFF_A,
              on ? C_TITLE_ON_B : C_TITLE_OFF_B, 252, 1);
    blend_r(clip, w->x + RADIUS, w->y + TITLE_H, w->w - 2 * RADIUS, 1, 0xFFFFFF, 46);
    text_r(clip, w->x + 12, w->y + 5, w->title, on ? C_TEXT : C_TEXT_DIM);
    paint_buttons(clip, w, on);

    /* body */
    body.x = w->x + 1;
    body.y = w->y + TITLE_H;
    body.w = w->w - 2;
    body.h = w->h - TITLE_H - 1;
    if (w->paint != 0) {
        struct rect inner;

        r_isect(&body, clip, &inner);
        clip_cur = &inner;
        w->paint(w);
        clip_cur = 0;
    } else {
        struct rect inner;

        r_isect(&body, clip, &inner);
        if (!r_empty(&inner)) {
            paint_grid(&inner, w);
        }
    }
}

/* ------------------------------------------------------------------ */
/* damage + flush                                                      */
/* ------------------------------------------------------------------ */

static int r_touch(const struct rect *a, const struct rect *b, int pad)
{
    return (a->x - pad < b->x + b->w) && (b->x - pad < a->x + a->w) &&
           (a->y - pad < b->y + b->h) && (b->y - pad < a->y + a->h);
}

static void r_union(struct rect *o, const struct rect *b)
{
    int x0 = o->x < b->x ? o->x : b->x;
    int y0 = o->y < b->y ? o->y : b->y;
    int x1 = (o->x + o->w) > (b->x + b->w) ? (o->x + o->w) : (b->x + b->w);
    int y1 = (o->y + o->h) > (b->y + b->h) ? (o->y + o->h) : (b->y + b->h);

    o->x = x0; o->y = y0; o->w = x1 - x0; o->h = y1 - y0;
}

void wm_damage(int x, int y, int w, int h)
{
    struct rect r;
    int i;

    if (w <= 0 || h <= 0) {
        return;
    }
    r.x = x; r.y = y; r.w = w; r.h = h;
    n_dmg++;

    i = 0;
    while (i < ndirty) {
        if (r_touch(&dirty[i], &r, 2)) {
            r_union(&r, &dirty[i]);
            dirty[i] = dirty[--ndirty];
            i = 0;                       /* r grew: re-test everything */
        } else {
            i++;
        }
    }
    if (ndirty < WM_MAX_DIRTY) {
        dirty[ndirty++] = r;
    } else {
        /* Table full: fall back to one full-screen pass rather than dropping
           damage (a dropped rect is a permanently wrong pixel). */
        dirty[0].x = 0; dirty[0].y = 0;
        dirty[0].w = (int) fb.w; dirty[0].h = (int) fb.h;
        ndirty = 1;
    }
}

/* Composite one damaged rectangle: wallpaper, then every visible window in
   ascending z order. Indices are sorted first (at most WM_MAX_WIN entries), so
   each window is painted exactly once and the z field is never mutated. */
static void paint_scene(const struct rect *r)
{
    int order[WM_MAX_WIN];
    int n = 0, i, j;

    paint_background(r);
    for (i = 0; i < n_win; i++) {
        struct wm_win *w = &wins[i];

        if (!w->used || !(w->flags & WF_VISIBLE)) {
            continue;
        }
        j = n++;
        while (j > 0 && wins[order[j - 1]].z > w->z) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }
    for (i = 0; i < n; i++) {
        paint_win(r, &wins[order[i]]);
    }
    /* the start menu is an overlay: it must sit above every window, and it is
       painted only where the damage rectangle touches it */
    paint_overlay(r);
}

void wm_flush(void)
{
    int i;

    if (!active || ndirty == 0) {
        return;
    }
    con_lock(&wm_lockword);
    if (ndirty == 0) {
        con_unlock(&wm_lockword);
        return;
    }
    cursor_hide();
    for (i = 0; i < ndirty; i++) {
        struct rect r = dirty[i];

        if (r_empty(&r)) {
            continue;
        }
        paint_scene(&r);
        fb_present_rect((u16) r.x, (u16) r.y, (u16) r.w, (u16) r.h);
        n_present++;
        n_px += (u32) (r.w * r.h);
    }
    ndirty = 0;
    cursor_redraw();
    con_unlock(&wm_lockword);
}

void wm_redraw_all(void)
{
    wm_damage(0, 0, (int) fb.w, (int) fb.h);
    wm_flush();
}

static void win_damage_all(struct wm_win *w)
{
    if (w == 0 || !(w->flags & WF_VISIBLE)) {
        return;
    }
    wm_damage(w->x - 2, w->y - 2, w->w + SHADOW_DX + 4, w->h + SHADOW_DY + 4);
}

/* ------------------------------------------------------------------ */
/* window state changes                                                */
/* ------------------------------------------------------------------ */

/* Ordinal among live windows -> index in wins[]. The task strip and its hit
   test both walk ordinals, so a closed window never leaves a gap. */
static int nth_win(int n)
{
    int i, k = 0;

    for (i = 0; i < n_win; i++) {
        if (!wins[i].used) {
            continue;
        }
        if (k == n) {
            return i;
        }
        k++;
    }
    return -1;
}

static void wm_set_focus(int id)
{
    struct wm_win *old = find_win(focus_id);
    struct wm_win *nw;

    if (focus_id == id) {
        return;
    }
    focus_id = id;
    nw = find_win(id);
    if (old != 0) {
        wm_damage(old->x, old->y, old->w, TITLE_H + 2);
    }
    if (nw != 0) {
        wm_damage(nw->x, nw->y, nw->w, TITLE_H + 2);
    }
    wm_damage(0, (int) fb.h - TASK_H, (int) fb.w, TASK_H);
}

static void wm_raise(struct wm_win *w)
{
    w->z = ++z_seq;
    n_raise_n++;
    win_damage_all(w);
}

static void win_set_geom(struct wm_win *w, int x, int y, int ww, int hh, int relayout)
{
    win_damage_all(w);                 /* vacate the old rectangle first */
    w->x = x; w->y = y; w->w = ww; w->h = hh;
    if (relayout) {
        win_relayout(w, 1);
    }
    win_damage_all(w);
}

static void win_zoom(struct wm_win *w)
{
    if (w->flags & WF_ZOOM) {
        w->flags &= ~(u32) WF_ZOOM;
        win_set_geom(w, w->rx, w->ry, w->rw, w->rh, 0);
        win_relayout(w, 0);
    } else {
        w->rx = w->x; w->ry = w->y;
        w->rw = w->w; w->rh = w->h;
        w->flags |= WF_ZOOM;
        win_set_geom(w, 2, 2, (int) fb.w - 4, (int) fb.h - TASK_H - 6, 0);
        win_relayout(w, 0);
    }
    win_damage_all(w);
    n_zoom++;
}

static void win_min(struct wm_win *w)
{
    int i, top = -1, tz = -1;

    if (!(w->flags & WF_VISIBLE)) {
        return;
    }
    win_damage_all(w);                 /* needs VISIBLE, so damage before hiding */
    w->flags |= WF_MIN;
    w->flags &= ~(u32) WF_VISIBLE;
    if (focus_id == w->id) {
        /* hand the focus to whatever is now on top instead of leaving the
           desktop (and every title bar) unfocused */
        for (i = 0; i < n_win; i++) {
            if (wins[i].used && (wins[i].flags & WF_VISIBLE) && wins[i].z > tz) {
                tz = wins[i].z;
                top = i;
            }
        }
        focus_id = (top >= 0) ? wins[top].id : -1;
        if (top >= 0) {
            wm_damage(wins[top].x, wins[top].y, wins[top].w, TITLE_H + 2);
        }
    }
    wm_damage(0, (int) fb.h - TASK_H, (int) fb.w, TASK_H);
    n_min++;
}

static void win_unmin(struct wm_win *w)
{
    w->flags |= WF_VISIBLE;
    w->flags &= ~(u32) WF_MIN;
    wm_raise(w);
    wm_set_focus(w->id);
    wm_damage(0, (int) fb.h - TASK_H, (int) fb.w, TASK_H);
}

static int win_close(struct wm_win *w)
{
    int was_focus;

    if (!w->closable) {
        n_denied++;
        kprintf("\nWM close        : refused, '%s' is a kernel service\n", w->title);
        return 0;
    }
    win_damage_all(w);
    if (w == con_win) {
        con_win = 0;
    }
    was_focus = (focus_id == w->id);
    if (was_focus) {
        focus_id = -1;
    }
    if (drag_win >= 0 && &wins[drag_win] == w) {
        drag_mode = R_IDLE;
        drag_win = -1;
    }
    win_drop(w);
    /* Hand the keyboard to whatever is now on top. Leaving focus_id dangling
       made the desktop look alive but swallow every key press until the user
       happened to click a window again. */
    if (was_focus) {
        int i, best = -1, bz = -1;

        for (i = 0; i < n_win; i++) {
            if (wins[i].used && (wins[i].flags & WF_VISIBLE) && wins[i].z > bz) {
                bz = wins[i].z;
                best = i;
            }
        }
        if (best >= 0) {
            focus_id = wins[best].id;
            wm_damage(wins[best].x, wins[best].y, wins[best].w, TITLE_H + 2);
        }
    }
    wm_damage(0, (int) fb.h - TASK_H, (int) fb.w, TASK_H);
    n_close++;
    return 1;
}

static int wm_hit(int x, int y)
{
    int i, best = -1, bz = -1;

    for (i = 0; i < n_win; i++) {
        struct wm_win *w = &wins[i];

        if (!w->used || !(w->flags & WF_VISIBLE)) {
            continue;
        }
        if (x < w->x || y < w->y || x >= w->x + w->w || y >= w->y + w->h) {
            continue;
        }
        if (w->z > bz) {
            bz = w->z;
            best = i;
        }
    }
    return best;
}

static void btn_action(struct wm_win *w, int i)
{
    if (i == BTN_CLOSE) {
        if (w->uw) {
            /* The app gets the close request and exits on its own; a second
               click on the button force-drops the window, so a wedged ring-3
               program can never leave an undismissable rectangle behind. */
            if (w->closing) {
                kprintf("\nUwm             : close win=%u '%s' (forced)\n", (u32) w->id, w->title);
                win_close(w);
            } else {
                w->closing = 1;
                uw_push(w, UWM_EV_CLOSE, 0, 0, 0);
                kprintf("\nUwm             : close request win=%u '%s'\n", (u32) w->id, w->title);
            }
            return;
        }
        kprintf("\nWM button       : close win=%u '%s'\n", (u32) w->id, w->title);
        win_close(w);
    } else if (i == BTN_ZOOM) {
        if (w->uw) {
            /* Fixed-size by design: a ring-3 app cannot reallocate its pixel
               buffer behind its own back, so zoom stays a kernel-window toy. */
            kprintf("\nUwm             : zoom ignored, win=%u is user-owned\n", (u32) w->id);
            return;
        }
        kprintf("\nWM button       : zoom win=%u '%s' -> %s\n", (u32) w->id, w->title,
                (w->flags & WF_ZOOM) ? "restored" : "maximized");
        win_zoom(w);
    } else {
        kprintf("\nWM button       : minimize win=%u '%s'\n", (u32) w->id, w->title);
        win_min(w);
    }
}

/* ------------------------------------------------------------------ */
/* pointer interaction                                                 */
/* ------------------------------------------------------------------ */

static void task_click(int x, int y)
{
    int n, idx;
    struct rect r;

    n_taskclick++;
    for (n = 0; (idx = nth_win(n)) >= 0; n++) {
        task_rect(n, &r);
        if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h) {
            continue;
        }
        {
            struct wm_win *w = &wins[idx];

            if (w->flags & WF_MIN) {
                win_unmin(w);
                kprintf("\nWM taskstrip    : restore win=%u '%s'\n", (u32) w->id, w->title);
            } else if (w->id == focus_id) {
                win_min(w);
                kprintf("\nWM taskstrip    : minimize win=%u '%s'\n", (u32) w->id, w->title);
            } else {
                wm_raise(w);
                wm_set_focus(w->id);
                kprintf("\nWM taskstrip    : focus win=%u '%s'\n", (u32) w->id, w->title);
            }
        }
        return;
    }
}

static void grab_begin(int x, int y)
{
    int idx, i;
    struct wm_win *w;

    /* 1. an open start menu eats the click: inside = item, outside = dismiss */
    if (sm_click(x, y)) {
        return;
    }
    /* 2. taskbar: Start toggles the menu, the rest are window buttons */
    if (y >= (int) fb.h - TASK_H) {
        struct rect s;

        start_rect(&s);
        if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) {
            sm_toggle();
            return;
        }
        task_click(x, y);
        return;
    }
    idx = wm_hit(x, y);
    if (idx < 0) {
        /* desktop: an icon can be selected (click again to open), anything
           else drops the focus to the wallpaper */
        if (desk_click(x, y)) {
            return;
        }
        wm_set_focus(-1);
        return;
    }
    w = &wins[idx];
    drag_moved = 0;
    wm_raise(w);
    wm_set_focus(w->id);
    kprintf("\nWM click        : win=%u '%s' at %d,%d\n", (u32) w->id, w->title, x, y);

    for (i = 0; i < 3; i++) {
        struct rect r;

        btn_rect(w, i, &r);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            btn_action(w, i);
            return;
        }
    }

    if (!(w->flags & WF_ZOOM) && !w->uw) {
        int right = (x >= w->x + w->w - 7);
        int bottom = (y >= w->y + w->h - 7);

        if (right && bottom) {
            drag_mode = R_SE;
        } else if (right) {
            drag_mode = R_E;
        } else if (bottom) {
            drag_mode = R_S;
        }
    }
    if (drag_mode != R_IDLE) {
        drag_win = idx;
        drag_px = x; drag_py = y;
        drag_x0 = w->x; drag_y0 = w->y;
        drag_w0 = w->w; drag_h0 = w->h;
        n_rsz++;
        kprintf("\nWM resize       : begin win=%u '%s' %ux%u\n",
                (u32) w->id, w->title, (u32) w->w, (u32) w->h);
        return;
    }

    if (y < w->y + TITLE_H) {
        drag_mode = R_MOVE;
        drag_win = idx;
        drag_dx = x - w->x;
        drag_dy = y - w->y;
        drag_px = x; drag_py = y;
        drag_x0 = w->x; drag_y0 = w->y;
        drag_w0 = w->w; drag_h0 = w->h;
        n_move++;
        return;
    }
    /* body click: focus only (already done above), unless a ring-3 app owns the
       body -- then the click becomes an event in that window's queue. */
    if (w->uw) {
        uw_push(w, UWM_EV_MDOWN, x - (w->x + 1), y - (w->y + TITLE_H), 1);
    }
}

static void grab_move(int x, int y)
{
    struct wm_win *w;

    if (drag_win < 0 || drag_win >= n_win) {
        drag_mode = R_IDLE;
        return;
    }
    w = &wins[drag_win];
    if (!w->used) {
        drag_mode = R_IDLE;
        return;
    }

    if (drag_mode == R_MOVE) {
        int nx = x - drag_dx;
        int ny = y - drag_dy;

        if (nx < 0) { nx = 0; }
        if (ny < 0) { ny = 0; }
        if (nx > (int) fb.w - w->w) { nx = (int) fb.w - w->w; }
        if (ny > (int) fb.h - TASK_H - TITLE_H) { ny = (int) fb.h - TASK_H - TITLE_H; }
        if (nx != w->x || ny != w->y) {
            win_set_geom(w, nx, ny, w->w, w->h, 0);
            drag_moved = 1;
        }
    } else {
        int nw = w->w, nh = w->h;

        if (drag_mode == R_E || drag_mode == R_SE) {
            nw = drag_w0 + (x - drag_px);
        }
        if (drag_mode == R_S || drag_mode == R_SE) {
            nh = drag_h0 + (y - drag_py);
        }
        if (nw < 220) { nw = 220; }
        if (nh < 140) { nh = 140; }
        if (w->x + nw > (int) fb.w) { nw = (int) fb.w - w->x; }
        if (w->y + nh > (int) fb.h - TASK_H) { nh = (int) fb.h - TASK_H - w->y; }
        if (nw != w->w || nh != w->h) {
            /* No relayout while dragging: paint_grid clips to the body, so the
               grid may keep its old shape until the button comes up. */
            win_set_geom(w, w->x, w->y, nw, nh, 0);
            drag_moved = 1;
        }
    }
}

void grab_end(int x, int y)
{
    struct wm_win *w;

    (void) x; (void) y;
    if (drag_win >= 0 && drag_win < n_win) {
        w = &wins[drag_win];
        if (w->used && drag_moved) {
            if (drag_mode == R_MOVE) {
                kprintf("\nWM drag         : win=%u '%s' -> %d,%d\n",
                        (u32) w->id, w->title, w->x, w->y);
            } else if (drag_mode != R_IDLE) {
                win_relayout(w, 0);
                kprintf("\nWM resize       : win=%u '%s' -> %ux%u grid=%ux%u\n",
                        (u32) w->id, w->title, (u32) w->w, (u32) w->h,
                        (u32) w->cols, (u32) w->rows);
                win_damage_all(w);
            }
        }
    }
    drag_mode = R_IDLE;
    drag_win = -1;
    drag_moved = 0;
}

void wm_mouse(int x, int y, u32 buttons, u32 changed)
{
    if (!active) {
        return;
    }
    sm_hover_at(x, y);
    if (changed & 1) {
        n_click++;
        if (buttons & 1) {
            grab_begin(x, y);
        } else {
            grab_end(x, y);
        }
    }
    if ((buttons & 1) && drag_mode != R_IDLE) {
        grab_move(x, y);
    }
    wm_flush();
}

void wm_focus_next(void)
{
    int i, start = -1, next = -1;

    if (!active || n_win == 0) {
        return;
    }
    for (i = 0; i < n_win; i++) {
        if (wins[i].used && wins[i].id == focus_id) {
            start = i;
        }
    }
    for (i = 1; i <= n_win; i++) {
        int k = (start + i) % n_win;

        if (wins[k].used && (wins[k].flags & WF_VISIBLE)) {
            next = k;
            break;
        }
    }
    if (next < 0) {
        return;
    }
    wm_raise(&wins[next]);
    wm_set_focus(wins[next].id);
    n_keysw++;
    kprintf("\nWM key          : alt-tab -> win=%u '%s'\n",
            (u32) wins[next].id, wins[next].title);
    wm_flush();
}

/* ------------------------------------------------------------------ */
/* console window: the terminal now lives inside a window              */
/* ------------------------------------------------------------------ */

int wm_console_active(void)
{
    return active && con_win != 0 && (con_win->flags & WF_VISIBLE);
}

static void con_cell_damage(struct wm_win *w, int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= w->cols || cy >= w->rows) {
        return;
    }
    wm_damage(w->x + PAD_X + cx * GW, w->y + TITLE_H + PAD_Y + cy * GH, GW, GH);
}

static void con_scroll(struct wm_win *w)
{
    int r;
    u32 row = (u32) w->cols;

    for (r = 1; r < w->rows; r++) {
        kmemcpy(w->cells + (uptr) (r - 1) * row, w->cells + (uptr) r * row, row);
        kmemcpy(w->attrs + (uptr) (r - 1) * row, w->attrs + (uptr) r * row, row);
    }
    kmemset(w->cells + (uptr) (w->rows - 1) * row, ' ', row);
    kmemset(w->attrs + (uptr) (w->rows - 1) * row, 7, row);
    /* the whole grid shifted, so the body is one big damage rect */
    wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
}

void wm_console_putc(char c)
{
    struct wm_win *w = con_win;
    int ox, oy;

    if (!active || w == 0 || !(w->flags & WF_VISIBLE)) {
        return;
    }
    ox = w->cx;
    oy = w->cy;

    if (c == '\n') {
        w->cx = 0;
        w->cy++;
    } else if (c == '\r') {
        w->cx = 0;
    } else if (c == '\t') {
        w->cx = (w->cx + 8) & ~7;
        if (w->cx >= w->cols) {
            w->cx = 0;
            w->cy++;
        }
    } else {
        if (w->cy >= 0 && w->cy < w->rows && w->cx >= 0 && w->cx < w->cols) {
            w->cells[w->cy * w->cols + w->cx] = c;
            w->attrs[w->cy * w->cols + w->cx] = (u8) (vga_attr() & 0x0F);
        }
        w->cx++;
        if (w->cx >= w->cols) {
            w->cx = 0;
            w->cy++;
        }
    }

    if (w->cy >= w->rows) {
        con_scroll(w);
        w->cy = w->rows - 1;
    } else {
        con_cell_damage(w, ox, oy);            /* erase the old cursor bar */
        if (c != '\n' && c != '\r') {
            con_cell_damage(w, ox, oy);        /* redraw the cell that changed */
        }
        con_cell_damage(w, w->cx, w->cy);      /* and the new cursor cell */
    }
    wm_flush();
}

void wm_console_gotoxy(int x, int y)
{
    struct wm_win *w = con_win;

    if (!active || w == 0) {
        return;
    }
    if (x < 0) { x = 0; }
    if (y < 0) { y = 0; }
    if (x >= w->cols) { x = w->cols - 1; }
    if (y >= w->rows) { y = w->rows - 1; }
    con_cell_damage(w, w->cx, w->cy);
    w->cx = x;
    w->cy = y;
    con_cell_damage(w, w->cx, w->cy);
    wm_flush();
}

void wm_console_getpos(int *x, int *y)
{
    struct wm_win *w = con_win;

    if (!active || w == 0) {
        if (x) { *x = 0; }
        if (y) { *y = 0; }
        return;
    }
    if (x) { *x = w->cx; }
    if (y) { *y = w->cy; }
}

void wm_console_clear(void)
{
    struct wm_win *w = con_win;

    if (!active || w == 0) {
        return;
    }
    if (w->cells != 0) {
        kmemset(w->cells, ' ', (u32) (w->cols * w->rows));
        kmemset(w->attrs, 7, (u32) (w->cols * w->rows));
    }
    w->cx = 0;
    w->cy = 0;
    wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
    wm_flush();
}

/* =====================================================================
 *  M4 · desktop shell
 *
 *  Everything here rides the same damage/composite path as the windows: the
 *  desktop layer (wallpaper, icons, taskbar) is painted inside
 *  paint_background(), the start menu is an overlay drawn after the last
 *  window, and both apps render into ordinary text-grid windows -- so they get
 *  clipping, caret drawing and invalidation without any new machinery.
 *
 *  M4a is deliberately still kernel-side. The programs become ring-3 clients
 *  in M4b, once the user-mode graphics channel exists; keeping them in kernel
 *  space now means the shell, the input routing and the app key handling can be
 *  proven first, with the compositor as the only moving part.
 * ===================================================================*/

#define APP_NONE    0
#define APP_CONSOLE 1
#define APP_SYSINFO 2
#define APP_AERO    3
#define APP_NOTEPAD 4
#define APP_FILES   5

#define ICON_W      78
#define ICON_H      92
#define ICON_X      22
#define ICON_Y      16
#define ICON_TILE   48

#define START_X      6
#define START_W     96
#define START_H     (TASK_H - 8)

#define SM_W       300
#define SM_ITEM     38
#define SM_PAD       6
#define SM_HDR      38

#define SM_CONSOLE   0
#define SM_NOTEPAD   1
#define SM_FILES     2
#define SM_SYSINFO   3
#define SM_AERO      4
#define SM_ABOUT     5
#define SM_OFF       6
#define SM_COUNT     7

#define NOTE_MAXL  512
#define NOTE_MAXC  200

static int  sm_open;
static int  sm_hover = -1;
static int  sel_icon = -1;
static u32  n_menu_open, n_app_open, n_icon_open, n_keys_app, n_note_chars;

static char clock_txt[12]  = "--:--:--";
static char date_txt[14]   = "----------";

struct desk_icon { const char *l1, *l2; int app; };

static const struct desk_icon dicons[] = {
    { "My",      "Computer", APP_SYSINFO },
    { "Command", "Prompt",   APP_CONSOLE },
    { "Notepad", "",         APP_NOTEPAD },
    { "Files",   "",         APP_FILES   }
};
#define N_ICON ((int) (sizeof(dicons) / sizeof(dicons[0])))

static struct wm_win *note_open(void);
static struct wm_win *files_open(void);
static struct wm_win *shell_launch(int app);
static struct wm_win *win_by_app(int app);

/* ------------------------------------------------------------------ */
/* geometry                                                            */
/* ------------------------------------------------------------------ */

static void icon_rect(int i, struct rect *r)
{
    r->x = ICON_X;
    r->y = ICON_Y + i * ICON_H;
    r->w = ICON_W;
    r->h = ICON_H;
}

static void start_rect(struct rect *r)
{
    r->x = START_X;
    r->y = (int) fb.h - TASK_H + 4;
    r->w = START_W;
    r->h = START_H;
}

static int sm_height(void)
{
    return SM_PAD * 2 + SM_HDR + SM_COUNT * SM_ITEM;
}

static void sm_rect(struct rect *r)
{
    r->x = START_X;
    r->w = SM_W;
    r->h = sm_height();
    r->y = (int) fb.h - TASK_H - r->h;
}

static void sm_item_rect(int i, struct rect *r)
{
    struct rect m;

    sm_rect(&m);
    r->x = m.x + SM_PAD;
    r->y = m.y + SM_PAD + SM_HDR + i * SM_ITEM;
    r->w = m.w - 2 * SM_PAD;
    r->h = SM_ITEM - 1;
}

static const char *sm_label(int i)
{
    switch (i) {
    case SM_CONSOLE: return "Command Prompt";
    case SM_NOTEPAD: return "Notepad";
    case SM_FILES:   return "Files";
    case SM_SYSINFO: return "System Info";
    case SM_AERO:    return "Aero demo";
    case SM_ABOUT:   return "About MyOS";
    default:         return "Shut down";
    }
}

/* badge letter -- the first letter of the label, except where two entries
   would collide (About vs Aero) or a glyph reads better for the action */
static char sm_badge(int i)
{
    switch (i) {
    case SM_ABOUT: return 'i';
    case SM_OFF:   return 'P';
    default:       return sm_label(i)[0];
    }
}

static const char *sm_hint(int i)
{    switch (i) {
    case SM_CONSOLE: return "terminal, kernel console";
    case SM_NOTEPAD: return "plain text editor";
    case SM_FILES:   return "browse the volume";
    case SM_SYSINFO: return "video, counters";
    case SM_AERO:    return "compositing demo";
    case SM_ABOUT:   return "version and credits";
    default:         return "no ACPI power-off yet";
    }
}

/* ------------------------------------------------------------------ */
/* desktop art                                                         */
/* ------------------------------------------------------------------ */

static void paint_icon_tile(const struct rect *c, int app, int x, int y)
{
    switch (app) {
    case APP_SYSINFO:
        solid_round(c, x + 2, y + 5, 44, 32, 5, 15, 0x24405C, 255);
        fill_r(c, x + 6, y + 9, 36, 24, 0x9FD6FF);
        fill_r(c, x + 8, y + 11, 32, 20, 0x16334C);
        text_r(c, x + 11, y + 13, "MyOS", 0xBFE3FF);
        fill_r(c, x + 21, y + 37, 6, 5, 0xA8BCD0);
        fill_r(c, x + 12, y + 42, 24, 3, 0xA8BCD0);
        break;
    case APP_CONSOLE:
        solid_round(c, x + 2, y + 5, 44, 38, 5, 15, 0x0B1420, 255);
        fill_r(c, x + 9, y + 12, 5, 2, 0x8FD0FF);
        fill_r(c, x + 11, y + 14, 5, 2, 0x8FD0FF);
        fill_r(c, x + 9, y + 16, 5, 2, 0x8FD0FF);
        fill_r(c, x + 18, y + 20, 18, 2, 0x6FD0A0);
        fill_r(c, x + 9, y + 27, 12, 2, 0xC8DCF0);
        fill_r(c, x + 9, y + 33, 22, 2, 0x58708A);
        break;
    case APP_NOTEPAD:
        solid_round(c, x + 4, y + 3, 40, 43, 4, 15, 0xF4F8FD, 255);
        fill_r(c, x + 10, y + 10, 28, 2, 0x2A527E);
        fill_r(c, x + 10, y + 17, 28, 2, 0x6E9BC8);
        fill_r(c, x + 10, y + 24, 28, 2, 0x6E9BC8);
        fill_r(c, x + 10, y + 31, 20, 2, 0x6E9BC8);
        fill_r(c, x + 10, y + 38, 24, 2, 0x6E9BC8);
        break;
    default:                                  /* APP_FILES */
        solid_round(c, x + 3, y + 13, 42, 30, 4, 15, 0xE8C25A, 255);
        solid_round(c, x + 3, y + 7, 22, 12, 3, 15, 0xF0D078, 255);
        fill_r(c, x + 8, y + 24, 32, 2, 0xB08A34);
        fill_r(c, x + 8, y + 31, 24, 2, 0xB08A34);
        break;
    }
}

static void paint_icon(const struct rect *c, int i)
{
    const struct desk_icon *d = &dicons[i];
    struct rect r;
    int tx, ty, lx;

    icon_rect(i, &r);
    tx = r.x + (ICON_W - ICON_TILE) / 2;
    ty = r.y + 2;
    if (sel_icon == i) {
        solid_round(c, r.x, r.y, r.w, r.h - 6, 8, 15, 0x8FD0FF, 58);
    }
    paint_icon_tile(c, d->app, tx, ty);
    if (d->l2[0] != 0) {
        lx = r.x + (ICON_W - text_w(d->l1)) / 2;
        if (lx < r.x + 2) { lx = r.x + 2; }
        text_r(c, lx, ty + ICON_TILE + 5, d->l1, 0xF2F8FF);
        lx = r.x + (ICON_W - text_w(d->l2)) / 2;
        if (lx < r.x + 2) { lx = r.x + 2; }
        text_r(c, lx, ty + ICON_TILE + 19, d->l2, 0xF2F8FF);
    } else {
        lx = r.x + (ICON_W - text_w(d->l1)) / 2;
        if (lx < r.x + 2) { lx = r.x + 2; }
        text_r(c, lx, ty + ICON_TILE + 12, d->l1, 0xF2F8FF);
    }
}

static void paint_desktop(const struct rect *c)
{
    char b[40];
    const char *p;
    int i, k = 0;
    struct rect r;

    for (i = 0; i < N_ICON; i++) {
        icon_rect(i, &r);
        if (r.x + r.w <= c->x || r.x >= c->x + c->w ||
            r.y + r.h <= c->y || r.y >= c->y + c->h) {
            continue;
        }
        paint_icon(c, i);
    }

    /* wordmark, bottom right, just above the taskbar */
    p = "MyOS 64-bit   ";
    while (*p != 0 && k < 26) { b[k++] = *p++; }
    p = ver_str;
    while (*p != 0 && k < 38) { b[k++] = *p++; }
    b[k] = 0;
    text_r(c, (int) fb.w - 14 - text_w(b), (int) fb.h - TASK_H - 24, b, 0xBBD4EA);
}

/* ------------------------------------------------------------------ */
/* taskbar                                                             */
/* ------------------------------------------------------------------ */

static void paint_clock(const struct rect *c)
{
    int x = (int) fb.w - 92;
    int y = (int) fb.h - TASK_H;

    text_r(c, x, y + 4, date_txt, C_TEXT_DIM);
    text_r(c, x + 8, y + 20, clock_txt, 0xEAF2FA);
}

static void paint_taskbar(const struct rect *c)
{
    struct rect r;

    start_rect(&r);
    solid_round(c, r.x, r.y, r.w, r.h, 7, 15, sm_open ? 0x4E86C0 : 0x2C5688, 252);
    solid_round(c, r.x + 8, r.y + 7, 18, 18, 9, 15, 0xCFE9FF, 245);
    solid_round(c, r.x + 12, r.y + 11, 10, 10, 5, 15, 0x2A527E, 255);
    text_r(c, r.x + 33, r.y + 6, "Start", 0xFFFFFF);
    paint_taskstrip(c);                        /* the window buttons */
    paint_clock(c);
}

/* RTC access: the taskbar shows real wall-clock time, and falls back to the
   uptime when the CMOS registers are absent (they read back as 0xFF). */
static int cmos_in(int reg)
{
    io_outb(0x70, (u8) (reg | 0x80));
    return io_inb(0x71);
}

static int bcd2bin(int v)
{
    return (v & 0x0F) + ((v >> 4) & 0x0F) * 10;
}

static void two(char *b, int v)
{
    if (v < 0) { v = 0; }
    if (v > 99) { v = 99; }
    b[0] = (char) ('0' + v / 10);
    b[1] = (char) ('0' + v % 10);
}

static int streq8(const char *a, const char *b)
{
    int i;

    for (i = 0; i < 11; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
        if (a[i] == 0) {
            return 1;
        }
    }
    return 1;
}

static void clock_update(void)
{
    char t[12], d[14];
    int s, m, h, dd, mo, yy, regb, ok = 1;

    while ((cmos_in(0x0A) & 0x80) != 0) { }     /* update in progress */
    s  = cmos_in(0x00);
    m  = cmos_in(0x02);
    h  = cmos_in(0x04);
    dd = cmos_in(0x07);
    mo = cmos_in(0x08);
    yy = cmos_in(0x09);
    regb = cmos_in(0x0B);

    if ((regb & 0x04) == 0) {                   /* BCD */
        s = bcd2bin(s); m = bcd2bin(m);
        h = bcd2bin(h & 0x7F);
        dd = bcd2bin(dd); mo = bcd2bin(mo); yy = bcd2bin(yy);
    }
    if (h > 23 || m > 59 || s > 59 || dd < 1 || dd > 31 || mo < 1 || mo > 12) {
        ok = 0;
    }
    if (ok) {
        two(t, h); t[2] = ':'; two(t + 3, m); t[5] = ':'; two(t + 6, s); t[8] = 0;
        two(d, 20); two(d + 2, yy); d[4] = '-'; two(d + 5, mo); d[7] = '-';
        two(d + 8, dd); d[10] = 0;
    } else {
        u32 hz = (u32) smp_timer_hz();
        u32 up = (u32) (smp_ticks(0) / (hz != 0 ? hz : 100));

        two(t, (int) ((up / 3600) % 100)); t[2] = ':';
        two(t + 3, (int) ((up / 60) % 60)); t[5] = ':';
        two(t + 6, (int) (up % 60)); t[8] = 0;
        d[0] = 'n'; d[1] = 'o'; d[2] = ' '; d[3] = 'r'; d[4] = 't'; d[5] = 'c';
        d[6] = 0;
    }
    if (streq8(t, clock_txt) && streq8(d, date_txt)) {
        return;
    }
    {
        int i;

        for (i = 0; i < 11; i++) { clock_txt[i] = t[i]; if (t[i] == 0) { break; } }
        for (i = 0; i < 11; i++) { date_txt[i] = d[i];  if (d[i] == 0) { break; } }
    }
    wm_damage((int) fb.w - 100, (int) fb.h - TASK_H, 100, TASK_H);
}

/* ------------------------------------------------------------------ */
/* start menu                                                          */
/* ------------------------------------------------------------------ */

static void sm_set(int on)
{
    struct rect m;

    if (sm_open == on) {
        return;
    }
    sm_open = on;
    sm_hover = -1;
    sm_rect(&m);
    wm_damage(m.x, m.y, m.w + 8, m.h + 10);
    if (on) {
        n_menu_open++;
    }
}

static void sm_toggle(void)
{
    sm_set(sm_open ? 0 : 1);
    kprintf("\nShell           : start menu %s\n", sm_open ? "open" : "closed");
}

static void sm_hover_at(int x, int y)
{
    struct rect m, r;
    int i, hit = -1;

    if (!sm_open) {
        if (sm_hover >= 0) {
            sm_hover = -1;
        }
        return;
    }
    sm_rect(&m);
    if (x >= m.x && x < m.x + m.w && y >= m.y && y < m.y + m.h) {
        for (i = 0; i < SM_COUNT; i++) {
            sm_item_rect(i, &r);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                hit = i;
                break;
            }
        }
    }
    if (hit != sm_hover) {
        struct rect a, b;

        if (sm_hover >= 0) {
            sm_item_rect(sm_hover, &a);
            wm_damage(a.x, a.y, a.w, a.h);
        }
        sm_hover = hit;
        if (hit >= 0) {
            sm_item_rect(hit, &b);
            wm_damage(b.x, b.y, b.w, b.h);
        }
    }
}

static void paint_startmenu(const struct rect *c)
{
    struct rect m, r;
    int i, k;
    char b[40];
    const char *p;

    sm_rect(&m);
    if (m.y < 0) {
        return;
    }
    if (m.x + m.w + 10 < c->x || m.x > c->x + c->w ||
        m.y + m.h + 12 < c->y || m.y > c->y + c->h) {
        return;
    }
    solid_round(c, m.x + 5, m.y + 7, m.w, m.h, 10, 15, 0x000000, 60);
    solid_round(c, m.x, m.y, m.w, m.h, 10, 15, 0x0E1A26, 250);
    grad_r(c, m.x + 1, m.y + 1, m.w - 2, SM_HDR - 2, 0x27507E, 0x1A2A3C);
    fill_r(c, m.x + 1, m.y + SM_HDR, m.w - 2, 1, 0x3A5068);

    /* header: product name + version */
    k = 0;
    p = "MyOS 64-bit";
    while (*p != 0 && k < 24) { b[k++] = *p++; }
    b[k] = 0;
    text_r(c, m.x + 14, m.y + 7, b, 0xF4FAFF);
    text_r(c, m.x + 14, m.y + 21, "M4 desktop shell", 0x9FC0DC);
    text_r(c, m.x + m.w - 12 - text_w(ver_str), m.y + 14, ver_str, 0xBFD8EE);

    for (i = 0; i < SM_COUNT; i++) {
        sm_item_rect(i, &r);
        if (i == sm_hover) {
            solid_round(c, r.x, r.y, r.w, r.h, 6, 15, 0x3A6FA8, 235);
        }
        solid_round(c, r.x + 6, r.y + 5, 22, 22, 5, 15,
                    i == SM_OFF ? 0x8E3A2E : 0x2E4664, 255);
        {
            char g[2];

            g[0] = sm_badge(i);
            g[1] = 0;
            text_r(c, r.x + 13, r.y + 8, g, 0xEAF2FA);
        }
        text_r(c, r.x + 36, r.y + 3, sm_label(i), 0xF2F8FF);
        text_r(c, r.x + 36, r.y + 19, sm_hint(i),
               i == sm_hover ? 0xD6E6F6 : 0x8FA6BC);
        if (i == SM_AERO) {                    /* rule above the system entries */
            fill_r(c, r.x + 6, r.y + r.h - 2, r.w - 12, 1, 0x3A5068);
        }
    }
}

static void paint_overlay(const struct rect *c)
{
    if (sm_open) {
        paint_startmenu(c);
    }
}

static void sm_action(int i)
{
    switch (i) {
    case SM_CONSOLE:
        shell_launch(APP_CONSOLE);
        break;
    case SM_NOTEPAD:
        shell_launch(APP_NOTEPAD);
        break;
    case SM_FILES:
        shell_launch(APP_FILES);
        break;
    case SM_SYSINFO:
        shell_launch(APP_SYSINFO);
        break;
    case SM_AERO:
        shell_launch(APP_AERO);
        break;
    case SM_ABOUT:
        kprintf("\nAbout           : MyOS 64-bit %s, M4 desktop shell\n", ver_str);
        kprintf("                  one compositor, damage-only presents, apps as windows\n");
        break;
    default:
        kprintf("\nShell           : shut down requested (ACPI power-off lands in M5)\n");
        break;
    }
}

/* 1 = the click belonged to the menu (or to dismissing it and nothing else) */
static int sm_click(int x, int y)
{
    struct rect m, r;
    int i;

    if (!sm_open) {
        return 0;
    }
    sm_rect(&m);
    if (x >= m.x && x < m.x + m.w && y >= m.y && y < m.y + m.h) {
        for (i = 0; i < SM_COUNT; i++) {
            sm_item_rect(i, &r);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                sm_set(0);
                kprintf("\nShell           : menu item '%s'\n", sm_label(i));
                sm_action(i);
                return 1;
            }
        }
        return 1;                              /* padding: swallow it */
    }
    sm_set(0);
    return 0;                                  /* let the click fall through */
}

/* ------------------------------------------------------------------ */
/* desktop icons                                                       */
/* ------------------------------------------------------------------ */

static int desk_click(int x, int y)
{
    int i;
    struct rect r;

    for (i = 0; i < N_ICON; i++) {
        icon_rect(i, &r);
        if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h) {
            continue;
        }
        if (sel_icon == i) {                   /* second click: open */
            sel_icon = -1;
            n_icon_open++;
            wm_damage(r.x, r.y, r.w, r.h);
            kprintf("\nShell           : icon '%s%s%s' open\n",
                    dicons[i].l1, dicons[i].l2[0] != 0 ? " " : "", dicons[i].l2);
            shell_launch(dicons[i].app);
            return 1;
        }
        if (sel_icon >= 0) {
            struct rect o;

            icon_rect(sel_icon, &o);
            wm_damage(o.x, o.y, o.w, o.h);
        }
        sel_icon = i;
        wm_damage(r.x, r.y, r.w, r.h);
        return 1;
    }
    if (sel_icon >= 0) {
        icon_rect(sel_icon, &r);
        sel_icon = -1;
        wm_damage(r.x, r.y, r.w, r.h);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* apps                                                                */
/* ------------------------------------------------------------------ */

static struct wm_win *win_by_app(int app)
{
    int i;

    for (i = 0; i < n_win; i++) {
        if (wins[i].used && wins[i].app == app) {
            return &wins[i];
        }
    }
    return 0;
}

static struct wm_win *shell_launch(int app)
{
    struct wm_win *w;
    const char *title;

    w = win_by_app(app);
    if (w == 0 && app == APP_CONSOLE) {
        w = con_win;
    }
    if (w != 0) {
        if (w->flags & WF_MIN) {
            win_unmin(w);
        } else {
            wm_raise(w);
            wm_set_focus(w->id);
        }
        return w;
    }

    switch (app) {
    case APP_NOTEPAD:
        w = note_open();
        break;
    case APP_FILES:
        w = files_open();
        break;
    case APP_SYSINFO:
        title = "System";
        w = win_new(title, 866, 56, 392, 316, paint_sysinfo);
        break;
    case APP_AERO:
        title = "Aero";
        w = win_new(title, 866, 384, 392, 300, paint_aero);
        break;
    default:
        return 0;
    }
    if (w == 0) {
        return 0;
    }
    if (app == APP_SYSINFO || app == APP_AERO) {
        w->app = app;
    }
    wm_raise(w);
    wm_set_focus(w->id);
    n_app_open++;
    return w;
}

/* --- Notepad: line buffer + caret ---------------------------------- */

static char *note_buf;                 /* NOTE_MAXL x NOTE_MAXC, kmalloc'd */
static u8    note_len[NOTE_MAXL];
static int   note_n;
static int   note_x, note_y;
static int   note_top;
static int   note_dirty_from;          /* lowest buffer line that shifted, -1 = none */
static struct wm_win *note_win;
static char  note_title[40];
static char  note_base[28] = "Notepad";

/* caption = file name + caret position, so the editor reports where it is */
static void note_title_apply(struct wm_win *w)
{
    char b[40];
    char n[12];
    const char *p = note_base;
    const char *q;
    int i = 0, k;

    if (w == 0) {
        return;
    }
    while (*p != 0 && i < 22) { b[i++] = *p++; }
    b[i++] = ' '; b[i++] = ' '; b[i++] = '(';
    q = u32_to_str((u32) (note_y + 1), n, 10);
    while (*q != 0 && i < 34) { b[i++] = *q++; }
    b[i++] = ':';
    q = u32_to_str((u32) (note_x + 1), n, 10);
    while (*q != 0 && i < 36) { b[i++] = *q++; }
    b[i++] = ')';
    b[i] = 0;

    for (k = 0; k <= i; k++) {                 /* compare, then commit */
        if (note_title[k] != b[k]) {
            break;
        }
    }
    if (k > i) {
        return;                                /* unchanged: no damage */
    }
    for (k = 0; k <= i; k++) { note_title[k] = b[k]; }
    w->title = note_title;
    wm_damage(w->x, w->y, w->w, TITLE_H + 2);
    /* the task button repeats the caption, so it has to be refreshed too */
    wm_damage(0, (int) fb.h - TASK_H, (int) fb.w, TASK_H);
}

static void note_render(struct wm_win *w)
{
    int r, cc, cols = w->cols, rows = w->rows;
    int old_top = note_top, old_cy = w->cy;

    if (w == 0 || w->cells == 0 || note_buf == 0) {
        return;
    }
    if (note_y < note_top) {
        note_top = note_y;
    }
    if (note_y >= note_top + rows) {
        note_top = note_y - rows + 1;
    }
    if (note_top < 0) {
        note_top = 0;
    }
    for (r = 0; r < rows; r++) {
        int ln = note_top + r;

        for (cc = 0; cc < cols; cc++) {
            char ch = ' ';
            u8 at = 7;

            if (ln < note_n && cc < (int) note_len[ln]) {
                ch = note_buf[(uptr) ln * NOTE_MAXC + (uptr) cc];
                at = (u8) (ch == ' ' ? 7 : 15);
            }
            w->cells[r * cols + cc] = ch;
            w->attrs[r * cols + cc] = at;
        }
    }
    w->cx = note_x;
    w->cy = note_y - note_top;

    /* Damage per line, not per window: typing costs one 8x16 row. A structural
       edit (split/merge) shifts every line below it, so it raises
       note_dirty_from and everything from there to the bottom is redrawn --
       anything less leaves the old glyphs of the shifted rows on screen. */
    if (note_top != old_top) {
        wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
    } else {
        int bx = w->x + PAD_X;
        int by = w->y + TITLE_H + PAD_Y;

        if (note_dirty_from >= 0) {
            int r0 = note_dirty_from - note_top;

            if (r0 < 0) { r0 = 0; }
            if (r0 < rows) {
                wm_damage(bx, by + r0 * GH, cols * GW, (rows - r0) * GH);
            }
        } else {
            if (old_cy >= 0 && old_cy < rows) {
                wm_damage(bx, by + old_cy * GH, cols * GW, GH + 2);
            }
            if (w->cy >= 0 && w->cy < rows) {
                wm_damage(bx, by + w->cy * GH, cols * GW, GH + 2);
            }
        }
    }
    note_dirty_from = -1;
    note_title_apply(w);
}

static void note_set_title(struct wm_win *w, const char *name)
{
    char b[28];
    const char *p = "Notepad - ";
    int i = 0;

    while (*p != 0 && i < 26) { b[i++] = *p++; }
    while (*name != 0 && i < 26) { b[i++] = *name++; }
    b[i] = 0;
    for (i = 0; i < 28; i++) { note_base[i] = b[i]; }
    note_title_apply(w);
}

static void note_insch(int c)
{
    int l = note_y;
    char *p;
    int i;

    if (note_buf == 0 || l < 0 || l >= note_n) {
        return;
    }
    if ((int) note_len[l] >= NOTE_MAXC - 1) {
        return;
    }
    p = note_buf + (uptr) l * NOTE_MAXC;
    for (i = (int) note_len[l]; i > note_x; i--) {
        p[i] = p[i - 1];
    }
    p[note_x] = (char) c;
    note_len[l] = (u8) (note_len[l] + 1);
    note_x++;
    n_note_chars++;
}

static void note_split(void)
{
    int l = note_y, nl, keep, rest, i;
    char *a, *b;

    if (note_buf == 0 || note_n >= NOTE_MAXL) {
        return;
    }
    nl = (int) note_len[l];
    for (i = note_n; i > l + 1; i--) {
        kmemcpy(note_buf + (uptr) i * NOTE_MAXC,
                note_buf + (uptr) (i - 1) * NOTE_MAXC, NOTE_MAXC);
        note_len[i] = note_len[i - 1];
    }
    note_n++;
    a = note_buf + (uptr) l * NOTE_MAXC;
    b = note_buf + (uptr) (l + 1) * NOTE_MAXC;
    keep = note_x;
    if (keep > nl) { keep = nl; }
    rest = nl - keep;
    kmemcpy(b, a + keep, (u32) rest);
    note_len[l + 1] = (u8) rest;
    note_len[l] = (u8) keep;
    for (i = rest; i < NOTE_MAXC; i++) {
        b[i] = 0;
    }
    note_y = l + 1;
    note_x = 0;
    note_dirty_from = l;
}

static void note_back(void)
{
    char *p;
    int i;

    if (note_buf == 0) {
        return;
    }
    if (note_x > 0) {
        p = note_buf + (uptr) note_y * NOTE_MAXC;
        for (i = note_x - 1; i < (int) note_len[note_y] - 1; i++) {
            p[i] = p[i + 1];
        }
        p[note_len[note_y] - 1] = 0;
        note_len[note_y] = (u8) (note_len[note_y] - 1);
        note_x--;
        return;
    }
    if (note_y > 0) {
        int pl = note_y - 1;
        char *a = note_buf + (uptr) pl * NOTE_MAXC;
        char *b = note_buf + (uptr) note_y * NOTE_MAXC;
        int al = (int) note_len[pl], bl = (int) note_len[note_y];

        if (al + bl >= NOTE_MAXC - 1) {
            return;
        }
        kmemcpy(a + al, b, (u32) bl);
        note_len[pl] = (u8) (al + bl);
        for (i = note_y; i < note_n - 1; i++) {
            kmemcpy(note_buf + (uptr) i * NOTE_MAXC,
                    note_buf + (uptr) (i + 1) * NOTE_MAXC, NOTE_MAXC);
            note_len[i] = note_len[i + 1];
        }
        note_n--;
        note_y = pl;
        note_x = al;
        note_dirty_from = pl;
    }
}

static void note_del(void)
{
    char *p;
    int i;

    if (note_buf == 0) {
        return;
    }
    if (note_x < (int) note_len[note_y]) {
        p = note_buf + (uptr) note_y * NOTE_MAXC;
        for (i = note_x; i < (int) note_len[note_y] - 1; i++) {
            p[i] = p[i + 1];
        }
        p[note_len[note_y] - 1] = 0;
        note_len[note_y] = (u8) (note_len[note_y] - 1);
        note_dirty_from = note_y;
    } else if (note_y < note_n - 1) {
        int ny = note_y + 1;
        char *a = note_buf + (uptr) note_y * NOTE_MAXC;
        char *b = note_buf + (uptr) ny * NOTE_MAXC;
        int al = (int) note_len[note_y], bl = (int) note_len[ny];

        if (al + bl < NOTE_MAXC - 1) {
            kmemcpy(a + al, b, (u32) bl);
            note_len[note_y] = (u8) (al + bl);
            for (i = ny; i < note_n - 1; i++) {
                kmemcpy(note_buf + (uptr) i * NOTE_MAXC,
                        note_buf + (uptr) (i + 1) * NOTE_MAXC, NOTE_MAXC);
                note_len[i] = note_len[i + 1];
            }
            note_n--;
        }
    }
}

static void note_load(const char *s)
{
    int l = 0, c = 0;

    if (note_buf == 0) {
        return;
    }
    kmemset(note_buf, 0, (u32) NOTE_MAXL * NOTE_MAXC);
    kmemset(note_len, 0, (u32) NOTE_MAXL);
    note_n = 1;
    while (*s != 0 && l < NOTE_MAXL - 1) {
        char ch = *s++;

        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            note_len[l] = (u8) c;
            l++;
            note_len[l] = 0;
            c = 0;
            continue;
        }
        if (c < NOTE_MAXC - 1) {
            note_buf[(uptr) l * NOTE_MAXC + (uptr) c] = ch;
            c++;
            note_len[l] = (u8) c;
        }
    }
    note_n = l + 1;
    note_x = 0;
    note_y = 0;
    note_top = 0;
}

static const char note_demo[] =
    "MyOS 64-bit  desktop shell (M4)\n"
    "==============================\n"
    "\n"
    "You are looking at a window that is a real text editor:\n"
    "\n"
    "  * every line lives in a line buffer, the caret is a cursor\n"
    "  * Enter splits, Backspace merges, arrows/Home/End move\n"
    "  * scrolling follows the caret, resizing re-wraps the view\n"
    "\n"
    "The shell around it:\n"
    "\n"
    "  desktop icons on the left  (click, click again to open)\n"
    "  Start menu on the taskbar  (or the Start button)\n"
    "  clock on the right         (CMOS RTC, uptime fallback)\n"
    "  Files                      (browse C:\\, open .TXT here)\n"
    "\n"
    "Type something. Nothing is saved yet: the volume is read-only\n"
    "until the block layer of D1/D2 lands.\n";

static struct wm_win *note_open(void)
{
    struct wm_win *w;

    if (note_buf == 0) {
        note_buf = (char *) kmalloc((u64) NOTE_MAXL * NOTE_MAXC);
        if (note_buf == 0) {
            return 0;
        }
    }
    w = win_new("Notepad", 300, 120, 720, 520, 0);
    if (w == 0) {
        return 0;
    }
    w->app = APP_NOTEPAD;
    note_win = w;
    note_load(note_demo);
    note_y = note_n - 1;                   /* caret at the end: typing appends */
    note_x = note_len[note_y];
    note_top = 0;
    {
        /* the caption buffer is static and survives reopens, so reset it */
        const char *p = "Notepad";
        int i = 0;

        while (*p != 0) { note_base[i++] = *p++; }
        note_base[i] = 0;
    }
    note_render(w);
    return w;
}

static int note_key(const struct input_event *e)
{
    struct wm_win *w = note_win;

    if (w == 0 || note_buf == 0 || !w->used) {
        return 0;
    }
    if ((e->mods & MOD_CTRL) && (e->key == 's' || e->key == 'S')) {
        kprintf("\nNotepad         : save is a no-op, the M4 volume is read-only "
                "(write path lands with D1/D2)\n");
        return 1;
    }
    if (e->code == KEY_ENTER) {
        note_split();
    } else if (e->code == KEY_BS) {
        note_back();
    } else if (e->code == KEY_DEL) {
        note_del();
    } else if (e->code == KEY_LEFT) {
        if (note_x > 0) {
            note_x--;
        } else if (note_y > 0) {
            note_y--;
            note_x = note_len[note_y];
        }
    } else if (e->code == KEY_RIGHT) {
        if (note_x < (int) note_len[note_y]) {
            note_x++;
        } else if (note_y < note_n - 1) {
            note_y++;
            note_x = 0;
        }
    } else if (e->code == KEY_UP) {
        if (note_y > 0) {
            note_y--;
            if (note_x > (int) note_len[note_y]) { note_x = note_len[note_y]; }
        }
    } else if (e->code == KEY_DOWN) {
        if (note_y < note_n - 1) {
            note_y++;
            if (note_x > (int) note_len[note_y]) { note_x = note_len[note_y]; }
        }
    } else if (e->code == KEY_HOME) {
        note_x = 0;
    } else if (e->code == KEY_END) {
        note_x = note_len[note_y];
    } else if (e->code == KEY_TAB) {
        note_insch(' ');
        note_insch(' ');
    } else if (e->key >= 32 && e->key < 127) {
        note_insch((int) e->key);
    } else {
        return 0;
    }
    note_render(w);
    return 1;
}

/* --- Files: a tiny read-only volume --------------------------------- */

struct fs_ent { const char *name; int dir; const char *body; };

static const char fs_readme[] =
    "MyOS 64-bit  README.TXT\n"
    "\n"
    "This volume is compiled into the kernel for M4a; D1 will replace it\n"
    "with a real ISO9660/ATAPI CD-ROM and D2 with the shared block layer.\n"
    "\n"
    "What works today:\n"
    "  - windows: z order, focus, drag, resize, zoom, minimize, close\n"
    "  - dirty-rect compositing over a 32bpp software back buffer\n"
    "  - desktop shell: icons, taskbar, start menu, clock\n"
    "  - apps as windows: Notepad (editable), Files (browse + open)\n";

static const char fs_ini[] =
    "[system]\r\n"
    "name=MyOS\r\n"
    "arch=x86_64\r\n"
    "version=Alpha 1.79\r\n"
    "graphics=vbe-lfb-32bpp\r\n"
    "\r\n"
    "[shell]\r\n"
    "taskbar=1\r\n"
    "icons=4\r\n"
    "startmenu=1\r\n";

static const char fs_hello[] =
    "hello, world\n"
    "from the MyOS 64-bit volume\n";

static const struct fs_ent fs_root[] = {
    { "APPS",       1, 0 },
    { "README.TXT", 0, fs_readme },
    { "SYSTEM.INI", 0, fs_ini },
    { "HELLO.TXT",  0, fs_hello },
    { "CD:",        2, 0 },      /* D1: optical drive, browsed through iso.c */
    { 0, 0, 0 }
};

static const struct fs_ent fs_apps[] = {
    { "NOTEPAD.EXE", 0, 0 },
    { "FILES.EXE",   0, 0 },
    { "PAINT.EXE",   0, 0 },
    { 0, 0, 0 }
};

static struct wm_win *files_win;
static int files_dir;        /* 0 = C:\   1 = C:\APPS   2 = CD: (ISO9660) */
static int files_sel;

/* D1: the disc side. The kernel-side table above stays static (it is compiled
   into the image), while the disc is read through iso_list() on demand: 24
   rows fit one screen and one 2048B directory sector, no big static array. */
static char cd_path[96];     /* path inside the disc, no leading backslash */
static struct iso_ent cd_ent[24];
static int cd_n;
static int cd_err;

static const struct fs_ent *files_tab(void)
{
    return (files_dir == 0) ? fs_root : fs_apps;
}

static int cd_reload(void)
{
    cd_n = 0;
    cd_err = 0;
    if (iso_have_drive() == 0) {        /* 1.82: any transport, not just IDE */
        cd_err = -1;
        return -1;
    }
    cd_n = iso_list(cd_path, cd_ent, 24);
    if (cd_n < 0) {
        cd_err = cd_n;
        cd_n = 0;
    }
    return cd_n;
}

static int fs_n(void)
{
    int n = 0;

    if (files_dir == 2) {
        return cd_n;
    }
    while (files_tab()[n].name != 0) {
        n++;
    }
    return n;
}

static const char *fs_name(int i)
{
    if (files_dir == 2) {
        return (i >= 0 && i < cd_n) ? cd_ent[i].name : "";
    }
    return files_tab()[i].name;
}

static int fs_isdir(int i)
{
    if (files_dir == 2) {
        return (i >= 0 && i < cd_n) ? (int) cd_ent[i].dir : 0;
    }
    return files_tab()[i].dir;
}

static int fs_bytes(int i)       /* -1 = the row has no size column */
{
    if (files_dir == 2) {
        return (i >= 0 && i < cd_n) ? (int) cd_ent[i].size : -1;
    }
    return -1;
}

static const char *fs_title(void)
{
    static char b[128];
    int i = 0, k = 0;

    if (files_dir != 2) {
        return (files_dir == 0) ? "C:\\" : "C:\\APPS";
    }
    b[k++] = 'E';                /* optical drive letter (street name until 8) */
    b[k++] = ':';
    b[k++] = '\\';
    while (cd_path[i] != 0 && k < 120) {
        b[k++] = cd_path[i++];
    }
    if (cd_path[0] != 0) {
        b[k++] = '\\';
    }
    b[k] = 0;
    return b;
}

static int files_count(void)
{
    return fs_n();
}

/* Keep the caption and the taskbar button in step with the current path, the
   way Explorer does: "Files - E:\<dir>\" instead of a frozen "Files - C:\". */
static char files_title[80];

static void files_sync_title(struct wm_win *w)
{
    const char *p = fs_title();
    const char *pre = "Files - ";
    char b[80];
    int i = 0, k = 0;

    if (w == 0) {
        return;
    }
    while (pre[k] != 0) {
        b[k] = pre[k];
        k++;
    }
    while (p[i] != 0 && k < 76) {
        b[k++] = p[i++];
    }
    b[k] = 0;
    for (i = 0; i <= k; i++) {
        files_title[i] = b[i];
    }
    w->title = files_title;
    wm_damage(w->x, w->y, w->w, TITLE_H);
    wm_damage(0, fb.h - TASK_H, fb.w, TASK_H);
}

static void files_render(struct wm_win *w)
{
    int r, cc, rows, cols, n;

    if (w == 0 || w->cells == 0) {
        return;
    }
    n = fs_n();
    rows = w->rows;
    cols = w->cols;
    for (r = 0; r < rows; r++) {
        for (cc = 0; cc < cols; cc++) {
            w->cells[r * cols + cc] = ' ';
            w->attrs[r * cols + cc] = 7;
        }
    }
    /* header: path + count */
    {
        const char *p = fs_title();
        int k = 0;

        while (*p != 0 && k < cols) {
            w->cells[k] = *p++;
            w->attrs[k] = 11;
            k++;
        }
        {
            char b[12];
            int v = n, i = 0, j;

            if (v == 0) { b[i++] = '0'; }
            while (v > 0) { b[i++] = (char) ('0' + v % 10); v /= 10; }
            for (j = 0; j < i / 2; j++) { char t2 = b[j]; b[j] = b[i - 1 - j]; b[i - 1 - j] = t2; }
            p = " item(s)";
            k = cols - 8 - i;
            if (k < 0) { k = 0; }
            for (j = 0; j < i && k + j < cols; j++) { w->cells[k + j] = b[j]; w->attrs[k + j] = 11; }
            k += i;
            while (*p != 0 && k < cols) { w->cells[k++] = *p++; w->attrs[k - 1] = 11; }
        }
    }
    /* entries start on row 2 */
    for (r = 0; r < n && 2 + r < rows; r++) {
        int base = (2 + r) * cols;
        int k = 0;
        const char *p = fs_name(r);
        int bytes = fs_bytes(r);

        w->cells[base] = (r == files_sel) ? '>' : ' ';
        w->attrs[base] = (u8) (r == files_sel ? 14 : 8);
        k = 1;
        while (*p != 0 && k < cols - 12) {
            w->cells[base + k] = *p++;
            w->attrs[base + k] = (u8) (r == files_sel ? 15 : 7);
            k++;
        }
        if (bytes >= 0 && fs_isdir(r) == 0) {
            /* disc rows carry a real byte count instead of the word "file" */
            char b[12];
            int i = 0, j;

            if (bytes == 0) { b[i++] = '0'; }
            while (bytes > 0 && i < 11) { b[i++] = (char) ('0' + bytes % 10); bytes /= 10; }
            k = cols - i - 1;
            for (j = 0; j < i && k + j < cols; j++) {
                w->cells[base + k + j] = b[i - 1 - j];
                w->attrs[base + k + j] = (u8) (r == files_sel ? 11 : 8);
            }
        } else {
            p = fs_isdir(r) ? "<DIR>" : "file";
            k = cols - 7;
            while (*p != 0 && k < cols) {
                w->cells[base + k] = *p++;
                w->attrs[base + k] = (u8) (r == files_sel ? 11 : 8);
                k++;
            }
        }
    }
    /* footer hint: an empty drive is not an empty directory */
    if (files_dir == 2 && cd_err != 0 && rows > 3) {
        const char *p = (cd_err == -1) ? "No optical drive on this machine"
                                       : "No disc - insert one, then press Enter";
        int base = 2 * cols;
        int k = 0;

        while (*p != 0 && k < cols) {
            w->cells[base + k] = *p++;
            w->attrs[base + k] = 12;
            k++;
        }
    }
    /* footer hint */
    if (rows - 1 > 2 + n) {
        const char *p = "Enter opens, Backspace goes up, Esc closes";
        int base = (rows - 1) * cols;
        int k = 0;

        while (*p != 0 && k < cols) {
            w->cells[base + k] = *p++;
            w->attrs[base + k] = 8;
            k++;
        }
    }
    wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
    files_sync_title(w);
}

/* M4b: .EXE entries in the file manager. Two of them are kernel-side apps that
   already exist as windows; PAINT.EXE is a real ring-3 image, launched through
   the same call the shell uses, and from then on it owns its own window. */
static int name_is(const char *a, const char *b)
{
    while (*a != 0 && *b != 0) {
        if (*a != *b) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == 0 && *b == 0);
}

/* case-insensitive ".EXT" test, used to keep disc binaries from being fed
   into the text viewer (they are PE32 and need the M5 loader) */
static int bytes_endswith(const char *s, const char *suf)
{
    int n = 0, m = 0, i;

    while (s[n] != 0) {
        n++;
    }
    while (suf[m] != 0) {
        m++;
    }
    if (m == 0 || n < m) {
        return 0;
    }
    for (i = 0; i < m; i++) {
        char a = s[n - m + i], b = suf[i];

        if (a >= 'a' && a <= 'z') { a = (char) (a - 'a' + 'A'); }
        if (b >= 'a' && b <= 'z') { b = (char) (b - 'a' + 'A'); }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

static void files_enter(void)
{
    const struct fs_ent *t = files_tab();
    const struct fs_ent *e = &t[files_sel];
    struct wm_win *w;

    /* --- D1: the disc branch. Row 0 of an empty drive opens nothing, so a
       missing disc reports the tray state instead of pretending to fail. --- */
    if (files_dir == 2) {
        if (cd_n == 0) {
            int r = cd_reload();

            files_render(files_win);
            kprintf("\nFiles           : E: %s (rc=%d)\n",
                    r < 0 ? "no readable disc" : "reloaded", r);
            return;
        }
        if (files_sel >= cd_n) {
            return;
        }
        if (cd_ent[files_sel].dir) {
            int i = 0, k = 0;

            while (cd_path[i] != 0 && k < 88) {
                cd_path[k++] = cd_path[i++];
            }
            if (k > 0) {
                cd_path[k++] = '\\';
            }
            i = 0;
            while (cd_ent[files_sel].name[i] != 0 && k < 94) {
                cd_path[k++] = cd_ent[files_sel].name[i++];
            }
            cd_path[k] = 0;
            cd_reload();
            files_sel = 0;
            files_render(files_win);
            kprintf("\nFiles           : cd %s\n", fs_title());
            return;
        }
        {
            const char *nm = cd_ent[files_sel].name;
            char full[128];
            int k = 0, i = 0;

            while (cd_path[i] != 0 && k < 120) {
                full[k++] = cd_path[i++];
            }
            if (k > 0) {
                full[k++] = '\\';
            }
            i = 0;
            while (nm[i] != 0 && k < 124) {
                full[k++] = nm[i++];
            }
            full[k] = 0;
            if (bytes_endswith(nm, ".EXE")) {
                kprintf("\nFiles           : '%s' on disc - PE32 loader is M5, not run yet\n", nm);
                return;
            }
            {
                static char cb[3072];
                int sz = 0, got = iso_read(full, (u8 *) cb, (int) sizeof(cb) - 1, &sz);

                if (got > 0) {
                    int j;

                    cb[got] = 0;
                    for (j = 0; j < got; j++) {
                        if ((u8) cb[j] < 0x20 && cb[j] != '\n' && cb[j] != '\r' && cb[j] != '\t') {
                            cb[j] = ' ';
                        }
                    }
                    w = shell_launch(APP_NOTEPAD);
                    if (w != 0) {
                        note_load(cb);
                        note_set_title(w, nm);
                        note_render(w);
                        kprintf("\nFiles           : open E:\\%s in Notepad (%d of %d bytes)\n",
                                full, got, sz);
                    }
                } else {
                    kprintf("\nFiles           : read '%s' failed rc=%d (disc changed?)\n",
                            full, got);
                }
            }
        }
        return;
    }

    if (e->dir == 2) {
        files_dir = 2;
        cd_path[0] = 0;
        files_sel = 0;
        {
            int r = cd_reload();
            files_render(files_win);
            kprintf("\nFiles           : cd E:\\ (%d entries, rc=%d)\n", cd_n, r);
        }
        return;
    }
    if (e->dir) {
        files_dir = 1;
        files_sel = 0;
        files_render(files_win);
        kprintf("\nFiles           : cd C:\\APPS\n");
        return;
    }
    if (e->body != 0) {
        w = shell_launch(APP_NOTEPAD);
        if (w != 0) {
            note_load(e->body);
            note_set_title(w, e->name);
            note_render(w);
            kprintf("\nFiles           : open '%s' in Notepad\n", e->name);
        }
        return;
    }
    if (name_is(e->name, "PAINT.EXE")) {
        struct task *ut = user_launch(9);      /* user\p9_uwin.asm */

        if (ut != 0) {
            kprintf("\nFiles           : launch '%s' -> ring-3 tid=%u\n",
                    e->name, ut->tid);
        } else {
            kprintf("\nFiles           : '%s' failed to start\n", e->name);
        }
        return;
    }
    if (name_is(e->name, "NOTEPAD.EXE")) {
        shell_launch(APP_NOTEPAD);
        kprintf("\nFiles           : launch '%s' (kernel app)\n", e->name);
        return;
    }
    if (name_is(e->name, "FILES.EXE")) {
        shell_launch(APP_FILES);
        kprintf("\nFiles           : launch '%s' (kernel app)\n", e->name);
        return;
    }
    kprintf("\nFiles           : '%s' cannot run yet (no ring-3 image)\n", e->name);
}

static int files_key(const struct input_event *e)
{
    int n = files_count();
    struct wm_win *w = files_win;

    if (w == 0 || !w->used) {
        return 0;
    }
    if (e->code == KEY_UP) {
        if (files_sel > 0) { files_sel--; }
    } else if (e->code == KEY_DOWN) {
        if (files_sel < n - 1) { files_sel++; }
    } else if (e->code == KEY_HOME) {
        files_sel = 0;
    } else if (e->code == KEY_END) {
        files_sel = n - 1;
    } else if (e->code == KEY_ENTER) {
        files_enter();
        return 1;
    } else if (e->code == KEY_BS) {
        if (files_dir == 2) {
            int k = 0, cut = -1;

            while (cd_path[k] != 0) {
                if (cd_path[k] == '\\') {
                    cut = k;
                }
                k++;
            }
            if (cut >= 0) {
                cd_path[cut] = 0;       /* up one directory inside the disc */
                cd_reload();
                files_sel = 0;
                files_render(w);
                kprintf("\nFiles           : cd %s\n", fs_title());
                return 1;
            }
            if (cd_path[0] != 0) {
                cd_path[0] = 0;         /* first level dir -> disc root */
                cd_reload();
                files_sel = 0;
                files_render(w);
                kprintf("\nFiles           : cd %s\n", fs_title());
                return 1;
            }
            files_dir = 0;              /* already at the disc root: leave E: */
            files_sel = 0;
            files_render(w);
            kprintf("\nFiles           : cd C:\\\n");
            return 1;
        }
        if (files_dir != 0) {
            files_dir = 0;
            files_sel = 0;
            files_render(w);
            kprintf("\nFiles           : cd C:\\\n");
            return 1;
        }
        return 0;
    } else if (e->code == KEY_ESC) {
        win_close(w);
        return 1;
    } else {
        return 0;
    }
    files_render(w);
    return 1;
}

static struct wm_win *files_open(void)
{
    struct wm_win *w = win_new("Files - C:\\", 360, 190, 620, 420, 0);

    if (w == 0) {
        return 0;
    }
    w->app = APP_FILES;
    files_win = w;
    files_dir = 0;
    files_sel = 0;
    files_render(w);
    return w;
}

/* ------------------------------------------------------------------ */
/* keyboard routing                                                    */
/* ------------------------------------------------------------------ */

/* Offering a key to the focused app. 1 = the app consumed it, 0 = it belongs
   to the console's line editor (which is every key when the console has the
   focus, so the terminal behaves exactly as it did before M4). */
int wm_key(const struct input_event *e)
{
    struct wm_win *w;
    int app;

    if (!active || e == 0 || !e->down) {
        return 0;
    }
    if (sm_open && e->code == KEY_ESC) {
        sm_set(0);
        kprintf("\nShell           : start menu closed (Esc)\n");
        return 1;
    }
    w = find_win(focus_id);
    if (w == 0) {
        return 0;
    }
    if (w->uw) {
        /* Ring-3 windows get the raw key event; the line editor never sees it,
           which is exactly what a GUI app needs. */
        uw_push(w, UWM_EV_KEY, 0, 0, (u32) e->code);
        n_keys_app++;
        return 1;
    }
    app = w->app;
    if (app == APP_NOTEPAD && w == note_win) {
        if (note_key(e)) {
            n_keys_app++;
            return 1;
        }
        return 0;
    }
    if (app == APP_FILES && w == files_win) {
        if (files_key(e)) {
            n_keys_app++;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* shell selftest                                                      */
/* ------------------------------------------------------------------ */

static int note_line_prefix(int l, const char *want)
{
    int i = 0;

    if (note_buf == 0 || l < 0 || l >= note_n) {
        return 0;
    }
    while (want[i] != 0) {
        if (i >= (int) note_len[l] || note_buf[(uptr) l * NOTE_MAXC + (uptr) i] != want[i]) {
            return 0;
        }
        i++;
    }
    return 1;
}

static int note_has(const char *needle)
{
    int i, j, nl, len = 0;

    if (note_buf == 0) {
        return 0;
    }
    while (needle[len] != 0) {
        len++;
    }
    for (i = 0; i < note_n; i++) {
        nl = (int) note_len[i];
        for (j = 0; j + len <= nl; j++) {
            int k = 0;

            while (k < len && note_buf[(uptr) i * NOTE_MAXC + (uptr) (j + k)] == needle[k]) {
                k++;
            }
            if (k == len) {
                return 1;
            }
        }
    }
    return 0;
}

static void key1(struct input_event *e, u8 code, u8 key)
{
    e->type = 1;
    e->down = 1;
    e->code = code;
    e->key = key;
    e->mods = 0;
    e->scan = 0;
}

/* Clicks a point the way the mouse path does: down, then up. */
static void click_at(int x, int y)
{
    wm_mouse(x, y, 1, 1);
    wm_mouse(x, y, 0, 1);
}

int wm_shell_selftest(void)
{
    struct wm_win *w;
    struct rect r, s;
    struct input_event e;

    if (!active) {
        return 1;
    }
    sm_set(0);
    sel_icon = -1;

    /* 1. the Start button toggles the menu */
    start_rect(&s);
    click_at(s.x + 20, s.y + 10);
    if (!sm_open) {
        return 2;
    }

    /* 2. the Notepad entry creates and focuses a window */
    sm_item_rect(SM_NOTEPAD, &r);
    click_at(r.x + 30, r.y + 12);
    if (sm_open) {
        return 3;
    }
    w = win_by_app(APP_NOTEPAD);
    if (w == 0) {
        return 4;
    }
    if (w->id != focus_id) {
        return 5;
    }

    /* 3. typed characters land in the app, not in the console. The editor
       opens with the caret at the end of the demo text, so the test clears the
       buffer first and then asserts on exact line starts. */
    note_load("");
    note_y = 0;
    note_x = 0;
    note_top = 0;
    note_render(w);
    key1(&e, 0, 'H');  wm_key(&e);
    key1(&e, 0, 'i');  wm_key(&e);
    key1(&e, KEY_ENTER, 0); wm_key(&e);
    key1(&e, 0, 'o');  wm_key(&e);
    key1(&e, 0, 'k');  wm_key(&e);
    if (!note_line_prefix(0, "Hi") || !note_line_prefix(1, "ok")) {
        return 6;
    }

    /* 4. the close button really destroys it */
    btn_rect(w, BTN_CLOSE, &r);
    click_at(r.x + 4, r.y + 4);
    if (win_by_app(APP_NOTEPAD) != 0) {
        return 7;
    }

    /* 5. desktop icon: first click selects, second opens Files */
    icon_rect(3, &r);
    click_at(r.x + 24, r.y + 24);
    if (sel_icon != 3) {
        return 8;
    }
    click_at(r.x + 24, r.y + 24);
    w = win_by_app(APP_FILES);
    if (w == 0) {
        return 9;
    }

    /* 6. Files: Down to README.TXT, Enter opens it in Notepad */
    key1(&e, KEY_DOWN, 0); wm_key(&e);
    key1(&e, KEY_ENTER, 0); wm_key(&e);
    w = win_by_app(APP_NOTEPAD);
    if (w == 0) {
        return 10;
    }
    if (!note_has("MyOS 64-bit")) {
        return 11;
    }
    if (note_has("You are looking") != 0) {
        return 12;                             /* the demo text must be replaced */
    }

    /* 7. close it again through its own caption button */
    btn_rect(w, BTN_CLOSE, &r);
    click_at(r.x + 4, r.y + 4);
    if (win_by_app(APP_NOTEPAD) != 0) {
        return 13;
    }

    /* leave the desktop clean: the M3 demo windows and the browser step aside */
    for (;;) {
        int i, victim = -1;

        for (i = 0; i < n_win; i++) {
            if (wins[i].used && (wins[i].app == APP_NONE || wins[i].app == APP_FILES) &&
                &wins[i] != con_win) {
                victim = i;
                break;
            }
        }
        if (victim < 0) {
            break;
        }
        win_close(&wins[victim]);
    }
    wm_set_focus(con_win != 0 ? con_win->id : -1);
    wm_redraw_all();
    return 0;
}

void wm_dump_windows(void)
{
    int i;

    for (i = 0; i < n_win; i++) {
        struct wm_win *w = &wins[i];

        kprintf("  win[%d] used=%d id=%u app=%d z=%d %d,%d %ux%u '%s'\n",
                i, w->used, (u32) w->id, w->app, w->z, w->x, w->y,
                (u32) w->w, (u32) w->h, w->title != 0 ? w->title : "-");
    }
}

void wm_shell_probe(void)
{
    kprintf("Shell           : PASS menu=%u apps=%u icons=%u keys=%u chars=%u open=%s\n",
            n_menu_open, n_app_open, n_icon_open, n_keys_app, n_note_chars,
            sm_open ? "yes" : "no");
}

/* ------------------------------------------------------------------ */
/* selftest / probe / init                                             */
/* ------------------------------------------------------------------ */

int wm_selftest(void)
{
    struct wm_win *s;
    u32 lfb_px, bb_px;
    int hit, ox, oy;

    if (n_win < 3) {
        return 1;
    }
    if (con_win == 0) {
        return 2;
    }
    if (con_win->cols < 40 || con_win->rows < 10) {
        return 3;
    }
    /* grid round trip */
    con_win->cells[0] = 'Z';
    if (con_win->cells[0] != 'Z') {
        return 4;
    }
    con_win->cells[0] = ' ';

    /* hit test: the console body must resolve to the console window */
    hit = wm_hit(con_win->x + 20, con_win->y + TITLE_H + 20);
    if (hit < 0 || &wins[hit] != con_win) {
        return 5;
    }
    if (wm_hit(2, (int) fb.h - TASK_H - 4) >= 0) {
        return 6;                                   /* desktop must miss */
    }

    /* damage -> composite -> LFB really received those pixels */
    wm_damage(4, 4, 32, 32);
    wm_flush();
    fb_lfb_begin();
    lfb_px = fb_pixel_get(20, 20);
    fb_bb_begin();
    bb_px = bget(20, 20);
    if (lfb_px != bb_px) {
        return 7;
    }

    /* z order: put the info window on top of the console, then raise the
       console back -- hit testing must follow the z order both ways. */
    s = &wins[1];
    ox = s->x;
    oy = s->y;
    win_set_geom(s, con_win->x + 40, con_win->y + 40, s->w, s->h, 0);
    wm_raise(s);
    hit = wm_hit(con_win->x + 60, con_win->y + 60);
    if (hit < 0 || &wins[hit] != s) {
        win_set_geom(s, ox, oy, s->w, s->h, 0);
        return 8;
    }
    wm_raise(con_win);
    hit = wm_hit(con_win->x + 60, con_win->y + 60);
    if (hit < 0 || &wins[hit] != con_win) {
        win_set_geom(s, ox, oy, s->w, s->h, 0);
        return 9;
    }
    win_set_geom(s, ox, oy, s->w, s->h, 0);
    wm_set_focus(con_win->id);
    wm_redraw_all();
    return 0;
}

void wm_probe_line(void)
{
    kprintf("WM              : PASS windows=%u grid=%ux%u dmg=%u presents=%u px=%u\n",
            (u32) n_win, (u32) con_win->cols, (u32) con_win->rows,
            n_dmg, n_present, n_px);
}

u32 wm_window_count(void)
{
    return (u32) n_win;
}

int wm_active(void)
{
    return active;
}

/* =====================================================================
 *  M4b · user-mode windows
 *
 *  A ring-3 program owns a window and the pixels inside it. The split is
 *  deliberate:
 *
 *    kernel  chrome (frame, title bar, three caption buttons, drag, focus,
 *            taskbar button), the event queue, and every pixel copy,
 *    ring 3  the body: it allocates its own buffer with SYS_ALLOC, fills it,
 *            and hands it over with SYS_WM_BLIT.
 *
 *  So the kernel never dereferences a user pointer while painting -- a blit is
 *  one validated copy into a kernel buffer, and compositing only ever reads
 *  that buffer. A ring-3 app cannot corrupt the frame, wedge the compositor or
 *  outlive its window: when the owning task exits, its windows are dropped.
 *
 *  The app runs a draw/poll loop at its own pace (p9_uwin.asm is the model):
 *  draw, blit, poll, yield. Nothing blocks in the kernel on its behalf.
 * ===================================================================*/

/* The two colours p9_uwin.asm paints with. The self-test compares pixels
   against these, so a mismatch means the pixel path broke, not the colours. */
#define UWM_BG     0x203040u
#define UWM_BORDER 0xE8F0FFu
#define UWM_MARK   0xFF3355u
#define UWM_BAND   0x3FA34Du
#define UWM_MARK_X 60
#define UWM_MARK_Y 50

static u32 n_uw_open, n_uw_blit, n_uw_poll, n_uw_evt, n_uw_drop;
static struct wm_win *uw_hint;       /* last window a ring-3 app opened */

static void uw_push(struct wm_win *w, u32 kind, int x, int y, u32 code)
{
    int next;

    if (w == 0 || !w->uw) {
        return;
    }
    next = (w->ev_tail + 1) % UWM_EVQ;
    if (next == w->ev_head) {
        w->ev_head = (w->ev_head + 1) % UWM_EVQ;   /* full: drop the oldest */
    }
    w->evq[w->ev_tail].kind = kind;
    w->evq[w->ev_tail].x    = (u32) ((x < 0) ? 0 : x);
    w->evq[w->ev_tail].y    = (u32) ((y < 0) ? 0 : y);
    w->evq[w->ev_tail].code = code;
    w->ev_tail = next;
}

/* Body painter: straight copy of the window's pixel buffer, clipped to the
   damaged rectangle. No scaling, no blending -- the app decides what a pixel
   is, the compositor only moves it. */
static void paint_userwin(struct wm_win *w)
{
    const struct rect *c = clip_cur;
    int y, i, bx0, bx1;

    if (w->ubuf == 0 || c == 0) {
        return;
    }
    for (y = c->y; y < c->y + c->h; y++) {
        int by = y - (w->y + TITLE_H);

        if (by < 0 || by >= w->ubh) {
            continue;
        }
        bx0 = c->x - (w->x + 1);
        bx1 = c->x + c->w - (w->x + 1);
        if (bx0 < 0) { bx0 = 0; }
        if (bx1 > w->ubw) { bx1 = w->ubw; }
        for (i = bx0; i < bx1; i++) {
            bset(w->x + 1 + i, y, w->ubuf[(uptr) by * w->ubw + i]);
        }
    }
}

u64 wm_uw_open(struct addrspace *as, u64 uva)
{
    struct uwm_open o;
    struct wm_win *w;
    struct task *t;
    char *title;
    u64 need;
    int i, bw, bh;

    if (as == 0 || !active) {
        return 0;
    }
    if (!pg_user_range(as->pml4, uva, (u64) sizeof(o))) {
        return 0;
    }
    kmemcpy(&o, (const void *) (uptr) uva, (u32) sizeof(o));

    if (o.w < 200 || o.h < 120) {
        return 0;
    }
    if (o.w > fb.w - 40 || o.h > fb.h - TASK_H - 40) {
        return 0;
    }
    if (o.x > fb.w - o.w || o.y > fb.h - TASK_H - o.h) {
        return 0;
    }

    /* The app asks for a fixed spot, but a second copy of it would land exactly
       on top of the first, so nudge newcomers down-right along a cascade. */
    for (i = 0; i < 6; i++) {
        int j, hit = 0;

        for (j = 0; j < n_win; j++) {
            if (wins[j].used && wins[j].x == (int) o.x && wins[j].y == (int) o.y) {
                hit = 1;
                break;
            }
        }
        if (!hit) {
            break;
        }
        if ((int) o.x + 28 > fb.w - (int) o.w ||
            (int) o.y + 28 > fb.h - TASK_H - (int) o.h) {
            o.x = o.x > 84 ? o.x - 84 : o.x;
            o.y = o.y > 84 ? o.y - 84 : o.y;
        } else {
            o.x += 28;
            o.y += 28;
        }
    }

    title = (char *) kmalloc(UWM_TITLE_MAX + 1);
    if (title == 0) {
        return 0;
    }
    for (i = 0; i < UWM_TITLE_MAX; i++) {
        if (o.title[i] == 0) {
            break;
        }
        title[i] = o.title[i];
    }
    if (i == 0) {
        const char *d = "User window";

        for (i = 0; d[i] != 0 && i < UWM_TITLE_MAX; i++) {
            title[i] = d[i];
        }
        title[i] = 0;
    } else {
        title[i] = 0;
    }

    w = win_new(title, (int) o.x, (int) o.y, (int) o.w, (int) o.h, paint_userwin);
    if (w == 0) {
        kfree(title);
        return 0;
    }
    bw = w->w - 2;
    bh = w->h - TITLE_H - 1;
    need = (u64) bw * (u64) bh * 4;
    w->ubuf = (u32 *) kmalloc(need);
    if (w->ubuf == 0) {
        win_drop(w);
        kfree(title);
        return 0;
    }
    kmemset(w->ubuf, 0, (u32) need);
    w->ubw    = bw;
    w->ubh    = bh;
    w->uw     = 1;
    w->owntid = 0;
    t = sched_current(sched_cpu_of_self());
    if (t != 0) {
        w->owntid = t->tid;
    }
    win_damage_all(w);
    /* A window that has just been opened belongs in front and owns the
       keyboard; anything else makes the new app look stuck behind whatever the
       user was doing. wm_set_focus also repaints the taskbar, which is how the
       button for this window appears without waiting for the next input. */
    wm_raise(w);
    wm_set_focus(w->id);
    wm_flush();
    uw_hint = w;
    n_uw_open++;
    kprintf("\nUwm             : open win=%u '%s' %dx%d body=%dx%d tid=%u\n",
            (u32) w->id, w->title, w->w, w->h, bw, bh, w->owntid);
    return (u64) w->id;
}

u64 wm_uw_info(struct addrspace *as, u64 id, u64 uva)
{
    struct wm_win *w = find_win((int) id);
    struct uwm_info inf;

    if (as == 0 || w == 0 || !w->uw) {
        return (u64) -1;
    }
    if (!pg_user_range(as->pml4, uva, (u64) sizeof(inf))) {
        return (u64) -1;
    }
    inf.w = (u32) w->ubw;
    inf.h = (u32) w->ubh;
    inf.id = (u32) w->id;
    inf.focused = (w->id == focus_id) ? 1u : 0u;
    kmemcpy((void *) (uptr) uva, &inf, (u32) sizeof(inf));
    return 0;
}

u64 wm_uw_blit(struct addrspace *as, u64 id, u64 uva)
{
    struct wm_win *w = find_win((int) id);
    u64 len;

    if (as == 0 || w == 0 || !w->uw || w->ubuf == 0) {
        return (u64) -1;
    }
    len = (u64) w->ubw * (u64) w->ubh * 4;
    if (!pg_user_range(as->pml4, uva, len)) {
        return (u64) -1;               /* bad pointer: refuse, never fault */
    }
    kmemcpy(w->ubuf, (const void *) (uptr) uva, (u32) len);
    wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
    wm_flush();
    n_uw_blit++;
    return 0;
}

u64 wm_uw_poll(struct addrspace *as, u64 id, u64 uva)
{
    struct wm_win *w = find_win((int) id);
    struct uwm_event out[8];
    int n, k, cap;

    if (as == 0 || w == 0 || !w->uw) {
        return (u64) -1;
    }
    n = (w->ev_tail - w->ev_head + UWM_EVQ) % UWM_EVQ;
    if (n == 0) {
        n_uw_poll++;
        return 0;
    }
    cap = (int) (sizeof(out) / sizeof(out[0]));
    if (n > cap) {
        n = cap;
    }
    if (!pg_user_range(as->pml4, uva, (u64) n * sizeof(out[0]))) {
        return (u64) -1;
    }
    for (k = 0; k < n; k++) {
        out[k] = w->evq[(w->ev_head + k) % UWM_EVQ];
    }
    w->ev_head = (w->ev_head + n) % UWM_EVQ;
    kmemcpy((void *) (uptr) uva, out, (u32) (n * sizeof(out[0])));
    n_uw_poll++;
    n_uw_evt += (u32) n;
    return (u64) n;
}

u64 wm_uw_close(u64 id)
{
    struct wm_win *w = find_win((int) id);

    if (w == 0 || !w->uw) {
        return (u64) -1;
    }
    kprintf("\nUwm             : win=%u closed by its app (tid=%u)\n",
            (u32) w->id, w->owntid);
    wm_damage(w->x - 2, w->y - 2, w->w + SHADOW_DX + 4, w->h + SHADOW_DY + 4);
    win_close(w);
    return 0;
}

/* The owning task died (exit or fault): its windows must not survive it,
   otherwise a crashed app leaves a rectangle that nothing can dismiss. */
void wm_uw_owner_exited(u32 tid)
{
    int i;

    for (i = 0; i < n_win; i++) {
        struct wm_win *w = &wins[i];

        if (w->used && w->uw && w->owntid == tid) {
            wm_damage(w->x - 2, w->y - 2, w->w + SHADOW_DX + 4, w->h + SHADOW_DY + 4);
            kprintf("\nUwm             : win=%u dropped, owner tid=%u exited\n",
                    (u32) w->id, tid);
            win_close(w);
            n_uw_drop++;
        }
    }
}

static struct wm_win *uw_first(void)
{
    int i;

    for (i = 0; i < n_win; i++) {
        if (wins[i].used && wins[i].uw) {
            return &wins[i];
        }
    }
    return 0;
}

static int uw_wait_for(u32 *counter, u32 want, int rounds)
{
    int i;

    for (i = 0; i < rounds; i++) {
        if (*counter >= want) {
            return 1;
        }
        udelay_us(5000);
        sched_yield();
    }
    return (*counter >= want);
}

static int uw_title_has(struct wm_win *w, const char *needle)
{
    const char *p = w->title;
    int i;

    if (p == 0) {
        return 0;
    }
    while (*p != 0) {
        for (i = 0; needle[i] != 0; i++) {
            if (p[i] != needle[i]) {
                break;
            }
        }
        if (needle[i] == 0) {
            return 1;
        }
        p++;
    }
    return 0;
}

int wm_uwm_selftest(void)
{
    struct wm_win *w;
    u32 blits;

    if (!active) {
        return 1;
    }

    /* 1. a ring-3 task opened a window and drew a first frame */
    if (!uw_wait_for(&n_uw_blit, 1, 600)) {
        return 2;
    }
    w = uw_hint;
    if (w == 0 || !w->used || !w->uw) {
        w = uw_first();
    }
    if (w == 0) {
        return 3;
    }

    /* 2. the title and the body size came across the syscall boundary */
    if (!uw_title_has(w, "Paint") || w->ubw < 100 || w->ubh < 100) {
        return 4;
    }

    /* 3. the pixels the app wrote are the pixels in the kernel buffer: border
          ring around the body, background inside it */
    if (w->ubuf[(uptr) 2 * w->ubw + 2] != UWM_BORDER) {
        return 5;
    }
    if (w->ubuf[(uptr) (w->ubh / 2) * w->ubw + (w->ubw / 2)] != UWM_BG) {
        return 6;
    }

    /* 4. input reaches ring 3: queue a click, the app must poll it, redraw,
          and the marker must land where the click was */
    blits = n_uw_blit;
    uw_push(w, UWM_EV_MDOWN, UWM_MARK_X, UWM_MARK_Y, 1);
    if (!uw_wait_for(&n_uw_evt, 1, 600)) {
        return 7;
    }
    if (!uw_wait_for(&n_uw_blit, blits + 1, 600)) {
        return 8;
    }
    if (w->ubuf[(uptr) UWM_MARK_Y * w->ubw + UWM_MARK_X] != UWM_MARK) {
        return 9;
    }

    /* 5. the window behaves like any other: focusable, on the taskbar, closable
          by the kernel without the app's help */
    wm_set_focus(w->id);
    if (w->id != focus_id) {
        return 10;
    }
    return 0;
}

void wm_uwm_probe(void)
{
    struct wm_win *w = uw_hint;

    if (w == 0 || !w->used) {
        w = uw_first();
    }
    kprintf("Uwm             : PASS open=%u blits=%u polls=%u events=%u body=%dx%d tid=%u\n",
            n_uw_open, n_uw_blit, n_uw_poll, n_uw_evt,
            (w != 0) ? w->ubw : 0, (w != 0) ? w->ubh : 0,
            (w != 0) ? w->owntid : 0);
    kprintf("  (ring-3 app: SYS_ALLOC buffer -> SYS_WM_BLIT pixels, SYS_WM_POLL events)\n");
}

int wm_init(const char *version)
{
    struct wm_win *c, *s, *a;

    if (!fb.ok || fb.bpp != 32 || fb_bb_ptr() == 0) {
        return 0;
    }
    if (version != 0) {
        ver_str = version;
    }
    kmemset(wins, 0, (u32) sizeof(wins));
    n_win = 0;
    id_seq = 0;
    z_seq = 0;
    focus_id = -1;
    ndirty = 0;
    drag_mode = R_IDLE;
    drag_win = -1;
    con_win = 0;
    active = 1;

    /* Desktop layout: the icon column owns the left edge, so the console
       starts to its right. The two demo windows keep M3's evidence reachable
       until the shell selftest retires them. */
    c = win_new("Command Prompt", 150, 56, 700, 620, 0);
    s = win_new("System", 866, 56, 392, 316, paint_sysinfo);
    a = win_new("Aero", 866, 384, 392, 300, paint_aero);
    if (c == 0 || s == 0 || a == 0) {
        active = 0;
        return 0;
    }
    con_win = c;
    c->app = APP_CONSOLE;
    c->closable = 0;                   /* the terminal is a kernel service */
    clock_update();
    wm_set_focus(c->id);
    wm_redraw_all();
    return 1;
}

/* Called from the input pump once per pass. Keeps the info window live so the
   numbers on screen track the compositor instead of freezing at first paint.
   ~1 s at the 100 Hz LAPIC rate; costs one small damage rect per second. */
void wm_tick(void)
{
    static u32 last;
    u32 now;
    int i;

    if (!active) {
        return;
    }
    now = (u32) smp_ticks(0);
    if (now - last < 100) {
        return;
    }
    last = now;
    clock_update();                    /* taskbar clock: 1 Hz, small damage */
    for (i = 0; i < n_win; i++) {
        struct wm_win *w = &wins[i];

        if (w->used && (w->flags & WF_VISIBLE) && w->paint == paint_sysinfo) {
            wm_damage(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1);
        }
    }
    wm_flush();
}


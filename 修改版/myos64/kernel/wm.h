#ifndef MYOS_WM_H
#define MYOS_WM_H
#include "types.h"
#include "ps2.h"

struct addrspace;

/* M3 · window manager.
 *
 * A window is a rectangle with a title bar, three caption buttons, a body and a
 * text grid (rows x cols of 8x16 glyphs). The back buffer stays the image of
 * record: every change is turned into one or more damage rectangles, and only
 * those rectangles are re-composited (wallpaper -> windows in z order) and
 * pushed to the LFB. Nothing is ever drawn twice for the same frame.
 *
 * The console window owns the terminal once wm_init() returns: vga.c forwards
 * putc/gotoxy/getpos here, so kprintf, the line editor and every boot message
 * after this point land inside a window instead of on the bare screen. */

int  wm_init(const char *version);   /* 1 = running (needs 32bpp + back buffer) */
int  wm_active(void);
u32  wm_window_count(void);

/* --- terminal routing (called from vga.c) -------------------------------- */
int  wm_console_active(void);
void wm_console_putc(char c);
void wm_console_gotoxy(int x, int y);
void wm_console_getpos(int *x, int *y);
void wm_console_clear(void);

/* --- input -------------------------------------------------------------- */
/* x/y are pointer coordinates, `buttons` is the current PS/2 button state and
   `changed` the mask of buttons that flipped on the packet just decoded. */
void wm_mouse(int x, int y, u32 buttons, u32 changed);
void wm_focus_next(void);            /* Alt+Tab: cycle and raise */

/* --- keyboard ----------------------------------------------------------- */
/* Offer one key event to the focused application. 1 = consumed (the key went
   to Notepad, Files or the start menu), 0 = not ours, so the console's line
   editor gets it and the terminal behaves exactly as it did before M4. */
int  wm_key(const struct input_event *e);

/* --- damage / compositing ----------------------------------------------- */
void wm_damage(int x, int y, int w, int h);
void wm_flush(void);                 /* damage list -> LFB, then repaint pointer */
void wm_redraw_all(void);
void wm_tick(void);                  /* periodic refresh of live content */

/* --- diagnostics -------------------------------------------------------- */
int  wm_selftest(void);              /* 0 = all checks passed */
void wm_probe_line(void);            /* one summary line, after the selftest */

/* --- M4 desktop shell --------------------------------------------------- */
int  wm_shell_selftest(void);        /* 0 = menu/icons/apps all behaved */
void wm_shell_probe(void);           /* one summary line for the shell */
void wm_dump_windows(void);          /* debug: geometry + z of every slot */

/* --- M4b user-mode windows ---------------------------------------------
 *
 * A ring-3 app owns a pixel buffer and a window; the kernel owns the chrome.
 * The ABI below is shared with user\p9_uwin.asm, so the layout is fixed and
 * every field is 4 bytes (offsets usable from asm without alignment tricks).
 *
 *   SYS_WM_OPEN  a1=uva of struct uwm_open   -> window id (>0) or 0
 *   SYS_WM_INFO  a1=id, a2=uva of uwm_info   -> 0
 *   SYS_WM_BLIT  a1=id, a2=uva of pixels     -> 0 (body size, 32bpp, row major)
 *   SYS_WM_POLL  a1=id, a2=uva of event[]    -> events copied (0 = none)
 *   SYS_WM_CLOSE a1=id                       -> 0
 *
 * Nothing blocks: a ring-3 app draws when it wants and polls for input, and
 * the compositor keeps running on the pointer/timer side. */
#define UWM_TITLE_MAX 32
#define UWM_EVQ       32             /* kernel-side event ring per window */

struct uwm_open {
    char title[UWM_TITLE_MAX];       /* NUL padded, not necessarily terminated */
    u32  x, y, w, h;
    u32  pad;
};

struct uwm_info {
    u32 w, h;                        /* body size in pixels (what to allocate) */
    u32 id;
    u32 focused;
};

struct uwm_event {
    u32 kind;                        /* UWM_EV_* */
    u32 x, y;                        /* body-relative, for pointer events */
    u32 code;                        /* key code, or button mask */
};

#define UWM_EV_MDOWN 1
#define UWM_EV_MUP   2
#define UWM_EV_KEY   3
#define UWM_EV_CLOSE 5
#define UWM_EV_FOCUS 6

u64  wm_uw_open(struct addrspace *as, u64 uva);
u64  wm_uw_info(struct addrspace *as, u64 id, u64 uva);
u64  wm_uw_blit(struct addrspace *as, u64 id, u64 uva);
u64  wm_uw_poll(struct addrspace *as, u64 id, u64 uva);
u64  wm_uw_close(u64 id);
void wm_uw_owner_exited(u32 tid);    /* called when a ring-3 task dies */
int  wm_uwm_selftest(void);          /* 0 = a ring-3 window drew + took input */
void wm_uwm_probe(void);

#endif

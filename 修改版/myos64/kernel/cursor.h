#ifndef MYOS_CURSOR_H
#define MYOS_CURSOR_H
#include "types.h"

/* Software mouse pointer. Exists only once the 32bpp graphics path is live:
   it composites straight into the current draw target (back buffer or LFB),
   keeping the pixels it covered so a move only repaints two small rectangles. */
int  cursor_init(void);                 /* 1 = ready */
void cursor_hide(void);                 /* restore the covered pixels */
void cursor_move_to(int x, int y);      /* hide, clamp, paint, save */
void cursor_move_by(int dx, int dy);
void cursor_redraw(void);               /* repaint after a full present */
void cursor_pos(int *x, int *y);
u32  cursor_drawn(void);                /* times the pointer was painted */

#endif

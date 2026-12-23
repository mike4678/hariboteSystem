#ifndef MYOS_GFX_H
#define MYOS_GFX_H
#include "types.h"

/* M1 graphics base: 32bpp back buffer, alpha blending, rounded rects.
 * gfx_selftest() returns 0 when the pipeline is verified (blend maths, back
 * buffer round trip, LFB present), non-zero on the first failed check. */
int  gfx_selftest(void);
void gfx_desktop_preview(void);
void gfx_mode_stamp(void);

#endif

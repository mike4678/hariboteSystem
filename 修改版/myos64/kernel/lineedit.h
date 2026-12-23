#ifndef MYOS_LINEEDIT_H
#define MYOS_LINEEDIT_H
#include "types.h"
#include "ps2.h"

/* Console line editor (Alpha 1.77). Owns the line the user is typing: printable
   characters, backspace / delete, left / right / home / end, and an 8-entry
   history walked with up / down. It draws only through the console (vga_putc)
   so it works on both the 32bpp back buffer and plain VGA text mode. */
void        le_reset(void);
void        le_feed(const struct input_event *e);
u32         le_lines(void);           /* completed lines since boot */
const char *le_last_line(void);
void        le_stats(u32 *lines, u32 *edits, u32 *recalls);

#endif

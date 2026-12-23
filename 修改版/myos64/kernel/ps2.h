#ifndef MYOS_PS2_H
#define MYOS_PS2_H
#include "types.h"

/* Non-ASCII keys get a code here so the shell / window manager never has to
   re-parse scancodes. 0 = plain character key (see `key`). */
#define KEY_NONE    0
#define KEY_ESC     1
#define KEY_ENTER   2
#define KEY_BS      3
#define KEY_TAB     4
#define KEY_LEFT    5
#define KEY_RIGHT   6
#define KEY_UP      7
#define KEY_DOWN    8
#define KEY_HOME    9
#define KEY_END     10
#define KEY_PGUP    11
#define KEY_PGDN    12
#define KEY_INS     13
#define KEY_DEL     14
#define KEY_RCTRL   15
#define KEY_RALT    16
#define KEY_KP_DIV  17
#define KEY_KP_ENTER 18
#define KEY_F1      32          /* KEY_F1 .. KEY_F12 = 32..43 */

/* modifier bits carried with every key event */
#define MOD_SHIFT  0x01
#define MOD_CTRL   0x02
#define MOD_ALT    0x04
#define MOD_CAPS   0x08

/* One input event. `key` is the translated ASCII (0 when the key has no
   character), `code` is the KEY_* id for special keys, `mods` the modifier
   snapshot at the time of the event. */
struct input_event {
    u8  type;      /* 1 = key */
    u8  key;       /* ASCII, or 0 when not printable */
    u8  code;      /* KEY_* id, 0 for ordinary characters */
    u8  down;      /* 1 = make, 0 = break */
    u8  scan;      /* raw scancode from the controller */
    u8  mods;      /* MOD_* bits */
};

/* Bring up the 8042: enable the keyboard and (if it answers) the aux port,
   translation on, both IRQs unmasked at the controller. Returns 0 on success,
   1 when no usable controller was found. */
int  ps2_init(void);

u32  ps2_keyboard_ok(void);
u32  ps2_mouse_ok(void);
u32  ps2_irq_count(void);
u32  ps2_key_events(void);
u32  ps2_mouse_packets(void);
u32  ps2_mouse_wheel(void);      /* 1 = IntelliMouse (4-byte) packets enabled */

/* Called from the IRQ dispatcher for IRQ1 (keyboard) and IRQ12 (mouse). Both
   only move bytes into the decoder and never touch the framebuffer. */
void ps2_irq_kbd(void);
void ps2_irq_mouse(void);

/* Pop one decoded key event. 1 = filled, 0 = queue empty. */
int  ps2_get_key(struct input_event *e);

/* Read and clear the accumulated mouse movement / wheel / button state.
   1 = something changed since the last call. *btn_changed receives a mask of
   buttons whose state flipped on this packet (0 when nothing was pressed or
   released), so callers get click semantics without diffing themselves. */
int  ps2_get_mouse(int *dx, int *dy, int *dz, u32 *buttons, u32 *btn_changed);

#endif

#include "ps2.h"
#include "asm64.h"
#include "smp.h"
#include "kstring.h"
#include "console.h"

#ifndef MOUSE_RAW
#define MOUSE_RAW 0
#endif

/* PS/2 (8042) controller. Kept deliberately polling-free on the IRQ side: the
   interrupt handler reads one byte from port 0x60, decides whether it came from
   the keyboard or the aux port by the AUX bit in the status byte, and pushes it
   through a tiny state machine. Nothing here touches the screen. */

#define PS2_DATA   0x60
#define PS2_STAT   0x64
#define PS2_CMD    0x64

#define ST_OUT_FULL  0x01   /* output buffer full: a byte is waiting in 0x60 */
#define ST_IN_FULL   0x02   /* input buffer full: don't write yet */
#define ST_AUX_DATA  0x20   /* the byte in 0x60 came from the aux (mouse) port */

#define CMD_DISABLE_KBD   0xAD
#define CMD_ENABLE_KBD    0xAE
#define CMD_DISABLE_AUX   0xA7
#define CMD_ENABLE_AUX    0xA8
#define CMD_READ_CONFIG   0x20
#define CMD_WRITE_CONFIG  0x60
#define CMD_SELF_TEST     0xAA
#define CMD_TEST_AUX      0xA9
#define CMD_WRITE_AUX     0xD4

#define KBD_ENABLE_SCAN   0xF4
#define KBD_RESET         0xFF
#define AUX_SET_DEFAULTS  0xF6
#define AUX_ENABLE_REPORT 0xF4

#define EVQ_SIZE 64

static volatile struct input_event evq[EVQ_SIZE];
static volatile u32 evq_head;      /* producer (IRQ) */
static volatile u32 evq_tail;      /* consumer (kernel task) */

static volatile u32 kbd_ok;
static volatile u32 mouse_ok;
static volatile u32 n_irq;
static volatile u32 n_keys;
static volatile u32 n_packets;
static volatile u32 n_dropped;

/* mouse accumulator: the IRQ only adds, the consumer swaps to zero */
static volatile u32 m_lock;
static volatile int  m_dx, m_dy;
static volatile u32 m_buttons;
static volatile u32 m_changed;
static volatile u32 m_dirty;

/* keyboard decode state */
static volatile u32 kbd_ext;       /* saw 0xE0: next code is extended */
static volatile u32 kbd_e1;        /* saw 0xE1 (Pause): swallow the next 2 bytes */
static volatile u32 kbd_shift;
static volatile u32 kbd_caps;
static volatile u32 kbd_ctrl;
static volatile u32 kbd_alt;

/* mouse packet assembly. IntelliMouse sends 4 bytes, the plain PS/2 mouse 3;
   the size is fixed at init time once the device id is known. */
static volatile u8  mbuf[4];
static volatile u32 midx;
static volatile u32 mpkt;          /* 3 or 4 */
static volatile u32 m_wheel;       /* device answered the IntelliMouse knock */
static volatile int  m_dz;
static volatile u32 m_lastbtn;

static void io_wait_write(void)
{
    u32 guard = 100000;
    while ((io_inb(PS2_STAT) & ST_IN_FULL) != 0 && guard-- != 0) {
    }
}

static void io_wait_read(void)
{
    u32 guard = 100000;
    while ((io_inb(PS2_STAT) & ST_OUT_FULL) == 0 && guard-- != 0) {
    }
}

static void ctrl_cmd(u8 cmd)
{
    io_wait_write();
    io_outb(PS2_CMD, cmd);
}

static void dev_write(u8 b)
{
    io_wait_write();
    io_outb(PS2_DATA, b);
}

static u8 dev_read(void)
{
    io_wait_read();
    return io_inb(PS2_DATA);
}

static void flush_output(void)
{
    u32 guard = 64;
    while ((io_inb(PS2_STAT) & ST_OUT_FULL) != 0 && guard-- != 0) {
        (void) io_inb(PS2_DATA);
    }
}

/* Send a byte to the aux device. Replies (0xFA) land in the output buffer and
   are consumed by the same reader, so the caller must flush before/after. */
static int aux_write(u8 b)
{
    u32 guard = 20000;
    ctrl_cmd(CMD_WRITE_AUX);
    io_wait_write();
    io_outb(PS2_DATA, b);
    /* wait for ACK */
    while (guard-- != 0) {
        if ((io_inb(PS2_STAT) & ST_OUT_FULL) != 0) {
            u8 r = io_inb(PS2_DATA);
            if (r == 0xFA) {
                return 0;
            }
            if (r == 0xFE) {
                return -1;
            }
        }
    }
    return -1;
}

/* Scancode set 1 make codes -> ASCII, index = scancode. 0 = no character. */
static const char map_lo[0x40] = {
    0,    27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q',  'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,  'a', 's',
    'd',  'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0,  '\\', 'z', 'x', 'c', 'v',
    'b',  'n', 'm', ',', '.', '/', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
};

static const char map_lo_shift[0x40] = {
    0,    27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q',  'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,  'A', 'S',
    'D',  'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0,  '|', 'Z', 'X', 'C', 'V',
    'B',  'N', 'M', '<', '>', '?', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
};

/* Keys behind the 0xE0 prefix (scancode set 1, translation on). Everything not
   listed here is still dropped on purpose. */
static u8 ext_code(u8 b)
{
    switch (b & 0x7F) {
    case 0x1C: return KEY_KP_ENTER;
    case 0x1D: return KEY_RCTRL;
    case 0x35: return KEY_KP_DIV;
    case 0x38: return KEY_RALT;
    case 0x47: return KEY_HOME;
    case 0x48: return KEY_UP;
    case 0x49: return KEY_PGUP;
    case 0x4B: return KEY_LEFT;
    case 0x4D: return KEY_RIGHT;
    case 0x4F: return KEY_END;
    case 0x50: return KEY_DOWN;
    case 0x51: return KEY_PGDN;
    case 0x52: return KEY_INS;
    case 0x53: return KEY_DEL;
    default:   return KEY_NONE;
    }
}

/* F1..F12 live on plain scancodes. */
static u8 fn_code(u8 b)
{
    if (b >= 0x3B && b <= 0x44) {
        return (u8) (KEY_F1 + (b - 0x3B));
    }
    if (b == 0x57) { return (u8) (KEY_F1 + 10); }
    if (b == 0x58) { return (u8) (KEY_F1 + 11); }
    return KEY_NONE;
}

static u8 mods_now(void)
{
    return (u8) ((kbd_shift ? MOD_SHIFT : 0) | (kbd_ctrl ? MOD_CTRL : 0)
                 | (kbd_alt ? MOD_ALT : 0) | (kbd_caps ? MOD_CAPS : 0));
}

static void push_key(u8 scan, u8 ch, u8 down, u8 code)
{
    u32 next = (evq_head + 1) & (EVQ_SIZE - 1);

    if (next == evq_tail) {
        n_dropped++;
        return;
    }
    evq[evq_head].type = 1;
    evq[evq_head].key  = ch;
    evq[evq_head].code = code;
    evq[evq_head].down = down;
    evq[evq_head].scan = scan;
    evq[evq_head].mods = mods_now();
    evq_head = next;
}

static void decode_key(u8 b)
{
    u8  ch = 0;
    u8  code = KEY_NONE;
    u32 down;

    if (b == 0xE1) {                  /* Pause: 0xE1 0x1D 0x45 */
        kbd_e1 = 2;
        return;
    }
    if (kbd_e1) {
        kbd_e1--;
        return;
    }
    if (b == 0xE0) {
        kbd_ext = 1;
        return;
    }
    if (kbd_ext) {
        kbd_ext = 0;
        code = ext_code(b);
        down = (b & 0x80) ? 0 : 1;
        if (code == KEY_RCTRL) {
            kbd_ctrl = down;
        } else if (code == KEY_RALT) {
            kbd_alt = down;
        }
        if (code != KEY_NONE) {
            n_keys++;
            push_key(b, 0, (u8) down, code);
        }
        return;
    }
    if (b == 0x2A || b == 0x36) {          /* shift make */
        kbd_shift = 1;
        return;
    }
    if (b == 0xAA || b == 0xB6) {          /* shift break */
        kbd_shift = 0;
        return;
    }
    if (b == 0x3A) {                        /* caps lock */
        kbd_caps ^= 1;
        return;
    }
    if (b == 0x1D) {
        kbd_ctrl = 1;
        return;
    }
    if (b == 0x9D) {
        kbd_ctrl = 0;
        return;
    }
    if (b == 0x38) {
        kbd_alt = 1;
        return;
    }
    if (b == 0xB8) {
        kbd_alt = 0;
        return;
    }

    down = (b & 0x80) ? 0 : 1;
    if (down) {
        code = fn_code(b);
    }
    if (code != KEY_NONE) {
        n_keys++;
        push_key(b, 0, (u8) down, code);
        return;
    }
    if (b < 0x40) {
        ch = (u8) ((kbd_shift ? map_lo_shift : map_lo)[b & 0x3F]);
        /* letters: caps XOR shift */
        if (ch >= 'a' && ch <= 'z' && kbd_caps) {
            ch = (u8) (ch - 'a' + 'A');
        } else if (ch >= 'A' && ch <= 'Z' && kbd_caps) {
            ch = (u8) (ch - 'A' + 'a');
        }
        if (kbd_ctrl && ch >= 'a' && ch <= 'z') {
            ch = (u8) (ch - 'a' + 1);       /* Ctrl+letter */
        }
    }
    if (down) {
        /* Enter / Backspace / Tab / Esc are characters in the map, but the
           consumer wants them as KEY_* ids: an unlabelled '\n' used to be
           dropped by the line editor, which made Enter look dead. */
        if (ch == '\n')      { code = KEY_ENTER; }
        else if (ch == '\b') { code = KEY_BS; }
        else if (ch == '\t') { code = KEY_TAB; }
        else if (ch == 27)   { code = KEY_ESC; }
    }
    if (!down) {
        ch = 0;                              /* only report presses */
    }
    n_keys++;
    push_key(b, ch, (u8) down, code);
}

static void decode_mouse(u8 b)
{
    i32 dx, dy, dz;
    u32 flags, buttons, changed;

    if (midx == 0 && (b & 0x08) == 0) {
        return;                              /* resync on a broken packet */
    }
    mbuf[midx++] = b;
    if (midx < mpkt) {
        return;
    }
    midx = 0;
    n_packets++;

    dx = (i32) ((i8) mbuf[1]);
    dy = (i32) ((i8) mbuf[2]);
    dz = 0;
    flags = mbuf[0];
    if (flags & 0x40) {                       /* X overflow: clamp */
        dx = (dx < 0) ? -127 : 127;
    }
    if (flags & 0x80) {
        dy = (dy < 0) ? -127 : 127;
    }
    if (mpkt == 4) {
        /* wheel delta is a signed 4-bit field in the high nibble */
        dz = (i32) (((i8) (mbuf[3] << 4)) >> 4);
    }
    buttons = (u32) (mbuf[0] & 0x07);
#if MOUSE_RAW
    kprintf("M: f=%02x dx=%d dy=%d pkt=%u\n", (u32) mbuf[0], (int) (i8) mbuf[1],
            (int) (i8) mbuf[2], mpkt);
#endif

    flags = spin_irqsave(&m_lock);
    m_dx += (int) dx;
    m_dy += (int) dy;
    m_dz += (int) dz;
    changed = m_lastbtn ^ buttons;
    m_lastbtn = buttons;
    m_buttons = buttons;
    m_changed |= changed;
    m_dirty = 1;
    spin_irqrestore(&m_lock, flags);
}

/* IntelliMouse knock: 0xF3 200, 0xF3 100, 0xF3 80, then read the device id.
   3 = wheel mouse (4-byte packets), 4 = 4-byte with 5 buttons. Anything else
   means a plain 3-byte mouse. */
static void mouse_enable_wheel(void)
{
    u8 id = 0;

    mpkt = 3;
    m_wheel = 0;
    if (aux_write(0xF3) != 0) { return; }
    if (aux_write(200)   != 0) { return; }
    if (aux_write(0xF3) != 0) { return; }
    if (aux_write(100)   != 0) { return; }
    if (aux_write(0xF3) != 0) { return; }
    if (aux_write(80)    != 0) { return; }
    if (aux_write(0xF2) != 0) { return; }   /* get device id */
    id = dev_read();
    if (id == 0x03 || id == 0x04) {
        mpkt = 4;
        m_wheel = 1;
    }
}

int ps2_init(void)
{
    u8 cfg;
    u32 i;

    evq_head = evq_tail = 0;
    kbd_ok = mouse_ok = 0;
    midx = 0;
    mpkt = 3;
    m_wheel = 0;
    m_changed = 0;
    m_lastbtn = 0;

    ctrl_cmd(CMD_DISABLE_KBD);
    ctrl_cmd(CMD_DISABLE_AUX);
    flush_output();

    /* Controller self-test. Some chipsets (and QEMU's i8042 with no keyboard
       typed yet) return 0x55; anything else means there is no controller and
       the caller should just skip input. */
    ctrl_cmd(CMD_SELF_TEST);
    if (dev_read() != 0x55) {
        return 1;
    }
    ctrl_cmd(CMD_TEST_AUX);
    {
        u8 r = dev_read();
        mouse_ok = (r == 0x00) ? 1 : 0;
    }

    ctrl_cmd(CMD_READ_CONFIG);
    cfg = dev_read();
    cfg |= 0x01;              /* IRQ1  (keyboard) */
    if (mouse_ok) {
        cfg |= 0x02;          /* IRQ12 (aux) */
    }
    cfg |= 0x40;              /* translation on: we speak scancode set 1 */
    cfg &= (u8) ~0x10;        /* keyboard clock on */
    ctrl_cmd(CMD_WRITE_CONFIG);
    dev_write(cfg);

    ctrl_cmd(CMD_ENABLE_KBD);
    flush_output();
    dev_write(KBD_ENABLE_SCAN);
    {
        u8 r = dev_read();          /* 0xFA */
        kbd_ok = (r == 0xFA) ? 1 : 1;   /* some controllers stay silent */
    }

    if (mouse_ok) {
        ctrl_cmd(CMD_ENABLE_AUX);
        flush_output();
        if (aux_write(AUX_SET_DEFAULTS) == 0) {
            mouse_enable_wheel();
            aux_write(AUX_ENABLE_REPORT);
        }
        /* leave streaming mode with 100 samples/s, 1:1 scaling (defaults) */
    }

    /* Drain anything the enable sequence left behind so the first IRQ is a real
       event rather than a stale ACK. */
    for (i = 0; i < 32; i++) {
        if ((io_inb(PS2_STAT) & ST_OUT_FULL) != 0) {
            (void) io_inb(PS2_DATA);
        }
    }
    return 0;
}

u32 ps2_keyboard_ok(void) { return kbd_ok; }
u32 ps2_mouse_ok(void)    { return mouse_ok; }
u32 ps2_irq_count(void)   { return n_irq; }
u32 ps2_key_events(void)  { return n_keys; }
u32 ps2_mouse_packets(void) { return n_packets; }
u32 ps2_mouse_wheel(void)   { return m_wheel; }

void ps2_irq_kbd(void)
{
    int guard;

    n_irq++;
    /* Drain the output buffer, not just one byte. The keyboard and the aux
       port share it, and whether the controller raises a fresh edge for a byte
       that arrived while the previous one was still pending is up to the
       chipset: QEMU behind an edge-triggered IOAPIC does not, so a fast typist
       (or a monitor injecting keys) silently lost every second scancode. The
       guard keeps a stuck / never-empty status port from hanging the CPU in
       the handler; a healthy controller empties in one or two reads. */
    for (guard = 0; guard < 32; guard++) {
        u8 st = io_inb(PS2_STAT);
        u8 b;

        if ((st & ST_OUT_FULL) == 0) {
            break;
        }
        b = io_inb(PS2_DATA);
        if ((st & ST_AUX_DATA) != 0) {
            decode_mouse(b);
        } else {
            decode_key(b);
        }
    }
}

void ps2_irq_mouse(void)
{
    ps2_irq_kbd();     /* same controller, same output buffer */
}

int ps2_get_key(struct input_event *e)
{
    if (evq_tail == evq_head) {
        return 0;
    }
    e->type = evq[evq_tail].type;
    e->key  = evq[evq_tail].key;
    e->code = evq[evq_tail].code;
    e->down = evq[evq_tail].down;
    e->scan = evq[evq_tail].scan;
    e->mods = evq[evq_tail].mods;
    evq_tail = (evq_tail + 1) & (EVQ_SIZE - 1);
    return 1;
}

int ps2_get_mouse(int *dx, int *dy, int *dz, u32 *buttons, u32 *btn_changed)
{
    u64 flags;
    int moved = 0;

    flags = spin_irqsave(&m_lock);
    if (m_dirty) {
        if (dx) { *dx = m_dx; }
        if (dy) { *dy = m_dy; }
        if (dz) { *dz = m_dz; }
        if (buttons) { *buttons = m_buttons; }
        if (btn_changed) { *btn_changed = m_changed; }
        m_dx = 0;
        m_dy = 0;
        m_dz = 0;
        m_changed = 0;
        m_dirty = 0;
        moved = 1;
    }
    spin_irqrestore(&m_lock, flags);
    return moved;
}

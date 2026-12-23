#include "lineedit.h"
#include "vga.h"

/* One line at a time. LE_MAX is deliberately below the narrowest console width
   (80 columns in VGA text mode) so a line never wraps: once a line wraps, the
   "go back to the start and repaint" trick would repaint the wrong row. */
#define LE_MAX      72
#define LE_HIST     8

static char buf[LE_MAX];
static char hist[LE_HIST][LE_MAX];
static int  len;
static int  pos;
static int  drawn;             /* how many cells the current line occupies */
static u32  active;            /* a line is open */
static u32  hist_n;            /* entries stored */
static u32  hist_at;           /* 0 = typing, 1..hist_n = recalled entry */
static u32  n_lines;
static u32  n_edits;
static u32  n_recalls;

static int slen(const char *s)
{
    int n = 0;
    while (s[n] != 0) { n++; }
    return n;
}

static void scopy(char *dst, const char *src, int max)
{
    int i = 0;
    while (src[i] != 0 && i < max - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

static void park(void)
{
    int x, y;

    vga_getpos(&x, &y);
    vga_gotoxy(pos, y);
}

static void open_line(void)
{
    int x, y;

    if (active) {
        return;
    }
    vga_getpos(&x, &y);
    if (x != 0) {
        vga_putc('\n');           /* always start a line at column 0 */
    }
    len = pos = drawn = 0;
    active = 1;
    hist_at = 0;
}

/* Repaint the whole line and park the cursor where the user expects it. The row
   is read live from the console: any scroll between keystrokes moves the line
   *and* the cursor together, so caching a row number here would repaint the
   wrong line (that bug painted the first line at row 0). */
static void repaint(void)
{
    int i, x, y;

    vga_getpos(&x, &y);
    vga_gotoxy(0, y);
    for (i = 0; i < len; i++) {
        vga_putc(buf[i]);
    }
    for (; i < drawn; i++) {
        vga_putc(' ');
    }
    if (len > drawn) {
        drawn = len;
    }
    vga_gotoxy(pos, y);
}

static void insert_ch(char c)
{
    int i;

    if (len >= LE_MAX) {
        return;
    }
    for (i = len; i > pos; i--) {
        buf[i] = buf[i - 1];
    }
    buf[pos] = c;
    len++;
    pos++;
    repaint();
    n_edits++;
}

static void delete_at(int at)
{
    int i;

    if (at < 0 || at >= len) {
        return;
    }
    for (i = at; i < len - 1; i++) {
        buf[i] = buf[i + 1];
    }
    len--;
    repaint();
    n_edits++;
}

static void push_history(void)
{
    if (len == 0) {
        return;
    }
    /* rotate: drop the oldest when full so the newest 8 survive */
    if (hist_n == LE_HIST) {
        int i;
        for (i = 1; i < LE_HIST; i++) {
            scopy(hist[i - 1], hist[i], LE_MAX);
        }
        hist_n--;
    }
    buf[len] = 0;
    scopy(hist[hist_n], buf, LE_MAX);
    hist_n++;
}

static void recall(int dir)
{
    if (hist_n == 0) {
        return;
    }
    if (dir < 0) {                       /* up: older */
        if (hist_at < hist_n) {
            hist_at++;
        }
    } else {                             /* down: newer, 0 = empty line */
        if (hist_at > 0) {
            hist_at--;
        }
    }
    if (hist_at == 0) {
        len = pos = 0;
        buf[0] = 0;
    } else {
        scopy(buf, hist[hist_n - hist_at], LE_MAX);
        len = slen(buf);
        pos = len;
    }
    repaint();
    n_recalls++;
}

void le_reset(void)
{
    len = pos = drawn = 0;
    active = 0;
    hist_n = hist_at = 0;
}

void le_feed(const struct input_event *e)
{
    if (!e->down) {
        return;
    }

    switch (e->code) {
    case KEY_ENTER:
    case KEY_KP_ENTER:
        if (!active) {
            vga_putc('\n');
            break;
        }
        vga_putc('\n');
        push_history();
        buf[len] = 0;
        n_lines++;
        active = 0;
        drawn = len = pos = 0;
        break;

    case KEY_BS:
        open_line();
        if (pos > 0) {
            pos--;
            delete_at(pos);
        }
        break;

    case KEY_DEL:
        open_line();
        delete_at(pos);
        break;

    case KEY_LEFT:
        open_line();
        if (pos > 0) {
            pos--;
            park();
        }
        break;

    case KEY_RIGHT:
        open_line();
        if (pos < len) {
            pos++;
            park();
        }
        break;

    case KEY_HOME:
        open_line();
        pos = 0;
        park();
        break;

    case KEY_END:
        open_line();
        pos = len;
        park();
        break;

    case KEY_UP:
        open_line();
        recall(-1);
        break;

    case KEY_DOWN:
        open_line();
        recall(1);
        break;

    case KEY_TAB:
        open_line();
        {
            int stop = (pos + 4) & ~3;
            while (pos < stop && len < LE_MAX) {
                insert_ch(' ');
            }
        }
        break;

    default:
        if (e->key >= 0x20) {
            open_line();
            insert_ch((char) e->key);
        }
        break;
    }
}

u32 le_lines(void)
{
    return n_lines;
}

const char *le_last_line(void)
{
    if (hist_n == 0) {
        return "";
    }
    return hist[hist_n - 1];
}

void le_stats(u32 *lines, u32 *edits, u32 *recalls)
{
    if (lines) { *lines = n_lines; }
    if (edits) { *edits = n_edits; }
    if (recalls) { *recalls = n_recalls; }
}

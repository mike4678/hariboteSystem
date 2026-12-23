/*
 * note.c - Notepad (built-in internal app, ledger #64).
 * Multi-line text editor: new / open / save NOTES.TXT.
 * Rendering and input follow the same task-fifo pattern as winmine.c.
 */

#include "bootpack.h"
#include "string.h"
#include <stdio.h>

#define NT_W     420
#define NT_H     320
#define NT_COLS  44
#define NT_LINES 16
#define NT_MAX   4096
#define NOTE_FILE "NOTES.TXT"

#define TITLE          "\xBC\xC7\xCA\xC2\xB1\xBE"
#define BTN_NEW        "\xD0\xC2\xBD\xA8"
#define BTN_OPEN       "\xB4\xF2\xBF\xAA"
#define BTN_SAVE       "\xB1\xA3\xB4\xE6"
#define T_OPEN         "\xB4\xF2\xBF\xAA\xCE\xC4\xBC\xFE"
#define T_SAVE         "\xB1\xA3\xB4\xE6\xCE\xAA\xCE\xF3"
#define STATUS_NEW     "\xD0\xC2\xBD\xA8"
#define STATUS_SAVED   "\xD2\xD1\xB1\xA3\xB4\xE6"
#define STATUS_NOFILE  "\xCE\xB4\xD5\xD2\xB5\xBD\xCE\xC4\xBC\xFE"
#define STATUS_FAIL    "\xB1\xA3\xB4\xE6\xCA\xA7\xB0\xDC"
#define STATUS_BUSY    "\xB1\xA3\xB4\xE6\xD6\xD0"	/* 保存中 */
#define CHARS          "\xD7\xD6\xB7\xFB\xCA\xFD"

static char nt_text[NT_MAX];
static int nt_len = 0;
static int nt_cur = 0;
static int nt_dlg = 0;	/* 1: 文件对话框已打开，等待写回结果 */
static char nt_status[40];

static void nt_set_status(const char *s)
{
    strncpy(nt_status, s, 39);
    nt_status[39] = 0;
    return;
}

static void nt_insert(char ch)
{
    if (nt_len >= NT_MAX - 1) { return; }
    memmove(nt_text + nt_cur + 1, nt_text + nt_cur, nt_len - nt_cur);
    nt_text[nt_cur] = ch;
    nt_cur++;
    nt_len++;
    nt_text[nt_len] = 0;
    return;
}

static void nt_backspace(void)
{
    if (nt_cur <= 0) { return; }
    memmove(nt_text + nt_cur - 1, nt_text + nt_cur, nt_len - nt_cur);
    nt_len--;
    nt_cur--;
    nt_text[nt_len] = 0;
    return;
}

static void nt_delete(void)
{
    if (nt_cur >= nt_len) { return; }
    memmove(nt_text + nt_cur, nt_text + nt_cur + 1, nt_len - nt_cur - 1);
    nt_len--;
    nt_text[nt_len] = 0;
    return;
}

static void nt_new(void)
{
    nt_len = 0;
    nt_cur = 0;
    nt_text[0] = 0;
    nt_set_status(STATUS_NEW);
    return;
}

static void nt_caret_pos(int idx, int *line, int *col)
{
    int i, l = 0, c = 0;
    for (i = 0; i < idx; i++) {
        if (nt_text[i] == '\n') { l++; c = 0; continue; }
        c++;
        if (c >= NT_COLS) { l++; c = 0; }
    }
    *line = l;
    *col = c;
    return;
}

static void nt_draw(struct SHEET *sht)
{
    unsigned char *buf = sht->buf;
    int W = sht->bxsize, H = sht->bysize;
    int i, line, col, x, y, run, b;
    char tmp[NT_COLS + 1];
    char s[48];
    static const char *btns[3] = { BTN_NEW, BTN_OPEN, BTN_SAVE };
    int bx[3] = { 10, 80, 150 };

    boxfill8(buf, W, COL8_c6c6c6, 0, 0, W - 1, 24);

    for (b = 0; b < 3; b++) {
        boxfill8(buf, W, COL8_c6c6c6, bx[b], 4, bx[b] + 60, 20);
        boxfill8(buf, W, COL8_ffffff, bx[b], 4, bx[b] + 60, 4);
        boxfill8(buf, W, COL8_ffffff, bx[b], 4, bx[b], 20);
        boxfill8(buf, W, COL8_848484, bx[b] + 1, 19, bx[b] + 59, 19);
        boxfill8(buf, W, COL8_848484, bx[b] + 59, 5, bx[b] + 59, 19);
        putcn8_asc(buf, W, bx[b] + 12, 8, COL8_000000, (char *)btns[b]);
    }

    sprintf(s, "%s: %d", CHARS, nt_len);
    putcn8_asc(buf, W, W - 130, 8, COL8_000000, s);

    boxfill8(buf, W, COL8_ffffff, 8, 28, W - 9, H - 30);

    line = 0;
    col = 0;
    run = 0;
    for (i = 0; i <= nt_len; i++) {
        char ch = (i < nt_len) ? nt_text[i] : '\n';
        if (ch == '\n' || col >= NT_COLS) {
            tmp[run] = 0;
            if (line < NT_LINES) {
                y = 30 + line * 16;
                x = 12;
                putcn8_asc(buf, W, x, y, COL8_000000, tmp);
            }
            line++;
            col = 0;
            run = 0;
            if (ch == '\n') { continue; }
        }
        if (i < nt_len) { tmp[run++] = ch; col++; }
    }

    nt_caret_pos(nt_cur, &line, &col);
    if (line < NT_LINES) {
        x = 12 + col * 8;
        y = 30 + line * 16;
        boxfill8(buf, W, COL8_000000, x, y, x, y + 13);
    }

    sheet_refresh(sht, 0, 0, W, H - 1);
    return;
}

static void nt_task(struct SHEET *sht, int dummy, char *arg)
{
    struct TASK *task = task_now();
    int msg, x, y, c, b;
    int bx[3] = { 10, 80, 150 };

    (void)dummy;
    (void)arg;
    task->cons = 0;

    nt_set_status(STATUS_NEW);
    nt_draw(sht);

    for (;;) {
        io_cli();
        if (fifo32_status(&task->fifo) == 0) {
            task_sleep(task);
            io_sti();
        } else {
            msg = fifo32_get(&task->fifo);
            io_sti();
            /* 轮询文件对话框结果：写回成功才置“已保存”，取消/失败不冒充已保存 */
            if (nt_dlg) {
                int r = fd_get_result();
                if (r != -1) {
                    nt_dlg = 0;
                    nt_set_status(r == 1 ? STATUS_SAVED : STATUS_NEW);
                    nt_draw(sht);
                }
            }
            if (msg == MSG_CLICK) {
                io_cli();
                x = fifo32_get(&task->fifo);
                y = fifo32_get(&task->fifo);
                io_sti();
                for (b = 0; b < 3; b++) {
                    if (x >= bx[b] && x < bx[b] + 60 && y >= 4 && y < 21) {
                        if (b == 0) {
                            nt_new();
                        } else if (b == 1) {
                            ui_open_filedlg(0, nt_text, NT_MAX, &nt_len, T_OPEN);
                            nt_cur = nt_len;
                            nt_dlg = 1;
                            nt_set_status(STATUS_NEW);
                        } else {
                            ui_open_filedlg(1, nt_text, NT_MAX, &nt_len, T_SAVE);
                            nt_dlg = 1;
                            nt_set_status(STATUS_BUSY);
                        }
                        nt_draw(sht);
                        break;
                    }
                }
            } else if (256 <= msg && msg <= 511) {
                c = msg - 256;
                if (c == 0x0e) { nt_backspace(); nt_draw(sht); }
                else if (c == 0x1c) { nt_insert('\n'); nt_draw(sht); }
                else if (c == 0x53) { nt_delete(); nt_draw(sht); }
                else if (c == 0x4b) { if (nt_cur > 0) { nt_cur--; } nt_draw(sht); }
                else if (c == 0x4d) { if (nt_cur < nt_len) { nt_cur++; } nt_draw(sht); }
                else if (c == 0x47) { nt_cur = 0; nt_draw(sht); }
                else if (c == 0x4f) { nt_cur = nt_len; nt_draw(sht); }
                else if (0x20 <= c && c <= 0x7e) { nt_insert((char) c); nt_draw(sht); }
            } else if (msg == MSG_CLOSE) {
                gui_close_self(sht);
            }
        }
    }
}

void ui_open_note(void)
{
    struct TASK *task;
    gui_open((int) &nt_task, TITLE, NT_W, NT_H, 0, 0, &task);
    return;
}

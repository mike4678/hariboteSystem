/*
 * calc.c - Calculator (built-in internal app, ledger P2).
 * Integer four-function calculator: digits, + - * /, =, C, +/-, backspace.
 * Rendering and input follow the same task-fifo pattern as note.c / winmine.c.
 */

#include "bootpack.h"
#include <stdio.h>
#include <string.h>

#define CC_W     240
#define CC_H     300
#define CC_MX    12
#define CC_BW    52
#define CC_BH    38
#define CC_GAP   6

#define TITLE        "\xBC\xC6\xCB\xE3\xC6\xF7"
#define LBL_NEG      "\xA1\xC0"
#define LBL_DIV      "\xA1\xC2"
#define LBL_MUL      "\xA1\xC1"
#define LBL_BACK     "\x3C\x2D"

enum { B_DIG, B_OP, B_EQ, B_CLR, B_NEG, B_BACK, B_DOT };

struct CC_B {
    const char *lab;
    int type;
    int r, c, span;
};

static const struct CC_B cc_btns[] = {
    { "C",  B_CLR, 0, 0, 1 },
    { LBL_NEG, B_NEG, 0, 1, 1 },
    { LBL_DIV, B_OP,  0, 2, 1 },
    { LBL_MUL, B_OP,  0, 3, 1 },
    { "7",  B_DIG, 1, 0, 1 },
    { "8",  B_DIG, 1, 1, 1 },
    { "9",  B_DIG, 1, 2, 1 },
    { "-",  B_OP,  1, 3, 1 },
    { "4",  B_DIG, 2, 0, 1 },
    { "5",  B_DIG, 2, 1, 1 },
    { "6",  B_DIG, 2, 2, 1 },
    { "+",  B_OP,  2, 3, 1 },
    { "1",  B_DIG, 3, 0, 1 },
    { "2",  B_DIG, 3, 1, 1 },
    { "3",  B_DIG, 3, 2, 1 },
    { "=",  B_EQ,  3, 3, 1 },
    { "0",  B_DIG, 4, 0, 2 },
    { ".",  B_DOT, 4, 2, 1 },
    { LBL_BACK, B_BACK, 4, 3, 1 },
};
#define CC_NB (sizeof(cc_btns) / sizeof(cc_btns[0]))

static char cc_entry[24];
static int cc_acc;
static int cc_pending;	/* 0 none / 1 + / 2 - / 3 * / 4 / */
static int cc_new;

static int cc_parse(void)
{
    int v = 0, i = 0, neg = 0;
    if (cc_entry[0] == '-') { neg = 1; i = 1; }
    while (cc_entry[i] != 0) {
        /* 只认数字，跳过 '.' 等占位字符，避免非数字位污染累加值 */
        if (cc_entry[i] >= '0' && cc_entry[i] <= '9') {
            v = v * 10 + (cc_entry[i] - '0');
        }
        i++;
    }
    return neg ? -v : v;
}

static int cc_exec(int a, int op, int b)
{
    switch (op) {
    case 1: return a + b;
    case 2: return a - b;
    case 3: return a * b;
    case 4: return b == 0 ? 0 : a / b;
    }
    return a;
}

static void cc_digit(int d)
{
    if (cc_new) { cc_entry[0] = 0; cc_new = 0; }
    if (strlen(cc_entry) >= 22) { return; }
    {
        int n = (int) strlen(cc_entry);
        cc_entry[n] = (char)('0' + d);
        cc_entry[n + 1] = 0;
    }
    return;
}

static void cc_dot(void)
{
    int n;
    if (cc_new) { cc_entry[0] = 0; cc_new = 0; }
    {
        int k;
        for (k = 0; cc_entry[k] != 0; k++) { if (cc_entry[k] == '.') { return; } }
    }
    n = (int) strlen(cc_entry);
    cc_entry[n] = '.';
    cc_entry[n + 1] = 0;
    return;
}

static void cc_op(int op)
{
    int cur = cc_parse();
    if (cc_pending != 0 && cc_new == 0) {
        cc_acc = cc_exec(cc_acc, cc_pending, cur);
    } else {
        cc_acc = cur;
    }
    cc_pending = op;
    cc_new = 1;
    sprintf(cc_entry, "%d", cc_acc);
    return;
}

static void cc_eq(void)
{
    int cur, r;
    if (cc_pending == 0) { return; }
    cur = cc_parse();
    r = cc_exec(cc_acc, cc_pending, cur);
    cc_acc = r;
    cc_pending = 0;
    cc_new = 1;
    sprintf(cc_entry, "%d", r);
    return;
}

static void cc_neg(void)
{
    int n = (int) strlen(cc_entry);
    if (cc_entry[0] == '-' && n == 1) { cc_entry[0] = '0'; return; }
    memmove(cc_entry + 1, cc_entry, n + 1);
    cc_entry[0] = '-';
    return;
}

static void cc_back(void)
{
    int n = (int) strlen(cc_entry);
    if (n <= 1) { cc_entry[0] = '0'; cc_entry[1] = 0; return; }
    cc_entry[n - 1] = 0;
    return;
}

static void cc_clear(void)
{
    cc_entry[0] = '0';
    cc_entry[1] = 0;
    cc_acc = 0;
    cc_pending = 0;
    cc_new = 1;
    return;
}

static void cc_geom(const struct CC_B *b, int *x, int *y, int *w)
{
    *x = CC_MX + b->c * (CC_BW + CC_GAP);
    *y = 70 + b->r * (CC_BH + CC_GAP);
    *w = (b->span == 2) ? (2 * CC_BW + CC_GAP) : CC_BW;
    return;
}

static void cc_draw(struct SHEET *sht)
{
    unsigned char *buf = sht->buf;
    int W = sht->bxsize, H = sht->bysize;
    int i, x, y, w, tx, tl;

    /* 背景从标题栏条带下方开始填充：DWM 模式下标题栏由 dwm.exe 画进同一表面，
       整窗填充会把渐变/图标/按钮一起盖掉（缺陷 #12），故 y=0..21 保留给 chrome。 */
    boxfill8(buf, W, COL8_c6c6c6, 0, 24, W - 1, H - 1);

    /* readout */
    boxfill8(buf, W, COL8_000000, 12, 28, W - 13, 60);
    tl = (int) strlen(cc_entry);
    tx = W - 20 - tl * 8;
    if (tx < 16) { tx = 16; }
    putcn8_asc(buf, W, tx, 40, COL8_ffffff, cc_entry);

    for (i = 0; i < CC_NB; i++) {
        const struct CC_B *b = &cc_btns[i];
        cc_geom(b, &x, &y, &w);
        boxfill8(buf, W, COL8_c6c6c6, x, y, x + w - 1, y + CC_BH - 1);
        boxfill8(buf, W, COL8_ffffff, x, y, x + w - 1, y);
        boxfill8(buf, W, COL8_ffffff, x, y, x, y + CC_BH - 1);
        boxfill8(buf, W, COL8_848484, x + 1, y + CC_BH - 2, x + w - 2, y + CC_BH - 2);
        boxfill8(buf, W, COL8_848484, x + w - 2, y + 1, x + w - 2, y + CC_BH - 2);
        putcn8_asc(buf, W, x + w / 2 - 6, y + 11, COL8_000000, (char *) b->lab);
    }

    sheet_refresh(sht, 0, 0, W, H - 1);
    return;
}

static void cc_activate(int type, const char *lab)
{
    switch (type) {
    case B_DIG:
        cc_digit(lab[0] - '0');
        break;
    case B_DOT:
        cc_dot();
        break;
    case B_OP:
        if (lab[0] == '+') { cc_op(1); }
        else if (lab[0] == '-') { cc_op(2); }
        else if (lab[0] == '*' || lab[0] == '\xD7') { cc_op(3); }
        else { cc_op(4); }
        break;
    case B_EQ:
        cc_eq();
        break;
    case B_CLR:
        cc_clear();
        break;
    case B_NEG:
        cc_neg();
        break;
    case B_BACK:
        cc_back();
        break;
    }
    return;
}

static void cc_task(struct SHEET *sht, int dummy, char *arg)
{
    struct TASK *task = task_now();
    int msg, x, y, i;

    (void)dummy;
    (void)arg;
    task->cons = 0;

    cc_clear();
    cc_draw(sht);

    for (;;) {
        io_cli();
        if (fifo32_status(&task->fifo) == 0) {
            task_sleep(task);
            io_sti();
        } else {
            msg = fifo32_get(&task->fifo);
            io_sti();
            if (msg == MSG_CLICK) {
                io_cli();
                x = fifo32_get(&task->fifo);
                y = fifo32_get(&task->fifo);
                io_sti();
                for (i = 0; i < CC_NB; i++) {
                    const struct CC_B *b = &cc_btns[i];
                    int bx, by, bw;
                    cc_geom(b, &bx, &by, &bw);
                    if (x >= bx && x < bx + bw && y >= by && y < by + CC_BH) {
                        cc_activate(b->type, b->lab);
                        cc_draw(sht);
                        break;
                    }
                }
            } else if (256 <= msg && msg <= 511) {
                int c = msg - 256;
                if (c == 0x0e) { cc_back(); cc_draw(sht); }
                else if (c == 0x1c || c == 0x3d) { cc_eq(); cc_draw(sht); }
                else if (c == 0x63 || c == 0x43) { cc_clear(); cc_draw(sht); }
                else if (c == '+' ) { cc_op(1); cc_draw(sht); }
                else if (c == '-') { cc_op(2); cc_draw(sht); }
                else if (c == '*') { cc_op(3); cc_draw(sht); }
                else if (c == '/') { cc_op(4); cc_draw(sht); }
                else if (c == '.') { cc_dot(); cc_draw(sht); }
                else if (0x30 <= c && c <= 0x39) { cc_digit(c - 0x30); cc_draw(sht); }
            } else if (msg == MSG_CLOSE) {
                gui_close_self(sht);
            }
        }
    }
}

void ui_open_calc(void)
{
    struct TASK *task;
    gui_open((int) &cc_task, TITLE, CC_W, CC_H, 0, 0, &task);
    return;
}

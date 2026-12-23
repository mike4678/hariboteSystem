; p9_uwin -- a ring-3 program that owns a GUI window.
;
; The split M4b draws: the kernel keeps the chrome (frame, title bar, caption
; buttons, drag, focus, taskbar), while this side owns the body pixels.
;
;   1. SYS_WM_OPEN  (9)  -> window id            struct uwm_open below
;   2. SYS_WM_INFO  (13) -> body w/h             the size to allocate
;   3. SYS_ALLOC    (14) -> zeroed user buffer   w*h*4 bytes
;   4. draw          background, 4px border, a green band per click, red marks
;   5. SYS_WM_BLIT  (10) -> the kernel copies the buffer into the window
;   6. SYS_WM_POLL  (11) -> events; a click adds a mark, a key adds a band,
;                           UWM_EV_CLOSE closes the window and exits 0
;
; Colours are fixed because wm.c's self-test samples three pixels and compares
; them with the same constants:  bg 0x203040, border 0xE8F0FF, mark 0xFF3355.
BITS 64

    ; ---- open the window -------------------------------------------------
    mov     eax, 9                      ; SYS_WM_OPEN
    lea     rdi, [rel wo]
    int     0x40
    test    rax, rax
    jz      .fail
    mov     [rel wid], rax

    ; ---- body size -------------------------------------------------------
    mov     eax, 13                     ; SYS_WM_INFO
    mov     rdi, [rel wid]
    lea     rsi, [rel info]
    int     0x40

    ; ---- own pixel buffer ------------------------------------------------
    mov     eax, 14                     ; SYS_ALLOC
    mov     edi, [rel info]             ; w
    mov     ecx, [rel info + 4]         ; h
    imul    rdi, rcx
    shl     rdi, 2                      ; w * h * 4
    int     0x40
    test    rax, rax
    jz      .fail
    mov     [rel buf], rax

    mov     eax, 1                      ; SYS_WRITE
    lea     rdi, [rel hello]
    mov     esi, hello_len
    int     0x40

    call    draw
    call    blit

.frame:
    mov     eax, 11                     ; SYS_WM_POLL
    mov     rdi, [rel wid]
    lea     rsi, [rel events]
    int     0x40
    test    rax, rax
    jle     .idle

    mov     r12, rax                    ; events this round
    xor     r13, r13
.ev:
    mov     rbx, r13
    shl     rbx, 4
    lea     rsi, [rel events]
    add     rsi, rbx
    mov     eax, [rsi]                  ; kind
    cmp     eax, 5                      ; UWM_EV_CLOSE
    je      .quit
    cmp     eax, 1                      ; UWM_EV_MDOWN
    jne     .evnext
    mov     edi, [rsi + 4]              ; x
    mov     esi, [rsi + 8]              ; y
    call    marker
.evnext:
    inc     r13
    cmp     r13, r12
    jb      .ev

    call    draw                        ; one repaint for the whole batch
    call    blit
    jmp     .frame

.idle:
    xor     edi, edi
    mov     eax, 3                      ; SYS_YIELD: let the desktop breathe
    int     0x40
    jmp     .frame

.quit:
    mov     eax, 12                     ; SYS_WM_CLOSE
    mov     rdi, [rel wid]
    int     0x40
    xor     edi, edi
    mov     eax, 2                      ; SYS_EXIT(0)
    int     0x40

.fail:
    mov     edi, 0x99
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

; ---------------------------------------------------------------- helpers --
; marker(edi = x, esi = y): remember the click point, up to 32 of them.
marker:
    mov     ecx, [rel nmk]
    cmp     ecx, 32
    jae     .mret
    lea     rbx, [rel mkx]
    mov     [rbx + rcx * 4], edi
    lea     rbx, [rel mky]
    mov     [rbx + rcx * 4], esi
    inc     ecx
    mov     [rel nmk], ecx
.mret:
    ret

; blit(): hand the whole buffer to the window.
blit:
    mov     eax, 10                     ; SYS_WM_BLIT
    mov     rdi, [rel wid]
    mov     rsi, [rel buf]
    int     0x40
    ret

; draw(): background, 4px border, one green band per click, red click marks.
; r8 = buffer, r9d = w, r10d = h, r11 = row stride in bytes.
draw:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15

    mov     r8, [rel buf]
    mov     r9d, [rel info]
    mov     r10d, [rel info + 4]
    mov     r11, r9
    shl     r11, 2

    ; ---- background ------------------------------------------------------
    mov     eax, 0x203040
    mov     rdi, r8
    mov     rcx, r9
    imul    rcx, r10
.bg:
    mov     [rdi], eax
    add     rdi, 4
    dec     rcx
    jnz     .bg

    ; ---- border, top 4 rows ---------------------------------------------
    mov     eax, 0xE8F0FF
    xor     r12, r12
.top:
    mov     rdi, r8
    mov     rcx, r12
    imul    rcx, r11
    add     rdi, rcx
    mov     rsi, rdi
    mov     rcx, r9
.trow:
    mov     [rsi], eax
    add     rsi, 4
    dec     rcx
    jnz     .trow
    inc     r12
    cmp     r12, 4
    jb      .top

    ; ---- border, bottom 4 rows ------------------------------------------
    mov     r12, r10
    sub     r12, 4
.bot:
    mov     rdi, r8
    mov     rcx, r12
    imul    rcx, r11
    add     rdi, rcx
    mov     rsi, rdi
    mov     rcx, r9
.brow:
    mov     [rsi], eax
    add     rsi, 4
    dec     rcx
    jnz     .brow
    inc     r12
    cmp     r12, r10
    jb      .bot

    ; ---- border, left and right 4 columns on every row ------------------
    xor     r12, r12
.side:
    mov     rdi, r8
    mov     rcx, r12
    imul    rcx, r11
    add     rdi, rcx
    mov     rsi, rdi
    mov     rcx, 4
.sl:
    mov     [rsi], eax
    add     rsi, 4
    dec     rcx
    jnz     .sl
    mov     rsi, rdi
    mov     rcx, r9
    sub     rcx, 4
    shl     rcx, 2
    add     rsi, rcx
    mov     rcx, 4
.sr:
    mov     [rsi], eax
    add     rsi, 4
    dec     rcx
    jnz     .sr
    inc     r12
    cmp     r12, r10
    jb      .side

    ; ---- green band: width tracks the number of clicks ------------------
    mov     r13d, [rel nmk]
    test    r13d, r13d
    jz      .marks
    mov     eax, 0x3FA34D
    mov     r12, 10                     ; 12 rows near the top of the body
    mov     r14, r13
    shl     r14, 4
    mov     rcx, r9
    sub     rcx, 32
    cmp     r14, rcx
    jbe     .bw_ok
    mov     r14, rcx
.bw_ok:
    mov     r15, 12
.bandrow:
    mov     rdi, r8
    mov     rcx, r12
    imul    rcx, r11
    add     rdi, rcx
    add     rdi, 16
    mov     rcx, r14
.bandcol:
    mov     [rdi], eax
    add     rdi, 4
    dec     rcx
    jnz     .bandcol
    inc     r12
    dec     r15
    jnz     .bandrow

    ; ---- red marks, 12x12 centred on each click -------------------------
.marks:
    mov     eax, 0xFF3355
    xor     r12, r12
.mloop:
    cmp     r12d, [rel nmk]
    jae     .mdone
    lea     rbx, [rel mkx]
    mov     r13d, [rbx + r12 * 4]        ; click x
    lea     rbx, [rel mky]
    mov     r14d, [rbx + r12 * 4]        ; click y
    mov     r15d, -6                     ; row offset
.mrow:
    mov     ecx, r14d
    add     ecx, r15d                    ; row = y + off
    cmp     ecx, 4
    jl      .mnextrow
    mov     edx, r10d
    sub     edx, 4
    cmp     ecx, edx
    jge     .mnextrow
    mov     rdi, r8
    mov     rdx, rcx
    imul    rdx, r11
    add     rdi, rdx                     ; row base
    mov     edx, r13d
    sub     edx, 6                       ; column = x + off
    mov     esi, 12
.mcol:
    cmp     edx, 4
    jl      .mskip
    mov     ecx, r9d
    sub     ecx, 4
    cmp     edx, ecx
    jge     .mskip
    mov     rcx, rdx
    shl     rcx, 2
    mov     [rdi + rcx], eax
.mskip:
    inc     edx
    dec     esi
    jnz     .mcol
.mnextrow:
    inc     r15d
    cmp     r15d, 6
    jl      .mrow
    inc     r12
    jmp     .mloop
.mdone:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; ------------------------------------------------------------------- data --
wo:
    db      "User Paint", 0
    times   (32 - 11) db 0
    dd      470                         ; x
    dd      140                         ; y
    dd      380                         ; w
    dd      300                         ; h
    dd      0                           ; pad

info:   times 4 dd 0                     ; w, h, id, focused
wid:    dq 0
buf:    dq 0
nmk:    dd 0
events: times 128 db 0                  ; 8 events x 16 bytes
mkx:    times 32 dd 0
mky:    times 32 dd 0
hello:  db "uwin: ring-3 window up (draw -> SYS_WM_BLIT -> SYS_WM_POLL)", 10
hello_len equ $ - hello

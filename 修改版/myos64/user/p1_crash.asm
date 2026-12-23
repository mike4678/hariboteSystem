; p1_crash -- prints one line, then stores into an unmapped user address.
; The #PF must kill this task only; the core keeps ticking.
BITS 64

    mov     eax, 1
    lea     rdi, [rel msg]
    mov     esi, msg_len
    int     0x40

    mov     eax, 0xDEAD0000         ; zero-extends: 0x00000000DEAD0000
    mov     [rax], rax              ; not-present, user -> err=7 #PF
.hang:
    jmp     .hang

msg:     db "ring3: about to fault on purpose", 10
msg_len  equ $ - msg

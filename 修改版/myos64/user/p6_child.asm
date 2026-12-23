; p6_child -- exec() target. Loaded over p5_proc's image inside the same task.
BITS 64

    mov     eax, 1
    lea     rdi, [rel msg]
    mov     esi, msg_len
    int     0x40

    mov     edi, 7                  ; the parent checks for exactly this
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

msg:     db "child: exec ok (image replaced in place)", 10
msg_len  equ $ - msg

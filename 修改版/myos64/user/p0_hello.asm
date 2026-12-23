; p0_hello -- polite program: bad pointer rejected, then a real write.
; ABI: rax = call number, rdi = arg0, rsi = arg1. Result comes back in rax.
BITS 64

    mov     eax, 1                  ; SYS_WRITE
    mov     edi, 0x100000           ; kernel-side address: must be rejected
    mov     esi, 8
    int     0x40

    mov     eax, 1                  ; SYS_WRITE
    lea     rdi, [rel msg]
    mov     esi, msg_len
    int     0x40

    xor     edi, edi                ; exit(0)
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

msg:     db "hello from ring3", 10
msg_len  equ $ - msg

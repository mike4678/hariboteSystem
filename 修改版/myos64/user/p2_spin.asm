; p2_spin -- burns cycles at CPL3 without ever yielding, so the 100 Hz tick
; has to preempt it (and the return path has to restore it correctly).
BITS 64

    mov     ecx, 0x08000000
.loop:
    loop    .loop
    xor     edi, edi
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

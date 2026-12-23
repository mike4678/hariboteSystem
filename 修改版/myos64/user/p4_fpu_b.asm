; p4_fpu_b -- same probe with a different pattern (3.0). Two tasks with
; distinct values is what makes "xmm0 survived" a real test: if the areas were
; shared, at least one of the two would read back the other's value.
BITS 64

    mov     rax, 0x4008000000000000 ; 3.0
    movq    xmm0, rax
    mov     ecx, 50
.loop:
    push    rcx
    mov     eax, 3
    int     0x40
    pop     rcx
    dec     ecx
    jnz     .loop

    mov     eax, 5
    int     0x40
    mov     rbx, 0x4008000000000000
    cmp     rax, rbx
    jne     .bad

    xor     edi, edi
    mov     eax, 2
    int     0x40
.bad:
    mov     edi, 0x99
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

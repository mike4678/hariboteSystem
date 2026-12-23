; p3_fpu_a -- FPU/SSE isolation probe, pattern 1.0
;
; Plants a 64-bit pattern in xmm0, yields 50 times (each yield gives another
; task the core, and the kernel C code in between is free to clobber xmm0), then
; asks the kernel for the xmm0 it saved for *this* task. If the context switch
; did not really pair task <-> FXSAVE area, the compare fails.
BITS 64

    mov     rax, 0x3FF0000000000000 ; 1.0
    movq    xmm0, rax
    mov     ecx, 50
.loop:
    push    rcx
    mov     eax, 3                  ; SYS_YIELD
    int     0x40
    pop     rcx
    dec     ecx
    jnz     .loop

    mov     eax, 5                  ; SYS_FPU0: saved xmm0 low qword
    int     0x40
    mov     rbx, 0x3FF0000000000000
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

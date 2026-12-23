; p5_proc -- fork / exec / wait round trip.
;
;   parent: fork -> wait(child) -> the child must report exit code 7 -> exit(0)
;   child : exec(p6_child) -- its image is replaced in place, then it prints and
;           exits with 7, which the parent checks.
BITS 64

    mov     eax, 6                  ; SYS_FORK
    int     0x40
    test    rax, rax
    jz      .child                  ; rax == 0 -> we are the child

    mov     rdi, rax                ; SYS_WAIT(child_tid)
    mov     eax, 8
    int     0x40
    cmp     rax, 7                  ; exit code of the exec'd child
    jne     .bad

    mov     eax, 1
    lea     rdi, [rel ok]
    mov     esi, ok_len
    int     0x40
    xor     edi, edi
    mov     eax, 2
    int     0x40

.child:
    mov     eax, 7                  ; SYS_EXEC
    mov     edi, 6                  ; program id 6 = p6_child
    int     0x40                    ; never returns on success
.bad:
    mov     edi, 0x97
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

ok:      db "parent: fork+exec+wait ok (child exit=7)", 10
ok_len   equ $ - ok

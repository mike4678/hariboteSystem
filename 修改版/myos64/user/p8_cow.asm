; p8_cow -- fork() must share pages copy-on-write, not copy them eagerly.
;
;   parent: pushes a magic value, forks, waits for the child (exit 5), then
;           writes to its own stack slot (push) and checks the value survived.
;   child : writes a *different* value over the inherited slot and exits 5.
;
; Both sides writing the same page is what forces two write copies; if fork
; had simply shared the frames writable, the parent would read the child's
; value and report failure.
BITS 64

    mov     rax, 0xAABBCCDDEEFF0011
    push    rax                     ; parent's slot
    mov     eax, 6                  ; SYS_FORK
    int     0x40
    test    rax, rax
    jz      .child

    mov     rdi, rax                ; SYS_WAIT(child)
    mov     eax, 8
    int     0x40
    cmp     rax, 5
    jne     .bad

    pop     rbx                     ; read our copy
    push    rbx                     ; write it back -> COW fault here
    pop     rbx
    mov     rcx, 0xAABBCCDDEEFF0011
    cmp     rbx, rcx
    jne     .bad

    mov     eax, 1
    lea     rdi, [rel ok]
    mov     esi, ok_len
    int     0x40
    xor     edi, edi
    mov     eax, 2
    int     0x40

.child:
    pop     rcx                     ; drop the inherited value
    push    qword 0
    mov     qword [rsp], 0x1122334455667788   ; COW fault in the child
    mov     edi, 5
    mov     eax, 2
    int     0x40

.bad:
    mov     edi, 0x95
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

ok:      db "cow: parent memory intact after child wrote", 10
ok_len   equ $ - ok

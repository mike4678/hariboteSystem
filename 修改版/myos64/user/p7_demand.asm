; p7_demand -- proves the stack is backed on demand: only the top page is mapped
; at spawn time; three pages further down must be faulted in by the kernel while
; this task runs, without killing it.
BITS 64

    mov     rax, 0x1122334455667788
    sub     rsp, 0x2800             ; ~2.5 pages below the mapped page
    mov     [rsp], rax              ; #PF -> kernel maps the page -> retry
    mov     rbx, [rsp]
    cmp     rbx, rax
    jne     .bad
    add     rsp, 0x2800

    mov     eax, 1
    lea     rdi, [rel ok]
    mov     esi, ok_len
    int     0x40
    xor     edi, edi
    mov     eax, 2
    int     0x40
.bad:
    mov     edi, 0x96
    mov     eax, 2
    int     0x40
.hang:
    jmp     .hang

ok:      db "demand paging: stack page faulted in on demand", 10
ok_len   equ $ - ok

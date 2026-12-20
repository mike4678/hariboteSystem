; ============================================================
;  MyOS 64 -- payload head
;  real mode -> protected mode (32-bit) -> long mode (64-bit)
;  Loaded at 0x10000. Padded to 32 KB so kernel starts at 0x18000.
; ============================================================
[bits 16]
[org 0x10000]

%ifndef KERNEL_ENTRY
%define KERNEL_ENTRY 0x20000
%endif

start_payload:
    cli

    ; CS already = 0x1000 (MBR did jmp 0x1000:0).  Point DS/ES there too so
    ; that 16-bit memory operands resolve to the real load address 0x10000.
    mov     ax, 0x1000
    mov     ds, ax
    mov     es, ax
    xor     ax, ax
    mov     ss, ax
    mov     sp, 0x7c00

    mov     [boot_drive], dl

    ; ---- A20 (gate bit only, never touch bit0 = fast reset) ----
    in      al, 0x92
    or      al, 0x02
    out     0x92, al

    ; ---- load GDT ----
    lgdt    [gdt_desc]

    ; ---- enter protected mode ----
    mov     eax, cr0
    or      eax, 0x01
    mov     cr0, eax

    ; far jump with a real 32-bit offset (nasm would emit a truncated 16-bit
    ; offset here because we are still in [bits 16])
    db      0x66, 0xEA
    dd      pm_entry
    dw      0x08

; ------------------------------------------------------------
[bits 32]
pm_entry:
    mov     ax, 0x10
    mov     ds, ax
    mov     es, ax
    mov     fs, ax
    mov     gs, ax
    mov     ss, ax
    mov     esp, 0x7c00

    ; ---- build page tables: identity map 0..1 GB with 2 MB pages ----
    ; PML4 @ 0x1000, PDPT @ 0x2000, PD @ 0x3000
    mov     dword [0x1000], 0x2003        ; PML4[0] -> PDPT  (P|W)
    mov     dword [0x1004], 0
    mov     dword [0x2000], 0x3003        ; PDPT[0] -> PD    (P|W)
    mov     dword [0x2004], 0
    mov     ecx, 0
    mov     edi, 0x3000
.pd_loop:
    mov     eax, ecx
    shl     eax, 21
    or      eax, 0x83                     ; PS|P|W  (2 MB page)
    mov     [edi], eax
    mov     dword [edi+4], 0
    add     edi, 8
    inc     ecx
    cmp     ecx, 512
    jb      .pd_loop

    ; ---- enable PAE ----
    mov     eax, 0x1000
    mov     cr3, eax
    mov     eax, cr4
    or      eax, 0x20
    mov     cr4, eax

    ; ---- enable LME ----
    mov     ecx, 0xC0000080
    rdmsr
    or      eax, 0x100
    wrmsr

    ; ---- enable paging -> long mode active ----
    mov     eax, cr0
    or      eax, 0x80000000
    mov     cr0, eax

    jmp     0x18:long_entry

; ------------------------------------------------------------
[bits 64]
long_entry:
    mov     ax, 0x20
    mov     ds, ax
    mov     es, ax
    mov     fs, ax
    mov     gs, ax
    mov     ss, ax
    mov     rsp, 0x200000                 ; 2 MB stack top
    xor     rbp, rbp

    ; enable SSE before any C code (MSVC emits movups for struct copies)
    mov     rax, cr0
    and     rax, 0xFFFFFFFFFFFFFFFB       ; clear EM
    or      rax, 0x22                     ; MP | NE
    mov     cr0, rax
    mov     rax, cr4
    or      rax, 0x600                    ; OSFXSR | OSXMMEXCPT
    mov     cr4, rax
    fninit

    ; VGA smoke test: put 'A' at top-left of 0xB8000
    mov     rax, 0xB8000
    mov     word [rax], 0x0F41
    mov     word [rax+2], 0x0F42

    mov     rax, KERNEL_ENTRY
    jmp     rax

; ------------------------------------------------------------
[bits 16]
align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF                 ; 08 : 32-bit code
    dq 0x00CF92000000FFFF                 ; 10 : data
    dq 0x00AF9A000000FFFF                 ; 18 : 64-bit code
    dq 0x00AF92000000FFFF                 ; 20 : 64-bit data
gdt_end:

gdt_desc:
    dw gdt_end - gdt - 1
    dd gdt

boot_drive: db 0

; pad to 64 KB so kernel lands exactly at 0x20000
times 0x10000-($-$$) db 0

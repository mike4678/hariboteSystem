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

    ; ---- VBE: walk the mode list, pick the largest 32bpp linear-framebuffer
    ;      mode up to 1280x1024 (the cap keeps TCG bearable; raise it once the
    ;      compositor has dirty-rect output). Falls back to 1024x768x8 (0x105)
    ;      exactly like before, so a box without 32bpp still boots.
    ;      0x600 block: +0 w u16, +2 h u16, +4 pitch u16, +6 bpp u16,
    ;      +8 lfb u32, +0xc ok u16. ----
    xor     ax, ax
    mov     ds, ax
    mov     es, ax
    mov     di, 0x500
    mov     ax, 0x4f00
    int     0x10
    cmp     ax, 0x004f
    jne     .vbe_none

    mov     word [0x60e], 0              ; best mode number seen
    mov     dword [0x610], 0             ; its pixel count
    mov     si, [0x50e]                  ; ModeList offset
    mov     ax, [0x510]                  ; ModeList segment
    mov     fs, ax
.vbe_scan:
    mov     cx, [fs:si]
    cmp     cx, 0xffff
    je      .vbe_scan_done
    add     si, 2
    push    si
    push    fs
    mov     di, 0x700                    ; ModeInfoBlock scratch
    mov     ax, 0x4f01
    int     0x10
    pop     fs
    pop     si
    cmp     ax, 0x004f
    jne     .vbe_scan
    mov     ax, [0x700]                  ; ModeAttributes
    and     ax, 0x0091                   ; supported | graphics | LFB
    cmp     ax, 0x0091
    jne     .vbe_scan
    cmp     byte [0x719], 32             ; BitsPerPixel
    jne     .vbe_scan
    movzx   eax, word [0x712]            ; XResolution
    movzx   ebx, word [0x714]            ; YResolution
    cmp     eax, 640
    jb      .vbe_scan
    cmp     ebx, 480
    jb      .vbe_scan
    cmp     eax, 1280
    ja      .vbe_scan
    cmp     ebx, 1024
    ja      .vbe_scan
    imul    eax, ebx
    cmp     eax, [0x610]
    jbe     .vbe_scan
    mov     [0x610], eax
    mov     [0x60e], cx
    jmp     .vbe_scan
.vbe_scan_done:
    xor     ax, ax
    mov     fs, ax
    mov     dx, [0x60e]
    test    dx, dx
    jz      .vbe_105
    mov     bx, dx
    or      bx, 0x4000                   ; LFB enable
    mov     ax, 0x4f02
    int     0x10
    cmp     ax, 0x004f
    jne     .vbe_105
    mov     cx, dx
    mov     di, 0x700
    mov     ax, 0x4f01
    int     0x10
    cmp     ax, 0x004f
    jne     .vbe_105
    mov     ax, [0x712]
    mov     [0x600], ax
    mov     ax, [0x714]
    mov     [0x602], ax
    mov     ax, [0x710]                  ; BytesPerScanLine
    mov     [0x604], ax
    mov     al, [0x719]
    mov     [0x606], al
    mov     eax, [0x728]                 ; PhysBasePtr
    mov     [0x608], eax
    mov     word [0x60c], 1
    jmp     .vbe_none
.vbe_105:
    mov     di, 0x500
    mov     cx, 0x105
    mov     ax, 0x4f01
    int     0x10
    cmp     ax, 0x004f
    jne     .vbe_none
    mov     bx, 0x105
    or      bx, 0x4000
    mov     ax, 0x4f02
    int     0x10
    mov     ax, [es:di+0x12]
    mov     [0x600], ax
    mov     ax, [es:di+0x14]
    mov     [0x602], ax
    mov     ax, [es:di+0x10]
    mov     [0x604], ax
    mov     al, [es:di+0x19]
    mov     [0x606], al
    mov     eax, [es:di+0x28]
    mov     [0x608], eax
    mov     word [0x60c], 1
.vbe_none:
    mov     ax, 0x1000
    mov     ds, ax
    mov     es, ax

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

    ; ---- build page tables: identity map 0..4 GB with 1 GB huge pages ----
    ; PML4 @ 0x1000 -> PDPT @ 0x2000. Each PDPT entry maps a 1 GB region,
    ; which also covers the LAPIC/IOAPIC MMIO window around 0xFEE00000.
    mov     dword [0x1000], 0x2003        ; PML4[0] -> PDPT  (P|W)
    mov     dword [0x1004], 0
    mov     dword [0x2000], 0x83           ; PDPT[0] 0-1 GB  (PS|W|P)
    mov     dword [0x2004], 0
    mov     dword [0x2008], 0x40000083     ; PDPT[1] 1-2 GB
    mov     dword [0x200C], 0
    mov     dword [0x2010], 0x80000083     ; PDPT[2] 2-3 GB
    mov     dword [0x2014], 0
    mov     dword [0x2018], 0xC0000083     ; PDPT[3] 3-4 GB
    mov     dword [0x201C], 0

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

    ; Enter the C kernel the way a `call` would: the SysV/MS x64 ABI expects
    ; RSP % 16 == 8 at function entry (a return address was pushed). Jumping
    ; straight in left RSP 16-aligned, which makes MSVC's movaps spills #GP.
    mov     rax, KERNEL_ENTRY
    push    qword 0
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

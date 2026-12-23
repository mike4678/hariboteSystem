; ============================================================
;  MyOS 64 -- AP trampoline (loaded at physical 0x8000 by BSP)
;  Real -> protected -> long mode. Reuses the BSP 1GB identity
;  page tables (cr3 = 0x1000). The two pointer slots at the end
;  are filled by the BSP before SIPI is issued.
;
;  Serial output is inlined (no cross-bits proc) to avoid a
;  16-bit/32-bit/64-bit call/ret encoding mismatch on the AP.
; ============================================================
[bits 16]
[org 0x8000]

trampoline_start:
    cli

    ; CS keeps the real-mode fetch base (0x0800 -> phys 0x8000).
    ; DS/ES/SS = 0: memory operands use the absolute image offsets
    ; directly (label already includes the 0x8000 org base), so we
    ; must not add CS*16 a second time.
    xor     ax, ax
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     sp, 0x7c00

    ; A20 gate bit (never touch reset bit 0)
    in      al, 0x92
    or      al, 0x02
    out     0x92, al

    lgdt    [gdt_desc]

    ; enter protected mode
    mov     eax, cr0
    or      eax, 0x01
    mov     cr0, eax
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

    ; reuse BSP page tables (identity 1GB mapping already built)
    mov     eax, 0x1000
    mov     cr3, eax

    mov     eax, cr4
    or      eax, 0x20                 ; PAE
    mov     cr4, eax

    mov     ecx, 0xC0000080
    rdmsr
    or      eax, 0x100                ; LME
    wrmsr

    mov     eax, cr0
    or      eax, 0x80000000           ; paging -> long mode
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

    ; load per-AP stack first: any later push must go to a mapped stack
    mov     rsp, [ap_stack_ptr]
    xor     rbp, rbp

    ; enable SSE before any C code
    mov     rax, cr0
    and     rax, 0xFFFFFFFFFFFFFFFB
    or      rax, 0x22
    mov     cr0, rax
    mov     rax, cr4
    or      rax, 0x600
    mov     cr4, rax
    fninit

    mov     rax, [ap_entry_ptr]
    ; Both pointers are now in registers: tell the BSP it may reuse the slots.
    ; Without this handshake a fast BSP would overwrite them for the next AP
    ; while this AP is still walking the trampoline.
    mov     qword [ap_ack_ptr], 1
    ; Synthetic return address: ap_entry is C and expects RSP % 16 == 8 at
    ; entry (MSVC emits movaps for aligned spills otherwise -> #GP).
    push    qword 0
    jmp     rax
.hang:
    hlt
    jmp     .hang

; ------------------------------------------------------------
align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF             ; 08 : 32-bit code
    dq 0x00CF92000000FFFF             ; 10 : data
    dq 0x00AF9A000000FFFF             ; 18 : 64-bit code
    dq 0x00AF92000000FFFF             ; 20 : 64-bit data
gdt_end:

gdt_desc:
    dw gdt_end - gdt - 1
    dd gdt

; --- BSP-filled slots (last 24 bytes of the trampoline image) ---
; Fixed layout, mirrored by smp.c: ack at len-24, stack at len-16, entry at -8.
align 8
ap_ack_ptr:   dq 0
ap_stack_ptr: dq 0
ap_entry_ptr: dq 0

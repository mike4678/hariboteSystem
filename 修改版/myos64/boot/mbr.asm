; ============================================================
;  MyOS 64 -- MBR stage (512 bytes, real mode)
;  Loads payload from LBA 1 to 0x10000.
;  Uses int13h extensions (EDD) when available, falls back to CHS.
; ============================================================
[bits 16]
[org 0x7c00]

%define PAYLOAD_SEG   0x1000
; 1024 sectors = 512 KiB: head.bin (64 KiB) + the whole kernel image. The
; kernel's .data/.pdata now sit above 0x30000, so the old 256-sector window
; silently dropped every global. Stops at 0x90000, below the EBDA.
%define TOTAL_SEC     1024
%define CHUNK         64

start:
    cli
    xor     ax, ax
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     sp, 0x7c00
    sti
    mov     [boot_drive], dl

    mov     si, msg_boot
    call    puts

    ; ---- probe EDD ----
    mov     dl, [boot_drive]
    mov     ah, 0x41
    mov     bx, 0x55AA
    int     0x13
    jc      .chs_mode
    cmp     bx, 0xAA55
    jne     .chs_mode

    ; ---- EDD path ----
    mov     word  [cur_seg], PAYLOAD_SEG
    mov     dword [cur_lba], 1
    mov     cx, TOTAL_SEC / CHUNK
.edd_loop:
    push    cx
    mov     word  [dap_count], CHUNK
    mov     ax,   [cur_seg]
    mov     [dap_seg], ax
    mov     word  [dap_off], 0
    mov     eax,  [cur_lba]
    mov     [dap_lba], eax
    mov     dword [dap_lba+4], 0

    mov     si, dap
    mov     dl, [boot_drive]
    mov     ah, 0x42
    int     0x13
    jc      .fail

    add     word  [cur_seg], (CHUNK*512)/16
    add     dword [cur_lba], CHUNK
    pop     cx
    loop    .edd_loop
    jmp     .done

    ; ---- CHS fallback ----
.chs_mode:
    mov     dl, [boot_drive]
    mov     ah, 0x08
    int     0x13
    jc      .fail
    and     cl, 0x3f
    mov     [spt], cl
    inc     dh
    mov     [heads], dh

    mov     word [cur_seg], PAYLOAD_SEG
    mov     word [cur_off], 0
    mov     word [cur_lba16], 1
    mov     word [count], TOTAL_SEC
.chs_loop:
    mov     ax, [cur_lba16]
    xor     dx, dx
    movzx   bx, byte [spt]
    div     bx
    mov     [tmp_sector], dl
    xor     dx, dx
    movzx   bx, byte [heads]
    div     bx
    mov     [tmp_head], dl
    mov     [tmp_cyl], ax

    mov     ax, [cur_seg]
    mov     es, ax
    mov     bx, [cur_off]

    mov     al, [tmp_sector]
    mov     cl, al
    mov     ax, [tmp_cyl]
    mov     ch, al
    shr     ax, 8
    shl     al, 6
    or      cl, al

    mov     dh, [tmp_head]
    mov     dl, [boot_drive]
    mov     ax, 0x0201
    int     0x13
    jc      .fail

    add     word [cur_off], 512
    jnc     .noseg
    add     word [cur_seg], 0x1000
    mov     word [cur_off], 0
.noseg:
    inc     word [cur_lba16]
    dec     word [count]
    jnz     .chs_loop

.done:
    mov     si, msg_ok
    call    puts
    mov     dl, [boot_drive]
    jmp     PAYLOAD_SEG:0x0000

.fail:
    mov     si, msg_fail
    call    puts
    cli
    hlt
    jmp     $

puts:
    lodsb
    or      al, al
    jz      .p_done
    mov     ah, 0x0e
    mov     bx, 0x0007
    int     0x10
    jmp     puts
.p_done:
    ret

boot_drive: db 0
spt:        db 63
heads:      db 16
cur_seg:    dw 0
cur_off:    dw 0
cur_lba:    dd 0
cur_lba16:  dw 0
count:      dw 0
tmp_sector: db 0
tmp_head:   db 0
tmp_cyl:    dw 0

align 4
dap:
    db 0x10, 0
dap_count:  dw 0
dap_off:    dw 0
dap_seg:    dw 0
dap_lba:    dq 0

msg_boot: db 'MyOS64 MBR: loading kernel...', 13, 10, 0
msg_ok:   db 'MyOS64 MBR: jump to 0x10000', 13, 10, 0
msg_fail: db 'MyOS64 MBR: disk read error', 13, 10, 0

times 510-($-$$) db 0
dw 0xAA55

; cdboot.asm : MyOS 安装光盘的引导程序（El Torito 无仿真，2048 字节扇区）
; 作用：把 ISO 上从 SRC_LBA 开始的 NBLOCKS 个 2048 字节块原样写到第一块硬盘，
;       然后从硬盘启动。界面上做成 Windows 安装程序那样的蓝底白字 + 进度条。
;
; 布局：0..1  jmp short entry
;       2..5  'MYSU'
;       6..9  SRC_LBA
;       10..13 NBLOCKS
;       16..  代码
        BITS 16
        ORG 0x7C00

        jmp     entry
        db 'MYSU'
hdr_src:        dd SRC_LBA
hdr_nblk:       dd NBLOCKS
        dd 0

entry:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 0x7C00
        sti
        mov     [bootdrv], dl

        mov     ax, 0x0003              ; 80x25 文本
        int     0x10
        call    clear_blue
        call    draw_frame

        mov     si, msg_welcome
        mov     bl, 0x1F
        mov     dh, 5
        mov     dl, 8
        call    puts_at

        mov     si, msg_prompt
        mov     bl, 0x1E
        mov     dh, 7
        mov     dl, 8
        call    puts_at

        ; 倒计时 10 秒；Enter 立即开始，Esc 从硬盘启动
        mov     ah, 0x00
        int     0x1A
        mov     [tick0], dx
.wait:
        mov     ah, 0x01
        int     0x16
        jz      .no_key
        mov     ah, 0x00
        int     0x16
        cmp     al, 13
        je      .go
        cmp     al, 27
        je      .boot_hd
        jmp     .wait
.no_key:
        mov     ah, 0x00
        int     0x1A
        sub     dx, [tick0]
        cmp     dx, 182                  ; 18.2 Hz * 10s
        jae     .go
        mov     si, msg_auto
        mov     bl, 0x18
        mov     dh, 9
        mov     dl, 8
        call    puts_at
        jmp     .wait

.go:
        mov     bl, 0x17
        mov     dh, 9
        call    clear_line
        mov     si, msg_install
        mov     bl, 0x1F
        mov     dh, 9
        mov     dl, 8
        call    puts_at
        call    install
        jc      .err

        mov     si, msg_done
        mov     bl, 0x1A
        mov     dh, 15
        mov     dl, 8
        call    puts_at
        mov     si, msg_reboot
        mov     bl, 0x17
        mov     dh, 17
        mov     dl, 8
        call    puts_at
        mov     ah, 0x00
        int     0x16
        jmp     .boot_hd

.err:
        mov     si, msg_err
        mov     bl, 0x4F
        mov     dh, 15
        mov     dl, 8
        call    puts_at
        mov     al, [errno]
        mov     dh, 17
        mov     dl, 20
        call    put_hex8
.hang:
        hlt
        jmp     .hang

.boot_hd:
        ; 硬盘 MBR 先读到 0x8000:0200，再用小复制桩搬到 0x7C00
        ; （不能直接读到 0x7C00：会把正在执行的自己覆盖掉）
        mov     word [dap_cnt], 1
        mov     word [dap_off], 0x0200
        mov     word [dap_seg], 0x8000
        mov     dword [dap_lba], 0
        mov     dword [dap_lba+4], 0
        mov     si, dap
        mov     dl, 0x80
        mov     ah, 0x42
        int     0x13
        jc      .hang
        push    es
        mov     ax, 0x8000
        mov     es, ax
        xor     di, di
        mov     si, copy_stub
        mov     cx, copy_stub_end - copy_stub
        cld
        rep     movsb
        pop     es
        mov     dl, 0x80
        jmp     0x8000:0x0000

; 复制桩：把自己搬到 0x7C00 再跳过去（自身位于 0x8000:0000，不受覆盖影响）
copy_stub:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     si, 0x8200
        mov     di, 0x7C00
        mov     cx, 256
        cld
        rep     movsb
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     dl, 0x80
        jmp     0x0000:0x7C00
copy_stub_end:

; ---------------------------------------------------------------- 安装主体
; 每次读 4 个 2048 块（8KB）到 0x8000:0000，再按 16 个 512 字节扇区写盘
install:
        mov     eax, [hdr_src]
        mov     [cur_lba], eax
        mov     dword [blk], 0
.loop:
        mov     eax, [blk]
        cmp     eax, [hdr_nblk]
        jae     .ok

        ; --- 读 CD ---
        mov     word [dap_cnt], 4
        mov     word [dap_off], 0
        mov     word [dap_seg], 0x8000
        mov     eax, [cur_lba]
        mov     [dap_lba], eax
        mov     dword [dap_lba+4], 0
        mov     si, dap
        mov     dl, [bootdrv]
        mov     ah, 0x42
        int     0x13
        jc      .fail

        ; --- 写硬盘 16 个扇区 ---
        mov     word [dap_cnt], 16
        mov     word [dap_off], 0
        mov     word [dap_seg], 0x8000
        mov     eax, [blk]
        shl     eax, 2                   ; blk * 4
        mov     [dap_lba], eax
        mov     dword [dap_lba+4], 0
        mov     si, dap
        mov     dl, 0x80
        mov     ah, 0x43
        int     0x13
        jc      .fail

        add     dword [cur_lba], 4
        add     dword [blk], 4
        call    draw_progress
        jmp     .loop

.fail:
        mov     [errno], ah
        stc
        ret
.ok:
        call    draw_progress
        clc
        ret

; ---------------------------------------------------------------- 进度条
draw_progress:
        mov     eax, [blk]
        mov     ecx, 100
        mul     ecx                      ; edx:eax = blk*100
        mov     ecx, [hdr_nblk]
        xor     edx, edx
        div     ecx                      ; eax = 百分比
        cmp     eax, 100
        jbe     .okp
        mov     eax, 100
.okp:
        mov     [pct], eax
        ; 百分比文字
        mov     bl, 0x17
        mov     dh, 12
        call    clear_line
        mov     si, msg_pct
        mov     bl, 0x1F
        mov     dh, 12
        mov     dl, 8
        call    puts_at
        mov     eax, [pct]
        mov     dh, 12
        mov     dl, 22
        call    put_dec3
        mov     si, msg_pctsign
        mov     bl, 0x1F
        mov     dh, 12
        mov     dl, 25
        call    puts_at
        ; 进度条：第 13 行，从第 8 列起 50 格
        push    es
        mov     ax, 0xB800
        mov     es, ax
        mov     eax, [pct]
        xor     edx, edx
        mov     ecx, 2
        div     ecx                      ; eax = 格子数 (0..50)
        mov     cx, ax
        mov     di, 13*160 + 8*2
        mov     ax, 0x1FDB               ; 实心块（亮蓝底）
.fill1:
        test    cx, cx
        jz      .fill2
        mov     [es:di], ax
        add     di, 2
        dec     cx
        jmp     .fill1
.fill2:
        mov     cx, 50
        mov     ax, [pct]
        shr     ax, 1
        sub     cx, ax
        mov     ax, 0x17B0               ; 空槽（浅色点阵）
.fill3:
        test    cx, cx
        jz      .done
        mov     [es:di], ax
        add     di, 2
        dec     cx
        jmp     .fill3
.done:
        pop     es
        ret

; ---------------------------------------------------------------- 输出工具
clear_blue:
        push    es
        mov     ax, 0xB800
        mov     es, ax
        xor     di, di
        mov     cx, 2000
        mov     ax, 0x1720
        rep stosw
        pop     es
        ret

draw_frame:
        ; 顶部标题条
        push    es
        mov     ax, 0xB800
        mov     es, ax
        xor     di, di
        mov     cx, 80
        mov     ax, 0x7020
        rep stosw
        pop     es
        mov     si, msg_title
        mov     bl, 0x70
        xor     dh, dh
        mov     dl, 2
        call    puts_at
        ; 底部条
        push    es
        mov     ax, 0xB800
        mov     es, ax
        mov     di, 24*160
        mov     cx, 80
        mov     ax, 0x7020
        rep stosw
        pop     es
        mov     si, msg_foot
        mov     bl, 0x70
        mov     dh, 24
        mov     dl, 2
        call    puts_at
        ret

; si = 字符串, dh = 行, dl = 列, bl = 属性
puts_at:
        push    es
        push    ax
        push    di
        push    cx
        push    dx
        mov     ax, 0xB800
        mov     es, ax
        movzx   di, dl
        shl     di, 1
        movzx   ax, dh
        mov     cx, 160
        mul     cx
        add     di, ax
        pop     dx
.next:
        lodsb
        test    al, al
        jz      .end
        mov     ah, bl
        mov     [es:di], ax
        add     di, 2
        jmp     .next
.end:
        pop     cx
        pop     di
        pop     ax
        pop     es
        ret

; dh = 行, bl = 属性：整行填满空格
clear_line:
        push    es
        push    ax
        push    di
        push    cx
        push    dx
        mov     ax, 0xB800
        mov     es, ax
        movzx   ax, dh
        mov     cx, 160
        mul     cx
        mov     di, ax
        mov     ah, bl
        mov     al, ' '
        mov     cx, 80
.fill:
        mov     [es:di], ax
        add     di, 2
        dec     cx
        jnz     .fill
        pop     dx
        pop     cx
        pop     di
        pop     ax
        pop     es
        ret

; al = 字节, dh/dl = 位置
put_hex8:
        push    ax
        push    cx
        push    di
        movzx   cx, al
        mov     al, cl
        shr     al, 4
        movzx   di, al
        mov     al, [hexmap+di]
        mov     [hexbuf], al
        movzx   di, cl
        and     di, 0x0F
        mov     al, [hexmap+di]
        mov     [hexbuf+1], al
        mov     si, hexbuf
        call    puts_at
        pop     di
        pop     cx
        pop     ax
        ret

; eax = 0..999 三位十进制, dh/dl = 位置, bl = 属性
put_dec3:
        pushad
        mov     [sv_dh], dh
        mov     [sv_dl], dl
        mov     [sv_bl], bl
        push    es
        mov     ebx, 10
        mov     di, 3
.loop:
        xor     edx, edx
        div     ebx                      ; eax /= 10, edx = 余数
        add     dl, '0'
        dec     di
        mov     [decbuf+di], dl
        cmp     di, 0
        jne     .loop
        pop     es
        mov     si, decbuf
        mov     dh, [sv_dh]
        mov     dl, [sv_dl]
        mov     bl, [sv_bl]
        call    puts_at
        popad
        ret

; ---------------------------------------------------------------- 数据
bootdrv:        db 0
tick0:          dw 0
sv_dh:          db 0
sv_dl:          db 0
sv_bl:          db 0
cur_lba:        dd 0
blk:            dd 0
pct:            dd 0
errno:          db 0
decbuf:         db '000', 0
hexbuf:         db '00', 0
hexmap:         db '0123456789ABCDEF'

dap:
dap_size:       db 16, 0
dap_cnt:        dw 1
dap_off:        dw 0
dap_seg:        dw 0x8000
dap_lba:        dq 0

SRC_LBA_ADDR    equ 6
NBLOCKS_ADDR    equ 10

msg_title:      db '  MyOS 2026 Setup', 0
msg_foot:       db '  Source (c) MyOS Project   |   El Torito CD boot', 0
msg_welcome:    db 'Welcome to MyOS 2026 Setup', 0
msg_prompt:     db 'Press ENTER to install now, ESC to boot from hard disk.', 0
msg_auto:       db 'Starting installation automatically in 10 seconds ...', 0
msg_install:    db 'Installing MyOS 2026 to disk 0 ...', 0
msg_pct:        db 'Progress:', 0
msg_pctsign:    db '%', 0
msg_done:       db 'Installation complete.  MyOS 2026 is installed.', 0
msg_reboot:     db 'Press any key to restart from the hard disk ...', 0
msg_err:        db 'Setup failed: disk error', 0

        times 2048-($-$$) db 0

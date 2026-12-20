; ============================================================
;  MyOS 64 -- 64-bit assembly helpers, ISR stubs, descriptor tables
;  Calling convention: Microsoft x64 (RCX, RDX, R8, R9)
; ============================================================
[bits 64]

section .text

; ---------------- port I/O ----------------
global io_outb
io_outb:                        ; void io_outb(u16 port, u8 val)
    mov     eax, edx
    mov     dx, cx
    out     dx, al
    ret

global io_inb
io_inb:                         ; u8 io_inb(u16 port)
    mov     dx, cx
    in      al, dx
    movzx   eax, al
    ret

global io_outw
io_outw:                        ; void io_outw(u16 port, u16 val)
    mov     eax, edx
    mov     dx, cx
    out     dx, ax
    ret

global io_inw
io_inw:
    mov     dx, cx
    in      ax, dx
    movzx   eax, ax
    ret

global io_outl
io_outl:                        ; void io_outl(u16 port, u32 val)
    mov     eax, edx
    mov     dx, cx
    out     dx, eax
    ret

global io_inl
io_inl:
    mov     dx, cx
    in      eax, dx
    ret

global io_wait
io_wait:
    xor     al, al
    out     0x80, al
    ret

; ---------------- descriptor tables ----------------
global gdt_load
gdt_load:                       ; void gdt_load(void *pseudo)
    lgdt    [rcx]
    ret

global idt_load
idt_load:
    lidt    [rcx]
    ret

global tss_load
tss_load:                       ; void tss_load(u16 sel)
    ltr     cx
    ret

global read_cs
read_cs:
    xor     eax, eax
    mov     ax, cs
    ret

global read_eflags
read_eflags:
    pushfq
    pop     rax
    ret

; ---------------- MSR ----------------
global msr_read
msr_read:                       ; u64 msr_read(u32 idx) -- idx in ECX
    rdmsr
    shl     rdx, 32
    or      rax, rdx
    ret

global msr_write
msr_write:                      ; void msr_write(u32 idx, u64 val)
    mov     r8, rdx
    mov     rax, r8
    shr     r8, 32
    mov     rdx, r8
    wrmsr
    ret

; ---------------- CPUID ----------------
global cpu_cpuid
cpu_cpuid:                      ; void cpu_cpuid(u32 leaf, u32 out[4])
    push    rbx
    mov     r8, rdx
    mov     eax, ecx
    xor     ecx, ecx
    cpuid
    mov     [r8+0],  eax
    mov     [r8+4],  ebx
    mov     [r8+8],  ecx
    mov     [r8+12], edx
    pop     rbx
    ret

; ---------------- MSVC stack probe stub ----------------
global __chkstk
__chkstk:
    ret

; ---------------- CPU control ----------------
global cpu_halt
cpu_halt:
    cli
.ch: hlt
    jmp     .ch

global cpu_idle
cpu_idle:
    sti
    hlt
    ret

global cpu_cli
cpu_cli:
    cli
    ret

global cpu_sti
cpu_sti:
    sti
    ret

; ---------------- SSE enable (CR0/CR4) ----------------
global fpu_init
fpu_init:
    mov     rax, cr0
    and     rax, ~0x04              ; clear EM
    or      rax, 0x22               ; set MP | NE
    mov     cr0, rax

    mov     rax, cr4
    or      rax, 0x600              ; OSFXSR | OSXMMEXCPT
    mov     cr4, rax
    fninit
    ret

; ---------------- ISR stubs ----------------
extern isr_handler

%macro ISR_NOERR 1
global isr%1
isr%1:
    push    qword 0
    push    qword %1
    jmp     isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push    qword %1
    jmp     isr_common
%endmacro

%assign v 0
%rep 256
  %if v == 8 || v == 10 || v == 11 || v == 12 || v == 13 || v == 14 || v == 17 || v == 21 || v == 29 || v == 30
    ISR_ERR v
  %else
    ISR_NOERR v
  %endif
  %assign v v+1
%endrep

isr_common:
    push    rax
    push    rcx
    push    rdx
    mov     rbp, rsp
    and     rsp, -16
    mov     rcx, [rbp+24]           ; vector
    mov     rdx, [rbp+32]           ; error code
    call    isr_handler
    mov     rsp, rbp
    pop     rdx
    pop     rcx
    pop     rax
    add     rsp, 16
    iretq

; ---------------- ISR address table ----------------
section .rodata
global isr_table
isr_table:
%assign v 0
%rep 256
    dq isr %+ v
    %assign v v+1
%endrep

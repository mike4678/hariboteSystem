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

global cpu_cpuid_s
cpu_cpuid_s:                    ; void cpu_cpuid_s(u32 leaf, u32 subleaf, u32 out[4])
    push    rbx
    mov     r11, r8
    mov     eax, ecx
    mov     ecx, edx
    cpuid
    mov     [r11+0],  eax
    mov     [r11+4],  ebx
    mov     [r11+8],  ecx
    mov     [r11+12], edx
    pop     rbx
    ret

; ---------------- console spinlock (keeps IF untouched) ----------------
global con_lock
con_lock:                       ; void con_lock(volatile u32 *lock)
    mov     r8d, 20000000       ; bounded wait. Raising this is not a fix: a
    mov     eax, 1              ; long spin turns a recoverable collision into
.spin:                          ; a stalled boot (measured 1e9 = hang at input)
    xchg    eax, [rcx]
    test    eax, eax
    jz      .got
    dec     r8d
    jz      .steal
    mov     eax, 1
    pause
    jmp     .spin
.steal:                         ; holder died: force ownership, keep printing
    mov     dword [rcx], 1
.got:
    ret

global con_unlock
con_unlock:
    mov     dword [rcx], 0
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

; ---------------- control registers ----------------
global read_cr2
read_cr2:
    mov     rax, cr2
    ret

global read_rsp
read_rsp:
    mov     rax, rsp
    ret

global read_cr3
read_cr3:
    mov     rax, cr3
    ret

; void write_cr3(u64 pml4_pa) -- also flushes every non-global TLB entry
global write_cr3
write_cr3:
    mov     cr3, rcx
    ret

; ---------------- fault recovery: setjmp / longjmp into a probe ----------
; struct fault_jmp (paging.h) layout, 9 qwords:
;   +0 rsp  +8 rbp  +16 rbx  +24 rsi  +32 rdi  +40 r12  +48 r13  +56 r14
;   +64 r15
; The C caller keeps its frame; resuming means restoring exactly these and
; returning 1 from the original pg_try_begin call site.
global pg_try_begin
pg_try_begin:                   ; int pg_try_begin(struct fault_jmp *j)
    mov     rax, [rsp]          ; return address, kept in the struct as well
    mov     [rcx+0],  rsp
    mov     [rcx+8],  rbp
    mov     [rcx+16], rbx
    mov     [rcx+24], rsi
    mov     [rcx+32], rdi
    mov     [rcx+40], r12
    mov     [rcx+48], r13
    mov     [rcx+56], r14
    mov     [rcx+64], r15
    mov     [rcx+72], rax
    xor     eax, eax
    ret

global pg_try_resume
pg_try_resume:                  ; void pg_try_resume(struct fault_jmp *j) -- no return
    mov     r11, [rcx+72]       ; return address (r11 is caller-saved)
    mov     rsp, [rcx+0]
    mov     [rsp], r11          ; rewrite the slot: resume is unconditional
    mov     rbp, [rcx+8]
    mov     rbx, [rcx+16]
    mov     rsi, [rcx+24]
    mov     rdi, [rcx+32]
    mov     r12, [rcx+40]
    mov     r13, [rcx+48]
    mov     r14, [rcx+56]
    mov     r15, [rcx+64]
    mov     eax, 1
    ret

; void invlpg_page(u64 vaddr) -- invalidate TLB entry for one page (rcx = vaddr)
global invlpg_page
invlpg_page:
    invlpg  [rcx]
    ret

; ---------------- task context switch ----------------
; void task_switch(void *prev, void *next)
; rcx = prev task, rdx = next task. Saved frame slots (callee-saved) are laid
; out on the new task's stack so the matching pops restore them; task->stack_top
; sits at offset 16 in struct task.
global task_switch
task_switch:
    push    rbx
    push    rbp
    push    rsi
    push    rdi
    push    r12
    push    r13
    push    r14
    push    r15
    mov     [rcx+16], rsp            ; prev->stack_top = current rsp
    mov     rsp, [rdx+16]            ; next->stack_top
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rdi
    pop     rsi
    pop     rbp
    pop     rbx
    ret

; ---------------- timestamp counter ----------------
global rdtsc64
rdtsc64:
    rdtsc
    shl     rdx, 32
    or      rax, rdx
    ret

global cpu_cli
cpu_cli:
    cli
    ret

; u64 cpu_irq_save(void): return RFLAGS, then mask interrupts
global cpu_irq_save
cpu_irq_save:
    pushfq
    pop     rax
    cli
    ret

; void cpu_irq_restore(u64 flags): put RFLAGS back (IF included)
global cpu_irq_restore
cpu_irq_restore:
    push    rcx
    popfq
    ret

global cpu_sti
cpu_sti:
    sti
    ret

global cpu_pause
cpu_pause:
    pause
    ret

; ---------------- SMP spinlock ----------------
global smp_lock
smp_lock:                        ; void smp_lock(volatile u32 *lock)
    cli
    mov     eax, 1
.spin:
    xchg    [rcx], eax
    test    eax, eax
    jz      .got
    pause
    jmp     .spin
.got:
    ret

global smp_unlock
smp_unlock:                      ; void smp_unlock(volatile u32 *lock)
    mov     dword [rcx], 0
    sti
    ret

; ---------------- IRQ-safe spinlock (allocator, tables) ----------------
; cli + xchg, and the *caller's* IF is restored on release. This is the right
; primitive for code that can be entered either from a thread or from an
; interrupt gate: plain smp_lock/smp_unlock always ends with sti, which would
; silently enable interrupts in the middle of an ISR.
global spin_irqsave
spin_irqsave:                    ; u64 spin_irqsave(volatile u32 *lock)
    mov     r8, rcx
    pushfq
    pop     r9                   ; caller flags (IF bit is what matters)
    cli
    mov     eax, 1
.again:
    xchg    [r8], eax
    test    eax, eax
    jz      .have
    pause
    mov     eax, 1
    jmp     .again
.have:
    mov     rax, r9
    ret

global spin_irqrestore
spin_irqrestore:                 ; void spin_irqrestore(volatile u32 *lock, u64 flags)
    mov     dword [rcx], 0
    push    rdx
    popfq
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
extern sched_tick
extern syscall_handler
; sched.c: void *fpu_slot[256], indexed by APIC id. Entry: area of the task
; being interrupted (save). After a possible switch: area of the task we are
; about to return to (restore).
extern fpu_slot

; ---- APIC fixed-vector IPIs: handled entirely here ----
; These vectors never enter C: the whole path is a couple of register saves,
; the EOI and iretq. That keeps the return frame exactly where the CPU left it
; no matter what the C ABI does with the stack, and an IPI can always be
; serviced from any context (including inside the idle loop).
;
; %gs layout comes from struct percpu (see smp.c static assert):
;   +12 ipi_count  +16 tlb_shootdowns  +20 need_resched  +24 shoot_n
;   +32 shoot_list[8]
%define PC_IPI_COUNT   12
%define PC_TLB_COUNT   16
%define PC_NEED_RS     20
%define PC_SHOOT_N     24
%define PC_SHOOT_LIST  32
%define PC_TICKS       104

; Snapshot of a suspicious frame for post-mortem (BSP prints it).
%macro FRAME_SNAP 0
    mov     [rel irq_dbg_rsp], rsp
    mov     r9, rsp
    lea     r10, [rel irq_dbg_q]
    xor     ecx, ecx
%%snap:
    mov     rax, [r9 + rcx*8]
    mov     [r10 + rcx*8], rax
    inc     ecx
    cmp     ecx, 10
    jb      %%snap
    inc     dword [rel irq_dbg_bad]
%endmacro

; %1 = number of qwords this stub pushed (frame = rsp + %1*8)
;
; Return path: the stub returns to the *same* CS we are already running on, so
; instead of iretq -- which revalidates the saved CS against the GDT and #GPs
; on some cores for reasons we could not pin down -- unwind the frame by hand:
; restore RSP from the frame, restore RFLAGS with pushfq/popfq, then jump to
; the saved RIP.  No scratch register is needed, so the caller's registers are
; untouched.
%macro IPI_RET 1
    mov     rax, [rsp + %1*8 + 8]       ; saved CS
    cmp     rax, 0x18                   ; kernel CS is always 0x18
    je      %%kframe
    ; A tick can land in ring 3: the CPU then pushed a 5-qword frame
    ; (RIP/CS/RFLAGS/RSP/SS). There is no kernel RIP to sanity-check, but the
    ; RFLAGS image still must not carry RF/NT/VM back into user mode. IRETQ
    ; itself handles the 5-qword frame correctly, so just fall through.
    test    al, 3
    jz      %%bad
    and     eax, 0xFFFFFFFC
    cmp     eax, 0x28                   ; ring-3 code selector
    jne     %%bad
    mov     rax, [rsp + %1*8 + 16]
    and     rax, 0xFFFFFFFFFFFC8EFF
    or      rax, 0x202
    mov     [rsp + %1*8 + 16], rax
    jmp     %%done
%%kframe:
    mov     rax, [rsp + %1*8 + 0]        ; saved RIP must be kernel text
    cmp     rax, 0x20000
    jb      %%bad
    cmp     rax, 0x100000
    jae     %%bad
    mov     rax, [rsp + %1*8 + 16]      ; sanitise the RFLAGS image
    and     rax, 0xFFFFFFFFFFFC8EFF
    or      rax, 0x202
    mov     [rsp + %1*8 + 16], rax
    jmp     %%done
%%bad:
    mov     dword [gs:4], 0             ; mark this core offline (percpu.online)
    FRAME_SNAP
%%park:                                  ; cannot return safely: park this core
    cli                                 ; only, the rest of the system keeps
    hlt                                 ; running and can inspect the snapshot
    jmp     %%park
%%done:
%endmacro

; Frame unwind used by the IPI stubs after their register pops (rsp = frame).
;   [rsp+0]=RIP  [rsp+8]=CS  [rsp+16]=RFLAGS  [rsp+24]=interrupted RSP
%macro FRAME_UNWIND 0
    add     rsp, 24                     ; rsp = interrupted RSP, frame below it
    push    qword [rsp-8]               ; RFLAGS image (frame slot +16)
    popfq
    jmp     qword [rsp-24]              ; back to the interrupted RIP
%endmacro

global isr_ipi_resched
isr_ipi_resched:                    ; vector 0x80: wake up / reschedule hint
    push    r11
    push    r10
    push    r9
    push    r8
    push    rdx
    push    rcx
    push    rax
    inc     dword [gs:PC_IPI_COUNT]
    mov     dword [gs:PC_NEED_RS], 1
    mov     eax, 0xFEE000B0           ; LAPIC EOI: register form, absolute
    mov     dword [rax], 0             ; [disp32] would be sign-extended
    IPI_RET 7
    pop     rax
    pop     rcx
    pop     rdx
    pop     r8
    pop     r9
    pop     r10
    pop     r11
    iretq

global isr_ipi_tlb
isr_ipi_tlb:                        ; vector 0x81: batch TLB shootdown
    push    r11
    push    r10
    push    r9
    push    r8
    push    rdx
    push    rcx
    push    rax
    mov     ecx, [gs:PC_SHOOT_N]
    cmp     ecx, 8
    jbe     .n_ok
    mov     ecx, 8
.n_ok:
    xor     edx, edx
.loop:
    cmp     edx, ecx
    jae     .done
    mov     rax, [gs:rdx*8+PC_SHOOT_LIST]
    test    rax, rax
    jz      .next
    invlpg  [rax]
    mov     qword [gs:rdx*8+PC_SHOOT_LIST], 0
.next:
    inc     edx
    jmp     .loop
.done:
    mov     dword [gs:PC_SHOOT_N], 0
    inc     dword [gs:PC_TLB_COUNT]
    mov     eax, 0xFEE000B0           ; LAPIC EOI: register form, absolute
    mov     dword [rax], 0             ; [disp32] would be sign-extended
    IPI_RET 7
    pop     rax
    pop     rcx
    pop     rdx
    pop     r8
    pop     r9
    pop     r10
    pop     r11
    iretq

; A brand-new task starts here: the interrupt gate that switched us in left
; IF=0, so re-enable interrupts first, then enter the task body. The entry
; point arrives in RBX (restored by task_switch from the initial frame).
global task_start
task_start:
    sti
    call    rbx
    cli                             ; a task body must never return; if it does,
    hlt                             ; park this context instead of falling into
    jmp     task_start              ; whatever follows in memory

global isr_lapic_timer
isr_lapic_timer:                    ; vector 0x90: this core's scheduler tick
    push    r11
    push    r10
    push    r9
    push    r8
    push    rdx
    push    rcx
    push    rax
    push    rbp                         ; rbp is nonvolatile: it carries the
                                        ; frame pointer across the C call below
    inc     qword [gs:PC_TICKS]        ; per-core tick counter (percpu.ticks)
    mov     dword [gs:PC_NEED_RS], 1   ; run loop is due on wake
    mov     eax, 0xFEE000B0            ; LAPIC EOI: register form, absolute
    mov     dword [rax], 0
    ; FPU/SSE snapshot of the interrupted task, before any C runs. Nothing
    ; between the CPU frame and here touches xmm, so this is still its state.
    mov     r10d, [gs:0]               ; this core's APIC id
    lea     r11, [rel fpu_slot]
    mov     rcx, [r11 + r10*8]
    test    rcx, rcx
    jz      .fpu_saved
    fxsave  [rcx]
.fpu_saved:
    ; Preemption point. sched_tick may switch stacks: the interrupted task's
    ; registers and CPU frame stay parked below this frame, so when the task is
    ; scheduled again it resumes at "mov rsp, rbp" and returns normally.
    mov     rbp, rsp
    and     rsp, -16
    sub     rsp, 32
    call    sched_tick
    ; Load the state of whoever we are returning to (may have changed above).
    mov     r10d, [gs:0]
    lea     r11, [rel fpu_slot]
    mov     rcx, [r11 + r10*8]
    test    rcx, rcx
    jz      .fpu_restored
    fxrstor [rcx]
.fpu_restored:
    mov     rsp, rbp
    IPI_RET 8
    pop     rbp
    pop     rax
    pop     rcx
    pop     rdx
    pop     r8
    pop     r9
    pop     r10
    pop     r11
    iretq

; ---- ring-3 entry -------------------------------------------------------
; enter_user(rip in rcx, rsp in rdx, cs|3 in r8, ss|3 in r9)
; IRETQ to CPL3 from the task's kernel stack. The TSS.rsp0 slot already points
; at this task's kernel stack top, so the next trap back into the kernel lands
; here again. %gs (IA32_GS_BASE) is deliberately left alone: loading a user
; data selector would zero the MSR and break this_cpu() on the way back in.
global enter_user
enter_user:
    push    r9                          ; SS
    push    rdx                         ; RSP
    pushfq
    or      qword [rsp], 0x200          ; IF=1 in user mode
    push    r8                          ; CS
    push    rcx                         ; RIP
    iretq

; enter_user_rax(rip, rsp, cs|3, ss|3, rax) -- same as enter_user, but ring 3
; starts with a chosen rax. fork() relies on this: the child resumes at the
; parent's RIP with rax=0 and therefore takes the "I am the child" branch.
global enter_user_rax
enter_user_rax:
    mov     rax, [rsp + 40]             ; 5th argument (shadow space + retaddr)
    push    r9                          ; SS
    push    rdx                         ; RSP
    pushfq
    or      qword [rsp], 0x200          ; IF=1 in user mode
    push    r8                          ; CS
    push    rcx                         ; RIP
    iretq

; ---- syscall gate (vector 0x40, DPL=3) ----------------------------------
; int 0x40 with rax=nr, rdi=a1, rsi=a2; the return value is written back into
; the saved rax slot so user code finds it in rax after iretq.
global isr_syscall
isr_syscall:
    push    r15
    push    r14
    push    r13
    push    r12
    push    rdi
    push    rsi
    push    rbp
    push    rbx
    push    rcx
    push    rdx
    push    r8
    push    r9
    push    r10
    push    r11
    push    rax                         ; [rsp+0] = saved rax (result slot)
    ; Snapshot the caller's FPU state before any C code runs (a syscall is the
    ; other way user code enters the kernel without an interrupt frame).
    mov     r10d, [gs:0]
    lea     r11, [rel fpu_slot]
    mov     rcx, [r11 + r10*8]
    test    rcx, rcx
    jz      .fpu_saved
    fxsave  [rcx]
.fpu_saved:
    ; Publish the user's resume point (RIP/RSP from the iret frame) per core:
    ; fork() clones the address space and starts the child right after this
    ; int 0x40, which is exactly these two values.
    mov     r10d, [gs:0]
    lea     r11, [rel syscall_frame_rip]
    mov     rcx, [rsp + 120]            ; 15 saved regs, then RIP
    mov     [r11 + r10*8], rcx
    lea     r11, [rel syscall_frame_rsp]
    mov     rcx, [rsp + 144]            ; ... CS, RFLAGS, RSP
    mov     [r11 + r10*8], rcx
    mov     rcx, rax                    ; nr
    mov     rdx, rdi                    ; a1
    mov     r8,  rsi                    ; a2
    mov     rbp, rsp
    and     rsp, -16
    sub     rsp, 32
    call    syscall_handler
    mov     rsp, rbp
    mov     [rsp], rax                  ; result -> user rax
    ; Restore the FPU state of whoever owns this core now (same task, or the
    ; one it yielded to) right before going back.
    mov     r10d, [gs:0]
    lea     r11, [rel fpu_slot]
    mov     rcx, [r11 + r10*8]
    test    rcx, rcx
    jz      .fpu_restored
    fxrstor [rcx]
.fpu_restored:
    pop     rax
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    pop     rbx
    pop     rbp
    pop     rsi
    pop     rdi
    pop     r12
    pop     r13
    pop     r14
    pop     r15
    iretq

section .data
global irq_dbg_rsp
global irq_dbg_q
global irq_dbg_bad
global syscall_frame_rip
global syscall_frame_rsp
irq_dbg_rsp: dq 0
irq_dbg_bad: dd 0
             dd 0
irq_dbg_q:   times 10 dq 0
; Per-core snapshot of the ring-3 RIP/RSP captured by isr_syscall (see above).
syscall_frame_rip: times 256 dq 0
syscall_frame_rsp: times 256 dq 0

section .text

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
    ; nonvolatile registers (Microsoft x64 ABI)
    push    rbx
    push    rbp
    push    rsi
    push    rdi
    push    r12
    push    r13
    push    r14
    push    r15
    ; volatile registers
    push    rax
    push    rcx
    push    rdx
    push    r8
    push    r9
    push    r10
    push    r11
    mov     rbp, rsp
    and     rsp, -16
    sub     rsp, 32                 ; 32B shadow space; keeps callee entry at 8 mod 16
    mov     rcx, [rbp+120]          ; vector
    mov     rdx, [rbp+128]          ; error code
    mov     r8,  rbp                ; saved-register frame (RIP at +136)
    call    isr_handler
    add     rsp, 32
    mov     rsp, rbp
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    pop     rax
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rdi
    pop     rsi
    pop     rbp
    pop     rbx
    add     rsp, 16
    ; The CPU frame is [RIP, CS, RFLAGS] for kernel code and
    ; [RIP, CS, RFLAGS, RSP, SS] for a trap taken in ring 3. Only a kernel
    ; frame needs the resync (CS == 0x18); a ring-3 frame must be returned
    ; untouched, otherwise the resync walks past it and IRETQ #GPs.
    mov     rax, [rsp+8]
    test    al, 3
    jnz     .frame_ok
    ; The CPU frame is [RIP, CS, RFLAGS] and CS is always 0x18 for kernel
    ; code, so resync on it: if the stub/frame bookkeeping ever ends up a
    ; multiple of 8 off, this puts us back on the real frame instead of
    ; returning into garbage.  Bounded to a few qwords.
    mov     ecx, 6
.resync:
    cmp     qword [rsp+8], 0x18
    je      .frame_ok
    add     rsp, 8
    dec     ecx
    jnz     .resync
.frame_ok:
    ; Sanitise the frame we are about to return to. RF/NT/VM/TF/IOPL must not
    ; leak back into a kernel context: some CPUs reject an IRET whose RFLAGS
    ; image carries RF/NT/VM.
    mov     rax, [rsp+16]
    and     rax, 0xFFFFFFFFFFFC8EFF
    or      rax, 0x202
    mov     [rsp+16], rax
    iretq
; ---------------- ISR address table ----------------
section .rodata
global isr_table
isr_table:
%assign v 0
%rep 256
  %if v == 128
    dq isr_ipi_resched
  %elif v == 129
    dq isr_ipi_tlb
  %elif v == 144
    dq isr_lapic_timer
  %elif v == 64
    dq isr_syscall
  %else
    dq isr %+ v
  %endif
    %assign v v+1
%endrep

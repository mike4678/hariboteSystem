#ifndef MYOS_SMP_H
#define MYOS_SMP_H
#include "types.h"
#include "paging.h"

/* 64-bit Task State Segment (Intel SDM Vol1 8.7). RSP0/RSP1/RSP2 are kernel
   stacks used on ring transitions; IST1..IST7 switch stacks on fault vectors. */
#pragma pack(push, 1)
struct tss64 {
    u32  reserved0;
    u64  rsp0;
    u64  rsp1;
    u64  rsp2;
    u32  reserved1;
    u64  ist1;
    u64  ist2;
    u64  ist3;
    u64  ist4;
    u64  ist5;
    u64  ist6;
    u64  ist7;
    u32  reserved2;
    u16  iomap_base;
    u8   pad;
};
#pragma pack(pop)

/* Batch TLB shootdown slots per core: one IPI carries a list of pages instead
   of one page per interrupt. */
#define SHTD_BATCH_MAX 8

/* Per-core private area, indexed by initial APIC id. %gs base points to the
   current core's slot (IA32_GS_BASE MSR 0xC0000101). */
struct percpu {
    u32  apic_id;
    u32  online;
    volatile u32 lock;      /* held 1 / free 0 */
    volatile u32 ipi_count; /* 0x80 reschedule IPIs serviced on this core */
    volatile u32 tlb_shootdowns; /* 0x81 batches serviced */
    volatile u32 need_resched;   /* set by a 0x80 IPI, cleared by the run loop */
    volatile u32 shoot_n;        /* pending vaddrs in shoot_list */
    volatile u64 shoot_list[SHTD_BATCH_MAX];
    volatile u64 shootdown_vaddr; /* legacy single-page slot (kept for probe) */
    /* Per-core scheduler tick, bumped by this core's LAPIC timer. The address
       is a hard contract with asm64.asm (%gs:104) -- see the static assert in
       smp.c. */
    volatile u64 ticks;
    struct tss64 tss;       /* this core's 64-bit TSS */
    /* Ownership check data: each AP verifies on entry that its RSP really is
       inside the stack the BSP handed out for it. A mismatch means two cores
       share one stack, which corrupts interrupt frames and ends in #GP/triple
       fault, so the AP parks itself instead of poisoning the system. */
    u64  stack_base;
    u64  stack_size;
    u32  stack_bad;

    /* Page-fault probe state (paging.c). Appended after the %gs offsets that
       asm64.asm hardcodes (+12 .. +104), so that contract stays intact. */
    struct fault_jmp pf_jmp;
    volatile u32 pf_guard;       /* 1 while pg_probe_write() is armed */
    volatile u32 pf_count;       /* faults recovered on this core */
    volatile u64 pf_expect_lo;   /* guarded page range (cr2 must fall inside) */
    volatile u64 pf_expect_hi;
    volatile u64 pf_last_cr2;
    volatile u64 pf_last_err;

    /* Deferred free slot: a task that called sched_exit_current() parked its
       descriptor here so this core can release it from a *different* stack. */
    void *zombie;

    /* Alpha 1.75: exited tasks are retired (chained here, never freed) instead
       of recycled. Appended last so every %gs offset above stays put. */
    void *retired;
};

void smp_init(void);   /* called on the BSP: enumerate and bring up APs */
void ap_entry(void);   /* trampoline lands here on each AP */

struct percpu *this_cpu(void);
u32  smp_self_id(void);
void udelay_us(u32 us);                /* busy-wait, ~TSC based */
u32  smp_cpu_online(u32 apic_id);      /* 1 = core reached ap_entry */

void smp_lock(volatile u32 *lock);
void smp_unlock(volatile u32 *lock);

/* IRQ-safe spinlock: cli + xchg, release restores the caller's IF. Safe in
 * interrupt context (unlike smp_unlock, which forces sti). */
u64  spin_irqsave(volatile u32 *lock);
void spin_irqrestore(volatile u32 *lock, u64 flags);

void gdt_reload(void);       /* lgdt the C-side GDT (must run per core) */
u16  tss_selector(u32 id);   /* selector for core `id`'s TSS descriptor */
u16  user_code_selector(void);  /* ring-3 code selector, RPL 0 */
u16  user_data_selector(void);  /* ring-3 data selector, RPL 0 */
u64  smp_gdt_desc(u32 idx);  /* diagnostics: raw GDT entry */
u32  smp_gdt_limit(void);
u64  smp_gdt_base(void);

/* APIC interrupt dispatch (vectors >= 0x80) is implemented in asm64.asm:
   isr_ipi_resched (0x80) and isr_ipi_tlb (0x81) never call into C. */

/* Send a reschedule IPI to every online AP (not self). Scheduler hook. */
void smp_broadcast_resched(void);

/* Send one 0x80 reschedule IPI to a specific core (target must be online). */
void smp_send_resched(u32 apic_id);

/* Remote TLB shootdown: invalidate `vaddr`'s page on the target APIC id. */
void smp_shootdown_ipi(u32 apic_id, u64 vaddr);

/* Remote TLB shootdown for a batch of pages: one IPI, up to SHTD_BATCH_MAX
   vaddrs invalidated by the remote handler. Returns 0, or -1 for bad args. */
int  smp_shootdown_batch(u32 apic_id, const u64 *vaddrs, u32 n);

/* Broadcast a shootdown batch to every online AP except self. Returns the
   number of cores the IPI was dispatched to. */
u32  smp_shootdown_all(const u64 *vaddrs, u32 n);

/* Per-core counters (for diagnostics / scheduler accounting). */
u32  smp_ipi_count(u32 apic_id);
u32  smp_tlb_batches(u32 apic_id);
u32  smp_need_resched(u32 apic_id);
u64  smp_ticks(u32 apic_id);      /* LAPIC timer ticks serviced by a core */
u32  smp_timer_hz(void);
void smp_dump_irq_frame(void);   /* post-mortem for a bad IPI return frame */

#endif

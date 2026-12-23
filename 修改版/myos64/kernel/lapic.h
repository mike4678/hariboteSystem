#ifndef MYOS_LAPIC_H
#define MYOS_LAPIC_H
#include "types.h"

/* IPI delivery modes (ICR bits 8-10) */
#define LAPIC_IPI_FIXED  0x0
#define LAPIC_IPI_INIT    0x5
#define LAPIC_IPI_SIPI    0x6

/* Full ICR low dword for INIT: delivery mode 5 + level-triggered assert /
   deassert (bits 13/14). An INIT sent edge-triggered is accepted by QEMU but
   not by all real chipsets, so the bring-up path always uses these. */
#define LAPIC_ICR_INIT_ASSERT    0x6500u   /* level=1 trigger=1 mode=5 */
#define LAPIC_ICR_INIT_DEASSERT  0x4500u   /* level=0 trigger=1 mode=5 */
#define LAPIC_ICR_SIPI(v)        (0x600u | ((v) & 0xFF))

/* Fixed-vector IPIs (>= 0x80 reserved for APIC interrupts, not CPU exceptions) */
#define LAPIC_VEC_RESCHED 0x80  /* cross-CPU reschedule hint (later: scheduler) */
#define LAPIC_VEC_TLB     0x81  /* TLB shootdown: remote invalidate */
#define LAPIC_VEC_TIMER   0x90  /* per-core LAPIC timer tick (preemption) */

void lapic_init(void);
void lapic_eoi(void);
void lapic_send_ipi(u32 apic_id, u32 vector, u32 mode);
void lapic_send_ipi_raw(u32 apic_id, u32 icr_lo);   /* caller builds ICR low */
u32  lapic_self_id(void);

/* Per-core LAPIC timer. `lapic_timer_calibrate` must run once on the BSP
   before any core starts its timer: it measures the LAPIC count rate against
   the PIT (1.193182 MHz, independent of the CPU clock), so the tick period is
   right on real hardware instead of being a QEMU-specific constant. */
int  lapic_timer_calibrate(void);   /* 1 = calibrated against the PIT */
int  lapic_timer_start(u32 hz);     /* periodic tick on this core, 1 = ok */
u32  lapic_timer_hz(void);
u64  lapic_timer_rate(void);        /* measured LAPIC counts per millisecond */
u64  lapic_timer_tsc_per_us(void);  /* measured TSC ticks per microsecond */

#endif

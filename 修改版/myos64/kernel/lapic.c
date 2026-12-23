#include "lapic.h"
#include "acpi.h"
#include "asm64.h"

/* Local APIC register offsets (Intel SDM, MMIO identity mapped). */
#define LAPIC_REG_ICR_LO   0x300
#define LAPIC_REG_ICR_HI   0x310
#define LAPIC_REG_EOI      0x0B0
#define LAPIC_REG_SVR      0x0F0
#define LAPIC_REG_TPR      0x080
#define LAPIC_REG_TIMER_LVT 0x320
#define LAPIC_REG_TIMER_INIT 0x380
#define LAPIC_REG_TIMER_CUR  0x390
#define LAPIC_REG_TIMER_DIV  0x3E0

#define TIMER_MODE_ONESHOT  0x00000
#define TIMER_MODE_PERIODIC (1u << 17)
#define TIMER_LVT_MASK      (1u << 16)
#define TIMER_DIV_16        0x3

/* 8254 PIT channel 2: gate bit 0 / output bit 5 of port 0x61. Used only as a
   calibration time base, never as the scheduler clock. */
#define PIT_HZ              1193182u
#define PIT_PORT_CMD        0x43
#define PIT_PORT_CH2        0x42
#define PIT_PORT_CTL        0x61

#define ICR_DELIVS_PENDING 0x1000   /* delivery status bit 12 (read-only) */
#define SVR_ENABLE         0x100    /* APIC software enable bit 8 */

static volatile u32 *lapic_regs(void)
{
    return (volatile u32 *) acpi_lapic_base();
}

static u32 lapic_rd(u32 off)
{
    return lapic_regs()[off / 4];
}

static void lapic_wr(u32 off, u32 val)
{
    lapic_regs()[off / 4] = val;
}

u32 lapic_self_id(void)
{
    extern void cpu_cpuid(u32 leaf, u32 out[4]);
    u32 o[4];
    cpu_cpuid(1, o);
    return (o[1] >> 24) & 0xFF;
}

void lapic_init(void)
{
    volatile u32 *r = lapic_regs();
    r[LAPIC_REG_TPR / 4] = 0;
    /* spurious vector 15 + APIC software enable */
    r[LAPIC_REG_SVR / 4] = SVR_ENABLE | 0x0F;
}

void lapic_eoi(void)
{
    volatile u32 *r = lapic_regs();
    r[LAPIC_REG_EOI / 4] = 0;
}

void lapic_send_ipi(u32 apic_id, u32 vector, u32 mode)
{
    /* Edge-triggered physical fixed IPI: vector in bits 0-7, delivery mode in
       bits 8-10. Trigger mode (bit 14) = 0 edge, level (bit 13) ignored. */
    lapic_send_ipi_raw(apic_id, (mode << 8) | (vector & 0xFF));
}

/* Send a fully caller-built ICR low dword (INIT assert/deassert, SIPI, or any
   delivery mode whose trigger/level bits matter). */
void lapic_send_ipi_raw(u32 apic_id, u32 icr_lo)
{
    volatile u32 *r = lapic_regs();

    r[LAPIC_REG_ICR_HI / 4] = apic_id << 24;
    r[LAPIC_REG_ICR_LO / 4] = icr_lo;

    /* wait until the previous IPI has been delivered */
    while (r[LAPIC_REG_ICR_LO / 4] & ICR_DELIVS_PENDING) {
        /* spin */
    }
}

/* ---------------- per-core LAPIC timer ---------------- */

static u64 timer_counts_per_ms = 0;    /* measured, 0 = not calibrated */
static u64 timer_tsc_per_us = 0;       /* measured against the PIT */
static u32 timer_hz_now = 0;

/* One-shot wait on PIT channel 2. The PIT runs at a fixed 1.193182 MHz on
   every PC, so this is the one time reference that does not depend on CPU or
   bus speed. Returns 1 if the counter reached zero. */
static int pit_wait_us(u32 us)
{
    u32 count = (u32)(((u64) PIT_HZ * us) / 1000000ull);
    u32 guard = 100000000u;
    u8  ctl;

    if (count == 0) {
        count = 1;
    }
    if (count > 0xFFFF) {
        count = 0xFFFF;
    }

    /* gate low holds the counter, so it can be programmed cleanly */
    ctl = io_inb(PIT_PORT_CTL);
    io_outb(PIT_PORT_CTL, (u8)(ctl & ~0x03));   /* gate low, speaker off */
    io_outb(PIT_PORT_CMD, 0xB0);                        /* ch2, mode 0, 16-bit */
    io_outb(PIT_PORT_CH2, (u8)(count & 0xFF));
    io_outb(PIT_PORT_CH2, (u8)((count >> 8) & 0xFF));

    ctl = io_inb(PIT_PORT_CTL);
    io_outb(PIT_PORT_CTL, (u8)(ctl | 0x01));            /* gate high: start */

    while (!(io_inb(PIT_PORT_CTL) & 0x20) && guard--) {
        /* spin until OUT goes high */
    }
    return (io_inb(PIT_PORT_CTL) & 0x20) ? 1 : 0;
}

int lapic_timer_calibrate(void)
{
    const u32 window_us = 20000;        /* 20 ms */
    u64 tsc0, tsc1, lapic_used;

    /* one-shot at the maximum count, divide-by-16 */
    lapic_wr(LAPIC_REG_TIMER_DIV, TIMER_DIV_16);
    lapic_wr(LAPIC_REG_TIMER_LVT, TIMER_LVT_MASK | LAPIC_VEC_TIMER);
    lapic_wr(LAPIC_REG_TIMER_INIT, 0xFFFFFFFFu);

    tsc0 = rdtsc64();
    if (!pit_wait_us(window_us)) {
        lapic_wr(LAPIC_REG_TIMER_INIT, 0);
        timer_counts_per_ms = 0;
        timer_tsc_per_us = 0;
        return 0;
    }
    tsc1 = rdtsc64();
    lapic_used = 0xFFFFFFFFull - (u64) lapic_rd(LAPIC_REG_TIMER_CUR);
    lapic_wr(LAPIC_REG_TIMER_INIT, 0);          /* stop */

    if (lapic_used == 0) {
        timer_counts_per_ms = 0;
        return 0;
    }
    timer_counts_per_ms = lapic_used / (window_us / 1000);
    /* Same window, so every busy-wait in the kernel stops guessing the TSC
       rate. Real machines are nowhere near the 2 GHz the old constant assumed. */
    if (tsc1 > tsc0) {
        timer_tsc_per_us = (tsc1 - tsc0) / window_us;
    }
    return 1;
}

u64 lapic_timer_tsc_per_us(void)
{
    return timer_tsc_per_us;
}

u64 lapic_timer_rate(void)
{
    return timer_counts_per_ms;
}

int lapic_timer_start(u32 hz)
{
    u64 per_tick;

    if (hz == 0) {
        return 0;
    }
    if (timer_counts_per_ms == 0) {
        /* Not calibrated: fall back to the 100 MHz bus clock / 16 divider,
           which is what most chipsets ship with. Ticks will be roughly right
           rather than exact; the boot log says so. */
        timer_counts_per_ms = 6250;
    }
    per_tick = (timer_counts_per_ms * 1000ull) / hz;
    if (per_tick < 16) {
        per_tick = 16;
    }
    if (per_tick > 0xFFFFFFFFull) {
        per_tick = 0xFFFFFFFFull;
    }

    lapic_wr(LAPIC_REG_TIMER_DIV, TIMER_DIV_16);
    lapic_wr(LAPIC_REG_TIMER_LVT, TIMER_MODE_PERIODIC | LAPIC_VEC_TIMER);
    lapic_wr(LAPIC_REG_TIMER_INIT, (u32) per_tick);
    timer_hz_now = hz;
    return 1;
}

u32 lapic_timer_hz(void)
{
    return timer_hz_now;
}

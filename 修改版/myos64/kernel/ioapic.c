#include "ioapic.h"
#include "acpi.h"
#include "types.h"

/* IOAPIC MMIO access. The chip exposes two registers through an index/data
   pair: IOREGSEL selects, IOWIN is the window. Everything else (version, pin
   count, redirection entries) lives behind the window. */

#define IOAPIC_REGSEL   0x00
#define IOAPIC_IOWIN    0x10
#define IOAPIC_ID       0x00
#define IOAPIC_VER      0x01
#define IOAPIC_ARB      0x02
#define IOAPIC_REDTBL   0x10

/* Redirection entry bits */
#define RDT_DELMOD_FIXED      (0u << 8)
#define RDT_DEST_LOGICAL      (0u << 11)   /* physical destination */
#define RDT_DELIVS            (1u << 12)   /* assert level interrupt */
#define RDT_INTPOL_LOW        (1u << 13)
#define RDT_TRIGGER_LEVEL     (1u << 15)
#define RDT_MASKED            (1u << 16)

struct ioapic_mmio {
    u64 base;
    u32 index;      /* which IOAPIC in the ACPI list */
    u32 version;
    u32 gsi_base;
    u32 gsi_count;
    u32 first_pin;  /* first redirection entry covered = gsi_base */
};

static struct ioapic_mmio ioaps[8];
static u32 ioap_n = 0;

static inline u32 mmio_read32(u64 addr)
{
    return *(volatile u32 *)(uptr) addr;
}

static inline void mmio_write32(u64 addr, u32 v)
{
    *(volatile u32 *)(uptr) addr = v;
}

static u32 ioap_read(struct ioapic_mmio *io, u32 reg)
{
    mmio_write32(io->base + IOAPIC_REGSEL, reg);
    return mmio_read32(io->base + IOAPIC_IOWIN);
}

static void ioap_write(struct ioapic_mmio *io, u32 reg, u32 v)
{
    mmio_write32(io->base + IOAPIC_REGSEL, reg);
    mmio_write32(io->base + IOAPIC_IOWIN, v);
}

/* The MADT gives one base address per IOAPIC; the GSI base of each (type 1
   entry offset +8) is needed to translate GSI -> (chip, pin). acpi.c only
   keeps the address, so the base is derived from the standard layout of a
   single-IOAPIC PC (gsi_base 0) and kept per chip for multi-IOAPIC boards in
   the order ACPI listed them. */
static void ioap_probe(void)
{
    u32 n = acpi_ioapic_count();
    u32 i;

    if (ioap_n != 0) {
        return;
    }
    if (n > 8) {
        n = 8;
    }
    for (i = 0; i < n; i++) {
        u64 base = acpi_ioapic_addr(i);
        struct ioapic_mmio *io;
        u32 ver;

        if (base == 0) {
            continue;
        }
        io = &ioaps[ioap_n];
        io->base      = base;
        io->index     = i;
        io->gsi_base  = (i == 0) ? 0 : 24 + (i - 1) * 24;  /* PC convention */
        ver = ioap_read(io, IOAPIC_VER);
        io->version   = ver & 0xFF;
        io->gsi_count = ((ver >> 16) & 0xFF) + 1;
        io->first_pin = io->gsi_base;
        ioap_n++;
    }
}

u32 ioapic_present(void)
{
    ioap_probe();
    return ioap_n != 0;
}

u32 ioapic_count(void)
{
    ioap_probe();
    return ioap_n;
}

static struct ioapic_mmio *ioap_for_gsi(u32 gsi, u32 *pin_out)
{
    u32 i;

    ioap_probe();
    for (i = 0; i < ioap_n; i++) {
        struct ioapic_mmio *io = &ioaps[i];
        if (gsi >= io->gsi_base && gsi < io->gsi_base + io->gsi_count) {
            if (pin_out) {
                *pin_out = gsi - io->gsi_base;
            }
            return io;
        }
    }
    return 0;
}

void ioapic_mask_all(void)
{
    u32 i, p;

    ioap_probe();
    for (i = 0; i < ioap_n; i++) {
        struct ioapic_mmio *io = &ioaps[i];
        for (p = 0; p < io->gsi_count; p++) {
            u32 reg = IOAPIC_REDTBL + p * 2;
            u32 lo  = ioap_read(io, reg);
            lo |= RDT_MASKED;
            ioap_write(io, reg, lo);
            ioap_write(io, reg + 1, 0);
        }
    }
}

static void ioap_write_entry(u32 gsi, u32 lo, u32 hi)
{
    u32 pin = 0;
    struct ioapic_mmio *io = ioap_for_gsi(gsi, &pin);
    u32 reg;

    if (io == 0) {
        return;
    }
    reg = IOAPIC_REDTBL + pin * 2;
    /* destination first, then the low half with the mask bit set, so the pin
       never fires with a half-written entry */
    ioap_write(io, reg + 1, hi);
    ioap_write(io, reg, lo | RDT_MASKED);
    ioap_write(io, reg, lo);
}

void ioapic_mask_irq(u32 irq, int masked)
{
    u32 gsi = acpi_irq_gsi(irq);
    u32 pin = 0;
    struct ioapic_mmio *io = ioap_for_gsi(gsi, &pin);
    u32 reg, lo;

    if (io == 0) {
        return;
    }
    reg = IOAPIC_REDTBL + pin * 2;
    lo  = ioap_read(io, reg);
    if (masked) {
        lo |= RDT_MASKED;
    } else {
        lo &= ~RDT_MASKED;
    }
    ioap_write(io, reg, lo);
}

int ioapic_route_irq(u32 irq, u8 vector, u32 dest_apic)
{
    u32 gsi   = acpi_irq_gsi(irq);
    u16 flags = acpi_irq_flags(irq);
    u32 lo, hi;
    u32 pin = 0;

    if (ioap_for_gsi(gsi, &pin) == 0) {
        return -1;
    }

    lo = (u32) vector;              /* fixed delivery, physical destination */
    lo |= RDT_DELMOD_FIXED;
    lo |= RDT_DEST_LOGICAL;         /* physical */
    /* ACPI polarity: 1 = active high, 3 = active low; 0 = bus default (high) */
    if ((flags & 3) == 3) {
        lo |= RDT_INTPOL_LOW;
    }
    /* ACPI trigger: 1 = edge, 3 = level; 0 = bus default (edge for ISA) */
    if ((flags & 0x0C) == 0x0C) {
        lo |= RDT_TRIGGER_LEVEL | RDT_DELIVS;
    }
    hi = (dest_apic & 0xFF) << 24;

    ioap_write_entry(gsi, lo, hi);
    return 0;
}

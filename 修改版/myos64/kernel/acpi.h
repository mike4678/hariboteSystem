#ifndef MYOS_ACPI_H
#define MYOS_ACPI_H
#include "types.h"

/* Ceiling on logical CPUs the kernel will manage. Sized for a 2-socket server
   (up to 256 threads); APIC ids themselves must still be < PERCPU_MAX. */
#define MAX_CPU 256

/* Per-CPU topology record. package/core/smt come from the CPUID extended
 * topology leaf (0x1F, else 0x0B) and are mapped onto the MADT APIC ids:
 *   package = apic >> pkg_shift
 *   core    = (apic >> core_shift) & (package-span mask)
 *   smt     = apic & ((1 << smt_shift) - 1)
 * ecore marks an efficiency core (hybrid CPUs: P-core/E-core split). */
struct cpu_topo {
    u8  apic_id;
    u8  acpi_id;      /* ACPI processor id (MADT LAPIC offset 2) */
    u32 flags;        /* MADT flags: bit0 enabled, bit1 online-capable */
    u8  package;      /* socket / module id */
    u8  core;         /* physical core id within package */
    u8  smt;          /* SMT thread id within core */
    u8  ecore;        /* 1 = efficiency core (Intel Atom class) */
};

void  acpi_init(void);
u32   acpi_cpu_count(void);      /* present CPUs with enabled LAPIC entries */
u32   acpi_cpu_skipped(void);    /* MADT entries dropped because MAX_CPU was hit */
u8    acpi_cpu_apic_id(u32 i);   /* APIC ID of the i-th present CPU */
u8    acpi_cpu_acpi_id(u32 i);
u32   acpi_cpu_flags(u32 i);
struct cpu_topo *acpi_cpu_topo(u32 i);
struct cpu_topo *acpi_cpu_by_apic(u32 apic_id);

/* Topology layer accessors (valid after acpi_init). */
u8    acpi_cpu_package(u32 i);
u8    acpi_cpu_core(u32 i);
u8    acpi_cpu_smt(u32 i);
u8    acpi_cpu_is_ecore(u32 i);
u8    acpi_is_ecore_apic(u32 apic_id);
u8    acpi_smt_sibling(u32 apic_id);   /* sibling thread's APIC id, 0xFF = none */

/* Probe report: 1 = CPUID 0x1F, 2 = CPUID 0x0B, 3 = CPUID.1 fallback. */
u32   acpi_topo_source(void);
const char *acpi_topo_source_name(void);
u32   acpi_smt_shift(void);
u32   acpi_core_shift(void);
u32   acpi_pkg_shift(void);
u32   acpi_hybrid(void);         /* 1 = hybrid P/E topology detected */

u64   acpi_lapic_base(void);     /* physical LAPIC base from MADT */
u32   acpi_ioapic_count(void);
u64   acpi_ioapic_addr(u32 i);

/* MADT interrupt source override. flags follow the ACPI encoding:
   bits 0-1 polarity (0 bus default, 1 active high, 3 active low),
   bits 2-3 trigger (0 bus default, 1 edge, 3 level). */
struct irq_iso {
    u8  bus;
    u8  source;      /* ISA IRQ number */
    u32 gsi;
    u16 flags;
};

u32                   acpi_iso_count(void);
const struct irq_iso *acpi_iso(u32 i);
u32                   acpi_irq_gsi(u32 irq);      /* identity when no override */
u16                   acpi_irq_flags(u32 irq);    /* 0 when no override */

#endif

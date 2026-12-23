#include "acpi.h"
#include "kstring.h"
#include "asm64.h"
#include "console.h"

/* ACPI table discovery: locate RSDP, walk RSDT/XSDT, parse MADT for
   present CPUs, the LAPIC base and IOAPICs. Read-only enumeration;
   AP bring-up and interrupt-vector wiring are later steps. */

extern void cpu_cpuid(u32 leaf, u32 out[4]);

static u32  cpu_count = 0;
static u32  cpu_skipped = 0;   /* enabled MADT entries past MAX_CPU */
static struct cpu_topo cpu_tbl[MAX_CPU];
static u64  lapic_base = 0;

/* Topology layer derived from CPUID extended topology (0x1F -> 0x0B -> leaf 1
   fallback). APIC ids are decoded as package/core/SMT thread by shifts. */
static u32 topo_src   = 3;
static u32 smt_shift  = 0;
static u32 core_shift = 0;
static u32 pkg_shift  = 8;
static u32 hybrid     = 0;

#define MAX_IOAPIC 8
static u64  ioapic[MAX_IOAPIC];
static u32  ioapic_count = 0;

/* MADT interrupt source overrides (type 2): legacy IRQ -> GSI, polarity and
   trigger mode. Kept small; boards rarely have more than a handful. */
#define MAX_ISO 24
static struct irq_iso iso[MAX_ISO];
static u32  iso_count = 0;

/* ---- CPUID extended topology probe -------------------------------------
 * Leaf 0x1F (V2 extended topology) is preferred, then 0x0B. Subleaf ECX holds
 * level type / level number, EAX the shift, EBX the logical count at that
 * level. Level type 1 = SMT thread, 2 = physical core; the highest valid level
 * acts as the package boundary. */
static void topo_probe(void)
{
    u32 o[4];
    u32 shift[8];
    u32 cnt[8];
    u32 typ[8];
    u32 i, nlev = 0, leaf = 0, maxleaf;

    for (i = 0; i < 8; i++) {
        shift[i] = 0;
        cnt[i]   = 0;
        typ[i]   = 0;
    }

    cpu_cpuid(0, o);
    maxleaf = o[0];

    if (maxleaf >= 0x1F) {
        leaf = 0x1F;
    } else if (maxleaf >= 0x0B) {
        leaf = 0x0B;
    }

    if (leaf != 0) {
        for (i = 0; i < 8; i++) {
            u32 lv;
            cpu_cpuid_s(leaf, i, o);
            if ((o[1] & 0xFFFF) == 0) {
                break;                       /* level count 0 = end of stack */
            }
            lv = (o[2] >> 8) & 0xFF;
            if (lv >= 8) {
                lv = 7;
            }
            shift[lv] = o[0] & 0x1F;
            cnt[lv]   = o[1] & 0xFFFF;
            typ[lv]   = (o[2] >> 8) & 0xFF;
            kprintf("  topo leaf=%x lv=%u type=%u shift=%u count=%u\n",
                    leaf, lv, typ[lv], shift[lv], cnt[lv]);
            nlev++;
        }
    }

    if (nlev != 0) {
        /* Derive the field widths from the reported logical-processor counts.
           The raw "shift" field is not portable (QEMU reports a core-level
           shift that does not match its dense APIC ids), while counts describe
           the hierarchy directly: type 1 = threads per core, type 2 = logical
           processors at core level, highest level = package span. */
        u32 smt_cnt = 1, core_cnt = 0, cores, core_bits;

        for (i = 0; i < 8; i++) {
            if (cnt[i] == 0) {
                continue;
            }
            if (typ[i] == 1) {
                smt_cnt = cnt[i];
            } else if (typ[i] == 2) {
                core_cnt = cnt[i];
            }
            kprintf("  topo lv%u type=%u shift=%u count=%u\n",
                    i, typ[i], shift[i], cnt[i]);
        }
        if (core_cnt < smt_cnt) {
            core_cnt = smt_cnt;
        }

        smt_shift = 0;
        while (smt_shift < 8 && (1u << (smt_shift + 1)) <= smt_cnt) {
            smt_shift++;
        }
        cores = core_cnt / smt_cnt;
        core_bits = 0;
        while (core_bits < 8 && (1u << (core_bits + 1)) <= cores) {
            core_bits++;
        }
        core_shift = smt_shift;
        pkg_shift  = smt_shift + core_bits;
        if (pkg_shift <= core_shift && cpu_count > 1) {
            pkg_shift = core_shift + 1;
        }
        topo_src = (leaf == 0x1F) ? 1 : 2;
    } else {
        /* Fallback: CPUID.1 EBX[23:16] logical processor count. Assume all
           logical processors are SMT threads of one package. */
        u32 lpc;
        cpu_cpuid(1, o);
        lpc = (o[1] >> 16) & 0xFF;
        if (lpc == 0) {
            lpc = 1;
        }
        smt_shift = 0;
        while (smt_shift < 16 && (1u << (smt_shift + 1)) <= lpc) {
            smt_shift++;
        }
        core_shift = smt_shift;
        pkg_shift  = (smt_shift < 8) ? 8 : (smt_shift + 1);
        topo_src   = 3;
    }

    hybrid = 0;
    if (maxleaf >= 7) {
        cpu_cpuid_s(7, 0, o);
        if ((o[3] >> 15) & 1) {              /* hybrid P/E topology present */
            hybrid = 1;
        }
    }
}

static void topo_apply(void)
{
    u32 i;
    for (i = 0; i < cpu_count; i++) {
        struct cpu_topo *t = &cpu_tbl[i];
        u32 id = t->apic_id;
        u32 span = (pkg_shift > core_shift) ? (pkg_shift - core_shift) : 0;

        t->package = (u8)(id >> pkg_shift);
        t->core    = (u8)((id >> core_shift) & ((1u << span) - 1u));
        t->smt     = (u8)(smt_shift ? (id & ((1u << smt_shift) - 1u)) : 0);
        t->ecore   = 0;

        if (hybrid) {
            /* CPUID.1A EAX[7:0]: 0x20 = P-core (Intel Core),
               0x40 = E-core (Intel Atom class). */
            u32 o[4];
            cpu_cpuid_s(0x1A, 0, o);
            if ((o[0] & 0xFF) == 0x40) {
                t->ecore = 1;
            }
        }
    }
}

static int rsdp_signature(const u8 *p)
{
    return p[0] == 'R' && p[1] == 'S' && p[2] == 'D' && p[3] == ' ' &&
           p[4] == 'P' && p[5] == 'T' && p[6] == 'R' && p[7] == ' ';
}

static int rsdp_check(const u8 *p)
{
    u8 sum = 0;
    int i;
    for (i = 0; i < 20; i++) {
        sum += p[i];
    }
    return sum == 0;
}

static const u8 *find_rsdp(void)
{
    u64 addr;
    u16 ebda_seg = *(volatile u16 *)0x40E;

    if (ebda_seg != 0) {
        u32 ebda = (u32) ebda_seg * 16;
        for (addr = ebda; addr < ebda + 1024; addr += 16) {
            const u8 *p = (const u8 *) addr;
            if (rsdp_signature(p) && rsdp_check(p)) {
                return p;
            }
        }
    }
    for (addr = 0xE0000; addr < 0x100000; addr += 16) {
        const u8 *p = (const u8 *) addr;
        if (rsdp_signature(p) && rsdp_check(p)) {
            return p;
        }
    }
    return 0;
}

static const u8 *find_madt(const u8 *rsdp)
{
    u8 rev = rsdp[15];
    const u8 *tbl;
    u32 i, n;

    if (rev >= 2) {
        u64 xsdt = *(const u64 *)(rsdp + 24);
        tbl = (const u8 *) xsdt;
        if (tbl == 0) {
            return 0;
        }
        n = (*(const u32 *)(tbl + 4) - 36) / 8;
        for (i = 0; i < n; i++) {
            u64 t = *(const u64 *)(tbl + 36 + i * 8);
            if (*(const u32 *) (u64) t == 0x43495041) {   /* "APIC" */
                return (const u8 *) (u64) t;
            }
        }
    } else {
        u32 rsdt = *(const u32 *)(rsdp + 16);
        tbl = (const u8 *) (u64) rsdt;
        if (tbl == 0) {
            return 0;
        }
        n = (*(const u32 *)(tbl + 4) - 36) / 4;
        for (i = 0; i < n; i++) {
            u32 t = *(const u32 *)(tbl + 36 + i * 4);
            if (*(const u32 *) (u64) t == 0x43495041) {
                return (const u8 *) (u64) t;
            }
        }
    }
    return 0;
}

void acpi_init(void)
{
    const u8 *rsdp = find_rsdp();
    const u8 *madt;
    u32 len, off;

    if (rsdp == 0) {
        return;
    }
    madt = find_madt(rsdp);
    if (madt == 0) {
        return;
    }

    lapic_base = (u64) *(const u32 *)(madt + 0x24);
    len = *(const u32 *)(madt + 4);
    off = 0x2C;

    while (off + 2 <= len) {
        u8 type = madt[off];
        u8 alen = madt[off + 1];
        u32 flags;

        if (alen < 2 || off + alen > len) {
            break;
        }
        if (type == 0 && alen >= 8) {            /* Processor LAPIC */
            flags = *(const u32 *)(madt + off + 4);
            if (flags & 1) {
                if (cpu_count < MAX_CPU) {
                    struct cpu_topo *t = &cpu_tbl[cpu_count++];
                    t->apic_id  = madt[off + 3];
                    t->acpi_id  = madt[off + 2];
                    t->flags    = flags;
                    t->package  = 0;
                    t->core     = 0;
                    t->smt      = 0;
                    t->ecore    = 0;
                } else {
                    cpu_skipped++;
                }
            }
        } else if (type == 9 && alen >= 16) {    /* x2APIC Processor LAPIC */
            flags = *(const u32 *)(madt + off + 8);
            if (flags & 1) {
                if (cpu_count < MAX_CPU) {
                    struct cpu_topo *t = &cpu_tbl[cpu_count++];
                    t->apic_id  = (u8)(*(const u32 *)(madt + off + 4) & 0xFF);
                    t->acpi_id  = madt[off + 2];
                    t->flags    = flags;
                    t->package  = 0;
                    t->core     = 0;
                    t->smt      = 0;
                    t->ecore    = 0;
                } else {
                    cpu_skipped++;
                }
            }
        } else if (type == 1 && alen >= 12) {   /* IOAPIC */
            if (ioapic_count < MAX_IOAPIC) {
                ioapic[ioapic_count++] = (u64) *(const u32 *)(madt + off + 4);
            }
        } else if (type == 2 && alen >= 8) {    /* interrupt source override */
            /* 0 = ISA IRQ n maps to GSI n. The override table is what makes a
               legacy IRQ usable on boards where the 8259 lines are wired to
               non-identity GSIs (IRQ0 -> GSI2 is the common one). */
            if (iso_count < MAX_ISO) {
                struct irq_iso *o = &iso[iso_count++];
                o->bus    = madt[off + 2];
                o->source = (u8) madt[off + 3];
                o->gsi    = *(const u32 *)(madt + off + 4);
                o->flags  = *(const u16 *)(madt + off + 8);
            }
        }
        off += alen;
    }

    /* Map APIC ids onto the package / core / SMT-thread hierarchy. */
    topo_probe();
    topo_apply();
}

u32 acpi_topo_source(void)
{
    return topo_src;
}

const char *acpi_topo_source_name(void)
{
    switch (topo_src) {
    case 1:  return "CPUID.1F (V2 extended topology)";
    case 2:  return "CPUID.0B (extended topology)";
    default: return "CPUID.1 logical-count fallback";
    }
}

u32 acpi_smt_shift(void)
{
    return smt_shift;
}

u32 acpi_core_shift(void)
{
    return core_shift;
}

u32 acpi_pkg_shift(void)
{
    return pkg_shift;
}

u32 acpi_hybrid(void)
{
    return hybrid;
}

u32 acpi_cpu_count(void)
{
    return cpu_count;
}

u32 acpi_cpu_skipped(void)
{
    return cpu_skipped;
}

struct cpu_topo *acpi_cpu_topo(u32 i)
{
    if (i < cpu_count) {
        return &cpu_tbl[i];
    }
    return 0;
}

u8 acpi_cpu_apic_id(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->apic_id : 0xFF;
}

u8 acpi_cpu_acpi_id(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->acpi_id : 0xFF;
}

u32 acpi_cpu_flags(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->flags : 0;
}

struct cpu_topo *acpi_cpu_by_apic(u32 apic_id)
{
    u32 i;
    for (i = 0; i < cpu_count; i++) {
        if (cpu_tbl[i].apic_id == apic_id) {
            return &cpu_tbl[i];
        }
    }
    return 0;
}

u8 acpi_cpu_package(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->package : 0xFF;
}

u8 acpi_cpu_core(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->core : 0xFF;
}

u8 acpi_cpu_smt(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->smt : 0xFF;
}

u8 acpi_cpu_is_ecore(u32 i)
{
    struct cpu_topo *t = acpi_cpu_topo(i);
    return t ? t->ecore : 0;
}

u8 acpi_is_ecore_apic(u32 apic_id)
{
    struct cpu_topo *t = acpi_cpu_by_apic(apic_id);
    return t ? t->ecore : 0;
}

/* Sibling SMT thread sharing the same physical core, 0xFF when the core has a
   single thread (or the id is unknown). */
u8 acpi_smt_sibling(u32 apic_id)
{
    struct cpu_topo *self = acpi_cpu_by_apic(apic_id);
    u32 i;
    if (self == 0 || smt_shift == 0) {
        return 0xFF;
    }
    for (i = 0; i < cpu_count; i++) {
        struct cpu_topo *t = &cpu_tbl[i];
        if (t->apic_id != apic_id &&
            t->package == self->package && t->core == self->core) {
            return t->apic_id;
        }
    }
    return 0xFF;
}

u64 acpi_lapic_base(void)
{
    return lapic_base;
}

u32 acpi_ioapic_count(void)
{
    return ioapic_count;
}

u64 acpi_ioapic_addr(u32 i)
{
    if (i < ioapic_count) {
        return ioapic[i];
    }
    return 0;
}

u32 acpi_iso_count(void)
{
    return iso_count;
}

const struct irq_iso *acpi_iso(u32 i)
{
    if (i < iso_count) {
        return &iso[i];
    }
    return 0;
}

u32 acpi_irq_gsi(u32 irq)
{
    u32 i;
    for (i = 0; i < iso_count; i++) {
        if (iso[i].source == (u8) irq && iso[i].bus == 0) {
            return iso[i].gsi;
        }
    }
    return irq;                 /* no override: ISA IRQ n is GSI n */
}

u16 acpi_irq_flags(u32 irq)
{
    u32 i;
    for (i = 0; i < iso_count; i++) {
        if (iso[i].source == (u8) irq && iso[i].bus == 0) {
            return iso[i].flags;
        }
    }
    return 0;
}

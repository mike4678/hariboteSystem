/* ahci.c : AHCI (SATA) host controller, ATAPI + ATA over DMA (Alpha 1.82, D2)
 *
 * D2 asks for one thing above the rest: the disc must not care which wire it
 * arrived on. The IDE PACKET driver (cdrom.c) and this one both register a
 * `struct blkdev`, and the ISO9660 layer above only ever sees (device, lba).
 *
 * Everything here is polled on purpose. The 64-bit IRQ router still owns only
 * IRQ1/IRQ12 (PS/2), so an AHCI MSI/legacy interrupt would have nowhere to
 * land; PxCI completion polling is what real boot loaders and the 32-bit line
 * do as well, and it keeps the driver usable before the scheduler exists.
 *
 * Layout facts worth remembering (AHCI 1.3.1):
 *   - HBA registers: CAP 0x00, GHC 0x04 (bit31 AE), PI 0x0C, VS 0x10.
 *   - one 128-byte register block per port at 0x100 + 0x80*port.
 *   - PxCLB/PxFB must be 1KB/256B aligned: 4 KiB frames from mm_alloc_frame()
 *     satisfy both and are identity mapped, so the physical address is the
 *     pointer (same rule the rest of this kernel uses).
 *   - a command is: 32-byte header (CFIS length, direction, PRDT length) in the
 *     command list, then the 256-byte command table (CFIS 0x00, ACMD 0x40,
 *     PRDT 0x80). Writing bit 0 of PxCI starts it; PxCI clears on completion.
 *   - ATAPI is ATA command 0xA0 with a 12-byte CDB in the ACMD area and the
 *     DMA bit (feature 0x01) when data moves. IDENTIFY PACKET DEVICE (0xA1) is
 *     a plain ATA command on the same port.
 */
#include "ahci.h"
#include "blk.h"
#include "cdrom.h"
#include "paging.h"
#include "mm.h"
#include "kstring.h"
#include "console.h"
#include "asm64.h"

/* --- HBA registers --- */
#define HBA_CAP   0x00
#define HBA_GHC   0x04
#define HBA_PI    0x0C
#define HBA_VS    0x10

/* --- port registers (relative to 0x100 + 0x80*port) --- */
#define P_CLB     0x00
#define P_CLBU    0x04
#define P_FB      0x08
#define P_FBU     0x0C
#define P_IS      0x10
#define P_IE      0x14
#define P_CMD     0x18
#define P_TFD     0x20
#define P_SIG     0x24
#define P_SSTS    0x28
#define P_SCTL    0x2C
#define P_SERR    0x30
#define P_SACT    0x34
#define P_CI      0x38

#define CMD_ST    0x00000001
#define CMD_SUD   0x00000002
#define CMD_POD   0x00000004
#define CMD_FRE   0x00000010
#define CMD_FR    0x00004000
#define CMD_CR    0x00008000

#define TFD_ERR   0x00000001
#define TFD_DF    0x00000020
#define TFD_BSY   0x00000080
#define TFD_DRQ   0x00000008

#define IS_TFES   0x40000000
#define IS_HBFS   0x10000000
#define IS_IFS    0x10000000
#define IS_PSS    0x08000000

#define SIG_ATA   0x00000101
#define SIG_ATAPI 0xeb140101
#define SIG_PM    0x96690101

#define AHCI_MAX_PORT 32
#define AHCI_MAX_DEV  4

/* 1 = mapped, 0 = not (BAR not implemented) */
static u8 *abar;                 /* MMIO base, identity mapped */
static u32 abar_pa;
static int ahci_nports;

struct aport {
    int   idx;
    u32   sig;
    u8   *clb;
    u8   *fis;
    u8   *ct;
    u8   *dbuf;
    u32   clb_pa, fis_pa, ct_pa, dbuf_pa;
    int   atapi;
    u32   nsec;                  /* ATA: 512B sectors; ATAPI: 2048B blocks */
    char  model[41];
    int   media;
    u32   gen;
    struct blkdev *dev;
};

static struct aport aport_tab[AHCI_MAX_DEV];
static int aport_n;
static char ahci_errbuf[64];

const char *ahci_last_error(void) { return ahci_errbuf; }
int ahci_ports(void)              { return ahci_nports; }

static void set_err(const char *s)
{
    kstrcpy(ahci_errbuf, s, 64);
}

/* --- MMIO access: the kernel identity map covers the first 4 GiB, so the
   ABAR pointer is the physical address. --- */
static u32 mr(u32 off)              { return *(volatile u32 *) (abar + off); }
static void mw(u32 off, u32 v)      { *(volatile u32 *) (abar + off) = v; }

static u32 prd(u32 p, u32 off)      { return mr(0x100 + p * 0x80 + off); }
static void pwr(u32 p, u32 off, u32 v) { mw(0x100 + p * 0x80 + off, v); }

/* --- PCI config space, mechanism #1 --- */
static u32 pci_rd(u8 bus, u8 dev, u8 fn, u8 off)
{
    u32 a = 0x80000000u | ((u32) bus << 16) | ((u32) dev << 11) |
            ((u32) fn << 8) | (u32) (off & 0xfc);

    io_outl(0xcf8, a);
    return io_inl(0xcfc);
}

static void pci_wr(u8 bus, u8 dev, u8 fn, u8 off, u32 v)
{
    u32 a = 0x80000000u | ((u32) bus << 16) | ((u32) dev << 11) |
            ((u32) fn << 8) | (u32) (off & 0xfc);

    io_outl(0xcf8, a);
    io_outl(0xcfc, v);
}

/* Walk every bus/device/function looking for class 01 subclass 06 progif 01. */
static int pci_find_ahci(u8 *pb, u8 *pd, u8 *pf)
{
    int bus, dev, fn;
    u32 id, cls;

    for (bus = 0; bus < 256; bus++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                id = pci_rd((u8) bus, (u8) dev, (u8) fn, 0x00);
                if ((id & 0xffff) == 0xffff) {
                    if (fn == 0) {
                        break;
                    }
                    continue;
                }
                cls = pci_rd((u8) bus, (u8) dev, (u8) fn, 0x08);
                if ((cls >> 24) == 0x01 && ((cls >> 16) & 0xff) == 0x06 &&
                    ((cls >> 8) & 0xff) == 0x01) {
                    *pb = (u8) bus;
                    *pd = (u8) dev;
                    *pf = (u8) fn;
                    return 0;
                }
            }
        }
    }
    return -1;
}

/* Map [pa,pa+len) uncached in the kernel PML4 (MMIO must not sit in WB pages).
   Best effort: if the split fails we keep the identity mapping and go on. */
static void map_mmio_uc(u64 pa, u32 len)
{
    u64 *pml4 = pg_kernel_pml4();
    u64 va = pa & ~0xfffULL;
    u64 end = (pa + (u64) len + 0xfffULL) & ~0xfffULL;
    u64 old;

    while (va < end) {
        if (pg_translate(pml4, va) != 0) {
            if (pg_unmap(pml4, va, &old) != 0) {
                va += 0x1000;
                continue;
            }
        }
        if (pg_map(pml4, va, va, PG_W | PG_PCD | PG_PWT) != 0) {
            return;
        }
        va += 0x1000;
    }
}

/* --- frame allocation with a physical address (identity mapped) --- */
static int alloc_frames(u8 **pp, u32 *ppa)
{
    void *f = mm_alloc_frame();

    if (f == 0) {
        return -1;
    }
    kmemset(f, 0, 4096);
    *pp  = (u8 *) f;
    *ppa = (u32) (u64) f;
    return 0;
}

static int port_setup(struct aport *p)
{
    u32 cmd;
    int i;

    /* stop the engines before touching CLB / FB */
    cmd = prd((u32) p->idx, P_CMD);
    pwr((u32) p->idx, P_CMD, cmd & ~CMD_ST);
    for (i = 0; i < 100000; i++) {
        if ((prd((u32) p->idx, P_CMD) & CMD_CR) == 0) {
            break;
        }
    }
    cmd = prd((u32) p->idx, P_CMD);
    pwr((u32) p->idx, P_CMD, cmd & ~CMD_FRE);
    for (i = 0; i < 100000; i++) {
        if ((prd((u32) p->idx, P_CMD) & CMD_FR) == 0) {
            break;
        }
    }
    if (alloc_frames(&p->clb, &p->clb_pa) != 0 ||
        alloc_frames(&p->fis, &p->fis_pa) != 0 ||
        alloc_frames(&p->ct, &p->ct_pa) != 0 ||
        alloc_frames(&p->dbuf, &p->dbuf_pa) != 0) {
        return -1;
    }
    pwr((u32) p->idx, P_CLB, p->clb_pa);
    pwr((u32) p->idx, P_CLBU, 0);
    pwr((u32) p->idx, P_FB, p->fis_pa);
    pwr((u32) p->idx, P_FBU, 0);
    pwr((u32) p->idx, P_SERR, 0xffffffff);
    pwr((u32) p->idx, P_IS, 0xffffffff);
    pwr((u32) p->idx, P_IE, 0);
    /* start: FIS receive first, then the command engine */
    cmd = prd((u32) p->idx, P_CMD);
    pwr((u32) p->idx, P_CMD, cmd | CMD_FRE | CMD_SUD | CMD_POD);
    cmd = prd((u32) p->idx, P_CMD);
    pwr((u32) p->idx, P_CMD, cmd | CMD_ST);
    return 0;
}

static void wr32(u8 *p, u32 v)
{
    p[0] = (u8) (v & 0xff);
    p[1] = (u8) ((v >> 8) & 0xff);
    p[2] = (u8) ((v >> 16) & 0xff);
    p[3] = (u8) ((v >> 24) & 0xff);
}

/* One command, slot 0, polled to completion.
   cfis: 16 or 20 bytes of register FIS (already built by the caller).
   acmd: 12-byte ATAPI CDB, or 0 for a plain ATA command.
   buf/bytes: DMA data area (device -> host unless write != 0). */
static int port_exec(struct aport *p, const u8 *cfis, int cfis_len,
                     const u8 *acmd, int acmd_len,
                     void *buf, u32 bytes, int write)
{
    u8 *hdr, *ct;
    u32 ci, is, tfd;
    int i, prdtl = 0;

    if (bytes > 0 && bytes > 4096) {
        return -1;
    }
    hdr = p->clb;                        /* slot 0 */
    ct  = p->ct;
    kmemset(hdr, 0, 32);
    kmemset(ct, 0, 256);
    kmemcpy(ct, cfis, (u32) cfis_len);
    if (acmd != 0 && acmd_len > 0) {
        kmemcpy(ct + 0x40, acmd, (u32) acmd_len);
    }
    if (bytes > 0) {
        prdtl = 1;
        /* PRDT entry: data base, byte count - 1, flags */
        wr32(ct + 0x80 + 0, p->dbuf_pa);
        wr32(ct + 0x80 + 4, 0);
        wr32(ct + 0x80 + 8, 0);
        wr32(ct + 0x80 + 12, bytes - 1);
    }
    if (write != 0 && bytes > 0) {
        kmemcpy(p->dbuf, buf, bytes);
    }
    /* header: CFIS length in dwords, direction bit6, PRDT length */
    wr32(hdr + 0,  ((u32) (cfis_len / 4) & 0x1f) | (write ? 0x40u : 0) |
                   ((u32) prdtl << 16));
    wr32(hdr + 4,  0);
    wr32(hdr + 8,  p->ct_pa);
    wr32(hdr + 12, 0);

    pwr((u32) p->idx, P_IS, 0xffffffff);
    pwr((u32) p->idx, P_CI, 1);
    for (i = 0; i < 4000000; i++) {
        ci = prd((u32) p->idx, P_CI);
        if ((ci & 1) == 0) {
            break;
        }
    }
    is  = prd((u32) p->idx, P_IS);
    tfd = prd((u32) p->idx, P_TFD);
    if ((ci & 1) != 0) {
        set_err("ahci: command timeout");
        kprintf("AHCI: timeout port=%d is=0x%x tfd=0x%x ci=0x%x acmd=%d bytes=%u\n",
                p->idx, is, tfd, ci, (acmd != 0) ? acmd[0] : -1, bytes);
        return -2;
    }
    if ((is & IS_TFES) != 0 || (tfd & (TFD_ERR | TFD_DF)) != 0) {
        set_err("ahci: task file error");
        kprintf("AHCI: tfe port=%d is=0x%x tfd=0x%x acmd=%d bytes=%u\n",
                p->idx, is, tfd, (acmd != 0) ? acmd[0] : -1, bytes);
        pwr((u32) p->idx, P_IS, 0xffffffff);
        return -3;
    }
    if (write == 0 && bytes > 0) {
        kmemcpy(buf, p->dbuf, bytes);
    }
    return 0;
}

/* H2D register FIS builder. 20 bytes: the 16 the ATA spec defines plus the
   aux dword AHCI's CFIS window carries. Byte 1 holds C (bit 7, "update the
   command register") and A (bit 5, "this is an ATAPI command"); libata sets
   both and controllers are allowed to trust them. */
static void fis_h2d(u8 *f, u8 cmd, u8 feat, u8 cnt, u32 lba, u8 dev, int atapi)
{
    kmemset(f, 0, 20);
    f[0] = 0x27;                        /* FIS type: host to device */
    f[1] = (u8) (0x80 | (atapi ? 0x20 : 0));  /* C=1; A=1 marks an ATAPI command */
    f[2] = cmd;
    f[3] = feat;
    f[4] = (u8) (lba & 0xff);
    f[5] = (u8) ((lba >> 8) & 0xff);
    f[6] = (u8) ((lba >> 16) & 0xff);
    f[7] = dev;
    f[8] = (u8) ((lba >> 24) & 0xff);
    f[9] = 0;
    f[10] = 0;
    f[11] = 0;
    f[12] = cnt;
    f[13] = 0;
    f[14] = 0;
    f[15] = 0;
}

/* --- ATAPI packet on this port --- */
static int atapi_packet(struct aport *p, const u8 *cdb, void *buf, u32 bytes)
{
    u8 f[20];

    fis_h2d(f, 0xa0, (bytes > 0) ? 0x01 : 0x00, 0, 0, 0, 1);  /* 0x01 = DMA */
    return port_exec(p, f, 20, cdb, 12, buf, bytes, 0);
}

static void atapi_sense(struct aport *p, int *key, int *asc)
{
    u8 cdb[12], b[18];
    int i;

    for (i = 0; i < 12; i++) {
        cdb[i] = 0;
    }
    cdb[0] = 0x03;
    cdb[4] = 18;
    *key = 0;
    *asc = 0;
    if (atapi_packet(p, cdb, b, 18) != 0) {
        return;
    }
    *key = b[2] & 0x0f;
    *asc = b[12];
}

/* IDENTIFY (0xA1 for packet devices, 0xEC for ATA disks) -> model string */
static int port_identify(struct aport *p)
{
    u8 f[20];
    u8 *w;
    int i, pc = 0, nz = 0;

    fis_h2d(f, (u8) (p->atapi ? 0xa1 : 0xec), 0, 0, 0, 0, 0);
    if (port_exec(p, f, 16, 0, 0, p->dbuf, 512, 0) != 0) {
        return -1;
    }
    w = p->dbuf;
    for (i = 0; i < 256; i++) {
        u32 word = (u32) w[i * 2] | ((u32) w[i * 2 + 1] << 8);

        if (word != 0 && word != 0xffff) {
            nz++;
        }
        if (i >= 27 && i <= 46) {
            p->model[(i - 27) * 2]      = (char) ((word >> 8) & 0xff);
            p->model[(i - 27) * 2 + 1]  = (char) (word & 0xff);
        }
    }
    p->model[40] = 0;
    for (i = 39; i >= 0; i--) {         /* trim the padding, keep inner spaces */
        if (p->model[i] == ' ' || p->model[i] == 0) {
            p->model[i] = 0;
        } else {
            break;
        }
    }
    for (i = 0; i < 40 && p->model[i] != 0; i++) {
        if (p->model[i] >= 0x20 && p->model[i] < 0x7f) {
            pc++;
        }
    }
    if (nz < 8 || pc < 4) {
        return -2;                      /* floating port: nothing real there */
    }
    return 0;
}

/* --- blk_ops for an optical device on this port --- */
static int ahci_cd_read(struct blkdev *d, u32 lba, void *buf)
{
    struct aport *p = (struct aport *) d->ctx;
    u8 cdb[12];
    int i;

    for (i = 0; i < 12; i++) {
        cdb[i] = 0;
    }
    cdb[0] = 0x28;                      /* READ(10) */
    cdb[2] = (u8) ((lba >> 24) & 0xff);
    cdb[3] = (u8) ((lba >> 16) & 0xff);
    cdb[4] = (u8) ((lba >> 8) & 0xff);
    cdb[5] = (u8) (lba & 0xff);
    cdb[8] = 1;
    if (atapi_packet(p, cdb, p->dbuf, 2048) != 0) {
        return -1;
    }
    kmemcpy(buf, p->dbuf, 2048);
    d->blocks = p->nsec;
    return 0;
}

static int ahci_cd_media(struct blkdev *d)
{
    struct aport *p = (struct aport *) d->ctx;
    u8 cdb[12], cap[8];
    int i, key, asc, rt;
    u32 blocks;

    /* QEMU's AHCI model never completes a zero-data ATAPI PACKET (TEST UNIT
       READY / START STOP UNIT leave PxCI set), so readiness is probed with
       READ CAPACITY instead: it carries data, answers in one command, and its
       failure carries the same "no medium" sense an empty tray would give. */
    for (i = 0; i < 12; i++) {
        cdb[i] = 0;
    }
    cdb[0] = 0x25;                      /* READ CAPACITY(10) */
    rt = atapi_packet(p, cdb, cap, 8);
    if (rt == 0) {
        blocks = ((u32) cap[0] << 24) | ((u32) cap[1] << 16) |
                 ((u32) cap[2] << 8) | (u32) cap[3];
        blocks++;
        if (blocks != p->nsec || d->media == 0) {
            d->gen++;
        }
        p->nsec = blocks;
        d->blocks = blocks;
        d->media = 1;
        return 0;
    }
    key = 0;
    asc = 0;
    atapi_sense(p, &key, &asc);
    kprintf("AHCI: capacity failed port=%d rc=%d key=%d asc=0x%x\n",
            p->idx, rt, key, asc);
    if (d->media != 0) {
        d->gen++;
    }
    p->nsec = 0;
    d->blocks = 0;
    d->media = 0;
    return -1;
}

/* Eject / load are PACKET commands with no data phase, which the QEMU AHCI
   model never completes; the IDE driver owns tray control until a real
   controller can be tested. blk_media_check() already reports an empty tray. */

static const struct blk_ops ahci_cd_ops = {
    ahci_cd_read, ahci_cd_media, 0, 0
};

/* --- ATA disk: READ DMA EXT, 512B sectors --- */
static int ahci_hd_read(struct blkdev *d, u32 lba, void *buf)
{
    struct aport *p = (struct aport *) d->ctx;
    u8 f[20];

    fis_h2d(f, 0x25, 0, 1, lba, 0x40, 0);  /* READ DMA EXT, one sector */
    if (port_exec(p, f, 16, 0, 0, p->dbuf, 512, 0) != 0) {
        return -1;
    }
    kmemcpy(buf, p->dbuf, 512);
    return 0;
}

static int ahci_hd_media(struct blkdev *d)
{
    struct aport *p = (struct aport *) d->ctx;

    d->media = 1;                       /* a SATA disk is always "there" */
    d->blocks = p->nsec;
    return 0;
}

static const struct blk_ops ahci_hd_ops = {
    ahci_hd_read, ahci_hd_media, 0, 0
};

static int port_bringup(int idx)
{
    struct aport *p;
    u32 sig, ssts, a, b;
    int rc;

    if (aport_n >= AHCI_MAX_DEV) {
        return -1;
    }
    ssts = prd((u32) idx, P_SSTS);
    if ((ssts & 0x0f) != 3) {           /* DET: 3 = device present, ready */
        return -1;
    }
    sig = prd((u32) idx, P_SIG);
    if (sig != SIG_ATA && sig != SIG_ATAPI) {
        return -1;
    }
    p = &aport_tab[aport_n];
    kmemset(p, 0, sizeof(*p));
    p->idx   = idx;
    p->sig   = sig;
    p->atapi = (sig == SIG_ATAPI) ? 1 : 0;
    if (port_setup(p) != 0) {
        kprintf("AHCI            : port %d no frames\n", idx);
        return -1;
    }
    rc = port_identify(p);
    if (rc != 0) {
        kprintf("AHCI            : port %d identify failed (%d)\n", idx, rc);
        return -1;
    }
    a = prd((u32) idx, P_SIG);
    b = prd((u32) idx, P_SSTS);
    kprintf("AHCI            : port %d %s %s sig=0x%x ssts=0x%x\n",
            idx, (p->atapi != 0) ? "atapi" : "ata", p->model, a, b);
    aport_n++;
    return 0;
}

/* register every port that survived bring-up */
static int ahci_register(void)
{
    int i, n = 0;
    struct aport *p;
    struct blkdev *d;
    char nm[8];

    for (i = 0; i < aport_n; i++) {
        p = &aport_tab[i];
        if (p->atapi != 0) {
            kstrcpy(nm, "CD1", 8);
            if (blk_find("CD1") != 0) {
                kstrcpy(nm, "CD2", 8);
            }
            d = blk_new(nm, p->model, "ahci", ISO_SEC, 1, 1, p, &ahci_cd_ops);
            if (d == 0) {
                continue;
            }
            p->dev = d;
            d->media = 0;
            if (ahci_cd_media(d) == 0) {
                kprintf("AHCI            : %s %s blocks=%u\n", nm, p->model, d->blocks);
            } else {
                kprintf("AHCI            : %s %s no disc\n", nm, p->model);
            }
            n++;
        } else {
            d = blk_new("HD0", p->model, "ahci", 512, 0, 0, p, &ahci_hd_ops);
            if (d == 0) {
                continue;
            }
            p->dev = d;
            /* capacity from the IDENTIFY block: words 60..61 = LBA28, 100..103 = LBA48 */
            p->nsec = ((u32) p->dbuf[120] | ((u32) p->dbuf[121] << 8) |
                       ((u32) p->dbuf[122] << 16) | ((u32) p->dbuf[123] << 24));
            if (p->nsec == 0) {
                p->nsec = 2048;         /* keep the device usable in the log */
            }
            d->blocks = p->nsec;
            d->media = 1;
            kprintf("AHCI            : HD0 %s blocks=%u\n", p->model, d->blocks);
            n++;
        }
    }
    return n;
}

int ahci_init(void)
{
    u8 bus = 0, dev = 0, fn = 0;
    u32 id, bar5, bar5h = 0, cmd, cap, pi, vs;
    u16 ven;
    int i, n = 0;

    abar = 0;
    ahci_nports = 0;
    aport_n = 0;
    ahci_errbuf[0] = 0;
    if (pci_find_ahci(&bus, &dev, &fn) != 0) {
        kprintf("AHCI            : no controller\n");
        return -1;
    }
    id = pci_rd(bus, dev, fn, 0x00);
    ven = (u16) (id & 0xffff);
    /* enable memory decode + bus master before touching the ABAR */
    cmd = pci_rd(bus, dev, fn, 0x04);
    pci_wr(bus, dev, fn, 0x04, (cmd & 0xffff0000u) | 0x0006);
    bar5 = pci_rd(bus, dev, fn, 0x24) & 0xfffffff0u;
    if ((pci_rd(bus, dev, fn, 0x24) & 0x6) == 0x4) {
        bar5h = pci_rd(bus, dev, fn, 0x28);
    }
    if (bar5 == 0) {
        kprintf("AHCI            : bar5 not assigned\n");
        return -1;
    }
    if (bar5h != 0) {
        kprintf("AHCI            : bar5 above 4G (0x%x%08x), unsupported\n", bar5h, bar5);
        return -1;
    }
    abar_pa = bar5;
    abar = (u8 *) (u64) bar5;
    map_mmio_uc((u64) bar5, 8192);
    cap = mr(HBA_CAP);
    pi  = mr(HBA_PI);
    vs  = mr(HBA_VS);
    kprintf("AHCI            : bus=%x dev=%x fn=%x ven=0x%x abar=0x%x cap=0x%x pi=0x%x vs=0x%x\n",
            (u32) bus, (u32) dev, (u32) fn, (u32) ven, bar5, cap, pi, vs);
    /* AE must be set before any port is used */
    mw(HBA_GHC, mr(HBA_GHC) | 0x80000000u);
    for (i = 0; i < 32; i++) {
        if ((pi & (1u << i)) == 0) {
            continue;
        }
        ahci_nports++;
        if (port_bringup(i) == 0) {
            n++;
        }
    }
    kprintf("AHCI            : %d port(s) implemented, %d device(s)\n", ahci_nports, n);
    return ahci_register();
}

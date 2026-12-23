/* iso.c : ISO9660 read-only filesystem with Joliet preference (Alpha 1.82, D2)
 *
 * Ported from the 32-bit mainline's iso.c. Three deliberate differences:
 *   - names decode to ASCII only for now: the 64-bit console and window text
 *     grid have no CJK font yet, so UCS-2 characters outside 0x20..0x7E become
 *     '?'. The Joliet tree itself is still used (long names, real case), which
 *     is what makes MYOS.IMG / HELLO.EXE readable instead of 8.3 soup.
 *   - 1.82: reads go through the block registry (blk.h), not straight to
 *     iso_rd_sec(). Whichever transport enumerated the drive -- legacy IDE channel
 *     or an AHCI port -- the mount code is identical, and every mount remembers
 *     the device's media generation so a swap re-mounts the right disc.
 *   - there is still no page cache; a mount is descriptor + directory reads on
 *     demand, which is all a read-only disc needs.
 */
#include "cdrom.h"
#include "blk.h"
#include "kstring.h"
#include "asm64.h"

static int  iso_ok;
static int  iso_jol;
static u32  iso_root_lba;
static u32  iso_root_size;
static u32  iso_blocks;
static char iso_vid[33];
static u32  iso_gen;
static struct blkdev *iso_dev;
static int  iso_drives;         /* optical devices seen by the registry */

static u8 iso_sec[ISO_SEC];     /* descriptor / directory scratch */
static u8 iso_rd[ISO_SEC];      /* file copy scratch (short buffers!) */

/* Every read in this file funnels through here so the transport stays opaque. */
static int iso_rd_sec(u32 lba)
{
    if (iso_dev == 0) {
        return -1;
    }
    return blk_read(iso_dev, lba, iso_sec);
}

/* 1 = an optical drive exists at all (media or not): what the file manager
   needs to decide between "no drive" and "insert a disc". */
int iso_have_drive(void)
{
    int i, n = 0;

    for (i = 0; i < blk_count(); i++) {
        if (blk_get(i)->optical != 0) {
            n++;
        }
    }
    iso_drives = n;
    return n;
}

const char *iso_dev_name(void)
{
    return (iso_dev != 0) ? iso_dev->name : "";
}

u32 iso_dev_gen(void)
{
    return (iso_dev != 0) ? iso_dev->gen : 0;
}

u32 iso_dev_blocks(void)
{
    return (iso_dev != 0) ? iso_dev->blocks : 0;
}

static u32 iso_le32(const u8 *p)
{
    return (u32) p[0] | ((u32) p[1] << 8) | ((u32) p[2] << 16) | ((u32) p[3] << 24);
}

static char iso_up(char c)
{
    if (c >= 'a' && c <= 'z') {
        return (char) (c - 'a' + 'A');
    }
    return c;
}

int  iso_ready(void)        { return iso_ok; }
int  iso_joliet(void)       { return iso_jol; }
u32  iso_total_blocks(void) { return iso_blocks; }

void iso_volume_id(char *out, int max)
{
    int i;

    for (i = 0; i < 32 && i < max - 1 && iso_vid[i] != 0; i++) {
        out[i] = iso_vid[i];
    }
    out[i] = 0;
    while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == 0)) {
        out[i - 1] = 0;
        i--;
    }
}

/* decode one identifier into an ASCII display name */
static int iso_dec_name(const u8 *id, int len, char *out, int max)
{
    int i, k = 0;

    if (len <= 0) {
        out[0] = 0;
        return 0;
    }
    if (iso_jol != 0) {
        for (i = 0; i + 1 < len && k < max - 1; i += 2) {
            u32 uc = ((u32) id[i] << 8) | id[i + 1];

            if (uc == 0 || uc == ';') {
                break;                  /* NUL terminator or ";1" version */
            }
            if (uc >= 0x20 && uc < 0x7f) {
                out[k++] = (char) uc;
            } else {
                out[k++] = '?';         /* no CJK glyphs in the 64-bit UI yet */
            }
        }
    } else {
        for (i = 0; i < len && k < max - 1; i++) {
            if (id[i] == ';') {
                break;
            }
            out[k++] = (char) id[i];
        }
    }
    out[k] = 0;
    while (k > 0 && (out[k - 1] == '.' || out[k - 1] == ' ')) {
        out[k - 1] = 0;
        k--;
    }
    return k;
}

static void iso_name(const u8 *rec, char *out, int max)
{
    int len = rec[32];

    if (len == 1 && (rec[33] == 0 || rec[33] == 1)) {
        out[0] = 0;                     /* '.' / '..' */
        return;
    }
    if (iso_jol != 0 && len == 2 && rec[33] == 0 && (rec[34] == 0 || rec[34] == 1)) {
        out[0] = 0;                     /* '.' / '..' in UCS-2 */
        return;
    }
    iso_dec_name(rec + 33, len, out, max);
}

static int iso_name_eq(const char *a, const char *b)
{
    int i = 0;

    while (a[i] != 0 && b[i] != 0) {
        if (iso_up(a[i]) != iso_up(b[i])) {
            return 0;
        }
        i++;
    }
    return (a[i] == 0 && b[i] == 0) ? 1 : 0;
}

static void iso_take_desc(const u8 *d)
{
    int i;

    iso_blocks    = iso_le32(d + 80);
    iso_root_lba  = iso_le32(d + 156 + 2);
    iso_root_size = iso_le32(d + 156 + 10);
    for (i = 0; i < 32; i++) {
        iso_vid[i] = (char) d[40 + i];
    }
    iso_vid[32] = 0;
    if (iso_jol != 0) {
        char tmp[33];

        iso_dec_name(d + 40, 32, tmp, 33);
        for (i = 0; i < 33; i++) {
            iso_vid[i] = tmp[i];
            if (tmp[i] == 0) {
                break;
            }
        }
        iso_vid[32] = 0;
    }
}

int iso_mount(void)
{
    int i, lba;

    iso_ok = 0;
    iso_jol = 0;
    /* 1.82: mount whatever optical device the registry holds, preferring one
       with media in it (a machine can have an IDE and an AHCI drive at once). */
    if (iso_dev == 0 || iso_dev->media == 0) {
        iso_dev = 0;
        for (i = 0; i < blk_count(); i++) {
            struct blkdev *d = blk_get(i);

            if (d->optical == 0) {
                continue;
            }
            if (iso_dev == 0) {
                iso_dev = d;
            }
            if (d->media != 0) {
                iso_dev = d;
                break;
            }
        }
    }
    if (iso_dev == 0) {
        return -1;
    }
    if (iso_dev->media == 0 && blk_media_check(iso_dev) != 0) {
        iso_gen = iso_dev->gen;
        return -2;
    }
    if (iso_rd_sec(16) != 0) {
        kprintf("ISO: cannot read pvd\n");
        iso_gen = iso_dev->gen;
        return -2;
    }
    if (iso_sec[0] != 1 || iso_sec[1] != 'C' || iso_sec[2] != 'D' ||
        iso_sec[3] != '0' || iso_sec[4] != '0' || iso_sec[5] != '1') {
        kprintf("ISO: no iso9660 pvd\n");
        iso_gen = iso_dev->gen;
        return -3;
    }
    iso_jol = 0;
    iso_take_desc(iso_sec);
    for (lba = 17; lba < 32; lba++) {
        if (iso_rd_sec((u32) lba) != 0) {
            break;
        }
        if (iso_sec[0] == 255) {
            break;                      /* descriptor set terminator */
        }
        if (iso_sec[0] != 2) {
            continue;                   /* not a supplementary descriptor */
        }
        if (iso_sec[1] != 'C' || iso_sec[2] != 'D' || iso_sec[3] != '0' ||
            iso_sec[4] != '0' || iso_sec[5] != '1') {
            continue;
        }
        /* Joliet escape sequences: %/@ (UCS-2), %/E (UCS-2 level 3),
           %/C (UCS-2 level 2). Anything else is not Joliet. */
        if (iso_sec[88] == '%' && iso_sec[89] == '/' &&
            (iso_sec[90] == '@' || iso_sec[90] == 'E' || iso_sec[90] == 'C')) {
            iso_jol = 1;
            iso_take_desc(iso_sec);
            break;
        }
    }
    iso_ok = 1;
    iso_gen = iso_dev->gen;
    kprintf("ISO             : mounted blocks=%u root=%u joliet=%d\n",
            iso_blocks, iso_root_lba, iso_jol);
    return 0;
}

/* re-mount after insert / swap / eject; 1 = volume ready, 0 = empty drive */
int iso_sync(void)
{
    if (iso_dev == 0 || iso_dev->ops == 0) {
        iso_ok = 0;
        return -1;
    }
    if (iso_ok != 0 && iso_gen == iso_dev->gen) {
        return 1;
    }
    if (blk_media_check(iso_dev) != 0) {
        if (iso_dev->ops->load == 0 || iso_dev->ops->load(iso_dev) != 0) {
            iso_ok = 0;
            iso_gen = iso_dev->gen;
            return 0;
        }
    }
    if (iso_mount() != 0) {
        return -1;
    }
    return (iso_ok != 0) ? 1 : -1;
}

/* one path component inside a directory */
static int iso_step(u32 dir_lba, u32 dir_size, const char *want,
                    u32 *plba, u32 *psize, int *pdir)
{
    u32 s, off;
    int len;
    char nm[80];

    if (dir_size == 0 || dir_size > 0x00400000) {
        return -1;
    }
    for (s = 0; s < (dir_size + ISO_SEC - 1) / ISO_SEC; s++) {
        if (iso_rd_sec(dir_lba + s) != 0) {
            return -1;
        }
        off = 0;
        while (off + 34 <= ISO_SEC) {
            len = iso_sec[off];
            if (len == 0) {
                break;                  /* padding to the end of the sector */
            }
            if (len < 34 || off + (u32) len > ISO_SEC) {
                break;
            }
            iso_name(iso_sec + off, nm, 79);
            if (nm[0] != 0 && iso_name_eq(nm, want) != 0) {
                *plba  = iso_le32(iso_sec + off + 2);
                *psize = iso_le32(iso_sec + off + 10);
                *pdir  = (iso_sec[off + 25] & 0x02) ? 1 : 0;
                return 0;
            }
            off += (u32) len;
        }
    }
    return -2;
}

static int iso_resolve(const char *path, u32 *plba, u32 *psize, int *pdir)
{
    u32 lba = iso_root_lba, size = iso_root_size;
    int dir = 1, i = 0, k = 0;
    char comp[80];

    if (iso_ok == 0) {
        return -1;
    }
    while (path[i] == '\\' || path[i] == '/') {
        i++;
    }
    if (path[i] == 0) {
        *plba = lba;
        *psize = size;
        *pdir = 1;
        return 0;
    }
    for (;;) {
        comp[k] = path[i];
        if (path[i] == '\\' || path[i] == '/' || path[i] == 0) {
            comp[k] = 0;
            if (k > 0) {
                if (dir == 0) {
                    return -2;          /* a file holds no entries */
                }
                if (iso_step(lba, size, comp, &lba, &size, &dir) != 0) {
                    return -3;
                }
            }
            k = 0;
            if (path[i] == 0) {
                break;
            }
        } else {
            k++;
            if (k >= 79) {
                return -4;
            }
        }
        i++;
    }
    *plba = lba;
    *psize = size;
    *pdir = dir;
    return 0;
}

int iso_list(const char *path, struct iso_ent *out, int max)
{
    u32 lba, size, s, off;
    int dir, len, n = 0;
    char nm[80];

    if (iso_sync() <= 0) {
        return -1;
    }
    if (iso_resolve(path, &lba, &size, &dir) != 0) {
        return -1;
    }
    if (dir == 0) {
        return -2;
    }
    for (s = 0; s < (size + ISO_SEC - 1) / ISO_SEC && n < max; s++) {
        if (iso_rd_sec(lba + s) != 0) {
            return -3;
        }
        off = 0;
        while (off + 34 <= ISO_SEC && n < max) {
            int k;

            len = iso_sec[off];
            if (len == 0 || len < 34 || off + (u32) len > ISO_SEC) {
                break;
            }
            iso_name(iso_sec + off, nm, 79);
            if (nm[0] != 0) {
                for (k = 0; k < 63 && nm[k] != 0; k++) {
                    out[n].name[k] = nm[k];
                }
                out[n].name[k] = 0;
                out[n].lba  = iso_le32(iso_sec + off + 2);
                out[n].size = iso_le32(iso_sec + off + 10);
                out[n].dir  = (u8) ((iso_sec[off + 25] & 0x02) ? 1 : 0);
                n++;
            }
            off += (u32) len;
        }
    }
    return n;
}

int iso_read(const char *path, u8 *buf, int maxlen, int *psize)
{
    u32 lba, size;
    int dir, n, s, off = 0, secs;

    if (iso_sync() <= 0) {
        return -1;
    }
    if (iso_resolve(path, &lba, &size, &dir) != 0 || dir != 0) {
        return -2;
    }
    n = (int) size;
    if (n > maxlen) {
        n = maxlen;
    }
    secs = (n + ISO_SEC - 1) / ISO_SEC;
    for (s = 0; s < secs; s++) {
        int chunk = n - off, k;

        if (chunk > ISO_SEC) {
            chunk = ISO_SEC;
        }
        if (iso_rd_sec(lba + (u32) s) != 0) {
            return -3;
        }
        for (k = 0; k < chunk; k++) {
            buf[off + k] = iso_sec[k];
        }
        off += chunk;
    }
    if (psize != 0) {
        *psize = (int) size;
    }
    return n;
}

/* boot-time proof: descriptor -> Joliet tree -> directory -> file bytes */
void iso_boot_dump(void)
{
    struct iso_ent ent[8];
    char m[41], v[33];
    int n, i;

    if (iso_ready() == 0) {
        return;
    }
    if (iso_dev != 0) {
        kstrcpy(m, iso_dev->model, 41);
    } else {
        m[0] = 0;
    }
    iso_volume_id(v, 33);
    kprintf("ISO: drive=%s (%s) vol=%s\n", m[0] ? m : "?",
            (iso_dev != 0) ? iso_dev->name : "-", v);
    n = iso_list("", ent, 8);
    if (n < 0) {
        kprintf("ISO: root unreadable %d\n", n);
        return;
    }
    kprintf("ISO: root entries=%d\n", n);
    for (i = 0; i < n; i++) {
        kprintf("ISO:   %s%s%d\n", ent[i].name, ent[i].dir ? " <DIR> " : " ",
                (int) ent[i].size);
    }
    for (i = 0; i < n; i++) {
        u8 fb[65];
        int got, sz, k;

        if (ent[i].dir != 0) {
            continue;
        }
        got = iso_read(ent[i].name, fb, 64, &sz);
        if (got <= 0) {
            kprintf("ISO: read failed %d\n", got);
            return;
        }
        fb[got] = 0;
        for (k = 0; k < got; k++) {
            if (fb[k] < 0x20 || fb[k] > 0x7e) {
                fb[k] = '.';
            }
        }
        kprintf("ISO: head of %s = %s\n", ent[i].name, (char *) fb);
        return;
    }
}

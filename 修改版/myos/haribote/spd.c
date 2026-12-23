/* spd.c : SPD (EEPROM EE1004) 读取，经 SMBus/I2C 主机枚举 DIMM 型号。
 * 纯 ASCII，编码安全；QEMU 标准机器一般不挂 SPD，读不到时兜底显示虚拟内存。
 */
#include "bootpack.h"

extern int sprintf(char *s, char *fmt, ...);

static int spd_io = 0;          /* SMBus BAR0 I/O 端口，0=未找到 */

static int spd_find_io(void)
{
    int i;
    unsigned int id, cls, bsf, bar;

    if (spd_io != 0) { return spd_io; }
    for (i = 0; i < pci_count(); i++) {
        pci_get(i, &id, &cls, &bsf);
        if (((cls >> 16) & 0xFFFF) == 0x0C05) {   /* SMBus class 0x0C05 */
            bar = pci_cfg_reg(i, 0x10);
            if ((bar & 1) != 0) { spd_io = (int)(bar & 0xFFFC); }
            break;
        }
    }
    return spd_io;
}

static unsigned int spd_rd_byte(int io, int slave, int off)
{
    int timeout;
    unsigned int sts;

    io_out8(io + 0x00, 0x1F);                     /* clear status */
    io_out8(io + 0x04, (slave << 1) & 0xFE);      /* address, write bit */
    io_out8(io + 0x05, off);                       /* command / offset */
    io_out8(io + 0x02, 0x48);                     /* host start + byte read */
    for (timeout = 0; timeout < 200000; timeout++) {
        sts = io_in8(io + 0x00);
        if (sts & 0x02) { break; }
    }
    if (!(sts & 0x02)) { return 0xFF; }
    return io_in8(io + 0x06);
}

static const char *spd_type_name(unsigned int t)
{
    switch (t) {
    case 1:     return "SDR";
    case 2:     return "DDR2";
    case 3:     return "DDR3";
    case 4:     return "DDR4";
    case 0x0B:  return "DDR5";
    default:    return "SPD";
    }
}

static void spd_clean_pn(char *dst, const unsigned char *src, int n)
{
    int i, j = 0;
    for (i = 0; i < n; i++) {
        unsigned char c = src[i];
        if (c == 0x00) { break; }
        if (c >= 0x20 && c < 0x7F) { dst[j++] = (char)c; }
    }
    while (j > 0 && dst[j - 1] == ' ') { j--; }   /* trim trailing spaces */
    dst[j] = 0;
}

void spd_mem_info(char *out, int omax)
{
    int io, slot, off;
    unsigned char buf[14];
    unsigned int t, vh, vl;
    char pn[15];
    int have = 0;

    out[0] = 0;
    io = spd_find_io();
    if (io == 0) {
        sprintf(out, "virtual memory (QEMU)");
        return;
    }

    /* scan DIMM slots 0x50..0x57 */
    for (slot = 0x50; slot <= 0x57; slot++) {
        unsigned int b0 = spd_rd_byte(io, slot, 0x00);
        if (b0 == 0xFF) { continue; }
        t = spd_rd_byte(io, slot, 0x05);
        for (off = 0; off < 14; off++) {
            buf[off] = (unsigned char)spd_rd_byte(io, slot, 20 + off);
        }
        vh = spd_rd_byte(io, slot, 108);
        vl = spd_rd_byte(io, slot, 109);
        spd_clean_pn(pn, buf, 14);
        have = 1;
        if (pn[0] != 0) {
            sprintf(out, "%s PN:%s V:%02X%02X", spd_type_name(t), pn, vh, vl);
        } else {
            sprintf(out, "%s V:%02X%02X", spd_type_name(t), vh, vl);
        }
        break;
    }
    if (!have) { sprintf(out, "virtual memory (no SPD)"); }
    (void) omax;
    return;
}

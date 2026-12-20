import re
p = r'E:\OSDev\myos\haribote\net.c'
b = open(p, 'rb').read()
if b'void net_diag(' not in b:
    anchor = b'void net_service(void)\n{\n'
    add = (b'/* \xe8\xaf\x8a\xe6\x96\xad\xef\xbc\x9a\xe6\x8a\x8a\xe7\xbd\x91\xe5\x8d\xa1\xe5\xaf\x84\xe5\xad\x98\xe5\x99\xa8\xe5\x92\x8c\xe6\x8e\xa5\xe6\x94\xb6\xe7\x8e\xaf\xe5\x89\x8d 32 \xe5\xad\x97\xe8\x8a\x82\xe6\x89\x93\xe5\x87\xba\xe6\x9d\xa5 */\n'
           b'void net_diag(char *out, int max)\n{\n'
           b'\tint i, n = 0;\n'
           b'\tchar t[96];\n'
           b'\tif (net_ready == 0) {\n\t\treturn;\n\t}\n'
           b'\tsprintf(t, "CR=%02x ISR=%04x IMR=%04x RCR=%08x RBSTART=%08x CAPR=%04x\\n",\n'
           b'\t\tio_in8(nio + 0x37), io_in16(nio + 0x3e), io_in16(nio + 0x3c),\n'
           b'\t\tio_in32(nio + 0x44), io_in32(nio + 0x30), io_in16(nio + 0x38));\n'
           b'\tfor (i = 0; t[i] != 0 && n < max - 1; i++) {\n\t\tout[n++] = t[i];\n\t}\n'
           b'\tsprintf(t, "rx_pos=%d rxbuf=%08x txbuf=%08x\\n", rx_pos, (unsigned int) rxbuf, (unsigned int) txbuf);\n'
           b'\tfor (i = 0; t[i] != 0 && n < max - 1; i++) {\n\t\tout[n++] = t[i];\n\t}\n'
           b'\tsprintf(t, "ring:");\n\tfor (i = 0; t[i] != 0 && n < max - 1; i++) {\n\t\tout[n++] = t[i];\n\t}\n'
           b'\tfor (i = 0; i < 32 && n < max - 4; i++) {\n'
           b'\t\tsprintf(t, " %02x", rxbuf[i]);\n'
           b'\t\tout[n++] = t[1]; out[n++] = t[2]; out[n++] = t[3];\n'
           b'\t}\n'
           b'\tout[n] = 0;\n\treturn;\n}\n\n')
    b = b.replace(anchor, add + anchor, 1)
    open(p, 'wb').write(b)
    print('net_diag ok')
else:
    print('exists')

h = r'E:\OSDev\myos\haribote\bootpack.h'
hb = open(h, 'rb').read()
if b'net_diag' not in hb:
    hb = hb.replace(b'void ntp_input(unsigned char *p, int len);',
                    b'void ntp_input(unsigned char *p, int len);\nvoid net_diag(char *out, int max);', 1)
    open(h, 'wb').write(hb)
    print('hdr ok')

c = r'E:\OSDev\myos\haribote\console.c'
cb = open(c, 'rb').read()
anchor2 = b'\t} else if (strcmp(cmdline, "lspci") == 0 || strcmp(cmdline, "pnp") == 0) {\n'
if b'net_diag' not in cb:
    add2 = (b'\t} else if (strcmp(cmdline, "nd") == 0) {\n'
            b'\t\tchar buf[400];\n'
            b'\t\tnet_diag(buf, 400);\n'
            b'\t\tcons_putstr0(cons, buf);\n'
            b'\t\tcons_newline(cons);\n')
    cb = cb.replace(anchor2, add2 + anchor2, 1)
    open(c, 'wb').write(cb)
    print('cmd ok')

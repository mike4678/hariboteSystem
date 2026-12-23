import os

p = r'E:\OSDev\myos\haribote\mouse.c'
s = open(p, 'rb').read()

old = b'''\t/* \xe6\xb3\xa8\xe6\x84\x8f'''
# locate the chinese comment block by a stable ascii anchor instead
anchor = b'\t/* \xd7\xa2\xd2\xe2'  # GBK for the "注意" comment, may vary
i = s.find(b'enable_mouse(struct FIFO32 *fifo, int data0, struct MOUSE_DEC *mdec)')
assert i > 0
j = s.index(b'\t/* ', i)
# find the end of the GBK comment run: the line before "\t/* 鼠标启用 */"
k = s.index(b'MOUSECMD_ENABLE', i)
# walk back to the newline that starts the "enable mouse" comment
start = s.rindex(b'\n\t/*', i, k)
start += 1
end = s.index(b'\n', s.rindex(b'\n', i, start - 1))

new = b'''\t/* kbc_read_out: wait for the 8042 output buffer and take one byte */
\t/* Re-open the auxiliary (mouse) port.  The controller was reset during
\t * boot (0xFE pulse), which restores its default state: aux interface
\t * off, aux clock disabled, config byte bit 1 clear.  Without re-enabling
\t * it no mouse byte ever reaches the output buffer, so the poll loop in
\t * the main loop stays silent on most machines (and on qemu).  IRQ12
\t * itself stays masked in the PIC on purpose: the main loop already
\t * drains 0x60 in batches, and an interrupt handler sharing the same byte
\t * stream made the pointer jump and dropped button packets. */
\tkbc_flush_out();
\twait_KBC_sendready();
\tio_out8(PORT_KEYCMD, 0xa8);
\twait_KBC_sendready();
\tio_out8(PORT_KEYCMD, 0x20);
\tcb = kbc_read_out();
\tif (cb >= 0) {
\t\tcb |= 0x02;
\t\tcb &= ~0x20;
\t\twait_KBC_sendready();
\t\tio_out8(PORT_KEYCMD, 0x60);
\t\twait_KBC_sendready();
\t\tio_out8(PORT_KEYDAT, cb & 0xff);
\t}
'''
s = s[:start] + new + s[end + 1:]

# add the helper next to the other kbc helpers
h = b'\nstatic void kbc_flush_out(void)'
helper = b'''
static int kbc_read_out(void)
{
\tint t;

\tfor (t = 0; t < 100000; t++) {
\t\tif ((io_in8(0x64) & 0x01) != 0) {
\t\t\treturn io_in8(0x60);
\t\t}
\t}
\treturn -1;
}
'''
assert s.count(h) == 1
s = s.replace(h, helper + h, 1)

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')

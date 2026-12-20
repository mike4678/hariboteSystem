import io

p = r'E:\OSDev\myos\haribote\net.c'
s = io.open(p, encoding='utf-8', newline='').read()

start = s.index('static int nic_send(unsigned char *buf, int len)')
end = s.index('\n}\n', start) + 3

new = '''static int nic_send(unsigned char *buf, int len)
{
	int t, d, guard;
	unsigned int v = 0;

	if (net_ready == 0 || len <= 0 || len > 1792) {
		return 0;
	}
	if (len < 60) {							/* 以太网最小帧 */
		memset(buf + len, 0, 60 - len);
		len = 60;
	}
	d = tx_desc & 3;
	for (guard = 0; guard < 8; guard++) {
		v = 0;
		for (t = 0; t < 400000; t++) {		/* 等描述符回到主机（OWN=0） */
			v = io_in32(nio + 0x10 + d * 4);
			if ((v & 0x8000) == 0) {
				break;
			}
		}
		if ((v & 0x8000) == 0) {
			break;
		}
		d = (d + 1) & 3;					/* 这个还在网卡手里，换下一个 */
	}
	memcpy(txbuf + d * 2048, buf, len);
	io_out32(nio + 0x40, 0x03000700);					/* TCR：IFG=3, MXDMA=7 */
	io_out32(nio + 0x20 + d * 4, (unsigned int) (txbuf + d * 2048));	/* TSAD */
	io_out32(nio + 0x10 + d * 4, (unsigned int) len);	/* OWN=0：交给网卡发送 */
	for (t = 0; t < 200000; t++) {			/* 等发送完成 */
		v = io_in32(nio + 0x10 + d * 4);
		if ((v & 0x2000) != 0) {			/* TOK */
			break;
		}
		if ((v & 0x8000) == 0 && t > 2000) {
			break;
		}
	}
	tx_desc = (d + 1) & 3;
	net_tx_pk++;
	net_tx_by += len;
	if (tx_dbg < 3) {
		char s[80];
		sprintf(s, "tx: ok d=%d len=%d tsd=%x\\n", d, len, v);
		ndbg(s);
		tx_dbg++;
	}
	return 1;
}
'''

s = s[:start] + new + s[end:]
io.open(p, 'w', encoding='utf-8', newline='').write(s)
print('nic_send rewritten')

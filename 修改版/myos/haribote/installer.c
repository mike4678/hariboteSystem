/* MyOS 10.0 : 安装器 —— 把当前启动盘整盘（MBR + 分区 + FAT32 + 内核）复制到第二块硬盘
 * 用法：命令行输入 install
 * 前提：目标盘容量 >= 源盘；QEMU 用 -drive file=disk2.vhd,if=ide,index=1 或 -hdb disk2.vhd
 */
#include "bootpack.h"

#define INS_SECS	32

static void ins_puts(struct CONSOLE *cons, char *s)
{
	cons_putstr0(cons, s);
	return;
}

static void ins_num(struct CONSOLE *cons, unsigned int v)
{
	char t[16];
	uinum(t, v);
	cons_putstr0(cons, t);
	return;
}

int os_install(struct CONSOLE *cons)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	unsigned char *buf;
	unsigned int src_sec, tgt_sec, lba;
	int n, pct, lastpct;

	ins_puts(cons, "MyOS Installer 10.0\n");
	src_sec = ata_total_sectors;
	if (src_sec == 0) {
		ins_puts(cons, "  source disk not found.\n\n");
		return 0;
	}
	tgt_sec = 0;
	if (ata_init_d(1, &tgt_sec) != 0 || tgt_sec == 0) {
		ins_puts(cons, "  no target disk.\n");
		ins_puts(cons, "  QEMU: add  -drive file=disk2.vhd,if=ide,index=1\n\n");
		return 0;
	}
	ins_puts(cons, "  source : ");
	ins_num(cons, src_sec / 2);
	ins_puts(cons, " KB\n  target : ");
	ins_num(cons, tgt_sec / 2);
	ins_puts(cons, " KB\n");
	if (tgt_sec < src_sec) {
		ins_puts(cons, "  target disk is too small.\n\n");
		return 0;
	}
	buf = (unsigned char *) memman_alloc_4k(memman, INS_SECS * 512);
	if (buf == 0) {
		ins_puts(cons, "  out of memory.\n\n");
		return 0;
	}
	ins_puts(cons, "  copying ...\n  ");
	lastpct = -1;
	for (lba = 0; lba < src_sec; lba += INS_SECS) {
		n = (src_sec - lba < INS_SECS) ? (int) (src_sec - lba) : INS_SECS;
		if (ata_reads_n(0, lba, buf, n) != 0) {
			ins_puts(cons, "\n  read error at sector ");
			ins_num(cons, lba);
			ins_puts(cons, "\n\n");
			memman_free_4k(memman, (unsigned int) buf, INS_SECS * 512);
			return 0;
		}
		if (ata_writes_n(1, lba, buf, n) != 0) {
			ins_puts(cons, "\n  write error at sector ");
			ins_num(cons, lba);
			ins_puts(cons, "\n\n");
			memman_free_4k(memman, (unsigned int) buf, INS_SECS * 512);
			return 0;
		}
		pct = (int) ((lba + n) * 100 / src_sec);
		if (pct / 10 != lastpct / 10 || pct == 100) {
			ins_num(cons, pct);
			ins_puts(cons, "% ");
			lastpct = pct;
		}
	}
	memman_free_4k(memman, (unsigned int) buf, INS_SECS * 512);
	ins_puts(cons, "\n  done. install completed.\n");
	ins_puts(cons, "  now boot from the target disk (MyOS 10.0 installed).\n\n");
	return 1;
}

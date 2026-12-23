/* netcheck.c : 开机网络自检 —— 结果输出到控制台 */
#include "bootpack.h"

extern unsigned int net_ip, net_mask, net_gw, net_dns;

static int nc_len(char *s)
{
	int n = 0;
	while (s[n] != 0) {
		n++;
	}
	return n;
}

static void nc_ip(struct CONSOLE *cons, unsigned int ip)
{
	char t[24];

	net_ip_str(t, ip);
	cons_putstr0(cons, t);
	return;
}

void netcheck_task(struct SHEET *sht, int dummy, char *arg)
{
	task_fpu_restore_now();	/* first entry: clears TS, loads own x87 state */
	struct CONSOLE *cons = 0;
	struct TASK *ctask = (struct TASK *) arg;
	struct TASK *task = task_now();
	struct TIMER *tm;
	unsigned int ip, ms;
	int r, plen;
	static unsigned char buf[2048];
	static char out[1200];
	char msg[64];

	(void) sht;
	(void) dummy;
	/* 延时 3 秒：等协议栈与控制台都就绪 */
	tm = timer_alloc();
	timer_init(tm, &task->fifo, 1);
	timer_settime(tm, 3000);
	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
			continue;
		}
		fifo32_get(&task->fifo);
		io_sti();
		break;
	}
	if (ctask != 0) {
		cons = (struct CONSOLE *) ctask->cons;
	}
	if (cons == 0) {
		for (;;) {
			task_sleep(task);
		}
	}

	cons_putstr0(cons, "\n[NET] self-test\n");
	if (net_ready == 0) {
		cons_putstr0(cons, "  no network device\n\n");
	} else {
		cons_putstr0(cons, "  local ip  : ");
		nc_ip(cons, net_ip);
		cons_putstr0(cons, "\n  gateway   : ");
		nc_ip(cons, net_gw);
		cons_putstr0(cons, "\n  dns       : ");
		nc_ip(cons, net_dns);
		cons_putstr0(cons, "\n");

		ms = 0;
		r = net_ping(net_gw, 1200, &ms);
		cons_putstr0(cons, "  ping gw   : ");
		if (r != 0) {
			cons_putstr0(cons, "ok ");
			cons_putnum(cons, (int) ms);
			cons_putstr0(cons, " ms\n");
		} else {
			cons_putstr0(cons, "fail\n");
		}

		ip = 0;
		cons_putstr0(cons, "  dns lookup: example.com = ");
		if (net_resolve("example.com", &ip) != 0) {
			nc_ip(cons, ip);
			cons_putstr0(cons, "\n");
		} else {
			cons_putstr0(cons, "fail\n");
		}

		plen = 0;
		cons_putstr0(cons, "  http      : example.com -> ");
		if (net_http("example.com", "/", ip, 80, buf, 2047, &plen) != 0 && plen > 0) {
			cons_putstr0(cons, "ok ");
			cons_putnum(cons, plen);
			cons_putstr0(cons, " bytes\n");
		} else {
			cons_putstr0(cons, "fail\n");
		}

		cons_putstr0(cons, "  smb probe : 10.0.2.2:445 -> ");
		out[0] = 0;
		msg[0] = 0;
		if (smb_probe("10.0.2.2", out, 1100, msg, 63) != 0) {
			cons_putstr0(cons, "ok\n");
		} else {
			cons_putstr0(cons, "no (");
			cons_putstr0(cons, msg);
			cons_putstr0(cons, ")\n");
		}

		cons_putstr0(cons, "  ftp       : ftp.gnu.org LIST -> ");
		out[0] = 0;
		msg[0] = 0;
		if (ftp_list_dir("ftp.gnu.org", 0, out, 1100, msg, 63) != 0) {
			cons_putstr0(cons, "ok ");
			cons_putnum(cons, nc_len(out));
			cons_putstr0(cons, " bytes\n");
		} else {
			cons_putstr0(cons, "no (");
			cons_putstr0(cons, msg);
			cons_putstr0(cons, ")\n");
		}
	}
	cons_putstr0(cons, "[NET] done\n\n");
	for (;;) {
		task_sleep(task);
	}
	return;
}

void netcheck_start(struct TASK *ctask)
{
	struct TASK *task;
	int *buf;
	int *stk;

	task = task_alloc();
	if (task == 0) {
		return;
	}
	buf = (int *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, 128 * 4);
	stk = (int *) memman_alloc_4k((struct MEMMAN *) MEMMAN_ADDR, 64 * 1024);
	task->cons_stack = (int) stk;
	task->tss.esp = (int) stk + 64 * 1024 - 16;
	task->tss.eip = (int) &netcheck_task;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	fifo32_init(&task->fifo, 128, buf, task);
	setname(task->name, "netcheck");
	*((int *) (task->tss.esp + 4)) = 0;
	*((int *) (task->tss.esp + 8)) = 0;
	*((int *) (task->tss.esp + 12)) = (int) ctask;
	task_run(task, 2, 2);
	return;
}

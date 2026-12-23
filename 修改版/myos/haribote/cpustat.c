/* cpustat.c : per-CPU and per-process CPU usage accounting
 *
 * Data source for the task manager: the performance page draws one gauge
 * per logical CPU, the process page shows a CPU% column.
 *
 * The accounting block lives at a fixed physical page (CS_BASE, pinned by
 * smp_trampoline_reserve) instead of in .data/.bss.  QEMU's TCG aborts with
 * record_save when the guest writes into a 4K page that also holds
 * translated code, and these counters are touched from the timer interrupt
 * every 10ms, so keeping them out of the kernel image is mandatory.
 */
#include "bootpack.h"

#define CS_BASE		0x0000b000
#define CS_NCPU		256	/* sized for any core count; the madt number is what is used */
#define CS_WINDOW	100		/* 100 ticks x 10ms = 1s */

extern struct TASK *task_idle_task;

struct CSTATE {
	unsigned int busy[CS_NCPU];
	unsigned int tot[CS_NCPU];
	int pct[CS_NCPU];
	int seen[CS_NCPU];
	unsigned int tacc[MAX_TASKS];
	unsigned int ttot[MAX_TASKS];
	int tpct[MAX_TASKS];
	int bsp;
	int ncpu;
	int ready;
};

#define CS	((struct CSTATE *) CS_BASE)

/* index of a task inside taskctl->tasks0[], -1 when it does not belong */
static int cs_pid(struct TASK *t)
{
	int pid;

	if (t == 0 || taskctl == 0) {
		return -1;
	}
	pid = (int) (t - taskctl->tasks0);
	if (pid < 0 || pid >= MAX_TASKS) {
		return -1;
	}
	return pid;
}

void cpustat_init(void)
{
	int i;
	unsigned char *p = (unsigned char *) CS_BASE;

	for (i = 0; i < (int) sizeof(struct CSTATE); i++) {
		p[i] = 0;
	}
	CS->bsp = smp_this_cpu();
	if (CS->bsp < 0) {
		CS->bsp = 0;
	}
	CS->ncpu = smp_cpu_count();
	if (CS->ncpu <= 0) {
		CS->ncpu = 1;
	}
	if (CS->ncpu > CS_NCPU) {
		CS->ncpu = CS_NCPU;
	}
	CS->seen[CS->bsp] = 1;
	CS->ready = 0x43530001;	/* magic: block is live */
	return;
}

int cpustat_bsp(void)
{
	return CS->bsp;
}

/* close the window: latch the percentages, restart the accumulators */
static void cs_close(void)
{
	int i;

	for (i = 0; i < CS_NCPU; i++) {
		if (CS->tot[i] > 0) {
			CS->pct[i] = (int) (CS->busy[i] * 100 / CS->tot[i]);
		}
		CS->busy[i] = 0;
		CS->tot[i] = 0;
	}
	for (i = 0; i < MAX_TASKS; i++) {
		if (CS->ttot[i] > 0) {
			CS->tpct[i] = (int) (CS->tacc[i] * 100 / CS->ttot[i]);
		}
		CS->tacc[i] = 0;
		CS->ttot[i] = 0;
	}
	return;
}

/* one tick on the bsp: busy unless the idle task is on the cpu */
void cpustat_tick_bsp(void)
{
	struct TASK *t;
	int pid, busy = 0, b;

	if (CS->ready != 0x43530001) {
		return;
	}
	b = CS->bsp;
	t = task_now();
	if (t != 0 && t != task_idle_task) {
		busy = 1;
	}
	CS->tot[b]++;
	if (busy != 0) {
		CS->busy[b]++;
	}
	CS->seen[b] = 1;
	pid = cs_pid(t);
	if (pid >= 0) {
		CS->ttot[pid]++;
		if (busy != 0) {
			CS->tacc[pid]++;
		}
	}
	if (CS->tot[b] >= CS_WINDOW) {
		cs_close();
	}
	return;
}

/* one tick on an ap, reported by smp.c with that cpu's busy flag */
void cpustat_tick_ap(int idx, int busy)
{
	if (CS->ready != 0x43530001 || idx < 0 || idx >= CS_NCPU) {
		return;
	}
	CS->tot[idx]++;
	if (busy != 0) {
		CS->busy[idx]++;
	}
	CS->seen[idx] = 1;
	return;
}

int cpustat_ncpu(void)
{
	if (CS->ncpu <= 0) {
		return 1;
	}
	return CS->ncpu;
}

int cpustat_cpu_pct(int idx)
{
	if (idx < 0 || idx >= CS_NCPU || CS->seen[idx] == 0) {
		return -1;
	}
	return CS->pct[idx];
}

int cpustat_cpu_ticks(int idx)
{
	if (idx < 0 || idx >= CS_NCPU) {
		return 0;
	}
	return (int) CS->tot[idx];
}

int cpustat_total_pct(void)
{
	int i, sum = 0, n = 0;

	for (i = 0; i < CS->ncpu; i++) {
		if (CS->seen[i] != 0) {
			sum += CS->pct[i];
			n++;
		}
	}
	if (n == 0) {
		return 0;
	}
	return sum / n;
}

int cpustat_task_pct(int pid)
{
	if (pid < 0 || pid >= MAX_TASKS) {
		return 0;
	}
	return CS->tpct[pid];
}

int cpustat_task_ticks(int pid)
{
	if (pid < 0 || pid >= MAX_TASKS) {
		return 0;
	}
	return (int) CS->ttot[pid];
}

int cpustat_is_idle(int pid)
{
	if (task_idle_task == 0 || pid < 0 || pid >= MAX_TASKS) {
		return 0;
	}
	if (&taskctl->tasks0[pid] == task_idle_task) {
		return 1;
	}
	return 0;
}

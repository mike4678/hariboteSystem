#include "bootpack.h"

struct TASKCTL *taskctl;
int task_max_cpu = 1;	/* cpu count of this boot, set in task_init() */
struct TIMER *task_timer;
struct TASK *task_idle_task;
static struct MEMMAN *task_memman;
static volatile int task_glock;		/* guards every run queue */


/* the low heap (0x1000..0x9efff) is precious: the ui layers, the fonts and
 * the diagnostic page at 0xa000 all live there.  the queue block is 400k, so
 * it is taken from the highest free block (the big upper-heap chunk) and the
 * low block is left alone */
static void *task_alloc_high(struct MEMMAN *man, unsigned int size)
{
	int i, best = -1;
	unsigned int a, sz;

	size = (size + 0xfff) & 0xfffff000;
	for (i = 0; i < man->frees; i++) {
		a = (man->free[i].addr + 0xfff) & 0xfffff000;
		sz = man->free[i].addr + man->free[i].size - a;
		if (sz < size) {
			continue;
		}
		if (best < 0 || man->free[i].addr > man->free[best].addr) {
			best = i;
		}
	}
	if (best < 0) {
		return 0;
	}
	a = (man->free[best].addr + 0xfff) & 0xfffff000;
	man->free[best].size -= (a - man->free[best].addr) + size;
	man->free[best].addr = a + size;
	if (man->free[best].size == 0) {
		man->frees--;
		for (; best < man->frees; best++) {
			man->free[best] = man->free[best + 1];
		}
	}
	return (void *) a;
}

/* ------------------------------------------------------------ helpers */

int task_local_cpu(void)
{
	int c;

	if (taskctl == 0) {
		return 0;
	}
	c = smp_this_cpu();
	if (c < 0 || c >= task_max_cpu) {
		c = 0;
	}
	return c;
}

struct TASK *task_now(void)
{
	int c, t;

	if (taskctl == 0) {
		return 0;
	}
	c = task_local_cpu();
	t = taskctl->cpu[c].tid;
	if (t < 0 || t >= MAX_TASKS) {
		return 0;
	}
	return &taskctl->tasks0[t];
}

static int task_index(struct TASK *task)
{
	return (int) (task - taskctl->tasks0);
}

static struct TASKLEVEL *task_lv(int cpu, int level)
{
	return &taskctl->cpu[cpu].level[level];
}

/* lowest level that still has a task; caller holds task_glock */
static void task_sub_l(int cpu)
{
	int i;

	for (i = 0; i < MAX_TASKLEVELS; i++) {
		if (taskctl->cpu[cpu].level[i].running > 0) {
			break;
		}
	}
	if (i >= MAX_TASKLEVELS) {
		i = MAX_TASKLEVELS - 1;
	}
	taskctl->cpu[cpu].now_lv = i;
	taskctl->cpu[cpu].lv_change = 0;
	return;
}

/* next task of this cpu after a preemption; caller holds task_glock */
static struct TASK *task_next_l(int cpu)
{
	struct TASKCPU *tc = &taskctl->cpu[cpu];
	struct TASKLEVEL *tl;

	if (tc->lv_change != 0) {
		task_sub_l(cpu);
	}
	tl = &tc->level[tc->now_lv];
	if (tl->running <= 0) {
		return 0;
	}
	tl->now++;
	if (tl->now >= tl->running) {
		tl->now = 0;
	}
	return tl->tasks[tl->now];
}

/* the task this cpu should resume after one of its own went to sleep */
static struct TASK *task_peek_l(int cpu)
{
	struct TASKCPU *tc = &taskctl->cpu[cpu];
	struct TASKLEVEL *tl;

	task_sub_l(cpu);
	tl = &tc->level[tc->now_lv];
	if (tl->running <= 0) {
		return 0;
	}
	if (tl->now >= tl->running) {
		tl->now = 0;
	}
	return tl->tasks[tl->now];
}

void task_add(struct TASK *task)
{
	int cpu = task->home, f;
	struct TASKLEVEL *tl;

	if (cpu < 0 || cpu >= task_max_cpu) {
		cpu = 0;
		task->home = 0;
	}
	f = smp_lock(&task_glock);
	tl = task_lv(cpu, task->level);
	if (tl->running < MAX_TASKS_LV) {
		tl->tasks[tl->running] = task;
		tl->running++;
		task->flags = 2;
		taskctl->cpu[cpu].lv_change = 1;
	}
	smp_unlock(&task_glock, f);
	return;
}

void task_remove(struct TASK *task)
{
	int i, cpu, f;
	struct TASKLEVEL *tl;

	cpu = task->home;
	if (cpu < 0 || cpu >= task_max_cpu) {
		cpu = 0;
	}
	f = smp_lock(&task_glock);
	tl = task_lv(cpu, task->level);
	for (i = 0; i < tl->running; i++) {
		if (tl->tasks[i] == task) {
			break;
		}
	}
	if (i < tl->running) {
		tl->running--;
		if (i < tl->now) {
			tl->now--;
		}
		if (tl->now >= tl->running) {
			tl->now = 0;
		}
		for (; i < tl->running; i++) {
			tl->tasks[i] = tl->tasks[i + 1];
		}
	}
	task->flags = 1;
	taskctl->cpu[cpu].lv_change = 1;
	smp_unlock(&task_glock, f);
	return;
}

void task_switchsub(void)
{
	int cpu = task_local_cpu();
	int f = smp_lock(&task_glock);

	task_sub_l(cpu);
	smp_unlock(&task_glock, f);
	return;
}

void task_idle(void)
{
	task_fpu_restore_now();
	for (;;) {
		io_hlt();
	}
}

/* park an application processor: it has nothing left to run, so hand the
 * cpu back to the per-cpu tss, i.e. to the idle/thread loop that started
 * the task in the first place.  this stack is never resumed. */
static void task_to_idle(int cpu)
{
	unsigned int sel;

	sel = smp_cpu_tss_sel(cpu);
	if (sel == 0) {
		for (;;) {
			io_hlt();
		}
	}
	farjmp(0, sel);
	for (;;) {
		io_hlt();
	}
}

struct TASK *task_init(struct MEMMAN *memman)
{
	int i, c;
	struct TASK *task, *idle;
	struct SEGMENT_DESCRIPTOR *gdt = (struct SEGMENT_DESCRIPTOR *) ADR_GDT;

	task_memman = memman;
	task_max_cpu = smp_max_cpu();	/* any core count, no 32 cap */
	if (task_max_cpu < 1) {
		task_max_cpu = 1;
	}
	if (task_max_cpu > TASK_MAX_CPU) {
		task_max_cpu = TASK_MAX_CPU;
	}
	taskctl = (struct TASKCTL *) task_alloc_high(memman, sizeof (struct TASKCTL));
	if (taskctl == 0) {
		taskctl = (struct TASKCTL *) memman_alloc_4k(memman, sizeof (struct TASKCTL));
	}
	taskctl->cpu = (struct TASKCPU *) task_alloc_high(memman,
			(unsigned int) sizeof (struct TASKCPU) * task_max_cpu);
	if (taskctl->cpu == 0) {
		taskctl->cpu = (struct TASKCPU *) memman_alloc_4k(memman,
				(unsigned int) sizeof (struct TASKCPU) * task_max_cpu);
	}
	for (i = 0; i < MAX_TASKS; i++) {
		taskctl->tasks0[i].flags = 0;
		taskctl->tasks0[i].fpu = 0;
		taskctl->tasks0[i].fpu_raw = 0;
		taskctl->tasks0[i].sel = (TASK_GDT0 + i) * 8;
		taskctl->tasks0[i].tss.ldtr = (TASK_GDT0 + MAX_TASKS + i) * 8;
		/* a hardware task switch reloads CR3 from the TSS.  Before 1.76
		 * paging was off so this field was never looked at; leaving it
		 * zero now would switch the cpu to an empty page directory and
		 * triple fault on the first instruction of the new task. */
		taskctl->tasks0[i].tss.cr3 = (int) pg_kernel_cr3();
		set_segmdesc(gdt + TASK_GDT0 + i, 103, (int) &taskctl->tasks0[i].tss, AR_TSS32);
		set_segmdesc(gdt + TASK_GDT0 + MAX_TASKS + i, 15, (int) taskctl->tasks0[i].ldt, AR_LDT);
	}
	for (c = 0; c < task_max_cpu; c++) {
		taskctl->cpu[c].tid = -1;
		taskctl->cpu[c].now_lv = 0;
		taskctl->cpu[c].lv_change = 0;
		taskctl->cpu[c].switches = 0;
		taskctl->cpu[c].steals = 0;
		for (i = 0; i < MAX_TASKLEVELS; i++) {
			taskctl->cpu[c].level[i].running = 0;
			taskctl->cpu[c].level[i].now = 0;
		}
	}

	task = task_alloc();
	task->flags = 2;
	task->priority = 2;
	task->level = MAX_TASKLEVELS - 1;	/* background: anything queued above it wins */
	task->home = 0;
	task_add(task);
	task_sub_l(0);
	load_tr(task->sel);
	taskctl->cpu[0].tid = task_index(task);
	task_timer = timer_alloc();
	timer_settime(task_timer, task->priority);

	idle = task_alloc();
	task_idle_task = idle;
	idle->tss.esp = memman_alloc_4k(memman, 64 * 1024) + 64 * 1024;
	idle->tss.eip = (int) &task_idle;
	idle->tss.es = 1 * 8;
	idle->tss.cs = 2 * 8;
	idle->tss.ss = 1 * 8;
	idle->tss.ds = 1 * 8;
	idle->tss.fs = 1 * 8;
	idle->tss.gs = 1 * 8;
	task_run(idle, MAX_TASKLEVELS - 1, 1);

	return task;
}

/* ---- per task x87 / sse image ------------------------------------- */

static void task_fpu_default(unsigned int a)
{
	int i;
	unsigned char *p = (unsigned char *) a;

	for (i = 0; i < 512; i++) {
		p[i] = 0;
	}
	*(unsigned short *) (p + 0) = 0x037f;		/* fcw: default, all masked */
	*(unsigned int *) (p + 24) = 0x00001f80;	/* mxcsr: default */
	return;
}

/* a hardware task switch sets CR0.TS, so the new task traps on its
 * first x87/sse instruction unless TS is cleared before resuming it */
void task_fpu_restore_now(void)
{
	struct TASK *t = task_now();

	asm_fpu_enable();		/* clears TS/EM, keeps MP/NE, OSFXSR on */
	if (t != 0 && t->fpu != 0) {
		asm_fxrstor((void *) t->fpu);
	}
	return;
}

void task_fpu_release(struct TASK *task)
{
	if (task == 0 || task->fpu_raw == 0) {
		return;
	}
	memman_free(task_memman, task->fpu_raw, 528);
	task->fpu_raw = 0;
	task->fpu = 0;
	return;
}

struct TASK *task_alloc(void)
{
	int i;
	struct TASK *task;
	for (i = 0; i < MAX_TASKS; i++) {
		if (taskctl->tasks0[i].flags == 0) {
			task = &taskctl->tasks0[i];
			task->flags = 1;
			setname(task->name, "task");
			task->home = 0;
			task->migratable = 0;
			task->win_w = 0;
			task->win_h = 0;
			task->parent = 0;
			task->parent_pid = -1;
			task->cmd[0] = 0;
			task->cmdline = 0;
			if (task->fpu == 0) {
				task->fpu_raw = memman_alloc(task_memman, 528);
				if (task->fpu_raw != 0) {
					task->fpu = (task->fpu_raw + 15) & 0xfffffff0;
				}
			}
			if (task->fpu != 0) {
				task_fpu_default(task->fpu);
			}
			task->tss.eflags = 0x00000202; /* IF = 1; */
			task->tss.eax = 0;
			task->tss.ecx = 0;
			task->tss.edx = 0;
			task->tss.ebx = 0;
			task->tss.ebp = 0;
			task->tss.esi = 0;
			task->tss.edi = 0;
			task->tss.es = 0;
			task->tss.ds = 0;
			task->tss.fs = 0;
			task->tss.gs = 0;
			task->tss.iomap = 0x40000000;
			task->tss.ss0 = 0;
			return task;
		}
	}
	return 0;
}

void task_run(struct TASK *task, int level, int priority)
{
	if (level < 0) {
		level = task->level;
	}
	if (priority > 0) {
		task->priority = priority;
	}
	if (task->home < 0 || task->home >= task_max_cpu) {
		task->home = 0;
	}

	if (task->flags == 2 && task->level != level) {
		task_remove(task);
	}
	if (task->flags != 2) {
		task->level = level;
		task_add(task);
	}

	taskctl->cpu[task->home].lv_change = 1;
	return;
}

/* place a task on a specific cpu (1..n-1 = ap) and let the balancer
 * move it around later */
void task_run_cpu(struct TASK *task, int cpu, int level, int priority)
{
	if (cpu < 0 || cpu >= task_max_cpu) {
		cpu = 0;
	}
	task->home = cpu;
	task->migratable = 1;
	task_run(task, level, priority);
	return;
}

void task_sleep(struct TASK *task)
{
	struct TASK *now_task, *next;
	int cpu, f;

	if (taskctl == 0 || task == 0) {
		return;
	}
	if (task->flags != 2) {
		return;
	}
	cpu = task->home;
	if (cpu < 0 || cpu >= task_max_cpu) {
		cpu = 0;
	}
	/* pulling a live task off another cpu would leave that cpu's
	 * bookkeeping pointing at a dead stack: let its own cpu do it */
	if (task_local_cpu() != cpu) {
		return;
	}
	now_task = task_now();
	task_remove(task);
	if (task != now_task) {
		return;
	}

	f = smp_lock(&task_glock);
	next = task_peek_l(cpu);
	taskctl->cpu[cpu].tid = (next != 0) ? task_index(next) : -1;
	smp_unlock(&task_glock, f);

	if (next == 0) {
		task_to_idle(cpu);
		return;
	}
	if (task->fpu != 0) {
		asm_fxsave((void *) task->fpu);
	}
	farjmp(0, next->sel);
	task_fpu_restore_now();
	return;
}

/* time slice of cpu `cpu` is over: rotate to the next task there */
void task_switch_cpu(int cpu)
{
	struct TASK *now_task, *new_task;
	int f;

	if (taskctl == 0 || cpu < 0 || cpu >= task_max_cpu) {
		return;
	}
	f = smp_lock(&task_glock);
	now_task = (taskctl->cpu[cpu].tid >= 0) ? &taskctl->tasks0[taskctl->cpu[cpu].tid] : 0;
	new_task = task_next_l(cpu);
	if (new_task == 0 && cpu == 0 && task_idle_task != 0) {
		new_task = task_idle_task;
	}
	taskctl->cpu[cpu].tid = (new_task != 0) ? task_index(new_task) : -1;
	taskctl->cpu[cpu].switches++;
	smp_unlock(&task_glock, f);

	/* the tick timer has to be re-armed even when the same task keeps the
	 * cpu, otherwise it never expires again and all switching stops */
	if (cpu == 0 && task_timer != 0 && new_task != 0) {
		timer_settime(task_timer, new_task->priority);
	}
	if (new_task == now_task) {
		return;
	}
	if (new_task == 0) {
		task_to_idle(cpu);
		return;
	}
	if (now_task != 0 && now_task->fpu != 0) {
		asm_fxsave((void *) now_task->fpu);
	}
	farjmp(0, new_task->sel);
	task_fpu_restore_now();
	return;
}

void task_switch(void)
{
	task_switch_cpu(task_local_cpu());
	return;
}

/* ---- per cpu dispatch for application processors ------------------ */

/* caller holds task_glock */
static struct TASK *task_steal_l(int cpu)
{
	int i, k, best = -1, bestlen = 0, ncpu = smp_cpu_count();
	struct TASKCPU *tc;
	struct TASKLEVEL *tl, *dl;
	struct TASK *t = 0;

	for (i = 1; i < ncpu && i < task_max_cpu; i++) {
		int avail;
		if (i == cpu) {
			continue;
		}
		tc = &taskctl->cpu[i];
		tl = &tc->level[tc->now_lv];
		avail = tl->running - 1;	/* the running one never leaves */
		if (avail > bestlen) {
			bestlen = avail;
			best = i;
		}
	}
	if (best < 0) {
		return 0;
	}
	tc = &taskctl->cpu[best];
	tl = &tc->level[tc->now_lv];
	for (k = tl->running - 1; k >= 0; k--) {
		if (k == tl->now) {
			continue;
		}
		if (tl->tasks[k]->migratable == 0) {
			continue;
		}
		break;
	}
	if (k < 0) {
		return 0;
	}
	t = tl->tasks[k];
	dl = &taskctl->cpu[cpu].level[t->level];
	if (dl->running >= MAX_TASKS_LV) {
		return 0;
	}
	tl->running--;
	if (k < tl->now) {
		tl->now--;
	}
	if (tl->now >= tl->running) {
		tl->now = 0;
	}
	for (; k < tl->running; k++) {
		tl->tasks[k] = tl->tasks[k + 1];
	}
	taskctl->cpu[best].lv_change = 1;
	taskctl->cpu[best].steals++;

	t->home = cpu;
	dl->tasks[dl->running] = t;
	dl->running++;
	dl->now = dl->running - 1;
	taskctl->cpu[cpu].lv_change = 1;
	return t;
}

/* caller holds task_glock */
static struct TASK *task_take_l(int cpu)
{
	struct TASKCPU *tc = &taskctl->cpu[cpu];
	struct TASKLEVEL *tl;
	struct TASK *t = 0;

	if (tc->lv_change != 0) {
		task_sub_l(cpu);
	}
	tl = &tc->level[tc->now_lv];
	if (tl->running > 0) {
		tl->now = 0;
		t = tl->tasks[0];
	}
	if (t == 0) {
		t = task_steal_l(cpu);
	}
	return t;
}

/* take the next runnable task for an application processor, stealing one
 * from a busier ap when this queue is empty. 0 = nothing to do */
struct TASK *task_cpu_take(int cpu)
{
	struct TASK *t;
	int f;

	if (taskctl == 0 || cpu <= 0 || cpu >= task_max_cpu) {
		return 0;
	}
	f = smp_lock(&task_glock);
	if (taskctl->cpu[cpu].tid >= 0) {
		smp_unlock(&task_glock, f);
		return 0;
	}
	t = task_take_l(cpu);
	if (t != 0) {
		taskctl->cpu[cpu].tid = task_index(t);
	}
	smp_unlock(&task_glock, f);
	return t;
}

void task_set_protected(struct TASK *task)
{
	if (task != 0) {
		task->protected = 1;
	}
	return;
}

int task_is_protected(struct TASK *task)
{
	if (task == 0) {
		return 0;
	}
	if (task->protected != 0) {
		return 1;
	}
	/* kernel / dwm / shell console are core processes by name */
	if (task->name[0] == 'k' && task->name[1] == 'e' && task->name[2] == 'r' && task->name[3] == 'n') return 1;
	if (task->name[0] == 'd' && task->name[1] == 'w' && task->name[2] == 'm') return 1;
	if (task->name[0] == 'c' && task->name[1] == 'o' && task->name[2] == 'n') return 1;
	return 0;
}

/* copy a command line into the task's cached cmd buffer (process tree view) */
void task_set_cmdline(struct TASK *task, char *cl)
{
	int k;
	if (task == 0) {
		return;
	}
	if (cl == 0) {
		cl = "";
	}
	for (k = 0; k < 63 && cl[k] != 0; k++) {
		task->cmd[k] = cl[k];
	}
	task->cmd[k] = 0;
	task->cmdline = task->cmd;
	return;
}

/* ---- per task fpu self test (diagnostic slots 50..53) ---------------- */

static volatile int tfpu_done[2];
static volatile unsigned int tfpu_bad[2];
static volatile unsigned int tfpu_last[2];

static void tfpu_slot(int n, unsigned int v)
{
	*(volatile unsigned int *) (0xA000 + n * 4) = v;
	return;
}

static void task_fpu_body(int k)
{
	unsigned int want = (k == 0) ? 0x037f : 0x077f, got, i;

	asm_fpu_setcw(want);
	tfpu_bad[k] = 0;
	for (i = 0; i < 40; i++) {
		got = asm_fpu_getcw() & 0x0f3f;
		if (got != (want & 0x0f3f)) {
			tfpu_bad[k]++;
		}
		io_hlt();		/* wait for the timer to preempt us */
	}
	tfpu_last[k] = asm_fpu_getcw() & 0x0f3f;
	tfpu_done[k] = 1;
	task_sleep(task_now());	/* leave level 0 empty so the tester gets the cpu */
	for (;;) {
		io_hlt();
	}
}

static void task_fpu_a(void)
{
	task_fpu_restore_now();
	task_fpu_body(0);
}

static void task_fpu_b(void)
{
	task_fpu_restore_now();
	task_fpu_body(1);
}

static struct TASK *tfpu_spawn(void (*entry)(void))
{
	struct TASK *t = task_alloc();

	if (t == 0) {
		return 0;
	}
	t->tss.esp = memman_alloc_4k(task_memman, 32 * 1024) + 32 * 1024;
	t->tss.eip = (int) entry;
	t->tss.es = 1 * 8;
	t->tss.cs = 2 * 8;
	t->tss.ss = 1 * 8;
	t->tss.ds = 1 * 8;
	t->tss.fs = 1 * 8;
	t->tss.gs = 1 * 8;
	setname(t->name, "fputest");
	task_run(t, 0, 2);	/* level 0: rotate with the kernel task, which is still the only lv0 member */
	return t;
}

void task_fpu_test(void)
{
	struct TASK *a, *b;
	int spin, ok = 0;

	a = tfpu_spawn(task_fpu_a);
	b = tfpu_spawn(task_fpu_b);
	if (a == 0 || b == 0) {
		tfpu_slot(50, 0xfffffffe);
		return;
	}
	for (spin = 0; spin < 500; spin++) {
		if (tfpu_done[0] != 0 && tfpu_done[1] != 0) {
			break;
		}
		io_hlt();
	}
	if (tfpu_done[0] != 0 && tfpu_bad[0] == 0) {
		ok++;
	}
	if (tfpu_done[1] != 0 && tfpu_bad[1] == 0) {
		ok++;
	}
	tfpu_slot(50, (unsigned int) ok);
	tfpu_slot(51, (tfpu_bad[0] << 16) | (tfpu_bad[1] & 0xffff));
	tfpu_slot(52, tfpu_last[0]);
	tfpu_slot(53, tfpu_last[1]);
	/* serial log not available here: result lives in slots 50..53 */

	task_sleep(a);
	task_sleep(b);
	io_cli();
	a->flags = 0;
	b->flags = 0;
	io_sti();
	memman_free_4k(task_memman, a->tss.esp - 32 * 1024, 32 * 1024);
	memman_free_4k(task_memman, b->tss.esp - 32 * 1024, 32 * 1024);
	task_fpu_release(a);
	task_fpu_release(b);
	return;
}

/* ---- per cpu task scheduling self test (diagnostic slots 54..63) ---- */

#define TSMP_N		3

static volatile int tsmp_done[TSMP_N];
static volatile int tsmp_first[TSMP_N];
static volatile int tsmp_last[TSMP_N];
static volatile unsigned int tsmp_bad[TSMP_N];
static volatile unsigned int tsmp_mig[TSMP_N];
static struct TASK *tsmp_task[TSMP_N];
static unsigned int tsmp_stk[TSMP_N];

static void tsmp_slot(int n, unsigned int v)
{
	*(volatile unsigned int *) (0xA000 + n * 4) = v;
	return;
}

static void tsmp_body(int k)
{
	unsigned int want = 0x037f + (unsigned int) k * 0x0100, got, i;
	int c, c0;

	task_fpu_restore_now();
	asm_fpu_setcw(want);		/* a private control word per worker */
	c0 = smp_this_cpu();
	tsmp_first[k] = c0;
	tsmp_last[k] = c0;
	tsmp_bad[k] = 0;
	tsmp_mig[k] = 0;
	for (i = 0; i < 50; i++) {
		got = asm_fpu_getcw() & 0x0f3f;
		if (got != (want & 0x0f3f)) {
			tsmp_bad[k]++;
		}
		c = smp_this_cpu();
		if (c != c0) {
			tsmp_mig[k]++;
			c0 = c;
			tsmp_last[k] = c;
		}
		io_hlt();		/* give the tick a chance to move us */
	}
	tsmp_done[k] = 1;
	task_sleep(task_now());
	for (;;) {
		io_hlt();
	}
}

static void tsmp_a(void)
{
	tsmp_body(0);
}

static void tsmp_b(void)
{
	tsmp_body(1);
}

static void tsmp_c(void)
{
	tsmp_body(2);
}

static struct TASK *tsmp_spawn(void (*entry)(void), int k)
{
	struct TASK *t = task_alloc();
	unsigned int stk;

	if (t == 0) {
		return 0;
	}
	stk = memman_alloc_4k(task_memman, 32 * 1024);
	if (stk == 0) {
		t->flags = 0;
		return 0;
	}
	tsmp_stk[k] = stk;
	t->tss.esp = stk + 32 * 1024;
	t->tss.eip = (int) entry;
	t->tss.es = 1 * 8;
	t->tss.cs = 2 * 8;
	t->tss.ss = 1 * 8;
	t->tss.ds = 1 * 8;
	t->tss.fs = 1 * 8;
	t->tss.gs = 1 * 8;
	setname(t->name, "smpwork");
	/* park every worker on ap 1 and let the other aps steal: that is
	 * what proves both the queues and the migration are live */
	task_run_cpu(t, 1, 0, 2);
	return t;
}

void task_smp_test(void)
{
	int n = smp_cpu_count(), nw, k, spin, done, cpu, ran_cpus, ok = 0, bitmap = 0;
	unsigned int bad = 0, mig = 0, sw = 0, st = 0;

	if (n <= 1) {
		tsmp_slot(54, 0xffff);	/* single core: nothing to spread on */
		return;
	}
	nw = n - 1;
	if (nw > TSMP_N) {
		nw = TSMP_N;
	}

	tsmp_task[0] = tsmp_spawn(tsmp_a, 0);
	tsmp_task[1] = tsmp_spawn(tsmp_b, 1);
	tsmp_task[2] = tsmp_spawn(tsmp_c, 2);
	for (k = 0; k < nw; k++) {
		if (tsmp_task[k] == 0) {
			tsmp_slot(54, 0xfffffffe);
			return;
		}
	}

	for (spin = 0; spin < 400; spin++) {
		done = 0;
		for (k = 0; k < nw; k++) {
			if (tsmp_done[k] != 0) {
				done++;
			}
		}
		if (done == nw) {
			break;
		}
		io_hlt();
	}

	done = 0;
	ran_cpus = 0;
	for (k = 0; k < nw; k++) {
		if (tsmp_done[k] != 0) {
			done++;
			bad += tsmp_bad[k];
			mig += tsmp_mig[k];
			tsmp_slot(61 + k, (unsigned int) tsmp_first[k]);
			cpu = tsmp_first[k];
			if (cpu >= 0 && cpu < 32) {
				if ((bitmap & (1 << cpu)) == 0) {
					bitmap |= 1 << cpu;
					ran_cpus++;
				}
			}
		}
	}
	for (cpu = 1; cpu < n && cpu < task_max_cpu; cpu++) {
		sw += (unsigned int) taskctl->cpu[cpu].switches;
		st += (unsigned int) taskctl->cpu[cpu].steals;
	}
	if (done == nw && bad == 0 && ran_cpus >= nw) {
		ok = 1;
	}

	tsmp_slot(54, (unsigned int) done);
	tsmp_slot(55, (unsigned int) bitmap);
	tsmp_slot(56, bad);
	tsmp_slot(57, sw);
	tsmp_slot(58, st);
	tsmp_slot(59, mig);
	tsmp_slot(60, (unsigned int) ok);

	/* let the workers reach their own task_sleep, then reap them */
	for (spin = 0; spin < 500; spin++) {
		done = 0;
		for (k = 0; k < nw; k++) {
			if (tsmp_task[k]->flags != 2) {
				done++;
			}
		}
		if (done == nw) {
			break;
		}
		io_hlt();
	}
	for (k = 0; k < nw; k++) {
		if (tsmp_task[k]->flags == 2) {
			task_remove(tsmp_task[k]);
		}
		io_cli();
		tsmp_task[k]->flags = 0;
		io_sti();
		/* the stack is parked, never reused: a worker may still be
		 * sitting in it on its own cpu, so it must not go back to the
		 * allocator (that is what trashed low memory in the first run) */
	}
	/* hand every ap back to a pristine, empty queue: whatever happened
	 * during the test must not leak into normal operation */
	for (cpu = 1; cpu < task_max_cpu; cpu++) {
		taskctl->cpu[cpu].tid = -1;
		taskctl->cpu[cpu].now_lv = 0;
		taskctl->cpu[cpu].lv_change = 1;
		for (k = 0; k < MAX_TASKLEVELS; k++) {
			taskctl->cpu[cpu].level[k].running = 0;
			taskctl->cpu[cpu].level[k].now = 0;
		}
	}
	task_glock = 0;
	return;
}

/* 1.76: every task runs in the kernel address space for now.  Called once
 * paging is on so slots that were built before pg_init() get the real cr3. */
void task_set_cr3_all(unsigned int cr3)
{
	int i;

	if (taskctl == 0) {
		return;
	}
	for (i = 0; i < MAX_TASKS; i++) {
		taskctl->tasks0[i].tss.cr3 = (int) cr3;
	}
	return;
}

/* Alpha 1.77: point one task at its own page directory.  No switch code is
 * needed - the hardware task switch loads CR3 from the TSS at offset 0x1C. */
void task_set_pd(struct TASK *t, unsigned int pd)
{
	if (t != 0) {
		t->tss.cr3 = (int) pd;
	}
	return;
}


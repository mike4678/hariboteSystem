#include "sched.h"
#include "smp.h"
#include "acpi.h"
#include "mm.h"
#include "asm64.h"
#include "kstring.h"
#include "user.h"

#define MAXCPU 256
#define TASK_STACK_SIZE (16 * 1024)
#define MISFIT_MAX 8

/* Round-robin slice, in timer ticks. 5 ticks at 100 Hz = 50 ms: long enough
   that a real workload is not chopped up, short enough that a runaway thread
   cannot lock a core for a noticeable time. */
#define SLICE_TICKS 5

static struct task *runq[MAXCPU];       /* runnable list per cpu (APIC id) */
static struct task *idle_task[MAXCPU];  /* idle task descriptor per cpu */
static struct task  idle_slots[MAXCPU];
static struct task  boot_slots[MAXCPU]; /* AP / BSP bootstrap context slot */
static struct task *current[MAXCPU];    /* current task per cpu */
static u32 tid_next = 1;
static u32 sched_live = 0;
/* Ticks that landed while a task was executing at CPL3. Proves ring-3 code is
   preemptible, i.e. the iretq path back into user mode really works. */
static volatile u32 user_ticks = 0;
static volatile u32 user_cpu_ticks[MAXCPU];  /* ring-3 ticks per core */

/* Per-core pointer to the FXSAVE area of the task currently on that core.
   asm64.asm reads it as `[rel fpu_slot + apic_id*8]` in the timer and syscall
   stubs: on entry it is the outgoing task (save), after a possible switch it
   is the incoming one (restore). A flat array avoids adding a field to
   struct percpu and re-deriving %gs offsets. */
void *fpu_slot[MAXCPU];

/* asm64.asm: sti, then call the entry point handed over in rbx. */
extern void task_start(void);
/* user.c: ring-3 trampoline, runs on a fresh user task's kernel stack. */
extern void user_task_entry(void);

static void sched_apply_as(struct task *t);

void sched_init(void)
{
    u32 i;
    for (i = 0; i < MAXCPU; i++) {
        runq[i]    = 0;
        current[i] = 0;
        idle_slots[i].tid       = 0;
        idle_slots[i].state     = TASK_IDLE;
        idle_slots[i].cpu       = i;
        idle_slots[i].priority  = PRIO_LOW;
        idle_slots[i].stack_top = 0;
        idle_slots[i].entry     = 0;
        idle_slots[i].stack     = 0;
        idle_slots[i].next      = 0;
        idle_slots[i].prev      = 0;
        idle_slots[i].queued    = 0;
        idle_slots[i].run_count = 0;
        idle_slots[i].last_cpu  = i;
        idle_slots[i].slice     = 0;
        idle_task[i] = &idle_slots[i];

        kmemset(&boot_slots[i], 0, sizeof(struct task));
        boot_slots[i].tid      = 0;
        boot_slots[i].state    = TASK_RUNNING;
        boot_slots[i].cpu      = i;
        boot_slots[i].priority = PRIO_LOW;
        boot_slots[i].last_cpu = i;
        boot_slots[i].slice    = 0;
    }
    sched_live = 1;
}

u32 sched_cpu_of_self(void)
{
    struct percpu *pc = this_cpu();
    return (pc != 0) ? pc->apic_id : 0;
}

/* An E-core (hybrid efficiency core) only accepts low/normal priority work;
   high-priority and real-time tasks must stay on P cores. */
static int task_allowed_on(const struct task *t, u32 cpu)
{
    if (!acpi_is_ecore_apic(cpu)) {
        return 1;
    }
    return t->priority < PRIO_HIGH;
}

/* One lock per run queue. The owner core pops in timer/interrupt context while
   the core that created the task pushes from the outside, so the list is
   genuinely shared: without this, a push that walks the chain at the same
   moment the owner unlinks leaves a task "queued" but unreachable -- it then
   never runs again (that is exactly how the preempt ticker starved). IRQ-safe
   because the owner takes it from the timer ISR. */
static volatile u32 rq_lock[MAXCPU];

u32 sched_guard_dq;      /* a task was pushed while already queued */
u32 sched_guard_ds;      /* a task was switched to while already running */
u32 sched_retired;       /* exited tasks parked on a core instead of freed */

/* A task descriptor is either in .bss (boot slots, idle pools) or carved from
   the kernel heap, which starts at 64 MiB. Anything outside that envelope is a
   stale pointer from a freed task; cut the chain instead of walking into it. */
static int task_ptr_plausible(const struct task *t)
{
    uptr p = (uptr) t;
    return (p > 0x20000) && (p < (uptr) mm_heap_top() + 0x100000) && ((p & 7) == 0);
}

static void rq_repair(u32 cpu, struct task **at, u32 why)
{
    if (at != 0 && *at != 0) {
        kprintf("Sched: rq[%u] chain cut (%u) at %p\n", cpu, why, (void *) *at);
        *at = 0;
    }
}

static void rq_push_tail_locked(u32 cpu, struct task *t)
{
    struct task *q;
    u32 guard = 0;
    if (t->queued) {
        sched_guard_dq++;             /* never link a node twice: it corrupts */
        return;
    }
    t->next = 0;
    t->prev = 0;
    t->queued = 1;
    if (runq[cpu] == 0) {
        runq[cpu] = t;
        return;
    }
    q = runq[cpu];
    if (!task_ptr_plausible(q)) {
        rq_repair(cpu, &runq[cpu], 1);
        runq[cpu] = t;
        return;
    }
    while (q->next && guard < MAX_CPU * 4) {
        if (!task_ptr_plausible(q->next)) {
            rq_repair(cpu, &q->next, 2);
            break;
        }
        q = q->next;
        guard++;
    }
    q->next = t;
    t->prev = q;
}

static void rq_unlink_locked(u32 cpu, struct task *t)
{
    if (t->prev != 0) {
        t->prev->next = t->next;
    } else if (runq[cpu] == t) {
        runq[cpu] = t->next;
    }
    if (t->next != 0) {
        t->next->prev = t->prev;
    }
    t->next = 0;
    t->prev = 0;
    t->queued = 0;
}

static void rq_push_tail(u32 cpu, struct task *t)
{
    u64 flags = spin_irqsave(&rq_lock[cpu]);
    rq_push_tail_locked(cpu, t);
    spin_irqrestore(&rq_lock[cpu], flags);
}

static void rq_unlink(u32 cpu, struct task *t)
{
    u64 flags = spin_irqsave(&rq_lock[cpu]);
    rq_unlink_locked(cpu, t);
    spin_irqrestore(&rq_lock[cpu], flags);
}

void sched_enqueue(struct task *t)
{
    if (t == 0 || t->cpu >= MAXCPU) {
        return;
    }
    t->state = TASK_RUNNABLE;
    rq_push_tail(t->cpu, t);
}

struct task *sched_dequeue(u32 cpu)
{
    struct task *t;
    if (cpu >= MAXCPU) {
        return 0;
    }
    t = runq[cpu];
    if (t == 0) {
        return 0;
    }
    rq_unlink(cpu, t);
    return t;
}

/* Highest-priority runnable task this core is allowed to run. */
static struct task *pick_best(u32 cpu, struct task *except)
{
    struct task *q, *best = 0;
    u64 flags;
    if (cpu >= MAXCPU) {
        return 0;
    }
    flags = spin_irqsave(&rq_lock[cpu]);
    for (q = runq[cpu]; q != 0; q = q->next) {
        if (q == except) {
            continue;
        }
        if (!task_allowed_on(q, cpu)) {
            continue;
        }
        if (best == 0 || q->priority > best->priority) {
            best = q;
        }
    }
    if (best != 0) {
        rq_unlink_locked(cpu, best);
    }
    spin_irqrestore(&rq_lock[cpu], flags);
    return best;
}

struct task *sched_pick_next(u32 cpu)
{
    return pick_best(cpu, 0);
}

struct task *sched_pick_next_except(u32 cpu, struct task *except)
{
    return pick_best(cpu, except);
}

/* Drop a task from its run queue if it is still queued (used by the BSP main
   loop to withdraw its own schedulable reference when nothing else is runnable). */
void sched_cancel(struct task *t)
{
    if (t != 0 && t->queued && t->cpu < MAXCPU) {
        rq_unlink(t->cpu, t);
    }
}

struct task *sched_idle_task(u32 cpu)
{
    if (cpu < MAXCPU) {
        return idle_task[cpu];
    }
    return 0;
}

u32 sched_runnable_count(u32 cpu)
{
    u32 n = 0;
    struct task *q;
    u64 flags;
    if (cpu >= MAXCPU) {
        return 0;
    }
    flags = spin_irqsave(&rq_lock[cpu]);
    q = runq[cpu];
    while (q != 0) {
        n++;
        q = q->next;
    }
    spin_irqrestore(&rq_lock[cpu], flags);
    return n;
}

struct task *sched_current(u32 cpu)
{
    if (cpu < MAXCPU) {
        return current[cpu];
    }
    return 0;
}

void sched_bind_current(struct task *t, u32 cpu)
{
    if (cpu < MAXCPU) {
        current[cpu] = t;
    }
}

/* AP bootstrap context: a static descriptor per core, no heap allocation on
   APs. It becomes the `prev` side of the AP's first context switch. */
void sched_bind_boot(u32 cpu)
{
    if (cpu < MAXCPU) {
        boot_slots[cpu].state  = TASK_RUNNING;
        boot_slots[cpu].cpu    = cpu;
        boot_slots[cpu].queued = 0;
        current[cpu] = &boot_slots[cpu];
    }
}

/* Topology-aware placement. Score favours: an idle core over a loaded one, a
   free SMT sibling slot over a busy one, the primary SMT thread, and the BSP
   when everything ties. E cores are excluded for high-priority work. */
u32 sched_pick_cpu_for(u32 priority)
{
    u32 i, best = SCHED_ANY_CPU;
    int best_score = -1000000;

    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 id = acpi_cpu_apic_id(i);
        struct cpu_topo *tp;
        int score;

        if (id == 0xFF || !smp_cpu_online(id)) {
            continue;
        }
        tp = acpi_cpu_by_apic(id);
        if (tp != 0 && tp->ecore && priority >= PRIO_HIGH) {
            continue;
        }
        score = 100 - (int)sched_runnable_count(id) * 8;
        if (tp != 0) {
            if (tp->smt == 0) {
                score += 4;                 /* primary SMT thread first */
            }
            {
                u8 sib = acpi_smt_sibling(id);
                if (sib != 0xFF && smp_cpu_online(sib) &&
                    sched_runnable_count(sib) == 0) {
                    score += 6;             /* sibling slot free: no contention */
                }
            }
        }
        if (id == 0) {
            score += 2;
        }
        if (score > best_score) {
            best_score = score;
            best = id;
        }
    }
    return best;
}

/* Tasks that this core may not run (high-priority work on an E core) are
   pushed to a suitable core and that core gets a reschedule IPI. */
static void sched_drain_misfits(u32 cpu)
{
    struct task *pick[MISFIT_MAX];
    u32 n = 0, i;
    struct task *q;
    u64 flags;

    flags = spin_irqsave(&rq_lock[cpu]);
    for (q = runq[cpu]; q != 0 && n < MISFIT_MAX; q = q->next) {
        if (!task_allowed_on(q, cpu)) {
            pick[n++] = q;
        }
    }
    spin_irqrestore(&rq_lock[cpu], flags);
    for (i = 0; i < n; i++) {
        u32 tgt = sched_pick_cpu_for(pick[i]->priority);
        if (tgt != SCHED_ANY_CPU && tgt != cpu) {
            sched_migrate(pick[i], tgt);
        }
    }
}

/* Drain the local run queue: switch through every runnable task until none is
   left for this core, then return so the caller can idle. */
void sched_cpu_run(u32 cpu)
{
    struct task *next;
    struct percpu *pc = this_cpu();

    if (cpu >= MAXCPU) {
        return;
    }
    if (pc != 0) {
        pc->need_resched = 0;
    }

    for (;;) {
        next = sched_pick_next(cpu);
        if (next == 0) {
            sched_drain_misfits(cpu);
            break;
        }
        if (next == current[cpu]) {
            next->state = TASK_RUNNING;
            break;
        }
        sched_switch_to(next);
    }
}

/* Re-queue the current task and give another runnable task the core.
   Callable both from task context and from the timer interrupt (sched_tick). */
void sched_yield(void)
{
    u32 cpu = sched_cpu_of_self();
    struct task *self, *next;

    if (!sched_live || cpu >= MAXCPU) {
        return;
    }
    self = current[cpu];
    if (self == 0 || self->state == TASK_IDLE) {
        return;
    }

    self->state = TASK_RUNNABLE;
    sched_enqueue(self);

    next = sched_pick_next(cpu);
    if (next == 0 || next == self) {
        self->state = TASK_RUNNING;
        return;
    }
    sched_switch_to(next);
}

/* Timer tick: charge the running task a slice and preempt it when the slice is
   gone. The switch happens inside this interrupt, so the interrupted task's
   resume point is "return from sched_tick" -- its full register state is still
   sitting in the interrupt frame below us. */
void sched_tick(void)
{
    u32 cpu = sched_cpu_of_self();
    struct task *cur;
    u64 sp;

    if (!sched_live || cpu >= MAXCPU) {
        return;
    }
    cur = current[cpu];
    /* tid 0 covers the AP bootstrap slots, the BSP main loop and the idle
       tasks: those are already scheduling loops, preempting them is pointless
       and would put an "idle" context on a run queue. */
    if (cur == 0 || cur->tid == 0 || cur->state != TASK_RUNNING) {
        return;
    }
    /* Stack ownership check, and the reason no lock is needed here: a tick can
       land in the middle of sched_switch_to, after current[] already points at
       the incoming task but before its stack is live. In that window RSP still
       belongs to the outgoing task, so the core is not running `cur` and must
       not be preempted on its behalf. */
    sp = read_rsp();
    if (cur->stack == 0
        || sp < (u64)cur->stack
        || sp >= (u64)cur->stack + TASK_STACK_SIZE) {
        return;
    }
    if (cur->slice > 0) {
        cur->slice--;
        if (cur->user != 0) {
            user_ticks++;
            user_cpu_ticks[cpu]++;
        }
        return;
    }
    cur->slice = SLICE_TICKS;
    if (cur->user != 0) {
        user_ticks++;
        user_cpu_ticks[cpu]++;
    }
    sched_yield();
}

/* Switch away from the current task on `next->cpu` to `next`. The asm stub
   saves the prev callee-saved frame + stack, then restores next's. */
void sched_switch_to(struct task *next)
{
    struct task *prev;
    struct percpu *pc;
    u32 cpu;

    if (next == 0 || next->cpu >= MAXCPU) {
        return;
    }
    cpu  = next->cpu;
    prev = current[cpu];
    pc   = this_cpu();

    /* A task that is already TASK_RUNNING is executing on its core: entering it
       a second time would consume its saved frame twice and jump to garbage.
       This is a guard, not a fix -- see the counters in the boot report. */
    if (next != prev && next->state == TASK_RUNNING) {
        sched_guard_ds++;
        return;
    }

    /* Deferred free: `zombie` is the task that exited on this core last time.
       It is only safe to release now, because we are demonstrably running on
       someone else's stack (not prev's and not the zombie's). */
    if (pc != 0 && pc->zombie != 0
        && pc->zombie != (void *)prev && pc->zombie != (void *)next) {
        struct task *z = (struct task *)pc->zombie;
        pc->zombie = 0;
        /* A task can be freed only once it is off every run queue. If it is
           still linked, the link is what would later be walked into freed
           memory -- unlink first, and say so. */
        if (z->queued) {
            kprintf("Sched: zombie tid=%u still queued on cpu=%u, unlinking\n",
                    z->tid, z->cpu);
            rq_unlink(z->cpu, z);
        }
        /* Retire instead of free (Alpha 1.75). Freeing the descriptor and its
           kernel stack here proved unsafe: a task can still be reachable from
           a run-queue link or a stale current[] slot, and a resumed frame on a
           recycled stack silently corrupts whatever now owns that memory (the
           symptom was a free-list header that no longer parsed). Retiring costs
           16 KiB per exited task and removes the whole class of bug; recycling
           comes back with the process-reaper rewrite. */
        z->state = TASK_DEAD;
        z->next  = pc->retired;
        pc->retired = z;
        sched_retired++;
    }

    next->state = TASK_RUNNING;
    next->run_count++;
    next->last_cpu = cpu;
    next->slice = SLICE_TICKS;
    current[cpu] = next;
    sched_apply_as(next);

    if (prev != 0 && prev != next) {
        if (prev->state == TASK_RUNNING) {
            prev->state = TASK_RUNNABLE;
        }
        task_switch(prev, next);
    }
}

/* Move a task that is not currently executing to another core; the target core
   is poked with a 0x80 reschedule IPI so it leaves idle immediately. */
int sched_migrate(struct task *t, u32 target_cpu)
{
    u32 old;

    if (t == 0 || target_cpu >= MAXCPU) {
        return -1;
    }
    old = t->cpu;
    if (old == target_cpu) {
        return 0;
    }
    if (current[old] == t) {
        return -2;                  /* running: live migration not supported */
    }
    if (t->queued) {
        rq_unlink(old, t);
    }
    t->cpu    = target_cpu;
    t->state  = TASK_RUNNABLE;
    rq_push_tail(target_cpu, t);
    if (target_cpu != sched_cpu_of_self()) {
        smp_send_resched(target_cpu);
    }
    return 0;
}

/* Allocate a task with its private kernel stack and build the initial switch
   frame: return address = entry, then zeroed callee-saved slots matching the
   task_switch pop order. */
struct task *sched_create_task_on(u64 entry, u32 cpu, u32 priority)
{
    struct task *t = kmalloc(sizeof(struct task));
    u64 *sp;

    if (t == 0) {
        return 0;
    }
    t->stack = kmalloc(TASK_STACK_SIZE);
    if (t->stack == 0) {
        kfree(t);
        return 0;
    }
    /* FXSAVE needs a 16-byte aligned 512-byte area; kmalloc only promises 8. */
    t->fpu_raw = kmalloc(512 + 16);
    if (t->fpu_raw == 0) {
        kfree(t->stack);
        kfree(t);
        return 0;
    }
    t->fpu = (void *)(uptr)(((u64)(uptr)t->fpu_raw + 15) & ~15ULL);
    kmemset(t->fpu, 0, 512);
    if (cpu == SCHED_ANY_CPU) {
        cpu = sched_pick_cpu_for(priority);
        if (cpu == SCHED_ANY_CPU) {
            cpu = 0;
        }
    }
    t->tid       = tid_next++;
    t->state     = TASK_RUNNABLE;
    t->cpu       = cpu;
    t->priority  = priority;
    t->entry     = entry;
    t->next      = 0;
    t->prev      = 0;
    t->queued    = 0;
    t->run_count = 0;
    t->last_cpu  = cpu;
    t->slice     = SLICE_TICKS;
    t->stack_top = (u64)t->stack + TASK_STACK_SIZE;
    t->parent    = 0;
    t->wait_tid  = 0;
    t->wait_done = 0;
    t->wait_status = 0;
    t->ustack_lo = 0;
    t->ustack_hi = 0;
    t->user_rax  = 0;

    /* Initial frame. task_switch pops r15 first (lowest address) and rbx last,
       then rets through the slot above the register block -- so the writes
       below run from the return slot downwards. Entry goes in rbx and the
       return target is the asm trampoline, which enables interrupts before
       calling it: a task first switched in *from inside the timer interrupt*
       would otherwise inherit IF=0 from the interrupt gate and never be
       ticked again. */
    sp = (u64 *)t->stack_top;
    *--sp = (u64)task_start;    /* return target */
    *--sp = entry;              /* rbx: entry point, consumed by task_start */
    *--sp = 0;                  /* rbp */
    *--sp = 0;                  /* rsi */
    *--sp = 0;                  /* rdi */
    *--sp = 0;                  /* r12 */
    *--sp = 0;                  /* r13 */
    *--sp = 0;                  /* r14 */
    *--sp = 0;                  /* r15 */
    t->stack_top = (u64)sp;

    return t;
}

/* Publish a fully initialised task on its core's run queue. Split out of
 * sched_create_task_on() on purpose: once the target core can be an AP, it may
 * pick the task the instant it is queued. Everything a new task needs (its
 * address space, user_rip/rsp, ustack window) must be filled in *before* this
 * call, or the AP runs a half-built task. */
void sched_start_task(struct task *t)
{
    if (t == 0 || t->cpu >= MAXCPU) {
        return;
    }
    t->state = TASK_RUNNABLE;
    t->queued = 0;
    rq_push_tail(t->cpu, t);
    if (t->cpu != sched_cpu_of_self()) {
        smp_send_resched(t->cpu);
    }
}

struct task *sched_create_task(u64 entry, u32 cpu)
{
    struct task *t = sched_create_task_on(entry, cpu, PRIO_LOW);

    sched_start_task(t);
    return t;
}

/* ------------------------- ring-3 task support ------------------------- */

static u32 exit_count = 0;

/* Point this core at the address space / kernel stack the incoming task needs.
   Runs before task_switch while still on the outgoing stack, which lives in the
   shared kernel half and therefore survives the CR3 change. */
static void sched_apply_as(struct task *t)
{
    struct percpu *pc;

    if (t == 0) {
        return;
    }
    pc = this_cpu();
    if (t->user) {
        if (pc != 0 && t->kstack_top != 0) {
            pc->tss.rsp0 = t->kstack_top;   /* ring3 -> ring0 stack switch */
        }
        if (t->as != 0) {
            as_switch(t->as);
        }
    } else if (t->as != 0) {
        as_switch(t->as);
    } else if (as_current() != as_kernel()) {
        as_switch(as_kernel());
    }
    /* Publish this task's FPU area for the stubs on this core: the restore on
       the way out of the interrupt must load the *incoming* task's state. */
    if (t->cpu < MAXCPU) {
        fpu_slot[t->cpu] = t->fpu;
    }
}

struct task *sched_create_user_task(struct addrspace *as, u64 rip, u64 rsp,
                                    u32 cpu_or_ANY, u32 priority)
{
    return sched_create_user_task_rax(as, rip, rsp, 0, cpu_or_ANY, priority);
}

struct task *sched_create_user_task_rax(struct addrspace *as, u64 rip, u64 rsp,
                                        u64 rax, u32 cpu_or_ANY, u32 priority)
{
    struct task *t = sched_create_task_on((u64)user_task_entry, cpu_or_ANY, priority);

    if (t == 0) {
        return 0;
    }
    t->as         = as;
    t->user       = 1;
    t->user_rip   = rip;
    t->user_rsp   = rsp;
    t->kstack_top = (u64)t->stack + TASK_STACK_SIZE;
    t->user_rax   = rax;
    return t;                      /* caller fills ustack_* then sched_start_task() */
}

/* wait(): park until the child's exit path hands us a status. The child wakes
   us by flipping wait_done and putting us back on our run queue, so the loop
   below simply re-checks after every switch back in. */
int sched_wait_child(struct task *self, u32 tid, u32 *status)
{
    u32 cpu;

    if (!sched_live || self == 0 || status == 0) {
        return -1;
    }
    cpu = sched_cpu_of_self();
    if (cpu >= MAXCPU || current[cpu] != self) {
        return -1;
    }
    self->wait_tid  = tid;
    self->wait_done = 0;

    cpu_sti();                        /* we are inside a gate with IF=0 */
    while (!self->wait_done) {
        struct task *next;

        self->state = TASK_BLOCKED;
        next = sched_pick_next(cpu);
        if (next == 0 || next == self) {
            /* Nothing else to run: the only thing that can wake us is another
               core running the child, so idle instead of spinning. */
            self->state = TASK_RUNNING;
            cpu_idle();
            continue;
        }
        sched_switch_to(next);
        /* Back: the child's exit path set RUNNABLE and re-queued us. */
    }
    *status = self->wait_status;
    self->wait_done = 0;
    return 0;
}

u32 sched_exit_count(void)
{
    return exit_count;
}

u32 sched_user_tick_count(void)
{
    return user_ticks;
}

/* How many distinct cores have actually executed ring-3 code. 1 means every
   user task got scheduled on the same core, which is what happens while the
   address space bookkeeping is global instead of per core. */
u32 sched_user_cpu_count(void)
{
    u32 i, n = 0;

    for (i = 0; i < MAXCPU; i++) {
        if (user_cpu_ticks[i] != 0) {
            n++;
        }
    }
    return n;
}

/* Terminate the calling task. Never returns: the kernel stack we are standing
   on belongs to a context that will not be resumed, and the descriptor is left
   on the core's zombie slot for the next switch on this core to free. */
void sched_exit_current(u32 code)
{
    u32 cpu = sched_cpu_of_self();
    struct percpu *pc = this_cpu();
    struct task *self, *next;

    if (!sched_live || cpu >= MAXCPU) {
        for (;;) {
            cpu_halt();
        }
    }
    self = current[cpu];
    if (self == 0 || self->tid == 0) {
        /* The bootstrap/idle context has no task to unwind to. Parking is the
           only safe option; kernel threads must never call this. */
        for (;;) {
            cpu_halt();
        }
    }

    self->state     = TASK_DEAD;
    self->exit_code = code;
    /* Hand the status to the parent before the descriptor becomes a zombie:
       the parent only needs the number, not the task. */
    if (self->parent != 0) {
        struct task *p = self->parent;

        p->wait_status = code;
        p->wait_done   = 1;
        if (p->state == TASK_BLOCKED) {
            p->state = TASK_RUNNABLE;
            rq_push_tail(p->cpu, p);
            if (p->cpu != cpu) {
                smp_send_resched(p->cpu);
            }
        }
        self->parent = 0;
    }
    if (self->as != 0) {
        /* Back to the kernel space before the tables go away: CR3 may still be
           pointing at this address space right now. */
        as_switch(as_kernel());
        as_destroy(self->as);
        self->as = 0;
    }
    if (self->user) {
        /* Ring-3 exit hook: whatever the task was driving in the kernel (its
           windows, M4b) has to go with it. Called after the address space is
           gone, so nothing can fault on the dead task's memory here. */
        user_on_task_exit(self->tid);
    }
    exit_count++;
    if (pc != 0) {
        pc->zombie = self;
    }

    /* The exit can be reached from a syscall or an exception gate, both of
       which run with IF=0. Re-enable interrupts before ever halting below,
       otherwise a core with nothing to run would sleep forever. */
    cpu_sti();
    for (;;) {
        next = sched_pick_next(cpu);
        if (next != 0 && next != self) {
            break;
        }
        cpu_idle();
    }

    next->state     = TASK_RUNNING;
    next->run_count++;
    next->last_cpu  = cpu;
    next->slice     = SLICE_TICKS;
    current[cpu]    = next;
    sched_apply_as(next);
    task_switch(self, next);          /* prev slot reused as scratch */

    for (;;) {
        cpu_halt();                   /* not reached */
    }
}

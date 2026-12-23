#ifndef MYOS_SCHED_H
#define MYOS_SCHED_H
#include "types.h"

struct addrspace;

/* Task states. */
#define TASK_RUNNABLE 0
#define TASK_RUNNING  1
#define TASK_IDLE     2
#define TASK_DEAD     3
#define TASK_BLOCKED  4     /* off all run queues, waiting on something */

/* Priority bands. Efficiency cores (hybrid P/E CPUs) only accept tasks below
   PRIO_HIGH; higher-priority work is placed on and migrated to P cores. */
#define PRIO_LOW      0
#define PRIO_NORMAL   1
#define PRIO_HIGH     2
#define PRIO_RT       3

/* "place me anywhere" hint for sched_create_task_on(). */
#define SCHED_ANY_CPU 0xFFFFFFFFu

/*
 * Minimal 64-bit kernel task descriptor. The context switcher saves/restores
 * callee-saved registers and the private kernel stack; stack_top sits at offset
 * 16 (matched by the task_switch asm stub), so no field may be inserted above.
 */
struct task {
    u32  tid;
    u32  state;        /* TASK_* */
    u32  cpu;          /* bound / current cpu (APIC id index) */
    u32  priority;
    u64  stack_top;    /* saved kernel stack pointer (switch context) */
    u64  entry;         /* task entry function address */
    void *stack;       /* private kernel stack base (for later free) */
    struct task *next;
    struct task *prev;
    u32  queued;       /* 1 = linked on some cpu's run queue */
    u32  run_count;    /* times this task was switched in */
    u32  last_cpu;     /* cpu it last ran on */
    u32  slice;        /* ticks left in this round-robin slice (0 = expired) */

    /* Ring-3 tasks (Alpha 1.68). Appended below the fixed offsets above:
       `stack_top` must stay at offset 16 for the task_switch stub. */
    struct addrspace *as;   /* address space, 0 = kernel space */
    u64  kstack_top;        /* kernel stack top -> TSS.rsp0 on switch-in */
    u64  user_rip;          /* ring-3 entry point */
    u64  user_rsp;          /* ring-3 stack top */
    u32  user;              /* 1 = user (ring-3) task */
    u32  exit_code;         /* valid once state == TASK_DEAD */

    /* FXSAVE image of this task's FPU/SSE state (512B, 16B aligned). Saved by
       the timer/syscall stubs on entry, restored right before the return to
       the task, so SSE in one task can never leak into another. */
    void *fpu;
    void *fpu_raw;

    /* Process model (Alpha 1.70): parent/child link, exit status handover and
       the lazily-backed user stack window for demand paging. */
    struct task *parent;        /* who is allowed to wait() for us */
    u32  wait_tid;              /* tid this task is waiting for (0 = any) */
    volatile u32 wait_done;     /* child exited, wait_status is valid */
    volatile u32 wait_status;
    u64  ustack_lo;             /* demand-paging window: [lo, hi) */
    u64  ustack_hi;
    u64  user_rax;              /* initial rax for a forked child (0 = child) */
};

void sched_init(void);

/* Per-CPU run queue operations. */
void         sched_enqueue(struct task *t);
struct task *sched_dequeue(u32 cpu);
struct task *sched_pick_next(u32 cpu);   /* best runnable for that cpu, else 0 */
struct task *sched_pick_next_except(u32 cpu, struct task *except);
void         sched_cancel(struct task *t);   /* unlink if still queued */
struct task *sched_idle_task(u32 cpu);
u32          sched_runnable_count(u32 cpu);

/* Current task / switch / creation. */
struct task *sched_current(u32 cpu);
void         sched_switch_to(struct task *next);
void         sched_bind_current(struct task *t, u32 cpu);
void         sched_bind_boot(u32 cpu);          /* AP bootstrap context slot */
void         sched_yield(void);
struct task *sched_create_task(u64 entry, u32 cpu);
struct task *sched_create_task_on(u64 entry, u32 cpu_or_ANY, u32 priority);
void sched_start_task(struct task *t);   /* queue a fully initialised task */

/* Ring-3 task: takes ownership of `as` (destroyed when the task exits), starts
   at `rip` on a fresh user stack at `rsp`. Pinned to one core because CR3 is
   still switched per core without cross-core address-space tracking. */
struct task *sched_create_user_task(struct addrspace *as, u64 rip, u64 rsp,
                                    u32 cpu_or_ANY, u32 priority);

/* Same, but the task enters ring 3 with rax preset. fork() uses rax=0 so the
   child resumes right after the int 0x40 with "you are the child". */
struct task *sched_create_user_task_rax(struct addrspace *as, u64 rip, u64 rsp,
                                        u64 rax, u32 cpu_or_ANY, u32 priority);

/* Block until the child `tid` exits (or, with tid 0, any child of this task) and
   hand over its exit code. Returns 0 ok, -1 no such child / bad caller. */
int sched_wait_child(struct task *self, u32 tid, u32 *status);

/* Terminate the calling task. Frees its address space, parks its descriptor on
   the core's deferred-free slot and switches away; never returns. */
void sched_exit_current(u32 code);

/* Number of tasks that have exited (any reason). */
u32 sched_exit_count(void);

/* Ticks that interrupted a task running at CPL3 (ring-3 preemption proof). */
u32 sched_user_tick_count(void);
u32 sched_user_cpu_count(void);
extern u32 sched_guard_dq;
extern u32 sched_guard_ds;
extern u32 sched_retired;
   /* distinct cores that ran ring-3 code */

/* Run the local run queue until it drains (AP idle loop / BSP main loop). */
void sched_cpu_run(u32 cpu);

/* Called from the LAPIC timer stub on every tick. Charges the running task's
   slice and, when it expires, switches away from it right there in the
   interrupt -- this is what makes a task that never calls sched_yield()
   preemptible. Safe to call with interrupts off; never re-enters itself. */
void sched_tick(void);

/* Move a not-yet-running task to another core and poke that core with 0x80.
   Returns 0 ok, -1 bad args, -2 the task is currently executing. */
int sched_migrate(struct task *t, u32 target_cpu);

/* Topology-aware placement: best core for a task of `priority`. */
u32 sched_pick_cpu_for(u32 priority);

u32 sched_cpu_of_self(void);

#endif

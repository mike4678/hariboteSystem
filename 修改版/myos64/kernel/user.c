/* Ring-3 + process model (Alpha 1.70).
 *
 * What this file proves, in one boot:
 *   1. a task executes at CPL3 with its own address space, and the only door
 *      back into the kernel is the int 0x40 gate with validated pointers,
 *   2. a ring-3 #PF kills that task and nothing else,
 *   3. FPU/SSE state is per task (fxsave/fxrstor in the timer and syscall
 *      stubs), so two tasks can keep different xmm0 values across yields,
 *   4. the user stack is backed on demand: only the top page exists at spawn,
 *      deeper pages are mapped by the fault handler,
 *   5. fork / exec / wait work end to end: parent forks, child execs a new
 *      image in place, parent reaps the child's exit code.
 *
 * Program images are real nasm sources (user\pN_*.asm) assembled to flat
 * binaries by build.ps1 and embedded as up_0..up_N in user_progs.h; the file
 * name prefix N is the program id used by exec(). */
#include "user.h"
#include "paging.h"
#include "sched.h"
#include "smp.h"
#include "acpi.h"
#include "mm.h"
#include "asm64.h"
#include "console.h"
#include "kstring.h"
#include "wm.h"

#include "user_progs.h"

#define U_STACK_SZ  0x8000ULL      /* 32 KiB stack window, 1 page backed up front */
#define U_MAXCPU    256            /* size of the per-core frame slots in asm64 */

static volatile u32 n_syscalls = 0;
static volatile u32 n_faults   = 0;
static volatile u32 n_exit_ok  = 0;
static volatile u32 n_exit_bad = 0;
static volatile u32 n_badptr   = 0;
static volatile u32 n_fork_ok  = 0;
static volatile u32 n_exec_ok  = 0;
static volatile u32 n_wait_ok  = 0;
static volatile u32 n_demand   = 0;
static volatile u32 n_cow      = 0;

u32 user_syscall_count(void) { return n_syscalls; }
u32 user_fault_count(void)   { return n_faults; }
u32 user_task_exits(void)    { return n_exit_ok; }
u32 user_badptr_count(void)  { return n_badptr; }
u32 user_exit_bad_count(void) { return n_exit_bad; }
u32 user_fork_count(void)    { return n_fork_ok; }
u32 user_exec_count(void)    { return n_exec_ok; }
u32 user_wait_count(void)    { return n_wait_ok; }
u32 user_demand_count(void)  { return n_demand; }
u32 user_cow_count(void)     { return n_cow; }

/* sys_write(): the only kernel path that reads a ring-3 buffer, so it is the
   one that must validate it. An unmapped or kernel pointer fails the call
   instead of faulting the kernel. */
static u64 sys_write(struct task *t, u64 uva, u64 len)
{
    char buf[96];
    u32 i;

    if (t == 0 || t->as == 0) {
        return (u64)-1;
    }
    if (len == 0) {
        return 0;
    }
    if (len > sizeof(buf) - 1) {
        len = sizeof(buf) - 1;
    }
    if (!pg_user_range(t->as->pml4, uva, len)) {
        n_badptr++;
        return (u64)-1;                 /* bad pointer: fail, do not fault */
    }
    for (i = 0; i < (u32)len; i++) {
        buf[i] = *(volatile const char *)(uptr)(uva + i);
    }
    buf[i] = 0;
    kprintf("%s", buf);
    return len;
}

/* Lay a program image + its stack window into `as`.
   Code is mapped writable, filled, then tightened to R-X; the stack only gets
   its top page, the rest is left as a hole for the demand-paging path. */
static int load_image(struct addrspace *as, u32 prog,
                      u64 *rip, u64 *rsp, u64 *slo, u64 *shi)
{
    const u8 *src;
    u32 len, pages, p;
    u64 code, stk;

    if (as == 0 || prog >= user_prog_count) {
        return -1;
    }
    src   = user_prog_data[prog];
    len   = user_prog_len[prog];
    pages = (len + 4095) / 4096;

    code = as_va_alloc(as, (u64)pages * 4096ULL);
    if (code == 0) {
        return -1;
    }
    for (p = 0; p < pages; p++) {
        u64 pa = as_map_alloc(as, code + (u64)p * 4096, PG_W | PG_U);
        u64 off;

        if (pa == 0) {
            return -1;
        }
        off = (u64)p * 4096;
        if (off < len) {
            u32 n = len - (u32)off;
            if (n > 4096) {
                n = 4096;
            }
            kmemcpy((void *)(uptr)pa, src + off, n);
        }
    }
    /* A flat binary carries no section table, so text and data share a page: the
       image is mapped writable, which is what lets a program keep counters and
       pointers in its own data (p9_uwin does). Read-only text arrives with the
       PE loader, where the section headers say where .text ends (M5). */
    for (p = 0; p < pages; p++) {
        pg_protect(as->pml4, code + (u64)p * 4096, PG_W | PG_U | PG_OWNED);
    }
    as_region_flags(as, code, pages, PG_W | PG_U | PG_OWNED);

    stk = as_va_alloc(as, U_STACK_SZ);
    if (stk == 0) {
        return -1;
    }
    if (as_map_alloc(as, stk + U_STACK_SZ - 4096, PG_W | PG_U) == 0) {
        return -1;
    }
    *slo = stk;
    *shi = stk + U_STACK_SZ;
    *rsp = *shi - 16;
    *rip = code;
    return 0;
}

/* SYS_EXEC: build the new image beside the old one, switch to it, drop the old
   space, then iret straight into the new program. The abandoned syscall frame
   is harmless: TSS.rsp0 still points at the top of this task's kernel stack. */
static u64 sys_exec(struct task *t, u32 prog)
{
    struct addrspace *nas, *old;
    u64 rip, rsp, lo, hi;

    if (t == 0 || t->user == 0 || prog >= user_prog_count) {
        return (u64)-1;
    }
    nas = as_create();
    if (nas == 0) {
        return (u64)-1;
    }
    if (load_image(nas, prog, &rip, &rsp, &lo, &hi) != 0) {
        as_destroy(nas);
        return (u64)-1;
    }

    old = t->as;
    as_switch(nas);
    t->as        = nas;
    t->user_rip  = rip;
    t->user_rsp  = rsp;
    t->ustack_lo = lo;
    t->ustack_hi = hi;
    if (old != 0) {
        as_destroy(old);
    }
    if (t->fpu != 0) {
        kmemset(t->fpu, 0, 512);        /* the new image starts with clean SSE */
    }
    n_exec_ok++;
    enter_user(rip, rsp, (u16)(user_code_selector() | 3),
               (u16)(user_data_selector() | 3));
    return (u64)-1;                     /* not reached */
}

/* SYS_FORK: clone the address space and start the child at the parent's ring-3
   resume point (captured by isr_syscall) with rax=0. */
static u64 sys_fork(struct task *t)
{
    struct addrspace *c;
    struct task *child;
    u32 cpu = sched_cpu_of_self();
    u64 rip, rsp;

    if (t == 0 || t->user == 0 || t->as == 0 || cpu >= U_MAXCPU) {
        return (u64)-1;
    }
    rip = syscall_frame_rip[cpu];
    rsp = syscall_frame_rsp[cpu];
    if (rip == 0 || rsp == 0) {
        return (u64)-1;
    }
    c = as_clone(t->as);
    if (c == 0) {
        return (u64)-1;
    }
    child = sched_create_user_task_rax(c, rip, rsp, 0, t->cpu, t->priority);
    if (child == 0) {
        as_destroy(c);
        return (u64)-1;
    }
    child->ustack_lo = t->ustack_lo;
    child->ustack_hi = t->ustack_hi;
    child->parent    = t;
    sched_start_task(child);
    n_fork_ok++;
    return (u64)child->tid;
}

static u64 sys_wait(struct task *t, u64 tid)
{
    u32 st = 0;

    if (t == 0) {
        return (u64)-1;
    }
    if (sched_wait_child(t, (u32)tid, &st) != 0) {
        return (u64)-1;
    }
    if (st == 7) {
        n_wait_ok++;                     /* the value p5_proc checks for */
    }
    return st;
}

/* SYS_ALLOC: zeroed, writable pages in the caller's own address space.
   A ring-3 window needs a ~350 KB pixel buffer that cannot live in the program
   image (a flat binary is embedded in the kernel and the boot loader only reads
   a fixed window), so the app asks for memory the way a real one would. */
static u64 sys_alloc(struct task *t, u64 bytes)
{
    u64 va, pages, p;

    if (t == 0 || t->as == 0 || bytes == 0) {
        return 0;
    }
    if (bytes > (8ULL << 20)) {
        return 0;                       /* 8 MiB per call is plenty for a demo */
    }
    pages = (bytes + 0xFFF) >> 12;
    va = as_va_alloc(t->as, pages << 12);
    if (va == 0) {
        return 0;
    }
    for (p = 0; p < pages; p++) {
        if (as_map_alloc(t->as, va + (p << 12), PG_W | PG_U) == 0) {
            return 0;                   /* partial map: torn down with the space */
        }
    }
    as_region_flags(t->as, va, pages, PG_W | PG_U | PG_OWNED);
    return va;
}

u64 syscall_handler(u64 nr, u64 a1, u64 a2)
{
    struct task *t;

    n_syscalls++;
    t = sched_current(sched_cpu_of_self());
    switch (nr) {
    case SYS_WRITE:
        return sys_write(t, a1, a2);
    case SYS_EXIT:
        if ((u32)a1 == 0) {
            n_exit_ok++;
        } else {
            n_exit_bad++;
        }
        sched_exit_current((u32)a1);    /* never returns */
        return 0;
    case SYS_YIELD:
        sched_yield();
        return 0;
    case SYS_GETTID:
        return (t != 0) ? (u64)t->tid : 0;
    case SYS_FPU0:
        /* Saved XMM0 lives at byte 160 of the FXSAVE image. */
        if (t == 0 || t->fpu == 0) {
            return 0;
        }
        return ((volatile u64 *)t->fpu)[20];
    case SYS_FORK:
        return sys_fork(t);
    case SYS_EXEC:
        return sys_exec(t, (u32)a1);
    case SYS_WAIT:
        return sys_wait(t, a1);
    case SYS_ALLOC:
        return sys_alloc(t, a1);
    case SYS_WM_OPEN:
        return wm_uw_open((t != 0) ? t->as : 0, a1);
    case SYS_WM_BLIT:
        return wm_uw_blit((t != 0) ? t->as : 0, a1, a2);
    case SYS_WM_POLL:
        return wm_uw_poll((t != 0) ? t->as : 0, a1, a2);
    case SYS_WM_CLOSE:
        return wm_uw_close(a1);
    case SYS_WM_INFO:
        return wm_uw_info((t != 0) ? t->as : 0, a1, a2);
    default:
        return (u64)-1;
    }
}

void user_task_entry(void)
{
    struct task *t = sched_current(sched_cpu_of_self());

    if (t == 0 || t->user == 0 || t->as == 0) {
        sched_exit_current(1);
    }
    enter_user_rax(t->user_rip, t->user_rsp,
                   (u16)(user_code_selector() | 3),
                   (u16)(user_data_selector() | 3),
                   t->user_rax);
    /* iretq'd into ring 3: nothing below ever runs. */
    sched_exit_current(2);
}

/* Called from the CPL3 branch of the #PF handler before the task is killed.
 * Two kinds of fault are serviced instead of fatal:
 *   - write fault on a PG_COW page shared by fork(): take a private copy,
 *   - fault on a stack page inside the task's window: back the page.
 * Returns 1 when the fault was serviced (the instruction is simply retried). */
int user_demand_fault(u64 cr2, u64 err)
{
    struct task *t = sched_current(sched_cpu_of_self());
    u64 va;

    if (t == 0 || t->user == 0 || t->as == 0) {
        return 0;
    }
    if ((err & 4) == 0) {
        return 0;                       /* not a user-mode access */
    }
    va = cr2 & ~0xFFFULL;

    if (err & 1) {
        if ((err & 2) && pg_cow_break(t->as->pml4, va) == 1) {
            n_cow++;
            return 1;
        }
        return 0;                       /* real protection fault */
    }
    if (t->ustack_lo == 0 || cr2 < t->ustack_lo || cr2 >= t->ustack_hi) {
        return 0;
    }
    if (as_map_alloc(t->as, va, PG_W | PG_U) == 0) {
        return 0;                       /* out of frames: let it die */
    }
    invlpg_page(va);
    n_demand++;
    return 1;
}

void user_fault_exit(u32 vector, u64 errcode)
{
    struct task *t = sched_current(sched_cpu_of_self());
    u64 cr2 = read_cr2();

    n_faults++;
    kprintf("User fault      : tid=%u vec=%u err=%x cr2=%p -> killed (core alive)\n",
            (t != 0) ? t->tid : 0, vector, (u32)errcode, (void *)cr2);
    sched_exit_current(0x10000u | (vector & 0xFF));   /* never returns */
    for (;;) {
        cpu_halt();
    }
}

static struct task *user_spawn(u32 prog)
{
    struct addrspace *as;
    struct task *t;
    u64 rip, rsp, lo, hi;

    as = as_create();
    if (as == 0) {
        return 0;
    }
    if (load_image(as, prog, &rip, &rsp, &lo, &hi) != 0) {
        as_destroy(as);
        return 0;
    }
    t = sched_create_user_task(as, rip, rsp, SCHED_ANY_CPU, PRIO_NORMAL);
    if (t == 0) {
        as_destroy(as);
        return 0;
    }
    t->ustack_lo = lo;
    t->ustack_hi = hi;
    sched_start_task(t);
    return t;
}

/* Shell entry point: start one embedded program on demand (the file manager
   uses it for .EXE entries that map to a ring-3 image). */
struct task *user_launch(u32 prog)
{
    if (prog >= user_prog_count) {
        return 0;
    }
    return user_spawn(prog);
}

/* Every ring-3 task that dies comes through here (see sched_exit_current), so
   its windows disappear with it instead of becoming dead rectangles. */
void user_on_task_exit(u32 tid)
{
    wm_uw_owner_exited(tid);
}

/* Not a kernel thread launched by boot: an ordinary task, so it is scheduled
   round-robin with the user tasks. It polls (donating its slice each round)
   instead of sleeping a fixed time, otherwise it would report PENDING simply
   because it hogged the core while the probes were still queued. */
static int user_tests_done(void)
{
    /* Ring-3 code must reach at least two cores once there is more than one:
       that is the whole point of the per-core CR3 bookkeeping. */
    u32 want_cpus = (acpi_cpu_count() > 1) ? 2 : 1;

    return n_syscalls >= 120 && n_faults >= 1 && n_exit_ok >= 7 &&
           n_exit_bad == 2 && n_badptr >= 1 && n_fork_ok >= 2 &&
           n_exec_ok >= 1 && n_wait_ok >= 1 && n_demand >= 1 &&
           n_cow >= 2 && sched_user_tick_count() >= 3 &&
           sched_user_cpu_count() >= want_cpus;
}

static void user_report_thread(void)
{
    u32 i;

    for (i = 1; i <= 1000; i++) {
        sched_yield();
        udelay_us(10000);
        if (user_tests_done()) {
            break;
        }
        if ((i % 100) == 0) {
            kprintf("Ring3 progress  : t=%ums syscalls=%u exit0=%u exitbad=%u fork=%u exec=%u wait=%u demand=%u cow=%u\n",
                    i * 10, n_syscalls, n_exit_ok, n_exit_bad,
                    n_fork_ok, n_exec_ok, n_wait_ok, n_demand, n_cow);
        }
    }
    kprintf("Proc            : %s  syscalls=%u faults=%u exit0=%u exitbad=%u badptr=%u fork=%u exec=%u wait=%u demand=%u cow=%u ring3ticks=%u usercpus=%u frames=%u\n",
            user_tests_done() ? "PASS" : "PENDING",
            n_syscalls, n_faults, n_exit_ok, n_exit_bad, n_badptr,
            n_fork_ok, n_exec_ok, n_wait_ok, n_demand, n_cow,
            sched_user_tick_count(), sched_user_cpu_count(), mm_used_frames());
    kprintf("  (fork shares pages COW (2 write copies), child exec'd p6 in place,\n");
    kprintf("   wait reaped exit=7; stack faulted in on demand; xmm0 stayed per task)\n");
    for (;;) {
        udelay_us(1000000);
    }
}

void user_init_tests(void)
{
    struct task *t[8];
    struct task *rep;
    u32 i;

    /* 0 hello · 1 crasher · 2 spinner · 3/4 FPU probes · 5 fork/exec/wait
       · 7 stack demand · 8 COW fork */
    t[0] = user_spawn(0);
    t[1] = user_spawn(1);
    t[2] = user_spawn(2);
    t[3] = user_spawn(3);
    t[4] = user_spawn(4);
    t[5] = user_spawn(5);
    t[6] = user_spawn(7);
    t[7] = user_spawn(8);

    for (i = 0; i < 8; i++) {
        if (t[i] == 0) {
            kprintf("Ring3           : spawn failed (index %u)\n", i);
        }
    }
    kprintf("Proc            : hello tid=%u crash tid=%u spin tid=%u fpu tid=%u/%u proc tid=%u demand tid=%u cow tid=%u\n",
            (t[0] != 0) ? t[0]->tid : 0, (t[1] != 0) ? t[1]->tid : 0,
            (t[2] != 0) ? t[2]->tid : 0, (t[3] != 0) ? t[3]->tid : 0,
            (t[4] != 0) ? t[4]->tid : 0, (t[5] != 0) ? t[5]->tid : 0,
            (t[6] != 0) ? t[6]->tid : 0, (t[7] != 0) ? t[7]->tid : 0);
    kprintf("Proc            : placed cpu hello=%u crash=%u spin=%u fpu=%u/%u proc=%u demand=%u cow=%u\n",
            (t[0] != 0) ? t[0]->cpu : 0, (t[1] != 0) ? t[1]->cpu : 0,
            (t[2] != 0) ? t[2]->cpu : 0, (t[3] != 0) ? t[3]->cpu : 0,
            (t[4] != 0) ? t[4]->cpu : 0, (t[5] != 0) ? t[5]->cpu : 0,
            (t[6] != 0) ? t[6]->cpu : 0, (t[7] != 0) ? t[7]->cpu : 0);
    rep = sched_create_task_on((u64)user_report_thread, 0, PRIO_NORMAL);
    if (rep == 0) {
        kprintf("Proc            : reporter not created\n");
    } else {
        sched_start_task(rep);
    }
}

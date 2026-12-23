#ifndef MYOS_USER_H
#define MYOS_USER_H
#include "types.h"

/* Ring-3 support: user address spaces, the int 0x40 syscall gate, per-task
   fault kills and the process model (fork/exec/wait) added in Alpha 1.70. */

/* Syscall numbers: rax = nr, rdi = a1, rsi = a2, result in rax. */
#define SYS_WRITE   1
#define SYS_EXIT    2
#define SYS_YIELD   3
#define SYS_GETTID  4
#define SYS_FPU0    5   /* returns the caller's saved XMM0 (FPU context probe) */
#define SYS_FORK    6   /* clone caller; parent gets child tid, child gets 0 */
#define SYS_EXEC    7   /* a1 = program id: replace the image in place */
#define SYS_WAIT    8   /* a1 = child tid (0 = any): block, return exit code */

/* M4b: user-mode windows. A ring-3 app allocates its own pixel buffer with
   SYS_ALLOC and owns a window through the five calls below; see wm.h for the
   struct layouts (they are shared with user\p9_uwin.asm, so keep them in sync). */
#define SYS_WM_OPEN  9  /* a1 = uva of struct uwm_open -> window id, 0 = failed */
#define SYS_WM_BLIT  10 /* a1 = id, a2 = uva of w*h 32bpp pixels */
#define SYS_WM_POLL  11 /* a1 = id, a2 = uva of struct uwm_event[] -> count */
#define SYS_WM_CLOSE 12 /* a1 = id */
#define SYS_WM_INFO  13 /* a1 = id, a2 = uva of struct uwm_info */
#define SYS_ALLOC    14 /* a1 = bytes -> zeroed, writable user VA, 0 = failed */

/* First code executed by a freshly switched-in ring-3 task (the task's entry
   point); iretq's into CPL3 and never returns. */
void user_task_entry(void);

/* A #PF/#GP/... taken with CPL==3 lands here: the task is killed, the core
   survives. Never returns. */
void user_fault_exit(u32 vector, u64 errcode);

/* CPL3 #PF hook: 1 = the fault was a demand-paged stack page and has been
   serviced, 0 = not ours (the task gets killed). */
int user_demand_fault(u64 cr2, u64 err);

/* C side of the int 0x40 gate (asm64.asm: isr_syscall). */
u64 syscall_handler(u64 nr, u64 a1, u64 a2);

/* Boot-time probes: seven ring-3 programs plus a reporter thread that prints
   the verdict once they have had time to run. */
void user_init_tests(void);

/* Launch one embedded ring-3 program on demand (the shell uses it for the
   user-mode window demo; program ids come from the pN_ prefix in user\). */
struct task *user_launch(u32 prog);

/* Called from sched_exit_current() for every ring-3 task that dies, so a
   crashed app takes its windows with it instead of leaving them behind. */
void user_on_task_exit(u32 tid);

u32 user_syscall_count(void);
u32 user_fault_count(void);
u32 user_task_exits(void);      /* tasks that exited with code 0 */
u32 user_badptr_count(void);    /* user pointers rejected by the write gate */
u32 user_exit_bad_count(void);  /* tasks that exited with a nonzero code */
u32 user_fork_count(void);
u32 user_exec_count(void);
u32 user_wait_count(void);
u32 user_demand_count(void);    /* stack pages faulted in on demand */
u32 user_cow_count(void);       /* COW pages privatised by a write fault */

#endif

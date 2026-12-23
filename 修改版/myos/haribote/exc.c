/* exc.c : CPU exception unified dispatch and crash reclaim
 *
 * Stack layout (after PUSHAD + PUSH DS/ES, same as inthandler0c/0d):
 *   esp[0..7]  EAX ECX EDX EBX ESP EBP ESI EDI
 *   esp[8]     DS
 *   esp[9]     ES
 *   esp[10]    error code (only for vectors that push one)
 *   esp[11]    EIP
 *   esp[12]    CS
 *   esp[13]    EFLAGS
 *   esp[14]    ESP
 *   esp[15]    SS
 */
#include "bootpack.h"

static void exc_log(int no, int *esp, int errc, int ring0)
{
	dbg_str("EXC #");
	dbg_dec(no);
	dbg_str(" eip=");
	dbg_hex((unsigned) esp[11]);
	dbg_str(" cs=");
	dbg_hex((unsigned) esp[12]);
	dbg_str(" errc=");
	dbg_hex((unsigned) errc);
	dbg_str(" cpl=");
	dbg_dec(ring0 ? 0 : 3);
	dbg_str("\r\n");

	(void) log_put("EXC: CPU exception recorded (see serial)");
	return;
}

/* returns esp0 pointer to leave the crashed task; 0 would keep current context */
static int *exc_dispatch(int no, int *esp, int has_code)
{
	struct TASK *task = task_now();
	int errc = has_code ? esp[10] : 0;
	int ring0 = ((esp[12] & 3) == 0) ? 1 : 0;

	if (no == 7) {
		/* #NM: the hardware task switch set CR0.TS and this context used the
		 * fpu before anything cleared it.  Clear TS, load the current image
		 * and let the stub re-execute the faulting instruction.  This is not
		 * a crash, so never log or kill the task here. */
		asm_fpu_enable();
		if (task != 0 && task->fpu != 0) {
			asm_fxrstor((void *) task->fpu);
		}
		return 0;
	}

	if (no == 14) {
		unsigned int cr2 = (unsigned int) load_cr2();
		pg_fault(cr2, (unsigned int) errc);
		dbg_str("PF cr2=");
		dbg_hex(cr2);
		dbg_str((errc & 1) ? " prot" : " not-present");
		dbg_str((errc & 2) ? "/write" : "/read");
		dbg_str((errc & 4) ? "/user" : "/kernel");
		dbg_str("\r\n");
	}

	exc_log(no, esp, errc, ring0);

	if (ring0 != 0) {
		/* kernel state fault: dump and stop, do not keep running kernel code */
		log_dump(1024);
		for (;;) {
			io_hlt();
		}
	}

	/* ring3 fault: drop the faulty task out of the run queue so the
	 * scheduler never resumes its crashing code, then return esp0 so
	 * the existing end_app path unwinds this task back to a clean
	 * context. Window/timer/image reclaim is handled by the normal
	 * exit path; this path only prevents a whole-system hang. */
	if (task != 0) {
		task_remove(task);
		return &(task->tss.esp0);
	}
	return 0;
}

/* no error code pushed by the CPU */
int *exc_nocode00(int *esp) { return exc_dispatch(0, esp, 0); }
int *exc_nocode03(int *esp) { return exc_dispatch(3, esp, 0); }
int *exc_nocode06(int *esp) { return exc_dispatch(6, esp, 0); }
int *exc_nocode07(int *esp) { return exc_dispatch(7, esp, 0); }
int *exc_nocode09(int *esp) { return exc_dispatch(9, esp, 0); }

/* error code pushed by the CPU */
int *exc_code08(int *esp)  { return exc_dispatch(8, esp, 1); }
int *exc_code0a(int *esp)  { return exc_dispatch(10, esp, 1); }
int *exc_code0b(int *esp)  { return exc_dispatch(11, esp, 1); }
int *exc_code0e(int *esp)  { return exc_dispatch(14, esp, 1); }

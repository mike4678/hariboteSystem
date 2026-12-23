#include "types.h"
#include "console.h"
#include "vga.h"
#include "serial.h"
#include "idt.h"
#include "asm64.h"
#include "mm.h"
#include "acpi.h"
#include "smp.h"
#include "sched.h"
#include "fb.h"
#include "paging.h"
#include "kstring.h"
#include "user.h"
#include "gfx.h"
#include "ps2.h"
#include "irq.h"
#include "cursor.h"
#include "lineedit.h"
#include "wm.h"
#include "cdrom.h"
#include "blk.h"
#include "ahci.h"

/* M1 graphics base: the desktop preview is a boot-time self-check that the
   compositor path really reaches the screen. Set GFX_PREVIEW to 0 to boot
   straight to the text console (serial log stays identical either way). */
#define GFX_PREVIEW 1
#define GFX_ENABLE  1

#define OS_VERSION "Alpha 1.82"
#define WM_DUMP 0                 /* 1 = dump window geometry/z after the shell selftest */
#define MOUSE_TRACE 0

void cpu_cpuid(u32 leaf, u32 out[4]);

static void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
    u32 o[4];
    cpu_cpuid(leaf, o);
    *a = o[0];
    *b = o[1];
    *c = o[2];
    *d = o[3];
}

/* Kernel thread A: runs on the BSP run queue, proves a real round trip
   (switch away and back) instead of printing without yielding. */
static void worker_thread(void)
{
    static u32 wcount = 0;
    for (;;) {
        wcount++;
        if (wcount <= 5) {
            kprintf("worker tick %u cpu=%u\n", wcount, sched_cpu_of_self());
        }
        sched_yield();
    }
}

/* Kernel thread B: created on the BSP, then migrated to an AP while still
   queued; it reports the APIC id of the core it actually runs on. */
static void migrated_thread(void)
{
    static u32 mcount = 0;
    for (;;) {
        mcount++;
        if (mcount <= 5) {
            kprintf("xcore  tick %u cpu=%u\n", mcount, sched_cpu_of_self());
        }
        sched_yield();
    }
}

/* Kernel thread C: created straight onto a second AP. */
static void ap_thread(void)
{
    static u32 acount = 0;
    for (;;) {
        acount++;
        if (acount <= 5) {
            kprintf("apwork tick %u cpu=%u\n", acount, sched_cpu_of_self());
        }
        sched_yield();
    }
}

/* Kernel thread D: a hostile workload -- it never yields. Only the LAPIC
   timer can take the core away from it, so it is the proof that preemption
   is real and not just cooperative switching with extra steps. */
static volatile u64 spin_count;
static void spin_thread(void)
{
    for (;;) {
        spin_count++;
        cpu_pause();
    }
}

/* Kernel thread E: pinned to the same core as the spinner. It yields after
   every iteration, which under pure cooperative scheduling means it runs once
   and then starves forever behind the spinner. Every tick it gets past the
   first one was bought by the timer. */
static volatile u32 preempt_ticks;
static void preempt_thread(void)
{
    for (;;) {
        preempt_ticks++;
        if (preempt_ticks <= 5) {
            kprintf("preempt tick %u cpu=%u\n", preempt_ticks, sched_cpu_of_self());
        }
        sched_yield();
    }
}

/* Input pump (Alpha 1.76, extended in 1.77). Drains the PS/2 queue, hands keys
   to the line editor (arrows / history / delete all work in the console) and
   moves the pointer. Nothing heavy ever runs inside the IRQ itself. */
static volatile u32 input_keys;
static volatile u32 input_moves;
static volatile u32 input_wheel;
static volatile u32 input_clicks;

static void input_thread(void)
{
    struct input_event e;
    int dx, dy, dz, px, py;
    u32 btn, changed;
    u32 announced = 0;

    for (;;) {
        while (ps2_get_key(&e)) {
            /* Alt+Tab cycles and raises windows once the WM is up; everything
               else still goes to the console's line editor. */
            if (e.down && e.code == KEY_TAB && (e.mods & MOD_ALT) && wm_active()) {
                wm_focus_next();
                input_keys++;
                continue;
            }
            /* M4: the focused app gets first refusal on every key. When it
               declines (or the console owns the focus) the line editor takes
               it, so the terminal keeps its M2 behaviour. */
            if (wm_active() && wm_key(&e)) {
                input_keys++;
                continue;
            }
            le_feed(&e);
            if (e.down) {
                input_keys++;
            }
        }

        if (ps2_get_mouse(&dx, &dy, &dz, &btn, &changed)) {
            /* PS/2 reports Y positive = away from the user (up); the screen's
               Y grows downward, so the sign flips exactly once here. Getting
               this backwards made the pointer run the wrong way and turned
               every scripted drag into a corner slam. */
            cursor_move_by(dx, -dy);
            input_moves++;
#if MOUSE_TRACE
            if (dx > 200 || dx < -200 || dy > 200 || dy < -200) {
                cursor_pos(&px, &py);
                kprintf("\nMouse burst     : d=%d,%d -> %d,%d\n", dx, dy, px, py);
            }
#endif
            if (dz != 0) {
                input_wheel += (u32) (dz < 0 ? -dz : dz);
            }
            if (changed & 0x01) {
                cursor_pos(&px, &py);
                kprintf("\nClick           : left %s at %d,%d\n",
                        (btn & 1) ? "down" : "up", px, py);
            }
            if (changed) {
                input_clicks++;
            }
            if (!announced) {
                cursor_pos(&px, &py);
                kprintf("\nPointer         : live at %d,%d buttons=%u wheel=%u\n",
                        px, py, btn, ps2_mouse_wheel());
                announced = 1;
            }
            /* Hit testing, dragging and resizing all happen here, in task
               context: the IRQ handlers only ever decode bytes. */
            cursor_pos(&px, &py);
            wm_mouse(px, py, btn, changed);
        }

        wm_tick();
        sched_yield();
    }
}


/* Remap the 8259 PIC away from 0x08-0x0F (where CPU exceptions live),
   then mask everything until drivers start using IRQs. */
static void pic_init(void)
{
    io_outb(0x20, 0x11); io_wait();
    io_outb(0xA0, 0x11); io_wait();
    io_outb(0x21, 0x20); io_wait();
    io_outb(0xA1, 0x28); io_wait();
    io_outb(0x21, 0x04); io_wait();
    io_outb(0xA1, 0x02); io_wait();
    io_outb(0x21, 0x01); io_wait();
    io_outb(0xA1, 0x01); io_wait();
    io_outb(0x21, 0xFF);
    io_outb(0xA1, 0xFF);
}

static void topology_report(void)
{
    u32 i;

    kprintf("Topology        : %s\n", acpi_topo_source_name());
    kprintf("  shifts        : smt=%u core=%u pkg=%u  hybrid=%u\n",
            acpi_smt_shift(), acpi_core_shift(), acpi_pkg_shift(), acpi_hybrid());
    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 sib = acpi_smt_sibling(acpi_cpu_apic_id(i));
        kprintf("  cpu%u apic=%u acpi=%u pkg=%u core=%u smt=%u %s sibling=%u\n",
                i, acpi_cpu_apic_id(i), acpi_cpu_acpi_id(i),
                acpi_cpu_package(i), acpi_cpu_core(i), acpi_cpu_smt(i),
                acpi_cpu_is_ecore(i) ? "E-core" : "P-core",
                sib == 0xFF ? 0xFF : sib);
    }
}

static void cpu_stats_report(void)
{
    u32 i;
    for (i = 0; i < acpi_cpu_count(); i++) {
        u8 id = acpi_cpu_apic_id(i);
        struct task *cur = sched_current(id);
        kprintf("  cpu=%u online=%u cur=%u/%u runq=%u ipi=%u tlb=%u need=%u tick=%u\n",
                id, smp_cpu_online(id),
                cur ? cur->tid : 0, cur ? (u32)cur->state : 0,
                sched_runnable_count(id),
                smp_ipi_count(id), smp_tlb_batches(id), smp_need_resched(id),
                (u32)smp_ticks(id));
    }
    smp_dump_irq_frame();
}

void kmain(void)
{
    u32 a, b, c, d;
    u32 i;

    serial_init();
    vga_init();
    vga_clear();
    vga_setcolor(0x0F);

    kprintf("=============================================\n");
    kprintf("   MyOS 64   --   true x86-64 kernel   %s\n", OS_VERSION);
    kprintf("   long mode / 64-bit paging / 64-bit IDT\n");
    kprintf("=============================================\n\n");

    fb_init();
    kprintf("Framebuffer : %s  %dx%d bpp=%d pitch=%d lfb=%p\n",
            fb.ok ? "VBE" : "none (text mode)",
            fb.w, fb.h, fb.bpp, fb.pitch, (void *)fb.lfb);

    /* --- long mode proof --- */
    u64 efer = msr_read(0xC0000080);
    kprintf("EFER            : 0x%x   LMA=%u LME=%u NXE=%u\n",
            (u32)efer,
            (u32)((efer >> 10) & 1),
            (u32)((efer >> 8) & 1),
            (u32)((efer >> 11) & 1));
    kprintf("CS selector     : 0x%x\n", (u32)read_cs());
    kprintf("RFLAGS          : 0x%x\n", (u32)read_eflags());

    /* --- cpu identity --- */
    cpuid(0, &a, &b, &c, &d);
    char vendor[13];
    *(u32 *)&vendor[0] = b;
    *(u32 *)&vendor[4] = d;
    *(u32 *)&vendor[8] = c;
    vendor[12] = 0;
    kprintf("CPU vendor      : %s\n", vendor);
    kprintf("CPUID max leaf  : 0x%x\n", a);

    u32 maxext = 0;
    cpuid(0x80000000, &maxext, &b, &c, &d);
    if (maxext >= 0x80000004) {
        static char brand[49];
        u32 *bp = (u32 *)brand;
        for (i = 0; i < 3; i++) {
            cpuid(0x80000002 + i, &a, &b, &c, &d);
            bp[i * 4 + 0] = a;
            bp[i * 4 + 1] = b;
            bp[i * 4 + 2] = c;
            bp[i * 4 + 3] = d;
        }
        brand[48] = 0;
        char *p = brand;
        while (*p == ' ') { p++; }
        kprintf("CPU brand       : %s\n", p);
    }

    cpuid(0x80000001, &a, &b, &c, &d);
    kprintf("Long mode       : %u   NX bit=%u\n",
            (u32)((d >> 29) & 1), (u32)((d >> 20) & 1));

    /* --- subsystems --- */
    fpu_init();
    kprintf("FPU / SSE       : initialized (CR0.MP/NE, CR4.OSFXSR)\n");

    idt_init();
    kprintf("IDT             : 256 vectors, 64-bit interrupt gates\n");

    mm_init();
    kprintf("Memory          : total %u frames (%u MiB), used %u frames\n",
            (u32) mm_total_frames(),
            (u32) (mm_total_frames() * MM_PAGE_SIZE / (1024 * 1024)),
            (u32) mm_used_frames());
    {
        u64 hb; u32 hu, hf;
        mm_heap_stats(&hb, &hu, &hf);
        kprintf("Heap            : alloc %u bytes, used %u blocks, free %u blocks\n",
                 (u32) hb, hu, hf);
    }

    /* 4 KiB paging layer on top of the boot 1 GiB identity baseline. */
    pg_init();
    kprintf("Paging          : 4K tables + addrspace + #PF recovery online\n");

    acpi_init();
    kprintf("ACPI            : CPUs=%u  LAPIC=%p  IOAPIC=%u\n",
            (u32) acpi_cpu_count(),
            (void *) acpi_lapic_base(),
            (u32) acpi_ioapic_count());
    topology_report();

    pic_init();
    kprintf("PIC             : remapped to 0x20-0x2F, all IRQs masked\n");

    /* --- Alpha 1.76: input layer (PS/2 keyboard + mouse over IRQ1/IRQ12) ---
       The controller comes up first, then the IRQ router programs the pin (via
       IOAPIC when the platform has one, otherwise the 8259 stays the source).
       Both handlers only decode bytes into a queue; drawing happens in the
       input task below, never in interrupt context. */
    {
        int rc = ps2_init();
        kprintf("PS/2            : %s  keyboard=%u mouse=%u (8042 cfg bit0/bit1)\n",
                rc == 0 ? "controller ok" : "no controller",
                ps2_keyboard_ok(), ps2_mouse_ok());
        if (rc == 0) {
            irq_init();
            kprintf("IRQ             : %s, kbd=IRQ1 vec 0x21, mouse=IRQ12 vec 0x2C\n",
                    irq_source() == 1 ? "IOAPIC pins programmed, 8259 masked"
                                      : "8259 legacy mode");
            cursor_init();
            le_reset();
            kprintf("Line edit       : ready (arrows/Home/End/Del, up-down = history, wheel=%u)\n",
                    ps2_mouse_wheel());
        }
    }

    /* --- Alpha 1.82 / D2: block registry + IDE + AHCI --------------------
       Every storage transport registers a `struct blkdev` (blk.c) and nothing
       above it -- ISO9660, the file manager, the future drive letter table --
       asks which wire the bytes came over. The IDE PACKET driver runs first
       (it owns 0x1f0/0x170), then AHCI brings up its own ports over DMA.
       Everything stays polled: the IRQ router still only owns IRQ1/IRQ12. */
    {
        int ncd = 0;

        blk_init();
        if (cd_init() == 0 && cd_ready() != 0) {
            ncd++;
        }
        if (ahci_init() >= 0) {
            ncd++;                       /* controller answered; devices below */
        }
        blk_dump();
        if (iso_mount() == 0) {
            struct iso_ent e[16];
            int n;

            iso_boot_dump();
            n = iso_list("", e, 16);
            kprintf("CD              : PASS  dev=%s blocks=%u entries=%d joliet=%d\n",
                    iso_dev_name(), iso_dev_blocks(), n, iso_joliet());
        } else if (iso_have_drive() == 0) {
            kprintf("CD              : no optical drive on this machine\n");
        } else {
            kprintf("CD              : empty drive (insert a disc), asc=0x%x\n",
                    (u32) cd_sense_asc());
        }
    }

    /* Run queues must exist before the APs come online: each AP binds a
       bootstrap context and starts draining its own queue on wake. */
    sched_init();
    smp_init();

    /* Paging self-test runs on the BSP while the APs are already ticking, so
       the live 1 GiB split and the remote TLB shootdown path are both real. */
    pg_selftest();

    /* Every core now has its own periodic LAPIC timer; with interrupts on,
       the BSP stops being a polling loop and becomes a real idle core. */
    cpu_sti();
    {
        u64 hb; u32 hu, hf;
        mm_heap_stats(&hb, &hu, &hf);
        kprintf("Heap (post-SMP) : alloc %u bytes, used %u blocks, free %u blocks\n",
                 (u32) hb, hu, hf);
    }

    kprintf("Sched           : %u cpus, per-CPU run queues + idle tasks registered\n",
            acpi_cpu_count());
    kprintf("  placement     : high-prio core=%u  normal-prio core=%u\n",
            sched_pick_cpu_for(PRIO_HIGH), sched_pick_cpu_for(PRIO_NORMAL));

    kprintf("Kernel base     : 0x20000 (loaded by our own MBR)\n");
    kprintf("Stack           : 0x200000\n");
    {
        u32 t, m, s1, s2, mp, um, fl;
        pg_stats(&t, &m, &s1, &s2, &mp, &um, &fl);
        kprintf("Page tables     : PML4@0x1000, 0-4GB identity, 1G->2M->4K on demand\n");
        kprintf("  tables=%u maps4k=%u split1G=%u split2M=%u map=%u unmap=%u pf=%u\n\n",
                t, m, s1, s2, mp, um, fl);
    }

    vga_setcolor(0x0A);
    kprintf("kernel alive.\n");
    vga_setcolor(0x0F);

    /* --- Bind the BSP main task and spawn kernel threads --- */
    {
        struct task *main = kmalloc(sizeof(struct task));
        u8 ids[MAX_CPU];
        u32 nap = 0;
        u32 preempt_probe = 0;

        if (main != 0) {
            kmemset(main, 0, sizeof(struct task));
            main->tid      = 0;
            main->state    = TASK_RUNNING;
            main->cpu      = 0;
            main->priority = PRIO_NORMAL;
            main->last_cpu = 0;
            sched_bind_current(main, 0);
        }

        for (i = 0; i < acpi_cpu_count(); i++) {
            u8 id = acpi_cpu_apic_id(i);
            if (id != 0 && id != 0xFF && smp_cpu_online(id)) {
                ids[nap++] = id;
            }
        }

        sched_create_task(worker_thread, 0);

        if (nap >= 1) {
            struct task *mv = sched_create_task(migrated_thread, 0);
            if (mv != 0) {
                int rc = sched_migrate(mv, ids[0]);
                kprintf("Migrate         : tid=%u -> cpu=%u rc=%d (0 = dispatched)\n",
                        mv->tid, ids[0], rc);
            }
        }
        if (nap >= 2) {
            struct task *at = sched_create_task_on(ap_thread, ids[1], PRIO_NORMAL);
            sched_start_task(at);
            if (at != 0) {
                kprintf("AP task         : tid=%u pinned to cpu=%u\n", at->tid, ids[1]);
            }
        }
        /* Preemption probe: a never-yielding spinner and a cooperative ticker
           share one core. Created spinner-first so the ticker cannot win by
           just being at the head of the queue. */
        if (nap >= 3) {
            /* PRIO_NORMAL, not PRIO_LOW: a user task that never blocks now
               shares this core, and strict priority would starve a LOW kernel
               thread forever. Same priority = FIFO, so the ticker gets in as
               soon as the spinner loses its slice. */
            struct task *sp = sched_create_task_on(spin_thread, ids[2], PRIO_NORMAL);
            struct task *pt = sched_create_task_on(preempt_thread, ids[2], PRIO_NORMAL);
            sched_start_task(sp);
            sched_start_task(pt);
            if (sp != 0 && pt != 0) {
                preempt_probe = 1;
                kprintf("Preempt probe   : tid=%u(spin,never yields) + tid=%u(tick) on cpu=%u\n",
                        sp->tid, pt->tid, ids[2]);
            }
        }

        kprintf("Tasks           : worker(BSP) + migrated + apwork created\n\n");

        /* Input pump: the only place that turns decoded events into screen
           work, so no framebuffer call ever runs inside an interrupt. PRIO_NORMAL
           on purpose: it never blocks (the queue is polled), and a PRIO_HIGH
           busy-yield would starve every user task sharing its core -- that is
           exactly how the first version broke the Proc probe. */
        if (ps2_keyboard_ok()) {
            struct task *it = sched_create_task_on(input_thread, SCHED_ANY_CPU,
                                                  PRIO_NORMAL);
            if (it != 0) {
                sched_start_task(it);
                kprintf("Input task      : tid=%u (drains queue, paints pointer)\n",
                        it->tid);
            }
        }

        /* Ring-3 probes: one task that does the syscall round trip, one that
           faults on purpose. Both only run once the BSP main loop starts. */
        user_init_tests();

        udelay_us(400000);

        /* Timer self-test: every online core must have taken ticks from its own
           LAPIC timer while nobody was sending it IPIs. 400 ms at 100 Hz is
           ~40 ticks; 10 is the floor that still proves the path is live. */
        {
            u32 ok = 0, need = 0;
            kprintf("Timer ticks     : hz=%u\n", smp_timer_hz());
            for (i = 0; i < acpi_cpu_count(); i++) {
                u8 id = acpi_cpu_apic_id(i);
                if (id == 0xFF || !smp_cpu_online(id)) {
                    continue;
                }
                need++;
                if (smp_ticks(id) >= 10) {
                    ok++;
                }
                kprintf("  cpu=%u ticks=%u\n", id, (u32)smp_ticks(id));
            }
            kprintf("Timer           : %s (%u/%u cores ticked)\n",
                    (need != 0 && ok == need) ? "PASS" : "FAILED", ok, need);
        }

        /* Preemption result: the ticker's own counter can only pass 1 if the
           timer took the core away from a thread that never yields. */
        if (preempt_probe) {
            u32 pt = preempt_ticks;
            kprintf("Preempt         : %s  spin=%u ticker=%u\n",
                    (pt >= 3 && spin_count != 0) ? "PASS" : "FAILED",
                    (u32)spin_count, pt);
            kprintf("  (ticker yields every iteration; spin never does)\n");
        } else {
            kprintf("Preempt         : skipped (needs 3+ APs)\n");
        }

        kprintf("CPU stats       : (after 400 ms of cross-core scheduling)\n");
        cpu_stats_report();
        kprintf("\n");
    }

    kprintf("Sched guards    : double_queued=%u double_start=%u\n", sched_guard_dq, sched_guard_ds);

    /* --- M1 graphics base: 32bpp back buffer, alpha compositing --------- */
    if (GFX_ENABLE && fb.ok && fb.bpp == 32) {
        if (fb_bb_init() == 0) {
            int rc = gfx_selftest();
            kprintf("Gfx             : %s  %dx%dx32 pitch=%u backbuf=%u bytes rc=%d\n",
                    rc == 0 ? "PASS" : "FAILED", fb.w, fb.h, fb.pitch,
                    (u32) fb.pitch * fb.h, rc);
            if (GFX_PREVIEW) { gfx_desktop_preview(); fb_present(); }
            /* Keep drawing into the back buffer from here on: it is the image
               of record, so console output and the pointer only ever have to
               re-present the small rectangles they touched. */
            fb_bb_begin();
            cursor_redraw();

            /* --- M3: window manager ---
               From this point the terminal belongs to a window: kprintf, the
               line editor and every later message are rendered into the
               console window's text grid, and only damaged cells reach the
               screen. The two side windows are there so z order, focus, drag,
               resize and the caption buttons all have something to act on. */
            if (GFX_PREVIEW && wm_init(OS_VERSION)) {
                int wrc = wm_selftest();

                if (wrc == 0) {
                    wm_probe_line();
                } else {
                    kprintf("WM              : FAILED rc=%d (compositor still live)\n", wrc);
                }
                kprintf("Console window  : text grid + dirty-rect present, line editor attached\n");

                /* --- M4: desktop shell ---
                   Wallpaper icons, taskbar with a Start menu and an RTC clock,
                   and two apps that are ordinary windows: the shell selftest
                   drives all of it through the same entry points the pointer
                   and the keyboard use, then leaves a clean desktop behind. */
                {
                    int src = wm_shell_selftest();

                    if (src == 0) {
                        wm_shell_probe();
                    } else {
                        kprintf("Shell           : FAILED rc=%d\n", src);
                    }
                    if (WM_DUMP) {
                        wm_dump_windows();
                    }
                }

                /* --- M4b: user-mode windows ---
                   One ring-3 program is started from here. It opens its own
                   window (SYS_WM_OPEN), allocates a pixel buffer (SYS_ALLOC),
                   draws it (SYS_WM_BLIT) and then polls for input
                   (SYS_WM_POLL). The self-test pokes a click into the queue and
                   checks the pixels that come back, so the whole cross-ring loop
                   -- kernel queue -> ring 3 -> kernel buffer -> screen -- is
                   verified instead of just "a window appeared". */
                {
                    struct task *ut = user_launch(9);   /* user\p9_uwin.asm */
                    int urc;

                    if (ut == 0) {
                        kprintf("Uwm             : ring-3 app did not start\n");
                    } else {
                        kprintf("Uwm             : ring-3 app tid=%u (p9_uwin)\n", ut->tid);
                    }
                    urc = wm_uwm_selftest();
                    if (urc == 0) {
                        wm_uwm_probe();
                    } else {
                        kprintf("Uwm             : FAILED rc=%d\n", urc);
                    }
                }
                kprintf("Desktop         : cpu=%u  frames=%u  %ux%u\n",
                        (u32) acpi_cpu_count(), (u32) mm_total_frames(),
                        fb.w, fb.h);
                kprintf("\nMyOS 64-bit  %s   M4b windows + D2 block layer (IDE/AHCI)\n", OS_VERSION);
                kprintf("Start menu / icons / Notepad / Files (C: + CD:), plus a ring-3 window (PAINT.EXE)\n\n");
                kprintf("c:\\system> ");
            }
        } else {
            kprintf("Gfx             : FAILED (back buffer allocation)\n");
        }
    } else {
        kprintf("Gfx             : skipped (%d bpp LFB, needs a 32bpp mode)\n", fb.bpp);
    }

    /* BSP main loop: keep ourselves schedulable, hand the core to the best
       other task, and halt when nothing else is runnable. The LAPIC timer is
       running on this core, so hlt never parks the system: every tick either
       wakes us to re-check the run queue or services a reschedule IPI. */
    for (;;) {
        struct task *self = sched_current(0);
        struct task *next;

        if (self != 0) {
            sched_enqueue(self);
            next = sched_pick_next_except(0, self);
        } else {
            next = sched_pick_next(0);
        }
        if (next != 0) {
            sched_switch_to(next);
            continue;
        }
        if (self != 0) {
            sched_cancel(self);
            self->state = TASK_RUNNING;
        }
        cpu_idle();
    }
}

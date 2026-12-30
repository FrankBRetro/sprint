/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/*
 * main.c - boot.  The entry point is kmain(), not main(): on the a.out
 * MiNT toolchain gcc makes main() call libgcc's __main, which needs libc.
 *
 * SPRINT.PRG never returns to TOS.  The programs after it in the AUTO
 * folder are run as its first processes (run_auto).  Boot sequence:
 *   1. supervisor mode, shrink our TPA, take over free memory
 *   2. process 0, console, handle table, cookies, CPU/MMU detection
 *   3. hook trap #1/#13/#14, Timer C and the CPU exception vectors
 *   4. read MINT.CNF
 *   5. start INIT= or GEM= (XGEM) as process 1, or the ROM desktop
 *   6. process 0 sleeps; the scheduler idles with STOP when nothing runs
 */

#include "sprint.h"

extern void trap1_entry(void), trap13_entry(void), trap14_entry(void);
extern void timerc_entry(void);
extern void buserr_entry(void), addrerr_entry(void), illegal_entry(void);
extern void zerodiv_entry(void), chk_entry(void), trapv_entry(void);
extern void priv_entry(void), linef_entry(void), nmi_entry(void), other_entry(void), resched_entry(void);
extern struct proc *initproc;
extern char *init_args, *gem_args;
extern struct proc *spawn_file(const char *path, const char *args);
extern struct proc *spawn_rom_gem(void);
extern void run_auto(void);

struct basepage *kbase;
struct osheader *sysbase;
struct basepage **p_run;
short kernel_ready;
short cpu_level;
short fpu_present;
short boot_drive;
char own_root[OWN_MAX];                 /* D:\SPRINT ; empty: we are in the root of the boot drive */

#define VEC(n) (*(void **)(ulong)(n))

static long super_on(void)
{
    register long r __asm__("d0");
    __asm__ volatile (
        "clr.l -(%%sp)\n\t"
        "move.w #0x20,-(%%sp)\n\t"
        "trap #1\n\t"
        "addq.l #6,%%sp"
        : "=r"(r) : : "d1", "d2", "a0", "a1", "a2", "memory");
    return r;
}

static void detect_machine(void)
{
    ulong v;

    sysbase = (*(struct osheader **)0x4f2)->os_beg;
    if (sysbase->os_version >= 0x0102)
        p_run = sysbase->p_run;
    else
        p_run = (struct basepage **)((sysbase->os_conf >> 1) == 4 ? 0x873c : 0x602c);
    boot_drive = *(short *)0x446;

    cpu_level = 0;
    if (cookie_get(0x5F435055UL /* _CPU */, &v))
        cpu_level = (short)v;
    fpu_present = 0;
    if (cookie_get(0x5F465055UL /* _FPU */, &v) && (v >> 16) != 0)
        fpu_present = 1;
}

static void hook(void *addr, long (**save)(void), void (*fn)(void))
{
    *save = *(long (**)(void))addr;
    *(void (**)(void))addr = fn;
}

static void install_vectors(void)
{
    ushort sr = spl7();

    hook((void *)0x84, &old_trap1, trap1_entry);
    hook((void *)0xb4, &old_trap13, trap13_entry);
    hook((void *)0xb8, &old_trap14, trap14_entry);
    hook((void *)0x114, &old_timerc, timerc_entry);
    hook((void *)0x08, &old_exc[2], buserr_entry);
    hook((void *)0x0c, &old_exc[3], addrerr_entry);
    hook((void *)0x10, &old_exc[4], illegal_entry);
    hook((void *)0x14, &old_exc[5], zerodiv_entry);
    hook((void *)0x18, &old_exc[6], chk_entry);
    hook((void *)0x1c, &old_exc[7], trapv_entry);
    hook((void *)0x20, &old_exc[8], priv_entry);
    hook((void *)0x2c, &old_exc[11], linef_entry);
    {
        long (*was)(void);
        hook((void *)0x7c, &was, nmi_entry);    /* nobody else has a use for that */
    }
    {
        static const uchar others[] = {     /* traps, trace, 68882, MMU, those that do not exist */
            32, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 47,
            9, 12, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23,
            48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63
        };
        ulong rom = (ulong)sysbase->os_beg & 0xffffff;
        short i;

        old_exc[9] = *(long (**)(void))0x80;
        for (i = 0; i < (short)sizeof(others); i++) {
            volatile ulong *v = (volatile ulong *)((long)others[i] * 4);

            if ((*v & 0xffffff) - rom < 0x100000)       /* it is still the ROM's */
                *v = (ulong)(others[i] == 9 && !cpu_level ? resched_entry : other_entry);
        }
    }
    spl(sr);
}

static void banner(void)
{
    static const char *cpus[] = { "68000", "68010", "68020", "68030", "68040" };
    short c = cpu_level / 10;

    kprintf("\033v");               /* wrap long lines (40 column modes) */
    kprintf("\r\n\033p SpriNT %d.%d %s - Sprint is Not TOS \033q\r\n",
            SPRINT_MAJOR, SPRINT_MINOR, SPRINT_RELEASE);
    kprintf("Copyright (C) 2026 Francis C Bullen.  GNU GPL v2 or later;\r\n"
            "this program comes with ABSOLUTELY NO WARRANTY.\r\n");
    kprintf("TOS %x, %s%s, %ld KB free, MiNT %d.%02d compatible\r\n\r\n",
            sysbase->os_version, c >= 0 && c <= 4 ? cpus[c] : "680x0",
            fpu_present ? " + FPU" : "", (ulong)mem_total_free() / 1024,
            mint_version >> 8, mint_version & 0xff);
}

static char idle_chan;

void kmain(struct basepage *bp)
{
    long keep;

    super_on();
    kbase = bp;

    /* Before the first ROM call: rom_trapcall() builds the exception frame
     * from cpu_level.  With the 68000 frame a 68010+ ROM reads its arguments
     * one word too far on, and the Mshrink below became Pterm0. */
    detect_machine();

    /* give back the part of our TPA we don't use (the boot stack is BSS) */
    keep = 256 + bp->p_tlen + bp->p_dlen + bp->p_blen;
    old_trap1 = *(long (**)(void))0x84;
    old_trap13 = *(long (**)(void))0xb4;
    old_trap14 = *(long (**)(void))0xb8;
    rom_dos("wwll", 0x4a, 0, bp, keep);

    /* The drive we were started from: TOS runs \AUTO\*.PRG on the current
     * drive.  _bootdev ($446) can still say A: when that is C:, seen on an
     * ST with TOS 2.06 in Hatari. */
    {
        long d = rom_dos("w", 0x19);
        if (d >= 0 && d < 26)
            boot_drive = (short)d;
    }

    mem_init();
    kmalloc_init();
    proc_init();
    con_init();
    file_init(rootproc);
    cookie_init();
    mem_frb();
    *(volatile ulong *)0x4c2 |= 1UL << 20;  /* _drvbits: U: is a drive, as with MiNT; programs
                                               ask Drvmap() if there are /dev and /pipe */
    mmu_init();
    sched_init();

    install_vectors();
    kernel_ready = 1;
    banner();

    /* AUTO\SPRBOOT.PRG says where we are, if that is not the root of the boot drive */
    {
        char root[OWN_MAX];
        short l = (uchar)bp->p_cmdlin[0];

        if (l >= 2 && l < OWN_MAX) {
            kmemcpy(root, bp->p_cmdlin + 1, l);
            root[l] = 0;
            if (root[l - 1] == '\\')
                root[l - 1] = 0;
            if (root[1] == ':') {
                kstrcpy(own_root, root);
                env_set("SPRINTDIR", own_root);     /* our programs find their files with it */
            }
        }
    }
    read_config();              /* also loads .XDD/.XFS drivers */
    kdebug(1, "SpriNT %d.%d " SPRINT_RELEASE " built " __DATE__ " " __TIME__, SPRINT_MAJOR, SPRINT_MINOR);

    klock();
    clock_init();
    run_auto();
    if (init_prog) {
        initproc = spawn_file(init_prog, init_args);
        if (!initproc)
            kprintf("SpriNT: cannot start INIT=%s\r\n", init_prog);
    }
    if (!initproc && gem_prog) {
        initproc = spawn_file(gem_prog, gem_args);
        if (!initproc)
            kprintf("SpriNT: cannot start GEM=%s\r\n", gem_prog);
    }
    if (!initproc) {
        kprintf("SpriNT: starting the ROM desktop\r\n");
        initproc = spawn_rom_gem();
    }
    kunlock();
    if (!initproc)
        panic("nothing to run");
    make_ready(initproc);

    /* process 0 has nothing more to do except report trouble and keep
     * the u:\proc records current.  That is done here, at IPL 0, not
     * in the clock interrupt: time spent at IPL 6 delays the keyboard
     * ACIA, and a lost key-up byte leaves the ROM auto-repeating. */
    for (;;) {
        extern short vectors_lost;
        static short reported, fifths;
        ushort sr = spl7();
        sleep_timeout(&idle_chan, HZ / 5);
        spl(sr);
        klock();
        procfs_tick();
        if (++fifths >= 5) {            /* this comes round 5 times a second */
            fifths = 0;
            xfs_second();
            reap_orphans(curproc);
        }
        kunlock();
        if (vectors_lost & ~reported) {
            kdebug(1, "SpriNT: trap vector(s) replaced behind our back:%s%s%s (trap #1 now %lx)",
                    (vectors_lost & 1) ? " #1" : "", (vectors_lost & 2) ? " #13" : "",
                    (vectors_lost & 4) ? " #14" : "", *(ulong *)0x84);
            reported |= vectors_lost;
        }
    }
}

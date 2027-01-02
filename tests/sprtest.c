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
 * sprtest - kernel self test for SpriNT (also runs on MiNT/MultiTOS).
 *
 *   sprtest              run every automatic test
 *   sprtest name ...     run only the named tests (prefix match)
 *   sprtest -i           also run the interactive tests (^C)
 *   sprtest -l           list the tests
 *
 * Each test runs in its own child process (Pfork) with a 20 second
 * alarm, so a test that crashes or hangs is reported and the run goes
 * on.  The child sends a one-line detail back through a pipe.  Output
 * goes straight to handle 1, so "sprtest > c:\sprtest.log" works.
 * The exit code is the number of failures.
 *
 * Build: m68k-atari-mint-gcc -O2 -o sprtest.ttp sprtest.c
 */

#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PASS 0
#define FAIL 1
#define SKIP 2

/* MiNT signal numbers (the kernel's, not the host's) */
#define S_INT   2
#define S_KILL  9
#define S_PIPE 13
#define S_ALRM 14
#define S_TERM 15
#define S_CHLD 20
#define S_USR1 29
#define S_USR2 30
#define SIG_DFL_ 0L
#define SIG_IGN_ 1L

#define E_LOCKED (-58L)
#define E_ACCDN  (-36L)
#define E_NSMEM  (-39L)

#define WATCHDOG 20                 /* seconds per test */

/* MiNTLib's usual 64 KB would be too much: up to six of us run at once, and
 * Pfork copies the stack as well. */
long _stksize = 24L * 1024;

static char self[128];              /* our own file name, for Pexec */
static char detail[200];            /* what the child reports back */
static short detail_fd = -1;
static short interactive;

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

static void out(const char *fmt, ...)
{
    char buf[256];
    va_list ap;

    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    Fwrite(1, strlen(buf), buf);
}

/* add to the detail line sent back to the parent */
static void note(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    size_t l = strlen(detail);

    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    if (l && l < sizeof detail - 2)
        strcat(detail, "; "), l += 2;
    strncat(detail, buf, sizeof detail - 1 - l);
}

static long rd_hz200(void) { return *(volatile long *)0x4baL; }
static long ticks(void) { return Supexec(rd_hz200); }

/* sleep about ms milliseconds without signals */
static void nap(short ms)
{
    Fselect((unsigned short)ms, 0L, 0L, 0L);
}

/* wait for a particular child; returns its 16 bit status or -1 */
static long reap(long pid)
{
    long r;

    do                              /* a handled signal (SIGCHLD) may */
        r = Pwaitpid((short)pid, 0, 0L);    /* interrupt the wait */
    while (r == -128L);
    if (r < 0 || ((r >> 16) & 0xffff) != (pid & 0xffff))
        return -1;
    return r & 0xffff;
}

/* Start a copy of ourselves with Pexec 100 (its own memory, so timing
 * is not distorted by Pfork memory swapping).  Returns pid or error. */
static long spawn(const char *args)
{
    char cmd[128];
    size_t l = strlen(args);

    if (!self[0])
        return -33;
    cmd[0] = (char)l;
    strcpy(cmd + 1, args);
    return Pexec(100, self, cmd, 0L);
}

/* Total free memory: grab every block Malloc will give, then free them.
 * The largest block alone changes with fragmentation. */
static long free_total(void)
{
    void *b[64];
    long sum = 0, s;
    int n = 0;

    while (n < 64 && (s = (long)Malloc(-1L)) > 0) {
        b[n] = (void *)Malloc(s);
        if (!b[n])
            break;
        sum += s;
        n++;
    }
    while (n > 0)
        Mfree(b[--n]);
    return sum;
}

#define MEM_SLACK (256L * 1024)    /* kernel heap may keep this much */

static volatile long got_sig, got_sig2, got_chld, got_alrm, got_int;

static void __attribute__((used)) h_usr1(long sig) { got_sig = sig; }
static void __attribute__((used)) h_usr2(long sig) { got_sig2 = sig; }
static void __attribute__((used)) h_chld(long sig) { got_chld++; }
static void __attribute__((used)) h_alrm(long sig) { got_alrm++; }
static void __attribute__((used)) h_int(long sig)  { got_int++; }

/* ------------------------------------------------------------------ */
/* processes                                                           */
/* ------------------------------------------------------------------ */

static int t_fork(void)
{
    long pid = Pfork(), st;

    if (pid == 0)
        Pterm(42);
    if (pid < 0) { note("Pfork %ld", pid); return FAIL; }
    st = reap(pid);
    note("status %lx", st);
    return st == 42 ? PASS : FAIL;
}

static volatile short vshared;

static int t_vfork(void)
{
    long pid, st;

    vshared = 0;
    pid = Pvfork();
    if (pid == 0) {
        vshared = 1;                /* parent's memory: must be seen */
        Pterm(7);
    }
    if (pid < 0) { note("Pvfork %ld", pid); return FAIL; }
    st = reap(pid);
    note("status %lx, shared %d", st, vshared);
    return st == 7 && vshared == 1 ? PASS : FAIL;
}

static int t_fork_mem(void)
{
    /* the child's writes must not show in the parent after Pfork */
    static volatile long cell = 1234;
    long pid = Pfork(), st;

    if (pid == 0) {
        cell = 999;
        Pterm(cell == 999 ? 0 : 1);
    }
    st = reap(pid);
    note("child %lx, parent cell %ld", st, cell);
    return st == 0 && cell == 1234 ? PASS : FAIL;
}

static void make_cmd(char *cmd, const char *args)
{
    size_t l = strlen(args);
    cmd[0] = (char)l;
    strcpy(cmd + 1, args);
}

static int t_pexec(void)
{
    char cmd[128];
    long r;

    if (!self[0]) { note("own name unknown"); return SKIP; }
    make_cmd(cmd, "-c 5");
    r = Pexec(0, self, cmd, 0L);
    note("%s -c 5 -> %ld", self, r);
    if (r == -33 || r == -34)
        return SKIP;
    return r == 5 ? PASS : FAIL;
}

static int t_pexec_async(void)
{
    char cmd[128];
    long pid, st;

    if (!self[0]) { note("own name unknown"); return SKIP; }
    make_cmd(cmd, "-c 9");
    pid = Pexec(100, self, cmd, 0L);
    if (pid == -33 || pid == -34) { note("Pexec 100 %ld", pid); return SKIP; }
    if (pid <= 0) { note("Pexec 100 %ld", pid); return FAIL; }
    st = reap(pid);
    note("pid %ld status %lx", pid, st);
    return st == 9 ? PASS : FAIL;
}

/* Two programs one right after the other, within one clock tick if the
 * machine is fast enough: the second must wait until the first has given
 * back the memory it does not need, not fail with -39.  In supervisor
 * mode, like an AES: otherwise the first one gets the CPU at once. */
static int t_pexec_pair(void)
{
    long pid[2], err = 0, ssp;
    int i, k, bad = 0;

    if (!self[0]) { note("own name unknown"); return SKIP; }
    for (i = 0; i < 20; i++) {
        ssp = Super(0L);
        for (k = 0; k < 2; k++)
            pid[k] = spawn("-c 0");
        SuperToUser(ssp);
        for (k = 0; k < 2; k++) {
            if (pid[k] > 0)
                reap(pid[k]);
            else {
                bad++;
                err = pid[k];
            }
        }
    }
    if (bad)
        note("%d of 40 not started: %ld", bad, err);
    else
        note("20 pairs");
    return bad ? FAIL : PASS;
}

static int t_wait_nohang(void)
{
    long pid = Pfork(), r1, st, r2;

    if (pid == 0)
        for (;;) Pause();
    r1 = Pwaitpid((short)pid, 1, 0L);       /* still running: 0 */
    Pkill((short)pid, S_KILL);
    st = reap(pid);
    r2 = Pwaitpid(-1, 1, 0L);               /* no children left */
    note("nohang %ld, killed %lx, none left %ld", r1, st, r2);
    return r1 == 0 && st == (S_KILL << 8) && r2 < 0 ? PASS : FAIL;
}

static int t_many(void)
{
    enum { N = 16 };
    long pids[N], seen = 0, free0, free1, r;
    int i, bad = 0;

    free0 = free_total();
    for (i = 0; i < N; i++) {
        pids[i] = Pfork();
        if (pids[i] == 0)
            Pterm(i + 1);
        if (pids[i] < 0) { note("Pfork #%d %ld", i, pids[i]); bad = 1; break; }
    }
    while ((r = Pwaitpid(-1, 0, 0L)) > 0) {
        short code = (short)(r & 0xffff);
        if (code >= 1 && code <= N)
            seen |= 1L << code;
        else
            bad = 1;
    }
    free1 = free_total();
    note("exit codes %lx (want %lx), free %ld -> %ld", seen,
         ((1L << (N + 1)) - 2), free0, free1);
    return !bad && seen == ((1L << (N + 1)) - 2) &&
           free1 >= free0 - MEM_SLACK ? PASS : FAIL;
}

static int t_proc_limit(void)
{
    enum { MAXN = 24 };
    long pids[MAXN], free0, free1, left = 0, each = 0, err = 0;
    int n, i, reaped = 0, full = 0;

    free0 = free_total();
    for (n = 0; n < MAXN; n++) {
        pids[n] = Pfork();
        if (pids[n] == 0)
            for (;;) Pause();
        if (pids[n] < 0) { err = pids[n]; break; }
    }
    if (err == E_NSMEM && n > 0) {
        /* a small machine: fine, if the memory really is used up */
        left = free_total();
        each = (free0 - left) / n;
        full = left < 2 * each;
    }
    for (i = 0; i < n; i++)
        Pkill((short)pids[i], S_KILL);
    for (i = 0; i < n; i++)
        if (reap(pids[i]) == (S_KILL << 8))
            reaped++;
    free1 = free_total();
    note("%d started%s%ld, %d reaped, free %ld -> %ld", n,
         err ? " then error " : ", error ", err, reaped, free0, free1);
    if (err == E_NSMEM)
        note("%ld left, %ld a child", left, each);
    return (n >= 10 || full) && reaped == n && free1 >= free0 - MEM_SLACK ? PASS : FAIL;
}

/* the folder on U: goes through the drives there, as the shells do it: cd /c/x */
static int cwd_u(void)
{
    char was[128], here[128], c0[128], c1[128];
    long free0[4], free1[4];

    Dgetpath(was, 'U' - 'A' + 1);
    Dgetpath(c0, 'C' - 'A' + 1);
    if (!(Drvmap() & (1L << 20)))
        return note("U: is not in Drvmap()"), FAIL;
    Dsetdrv(20);
    Ddelete("C:\\CWDTEST.TMP");           /* of a run that was ended */
    if (Dcreate("U:\\C\\CWDTEST.TMP") != 0)
        return note("cannot make a folder"), FAIL;
    if (Dsetpath("\\c\\CWDTEST.TMP") != 0)
        return note("Dsetpath on U: failed"), FAIL;
    Dgetpath(here, 0);
    if (strcasecmp(here, "\\c\\CWDTEST.TMP"))
        return note("Dgetpath on U: says something else"), FAIL;
    if (Ddelete("C:\\CWDTEST.TMP") == 0)
        return note("the current folder was deleted"), FAIL;
    Dfree(free0, 0);
    Dfree(free1, 'C' - 'A' + 1);
    if (free0[1] != free1[1])
        return note("Dfree(0) is not that of C:"), FAIL;
    if (Dsetpath("..") != 0)
        return note("cannot go up"), FAIL;
    Dgetpath(here, 0);
    if (strcasecmp(here, "\\c"))
        return note(".. leads somewhere else"), FAIL;
    if (Dsetpath("CWDTEST.TMP") != 0)
        return note("cannot go down again"), FAIL;
    if (Dsetpath("\\") != 0)
        return note("cannot go to the top"), FAIL;
    Dgetpath(here, 0);
    Dgetpath(c1, 'C' - 'A' + 1);
    Ddelete("C:\\CWDTEST.TMP");
    Dsetpath(was[0] ? was : "\\");
    if (here[0])
        return note("the top has a name"), FAIL;
    if (strcmp(c0, c1))
        return note("the folder of C: has changed, too"), FAIL;
    return PASS;
}

static int t_cwd_u(void)
{
    short drv = Dgetdrv();
    int r = cwd_u();

    Dsetpath("\\");
    Dsetdrv(drv);
    Ddelete("C:\\CWDTEST.TMP");
    return r;
}

static int t_cwd(void)
{
    char before[128], after[128];
    long pid, st;

    Dgetpath(before, 0);
    pid = Pfork();
    if (pid == 0)
        Pterm(Dsetpath("\\") == 0 ? 0 : 1);
    st = reap(pid);
    Dgetpath(after, 0);
    note("'%s' -> '%s', child %lx", before, after, st);
    return st == 0 && strcmp(before, after) == 0 ? PASS : FAIL;
}

static int t_pgrp(void)
{
    /* done in a grandchild that prints nothing, so the shell's
     * terminal process group is not disturbed */
    long pid = Pfork(), st;

    if (pid == 0) {
        long me = Pgetpid();
        Psetpgrp(0, 0);
        Pterm(Pgetpgrp() == me && Pgetppid() > 0 ? 0 : 1);
    }
    st = reap(pid);
    note("status %lx", st);
    return st == 0 ? PASS : FAIL;
}

static int t_nice(void)
{
    long n0 = Pnice(0), n1, n2;

    n1 = Prenice((short)Pgetpid(), 5);
    n2 = Pnice(-5);
    note("nice %ld -> %ld -> %ld", n0, n1, n2);
    /* the priority comes back, a word: the higher the nice value the less it is */
    return (short)n1 == (short)n0 - 5 && (short)n2 == (short)n0 ? PASS : FAIL;
}

static int t_domain(void)
{
    long old = Pdomain(1), now = Pdomain(-1);
    Pdomain((short)old);
    note("old %ld now %ld", old, now);
    return now == 1 ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* signals                                                             */
/* ------------------------------------------------------------------ */

static int t_sig_term(void)
{
    long pid = Pfork(), st;

    if (pid == 0)
        for (;;) Pause();
    nap(50);
    Pkill((short)pid, S_TERM);
    st = reap(pid);
    note("status %lx (want %x)", st, S_TERM << 8);
    return st == (S_TERM << 8) ? PASS : FAIL;
}

static int t_sig_ignore(void)
{
    long pid = Pfork(), alive, st;

    if (pid == 0) {
        Psignal(S_TERM, SIG_IGN_);
        for (;;) Pause();
    }
    nap(50);
    Pkill((short)pid, S_TERM);
    nap(50);
    alive = Pwaitpid((short)pid, 1, 0L);
    Pkill((short)pid, S_KILL);
    st = reap(pid);
    note("after SIGTERM %ld, after SIGKILL %lx", alive, st);
    return alive == 0 && st == (S_KILL << 8) ? PASS : FAIL;
}

static int t_sig_handler(void)
{
    got_sig = 0;
    Psignal(S_USR1, (long)h_usr1);
    Pkill((short)Pgetpid(), S_USR1);
    note("handler got %ld", got_sig);
    Psignal(S_USR1, SIG_DFL_);
    return got_sig == S_USR1 ? PASS : FAIL;
}

/* a program started by Pexec must not have our handlers */
static int t_sig_exec(void)
{
    long pid, st;

    Psignal(S_USR1, (long)h_usr1);
    Psignal(S_USR2, SIG_IGN_);
    pid = spawn("-sigs");
    if (pid == -33 || pid == -34) { note("cannot start myself"); return SKIP; }
    if (pid < 0) { note("Pexec %ld", pid); return FAIL; }
    st = reap(pid);
    note("child %lx (1: has our handler, 2: does not ignore)", st);
    return st == 0 ? PASS : FAIL;
}

/* Supexec calls the function with our registers: d0 = 1 if so */
static long sup_regs(void)
{
    register long r __asm__("d0");

    __asm__ volatile (
        "movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
        "move.l #0x11223344,%%d3\n\t"
        "move.l #0x55667788,%%d7\n\t"
        "move.l #0x01020304,%%a2\n\t"
        "move.l #0x05060708,%%a4\n\t"
        "move.l #0x090a0b0c,%%a5\n\t"
        "pea 1f(%%pc)\n\t"
        "move.w #38,-(%%sp)\n\t"
        "trap #14\n\t"
        "addq.l #6,%%sp\n\t"
        "bra.s 3f\n"
        "1:\tmoveq #0,%%d0\n\t"
        "cmp.l #0x11223344,%%d3\n\t"
        "bne.s 2f\n\t"
        "cmp.l #0x55667788,%%d7\n\t"
        "bne.s 2f\n\t"
        "cmp.l #0x01020304,%%a2\n\t"
        "bne.s 2f\n\t"
        "cmp.l #0x05060708,%%a4\n\t"
        "bne.s 2f\n\t"
        "cmp.l #0x090a0b0c,%%a5\n\t"
        "bne.s 2f\n\t"
        "moveq #1,%%d0\n"
        "2:\trts\n"
        "3:\tmovem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
        : "=d"(r) : : "d1", "a0", "a1", "memory", "cc");
    return r;
}

static int t_supexec(void)
{
    long r = sup_regs();

    note("registers %s", r == 1 ? "ours" : "not ours");
    return r == 1 ? PASS : FAIL;
}

static int t_sig_block(void)
{
    long old, pend, before;

    got_sig2 = 0;
    Psignal(S_USR2, (long)h_usr2);
    old = Psigblock(1L << S_USR2);
    Pkill((short)Pgetpid(), S_USR2);
    before = got_sig2;
    pend = Psigpending();
    Psigsetmask(old);
    Syield();
    note("while blocked %ld pending %lx, after unblock %ld", before, pend, got_sig2);
    Psignal(S_USR2, SIG_DFL_);
    return before == 0 && (pend & (1L << S_USR2)) && got_sig2 == S_USR2 ? PASS : FAIL;
}

static int t_sig_chld(void)
{
    long pid, st;
    int i;

    got_chld = 0;
    Psignal(S_CHLD, (long)h_chld);
    pid = Pfork();
    if (pid == 0)
        Pterm(0);
    st = reap(pid);
    for (i = 0; i < 20 && !got_chld; i++)
        Syield();
    note("status %lx, SIGCHLD seen %ld", st, got_chld);
    Psignal(S_CHLD, SIG_DFL_);
    return st == 0 && got_chld ? PASS : FAIL;
}

static int t_alarm(void)
{
    long t0, dt;

    got_alrm = 0;
    Psignal(S_ALRM, (long)h_alrm);
    t0 = ticks();
    Talarm(1);
    while (!got_alrm && ticks() - t0 < 600)
        Pause();
    dt = ticks() - t0;
    Talarm(WATCHDOG);               /* re-arm the watchdog */
    Psignal(S_ALRM, SIG_DFL_);
    note("woke after %ld ms", dt * 5);
    return got_alrm && dt >= 150 && dt <= 300 ? PASS : FAIL;
}

static int t_sig_pipe(void)
{
    short fd[2];
    long r, w;

    r = Fpipe(fd);
    if (r < 0) { note("Fpipe %ld", r); return FAIL; }
    Fclose(fd[0]);
    got_sig = 0;
    Psignal(S_PIPE, SIG_IGN_);
    w = Fwrite(fd[1], 1, "x");
    Fclose(fd[1]);
    Psignal(S_PIPE, SIG_DFL_);
    note("write to pipe without reader -> %ld", w);
    return w < 0 ? PASS : FAIL;
}

static int t_ctrl_c(void)
{
    long t0;

    if (!interactive)
        return SKIP;
    got_int = 0;
    Psignal(S_INT, (long)h_int);
    out("\r\n      press Control-C within 10 seconds ... ");
    t0 = ticks();
    while (!got_int && ticks() - t0 < 2000)
        nap(100);
    Psignal(S_INT, SIG_DFL_);
    note("SIGINT %s", got_int ? "received" : "not received");
    return got_int ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* pipes and select                                                    */
/* ------------------------------------------------------------------ */

static int t_pipe(void)
{
    short fd[2];
    char buf[32];
    long pid, n, got = 0, st, eof;

    if (Fpipe(fd) < 0) return FAIL;
    pid = Pfork();
    if (pid == 0) {
        Fclose(fd[0]);
        Fwrite(fd[1], 5, "hello");
        Pterm(0);
    }
    Fclose(fd[1]);
    while (got < 5 && (n = Fread(fd[0], 5 - got, buf + got)) > 0)
        got += n;
    buf[got] = 0;
    eof = Fread(fd[0], 1, buf + 10);
    Fclose(fd[0]);
    st = reap(pid);
    note("read '%s', then %ld, child %lx", buf, eof, st);
    return got == 5 && !memcmp(buf, "hello", 5) && eof == 0 && st == 0 ? PASS : FAIL;
}

static int t_pipe_pingpong(void)
{
    enum { ROUNDS = 200 };
    short a[2], b[2];
    long pid, t0, dt, st;
    unsigned char c;
    char args[32];
    int i, bad = 0;

    if (Fpipe(a) < 0 || Fpipe(b) < 0) return FAIL;
    sprintf(args, "-echo %d %d", a[0], b[1]);
    pid = spawn(args);
    if (pid == -33 || pid == -34) { note("cannot start myself"); return SKIP; }
    if (pid < 0) { note("Pexec %ld", pid); return FAIL; }
    t0 = ticks();
    for (i = 0; i < ROUNDS; i++) {
        c = (unsigned char)i;
        if (Fwrite(a[1], 1, &c) != 1 || Fread(b[0], 1, &c) != 1 ||
            c != (unsigned char)(i + 1)) {
            bad = 1;
            break;
        }
    }
    dt = ticks() - t0;
    c = 0xff;                               /* tell the echo child to stop */
    Fwrite(a[1], 1, &c);
    st = reap(pid);
    Fclose(a[0]); Fclose(a[1]); Fclose(b[0]); Fclose(b[1]);
    note("%d round trips in %ld ms, child %lx", i, dt * 5, st);
    return !bad && st == 0 ? PASS : FAIL;
}

static int t_select_timeout(void)
{
    short fd[2];
    long rf, t0, dt, r;

    if (Fpipe(fd) < 0) return FAIL;
    rf = 1L << fd[0];
    t0 = ticks();
    r = Fselect(500, &rf, 0L, 0L);
    dt = ticks() - t0;
    Fclose(fd[0]); Fclose(fd[1]);
    note("returned %ld mask %lx after %ld ms", r, rf, dt * 5);
    return r == 0 && rf == 0 && dt >= 90 && dt <= 160 ? PASS : FAIL;
}

static int t_select_ready(void)
{
    short fd[2];
    long rf, wf, r;

    if (Fpipe(fd) < 0) return FAIL;
    Fwrite(fd[1], 1, "x");
    rf = 1L << fd[0];
    wf = 1L << fd[1];
    r = Fselect(1000, &rf, &wf, 0L);
    Fclose(fd[0]); Fclose(fd[1]);
    note("returned %ld read %lx write %lx", r, rf, wf);
    return r == 2 && rf == (1L << fd[0]) && wf == (1L << fd[1]) ? PASS : FAIL;
}

static int t_select_wakeup(void)
{
    short fd[2];
    long pid, rf, t0, dt, r, st;
    char args[32];

    if (Fpipe(fd) < 0) return FAIL;
    sprintf(args, "-late %d 500", fd[1]);
    t0 = ticks();
    pid = spawn(args);
    if (pid == -33 || pid == -34) { note("cannot start myself"); return SKIP; }
    if (pid < 0) { note("Pexec %ld", pid); return FAIL; }
    rf = 1L << fd[0];
    r = Fselect(5000, &rf, 0L, 0L);
    dt = ticks() - t0;
    st = reap(pid);
    Fclose(fd[0]); Fclose(fd[1]);
    note("returned %ld after %ld ms (writer waits 500), child %lx", r, dt * 5, st);
    return r == 1 && dt >= 90 && dt < 600 ? PASS : FAIL;
}

static int t_named_pipe(void)
{
    char buf[8];
    long h, pid, n, st;

    h = Fcreate("U:\\PIPE\\SPRTEST", 0);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    pid = Pfork();
    if (pid == 0) {
        long c = Fopen("U:\\PIPE\\SPRTEST", 2);
        if (c < 0) Pterm(1);
        Fwrite((short)c, 2, "ok");
        Fclose((short)c);
        Pterm(0);
    }
    n = Fread((short)h, 2, buf);
    st = reap(pid);
    Fclose((short)h);
    note("read %ld bytes, child %lx", n, st);
    return n == 2 && buf[0] == 'o' && buf[1] == 'k' && st == 0 ? PASS : FAIL;
}

/* Attribute 4 (system) makes a pipe a terminal: seeking gives 0, by which
 * libcmini's isatty() goes, and the terminal calls work.  Others do not. */
static int t_tty_pipe(void)
{
    char sg[6];
    long h, t, g, s0, s1;

    h = Fcreate("U:\\PIPE\\SPRTEST1", 0x04);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    t = Fseek(1L, (short)h, 0);
    g = Fcntl((short)h, (long)sg, ('T' << 8) | 0);      /* TIOCGETP */
    Fclose((short)h);
    h = Fcreate("U:\\PIPE\\SPRTEST2", 0);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    s0 = Fseek(1L, (short)h, 0);
    Fclose((short)h);
    h = Fcreate("U:\\PIPE\\SPRTEST3", 0x02);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    s1 = Fseek(1L, (short)h, 0);
    Fclose((short)h);
    note("terminal: Fseek %ld, TIOCGETP %ld; others: %ld %ld", t, g, s0, s1);
    return t == 0 && g == 0 && s0 < 0 && s1 < 0 ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* locks, semaphores, messages                                         */
/* ------------------------------------------------------------------ */

#define TMPFILE "SPRTEST.TMP"

static int t_flock(void)
{
    long fh, pid, st1, st2, r;

    fh = Fcreate(TMPFILE, 0);
    if (fh < 0) { note("Fcreate %ld", fh); return SKIP; }
    Fwrite((short)fh, 4, "lock");
    r = Flock((short)fh, 1, 0L, 100L);
    if (r != 0) { note("lock %ld", r); Fclose((short)fh); Fdelete(TMPFILE); return FAIL; }

    pid = Pfork();
    if (pid == 0) {                         /* locked: must be refused */
        long h = Fopen(TMPFILE, 2);
        if (h < 0) Pterm(99);
        Pterm((short)-Flock((short)h, 1, 0L, 100L));
    }
    st1 = reap(pid);
    Flock((short)fh, 0, 0L, 100L);
    pid = Pfork();
    if (pid == 0) {                         /* unlocked: must succeed */
        long h = Fopen(TMPFILE, 2);
        if (h < 0) Pterm(99);
        Pterm((short)-Flock((short)h, 1, 0L, 100L));
    }
    st2 = reap(pid);
    Fclose((short)fh);
    Fdelete(TMPFILE);
    note("while locked child got -%ld, after unlock -%ld", st1, st2);
    return st1 == -E_LOCKED && st2 == 0 ? PASS : FAIL;
}

#define SEMID 0x53505431L                   /* 'SPT1' */

static int t_semaphore(void)
{
    long r, pid, st1, st2, mine, again, gone;

    Psemaphore(1, SEMID, 0);                /* left over from a crash */
    r = Psemaphore(0, SEMID, 0);
    if (r != 0) { note("create %ld", r); return FAIL; }

    pid = Pfork();
    if (pid == 0)                           /* owned by parent: refused */
        Pterm((short)-Psemaphore(2, SEMID, 0));
    st1 = reap(pid);

    pid = Pfork();
    if (pid == 0) {                         /* waits until released */
        long g = Psemaphore(2, SEMID, -1L);
        if (g == 0)
            Psemaphore(3, SEMID, 0);
        Pterm((short)-g);
    }
    nap(200);
    Psemaphore(3, SEMID, 0);
    st2 = reap(pid);
    mine = Psemaphore(2, SEMID, 0);
    again = Psemaphore(2, SEMID, -1L);      /* already ours: -1, no wait */
    gone = Psemaphore(1, SEMID, 0);
    note("busy -%ld, waiter -%ld, get %ld, again %ld, destroy %ld", st1, st2, mine, again, gone);
    return st1 == -E_ACCDN && st2 == 0 && mine == 0 && again == -1 && gone == 0 ? PASS : FAIL;
}

/* Three processes that each take the semaphore, keep it for a moment, give
 * it back and want it again at once: they must get it equally often.  The
 * EmuTOS AES has all its programs waiting for one semaphore like this. */
static int t_sem_fair(void)
{
    long pid[3] = { -1, -1, -1 }, n[3];
    int i, bad = 0;

    Psemaphore(1, SEMID, 0);
    if (Psemaphore(0, SEMID, 0) != 0) { note("cannot create it"); return FAIL; }
    for (i = 0; i < 3; i++) {               /* they wait: it is ours */
        pid[i] = spawn("-sem");
        if (i == 0 && (pid[i] == -33 || pid[i] == -34)) {
            Psemaphore(1, SEMID, 0);
            note("cannot start myself");
            return SKIP;
        }
        if (pid[i] < 0) { note("Pexec %ld", pid[i]); bad = 1; break; }
        nap(1500);                          /* see t_cpu_share */
    }
    Psemaphore(3, SEMID, 0);
    for (i = 0; i < 3; i++)
        n[i] = pid[i] > 0 ? reap(pid[i]) : 0;
    Psemaphore(2, SEMID, 0);
    Psemaphore(1, SEMID, 0);
    if (bad)
        return FAIL;
    note("got it %ld, %ld and %ld times", n[0], n[1], n[2]);
    for (i = 0; i < 3; i++)
        if (n[i] < 5 || n[i] * 2 < n[(i + 1) % 3] || n[i] * 2 < n[(i + 2) % 3])
            return FAIL;
    return PASS;
}

#define MBOX 0x5350544dL                    /* 'SPTM' */

static int t_pmsg(void)
{
    long m[3], pid, r, st, none;

    pid = Pfork();
    if (pid == 0) {
        long cm[3];
        if (Pmsg(0, MBOX, cm) != 0) Pterm(99);
        Pterm((short)cm[0]);
    }
    nap(100);
    m[0] = 33; m[1] = 0; m[2] = 0;
    r = Pmsg(1, MBOX, m);
    st = reap(pid);
    none = Pmsg(0x8000, 0x53505458L, m);    /* nobody writing: no wait */
    note("write %ld, child got %ld, empty non-blocking read %ld", r, st, none);
    return r == 0 && st == 33 && none < 0 ? PASS : FAIL;
}

static int t_pmsg_reply(void)
{
    long m[3], pid, r, st;

    pid = Pfork();
    if (pid == 0) {
        long cm[3];
        short from;
        if (Pmsg(0, MBOX, cm) != 0) Pterm(99);
        from = ((short *)cm)[4];
        cm[0]++;
        Pmsg(1, 0xffff0000L | (unsigned short)from, cm);
        Pterm(0);
    }
    m[0] = 10; m[1] = 0; m[2] = 0;
    r = Pmsg(2, MBOX, m);
    st = reap(pid);
    note("returned %ld, reply %ld, child %lx", r, m[0], st);
    return r == 0 && m[0] == 11 && st == 0 ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* memory                                                              */
/* ------------------------------------------------------------------ */

static int t_malloc(void)
{
    enum { N = 100 };
    void *b[N];
    long free0, free1, all;
    int i, n = 0;

    free0 = free_total();
    for (i = 0; i < N; i++) {
        b[i] = (void *)Malloc(4096L);
        if (!b[i]) break;
        memset(b[i], i, 4096);
        n++;
    }
    for (i = n - 1; i >= 0; i -= 2)         /* free in a mixed order */
        Mfree(b[i]);
    for (i = n - 2; i >= 0; i -= 2)
        Mfree(b[i]);
    /* the sum again, not the largest piece: a block that the kernel took for its
     * records meanwhile may lie between two */
    free1 = free_total();
    all = (long)Malloc(Malloc(-1L));
    if (all) Mfree((void *)all);
    note("%d blocks, free %ld -> %ld, Malloc(largest) %s", n, free0, free1,
         all ? "ok" : "failed");
    /* the kernel heap may grow a little (and never shrinks) */
    return n == N && free1 >= free0 - MEM_SLACK && all ? PASS : FAIL;
}

static int t_malloc_fail(void)
{
    long r = (long)Malloc(0x7ffffff0L);
    if (r) Mfree((void *)r);
    note("Malloc(2GB) -> %lx", r);
    return r == 0 ? PASS : FAIL;
}

static int t_mshrink(void)
{
    void *m = (void *)Malloc(10000L);
    long r, free0;

    if (!m) return FAIL;
    free0 = (long)Malloc(-1L);
    r = Mshrink(m, 100L);
    Mfree(m);
    note("Mshrink %ld, largest before %ld", r, free0);
    return r == 0 ? PASS : FAIL;
}

static int t_mxalloc(void)
{
    long st = (long)Mxalloc(-1L, 0), any = (long)Mxalloc(-1L, 3), p;

    p = (long)Mxalloc(1000L, 0);
    if (p) Mfree((void *)p);
    note("ST %ld, any %ld, ST block %lx", st, any, p);
    return st > 0 && any >= st && p > 0 && p < 0x01000000L ? PASS : FAIL;
}

/* a block that is to stay when its program ends (0x4000) goes back as any other if the program itself gives it back */
static int t_mfree_keep(void)
{
    long before, after, p;
    int i;

    p = (long)Mxalloc(100000L, 0x4003);     /* the kernel's own lists grow before we look */
    if (p <= 0) return SKIP;
    if (Mfree((void *)p) != 0) return FAIL;
    before = (long)Mxalloc(-1L, 3);
    for (i = 0; i < 8; i++) {
        p = (long)Mxalloc(100000L, 0x4003);
        if (p <= 0 || Mfree((void *)p) != 0) return FAIL;
    }
    after = (long)Mxalloc(-1L, 3);
    note("free before %ld, after %ld", before, after);
    return before - after < 50000L ? PASS : FAIL;
}

#define BLAST 32768L

static unsigned char pat(long i) { return (unsigned char)(i * 31 + 7); }

/* Several programs in the kernel at once: one generates data into a
 * pipe, one copies it to a second pipe in odd sized pieces, one keeps
 * starting programs (Pexec), one spins; the parent checks every byte. */
static int t_parallel(void)
{
    short p1[2], p2[2];
    long gen, cp, ex, spin, st[4], got = 0, bad = -1, t0, dt;
    char args[48];
    static unsigned char buf[700];
    int ok;

    if (Fpipe(p1) < 0 || Fpipe(p2) < 0) return FAIL;
    sprintf(args, "-gen %d %ld %d %d %d", p1[1], BLAST, p1[0], p2[0], p2[1]);
    /* each new program holds the largest free block until its startup
     * code gives the rest back, so leave a moment between them */
    gen = spawn(args);
    if (gen == -33 || gen == -34) { note("cannot start myself"); return SKIP; }
    nap(1500);
    sprintf(args, "-copy %d %d %ld %d %d", p1[0], p2[1], BLAST, p1[1], p2[0]);
    cp = spawn(args);
    nap(1500);
    spin = spawn("-spin 6");
    nap(1500);
    ex = spawn("-execloop 4");          /* last: nothing else is loading */
    if (gen < 0 || cp < 0 || ex < 0 || spin < 0) {
        note("Pexec %ld %ld %ld %ld", gen, cp, ex, spin);
        return FAIL;
    }
    Fclose(p1[0]); Fclose(p1[1]); Fclose(p2[1]);
    t0 = ticks();
    while (got < BLAST) {
        long n = Fread(p2[0], sizeof buf, buf), i;
        if (n <= 0)
            break;
        for (i = 0; i < n; i++)
            if (buf[i] != pat(got + i) && bad < 0)
                bad = got + i;
        got += n;
    }
    dt = ticks() - t0;
    Fclose(p2[0]);
    st[0] = reap(gen); st[1] = reap(cp); st[2] = reap(ex); st[3] = reap(spin);
    ok = got == BLAST && bad < 0 && !st[0] && !st[1] && !st[2] && !st[3];
    note("%ld bytes in %ld ms%s, first bad %ld, helpers %lx %lx %lx %lx",
         got, dt * 5, got == BLAST ? "" : " (short)", bad, st[0], st[1], st[2], st[3]);
    return ok ? PASS : FAIL;
}

static int t_preempt(void)
{
    /* a child that never makes a system call must still be preempted */
    long pid = Pfork(), st, t0, dt;

    if (pid == 0) {
        volatile long x = 0;
        for (;;)
            x++;
    }
    t0 = ticks();
    nap(500);                       /* only returns if the child is preempted */
    dt = ticks() - t0;
    Pkill((short)pid, S_KILL);
    st = reap(pid);
    note("parent woke after %ld ms, child %lx", dt * 5, st);
    /* Waking at all is the test (without preemption it never would);
     * the time is long because parent and child share forked memory,
     * which is copied out and in at every switch between them. */
    return st == (S_KILL << 8) && dt < 1000 ? PASS : FAIL;
}

static int t_cpu_share(void)
{
    /* two busy children for one second: both must get CPU time.  They
     * wait for a "go" byte, so loading the second one (in the ROM, which
     * cannot be preempted) does not eat into the first one's second. */
    short fd[2], go[2];
    long pid[2], cnt[2] = { 0, 0 }, st[2];
    char args[32];
    int i;

    if (Fpipe(fd) < 0 || Fpipe(go) < 0) return FAIL;
    sprintf(args, "-busy %d %d", fd[1], go[0]);
    for (i = 0; i < 2; i++) {
        pid[i] = spawn(args);
        if (pid[i] == -33 || pid[i] == -34) { note("cannot start myself"); return SKIP; }
        if (pid[i] < 0) { note("Pexec %ld", pid[i]); return FAIL; }
        /* A new program owns the largest free block until its startup
         * code gives back what it does not need (as on TOS and MiNT),
         * so wait before starting the next one. */
        nap(1500);
    }
    Fwrite(go[1], 2, "gg");
    for (i = 0; i < 2; i++)
        st[i] = reap(pid[i]);
    Fread(fd[0], 4, &cnt[0]);
    Fread(fd[0], 4, &cnt[1]);
    Fclose(fd[0]); Fclose(fd[1]); Fclose(go[0]); Fclose(go[1]);
    note("loops %ld and %ld", cnt[0], cnt[1]);
    if (st[0] || st[1] || !cnt[0] || !cnt[1])
        return FAIL;
    return (cnt[0] < cnt[1] * 2 && cnt[1] < cnt[0] * 2) ? PASS : FAIL;
}

static int t_no_starve(void)
{
    /* We and a child wake each other all the time, by handing a byte to
     * and fro.  Whoever is woken goes to the front of the queue, so a busy
     * third one must be seen to by the kernel.  (Two of them were no trouble
     * before rq_longest() either: that is for more, as in the AES's
     * tests/stress.) */
    short fd[2], go[2], a[2], b[2];
    long pid, echo, alone = 0, with = 0, end, n = 0;
    char args[32], c = 'x';

    if (Fpipe(fd) < 0 || Fpipe(go) < 0 || Fpipe(a) < 0 || Fpipe(b) < 0) return FAIL;
    sprintf(args, "-busy %d %d", fd[1], go[0]);
    pid = spawn(args);
    if (pid == -33 || pid == -34) { note("cannot start myself"); return SKIP; }
    if (pid < 0) { note("Pexec %ld", pid); return FAIL; }
    nap(1500);
    Fwrite(go[1], 1, "g");
    reap(pid);
    Fread(fd[0], 4, &alone);

    pid = spawn(args);
    nap(1500);
    sprintf(args, "-echo %d %d", a[0], b[1]);
    echo = spawn(args);
    nap(1500);
    Fwrite(go[1], 1, "g");
    end = ticks() + 6000;               /* until it has reported */
    while (ticks() < end && Finstat(fd[0]) < 4) {
        c = 'x';
        Fwrite(a[1], 1, &c);
        Fread(b[0], 1, &c);
        n++;
    }
    c = (char)0xff;                     /* it ends */
    Fwrite(a[1], 1, &c);
    reap(echo);
    reap(pid);
    Fread(fd[0], 4, &with);
    Fclose(fd[0]); Fclose(fd[1]); Fclose(go[0]); Fclose(go[1]);
    Fclose(a[0]); Fclose(a[1]); Fclose(b[0]); Fclose(b[1]);
    note("%ld loops alone, %ld beside %ld exchanges", alone, with, n);
    return with >= alone / 10 ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* files and U:                                                        */
/* ------------------------------------------------------------------ */

static int t_fdup(void)
{
    long h = Fdup(1), c = -1;
    if (h >= 0) c = Fclose((short)h);
    note("Fdup(1) %ld, close %ld", h, c);
    return h >= 6 && c == 0 ? PASS : FAIL;
}

static int t_cloexec(void)
{
    /* a handle opened in the parent is inherited by a forked child */
    long h = Fcreate(TMPFILE, 0), pid, st;

    if (h < 0) { note("Fcreate %ld", h); return SKIP; }
    pid = Pfork();
    if (pid == 0)
        Pterm(Fwrite((short)h, 3, "abc") == 3 ? 0 : 1);
    st = reap(pid);
    Fclose((short)h);
    Fdelete(TMPFILE);
    note("child write through inherited handle %lx", st);
    return st == 0 ? PASS : FAIL;
}

/* A file that another program has open is not deleted, renamed or created anew;
 * two that write it do not get in each other's way */
static int file_guard(const char *a, const char *b)
{
    char buf[20];
    long h, pid, st, n, r[5];
    int i, bad = 0;
    static const char *what[5] = {
        "Fdelete", "Frename", "Fcreate", "Fopen to write", "Fopen to read" };

    Fdelete(a); Fdelete(b);
    h = Fcreate(a, 0);
    if (h < 0) { note("Fcreate %ld", h); return SKIP; }
    Fwrite((short)h, 10, "0123456789");
    pid = Pfork();
    if (pid == 0) {
        Fclose((short)h);                   /* the parent has it, we do not */
        r[0] = Fdelete(a);
        r[1] = Frename(0, a, b);
        r[2] = Fcreate(a, 0);
        r[3] = Fopen(a, 2);
        r[4] = Fopen(a, 0);
        Fseek(8L, (short)r[3], 0);
        Fwrite((short)r[3], 3, "XYZ");      /* the parent is at 10 */
        n = Fread((short)r[4], 9, buf);
        if (n != 9 || memcmp(buf, "01234567X", 9)) r[4] = -1;
        Fclose((short)r[4]);
        Fclose((short)r[3]);
        Pterm((r[0] == -36 ? 0 : 1) | (r[1] == -36 ? 0 : 2) | (r[2] == -36 ? 0 : 4) |
              (r[3] >= 0 ? 0 : 8) | (r[4] >= 0 ? 0 : 16));
    }
    st = reap(pid) >> 0;
    if (st > 255) st = (st >> 8) & 255;
    for (i = 0; i < 5; i++)
        if (st & (1 << i)) { note("%s: wrong answer", what[i]); bad = 1; }
    if (Fwrite((short)h, 3, "abc") != 3) { note("own handle is dead"); bad = 1; }
    Fclose((short)h);
    h = Fopen(a, 0);
    memset(buf, 0, sizeof(buf));
    n = Fread((short)h, 20, buf);
    Fclose((short)h);
    if (n != 13 || memcmp(buf, "01234567XYabc", 13)) { note("%ld bytes: %s", n, buf); bad = 1; }
    pid = Pfork();
    if (pid == 0)
        Pterm(Fdelete(a) ? 1 : 0);
    if (reap(pid)) { note("Fdelete: refused later"); bad = 1; }
    return bad ? FAIL : PASS;
}

static int t_file_guard(void)
{
    int r = file_guard("C:\\SPRTEST.A", "C:\\SPRTEST.B");

    if (r == PASS && Dpathconf("E:\\", 3) == 124)
        r = file_guard("E:\\sprtest a", "E:\\sprtest b");
    return r;
}

static int t_proc_dir(void)
{
    char buf[64], want[8];
    long dh, me = Pgetpid();
    int found = 0, n = 0;

    sprintf(want, ".%03ld", me);
    dh = Dopendir("U:\\PROC", 0);
    if (dh < 0) { note("Dopendir %ld", dh); return FAIL; }
    while (Dreaddir(sizeof buf, dh, buf) == 0) {
        char *dot = strrchr(buf + 4, '.');
        n++;
        if (dot && atoi(dot + 1) == me)
            found = 1;
    }
    Dclosedir(dh);
    note("%d entries, own pid %ld %s", n, me, found ? "listed" : "missing");
    return found ? PASS : FAIL;
}

static int t_kern(void)
{
    char buf[64];
    long h = Fopen("U:\\KERN\\LOADAVG", 0), n = -1;

    if (h == -33 || h == -34) { note("no U:\\KERN"); return SKIP; }
    if (h >= 0) {
        n = Fread((short)h, sizeof buf - 1, buf);
        Fclose((short)h);
    }
    if (n > 0) {
        buf[n] = 0;
        if (strchr(buf, '\n')) *strchr(buf, '\n') = 0;
    }
    note("open %ld, read %ld '%s'", h, n, n > 0 ? buf : "");
    return n > 0 ? PASS : FAIL;
}

/* U:\KERN\<pid>\fd: a file, and both ends of a pipe; gone after Fclose */
static int fd_has(char *buf, long max, const char *what)
{
    long h, n;

    sprintf(buf, "U:\\KERN\\%ld\\FD", (long)Pgetpid());
    h = Fopen(buf, 0);
    if (h < 0 && h > -1000) return (int)h;
    n = Fread((short)h, max - 1, buf);
    Fclose((short)h);
    buf[n > 0 ? n : 0] = 0;
    return n > 0 && strstr(buf, what) != 0;
}

static int t_kern_fd(void)
{
    static char buf[6000];
    char line[48], *q;
    short p[2];
    long h;
    int a, b = 0, c;

    h = Fcreate("C:\\SPRFD.TMP", 0);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    sprintf(line, "\n%ld u file C:\\SPRFD.TMP\n", h);
    a = fd_has(buf, sizeof buf, line);
    if (a < 0) { Fclose((short)h); Fdelete("C:\\SPRFD.TMP"); note("this kernel has none (%d)", a); return SKIP; }
    if (Fpipe(p) == 0) {
        sprintf(line, "\n%d r pipe ", p[0]);
        if (fd_has(buf, sizeof buf, line) && (q = strstr(buf, line)) != 0) {
            char *e = strchr(q += strlen(line), '\n');
            if (e) *e = 0;
            strncpy(line, q, sizeof line - 1);
            if (e) *e = '\n';
            sprintf(buf + 5800, "\n%d w pipe %s\n", p[1], line);
            b = strstr(buf, buf + 5800) != 0;
        }
        Fclose(p[0]); Fclose(p[1]);
    }
    Fclose((short)h);
    c = fd_has(buf, sizeof buf, "SPRFD.TMP");
    Fdelete("C:\\SPRFD.TMP");
    note("file %d, pipe %d, after Fclose %d", a, b, c);
    return a == 1 && b && !c ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* U:\\SHM shared memory and U: links                                   */
/* ------------------------------------------------------------------ */

#define SHMGETBLK (('M' << 8) | 0)
#define SHMSETBLK (('M' << 8) | 1)
#define SHMNAME "U:\\SHM\\SPRTEST"

static int t_shm(void)
{
    long fd, pid, st, n;
    char *blk, back[16], seen[6];

    Fdelete(SHMNAME);
    fd = Fcreate(SHMNAME, 0);
    if (fd < 0) { note("Fcreate %ld", fd); return FAIL; }
    blk = (char *)Mxalloc(4096L, 0x20 | 3);     /* global memory */
    if (!blk) { note("Mxalloc failed"); Fclose((short)fd); return FAIL; }
    memset(blk, 0, 4096);
    n = Fcntl((short)fd, (long)blk, SHMSETBLK);
    Fclose((short)fd);
    if (n < 0) { note("SHMSETBLK %ld", n); return FAIL; }

    /* another program (own memory) maps it and writes into it */
    pid = spawn("-shm");
    if (pid == -33 || pid == -34) { note("cannot start myself"); return SKIP; }
    if (pid < 0) { note("Pexec %ld", pid); return FAIL; }
    st = reap(pid);

    /* the file is the block's contents too */
    fd = Fopen(SHMNAME, 0);
    n = fd >= 0 ? Fread((short)fd, 5, back) : fd;
    if (fd >= 0) Fclose((short)fd);
    Fdelete(SHMNAME);
    memcpy(seen, blk, 5);               /* (it is not ours any more behind Mfree) */
    seen[5] = 0;
    Mfree(blk);
    note("helper %lx, block says '%.5s', file read %ld", st, seen, n);
    return st == 0 && !memcmp(seen, "hello", 5) && n == 5 && !memcmp(back, "hello", 5)
           ? PASS : FAIL;
}

static int t_ulink(void)
{
    char buf[64];
    long r, dh;
    int found = 0;

    dh = Fcreate("C:\\SPRLNK.TMP", 0);
    if (dh < 0) { note("Fcreate %ld", dh); return FAIL; }
    Fclose((short)dh);
    Fdelete("U:\\SPRLNK");
    r = Fsymlink("C:\\", "U:\\SPRLNK");
    if (r < 0) { note("Fsymlink on U: %ld", r); return FAIL; }
    r = Freadlink(sizeof buf, buf, "U:\\SPRLNK");
    if (r < 0 || strcmp(buf, "C:\\")) { note("Freadlink %ld '%s'", r, r < 0 ? "" : buf); Fdelete("U:\\SPRLNK"); return FAIL; }
    r = Fattrib("U:\\SPRLNK\\SPRLNK.TMP", 0, 0);    /* through the link */
    Fdelete("C:\\SPRLNK.TMP");
    dh = Dopendir("U:\\", 0);
    if (dh > 0 || dh < -1000) {
        while (Dreaddir(sizeof buf, dh, buf) == 0)
            if (!strcmp(buf + 4, "SPRLNK"))
                found = 1;
        Dclosedir(dh);
    }
    Fdelete("U:\\SPRLNK");
    note("through the link %ld, listed %d, after delete %ld", r, found,
         Freadlink(sizeof buf, buf, "U:\\SPRLNK"));
    return r >= 0 && found && Freadlink(sizeof buf, buf, "U:\\SPRLNK") < 0 ? PASS : FAIL;
}

/* ------------------------------------------------------------------ */
/* loadable file systems (RAMFS.XFS on R:)                             */
/* ------------------------------------------------------------------ */

struct mxattr {                     /* MiNT XATTR */
    unsigned short mode;
    long index;
    unsigned short dev, reserved1, nlink, uid, gid;
    long size, blksize, nblocks;
    short mtime, mdate, atime, adate, ctime, cdate;
    short attr, reserved2;
    long reserved3[2];
} __attribute__((packed, aligned(2)));

#define RD "R:\\SPRTEST"

static int have_ramfs(void)
{
    long buf[4];
    return Dfree(buf, 'R' - 'A' + 1) == 0 && Fattrib("R:\\", 0, 0) >= 0;
}

#define STEP(cond, what) do { if (!(cond)) { note("%s", what); goto fail; } } while (0)

/* EXT2.XFS with an image as E: (see ext2/README.md) */
#define XD "E:\\Folder of the self test"
#define XF XD "\\Letter with a long name.text"
/* No long name may ever get to a TOS drive */
static int t_name83(void)
{
    unsigned char *dta = (unsigned char *)Fgetdta();
    char name[14];
    long h, r;

    if (Dpathconf("C:\\", 3) != 12) { note("C: is not a TOS drive"); return SKIP; }
    h = Fcreate("C:\\LongNameOfTheTest.that is long.text", 0);
    if (h < 0) { note("Fcreate %ld", h); return FAIL; }
    Fclose((short)h);
    r = Fsfirst("C:\\LONGNAME.*", 0);        /* without a space: TOS ends a name there */
    strncpy(name, (char *)dta + 30, 13);
    name[13] = 0;
    note("became [%s]", r ? "?" : name);
    r = Fdelete("C:\\LongNameOfTheTest.that is long.text");
    if (r) { note("Fdelete %ld", r); return FAIL; }
    return stricmp(name, "LONGNAME.THA") ? FAIL : PASS;
}

/* Pexec from a drive of a loaded file system */
static int t_ext2_run(void)
{
    static const char prog[] = "E:\\Self test to run.ttp";
    enum { SIZE = 8192 };
    char cmd[128], *buf;
    long in, on, n, r;

    if (Dpathconf("E:\\", 3) != 124) { note("E: is not an ext2 image"); return SKIP; }
    if (!self[0]) { note("own name unknown"); return SKIP; }
    in = Fopen(self, 0);
    if (in < 0) { note("%s: %ld", self, in); return SKIP; }
    on = Fcreate(prog, 0);
    buf = (char *)Malloc((long)SIZE);
    if (on < 0 || !buf) { note("Fcreate %ld", on); return FAIL; }
    while ((n = Fread((short)in, SIZE, buf)) > 0)
        if (Fwrite((short)on, n, buf) != n)
            break;
    Mfree(buf);
    Fclose((short)in);
    Fclose((short)on);
    make_cmd(cmd, "-c 5");
    r = Pexec(0, prog, cmd, 0L);
    Fdelete(prog);
    note("copied %s, -c 5 -> %ld", n ? "badly" : "all", r);
    return r == 5 && n == 0 ? PASS : FAIL;
}

static int t_ext2(void)
{
    enum { SIZE = 9000 };
    char *data, *back, *name;       /* not static: sprtest runs many times
                                     * over in some tests */
    unsigned char *dta = (unsigned char *)Fgetdta();
    char sh[14];
    long h, n, dh, r, t;
    int i, found;

    if (Dpathconf("E:\\", 3) != 124) { note("E: is not an ext2 image"); return SKIP; }
    data = (char *)Malloc(2L * SIZE + 300);
    if (!data) { note("no memory"); return FAIL; }
    back = data + SIZE;
    name = back + SIZE;
    Fdelete(XF);
    Fdelete(XD "\\Other name.txt");
    Ddelete(XD);
    r = Dcreate(XD);
    if (r != 0) { note("Dcreate %ld", r); Mfree(data); return FAIL; }
    STEP(Dcreate("E:\\FOLDER OF THE SELF TEST") < 0, "made the folder twice");
    for (i = 0; i < SIZE; i++)
        data[i] = (char)(i * 7 + (i >> 8));
    t = ticks();
    h = Fcreate(XF, 0);
    STEP(h >= 0, "Fcreate failed");
    n = Fwrite((short)h, SIZE, data);
    Fclose((short)h);
    STEP(n == SIZE, "Fwrite short");
    t = ticks() - t;

    found = 0;
    dh = Dopendir(XD, 0);
    STEP(dh > 0 || dh < -1000, "Dopendir failed");
    while (Dreaddir(300, dh, name) == 0)
        if (!strcmp(name + 4, "Letter with a long name.text"))
            found = 1;
    Dclosedir(dh);
    STEP(found, "Dreaddir does not show the long name");

    sh[0] = 0;
    STEP(Fsfirst(XD "\\*.*", 0) == 0, "Fsfirst found nothing");
    do {
        if (!strncmp((char *)dta + 30, "LETT", 4))
            strcpy(sh, (char *)dta + 30);
    } while (Fsnext() == 0);
    STEP(strlen(sh) == 12 && !strcmp(sh + 8, ".TEX"), "Fsfirst: no good short name");
    sprintf(name, XD "\\%s", sh);
    h = Fopen(name, 0);
    STEP(h >= 0, "cannot open it by the short name");
    STEP(Fseek(1000, (short)h, 0) == 1000, "Fseek failed");
    n = Fread((short)h, SIZE, back);
    Fclose((short)h);
    STEP(n == (long)SIZE - 1000 && !memcmp(back, data + 1000, n), "data differs");

    STEP(Frename(0, name, XD "\\Other name.txt") == 0, "Frename failed");
    STEP(Fattrib(XF, 0, 0) < 0, "old name still there");
    STEP(Ddelete(XD) < 0, "deleted a folder that is not empty");
    STEP(Fdelete(XD "\\OTHER NAME.TXT") == 0, "Fdelete failed");
    STEP(Ddelete(XD) == 0, "Ddelete failed");
    /* the image itself, on the TOS disk, must be safe from everybody */
    r = Fdelete("C:\\IMAGES\\TEST.E2F");
    STEP(r == E_ACCDN || r == -33 || r == -34, "could delete the mounted image!");
    h = Fopen("C:\\IMAGES\\TEST.E2F", 2);
    if (h >= 0) Fclose((short)h);
    STEP(h < 0, "could open the mounted image for writing!");
    note("short name %s, 9000 bytes written in %ld ms", sh, t * 5);
    Mfree(data);
    return PASS;
fail:
    Fdelete(XF);
    Fdelete(XD "\\Other name.txt");
    Ddelete(XD);
    Mfree(data);
    return FAIL;
}

static int t_ramfs(void)
{
    static char data[3000];
    char back[3000], name[40];
    struct mxattr x;
    long h, n, dh, r;
    int i, found;
    unsigned char *dta = (unsigned char *)Fgetdta();

    if (!have_ramfs()) { note("no R: drive (put RAMFS.XFS next to SPRINT.CNF)"); return SKIP; }
    Fdelete(RD "\\LONGNAME.TEXT");
    Fdelete(RD "\\Renamed File.txt");
    Fdelete(RD "\\LINK");
    Ddelete(RD "\\SUB");
    Ddelete(RD);

    STEP(Dcreate(RD) == 0, "Dcreate failed");
    for (i = 0; i < (int)sizeof data; i++)
        data[i] = (char)(i * 7);
    h = Fcreate(RD "\\LongName.Text", 0);
    STEP(h >= 0, "Fcreate failed");
    n = Fwrite((short)h, sizeof data, data);
    Fclose((short)h);
    STEP(n == sizeof data, "Fwrite short");

    h = Fopen(RD "\\LONGNAME.TEXT", 0);       /* case does not matter */
    STEP(h >= 0, "Fopen (other case) failed");
    STEP(Fseek(1000, (short)h, 0) == 1000, "Fseek failed");
    n = Fread((short)h, sizeof back, back);
    Fclose((short)h);
    STEP(n == (long)sizeof data - 1000, "Fread after seek: wrong length");
    STEP(!memcmp(back, data + 1000, n), "data read back differs");

    STEP(Fxattr(0, RD "\\LongName.Text", (void *)&x) == 0, "Fxattr failed");
    STEP(x.size == sizeof data, "Fxattr size wrong");

    found = 0;
    dh = Dopendir(RD, 0);
    STEP(dh > 0 || dh < -1000, "Dopendir failed");
    while (Dreaddir(sizeof name, dh, name) == 0)
        if (!strcmp(name + 4, "LongName.Text"))
            found = 1;
    Dclosedir(dh);
    STEP(found, "Dreaddir does not show the long name");

    STEP(Fsfirst(RD "\\*.*", 0) == 0, "Fsfirst found nothing");
    found = 0;
    do {
        if (!strcmp((char *)dta + 30, "LONGNAME.TEX"))
            found = 1;
    } while (Fsnext() == 0);
    STEP(found, "Fsfirst does not show LONGNAME.TEX");

    STEP(Frename(0, RD "\\LongName.Text", RD "\\Renamed File.txt") == 0, "Frename failed");
    STEP(Fattrib(RD "\\LongName.Text", 0, 0) < 0, "old name still there");

    r = Fsymlink(RD "\\Renamed File.txt", RD "\\LINK");
    STEP(r == 0, "Fsymlink failed");
    STEP(Freadlink(sizeof name, name, RD "\\LINK") == 0 && !strcmp(name, RD "\\Renamed File.txt"),
         "Freadlink wrong");
    h = Fopen(RD "\\LINK", 0);
    STEP(h >= 0, "open through symbolic link failed");
    n = Fread((short)h, 10, back);
    Fclose((short)h);
    STEP(n == 10 && !memcmp(back, data, 10), "read through link wrong");

    STEP(Dcreate(RD "\\SUB") == 0, "Dcreate SUB failed");
    STEP(Dsetpath(RD "\\SUB") == 0, "Dsetpath into R: failed");
    Dsetpath("R:\\");                    /* R:'s current directory back to the root */
    STEP(Ddelete(RD) < 0, "Ddelete of a non-empty directory succeeded");

    STEP(Fdelete(RD "\\LINK") == 0, "Fdelete link failed");
    STEP(Fdelete(RD "\\Renamed File.txt") == 0, "Fdelete failed");
    STEP(Ddelete(RD "\\SUB") == 0, "Ddelete SUB failed");
    STEP(Ddelete(RD) == 0, "Ddelete failed");
    note("files, seek, Fxattr, Dreaddir, Fsfirst, rename, symlinks, dirs ok");
    return PASS;
fail:
    return FAIL;
}

/* ------------------------------------------------------------------ */
/* driver                                                              */
/* ------------------------------------------------------------------ */

struct test {
    const char *name;
    int (*fn)(void);
    const char *what;
    short secs;                 /* watchdog, 0 = WATCHDOG */
};

static const struct test tests[] = {
    { "fork",          t_fork,          "Pfork + Pwaitpid exit code" },
    { "vfork",         t_vfork,         "Pvfork shares memory" },
    { "forkmem",       t_fork_mem,      "Pfork child memory is private" },
    { "pexec",         t_pexec,         "Pexec mode 0 of ourselves" },
    { "pexecasync",    t_pexec_async,   "Pexec mode 100 + Pwaitpid" },
    { "pexecpair",     t_pexec_pair,    "Pexec mode 100 twice at once", 120 },
    { "nohang",        t_wait_nohang,   "Pwaitpid WNOHANG" },
    { "many",          t_many,          "16 children, all reaped, memory back", 120 },
    { "proclimit",     t_proc_limit,    "fork 24 children, kill all", 180 },
    { "cwd",           t_cwd,           "current directory is per process" },
    { "cwdu",          t_cwd_u,         "current directory on U:, through a drive" },
    { "pgrp",          t_pgrp,          "Psetpgrp/Pgetpgrp" },
    { "nice",          t_nice,          "Pnice/Prenice" },
    { "domain",        t_domain,        "Pdomain" },
    { "sigterm",       t_sig_term,      "SIGTERM default action" },
    { "sigignore",     t_sig_ignore,    "ignored SIGTERM, then SIGKILL" },
    { "sighandler",    t_sig_handler,   "Psignal handler runs" },
    { "sigexec",       t_sig_exec,      "new program has no old handlers" },
    { "supexec",       t_supexec,       "Supexec keeps the registers" },
    { "sigblock",      t_sig_block,     "Psigblock/Psigpending/Psigsetmask" },
    { "sigchld",       t_sig_chld,      "SIGCHLD on child exit" },
    { "alarm",         t_alarm,         "Talarm + Pause" },
    { "sigpipe",       t_sig_pipe,      "write to pipe with no reader" },
    { "pipe",          t_pipe,          "Fpipe data and EOF" },
    { "pingpong",      t_pipe_pingpong, "200 pipe round trips" },
    { "seltimeout",    t_select_timeout,"Fselect times out" },
    { "selready",      t_select_ready,  "Fselect ready handles" },
    { "selwakeup",     t_select_wakeup, "Fselect woken by a writer" },
    { "namedpipe",     t_named_pipe,    "U:\\PIPE named pipe" },
    { "ttypipe",       t_tty_pipe,      "U:\\PIPE with attribute 4: a terminal" },
    { "flock",         t_flock,         "Flock between processes" },
    { "semaphore",     t_semaphore,     "Psemaphore create/get/release" },
    { "semfair",       t_sem_fair,      "Psemaphore shared out equally" },
    { "pmsg",          t_pmsg,          "Pmsg write/read" },
    { "pmsgreply",     t_pmsg_reply,    "Pmsg write-and-wait-for-reply" },
    { "malloc",        t_malloc,        "100 Mallocs, freed, memory back" },
    { "mallocfail",    t_malloc_fail,   "Malloc too large fails" },
    { "mshrink",       t_mshrink,       "Mshrink" },
    { "mxalloc",       t_mxalloc,       "Mxalloc ST/any" },
    { "mfreekeep",     t_mfree_keep,    "Mfree of a block that would stay (0x4000)" },
    { "parallel",      t_parallel,      "pipes, Pexec and a spinner all at once", 120 },
    { "preempt",       t_preempt,       "busy loop without syscalls is preempted" },
    { "cpushare",      t_cpu_share,     "two busy processes share the CPU" },
    { "nostarve",      t_no_starve,     "a busy process beside two that wake each other", 30 },
    { "fdup",          t_fdup,          "Fdup" },
    { "inherit",       t_cloexec,       "handles inherited by Pfork" },
    { "fileguard",     t_file_guard,    "a file open elsewhere is not deleted or overwritten" },
    { "procdir",       t_proc_dir,      "U:\\PROC lists us" },
    { "kern",          t_kern,          "U:\\KERN\\LOADAVG readable" },
    { "kernfd",        t_kern_fd,       "U:\\KERN\\<pid>\\FD lists open files" },
    { "shm",           t_shm,           "U:\\SHM shared memory between programs" },
    { "ulink",         t_ulink,         "links in U: (Fsymlink, sln)" },
    { "ramfs",         t_ramfs,         "RAMFS.XFS on R: (loadable fs)" },
    { "ext2",          t_ext2,          "EXT2.XFS: an image as drive E:", 60 },
    { "name83",        t_name83,        "long names cut to 8.3 on C:" },
    { "ext2run",       t_ext2_run,      "a program on E: (ext2) runs", 60 },
    { "ctrlc",         t_ctrl_c,        "Control-C sends SIGINT (-i)" },
};
#define NTESTS (sizeof tests / sizeof tests[0])

static int wanted(const char *name, int argc, char **argv, int first)
{
    int i, any = 0;
    for (i = first; i < argc; i++) {
        if (argv[i][0] == '-')
            continue;
        any = 1;
        if (!strncmp(name, argv[i], strlen(argv[i])))
            return 1;
    }
    return !any;
}

/* copy a U:\KERN file into the log, indented */
static void dump_file(const char *title, const char *path)
{
    char buf[600];
    long h = Fopen(path, 0), n;
    char *l, *e;

    if (h < 0)
        return;
    n = Fread((short)h, sizeof buf - 1, buf);
    Fclose((short)h);
    if (n <= 0)
        return;
    buf[n] = 0;
    out("             %s:\r\n", title);
    for (l = buf; *l; l = e) {
        e = strchr(l, '\n');
        if (e)
            *e++ = 0;
        else
            e = l + strlen(l);
        out("               %s\r\n", l);
    }
}

static int run_one(const struct test *t)
{
    short fd[2];
    long pid, st, rf;
    unsigned char len = 0;
    char msg[sizeof detail];
    int res;

    out("%-12s %-38s ", t->name, t->what);
    if (Fpipe(fd) < 0) {
        out("FAIL  (no pipe)\r\n");
        return FAIL;
    }
    pid = Pfork();
    if (pid == 0) {
        Fclose(fd[0]);
        detail_fd = fd[1];
        detail[0] = 0;
        /* own process group, so a test that times out can be cleaned
         * up with everything it started (not the ^C test: that needs
         * the terminal's group) */
        if (t->fn != t_ctrl_c)
            Psetpgrp(0, 0);
        Talarm(t->secs ? t->secs : WATCHDOG);
        res = t->fn();
        Talarm(0);
        len = (unsigned char)strlen(detail);
        Fwrite(detail_fd, 1, &len);
        Fwrite(detail_fd, len, detail);
        Pterm(res);
    }
    Fclose(fd[1]);
    if (pid < 0) {
        Fclose(fd[0]);
        out("FAIL  (Pfork %ld)\r\n", pid);
        return FAIL;
    }
    st = reap(pid);
    if (st != PASS && st != FAIL && st != SKIP && t->fn != t_ctrl_c)
        Pkill((short)-pid, S_KILL);     /* whatever it left running */
    msg[0] = 0;
    rf = 1L << fd[0];
    if (Fselect(1, &rf, 0L, 0L) > 0 && Fread(fd[0], 1, &len) == 1) {
        long n = Fread(fd[0], len, msg);
        msg[n > 0 ? n : 0] = 0;
    }
    Fclose(fd[0]);

    if (st == PASS || st == FAIL || st == SKIP) {
        res = (int)st;
        out("%s", res == PASS ? "pass" : res == FAIL ? "FAIL" : "skip");
    } else if ((st & 0xff) == 0 && (st >> 8) == S_ALRM) {
        res = FAIL;
        out("FAIL  (timed out after %d s)", t->secs ? t->secs : WATCHDOG);
    } else if ((st & 0xff) == 0 && (st >> 8)) {
        res = FAIL;
        out("FAIL  (crashed: signal %ld)", st >> 8);
    } else {
        res = FAIL;
        out("FAIL  (status %lx)", st);
    }
    if (msg[0])
        out("\r\n             %s", msg);
    out("\r\n");
    if (res == FAIL)
        dump_file("memory map now", "U:\\KERN\\MEMMAP");
    return res;
}

int main(int argc, char **argv)
{
    static const char *failed[NTESTS];
    int i, first = 1, pass = 0, fail = 0, skip = 0;

    if (argc > 0 && argv[0] && strchr(argv[0], '.'))
        strncpy(self, argv[0], sizeof self - 1);
    else {
        /* exec and INIT= in SPRINT.CNF don't tell a program its name */
        static const char *const at[] = { "SPRTEST.TTP", "C:\\SPRTEST.TTP", "C:\\SPRINT\\SPRTEST.TTP" };
        for (i = 0; i < 3 && !self[0]; i++)
            if (Fattrib(at[i], 0, 0) >= 0)
                strcpy(self, at[i]);
    }

    /* child modes for the Pexec'd helpers */
    if (argc >= 3 && !strcmp(argv[1], "-c"))
        return atoi(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "-busy")) {
        long n = 0, t0;
        char c;
        if (argc >= 4)
            Fread((short)atoi(argv[3]), 1, &c);     /* wait for "go" */
        t0 = ticks();
        while (ticks() - t0 < 200)
            n++;
        Fwrite((short)atoi(argv[2]), 4, &n);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-sem")) {     /* t_sem_fair */
        long t, end = 0;
        short got = 0;
        do {
            if (Psemaphore(2, SEMID, 20000L) != 0)
                return 0;
            t = ticks();
            if (!got++)
                end = t + 400;              /* 2 s from the first time */
            while (ticks() - t < 2)
                ;
            Psemaphore(3, SEMID, 0);
        } while (ticks() < end);
        return got;
    }
    if (argc >= 4 && !strcmp(argv[1], "-echo")) {
        short in = (short)atoi(argv[2]), outh = (short)atoi(argv[3]);
        unsigned char c;
        while (Fread(in, 1, &c) == 1 && c != 0xff) {
            c++;
            Fwrite(outh, 1, &c);
        }
        return 0;
    }
    if (argc >= 7 && !strcmp(argv[1], "-gen")) {
        /* -gen wfd count close1 close2 close3 */
        static unsigned char b[1000];
        short w = (short)atoi(argv[2]);
        long total = atol(argv[3]), i = 0;
        Fclose((short)atoi(argv[4])); Fclose((short)atoi(argv[5])); Fclose((short)atoi(argv[6]));
        while (i < total) {
            long n = 1 + (i * 7) % 997, k;      /* odd sizes */
            if (n > total - i) n = total - i;
            for (k = 0; k < n; k++)
                b[k] = pat(i + k);
            if (Fwrite(w, n, b) != n)
                return 1;
            i += n;
        }
        return 0;
    }
    if (argc >= 7 && !strcmp(argv[1], "-copy")) {
        /* -copy rfd wfd count close1 close2 */
        static unsigned char b[333];
        short r = (short)atoi(argv[2]), w = (short)atoi(argv[3]);
        long total = atol(argv[4]), done = 0;
        Fclose((short)atoi(argv[5])); Fclose((short)atoi(argv[6]));
        while (done < total) {
            long n = Fread(r, sizeof b, b);
            if (n <= 0)
                return 2;
            if (Fwrite(w, n, b) != n)
                return 3;
            done += n;
        }
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "-execloop")) {
        int k, n = atoi(argv[2]);
        char cmd[16];
        cmd[0] = 4;
        strcpy(cmd + 1, "-c 0");
        for (k = 0; k < n; k++) {
            /* On 4 MB there may be no room until another of us has ended:
             * wait for it, but not for ever.  With too little a program
             * may start and then find no space for its stack. */
            long r, tries = 0;
            while ((long)Malloc(-1L) < 300L * 1024 && tries++ < 100)
                nap(250);
            while ((r = Pexec(0, self[0] ? self : "SPRTEST.TTP", cmd, 0L)) == E_NSMEM &&
                   tries++ < 100)
                nap(250);
            if (r != 0)
                return r == E_NSMEM ? 5 : 4;
        }
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "-spin")) {
        long t0 = ticks(), lim = atol(argv[2]) * 200L;
        volatile long x = 0;
        while (ticks() - t0 < lim)
            x++;
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-shm")) {
        long fd = Fopen(SHMNAME, 2);
        char *b;
        if (fd < 0)
            return 1;
        b = (char *)Fcntl((short)fd, 0L, SHMGETBLK);
        Fclose((short)fd);
        if (!b)
            return 2;
        memcpy(b, "hello", 5);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "-sigs"))
        return (Psignal(S_USR1, SIG_DFL_) != SIG_DFL_ ? 1 : 0) |
               (Psignal(S_USR2, SIG_DFL_) != SIG_IGN_ ? 2 : 0);
    if (argc >= 4 && !strcmp(argv[1], "-late")) {
        nap((short)atoi(argv[3]));
        Fwrite((short)atoi(argv[2]), 1, "x");
        return 0;
    }

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-i"))
            interactive = 1;
        else if (!strcmp(argv[i], "-l")) {
            for (i = 0; i < (int)NTESTS; i++)
                out("%-12s %s\r\n", tests[i].name, tests[i].what);
            return 0;
        }
    }

    out("sprtest - SpriNT kernel self test, %d tests, pid %ld\r\n",
        (int)NTESTS, Pgetpid());
    dump_file("memory map at the start", "U:\\KERN\\MEMMAP");
    /* our own ^C must not end the run during the interactive test */
    if (interactive)
        Psignal(S_INT, SIG_IGN_);

    for (i = 0; i < (int)NTESTS; i++) {
        if (!wanted(tests[i].name, argc, argv, first))
            continue;
        switch (run_one(&tests[i])) {
        case PASS: pass++; break;
        case SKIP: skip++; break;
        default:   failed[fail++] = tests[i].name; break;
        }
    }
    /* the result comes last, so that it stays in the window */
    dump_file("memory map at the end", "U:\\KERN\\MEMMAP");
    out("\r\n%d passed, %d failed, %d skipped\r\n", pass, fail, skip);
    if (fail) {
        out("failed:");
        for (i = 0; i < fail; i++)
            out(" %s", failed[i]);
        out("\r\n");
    }
    return fail;
}

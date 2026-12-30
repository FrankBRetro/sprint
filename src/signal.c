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
 * signal.c - MiNT signals.
 *
 * A signal is posted by setting a pending bit (post_sig).  It is acted
 * on when the target next leaves the kernel in user mode (kernel_exit)
 * or is interrupted by the timer while running user code.  A caught
 * signal is delivered by pushing a struct sigctx and a return address
 * (sig_tramp, which calls Psigreturn) on the user stack and pointing
 * the frame's PC at the handler.
 *
 * Exit status of a process killed by a signal is (sig << 8); a stopped
 * process is reported by Pwait3 as (sig << 8) | 0x7f.
 */

#include "sprint.h"

extern void sched_unready(struct proc *p);
extern char sig_tramp[];
extern void super_commit(void);

#define STOPSIGS ((1UL<<SIGSTOP)|(1UL<<SIGTSTP)|(1UL<<SIGTTIN)|(1UL<<SIGTTOU))
#define DFL_IGNORE ((1UL<<SIGCONT)|(1UL<<SIGCHLD)|(1UL<<SIGWINCH)| \
                    (1UL<<SIGURG)|(1UL<<SIGPWR)|(1UL<<SIGIO))

static ulong get_usp(void)
{
    ulong u;
    __asm__ volatile ("move.l %%usp,%0" : "=a"(u));
    return u;
}

static void set_usp(ulong u)
{
    __asm__ volatile ("move.l %0,%%usp" :: "a"(u));
}

static short is_ignored(struct proc *p, short sig)
{
    void (*h)(long) = p->tk->sa[sig].handler;
    if (sig == SIGKILL || sig == SIGSTOP)
        return 0;
    if (h == SIG_IGN)
        return 1;
    if (h == SIG_DFL && (DFL_IGNORE & (1UL << sig)))
        return 1;
    return 0;
}

short sig_deliverable(struct proc *p)
{
    ulong m = p->sigmask & ~UNMASKABLE;
    return (p->sigpending & ~m) != 0;
}

void post_sig(struct proc *p, short sig)
{
    ushort sr;

    if (!p || sig <= 0 || sig >= NSIG)
        return;
    sr = spl7();
    if (p->state == S_ZOMBIE || p->state == S_FREE) {
        spl(sr);
        return;
    }
    if (sig == SIGCONT) {
        p->sigpending &= ~STOPSIGS;
        if (p->state == S_STOP) {
            p->state = S_WAIT;          /* make_ready wants a sleeper */
            p->wchan = NULL;
            make_ready(p);
        }
    } else if ((1UL << sig) & STOPSIGS) {
        p->sigpending &= ~(1UL << SIGCONT);
    }
    if (is_ignored(p, sig)) {
        spl(sr);
        return;
    }
    p->sigpending |= 1UL << sig;
    if (sig == SIGKILL && p->state == S_STOP) {
        p->state = S_WAIT;
        make_ready(p);
    } else if (p->state == S_WAIT && sig_deliverable(p)) {
        p->wakeval = EINTR;
        p->wchan = NULL;
        make_ready(p);
    }
    spl(sr);
}

void killgroup(short pgrp, short sig)
{
    struct proc *p;
    ushort sr = spl7();             /* the list must not change under us */
    for (p = proclist; p; p = p->gnext)
        if (p->pgrp == pgrp && p->pid != 0 && !p->leader)
            post_sig(p, sig);
    spl(sr);
}

static void stop_me(short sig)
{
    struct proc *parent;
    ushort sr;

    curproc->kpreempt = 0;          /* stopped already: must reach schedule() */
    sr = spl7();

    curproc->state = S_STOP;
    curproc->stopsig = sig;
    parent = pid2proc(curproc->ppid);
    spl(sr);
    if (parent) {
        if (!(parent->tk->sa[SIGCHLD].flags & 1))   /* SA_NOCLDSTOP */
            post_sig(parent, SIGCHLD);
        wakeup(parent);
    }
    sr = spl7();
    if (curproc->state == S_STOP)
        schedule();
    spl(sr);
}

/* If tf is the copy of the caller's frame that ENTER (entry.S) made on the
 * system stack: the place where the caller's frame is, which LEAVE writes
 * it back to and the CPU then returns through.  Changing it changes the
 * supervisor stack pointer the caller resumes with.  NULL if not a copy. */
#define TF_FULL 68
static ulong *frame_home(struct proc *p, struct tframe *tf)
{
    return (ulong)tf == p->systop - TF_FULL ? (ulong *)tf - 2 : NULL;
}

/* Some system calls are not cut short by a caught signal: the handler runs
 * and then the call goes on, as on MiNT.  sig_restart() makes the caller's
 * trap #1 instruction run again after the handler; return its result as the
 * result of the call.  Not possible if the handler cannot run now. */
short sig_can_restart(struct proc *p)
{
    return p->tf && (!(p->tf->sr & SR_SUPER) || frame_home(p, p->tf));
}

long sig_restart(struct proc *p)
{
    p->tf->pc -= 2;
    return (long)p->tf->d[0];       /* registers as they were */
}

/* Act on pending signals before returning to the caller. */
void check_sigs(struct tframe *tf)
{
    struct proc *p = curproc;

    while (sig_deliverable(p)) {
        ulong m = p->sigpending & ~(p->sigmask & ~UNMASKABLE);
        short sig;
        struct sigaction_k *sa;
        ushort sr;

        for (sig = 1; sig < NSIG && !(m & (1UL << sig)); sig++)
            ;
        if (sig >= NSIG)
            break;
        sr = spl7();
        p->sigpending &= ~(1UL << sig);
        spl(sr);
        sa = &p->tk->sa[sig];

        if (sig == SIGKILL || sa->handler == SIG_DFL) {
            if ((1UL << sig) & STOPSIGS) {
                stop_me(sig);
                continue;
            }
            if (DFL_IGNORE & (1UL << sig))
                continue;
            kdebug(1, "pid %d (%s) killed by signal %d", p->pid, p->name, sig);
            do_exit(p, (long)sig << 8);
        }
        if (sa->handler == SIG_IGN)
            continue;

        /* Caught: the handler runs in the mode, and on the stack, of the
         * code it interrupts.  That includes supervisor mode, as on MiNT:
         * the MultiTOS AES never leaves it, and learns from SIGCHLD that
         * a program has ended.  Not in the middle of kernel code, though. */
        if ((tf->sr & SR_SUPER) && !frame_home(p, tf)) {
            sr = spl7();
            p->sigpending |= 1UL << sig;
            spl(sr);
            return;
        }
        {
            struct sigctx *ctx;
            short fsize = (short)(TF_SIZE_BYTES + (cpu_level ? 2 : 0));
            ulong usp = (tf->sr & SR_SUPER) ? *frame_home(p, tf) + fsize
                                            : get_usp();

            usp -= sizeof(struct sigctx);
            usp &= ~1UL;
            ctx = (struct sigctx *)usp;
            ctx->magic = SIGCTX_MAGIC;
            kmemcpy(&ctx->tf, tf, fsize);
            if (p->back_soon) {             /* our trace bit: not again after the handler */
                p->back_soon = 0;
                ctx->tf.sr &= ~SR_TRACE;
            }
            if (p->pause_restore) {
                ctx->oldmask = p->pause_oldmask;
                p->pause_restore = 0;
            } else {
                ctx->oldmask = p->sigmask;
            }
            if (p->sigdepth < 8)
                p->oldmasks[p->sigdepth] = ctx->oldmask;
            p->sigdepth++;
            usp -= 4;
            *(long *)usp = sig;
            usp -= 4;
            *(ulong *)usp = (ulong)sig_tramp;
            if (tf->sr & SR_SUPER)
                *frame_home(p, tf) = usp - fsize;
            else
                set_usp(usp);
            tf->pc = (ulong)sa->handler;
            tf->sr &= ~SR_TRACE;
            p->sigmask |= sa->mask | (1UL << sig);
            if (sa->flags & 0x10)               /* SA_RESETHAND */
                sa->handler = SIG_DFL;
        }
        return;     /* one handler at a time */
    }
}

/* common exit path for all kernel entries (called from kreturn) */
void kernel_exit(struct tframe *tf)
{
    struct proc *p = curproc;

    if (!p || !kernel_ready)
        return;
    p->kpreempt = 0;
    if ((tf->sr & SR_SUPER) && (tf->sr & SR_IPLMASK) > 0x0300) {
        p->wtf = NULL;
        return;                         /* interrupt code */
    }
    /* user code at IPL 3 is normal on the ST (TOS's HBL handler puts
     * it there), so a user frame's IPL is left alone */
    if (!(tf->sr & SR_SUPER) && (rom_depth || p->in_rom)) {
        /* nothing can be inside the ROM while we return to user code */
        static short reported;
        if (!reported++)
            kprintf("SpriNT: ROM nesting count leaked (rom_depth %d, "
                    "in_rom %d, pid %d) - reset\r\n", rom_depth, p->in_rom, p->pid);
        rom_depth = 0;
        p->in_rom = 0;
    }
    if (debug_level >= 3) {
        frame_check(p, tf);
        frame_note(p, tf, p->wfn);
    }
    /* Switch here only on the way back to user mode.  A program in
     * supervisor mode keeps the CPU until it blocks or calls Syield, as on
     * MiNT, and the MultiTOS AES relies on it: serving a client, it runs on
     * the client's stack, replies with Pmsg, and is still on that stack when
     * it releases the _UMI semaphore the client is waiting for.  Otherwise
     * need_resched stays set for the next exit or tick in user mode. */
    if (need_resched && (!tc_alone || rt_held) && (!(tf->sr & SR_SUPER) || hog(tf)))
        schedule();
    else if (need_resched)
        rt_hold(tf);                    /* nobody but a real-time thread, and then on with this one */
    if (p->tosvs && tos_own(tf))
        tos_freeze();
    if (p->wtf) {
        frame_check(NULL, tf);
        frame_report();
        p->wtf = NULL;
    }
    if (p->sigpending) {
        if (debug_level >= 3 && sig_deliverable(p) &&
            (p->sigpending != p->sig_noted)) {
            p->sig_noted = p->sigpending;
            kdebug(3, "pid %d: deliver signals %lx (mask %lx, sr %x)",
                   p->pid, p->sigpending, p->sigmask, tf->sr);
        }
        check_sigs(tf);
    }
    if (p->pause_restore && !p->sigpending) {
        p->sigmask = p->pause_oldmask;
        p->pause_restore = 0;
    }
    super_commit();
}

/* ---------- system calls ---------- */

long p_kill(short pid, short sig)
{
    struct proc *p;

    if (sig < 0 || sig >= NSIG)
        return ERANGE;
    if (pid < 0) {
        killgroup(-pid, sig);
        return E_OK;
    }
    if (pid == 0) {
        killgroup(curproc->pgrp, sig);
        return E_OK;
    }
    p = pid2proc(pid);
    if (!p || p->state == S_ZOMBIE || (sig && p->leader && p->tk != curproc->tk))
        return EFILNF;
    if (p->pid == 0)
        return EACCDN;
    post_sig(p, sig);
    return E_OK;
}

long p_signal(short sig, long handler)
{
    long old;
    ushort sr;

    if (sig <= 0 || sig >= NSIG)
        return ERANGE;
    if (sig == SIGKILL || sig == SIGSTOP)
        return EACCDN;
    sr = spl7();
    old = (long)curproc->tk->sa[sig].handler;
    curproc->tk->sa[sig].handler = (void (*)(long))handler;
    curproc->tk->sa[sig].mask = 0;
    curproc->tk->sa[sig].flags = 0;
    if (is_ignored(curproc, sig))
        curproc->sigpending &= ~(1UL << sig);
    spl(sr);
    return old;
}

long p_sigaction(short sig, const struct sigaction_k *act, struct sigaction_k *oact)
{
    ushort sr;

    if (sig <= 0 || sig >= NSIG)
        return ERANGE;
    if (act && (sig == SIGKILL || sig == SIGSTOP))
        return EACCDN;
    sr = spl7();
    if (oact)
        *oact = curproc->tk->sa[sig];
    if (act) {
        curproc->tk->sa[sig] = *act;
        curproc->tk->sa[sig].mask &= ~UNMASKABLE;
        if (is_ignored(curproc, sig))
            curproc->sigpending &= ~(1UL << sig);
    }
    spl(sr);
    return E_OK;
}

long p_sigblock(ulong mask)
{
    ulong old = curproc->sigmask;
    curproc->sigmask |= mask & ~UNMASKABLE;
    return (long)old;
}

long p_sigsetmask(ulong mask)
{
    ulong old = curproc->sigmask;
    curproc->sigmask = mask & ~UNMASKABLE;
    return (long)old;
}

long p_sigpending(void)
{
    return (long)(curproc->sigpending & curproc->sigmask);
}

/* Return from a signal handler.  Called from sig_tramp with the saved
 * context directly above the function number, or by a program that is
 * about to longjmp out of a handler (no context: just restore the mask). */
long p_sigreturn(void)
{
    struct proc *p = curproc;
    struct sigctx *ctx = (struct sigctx *)p->uargs;
    short fsize = (short)(TF_SIZE_BYTES + (cpu_level ? 2 : 0));

    if (p->sigdepth <= 0)
        return E_OK;
    p->sigdepth--;
    if (ctx && (p->tf->sr & SR_SUPER) && frame_home(p, p->tf) &&
        ctx->magic == SIGCTX_MAGIC && (ctx->tf.sr & SR_SUPER)) {
        /* a handler that interrupted supervisor code: back to its stack */
        ctx->magic = 0;
        kmemcpy(p->tf, &ctx->tf, fsize);
        if (cpu_level)
            p->tf->fmt = 0;
        p->sigmask = ctx->oldmask & ~UNMASKABLE;
        *frame_home(p, p->tf) = (ulong)ctx + sizeof(struct sigctx) - fsize;
        return (long)p->tf->d[0];
    }
    if (ctx && ctx->magic == SIGCTX_MAGIC && !(p->tf->sr & SR_SUPER)) {
        ushort keep = p->tf->sr & SR_SUPER;
        ctx->magic = 0;
        kmemcpy(p->tf, &ctx->tf, fsize);
        p->tf->sr = (p->tf->sr & ~(SR_SUPER | SR_IPLMASK)) | keep;
        if (cpu_level)
            p->tf->fmt = 0;
        p->sigmask = ctx->oldmask & ~UNMASKABLE;
        set_usp((ulong)ctx + sizeof(struct sigctx));
        return (long)p->tf->d[0];       /* dispatcher stores this in d0 */
    }
    if (p->sigdepth < 8)
        p->sigmask = p->oldmasks[p->sigdepth];
    return E_OK;
}

static char pause_chan;

long p_pause(void)
{
    ushort sr = spl7();
    while (sleep(&pause_chan, S_WAIT) != EINTR)
        ;
    spl(sr);
    return E_OK;
}

long p_sigpause(ulong mask)
{
    curproc->pause_oldmask = curproc->sigmask;
    curproc->pause_restore = 1;
    curproc->sigmask = mask & ~UNMASKABLE;
    return p_pause();
}

long t_alarm(long secs)
{
    long left = 0;
    ushort sr = spl7();

    if (curproc->alarm)
        left = ((long)(curproc->alarm - ticks) + HZ - 1) / HZ;
    if (left < 0)
        left = 0;
    if (secs >= 0)
        curproc->alarm = secs ? (long)(ticks + secs * HZ) : 0;
    if (curproc->alarm == 0 && secs > 0)
        curproc->alarm = 1;
    if (curproc->alarm)
        timeout_due(curproc->alarm);
    spl(sr);
    return left;
}

/*
 * A CPU exception in supervisor mode.  Mostly that is the program, too: many are
 * there all the time, after Super(0).  Then only it has to go, and not the whole
 * machine, as with the TOS.  Not if it was the kernel, the ROM, the AES or a driver:
 * nobody knows what they were in the middle of.
 */
long super_fault(ushort sr, ulong pc)
{
    extern short exc_vec;
    struct proc *p = curproc;
    ulong sp;

    __asm__ volatile ("move.l sp,%0" : "=r"(sp));
    if (!p || !p->tk->base || p->pid <= 1)
        return 0;
    if (mem_find(p, pc & ~1UL, NULL))
        return 1;
    /* it has jumped to nowhere: on whose stack? */
    if ((pc < *(ulong *)0x432 /* _membot */ || (pc & 1) || !mem_used(pc))
        && (mem_find(p, sp, NULL) || (!rom_depth && !p->lockdepth && (sr & 0x0700) < 0x0400)))
        return 1;
    /* the ROM, called by the program and not by the kernel, on a stack of the program:
     * Line-A, or the VDI with something that it does not understand */
    if (!rom_depth && !p->in_rom && !p->lockdepth && !p->sysbusy
        && (mem_find(p, sp, NULL) || sp - (ulong)p->kstack < KSTACK_SIZE))
        return 1;
    kdebug(1, "pid %d (%s): exception %d at pc %lx, sr %x, sp %lx, not in its own code (%d %d %d %d)",
           p->pid, p->name, exc_vec, pc, sr, sp, rom_depth, p->lockdepth, p->in_rom, p->sysbusy);
    return 0;
}

/* The user wants the program to end that has the processor now: see nmi_entry */
long nmi_stop(ushort sr, ulong pc)
{
    extern struct proc *initproc;
    extern short idling;
    struct proc *p = curproc, *q;

    if (!p)
        return 0;
    if (idling || p->pid <= 1 || p == initproc || !p->tk->base) {
        for (q = proclist; q; q = q->gnext)     /* one that waits, in a TOS workspace */
            if (q->tosvs && q->tosvs == vs_front)
                post_sig(q, SIGKILL);
        return 0;
    }
    if (!(sr & SR_SUPER) || mem_find(p, pc, NULL))
        return 1;
    post_sig(p, SIGKILL);                       /* when the kernel, the ROM or the AES are done */
    return 0;
}

/*
 * For the log, so that a crash can be found in the program's source: where it is in
 * the program's text, and what looks like return addresses on its stack.
 */
/* v follows a jsr or a bsr */
static short is_return(ulong v)
{
    ushort *c = (ushort *)v;

    return (c[-1] & 0xff00) == 0x6100 || (c[-1] & 0xfff8) == 0x4e90 || c[-2] == 0x6100
        || (c[-2] & 0xffc0) == 0x4e80 || c[-3] == 0x4eb9;
}

static void crash_note(struct proc *p, struct tframe *tf)
{
    ulong t = (ulong)p->tk->base->p_tbase, e = t + p->tk->base->p_tlen;
    ulong sp, v, r[6];
    short n = 0, i;

    if (tf->sr & SR_SUPER) {
        /* whose the address is, and what is on the stack of the program's and of our own code */
        extern struct proc *proclist;
        struct proc *q;
        ushort *w = (ushort *)(tf + 1);
        ulong k = (ulong)exception_signal;
        char line[150];
        short l;

        for (q = proclist; q && !mem_find(q, tf->pc, NULL); q = q->gnext)
            ;
        kdebug(1, "  in the memory of pid %d, text %lx, d0 %lx a0 %lx a1 %lx, stack %lx, exception_signal %lx",
               q ? q->pid : -1, t, tf->d[0], tf->a[0], tf->a[1], w, k);
        for (l = i = 0; i < 160 && l < 110; i++) {
            v = *(ulong *)(w + i);
            if ((v & 1) || v < 0x800 || (v > 0x3fffff && (v < 0xe00000 || v > 0xffffff)))
                continue;
            if ((v > t && v < e) || (v > k - 0x18000 && v < k + 0x18000) || is_return(v))
            {
                /* somebody else's: as an offset, the AES's for example */
                for (q = proclist; q && !(q->tk->base && v > (ulong)q->tk->base->p_tbase
                     && v < (ulong)q->tk->base->p_tbase + q->tk->base->p_tlen); q = q->gnext)
                    ;
                if (q)
                    ksprintf(line + l, " %d+%lx", q->pid, v - (ulong)q->tk->base->p_tbase);
                else
                    ksprintf(line + l, " %lx", v);
                l = kstrlen(line);
            }
        }
        line[l] = 0;
        kdebug(1, "  called from%s", line);
        for (l = i = 0; i < 20; i++) {
            ksprintf(line + l, " %x", w[i]);
            l = kstrlen(line);
        }
        kdebug(1, "  on the stack%s", line);
        low_back(p);
        return;
    }
    sp = get_usp();
    sp &= ~1UL;
    for (i = 0; i < 6; i++)
        r[i] = 0;
    for (i = 0; i < 200 && n < 6 && mem_find(p, sp, NULL) && mem_find(p, sp + 3, NULL); i++, sp += 2) {
        v = *(ulong *)sp;
        if (v > t && v < e && !(v & 1)
            && ((*(ushort *)(v - 2) & 0xff00) == 0x6100 || (*(ushort *)(v - 2) & 0xffc0) == 0x4e80
                || *(ushort *)(v - 4) == 0x6100 || (*(ushort *)(v - 4) & 0xffc0) == 0x4e80
                || *(ushort *)(v - 6) == 0x4eb9 || *(ushort *)(v - 6) == 0x61ff))
            r[n++] = v - t;
    }
    kdebug(1, "  text %lx, crash at text+%lx, called from +%lx +%lx +%lx +%lx +%lx +%lx",
           t, tf->pc - t, r[0], r[1], r[2], r[3], r[4], r[5]);
}

/* A CPU exception in user mode, or what super_fault() says. */
void exception_signal(short vec, struct tframe *tf)
{
    static const char *names[] = {
        "", "", "bus error", "address error", "illegal instruction",
        "division by zero", "CHK", "TRAPV", "privilege violation"
    };
    short sig;
    struct proc *p = curproc;

    switch (vec) {
    case 2:  sig = SIGBUS; break;
    case 3:  sig = SIGSEGV; break;
    case 4:  sig = SIGILL; break;
    case 8:  sig = SIGPRIV; break;
    default: sig = SIGFPE; break;
    }
    if (vec == 31)                      /* nmi_stop() */
        sig = SIGKILL;
    if (vec == 9)                       /* other_entry */
        sig = SIGILL;
    if (vec == 11)                      /* Line-F: there is no such ROM any more */
        sig = SIGILL;
    p->tf = tf;
    {
        extern short super_count;
        kdebug(1, "pid %d (%s): %s at pc %lx, sr %x, Super() entries %d",
               p->pid, p->name, vec <= 8 ? names[vec] : "exception",
               tf->pc, tf->sr, super_count);
    }
    crash_note(p, tf);
    /* a blocked or ignored fault would just fault again */
    if (vec == 31 || (tf->sr & SR_SUPER) || p->tk->sa[sig].handler == SIG_IGN || (p->sigmask & (1UL << sig)) ||
        p->tk->sa[sig].handler == SIG_DFL)
    {
        char buf[100];

        ksprintf(buf, vec == 31 ? "%s was stopped." : "%s has crashed (%s at %lx) and was ended.",
                 p->name, vec <= 8 ? names[vec] : "exception", tf->pc);
        super_req = 0;                  /* it was in the middle of that? */
        if (rom_depth || p->in_rom)     /* in Supexec(), or called by the ROM */
            rom_depth = p->in_rom = 0;
        kalert(buf);
        do_exit(p, (long)sig << 8);
    }
    post_sig(p, sig);
}

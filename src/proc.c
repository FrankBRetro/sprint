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
 * proc.c - processes: creation, Pfork/Pvfork, termination, waiting,
 * the process query calls, Psemaphore and Pmsg.
 */

#include "sprint.h"

extern char boot_stack[];
extern void sched_unready(struct proc *p);
extern void klock_drop_dead(struct proc *p);

struct proc *proclist;
struct proc *rootproc;
struct proc *initproc;
static short lastpid;
static short nprocs;

static ulong get_usp(void)
{
    ulong u;
    __asm__ volatile ("move.l %%usp,%0" : "=a"(u));
    return u;
}

void proc_init(void)
{
    struct proc *p = kcalloc(sizeof(struct proc));
    short i;

    if (p)
        p->tk = kcalloc(sizeof(struct task));
    if (!p || !p->tk)
        panic("no memory for process 0");
    p->pid = 0;
    p->tk->users = 1;
    p->state = S_RUN;
    p->kstack = (ulong *)boot_stack;
    p->systop = (ulong)boot_stack + 8192;
    p->syslo = p->systop - SYSSTACK_SIZE;
    p->sysbusy = 1;               /* always in the kernel, on boot_stack */
    p->tk->base = kbase;
    p->tk->curdrv = boot_drive;
    p->tk->umask = 0;
    p->midiin = p->midiout = 3;
    kstrcpy(p->name, "SPRINT");
    for (i = 0; i < NSIG; i++)
        p->tk->sa[i].handler = SIG_DFL;
    proclist = p;
    rootproc = p;
    curproc = p;
    nprocs = 1;
}

short last_pid_used(void)
{
    return lastpid;
}

static short new_pid(void)
{
    for (;;) {
        struct proc *q;
        /* three digits, as programs expect, while there are enough of them */
        if (++lastpid >= (nprocs < 900 ? 1000 : 32000))
            lastpid = 1;
        for (q = proclist; q; q = q->gnext)
            if (q->pid == lastpid || q->pgrp == lastpid)
                break;
        if (!q)
            return lastpid;
    }
}

/* tk: of the program whose thread it will be, or NULL: a new process */
static struct proc *make_proc(struct task *tk)
{
    struct proc *p;
    ushort sr;
    short i;

    if (nprocs >= MAXPROC)
        return NULL;
    p = kcalloc(sizeof(struct proc));
    if (!p)
        return NULL;
    p->kstack = kmalloc(KSTACK_SIZE);
    p->tk = tk ? tk : kcalloc(sizeof(struct task));
    if (!p->kstack || !p->tk) {
        kfree(p->kstack);
        if (!tk)
            kfree(p->tk);
        kfree(p);
        return NULL;
    }
    p->tk->users++;
    for (i = 0; !tk && i < NSIG; i++)
        p->tk->sa[i].handler = SIG_DFL;
    p->state = S_STOP;            /* not runnable until set up */
    p->midiin = p->midiout = 3;
    p->start_tick = ticks;
    p->vecs = tk ? NULL : vecs_get();     /* or NULL */
    p->several = screens;
    sr = spl7();
    p->tgid = p->pid = new_pid();
    p->gnext = proclist;
    proclist = p;
    nprocs++;
    spl(sr);
    return p;
}

struct proc *proc_new(void)
{
    return make_proc(NULL);
}

struct proc *pid2proc(short pid)
{
    struct proc *p;
    for (p = proclist; p; p = p->gnext)
        if (p->pid == pid && p->state != S_FREE)
            return p;
    return NULL;
}

/* Inherit the things every child gets, whatever created it */
static void inherit(struct proc *p, struct proc *parent)
{
    short i;

    p->ppid = parent->pid;
    p->pgrp = parent->pgrp;
    p->uid = parent->uid;  p->gid = parent->gid;
    p->euid = parent->euid; p->egid = parent->egid;
    p->nice = parent->nice;
    p->tk->umask = parent->tk->umask;
    p->domain = parent->domain;
    p->tk->curdrv = parent->tk->curdrv;
    p->logbase = parent == curproc && vs_owed != parent ? V_BAS_AD : parent->logbase;
    p->vs = parent->vs;
    p->intos = p->vs && p->vs->tos;
    if (p->vs && p->vs->tos)
        p->tosvs = p->vs;
    p->sigmask = parent->sigmask;
    p->lim_cpu = parent->lim_cpu;
    p->tk->lim_mem = parent->tk->lim_mem;
    p->tk->lim_data = parent->tk->lim_data;
    p->midiin = parent->midiin;
    p->midiout = parent->midiout;
    for (i = 0; i < NSIG; i++)
        p->tk->sa[i] = parent->tk->sa[i];
    for (i = 0; i < NDRIVES; i++)
        if (parent->tk->cwd[i])
            p->tk->cwd[i] = kstrdup(parent->tk->cwd[i]);
    kstrcpy(p->name, parent->name);
    kstrcpy(p->fname, parent->fname);
}

void proc_inherit(struct proc *p, struct proc *parent)
{
    inherit(p, parent);
}

/*
 * Build the initial kernel stack of a process so that switch_to()
 * "returns" into fork_trampoline, which leaves through kreturn and
 * rte's using the frame *tf.  The frame goes on the supervisor stack, so
 * that the stack is empty once the process is in user mode; the rest goes
 * on the system stack.
 */
void proc_setup_frame(struct proc *p, struct tframe *tf)
{
    char *top = (char *)p->kstack + KSTACK_SIZE;
    short tfsize = (short)(TF_SIZE_BYTES + (cpu_level ? 2 : 0));
    char *sp = top - tfsize - 16;    /* a little headroom */
    extern void fork_trampoline(void);

    sp = (char *)((ulong)sp & ~3UL);
    kmemcpy(sp, tf, tfsize);
    p->ssp0 = (ulong)sp + tfsize;
    p->back_soon = 0;
    p->syslo = (ulong)p->kstack;
    p->systop = p->syslo + SYSSTACK_SIZE;
    p->sysbusy = 1;                  /* until fork_trampoline is done  */
    *(ulong *)(p->systop - 4) = (ulong)sp;
    sp = (char *)p->systop - 4;
    sp -= 4;
    *(ulong *)sp = (ulong)fork_trampoline;
    sp -= 2;
    *(ushort *)sp = 0x2000;          /* SR for switch_to: super, IPL 0 */
    sp -= 44;
    kmemset(sp, 0, 44);              /* d2-d7/a2-a6                    */
    p->ctx.ksp = (ulong)sp;
    kmemset(p->ctx.fpu, 0, sizeof(p->ctx.fpu));
}

/* First C code of every new process (from fork_trampoline). */
void fork_child_start(void)
{
    spl(0x2000);
    if (curproc->tk->nmem)
        mem_swap_in(curproc);
}

/* ---------- frame watch (debugging) ---------- */

/*
 * With DEBUG_LEVEL=3 or more, remember the exception frame of every
 * process that is inside a GEMDOS call, and check from the clock tick and
 * from every kernel exit that nobody has written over it meanwhile.  The
 * frame is the copy on the process's system stack (ENTER in entry.S), so
 * damage means that stack overflowed or something wrote into the kernel.
 * The first damage is recorded here and printed by frame_report(), since
 * the clock interrupt cannot print.
 */
static struct {
    short state;                 /* 0 none, 1 to be printed, 2 printed  */
    short pid, by;
    ushort fn, byfn, sr, nsr, fmt, nfmt, bysr;
    ulong pc, npc, tf, bytf, bypc, syslo;
    ushort around[24];           /* from 16 bytes below the sr          */
} fdamage;

void frame_note(struct proc *p, struct tframe *tf, ushort fn)
{
    ushort sr = spl7();
    p->wsr = tf->sr;
    p->wpc = tf->pc;
    p->wfmt = cpu_level ? tf->fmt : 0;
    p->wfn = fn;
    p->wtf = tf;
    spl(sr);
}

void frame_check(struct proc *skip, struct tframe *now)
{
    struct proc *p;
    ushort sr;
    short i;

    if (fdamage.state)
        return;
    sr = spl7();
    for (p = proclist; p; p = p->gnext) {
        struct tframe *tf = p->wtf;
        if (!tf || p == skip || p->state == S_ZOMBIE || p->state == S_FREE)
            continue;
        if (tf->sr == p->wsr && tf->pc == p->wpc &&
            (!cpu_level || tf->fmt == p->wfmt))
            continue;
        fdamage.state = 1;
        fdamage.pid = p->pid;
        fdamage.fn = p->wfn;
        fdamage.sr = p->wsr;      fdamage.nsr = tf->sr;
        fdamage.pc = p->wpc;      fdamage.npc = tf->pc;
        fdamage.fmt = p->wfmt;    fdamage.nfmt = tf->fmt;
        fdamage.tf = (ulong)tf;
        fdamage.syslo = p->syslo;
        fdamage.by = curproc->pid;
        fdamage.byfn = curproc->wfn;
        fdamage.bytf = (ulong)now;
        fdamage.bypc = now->pc;
        fdamage.bysr = now->sr;
        for (i = 0; i < 24; i++)
            fdamage.around[i] = ((ushort *)((char *)tf + 60 - 16))[i];
        break;
    }
    spl(sr);
}

void frame_report(void)
{
    struct proc *p;
    short i;

    if (fdamage.state != 1)
        return;
    fdamage.state = 2;
    kprintf("\r\nFRAME DAMAGE: pid %d in GEMDOS 0x%x, frame at %lx (kstack %lx)\r\n",
            fdamage.pid, fdamage.fn, fdamage.tf, fdamage.syslo);
    kprintf(" was sr %x pc %lx fmt %x, now sr %x pc %lx fmt %x\r\n",
            fdamage.sr, fdamage.pc, fdamage.fmt,
            fdamage.nsr, fdamage.npc, fdamage.nfmt);
    kprintf(" seen in pid %d, last GEMDOS 0x%x, pc %lx sr %x frame %lx\r\n",
            fdamage.by, fdamage.byfn, fdamage.bypc, fdamage.bysr, fdamage.bytf);
    for (i = 0; i < 24; i++)
        kprintf("%04x%s", fdamage.around[i], (i & 7) == 7 ? "\r\n" : " ");
    for (p = proclist; p; p = p->gnext)
        kprintf(" pid %d %s: base %lx-%lx usp %lx kstack %lx frame %lx\r\n",
                p->pid, p->name, (ulong)p->tk->base,
                p->tk->base ? (ulong)p->tk->base->p_hitpa : 0UL,
                p->ctx.usp, p->syslo, (ulong)p->wtf);
}

/* ---------- termination ---------- */

void proc_free(struct proc *p)
{
    struct proc **pp;
    ushort sr;
    short i;

    sr = spl7();
    for (pp = &proclist; *pp; pp = &(*pp)->gnext) {
        if (*pp == p) {
            *pp = p->gnext;
            break;
        }
    }
    nprocs--;
    p->state = S_FREE;
    spl(sr);
    if (!p->leader) {               /* the last one: do_exit() has waited for the others */
        for (i = 0; i < NDRIVES; i++)
            kfree(p->tk->cwd[i]);
        kfree(p->tk->env_copy);
        kfree(p->tk->mem);
        kfree(p->tk);
    }
    kfree(p->vecs);
    kfree(p->mintview);
    if (p->kstack != (ulong *)boot_stack)
        kfree(p->kstack);
    kfree(p);
}

/* reap zombies nobody will wait for (children of pid 0) */
void reap_orphans(struct proc *self)
{
    struct proc *p, *n;
    for (p = proclist; p; p = n) {
        n = p->gnext;
        if (p != self && p->state == S_ZOMBIE && p->ppid == 0 && !p->joined)
            proc_free(p);
    }
}

/* ---------- threads ----------
 *
 * A thread is a struct proc with the struct task of another one: it has registers,
 * stacks, signals that it lets through, and times of its own; memory, files, folders
 * and signal handlers are the program's.  The first one is the process for everybody
 * else: Pwait(), U:\PROC and the AES do not see the others.
 */

/* p, the one that runs, is a thread and at its end */
void thread_gone(struct proc *p, long value)
{
    ushort sr;
    ulong stack = (ulong)p->tstack;

    p->kpreempt = 0;
    xfs_proc_gone(p);
    msg_cancel(p);
    sem_release_all(p);
    if (stack)
        m_free(stack);              /* it is on its kernel stack now */
    sr = spl7();
    p->tstack = NULL;
    p->tosvs = NULL;
    p->exitcode = value;
    p->state = S_ZOMBIE;
    p->alarm = 0;
    p->tmo_when = 0;
    if (p->detached || p->tk->ending)
        p->ppid = 0;                /* reap_orphans() */
    p->tk->users--;
    wakeup(&p->tk->users);
    sched_unready(p);
    spl(sr);
    klock_drop_dead(p);
    schedule();
    panic("thread %d scheduled", p->pid);
}

/* p, the first thread, ends: the others before it */
static void threads_stop(struct proc *p)
{
    struct proc *q;
    ushort sr = spl7();

    p->sigpending = 0;
    while (p->tk->users > 1) {
        for (q = proclist; q; q = q->gnext)
            if (q->leader == p && q->state != S_ZOMBIE)
                post_sig(q, SIGKILL);
        sleep(&p->tk->users, S_IOWAIT);
    }
    for (q = proclist; q; q = q->gnext)
        if (q->leader == p) {
            q->ppid = 0;            /* those that nobody has asked for */
            q->leader = rootproc;   /* (only: not NULL) */
        }
    spl(sr);
}

/*
 * A new thread: entry(arg), on a stack of 'size' bytes from 'stack' on; stack 0: we
 * make one.  Returns its number, that is never the one of a process.
 */
long spr_thread(ulong entry, long arg, ulong stack, long size, long flags)
{
    extern void thread_end(void);
    struct proc *c, *lead = curproc->leader ? curproc->leader : curproc;
    struct task *tk = curproc->tk;
    struct tframe tf;
    ulong own = 0, *sp;
    short i;

    if (size < 512 || !entry || (entry & 1) || (stack & 1))
        return ERANGE;
    for (i = 0; i < tk->nmem; i++)
        if (tk->mem[i].reg->flags & M_FORKED)
            return EACCDN;          /* Pfork(): that memory is exchanged */
    if (tk->ending)
        return EACCDN;
    if (!stack) {
        size = (size + 15) & ~15L;
        own = stack = (ulong)m_xalloc(size, (tk->base && (tk->base->p_flags & 6)) ? 3 : 0);
        if (!stack)
            return ENSMEM;
    }
    c = make_proc(tk);
    if (!c) {
        if (own)
            m_free(own);
        return ENSMEM;
    }
    c->tstack = (void *)own;
    c->leader = lead;
    c->tgid = lead->pid;
    c->detached = (flags & THREAD_DETACHED) != 0;
    c->ppid = lead->ppid;
    c->pgrp = lead->pgrp;
    c->uid = lead->uid;  c->gid = lead->gid;
    c->euid = lead->euid; c->egid = lead->egid;
    c->nice = curproc->nice;
    c->domain = lead->domain;
    c->logbase = vs_owed == curproc ? curproc->logbase : V_BAS_AD;
    c->vs = curproc->vs;
    c->intos = lead->intos;
    c->tosvs = curproc->tosvs;
    c->sigmask = curproc->sigmask;
    c->lim_cpu = lead->lim_cpu;
    c->midiin = lead->midiin;
    c->midiout = lead->midiout;
    kstrcpy(c->name, lead->name);
    kstrcpy(c->fname, lead->fname);

    kmemset(&tf, 0, sizeof(tf));
    tf.sr = curproc->tf->sr & 0x0700;
    tf.pc = entry;
    /* what a function may expect: a4 or a5 can be the base of its variables */
    for (i = 0; i < 7; i++)
        tf.a[i] = curproc->tf->a[i];
    sp = (ulong *)((stack + size) & ~3UL);
    *--sp = arg;
    *--sp = (ulong)thread_end;      /* it may simply return */
    proc_setup_frame(c, &tf);
    c->ctx.usp = (ulong)sp;
    c->state = S_STOP;
    make_ready(c);
    return c->pid;
}

long spr_thread_exit(long value)
{
    if (!curproc->leader)
        do_exit(curproc, value & 0xffff);
    thread_gone(curproc, value);
    return 0;
}

/* ms: -1 for ever, 0 only looks (EAGAIN: it is still running) */
long spr_thread_join(short tid, long *value, long ms)
{
    struct proc *p;
    ulong end = ticks + MS2TICKS(ms);
    ushort sr = spl7();
    long r;

    for (;;) {
        p = pid2proc(tid);
        if (!p || !p->leader || p->tk != curproc->tk || p == curproc || p->detached || (p->joined && p->joined != curproc->pid)) {
            spl(sr);
            return EIHNDL;
        }
        if (p->state == S_ZOMBIE)
            break;
        p->joined = curproc->pid;
        if (ms == 0 || (ms > 0 && (long)(end - ticks) <= 0)) {
            p->joined = 0;
            spl(sr);
            return ms ? ETIMEDOUT : EAGAIN;
        }
        r = ms < 0 ? sleep(&p->tk->users, S_WAIT) : sleep_timeout(&p->tk->users, end - ticks);
        if (r == EINTR) {
            if ((p = pid2proc(tid)) != NULL && p->joined == curproc->pid)
                p->joined = 0;
            spl(sr);
            return EINTR;
        }
    }
    r = p->exitcode;
    spl(sr);
    if (value)
        *value = r;
    proc_free(p);
    return E_OK;
}

long spr_thread_self(void)
{
    return curproc->pid;
}

/*
 * Wait as long as *addr is what the caller has seen there: locks, conditions and
 * semaphores can be made of this, and only have to come here if there is something to
 * wait for.  ms: -1 for ever.  E_OK: spr_wakeup(), or perhaps nothing: look again.
 * EAGAIN: it was something else already.
 */
long spr_wait(long *addr, long expected, long ms)
{
    ushort sr = spl7();
    long r;

    if ((ulong)addr & 1) {
        spl(sr);
        return ERANGE;
    }
    if (*addr != expected) {
        spl(sr);
        return EAGAIN;
    }
    if (ms == 0) {
        spl(sr);
        return ETIMEDOUT;
    }
    r = ms < 0 ? sleep(addr, S_WAIT) : sleep_timeout(addr, MS2TICKS(ms));
    if (r != EINTR)
        r = ms >= 0 && curproc->timed_out ? ETIMEDOUT : E_OK;
    spl(sr);
    return r;
}

/* wakes n of those that wait there, the ones that wait longest first; how many it were */
long spr_wakeup(long *addr, long n)
{
    struct proc *p, *old;
    long r = 0;
    ushort sr = spl7();

    while (r < n) {
        old = NULL;
        for (p = proclist; p; p = p->gnext)
            if (p->state == S_WAIT && p->wchan == (void *)addr
                && (!old || (long)(p->ready_at - old->ready_at) < 0))
                old = p;
        if (!old)
            break;
        wakeup_proc(old);
        r++;
    }
    spl(sr);
    return r;
}

void do_exit(struct proc *p, long code)
{
    struct proc *q, *parent, *vforker = NULL;
    ushort sr;

    if (p->leader) {                /* a thread has said Pterm(), or crashed */
        if (!p->tk->ending) {
            p->tk->ending = 1;
            p->tk->code = code;
            post_sig(p->leader, SIGKILL);
        }
        thread_gone(p, code);
    }
    if (p->tk->ending) {
        code = p->tk->code;
    } else {                        /* the others die now: not their code */
        p->tk->ending = 1;
        p->tk->code = code;
    }
    threads_stop(p);
    if (vs_owed)                    /* what follows asks the BIOS about its screen */
        rom_gate();
    kdebug(2, "pid %d (%s) exits, code %ld", p->pid, p->name, code);
    /* never preempted from here on: once it is a zombie it is off the
     * run queue, and must still get to wake its parent */
    p->kpreempt = 0;
    vecs_forget(p);
    {
        /* not in the machine that another TOS workspace has just now */
        short elsewhere = p->tosvs && p->tosvs != vs_front;

        if (p->tosvs)
            tos_exit(p);
        if (!elsewhere)
            vecs_repair(p);
    }
    close_all_fds(p, 0);
    xfs_proc_gone(p);
    msg_cancel(p);
    sem_release_all(p);
    mem_release_all(p);

    sr = spl7();
    /* a Pvfork parent is waiting for us to exec or exit */
    for (q = proclist; q; q = q->gnext) {
        if (q->vfork_child == p) {
            vforker = q;
            q->vfork_child = NULL;
            wakeup(&q->vfork_child);
        }
    }
    p->vfork_parent = NULL;
    /* Orphans go to pid 0, which reaps them, as on MiNT.  Not to process 1:
     * that is the AES, which never waits for them, and each zombie keeps
     * its kernel stack (12 KB). */
    for (q = proclist; q; q = q->gnext) {
        if (q->ppid == p->pid && q != p && !q->leader) {
            q->ppid = 0;
        }
    }
    p->exitcode = code;
    p->state = S_ZOMBIE;
    p->alarm = 0;
    if (p->tmo_when)
        p->tmo_when = 0;
    sched_unready(p);
    parent = pid2proc(p->ppid);
    spl(sr);

    if (p == initproc) {
        kprintf("\r\nSpriNT: process 1 (%s)\r\nexited, code %ld (0x%lx)\r\n",
                p->name, code, code);
        initproc = NULL;
    }
    klock_drop_dead(p);
    if (parent && parent != rootproc) {
        /* A parent still blocked in Pvfork gets no SIGCHLD: it knows the
         * child is done when Pvfork returns, and waits for it then.
         * MultiTOS's MINIWIN forks twice this way and polls Pwait3 for the
         * first child; its own SIGCHLD handler would reap the child before
         * that and leave it polling for ever. */
        if (parent != vforker)
            post_sig(parent, SIGCHLD);
        wakeup(parent);
    }
    spr_exited(parent != rootproc ? parent : NULL);
    reap_orphans(p);
    if (p != curproc)
        panic("do_exit on non-current process");
    schedule();
    panic("zombie %d scheduled", p->pid);
    for (;;)
        ;
}

long p_term(short code)
{
    do_exit(curproc, (long)(ushort)code);
    return 0;
}

long p_term0(void)
{
    return p_term(0);
}

long p_termres(long keep, short code)
{
    short i;
    struct basepage *b = curproc->tk->base;

    for (i = 0; i < curproc->tk->nmem; i++)
        curproc->tk->mem[i].reg->flags |= M_KEEP;
    if (b && keep > 0)
        m_shrink((ulong)b, keep);
    do_exit(curproc, (long)(ushort)code);
    return 0;
}

/* ---------- waiting ---------- */

static short wait_match(struct proc *c, short pid)
{
    if (c->leader || c->ppid != curproc->tgid || c->state == S_FREE)
        return 0;
    if (pid == -1)
        return 1;
    if (pid > 0)
        return c->pid == pid;
    if (pid == 0)
        return c->pgrp == curproc->pgrp;
    return c->pgrp == -pid;
}

long p_waitpid(short pid, short flag, long *rusage)
{
    for (;;) {
        struct proc *c;
        short found = 0;
        ushort sr = spl7();

        for (c = proclist; c; c = c->gnext) {
            if (!wait_match(c, pid))
                continue;
            found = 1;
            if (c->state == S_ZOMBIE) {
                long r = ((long)c->pid << 16) | (c->exitcode & 0xffff);
                spl(sr);
                if (rusage) {
                    rusage[0] = TICKS2MS(c->usrtime);
                    rusage[1] = TICKS2MS(c->systime);
                }
                curproc->chusr += c->usrtime + c->chusr;
                curproc->chsys += c->systime + c->chsys;
                proc_free(c);
                return r;
            }
            if (c->state == S_STOP && c->stopsig && (flag & 2)) {
                long r = ((long)c->pid << 16) | ((long)c->stopsig << 8) | 0x7f;
                c->stopsig = 0;
                spl(sr);
                if (rusage) {
                    rusage[0] = TICKS2MS(c->usrtime);
                    rusage[1] = TICKS2MS(c->systime);
                }
                return r;
            }
        }
        if (!found) {
            spl(sr);
            return EFILNF;
        }
        if (flag & 1) {
            spl(sr);
            return 0;
        }
        if (sleep(curproc, S_WAIT) == EINTR) {
            spl(sr);
            return EINTR;
        }
        spl(sr);
    }
}

long p_wait3(short flag, long *rusage)
{
    return p_waitpid(-1, flag, rusage);
}

long p_wait(void)
{
    return p_waitpid(-1, 2, NULL);
}

/* ---------- Pfork / Pvfork ---------- */

static struct proc *clone_proc(long *err)
{
    struct proc *c = proc_new();
    struct tframe tf;

    if (!c) {
        *err = ENSMEM;
        return NULL;
    }
    inherit(c, curproc->leader ? curproc->leader : curproc);
    c->sigmask = curproc->sigmask;
    c->tk->base = curproc->tk->base;
    copy_fds(curproc, c);
    tf = *curproc->tf;
    if (curproc->back_soon)
        tf.sr &= ~SR_TRACE;             /* that is the parent's: back_soon() */
    tf.d[0] = 0;                     /* child sees 0 */
    proc_setup_frame(c, &tf);
    c->ctx.usp = get_usp();
    if (fpu_present)
        kmemcpy(c->ctx.fpu, curproc->ctx.fpu, sizeof(c->ctx.fpu));
    *err = 0;
    return c;
}

long p_fork(void)
{
    long err;
    struct proc *c;

    if (curproc->tk->users > 1)     /* the others need that memory at the same time */
        return EACCDN;
    c = clone_proc(&err);
    if (!c)
        return err;
    err = mem_fork_copy(curproc, c);
    if (err < 0) {
        close_all_fds(c, 0);
        mem_release_all(c);
        proc_free(c);
        return err;
    }
    c->state = S_STOP;
    make_ready(c);
    return c->pid;
}

long p_vfork(void)
{
    long err;
    short i;
    struct proc *c = clone_proc(&err);
    ushort sr;

    if (!c)
        return err;
    for (i = 0; i < curproc->tk->nmem; i++) {
        if (mem_attach(c, curproc->tk->mem[i].reg) < 0) {
            close_all_fds(c, 0);
            mem_release_all(c);
            proc_free(c);
            return ENSMEM;
        }
    }
    kdebug(3, "Pvfork: pid %d runs in pid %d's memory (%d regions)",
           c->pid, curproc->pid, c->tk->nmem);
    sr = spl7();
    c->vfork_parent = curproc;
    curproc->vfork_child = c;
    make_ready(c);
    while (curproc->vfork_child == c)
        sleep(&curproc->vfork_child, S_IOWAIT);
    spl(sr);
    return c->pid;
}

/* ---------- simple queries ---------- */

long p_getpid(void)  { return curproc->tgid; }
long p_getppid(void) { return curproc->leader ? curproc->leader->ppid : curproc->ppid; }
long p_getpgrp(void) { return curproc->pgrp; }
long p_getuid(void)  { return curproc->uid; }
long p_getgid(void)  { return curproc->gid; }
long p_geteuid(void) { return curproc->euid; }
long p_getegid(void) { return curproc->egid; }

long p_setuid(short id)
{
    if (curproc->euid != 0 && id != curproc->uid)
        return EACCDN;
    curproc->uid = curproc->euid = id;
    return id;
}

long p_setgid(short id)
{
    if (curproc->euid != 0 && id != curproc->gid)
        return EACCDN;
    curproc->gid = curproc->egid = id;
    return id;
}

long p_setpgrp(short pid, short grp)
{
    struct proc *p = pid ? pid2proc(pid) : curproc;

    if (!p)
        return EFILNF;
    if (p != curproc && p->ppid != curproc->pid)
        return EACCDN;
    if (grp < 0)
        return p->pgrp;
    p->pgrp = grp ? grp : p->pid;
    return p->pgrp;
}

static long do_nice(struct proc *p, short delta)
{
    short n = p->nice + delta;
    if (n < -20) n = -20;
    if (n > 20) n = 20;
    p->nice = n;
    return -n & 0xffff;         /* the priority, as MiNT: more is more urgent */
}

long p_nice(short delta)
{
    return do_nice(curproc, delta);
}

long p_renice(short pid, short delta)
{
    struct proc *p = pid ? pid2proc(pid) : curproc;
    if (!p)
        return EFILNF;
    return do_nice(p, delta);
}

long p_usrval(long v)
{
    long old = curproc->usrval;
    if (v != -1L)
        curproc->usrval = v;
    return old;
}

long p_domain(short d)
{
    short old = curproc->domain;
    if (d >= 0)
        curproc->domain = d;
    return old;
}

long p_umask(short m)
{
    short old = curproc->tk->umask;
    curproc->tk->umask = m & 0777;
    return old;
}

long p_rusage(long *r)
{
    if (!r)
        return ERANGE;
    r[0] = TICKS2MS(curproc->systime);
    r[1] = TICKS2MS(curproc->usrtime);
    r[2] = TICKS2MS(curproc->chsys);
    r[3] = TICKS2MS(curproc->chusr);
    r[4] = curproc->tk->memused;
    r[5] = r[6] = r[7] = 0;
    return E_OK;
}

long p_setlimit(short lim, long val)
{
    long *l, old;
    switch (lim) {
    case 1: l = &curproc->lim_cpu; break;
    case 2: l = &curproc->tk->lim_mem; break;
    case 3: l = &curproc->tk->lim_data; break;
    default: return EINVFN;
    }
    old = *l;
    if (val >= 0)
        *l = val;
    return old;
}

long s_ysconf(short n)
{
    switch (n) {
    case -1: return 4;
    case 0:  return 0x7fffffffL;   /* memory regions per process: no limit */
    case 1:  return 126;           /* Pexec command line length    */
    case 2:  return MAX_OPEN;      /* open files per process       */
    case 3:  return 0;             /* supplementary groups         */
    case 4:  return MAXPROC;               /* processes per user           */
    default: return EINVFN;
    }
}

long s_alert(const char *msg)
{
    if (msg && !kalert(msg))
        kprintf("\r\nALERT: %s\r\n", msg);
    return E_OK;
}

/* ---------- Psemaphore ---------- */

#define NSEM 32
/*
 * w: 0x1ff tells an AES where that is, which locks itself twice for each call.  As long
 * as nobody waits it does that without us: it sets the top bit of 'held' (bset, which
 * nothing can interrupt) and then the owner, and the other way round.
 */
static struct sem {
    long id;
    struct semwords {
        short owner;            /* its pid, or -1 */
        uchar held, spare;      /* 0x80 */
        short waiting;          /* how many */
    } w;
    short used;
} sems[NSEM];
#define MINE(s)     ((s)->w.held && (s)->w.owner == curproc->pid)

static struct sem *sem_find(long id)
{
    short i;
    for (i = 0; i < NSEM; i++)
        if (sems[i].used && sems[i].id == id)
            return &sems[i];
    return NULL;
}

/* The owner lets go: the process that has waited longest gets the
 * semaphore, there and then.  Waking everybody and letting them race for
 * it could leave one out for as long as the others kept coming back (four
 * programs polling the EmuTOS AES every 10 ms did that).  At spl7. */
static void sem_pass_on(struct sem *s)
{
    struct proc *p, *next = NULL;

    for (p = proclist; p; p = p->gnext)
        if (p->wchan == s && p->state == S_WAIT &&
            (!next || (long)(p->semturn - next->semturn) < 0))
            next = p;
    if (next) {
        s->w.owner = next->pid;
        s->w.held = 0x80;
        wakeup_proc(next);
    } else {
        s->w.owner = -1;
        s->w.held = 0;
    }
}

long p_semaphore(short mode, long id, long timeout)
{
    static ulong turn;
    struct sem *s;
    ushort sr = spl7();
    long r = E_OK;
    short i;

    switch (mode) {
    case 0:                                         /* create + own */
        if (sem_find(id)) { r = EACCDN; break; }
        for (i = 0; i < NSEM && sems[i].used; i++)
            ;
        if (i == NSEM) { r = ENSMEM; break; }
        sems[i].used = 1;
        sems[i].id = id;
        sems[i].w.owner = curproc->pid;
        sems[i].w.held = 0x80;
        sems[i].w.waiting = 0;
        break;
    case 1:                                         /* destroy */
        s = sem_find(id);
        if (!s) { r = ERANGE; break; }
        if (s->w.held && !MINE(s)) { r = EACCDN; break; }
        s->used = 0;
        s->w.held = 0;
        s->w.owner = -1;
        wakeup(s);
        break;
    case 2:                                         /* get */
        for (;;) {
            s = sem_find(id);
            if (!s) { r = ERANGE; break; }
            /* already ours: ERROR, not EACCDN (Compendium 2.113).  The
             * EmuTOS AES counts its nested locks by it */
            if (MINE(s)) { r = ERROR; break; }
            if (!s->w.held) {
                s->w.held = 0x80;
                s->w.owner = curproc->pid;
                r = E_OK;
                break;
            }
            if (timeout == 0) { r = EACCDN; break; }
            curproc->semturn = ++turn;
            s->w.waiting++;
            if (timeout < 0) {
                long e = sleep(s, S_WAIT);

                s->w.waiting--;
                if (s->used && s->id == id && MINE(s)) {
                    r = E_OK;                   /* sem_pass_on() */
                    break;
                }
                if (e == EINTR) {
                    /* run the handler, then try again: the MultiTOS AES does
                     * not check, and would go on without its semaphore */
                    r = sig_can_restart(curproc) ? sig_restart(curproc) : EINTR;
                    break;
                }
            } else {
                long e = sleep_timeout(s, MS2TICKS(timeout));

                s->w.waiting--;
                if (s->used && s->id == id && MINE(s)) {
                    r = E_OK;
                    break;
                }
                if (e == EINTR) {
                    r = EINTR; break;
                }
                if (curproc->timed_out) { r = EACCDN; break; }
            }
        }
        break;
    case 3:                                         /* release */
        s = sem_find(id);
        if (!s) { r = ERANGE; break; }
        if (!MINE(s)) {
            r = EACCDN;
            if (!s->w.held && s->w.waiting)     /* given back without us, just as somebody came */
                sem_pass_on(s);
            break;
        }
        sem_pass_on(s);
        break;
    default:
        r = EINVFN;
    }
    spl(sr);
    return r;
}

/* 0x1ff: where the words of a semaphore are */
long spr_semwords(long id)
{
    struct sem *s = sem_find(id);

    return s ? (long)&s->w : ERANGE;
}

void sem_release_all(struct proc *p)
{
    short i;
    ushort sr = spl7();
    for (i = 0; i < NSEM; i++) {
        if (sems[i].used && sems[i].w.held && sems[i].w.owner == p->pid) {
            sem_pass_on(&sems[i]);
        }
    }
    spl(sr);
}

/* ---------- Pmsg ---------- */

static struct msgslot *msgwait;

static void slot_unlink(struct msgslot *s)
{
    struct msgslot **pp;
    for (pp = &msgwait; *pp; pp = &(*pp)->next)
        if (*pp == s) {
            *pp = s->next;
            return;
        }
}

/* The slot stays valid, and in the list, while a signal handler runs in the
 * middle of the wait: it lives in struct proc then. */
void msg_cancel(struct proc *p)
{
    ushort sr = spl7();
    slot_unlink(&p->msg);
    p->msg_active = 0;
    spl(sr);
}

/* Wait until somebody has served our slot.  Called at spl7.
 *
 * A caught signal does not end the wait: the handler runs, then the call
 * goes on.  The MultiTOS AES depends on it.  Its clients wait here for the
 * answer to every AES call, without looking at the result, so a client
 * whose wait was cut short went on while the AES still worked for it. */
static long msg_wait(struct msgslot *me, long *msg)
{
    struct proc *p = curproc;

    while (!me->done) {
        if (sleep(me, S_WAIT) == EINTR && !me->done) {
            if (me == &p->msg && sig_can_restart(p)) {
                p->msg_active = 1;
                p->msg_depth = p->sigdepth;
                return sig_restart(p);
            }
            slot_unlink(me);
            return EINTR;
        }
    }
    if (!me->writer) {              /* a read, or a mode 2 write answered */
        msg[0] = me->m1;
        msg[1] = me->m2;
        ((short *)msg)[4] = me->pid;
    }
    return E_OK;
}

#define REPLY_MBOX(p) ((long)(0xffff0000UL | (ushort)(p)->pid))

/* then_read (Pmsg mode 2): write, then read the reply from our own reply
 * mailbox.  There must be no moment at which the message has been taken
 * but we are not yet waiting for the reply: the MultiTOS AES answers at
 * once with a non-blocking write, and the reply would be lost.  So the
 * reader that takes the message turns our slot into the read itself, or,
 * if a reader was waiting already, we go on to the read without leaving
 * spl7.  Called at spl7. */
static long msg_xfer(short writing, long mbox, long *msg, short nowait,
                     short then_read)
{
    struct proc *p = curproc;
    struct msgslot *s, *me, tmp;

again:
    for (s = msgwait; s; s = s->next) {
        if (s->mbox == mbox && s->writer != writing && !s->done) {
            if (writing) {
                s->m1 = msg[0];
                s->m2 = msg[1];
                s->pid = p->pid;
            } else {
                msg[0] = s->m1;
                msg[1] = s->m2;
                ((short *)msg)[4] = s->pid;
                if (s->then_read) {
                    s->then_read = 0;
                    s->writer = 0;
                    s->mbox = REPLY_MBOX(s->p);
                    return E_OK;        /* it sleeps on, now as a reader */
                }
            }
            s->done = 1;
            slot_unlink(s);
            wakeup(s);
            if (writing && then_read) {
                writing = 0;
                then_read = 0;
                nowait = 0;
                mbox = REPLY_MBOX(p);
                goto again;
            }
            return E_OK;
        }
    }
    if (nowait)
        return -1L;
    /* the slot in struct proc is taken if this is a Pmsg in a handler that
     * interrupted another Pmsg */
    me = p->msg_active ? &tmp : &p->msg;
    me->mbox = mbox;
    me->writer = writing;
    me->done = 0;
    me->p = p;
    me->then_read = then_read;
    if (writing) {
        me->m1 = msg[0];
        me->m2 = msg[1];
        me->pid = p->pid;
    }
    me->next = msgwait;
    msgwait = me;
    return msg_wait(me, msg);
}

long p_msg(short mode, long mbox, long *msg)
{
    struct proc *p = curproc;
    short nowait = (mode & 0x8000) != 0;
    long r;
    ushort sr;

    if (!msg)
        return ERANGE;
    sr = spl7();
    if (p->msg_active && p->sigdepth <= p->msg_depth) {
        /* no longer in the handler that interrupted a wait */
        if (mode == p->msg_mode && mbox == p->msg_mbox && msg == p->msg_buf) {
            p->msg_active = 0;
            r = msg_wait(&p->msg, msg);     /* the same call again: go on */
            spl(sr);
            return r;
        }
        msg_cancel(p);                      /* it jumped out of the call */
    }
    if (!p->msg_active) {
        p->msg_mode = mode;
        p->msg_mbox = mbox;
        p->msg_buf = msg;
    }
    switch (mode & 0x7fff) {
    case 0:
        r = msg_xfer(0, mbox, msg, nowait, 0);
        break;
    case 1:
        r = msg_xfer(1, mbox, msg, nowait, 0);
        break;
    case 2:
        r = msg_xfer(1, mbox, msg, nowait, 1);
        break;
    default:
        r = EINVFN;
    }
    spl(sr);
    return r;
}

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Frank C. Bullen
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
long sysconf_maxproc = MAXPROC;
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

    if (!p)
        panic("no memory for process 0");
    p->pid = 0;
    p->state = S_RUN;
    p->kstack = (ulong *)boot_stack;
    p->systop = (ulong)boot_stack + 8192;
    p->syslo = p->systop - SYSSTACK_SIZE;
    p->sysbusy = 1;               /* always in the kernel, on boot_stack */
    p->base = kbase;
    p->curdrv = boot_drive;
    p->umask = 0;
    p->midiin = p->midiout = 3;
    kstrcpy(p->name, "SPRINT");
    for (i = 0; i < NSIG; i++)
        p->sa[i].handler = SIG_DFL;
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
        if (++lastpid >= 1000)
            lastpid = 1;
        for (q = proclist; q; q = q->gnext)
            if (q->pid == lastpid || q->pgrp == lastpid)
                break;
        if (!q)
            return lastpid;
    }
}

struct proc *proc_new(void)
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
    if (!p->kstack) {
        kfree(p);
        return NULL;
    }
    for (i = 0; i < NSIG; i++)
        p->sa[i].handler = SIG_DFL;
    p->state = S_STOP;            /* not runnable until set up */
    p->midiin = p->midiout = 3;
    p->start_tick = ticks;
    sr = spl7();
    p->pid = new_pid();
    p->gnext = proclist;
    proclist = p;
    nprocs++;
    spl(sr);
    return p;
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
    p->umask = parent->umask;
    p->domain = parent->domain;
    p->curdrv = parent->curdrv;
    p->logbase = parent == curproc ? V_BAS_AD : parent->logbase;
    p->vs = parent->vs;
    if (p->vs && p->vs->tos)
        p->tosvs = p->vs;
    p->sigmask = parent->sigmask;
    p->lim_cpu = parent->lim_cpu;
    p->lim_mem = parent->lim_mem;
    p->lim_data = parent->lim_data;
    p->midiin = parent->midiin;
    p->midiout = parent->midiout;
    for (i = 0; i < NSIG; i++)
        p->sa[i] = parent->sa[i];
    for (i = 0; i < NDRIVES; i++)
        if (parent->cwd[i])
            p->cwd[i] = kstrdup(parent->cwd[i]);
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
    if (curproc->nmem)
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
                p->pid, p->name, (ulong)p->base,
                p->base ? (ulong)p->base->p_hitpa : 0UL,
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
    for (i = 0; i < NDRIVES; i++)
        kfree(p->cwd[i]);
    kfree(p->env_copy);
    kfree(p->mintview);
    kfree(p->mem);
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
        if (p != self && p->state == S_ZOMBIE && p->ppid == 0)
            proc_free(p);
    }
}

void do_exit(struct proc *p, long code)
{
    struct proc *q, *parent, *vforker = NULL;
    ushort sr;

    kdebug(2, "pid %d (%s) exits, code %ld", p->pid, p->name, code);
    /* never preempted from here on: once it is a zombie it is off the
     * run queue, and must still get to wake its parent */
    p->kpreempt = 0;
    if (p->tosvs)
        tos_exit(p);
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
        if (q->ppid == p->pid && q != p) {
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
    struct basepage *b = curproc->base;

    for (i = 0; i < curproc->nmem; i++)
        curproc->mem[i].reg->flags |= M_KEEP;
    if (b && keep > 0)
        m_shrink((ulong)b, keep);
    do_exit(curproc, (long)(ushort)code);
    return 0;
}

/* ---------- waiting ---------- */

static short wait_match(struct proc *c, short pid)
{
    if (c->ppid != curproc->pid || c->state == S_FREE)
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
    inherit(c, curproc);
    c->base = curproc->base;
    copy_fds(curproc, c);
    tf = *curproc->tf;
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
    struct proc *c = clone_proc(&err);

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
    for (i = 0; i < curproc->nmem; i++) {
        if (mem_attach(c, curproc->mem[i].reg) < 0) {
            close_all_fds(c, 0);
            mem_release_all(c);
            proc_free(c);
            return ENSMEM;
        }
    }
    kdebug(3, "Pvfork: pid %d runs in pid %d's memory (%d regions)",
           c->pid, curproc->pid, c->nmem);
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

long p_getpid(void)  { return curproc->pid; }
long p_getppid(void) { return curproc->ppid; }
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
    return n;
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
    short old = curproc->umask;
    curproc->umask = m & 0777;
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
    r[4] = curproc->memused;
    r[5] = r[6] = r[7] = 0;
    return E_OK;
}

long p_setlimit(short lim, long val)
{
    long *l, old;
    switch (lim) {
    case 1: l = &curproc->lim_cpu; break;
    case 2: l = &curproc->lim_mem; break;
    case 3: l = &curproc->lim_data; break;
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
    case 4:  return MAXPROC;       /* processes per user           */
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
static struct sem {
    long id;
    struct proc *owner;
    short used;
} sems[NSEM];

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
    s->owner = next;
    if (next)
        wakeup_proc(next);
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
        sems[i].owner = curproc;
        break;
    case 1:                                         /* destroy */
        s = sem_find(id);
        if (!s) { r = ERANGE; break; }
        if (s->owner && s->owner != curproc) { r = EACCDN; break; }
        s->used = 0;
        s->owner = NULL;
        wakeup(s);
        break;
    case 2:                                         /* get */
        for (;;) {
            s = sem_find(id);
            if (!s) { r = ERANGE; break; }
            /* already ours: ERROR, not EACCDN (Compendium 2.113).  The
             * EmuTOS AES counts its nested locks by it */
            if (s->owner == curproc) { r = ERROR; break; }
            if (!s->owner) {
                s->owner = curproc;
                r = E_OK;
                break;
            }
            if (timeout == 0) { r = EACCDN; break; }
            curproc->semturn = ++turn;
            if (timeout < 0) {
                long e = sleep(s, S_WAIT);
                if (s->used && s->id == id && s->owner == curproc) {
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
                if (s->used && s->id == id && s->owner == curproc) {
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
        if (s->owner != curproc) { r = EACCDN; break; }
        sem_pass_on(s);
        break;
    default:
        r = EINVFN;
    }
    spl(sr);
    return r;
}

void sem_release_all(struct proc *p)
{
    short i;
    ushort sr = spl7();
    for (i = 0; i < NSEM; i++) {
        if (sems[i].used && sems[i].owner == p) {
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

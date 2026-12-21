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
 * rte's using the frame *tf.
 */
void proc_setup_frame(struct proc *p, struct tframe *tf)
{
    char *top = (char *)p->kstack + KSTACK_SIZE;
    short tfsize = (short)(TF_SIZE_BYTES + (cpu_level ? 2 : 0));
    char *sp = top - tfsize - 16;    /* a little headroom */
    extern void fork_trampoline(void);

    sp = (char *)((ulong)sp & ~3UL);
    kmemcpy(sp, tf, tfsize);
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
static void reap_orphans(struct proc *self)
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
    struct proc *q, *parent;
    ushort sr;

    kdebug(2, "pid %d (%s) exits, code %ld", p->pid, p->name, code);
    /* never preempted from here on: once it is a zombie it is off the
     * run queue, and must still get to wake its parent */
    p->kpreempt = 0;
    close_all_fds(p, 0);
    xfs_proc_gone(p);
    sem_release_all(p);
    mem_release_all(p);

    sr = spl7();
    /* a Pvfork parent is waiting for us to exec or exit */
    for (q = proclist; q; q = q->gnext) {
        if (q->vfork_child == p) {
            q->vfork_child = NULL;
            wakeup(&q->vfork_child);
        }
    }
    p->vfork_parent = NULL;
    /* orphans go to init (or pid 0, which reaps them) */
    for (q = proclist; q; q = q->gnext) {
        if (q->ppid == p->pid && q != p) {
            q->ppid = initproc && initproc != p ? initproc->pid : 0;
            if (q->state == S_ZOMBIE)
                wakeup(pid2proc(q->ppid));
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
        post_sig(parent, SIGCHLD);
        wakeup(parent);
    }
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
    kprintf("\r\nALERT: %s\r\n", msg ? msg : "");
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

long p_semaphore(short mode, long id, long timeout)
{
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
            if (s->owner == curproc) { r = EACCDN; break; }
            if (!s->owner) {
                s->owner = curproc;
                r = E_OK;
                break;
            }
            if (timeout == 0) { r = EACCDN; break; }
            if (timeout < 0) {
                if (sleep(s, S_WAIT) == EINTR) { r = EINTR; break; }
            } else {
                if (sleep_timeout(s, MS2TICKS(timeout)) == EINTR) {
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
        s->owner = NULL;
        wakeup(s);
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
            sems[i].owner = NULL;
            wakeup(&sems[i]);
        }
    }
    spl(sr);
}

/* ---------- Pmsg ---------- */

struct msgslot {
    struct msgslot *next;
    long mbox;
    short writer;
    short done;
    struct proc *p;
    long m1, m2;
    short pid;
};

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

static long msg_xfer(short writing, long mbox, long *msg, short nowait)
{
    struct msgslot *s, me;
    ushort sr = spl7();

    for (s = msgwait; s; s = s->next) {
        if (s->mbox == mbox && s->writer != writing && !s->done) {
            if (writing) {
                s->m1 = msg[0];
                s->m2 = msg[1];
                s->pid = curproc->pid;
            } else {
                msg[0] = s->m1;
                msg[1] = s->m2;
                ((short *)msg)[4] = s->pid;
            }
            s->done = 1;
            slot_unlink(s);
            wakeup(s);
            spl(sr);
            return E_OK;
        }
    }
    if (nowait) {
        spl(sr);
        return -1L;
    }
    me.mbox = mbox;
    me.writer = writing;
    me.done = 0;
    me.p = curproc;
    if (writing) {
        me.m1 = msg[0];
        me.m2 = msg[1];
        me.pid = curproc->pid;
    }
    me.next = msgwait;
    msgwait = &me;
    while (!me.done) {
        if (sleep(&me, S_WAIT) == EINTR && !me.done) {
            slot_unlink(&me);
            spl(sr);
            return EINTR;
        }
    }
    spl(sr);
    if (!writing) {
        msg[0] = me.m1;
        msg[1] = me.m2;
        ((short *)msg)[4] = me.pid;
    }
    return E_OK;
}

long p_msg(short mode, long mbox, long *msg)
{
    short nowait = (mode & 0x8000) != 0;
    long r;

    if (!msg)
        return ERANGE;
    switch (mode & 0x7fff) {
    case 0:
        return msg_xfer(0, mbox, msg, nowait);
    case 1:
        return msg_xfer(1, mbox, msg, nowait);
    case 2:
        r = msg_xfer(1, mbox, msg, nowait);
        if (r < 0)
            return r;
        return msg_xfer(0, 0xffff0000L | (ushort)curproc->pid, msg, 0);
    default:
        return EINVFN;
    }
}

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
 * sched.c - scheduler, sleep/wakeup, the 200 Hz tick.
 *
 * Round robin over one ready queue.  A process's time slice is
 * SLICES ticks (MINT.CNF, default 2 = 10 ms) adjusted by its nice
 * value.  Processes woken from sleep with nice <= 0 go to the front of
 * the queue, which keeps GEM applications responsive; those whose
 * timeout ran out wait for their turn at the back.
 *
 * Preemption happens in the Timer C tick when the slice is used up and
 * the interrupted code is user mode, or kernel code that is not inside
 * ROM and not at raised IPL (see lock.c for the re-entrancy model).
 * Otherwise need_resched is set and the switch happens at the next
 * kernel exit to user mode: programs in supervisor mode are never
 * switched out unless they block or yield (see kernel_exit).
 */

#include "sprint.h"

struct proc *curproc;
volatile ulong ticks;
ulong idle_ticks;
short need_resched;
/* Preempting kernel code: only inside the system calls marked P in
 * dos.c (Fread, Fwrite, Fselect, Pexec), and never in ROM code, driver
 * code or spl7 sections.  PREEMPT_KERNEL=NO turns it off. */
short kernel_preempt = 1;
short slices_base = 2;
void *select_chan = &select_chan;

static struct proc *rq_head, *rq_tail;
static short idling;
static short ntimeouts;
static short keytick;
static short vectick;
extern void trap1_entry(void), trap13_entry(void), trap14_entry(void);
short vectors_lost;
ulong nswitches;                /* U:\KERN\sched */

/* Load average as Linux keeps it: runnable processes sampled every five
 * seconds, decayed over 1, 5 and 15 minutes, fixed point with 11 bits. */
#define FSHIFT 11
#define FIXED_1 (1L << FSHIFT)
ulong loadavg_fp[3];
static short loadtick;

static void calc_load(void)
{
    static const long exps[3] = { 1884, 2014, 2037 };   /* e^(-5/60..) */
    struct proc *p;
    long active = 0;
    short i;

    for (p = proclist; p; p = p->gnext)
        if (p->pid != 0 && (p->state == S_RUN || p->state == S_READY) &&
            !(p == curproc && idling))
            active++;
    active <<= FSHIFT;
    for (i = 0; i < 3; i++)
        loadavg_fp[i] = (loadavg_fp[i] * exps[i] +
                         active * (FIXED_1 - exps[i])) >> FSHIFT;
}             /* bit 0 trap #1, 1 trap #13, 2 trap #14 */

static void vs_load(struct vscreen *v);

static void rq_append(struct proc *p)
{
    p->ready_at = ticks;
    p->qnext = NULL;
    if (rq_tail)
        rq_tail->qnext = p;
    else
        rq_head = p;
    rq_tail = p;
}

static void rq_push(struct proc *p)
{
    p->ready_at = ticks;
    p->qnext = rq_head;
    rq_head = p;
    if (!rq_tail)
        rq_tail = p;
}

static struct proc *rq_pop(void)
{
    struct proc *p = rq_head;
    if (p) {
        rq_head = p->qnext;
        if (!rq_head)
            rq_tail = NULL;
        p->qnext = NULL;
    }
    return p;
}

static void rq_remove(struct proc *p)
{
    struct proc **pp = &rq_head, *prev = NULL;

    while (*pp) {
        if (*pp == p) {
            *pp = p->qnext;
            if (rq_tail == p)
                rq_tail = prev;
            p->qnext = NULL;
            return;
        }
        prev = *pp;
        pp = &(*pp)->qnext;
    }
}

/*
 * Whoever is woken goes to the front of the queue (make_ready()).  Programs
 * that keep waking each other, by handing on the lock of the AES for example,
 * would leave out all behind them for as long as they go on.  So every 20 ms
 * the one that has waited longest has its turn, if that is 100 ms or more.
 * At spl7.
 */
#define RQ_LOOK  4      /* ticks */
#define RQ_LONG  20

static struct proc *rq_longest(void)
{
    static ulong looked;
    struct proc *p, *q;

    if (!rq_head || ticks - looked < RQ_LOOK)
        return NULL;
    looked = ticks;
    for (p = q = rq_head; p; p = p->qnext)
        if ((long)(p->ready_at - q->ready_at) < 0)
            q = p;
    if (ticks - q->ready_at < RQ_LONG)
        return NULL;
    rq_remove(q);
    return q;
}

void sched_init(void)
{
    rq_head = rq_tail = NULL;
}

/* The programs of the workspace that is shown come first: they get four times
 * as long at a time as those of the others, and only they go to the front of
 * the queue when something wakes them.  The others are not forgotten: see
 * rq_longest(). */
static short is_hidden(struct proc *p)
{
    return screens && p->vs && p->vs != vs_front;
}

static short slice_for(struct proc *p)
{
    short s = slices_base - p->nice / 5;

    if (screens)
        s = is_hidden(p) ? s / 2 : s * 2;
    if (s < 1)
        s = 1;
    if (s > slices_base * 4)
        s = slices_base * 4;
    return s;
}

/*
 * How much of the current 5 ms tick has gone, in 1/192ths: MFP Timer C
 * counts down from 192.  A tick that is due but not yet handled counts
 * in full.  Call at spl7.
 *
 * Slices are counted in whole ticks, so a process that is started in
 * mid-tick (after an AES that polled and yielded, say) gets less than its
 * slice; and with a steady order of processes it is always the same one.
 * schedule() adds up what each process missed in p->lost and gives it a
 * tick more when that comes to a whole one.
 */
#define TICK_PARTS 192

static short tick_gone(void)
{
    short due = *(volatile uchar *)0xfffffa0dL & 0x20;  /* IPRB, Timer C */
    short left = *(volatile uchar *)0xfffffa23L;        /* TCDR */
    short gone = (left >= 1 && left <= TICK_PARTS) ? TICK_PARTS - left : 0;

    return due ? gone + TICK_PARTS : gone;
}

void make_ready(struct proc *p)
{
    ushort sr = spl7();
    if (p->state != S_READY && p->state != S_RUN) {
        p->state = S_READY;
        /* Woken by an event (input, a pipe, a child) and not niced: to
         * the front, for snappy interaction.  Woken because a timeout ran
         * out (a program polling with Fselect or evnt_multi timers): to
         * the back, so pollers cannot crowd out work that is waiting. */
        if (p->nice <= 0 && !p->timed_out && !is_hidden(p))
            rq_push(p);
        else
            rq_append(p);
        /* A process that only wanted to wait for a while does not cut the
         * running one's slice short either: with a few programs polling
         * the AES every 10 ms, one that had work to do got half the
         * processor (MiNT lets it finish its slice, too). */
        if (p != curproc && !p->timed_out && (!is_hidden(p) || idling || is_hidden(curproc)))
            need_resched = 1;
    }
    spl(sr);
}

/* Remove a stopped/killed process from the run queue */
void sched_unready(struct proc *p)
{
    ushort sr = spl7();
    rq_remove(p);
    spl(sr);
}

void schedule(void)
{
    ushort sr = spl7();
    struct proc *old = curproc, *new;

    need_resched = 0;
    if (old->state == S_RUN) {
        old->state = S_READY;
        rq_append(old);
    } else {
        old->lost = 0;                  /* gave up its turn: nothing owed */
    }
    for (;;) {
        new = rq_longest();
        if (!new)
            new = rq_pop();
        if (new)
            break;
        /* nothing to run: wait for an interrupt */
        idling = 1;
        __asm__ volatile ("stop #0x2000" ::: "memory");
        spl7();
        idling = 0;
    }
    new->state = S_RUN;
    new->slice = slice_for(new);
    new->lost += tick_gone();
    if (new->lost >= TICK_PARTS) {
        new->lost -= TICK_PARTS;
        new->slice++;
    }
    if (new != old) {
        nswitches++;
        curproc = new;
        if (p_run && new->base)
            *p_run = new->base;
        if (screens) {
            old->logbase = V_BAS_AD;
            if (new->vs && new->vs != vs_now)
                vs_load(new->vs);
            if (new->logbase)
                V_BAS_AD = new->logbase;
        }
        switch_to(old, new);
        /* we are 'old' again, resumed by someone else's schedule() */
        if (curproc->nmem) {
            ushort cur = getsr();
            spl(cur & ~SR_IPLMASK);
            mem_swap_in(curproc);
            spl(cur);
        }
    }
    spl(sr);
}

/* Must be entered at spl7 if the caller checked a condition first, so
 * a wakeup between the check and the sleep is not lost. */
long sleep(void *chan, short state)
{
    short depth;
    ushort sr = spl7();

    if ((state == S_WAIT) && sig_deliverable(curproc)) {
        spl(sr);
        return EINTR;
    }
    curproc->wchan = chan;
    curproc->state = state;
    curproc->wakeval = 0;
    if (!curproc->tmo_when)
        curproc->timed_out = 0;         /* only this sleep's timeout counts */
    depth = klock_release_all();
    schedule();
    spl(sr);
    klock_reacquire(depth);
    return curproc->wakeval;
}

long sleep_timeout(void *chan, long tmo)
{
    long r;
    ushort sr = spl7();

    curproc->tmo_when = ticks + (tmo > 0 ? tmo : 1);
    curproc->timed_out = 0;
    ntimeouts++;
    r = sleep(chan, S_WAIT);
    if (curproc->tmo_when) {
        curproc->tmo_when = 0;
        ntimeouts--;
    }
    spl(sr);
    return r;
}

/* Let the others run for a tick.  Signals wait (a shell gets one for each
 * background program that ends): this is never for long. */
void pause_tick(void)
{
    ushort sr = spl7();

    curproc->tmo_when = ticks + 1;
    curproc->timed_out = 0;
    ntimeouts++;
    sleep(&proclist, S_IOWAIT);
    if (curproc->tmo_when) {
        curproc->tmo_when = 0;
        ntimeouts--;
    }
    spl(sr);
}

void wakeup_proc(struct proc *p)
{
    ushort sr = spl7();
    if (p->state == S_WAIT || p->state == S_IOWAIT) {
        p->wchan = NULL;
        make_ready(p);
    }
    spl(sr);
}

void wakeup_val(void *chan, long val)
{
    struct proc *p;
    ushort sr = spl7();

    for (p = proclist; p; p = p->gnext) {
        if (p->wchan == chan && (p->state == S_WAIT || p->state == S_IOWAIT)) {
            p->wakeval = val;
            p->wchan = NULL;
            make_ready(p);
        }
    }
    spl(sr);
}

void wakeup(void *chan)
{
    wakeup_val(chan, 0);
}

/* Something an Fselect may be waiting on changed (key: a pipe's FIFO,
 * NULL: anything).  Only processes selecting on it are woken - waking
 * every selecting process made each GUI program spin round its event
 * loop on every byte through any pipe. */
void select_wake(void *key)
{
    struct proc *p;
    ushort sr = spl7();

    for (p = proclist; p; p = p->gnext) {
        short i, hit;
        if (!p->selecting)
            continue;
        hit = !key || p->selall;
        for (i = 0; !hit && i < p->nselkey; i++)
            hit = p->selkey[i] == key;
        if (!hit)
            continue;
        p->sel_woken = 1;
        if (p->state == S_WAIT && p->wchan == select_chan) {
            p->wchan = NULL;
            make_ready(p);
        }
    }
    spl(sr);
}

/* ---------- waiting without polling ----------
 *
 * For an AES whose programs all wait for each other, for the mouse, the
 * keyboard and timers (the EmuTOS AES).  On MiNT each of them has to look
 * 100 times a second whether something has happened.
 *
 * SPR_SLEEP returns when one of these is so, or after ms milliseconds:
 *  - *own is not 0: somebody has work for this very process (SPR_WAKE)
 *  - *shared is not 0: something for whoever comes first, set by an
 *    interrupt (the AES's queue of mouse and timer events)
 *  - keys >= 0, and a key is waiting or the shift keys are not as in keys
 *  - a process has ended; its parent, if that waits here, is always told
 * For the last three one of the waiting processes is woken, not all.  The
 * clock interrupt looks at them, so interrupt code need not know of us.
 * All callers must name the same 'shared' (there is one AES). */
static char ev_chan;
static short ev_waiters;                /* processes in SPR_SLEEP           */
static volatile short *ev_shared;
static short ev_keys = -1;
static short ev_ended;                  /* a process has ended              */
static ulong ev_given;                  /* tick somebody was sent to look   */

long spr_sleep(short *own, volatile short *shared, short keys, long ms)
{
    ushort sr = spl7();
    ulong end = ticks + MS2TICKS(ms);
    long r, e = 0;

    ev_given = 0;                       /* here we are: looking */
    for (;;) {
        long left = (long)(end - ticks);

        r = 0;
        if (own && *own)
            r |= SPR_EV_OWN;
        if (shared && *shared)
            r |= SPR_EV_SHARED;
        if (keys >= 0 && con_keyevent(keys))
            r |= SPR_EV_KEYS;
        if (ev_ended || curproc->evexit)
            r |= SPR_EV_EXIT;
        if (r || left <= 0 || e == EINTR)
            break;
        ev_shared = shared;
        ev_keys = keys;
        curproc->evown = own;
        ev_waiters++;
        e = sleep_timeout(&ev_chan, left);
        ev_waiters--;
    }
    ev_ended = 0;
    curproc->evexit = 0;
    spl(sr);
    return r;
}

long spr_wake(short *own)
{
    struct proc *p;
    ushort sr = spl7();

    *own = 1;
    for (p = proclist; p; p = p->gnext)
        if (p->wchan == &ev_chan && p->evown == own)
            wakeup_proc(p);
    spl(sr);
    return E_OK;
}

/* ---------- a screen for each process ----------
 *
 * The VDI and the BIOS draw to the address in _v_bas_ad, and how they do it
 * depends on variables of theirs: number of planes, bytes in a line, fonts...
 * The AES makes a struct vscreen for each of its workspaces.  Each process
 * belongs to one, which a child inherits, and has a _v_bas_ad of its own:
 * programs whose workspace is not on the monitor draw into memory.
 *
 * Which words of the TOS depend on the resolution is for the AES to say
 * (struct vtable).  They are exchanged when a process of another workspace
 * gets the processor.  That is never in the middle of a VDI call, as this is
 * supervisor code (can_preempt()).
 *
 * Interrupts are for the workspace that is shown, whoever is running: the
 * mouse pointer is drawn in the VBL interrupt (vbl_entry), and the mouse
 * moves within the limits of that screen (ikbd_entry). */
#define VEC_VBL  (*(void (**)(void))0x70)
#define VEC_IKBD (*(void (**)(void))0x118)
short screens;
struct vscreen *vs_now;         /* whose words are in the TOS's variables */
struct vscreen *vs_front;       /* on the monitor */
static struct vtable *vs_table;
ulong *vs_devtab;               /* the largest x and y: vs_table->devtab, or NULL */

/* at spl7 */
static void vs_load(struct vscreen *v)
{
    struct vtable *t = vs_table;
    struct vrange *r;
    ushort *a, *from = v->save, *to = vs_now->save;
    short i, n;

    if (t && from && to)
        for (r = t->r, i = t->n; --i >= 0; r++) {
            a = r->addr;
            n = r->words - 1;
            do {
                *to++ = *a;
                *a++ = *from++;
            } while (--n >= 0);
        }
    vs_now = v;
}

/* the VBL interrupt: what the TOS draws there, the mouse pointer, is for
 * the screen that is shown.  Returns what vs_vbl_out() has to put back. */
struct vscreen *vs_vbl_in(void)
{
    struct vscreen *v = vs_now;
    ushort sr;

    if (v == vs_front || !vs_table || !*vs_table->curflag)
        return NULL;
    sr = spl7();
    vs_load(vs_front);
    spl(sr);
    return v;
}

void vs_vbl_out(struct vscreen *v)
{
    ushort sr = spl7();

    vs_load(v);
    spl(sr);
}

/* 0x1f4: op VS_TABLE:  which words to exchange (NULL: none)
 *           VS_USE:    the caller belongs to this one from now on
 *           VS_FRONT:  this one is shown; NULL: the end of all of them
 *           VS_FORGET: it goes
 *           VS_NOW:    returns the address of the pointer to the current one
 *           VS_ROMMEM: arg not NULL: until it is called with NULL, what the
 *                      caller allocates belongs to the system.  The VDI of the
 *                      ROM chains its virtual workstations through memory that
 *                      it allocates as the program that opens them; it must
 *                      not go before the workstation is closed, even if the
 *                      program does.  Anybody may free it. */
long spr_vscreen(short op, void *arg)
{
    static short hooked;
    struct vscreen *v = arg;
    struct proc *p;
    ushort sr = spl7();
    long r = E_OK;

    switch (op) {
    case VS_TABLE:
        vs_table = arg;
        vs_devtab = vs_table ? vs_table->devtab : NULL;
        break;
    case VS_USE:
        if (!screens) {
            r = EIMBA;
            break;
        }
        if (v != vs_now)
            vs_load(v);
        curproc->vs = v;
        V_BAS_AD = v->base;
        break;
    case VS_FRONT:
        if (!v) {
            if (screens && vs_now != vs_front)
                vs_load(vs_front);
            screens = 0;
            vs_table = NULL;
            vs_devtab = NULL;
            break;
        }
        if (!screens) {
            for (p = proclist; p; p = p->gnext) {
                p->logbase = V_BAS_AD;
                p->vs = v;
            }
            vs_now = v;
        }
        if (!hooked) {
            old_vbl = VEC_VBL;
            VEC_VBL = vbl_entry;
            old_ikbd = VEC_IKBD;
            VEC_IKBD = ikbd_entry;
            hooked = 1;
        }
        vs_front = v;
        screens = 1;
        break;
    case VS_FORGET:
        if (vs_now == v)
            vs_load(vs_front);
        for (p = proclist; p; p = p->gnext)
            if (p->vs == v) {
                p->vs = vs_front;
                p->logbase = vs_front->base;
            }
        break;
    case VS_NOW:
        r = (long)&vs_now;
        break;
    case VS_ROMMEM:
        curproc->rommem = arg != NULL;
        break;
    default:
        r = EIMBA;
    }
    spl(sr);
    return r;
}

/* Supervisor code is never interrupted (can_preempt()), so a program that
 * makes one AES call after the other, each of them long, would keep the
 * processor for as long as it does not wait.  The AES looks at this word
 * at the end of each call, when it holds nothing any more, and calls Syield()
 * if it is not 0. */
long spr_resched(void)
{
    return (long)&need_resched;
}

/* A process has become a zombie. */
void spr_exited(struct proc *parent)
{
    ushort sr = spl7();

    ev_ended = 1;                       /* the clock interrupt sends somebody */
    if (parent) {
        parent->evexit = 1;
        if (parent->wchan == &ev_chan)
            wakeup_proc(parent);
    }
    spl(sr);
}

/* From the clock interrupt: something to look at?  Send the one that has
 * been in the list longest; another if it does not turn up in 20 ms. */
static void ev_check(void)
{
    struct proc *p, *q = NULL;

    if (ev_given && ticks - ev_given < 4)
        return;
    if (!ev_ended && !(ev_shared && *ev_shared) &&
        !(ev_keys >= 0 && con_keyevent(ev_keys)))
        return;
    for (p = proclist; p; p = p->gnext)
        if (p->wchan == &ev_chan && p->state == S_WAIT)
            q = p;
    if (q) {
        ev_given = ticks | 1;
        wakeup_proc(q);
    }
}

long s_yield(void)
{
    curproc->lost = 0;
    schedule();
    return 0;
}

static short can_preempt(struct tframe *tf)
{
    if (!kernel_ready || idling || !curproc)
        return 0;
    if (curproc->in_rom || rom_depth)
        return 0;
    /* User code normally runs at IPL 3 on the ST: TOS's HBL handler
     * raises the IPL of whatever it interrupts to 3 so the HBL does not
     * fire on every line.  So the IPL only says something in kernel code. */
    if (!(tf->sr & SR_SUPER))
        return 1;
    if ((tf->sr & SR_IPLMASK) > 0x0300)
        return 0;                       /* interrupt code */
    /* a system call made from supervisor mode is not interrupted either:
     * the caller may be on a shared stack (see kernel_exit) */
    return kernel_preempt && curproc->kpreempt && curproc->tf &&
           !(curproc->tf->sr & SR_SUPER);
}

void preempt_check(struct tframe *tf)
{
    if (need_resched && can_preempt(tf))
        schedule();
}

/* Called from timerc_entry at IPL 6, after the ROM Timer C handler. */
void timer_tick(struct tframe *tf)
{
    struct proc *p;

    ticks++;
    if (!curproc)
        return;

    if (debug_level >= 3)
        frame_check(curproc, tf);

    if (idling)
        idle_ticks++;
    if (!idling) {
        if (tf->sr & SR_SUPER)
            curproc->systime++;
        else
            curproc->usrtime++;
        if (curproc->lim_cpu &&
            TICKS2MS(curproc->systime + curproc->usrtime) > (ulong)curproc->lim_cpu)
            post_sig(curproc, SIGXCPU);
    }

    /* timeouts and alarms: cheap scan, MAXPROC is small */
    for (p = proclist; p; p = p->gnext) {
        if (ntimeouts && p->tmo_when && (long)(ticks - p->tmo_when) >= 0) {
            p->tmo_when = 0;
            p->timed_out = 1;
            ntimeouts--;
            wakeup_proc(p);
        }
        if (p->alarm && (long)(ticks - p->alarm) >= 0) {
            p->alarm = 0;
            post_sig(p, SIGALRM);
        }
    }

    if (ev_waiters)
        ev_check();

    if (++loadtick >= 5 * HZ) {
        loadtick = 0;
        calc_load();
    }

    /* once a second: is anybody taking our trap vectors away? */
    if (++vectick >= HZ) {
        vectick = 0;
        if (*(void **)0x84 != (void *)trap1_entry)  vectors_lost |= 1;
        if (*(void **)0xb4 != (void *)trap13_entry) vectors_lost |= 2;
        if (*(void **)0xb8 != (void *)trap14_entry) vectors_lost |= 4;
    }

    if (++keytick >= 4) {           /* 50 Hz is plenty for ^C */
        keytick = 0;
        con_checkkeys();
    }

    if (!idling && curproc->state == S_RUN && --curproc->slice <= 0)
        need_resched = 1;

    preempt_check(tf);

    /* a signal may be waiting for a CPU bound user process */
    if (!(tf->sr & SR_SUPER) && curproc->sigpending &&
        sig_deliverable(curproc)) {
        /* We interrupted user code and the ROM handler has already
         * acknowledged the MFP, so it is safe to drop to IPL 0 here:
         * the default action may terminate the process, which closes
         * files through the ROM and needs interrupts (and _hz_200). */
        spl(SR_SUPER);
        check_sigs(tf);
    }
}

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
 * sched.c - scheduler, sleep/wakeup, the 200 Hz tick.
 *
 * Round robin over one ready queue (but see rank()).  A process's time slice is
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
short sched_words[3] = { 0, WORDS_MAGIC, 0 };
/* Preempting kernel code: only inside the system calls marked P in
 * dos.c (Fread, Fwrite, Fselect, Pexec), and never in ROM code, driver
 * code or spl7 sections.  PREEMPT_KERNEL=NO turns it off. */
short kernel_preempt = 1;
short slices_base = 2;
void *select_chan = &select_chan;

struct proc *rq_head;                   /* for timerc_entry, too */
static struct proc *rq_tail;
short idling;
ulong cpu0_user, cpu0_sys;               /* ticks */
static short ntimeouts;
/* when the clock has to look at the timeouts and alarms again: not at each tick */
short due_any;                          /* these are for timerc_entry, too */
ulong due_at;

void timeout_due(ulong when)
{
    if (!due_any || (long)(when - due_at) < 0)
        due_at = when;
    due_any = 1;
}
extern void trap1_entry(void), trap13_entry(void), trap14_entry(void);
short vectors_lost;
ulong nswitches;                /* U:\KERN\sched */

/* Load average as Linux keeps it: runnable processes sampled every five
 * seconds, decayed over 1, 5 and 15 minutes, fixed point with 11 bits. */
#define FSHIFT 11
#define FIXED_1 (1L << FSHIFT)
ulong loadavg_fp[3];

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
static short is_hidden(struct proc *p);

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

/*
 * Who goes first?  After Haiku: the most urgent one that is ready, but whoever computes
 * for a whole slice falls behind all those that only wake up for a moment (->hog).  Nice
 * -20 and 20 are not touched by that: the first comes before everybody, the other when
 * nobody else wants to run.  The rest differs in the length of its slices, too.  Nobody
 * is left out: see rq_longest().
 */
#define RANK_IDLE   -1
#define RANK_HOG    0           /* 1 to 39: 20 - nice */
#define RANK_REAL   100

static short rank(struct proc *p)
{
    if (p->nice <= -20 && !p->rt_off)
        return RANK_REAL;
    if (p->nice >= 20)
        return RANK_IDLE;
    return p->hog || is_hidden(p) ? RANK_HOG : 20 - p->nice;
}

static void rq_remove(struct proc *p);

/*
 * Real time (nice -20): such a thread runs as soon as it has something to do, even while
 * another program is in the middle of a call of the ROM: a VDI call takes up to 60 ms, reading
 * from a floppy disk close to a second.  That one is rt_held then.  Until it runs again only
 * real-time threads do, so nobody else gets into the ROM, where it is not finished; and what
 * the switch would change under its feet (whose screen it is, whose program) stays.  If the
 * thread itself wants something of the ROM it has to wait until that is free: rom_gate().
 * One that waits in a call made from supervisor mode is not meant: MultiTOS's AES works on
 * the stack of such a client, and is still there when it lets him go (see kernel_exit()).
 */
struct proc *rt_held;

/*
 * A real-time thread of a hidden workspace runs without its screen: vs_owed.  The TOS's variables
 * stay those of the one that had them.  Exchanging them, up to 200 times a second for a thread that
 * mostly computes, and twice more in each VBL while the mouse moves, took so much time that music
 * had gaps.  rom_gate() makes up for it when the thread calls the ROM, the VDI or an AES.
 */
struct proc *vs_owed;

/* Trap #2 goes through trap2_entry while a real-time thread has interrupted somebody or has not got
 * its screen.  If somebody has hooked it meanwhile it stays in the chain. */
void (*old_trap2)(void);

static void trap2_ours(short on)
{
    extern void trap2_entry(void);
    static short in;
    void (**vec)(void) = (void (**)(void))0x88;

    if (on && !in) {
        if (*vec != trap2_entry)        /* (it can be there: vectors are put back after a crash) */
            old_trap2 = *vec;
        *vec = trap2_entry;
        in = 1;
    } else if (!on && in && *vec == trap2_entry) {
        *vec = old_trap2;
        in = 0;
    }
}

static struct proc *rq_real(void)
{
    struct proc *p;

    for (p = rq_head; p; p = p->qnext)
        if (p != rt_held && rank(p) == RANK_REAL && !(p->tf && (p->tf->sr & SR_SUPER)))
            break;
    return p;
}

static struct proc *rq_pop(void)
{
    struct proc *p = rq_head, *q;

    if (p) {
        if (p->qnext) {
            short best = rank(p), r;

            for (q = p->qnext; q; q = q->qnext)
                if ((r = rank(q)) > best) {
                    best = r;
                    p = q;
                }
        }
        rq_remove(p);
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
 * the one that has waited longest has its turn, if that is 60 ms or more.
 * Those with nice 20 only want to run when nobody else does.  With 30 of them
 * one has always waited longest, and nobody got to do anything else: all of them
 * together get one turn in a second.
 * At spl7.
 */
#define RQ_LOOK  4      /* ticks */
#define RQ_LONG  12
#define RQ_IDLE  200

static struct proc *rq_longest(void)
{
    static ulong looked, idle_ran;
    struct proc *p, *q, *lazy = NULL;

    if (!rq_head || ticks - looked < RQ_LOOK)
        return NULL;
    looked = ticks;
    for (q = NULL, p = rq_head; p; p = p->qnext)
        if (rank(p) == RANK_IDLE) {
            if (!lazy || (long)(p->ready_at - lazy->ready_at) < 0)
                lazy = p;
        } else if (!q || (long)(p->ready_at - q->ready_at) < 0) {
            q = p;
        }
    if (lazy && ticks - idle_ran >= RQ_IDLE && ticks - lazy->ready_at >= RQ_LONG)
        q = lazy;
    if (!q || ticks - q->ready_at < RQ_LONG)
        return NULL;
    if (q == lazy)
        idle_ran = ticks;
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
short shown_boost = 1;                  /* 0: all workspaces alike, 1, 2: more */

static short is_hidden(struct proc *p)
{
    return shown_boost && screens && p->vs && p->vs != vs_front;
}

static short slice_for(struct proc *p)
{
    short s = slices_base - p->nice / 5;

    if (screens && shown_boost)
        s = is_hidden(p) ? s >> shown_boost : s << shown_boost;
    if (s < 1)
        s = 1;
    if (s > slices_base * 8)
        s = slices_base * 8;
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
    short first;
    if (p->state != S_READY && p->state != S_RUN) {
        p->state = S_READY;
        /* It has waited for something, so it does not only compute.  A timeout alone
         * says nothing: a program may poll.  Only those that have asked for it with a
         * nice value below 0 (an animation, sound) come in time then */
        if (!p->timed_out || p->nice < 0)
            p->hog = 0;
        if (p->nice <= -20) {
            p->rt_woke = p->usrtime + p->systime;
            if (ticks - p->rt_win >= HZ) {
                p->rt_win = ticks;
                p->rt_used = p->rt_woke;
                p->rt_off = 0;
            }
        }
        if (!idling && (first = rank(p) - rank(curproc)) != 0) {
            if (first > 0 && (!p->timed_out || p->nice < 0)) {
                rq_push(p);
                need_resched = 1;
            } else {
                rq_append(p);
            }
            spl(sr);
            return;
        }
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

short tos_traps;                        /* curproc has a TOS workspace: entry.S */

/*
 * The vectors of the exceptions and the traps, as they were when the current process got the
 * processor.  One that crashes in supervisor mode may have written over them, and then all others
 * would crash, too: low_back() puts them back, and says so in the log.
 */
#define LOW_VEC     2
#define LOW_VECS    46                  /* up to trap #15 */
static ulong low_was[LOW_VECS];

static void low_keep(void)
{
    /* at every switch: 46 longs, as quickly as a 68000 can (830 cycles; a loop needs 2100) */
    register ulong *v __asm__("a0") = (ulong *)(LOW_VEC * 4L);
    register ulong *w __asm__("a1") = low_was;

    __asm__ volatile (
        "movem.l (%0)+,%%d0-%%d7/%%a2-%%a5\n\t"
        "movem.l %%d0-%%d7/%%a2-%%a5,(%1)\n\t"
        "movem.l (%0)+,%%d0-%%d7/%%a2-%%a5\n\t"
        "movem.l %%d0-%%d7/%%a2-%%a5,48(%1)\n\t"
        "movem.l (%0)+,%%d0-%%d7/%%a2-%%a5\n\t"
        "movem.l %%d0-%%d7/%%a2-%%a5,96(%1)\n\t"
        "movem.l (%0)+,%%d0-%%d7/%%a2-%%a3\n\t"
        "movem.l %%d0-%%d7/%%a2-%%a3,144(%1)"
        : "+a"(v) : "a"(w)
        : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a2", "a3", "a4", "a5", "cc", "memory");
}

void low_back(struct proc *p)
{
    volatile ulong *v = (volatile ulong *)(LOW_VEC * 4L);
    static ulong wrote[LOW_VECS];
    short i, n = 0;
    ushort sr = spl7();

    for (i = 0; i < LOW_VECS; i++) {
        wrote[i] = v[i];
        if (low_was[i])
            v[i] = low_was[i];
        else
            wrote[i] = 0;
    }
    spl(sr);
    for (i = 0; i < LOW_VECS && n < 8; i++)
        if (wrote[i] != low_was[i]) {
            kdebug(1, "  %s wrote %lx over the vector %x (%lx)", p->name, wrote[i], (i + LOW_VEC) * 4, low_was[i]);
            n++;
        }
}

void schedule(void)
{
    ushort sr = spl7();
    struct proc *old = curproc, *new;

    kbd_window();
    need_resched = 0;
    if (old->state == S_RUN) {
        if (old->slice <= 0)
            old->hog = 1;               /* all of its slice, and it wants more */
        old->state = S_READY;
        rq_append(old);
    } else {
        old->lost = 0;                  /* gave up its turn: nothing owed */
    }
    for (;;) {
        if (rt_held) {
            new = rq_real();
            if (!new)
                new = rt_held;
            rq_remove(new);
            break;
        }
        new = rq_real();                /* before whoever has waited longest: it cannot wait for his turn to end */
        if (new)
            rq_remove(new);
        else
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
        sched_words[2] = new->pid;
        tos_traps = new->tosvs != NULL;
        if (!rt_held && p_run && new->tk->base)
            *p_run = new->tk->base;
        if (!rt_held && screens) {
            if (vs_owed != old)
                old->logbase = V_BAS_AD;
            if (rank(new) == RANK_REAL && !new->tosvs && !new->tk->ending && new->vs && new->vs != vs_now) {
                vs_owed = new;
                trap2_ours(1);
            } else {
                if (vs_owed) {
                    vs_owed = NULL;
                    trap2_ours(0);
                }
                if (new->vs && new->vs != vs_now)
                    vs_load(new->vs);
                if (new->logbase)
                    V_BAS_AD = new->logbase;
            }
        }
        kbd_window();
        low_keep();
        switch_to(old, new);
        /* we are 'old' again, resumed by someone else's schedule() */
        if (curproc->tk->nmem) {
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
    timeout_due(curproc->tmo_when);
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
    timeout_due(curproc->tmo_when);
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
short ev_waiters;                       /* processes in SPR_SLEEP           */
volatile short *ev_shared;
short ev_keys = -1;
short ev_ended;                         /* a process has ended              */
static ulong ev_given;                  /* tick somebody was sent to look   */

/* While a TOS workspace is shown, the keys are for its program: they may lie
 * there for as long as it likes, and are nothing for the AES to look at. */
static short keys_event(short keys)
{
    if (vs_tosfront)
        return vs_hotkey != 0;
    return keys >= 0 && con_keyevent(keys);
}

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
        if (keys_event(keys))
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
static short screen_dirty;      /* see video_repair() */
struct vtable *vs_table;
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

/* A VBL with the variables of a hidden screen, as there was no pointer to draw.  If the mouse moves
 * just then, before the TOS looks whether there is: ikbd_entry takes the flag away and vbl_entry
 * puts it back, or the pointer would be drawn as on the other screen, and its piece of this one
 * saved nowhere. */
volatile short tc_alone;                /* VS_ALONE; for timerc_entry, too */
volatile short vs_vblraw;
static ulong vs_busy;                   /* when the AES has begun to change it: VS_BUSY */
volatile uchar vs_curlate;

/* the VBL interrupt: what the TOS draws there, the mouse pointer, is for
 * the screen that is shown.  Returns what vs_vbl_out() has to put back. */
struct vscreen *vs_vbl_in(void)
{
    struct vscreen *v = vs_now;
    ushort sr;

    if (v == vs_front || !vs_table)
        return NULL;
    vs_vblraw = 1;
    /* and what the TOS copies there: the colours that wait at colorptr.  Those of ST modes are in the Falcon's
     * variables that are exchanged: with those of another screen all became black */
    if (!*vs_table->curflag && !*(volatile ulong *)0x45a)
        return NULL;
    vs_vblraw = 0;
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

/* 0x1f6: read or change (value >= 0) a setting while the system runs.  Returns
 * what it is afterwards.  For the control panel. */
long spr_setting(short which, short value)
{
    static const short highest[SET_COUNT] = { 0x7fff, 20, 2, 1, 3, 0, 0, 0 };
    short *v;

    switch (which) {
    case SET_VERSION:                   /* cannot be changed */
        return SPRINT_VERSION;
    case SET_SLICES:
        v = &slices_base;
        break;
    case SET_BOOST:
        v = &shown_boost;
        break;
    case SET_PREEMPT:
        v = &kernel_preempt;
        break;
    case SET_DEBUG:
        v = &debug_level;
        break;
    case SET_CPUS:
    case SET_MAXCPUS:
        return 1;
    case SET_CPU:
        return value < 0 ? 1 : ERANGE;
    default:
        return EINVFN;
    }
    if (value >= 0) {
        if (value > highest[which] || (which == SET_SLICES && value < 1))
            return ERANGE;
        *v = value;
    }
    return *v;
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
 *                      program does.  Anybody may free it.
 *           VS_KEY:    a key pressed in a TOS workspace that the AES should have
 *           VS_VEX:    where the VDI has its vectors (vex_butv(), vex_motv(),
 *                      vex_curv(), vex_timv()): four pointers, or NULL
 *           VS_TAKE:   the caller has the machine now, as if it had been started in
 *                      this TOS workspace, which is shown
 *           VS_GIVE:   and now it has not any more
 *           VS_BUSY:   the caller changes the resolution or the screen now, for a second at the
 *                      most: that was not a program that happens to end meanwhile
 *           VS_ALONE:  arg not NULL: until it is called with NULL the TOS's variables are not in order
 *                      (the AES opens the VDI to see what a resolution changes).  Only real-time
 *                      threads run beside the caller, as during a call of the ROM, and the ticks
 *                      are counted without the TOS's own handler.  Then Timer C can stay on
 *           VS_DIRTY:  has a program left another resolution, which we have put back?
 *                      Then the screen has to be drawn again */
long spr_vscreen(short op, void *arg)
{
    static short hooked;
    struct vscreen *v = arg;
    struct proc *p;
    ushort sr = spl7();
    long r = E_OK;

    curproc->tk->system = 1;            /* see mem_limit() */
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
        if (vs_owed == curproc)
            vs_owed = NULL;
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
            vs_owed = NULL;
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
        tos_show(vs_front, v);
        if (!hooked) {
            old_vbl = VEC_VBL;
            VEC_VBL = vbl_entry;
            old_ikbd = VEC_IKBD;
            VEC_IKBD = ikbd_entry;
            hooked = 1;
        }
        vs_front = v;
        screens = 1;
        need_resched = 1;
        break;
    case VS_BUSY:
        vs_busy = ticks;
        break;
    case VS_ALONE:
        tc_alone = arg != NULL;
        break;
    case VS_DIRTY:
        r = screen_dirty;
        screen_dirty = 0;
        break;
    case VS_FORGET:
        tos_forget(v);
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
    case VS_KEY:
        r = vs_hotkey;
        vs_hotkey = 0;
        break;
    case VS_VEX:
        vs_vex = arg;
        break;
    case VS_TAKE:
        curproc->tosvs = v;
        tos_traps = 1;
        break;
    case VS_GIVE:
        if (curproc->tosvs)
            tos_exit(curproc);
        tos_traps = 0;
        break;
    default:
        r = EIMBA;
    }
    spl(sr);
    return r;
}

/* ---------- TOS mode ----------
 *
 * A program from before multitasking takes the machine for itself: interrupt
 * vectors, the MFP, the mouse, the resolution.  It can have that in a workspace
 * of its own (struct vscreen, tos != 0).  When another one is shown, all this
 * is put away and that of the system comes back, and the program stands still
 * until it is shown again.  If it ends without cleaning up, that does not
 * matter either: the system's state comes back.
 *
 * What cannot be read cannot be put back: the reload values of the timers (what
 * is left of the count is used), and what the keyboard was told, except the
 * last Ikbdws().
 */
#define VEC_FIRST 0x08
#define VEC_LAST  0x13c
#define NVBLQ     16
#define PSG_SEL   (*(volatile uchar *)0xffff8800L)
#define PSG_DATA  (*(volatile uchar *)0xffff8802L)
#define MFP(r)    (*(volatile uchar *)(0xfffffa00L + (r)))
#define VIDEO(r)  (*(volatile uchar *)(0xffff8200L + (r)))

struct machine {
    ulong vec[(VEC_LAST - VEC_FIRST) / 4 + 1];
    ulong etv[3];               /* 0x400: timer, critical error, terminate */
    ulong kbd[10];              /* Kbdvbase(), and the one before it */
    ulong vblq[NVBLQ];
    ulong vex[4];
    ulong swv;                  /* 0x46e: the monitor was changed */
    short nvbls;
    uchar conterm;
    uchar mfp[12];
    uchar psg[14];
    uchar sync, line, scroll;   /* the last two on the STE */
    uchar dma;
    uchar ikbd[8];              /* length and last mode of the mouse */
    ulong keyvec;               /* its own handler, behind own_ikbd_entry() */
};
static const uchar mfp_regs[10] = {     /* the enable registers come last */
    0x03, 0x05, 0x17, 0x1f, 0x21, 0x19, 0x1b, 0x13, 0x15, 0x07 };

short vs_tosfront;
ushort vs_hotkey;
static struct machine sys_machine;      /* what the others have */
ulong **vs_vex;
static ulong *kbdvec;
static short ste;                       /* it has the registers of the STE */

static void copy_longs(ulong *d, const ulong *s, short n)
{
    while (--n >= 0)
        *d++ = *s++;
}

/* at spl7 */
static void machine_get(struct machine *m)
{
    short i;

    copy_longs(m->vec, (ulong *)VEC_FIRST, sizeof(m->vec) / 4);
    copy_longs(m->etv, (ulong *)0x400, 3);
    copy_longs(m->kbd, kbdvec, 10);
    for (i = 0; vs_vex && i < 4; i++)
        m->vex[i] = vs_vex[i] ? *vs_vex[i] : 0;
    m->swv = *(ulong *)0x46e;
    m->nvbls = *(short *)0x454;
    if (m->nvbls > NVBLQ)
        m->nvbls = NVBLQ;
    copy_longs(m->vblq, *(ulong **)0x456, m->nvbls);
    m->conterm = *(uchar *)0x484;
    for (i = 0; i < 10; i++)
        m->mfp[i] = MFP(mfp_regs[i]);
    m->mfp[10] = MFP(0x09);
    m->mfp[11] = MFP(0x1d);
    for (i = 0; i < 14; i++) {
        PSG_SEL = i;
        m->psg[i] = PSG_SEL;
    }
    m->sync = VIDEO(0x0a);
    if (ste) {
        m->line = VIDEO(0x0f);
        m->scroll = VIDEO(0x65);
        m->dma = *(volatile uchar *)0xffff8901L;
    }
}

static void machine_put(const struct machine *m)
{
    short i;

    MFP(0x07) = 0;                      /* also forgets what is pending */
    MFP(0x09) = 0;
    MFP(0x19) = 0;
    MFP(0x1b) = 0;
    /* what is being served: if the program was stopped in the middle of that,
     * nobody would say that it is done, and the clock would stand still */
    MFP(0x0f) = 0;
    MFP(0x11) = 0;
    copy_longs((ulong *)VEC_FIRST, m->vec, sizeof(m->vec) / 4);
    copy_longs((ulong *)0x400, m->etv, 3);
    copy_longs(kbdvec, m->kbd, 10);
    for (i = 0; vs_vex && i < 4; i++)
        if (vs_vex[i] && m->vex[i])
            *vs_vex[i] = m->vex[i];
    *(ulong *)0x46e = m->swv;
    copy_longs(*(ulong **)0x456, m->vblq, m->nvbls);
    *(uchar *)0x484 = m->conterm;
    for (i = 0; i < 9; i++)
        MFP(mfp_regs[i]) = m->mfp[i];
    if (MFP(0x1d) != m->mfp[11])
        MFP(0x1d) = m->mfp[11];
    MFP(0x07) = m->mfp[9];
    MFP(0x09) = m->mfp[10];
    for (i = 0; i < 14; i++) {
        if (i == 7) {                   /* the two highest bits are the ports' */
            uchar c;
            PSG_SEL = 7;
            c = PSG_SEL & 0xc0;
            PSG_DATA = c | (m->psg[7] & 0x3f);
            continue;
        }
        PSG_SEL = i;
        PSG_DATA = m->psg[i];
    }
    VIDEO(0x0a) = m->sync;
    if (ste) {
        VIDEO(0x0f) = m->line;
        VIDEO(0x65) = m->scroll;
        *(volatile uchar *)0xffff8901L = 0;     /* it is not known where it was */
    }
}

/*
 * A program that ends, or is killed, while a vector still goes into its memory
 * would take the machine with it.  So each process has the vectors as they were
 * when it was made, and what still goes to it at its end is put back.  Only that:
 * the others may have changed since for good reasons.  (A program that stays in
 * memory with Ptermres keeps what it has.)
 */
#define VEC_NO(a) (((a) - 8) / 4)
#define NVEC   78                       /* 0x08 to 0x13c */
#define NSYS   13
#define NVECS  (NVEC + NSYS + 10 + NVBLQ)       /* and then the MFP's registers */
static const ushort sys_vecs[NSYS] = {
    0x400, 0x404, 0x408, 0x456, 0x46a, 0x46e, 0x472, 0x476, 0x47a, 0x47e, 0x502, 0x506, 0x50a };
static ulong *first_vecs;

static volatile ulong *vec_at(short i)
{
    if (i < NVEC)
        return (volatile ulong *)(long)(8 + i * 4);
    if ((i -= NVEC) < NSYS)
        return (volatile ulong *)(long)sys_vecs[i];
    if ((i -= NSYS) < 10)
        return kbdvec + i;
    i -= 10;
    return i < *(short *)0x454 && !(*(ulong *)0x456 & 1) ? *(volatile ulong **)0x456 + i : NULL;
}

/*
 * The resolution and the screen: a program may have changed them without asking
 * the AES, and then nobody else can draw.  -1: there is no VsetMode()
 */

static short video_mode(void)
{
    static short videl = -1;
    ulong vdo = 0;

    if (videl < 0) {
        cookie_get(0x5F56444FUL /* _VDO */, &vdo);
        videl = (vdo >> 16) == 3;
    }
    return videl ? (short)rom_xbios("ww", 88, -1) : -1;
}

static void video_repair(struct proc *p, const long *was)
{
    long phys = was[0], log = was[1];
    short mode = (short)(was[2] >> 16), rez = (short)was[2];

    /* a TOS workspace: when its program goes the AES shows another one, with the
     * resolution of that, and here we would be in the middle of it */
    if (!was[0] || p->intos)
        return;
    /* It began while there were several, and the last of the others has gone before it was all
     * cleared up: 'was' is about that one, and the first one is shown, as the AES has it */
    if ((screens || p->several) && vs_front) {
        if (vs_busy && ticks - vs_busy < HZ)
            return;
        if (vs_front->tos)
            return;                     /* its program may do that */
        phys = log = vs_front->base;
        mode = vs_front->mode;
        rez = vs_front->rez;
    }
    /* what the BIOS says must be about the screen that is shown, not about ours */
    if (screens && vs_now != vs_front)
        vs_load(vs_front);
    /* 0x20: PAL.  VsetMode() reports what the monitor has, whatever was asked for */
    if ((mode < 0 ? (short)rom_xbios("w", 4) == rez : !((video_mode() ^ mode) & ~0x20))
        && rom_xbios("w", 2) == phys)
        return;
    kdebug(1, "pid %d (%s) left another resolution, put back", p->pid, p->name);
    /* not only the hardware: the variables of the VDI and the BIOS, too */
    if (mode < 0)
        rom_xbios("wllw", 5, log, phys, rez);
    else
        rom_xbios("wllww", 5, log, phys, 3, mode);
    screen_dirty = 1;
}

ulong *vecs_get(void)
{
    ulong *v = kmalloc(NVECS * 4L + sizeof(mfp_regs) + 2 + 3 * 4L);
    volatile ulong *a;
    uchar *m = (uchar *)(v + NVECS);
    short i;

    if (!v)
        return NULL;
    if (!kbdvec)
        kbdvec = (ulong *)rom_xbios("w", 34) - 1;
    for (i = 0; i < NVECS; i++)
        v[i] = (a = vec_at(i)) ? *a : 0;
    for (i = 0; i < 10; i++)
        m[i] = MFP(mfp_regs[i]);
    m[10] = MFP(0x09);
    m[11] = MFP(0x1d);
    ((long *)(m + 12))[0] = rom_xbios("w", 2);
    ((long *)(m + 12))[1] = V_BAS_AD;
    ((long *)(m + 12))[2] = (long)video_mode() << 16 | (ushort)rom_xbios("w", 4);
    if (!first_vecs) {                  /* for ever: those of the first process */
        first_vecs = v;
        return NULL;
    }
    return v;
}

/* what vector i was before p was made, or is without any program */
static ulong vec_before(struct proc *p, short i)
{
    ulong old = p->vecs[i];

    return mem_find(p, old, NULL) || !mem_used(old) ? first_vecs[i] : old;
}

static void clean(struct proc *p, ulong *v, short n, short i)
{
    struct mregion *r;

    for (; --n >= 0; v++, i++)
        if (*v >= 0x800 && (r = mem_find(p, *v, NULL)) && !(r->flags & M_KEEP) && r->links <= 1)
            *v = vec_before(p, i);
}

static void machine_clean(struct proc *p, struct machine *m)
{
    clean(p, m->vec, sizeof(m->vec) / 4, VEC_NO(VEC_FIRST));
    clean(p, m->etv, 3, NVEC);
    clean(p, m->kbd, 10, NVEC + NSYS);
    clean(p, m->vblq, m->nvbls, NVEC + NSYS + 10);
}

/*
 * The vectors are not only in the machine: what the others have is put aside while a
 * TOS workspace is shown, and what such a workspace has while it is not.  A hook in there
 * would come back when the program is long gone, and the next key would jump into it.
 */
void vecs_forget(struct proc *p)
{
    struct proc *q;
    ushort sr;

    if (!p->vecs || !first_vecs)
        return;
    sr = spl7();
    machine_clean(p, &sys_machine);
    for (q = proclist; q; q = q->gnext)
        if (q != p && q->tosvs && q->tosvs->mach)
            machine_clean(p, q->tosvs->mach);
    spl(sr);
}

void vecs_repair(struct proc *p)
{
    volatile ulong *a;
    struct mregion *r;
    static const uchar relative = 0x08;
    uchar *m;
    ulong old;
    short i, n = 0, keys = 0;
    ushort sr, irq = 0, want, now, mask;

    if (!p->vecs || !first_vecs)
        return;
    m = (uchar *)(p->vecs + NVECS);
    for (i = 0; i < NVECS; i++) {
        a = vec_at(i);
        if (!a || *a < 0x800 || !(r = mem_find(p, *a, NULL)) || (r->flags & M_KEEP) || r->links > 1)
            continue;
        old = vec_before(p, i);
        sr = spl7();
        *a = old;
        if (i >= 62 && i < NVEC)        /* 0x100...: the MFP */
            irq |= 1 << (i - 62);
        spl(sr);
        n++;
        if (i == VEC_NO(0x118) || i >= NVEC + NSYS)
            keys = 1;
    }
    /* interrupts that it has switched off, the clock for example */
    sr = spl7();
    want = m[9] << 8 | m[10];
    now = MFP(0x07) << 8 | MFP(0x09);
    mask = MFP(0x13) << 8 | MFP(0x15);
    if (irq || (now & want) != want || (mask & (m[7] << 8 | m[8]) & want) != want
        || ((MFP(0x1d) ^ m[11]) & 0x70)) {
        now = (now & ~irq) | want;
        mask = (mask & ~irq) | (m[7] << 8 | m[8]);
        MFP(0x17) = m[2];
        MFP(0x03) = m[0];
        MFP(0x05) = m[1];
        if (irq & 0x2000)               /* timers A and B */
            MFP(0x19) = m[5];
        if (irq & 0x0100)
            MFP(0x1b) = m[6];
        if (MFP(0x1d) != m[11] || (irq & 0x0020)) {
            MFP(0x1d) = m[11] & 0x07;
            MFP(0x23) = 192;            /* 200 Hz */
            MFP(0x1d) = m[11];
        }
        MFP(0x0f) = 0;                  /* nothing is being served any more */
        MFP(0x11) = 0;
        MFP(0x13) = mask >> 8;
        MFP(0x15) = (uchar)mask;
        MFP(0x07) = now >> 8;
        MFP(0x09) = (uchar)now;
        n++;
    }
    spl(sr);
    if (keys)                           /* the mouse, not a joystick */
        rom_xbios("wwl", 25, 0, (long)&relative);
    video_repair(p, (long *)(m + 12));
    if (n)
        kdebug(1, "pid %d (%s) left the machine in disorder (%d), put back", p->pid, p->name, n);
}

/* etv_timer is the clock of the AES, for all programs.  One that is shown in
 * a TOS workspace may switch it off, so it finds this there instead ... */
static void tos_notick(void)
{
}

/* ... and the clock interrupt calls the right one, every 20 ms like the ROM */
static void tos_tick(void)
{
    static short n;
    register ulong f __asm__("a0") = sys_machine.etv[0];

    if (++n < 4)
        return;
    n = 0;
    if (*(ulong *)0x400 != f)           /* the program has not gone yet */
        __asm__ volatile ("movem.l d2-d7/a2-a6,-(sp)\n\tmove.w #20,-(sp)\n\t"
                          "jsr (a0)\n\taddq.l #2,sp\n\tmovem.l (sp)+,d2-d7/a2-a6"
                          : "+a"(f) :: "d0", "d1", "a1", "memory", "cc");
}

#define KEYVEC  (*(volatile ulong *)0x118)
#define ACIA(r) (*(volatile uchar *)(0xfffffc00L + (r)))
ulong own_ikbd;                         /* where own_ikbd_entry() goes */

/* A program with its own keyboard handler: stay in front of it, or there would
 * be no way out of its workspace.  If it puts back what it found, the vector is
 * ikbd_entry() again, and that is right too. */
static void tos_keyvec(void)
{
    ulong v = KEYVEC;
    ushort sr;

    if (v != (ulong)ikbd_entry && v != (ulong)own_ikbd_entry) {
        sr = spl7();
        own_ikbd = v;
        KEYVEC = (ulong)own_ikbd_entry;
        spl(sr);
    }
}

/* After its handler: the ACIA still has the byte that it took.  The switch
 * waits until Control and Alternate are up again, so that the program knows. */
void tos_keybyte(void)
{
    static const uchar len[10] = { 7, 5, 2, 2, 2, 2, 6, 2, 1, 1 };  /* 0xf6.. */
    static uchar skip, down;
    static ushort want;
    uchar c;

    if (!vs_tosfront || (ACIA(0) & 1))
        return;
    c = ACIA(2);
    if (skip) {
        skip--;
        return;
    }
    if (c >= 0xf6) {
        skip = len[c - 0xf6];
        return;
    }
    switch (c) {
    case 0x1d: down |= 1; break;
    case 0x38: down |= 2; break;
    case 0x9d: down &= ~1; break;
    case 0xb8: down &= ~2; break;
    default:
        if (down == 3 && ((c >= 0x02 && c <= 0x0a) || c == 0x0f))
            want = (ushort)c << 8 | 1;
    }
    if (want && !down) {
        vs_hotkey = want;
        want = 0;
    }
}

/* If the program has a handler of its own, the BIOS does not see which keys are let
 * go: Control and Alternate, with which one gets there, would be down for ever, and
 * the last key would be repeated.  So it hears that they are up, on the way in and
 * out, and what is still waiting there is not for the other side.  Caps Lock
 * stays. */
static volatile uchar joystate[2] __asm__("_joystate") __attribute__((used)); /* see spr_joystick() */

static void tos_shiftkeys(void)
{
    ulong v = KEYVEC;

    joystate[0] = joystate[1] = 0;
    con_nokeys((void (*)(void))kbdvec[0]);
    if (v != (ulong)ikbd_entry)
        rom_bios("ww", 11, (short)rom_bios("ww", 11, -1) & 0x10);
}

/* 'to' is about to be shown instead of 'from' (NULL: the first).  At spl7. */
void tos_show(struct vscreen *from, struct vscreen *to)
{
    static short looked;
    static const uchar relative = 0x08;
    struct machine *m;

    if (from == to || ((!from || !from->tos) && !to->tos))
        return;
    if (!looked) {
        ulong vdo = 0;
        kbdvec = (ulong *)rom_xbios("w", 34) - 1;
        cookie_get(0x5F56444FUL /* _VDO */, &vdo);
        ste = (vdo >> 16) == 1;
        looked = 1;
    }
    if (from && from->tos) {
        m = from->mach;
        if (m) {
            machine_get(m);
            m->keyvec = own_ikbd;
            from->hwrez = VIDEO(0x60) & 3;
            from->phys = ((ulong)VIDEO(0x01) << 16) | ((ulong)VIDEO(0x03) << 8) |
                         (ste ? VIDEO(0x0d) : 0);
        }
        tos_shiftkeys();
        machine_put(&sys_machine);
        if (m && m->ikbd[0])
            rom_xbios("wwl", 25, 0, (long)&relative);
    }
    vs_tosfront = to->tos;
    if (!to->tos)
        return;
    machine_get(&sys_machine);
    m = to->mach;
    if (m) {
        own_ikbd = m->keyvec;
        machine_put(m);
        tos_shiftkeys();
        if (m->ikbd[0])
            rom_xbios("wwl", 25, m->ikbd[0] - 1, (long)&m->ikbd[1]);
    } else {
        con_nokeys((void (*)(void))kbdvec[0]);
        to->mach = kcalloc(sizeof(*m));
        *(void (**)(void))0x400 = tos_notick;
    }
    wakeup(to);
}

/* a program of a TOS workspace ends: if it is the last one, the system gets
 * the machine back, before the program's memory goes */
void tos_exit(struct proc *p)
{
    static const uchar relative = 0x08;
    struct vscreen *v = p->tosvs;
    struct proc *q;
    ushort sr;

    p->tosvs = NULL;
    for (q = proclist; q; q = q->gnext)
        if (q->tosvs == v)
            return;
    sr = spl7();
    if (v == vs_front && v->mach) {
        tos_shiftkeys();
        machine_put(&sys_machine);
        if (v->mach->ikbd[0])
            rom_xbios("wwl", 25, 0, (long)&relative);
    }
    if (v->mach)
        kfree(v->mach);
    v->mach = NULL;
    spl(sr);
}

void tos_forget(struct vscreen *v)
{
    struct proc *p;

    for (p = proclist; p; p = p->gnext)
        if (p->tosvs == v)
            p->tosvs = NULL;
    if (v->mach)
        kfree(v->mach);
    v->mach = NULL;
}

/* Is this the program's own code, that may be interrupted? */
short tos_own(struct tframe *tf)
{
    if (!(tf->sr & SR_SUPER))
        return 1;
    return !rom_depth && !curproc->in_rom && (tf->sr & SR_IPLMASK) <= 0x0300 &&
           mem_find(curproc, tf->pc, NULL) != NULL;
}

/* for entry.S: is that the program's own code? */
long own_code(ulong pc)
{
    return curproc && !curproc->in_rom && mem_find(curproc, pc, NULL) != NULL;
}

/* A program that has been in supervisor mode for a tenth of a second
 * is one from before multitasking: it may be there for ever, and nobody else
 * would get the processor again.  So it is interrupted like any other, but only
 * there: not in the ROM, the kernel or the AES.  Not the AES's own process. */

short hog(struct tframe *tf)
{
    extern struct proc *initproc;

    return curproc->hogs >= HOG && curproc->pid > 1 && curproc != initproc && tos_own(tf);
}

/* It stands still while its workspace is not shown.  Only signals get through. */
void tos_freeze(void)
{
    ushort sr = spl7();

    while (curproc->tosvs && curproc->tosvs != vs_front && !sig_deliverable(curproc))
        sleep(curproc->tosvs, S_WAIT);
    spl(sr);
}

/* A byte for the keyboard's processor from a program in a TOS workspace, with
 * Ikbdws() or Bconout(4).  The one mouse port is for the mouse or for a joystick:
 * remember which, for tos_show(). */
void tos_ikbd(uchar c)
{
    /* how many bytes follow the commands 0x07 to 0x22 */
    static const uchar len[0x1c] = { 1, 0, 4, 2, 2, 2, 0, 5, 0, 0, 0, 0, 0, 0,
                                     0, 0, 1, 0, 6, 0, 6, 0, 0, 0, 0, 0, 2, 2 };
    static uchar left, keep;
    struct machine *m = curproc->tosvs->mach;

    if (!m)
        return;
    if (left) {
        left--;
        if (keep)
            m->ikbd[++m->ikbd[0]] = c;
        return;
    }
    left = (c >= 0x07 && c <= 0x22) ? len[c - 0x07] : c == 0x80 ? 1 : 0;
    keep = 0;
    switch (c) {
    case 0x12:                          /* mouse off: with 0x14 to 0x19 it is anyway */
        if (m->ikbd[0] && m->ikbd[1] >= 0x14)
            break;
        /* fall through */
    case 0x08: case 0x09: case 0x0a:
    case 0x14: case 0x15: case 0x17: case 0x18: case 0x19: case 0x1a:
        keep = 1;
        m->ikbd[0] = 1;
        m->ikbd[1] = c;
    }
}

/* 0x1f7: the joysticks, for a program in a window: that in port 1 in bits 0 to 7
 * (0x80 fire, 8 right, 4 left, 2 down, 1 up), that in port 0, if the mouse is not
 * there, in bits 8 to 15.  0 if the caller's workspace is not shown.  Nobody
 * needs a vector for it; whether its window is in front the program knows. */
static ulong old_joyvec __asm__("_old_joyvec") __attribute__((used));
extern void joy_entry(void);
__asm__ (
    ".globl _joy_entry\n"
    "_joy_entry:\n\t"
    "move.b  1(a0),_joystate\n\t"
    "move.b  2(a0),_joystate+1\n\t"
    "move.l  _old_joyvec,-(sp)\n\t"
    "rts"
);

long spr_joystick(void)
{
    ulong *kv;
    ushort sr;

    if (!old_joyvec) {
        kv = (ulong *)rom_xbios("w", 34);
        sr = spl7();
        old_joyvec = kv[6];
        kv[6] = (ulong)joy_entry;
        spl(sr);
    }
    if (screens && vs_now != vs_front)
        return 0;
    return ((ushort)joystate[0] << 8) | joystate[1];
}

/* Supervisor code is never interrupted (can_preempt()), so a program that
 * makes one AES call after the other, each of them long, would keep the
 * processor for as long as it does not wait.  The AES looks at this word
 * at the end of each call, when it holds nothing any more, and calls Syield()
 * if it is not 0. */
long spr_resched(void)
{
    return (long)sched_words;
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
    if (!ev_ended && !(ev_shared && *ev_shared) && !keys_event(ev_keys))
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
    if (!kernel_ready || idling || !curproc || (tc_alone && !rt_held))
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
    /* A program from before multitasking may be in supervisor mode all the
     * time, or even wait there.  Its own code is interrupted then, but not
     * what it calls: the ROM, or an AES. */
    if ((curproc->tosvs && tos_own(tf)) || hog(tf))
        return 1;
    /* a system call made from supervisor mode is not interrupted either:
     * the caller may be on a shared stack (see kernel_exit) */
    return kernel_preempt && curproc->kpreempt && curproc->tf &&
           !(curproc->tf->sr & SR_SUPER);
}

void preempt_check(struct tframe *tf)
{
    if (need_resched && can_preempt(tf)) {
        schedule();
        if (curproc->tosvs)
            tos_freeze();
    }
}

/*
 * A program is in a call of the ROM (the VDI, mostly), where it cannot be interrupted, and
 * somebody else should have the processor.  A program that draws all the time is there
 * nearly always: until now the others waited until a tick came between two calls, which could
 * take a second and more.  So we set the trace bit in the frame that the call will return
 * through: then we are called, once, as soon as it is back in user mode.  It costs nothing
 * otherwise.  On a 68000 only; not if a debugger has the vector.
 */
static void back_soon(struct proc *p)
{
    extern void resched_entry(void);
    ushort *f = (ushort *)(p->ssp0 - 6);
    ulong pc;

    if (cpu_level || !p->ssp0 || p->in_rom || rom_depth || p->tosvs
        || *(void **)0x24 != (void *)resched_entry || (*f & 0xf8e0))       /* already, or not a frame from user mode */
        return;
    pc = *(ulong *)(f + 1);
    if ((pc & 1) || !mem_find(p, pc, NULL))
        return;
    *f |= SR_TRACE;
    p->back_soon = 1;
}

/* A real-time thread has something to do, and the running program is where nobody else
 * could go on: the ROM, whoever has called it, or an AES. */
void rt_hold(struct tframe *tf)
{
    struct proc *p = curproc;
    short depth = rom_depth;

    if (idling || !kernel_ready || rt_held || !rq_real() || (tf->sr & SR_IPLMASK) > 0x0300 || p->tosvs || rank(p) == RANK_REAL)
        return;
    /* not in the kernel itself, except where that has called the ROM, or could be interrupted
     * if the program had not called it from supervisor mode: Pexec() for an AES, which clears
     * a lot of memory */
    if ((ulong)tf != p->systop - TF_FULL && !(p->in_rom && depth)
        && !(kernel_preempt && p->kpreempt && p->tf && !depth))
        return;
    rt_held = p;
    rom_depth = 0;
    trap2_ours(1);                      /* the AES, XGDOS, the VDI: they may be in the middle, too */
    schedule();                         /* back when they all sleep */
    trap2_ours(0);
    rom_depth = depth;
    rt_held = NULL;
}

/* A real-time thread wants to go into the ROM: not while somebody is in the middle of it.  He
 * goes on while we wait.  For trap2_entry, too. */
void rom_gate(void)
{
    ushort sr = spl7();

    while (rt_held && rt_held != curproc) {
        back_soon(rt_held);
        curproc->tmo_when = ticks + 1;
        timeout_due(curproc->tmo_when);
        ntimeouts++;
        sleep(&rt_held, S_IOWAIT);      /* no signal gets through: it is not over before */
        if (curproc->tmo_when) {
            curproc->tmo_when = 0;
            ntimeouts--;
        }
    }
    if (vs_owed && vs_owed == curproc) {        /* now it needs its screen */
        vs_owed = NULL;
        trap2_ours(0);
        vs_load(curproc->vs);
        if (curproc->logbase)
            V_BAS_AD = curproc->logbase;
    }
    spl(sr);
}

/* A real-time thread that does not stop would have the machine for itself.  After a quarter of
 * a second without a pause, or nine tenths of a whole one, it is one of many until the next. */
static void rt_watch(struct proc *p)
{
    ulong t = p->usrtime + p->systime;

    if (t - p->rt_woke > HZ / 4 || (ticks - p->rt_win < HZ && t - p->rt_used > HZ * 9 / 10)) {
        p->rt_off = 1;
        need_resched = 1;
    }
}

void back_now(struct tframe *tf)
{
    curproc->back_soon = 0;
    wakeup(&rt_held);
    preempt_check(tf);
}

/* Called from timerc_entry at IPL 6, after the ROM Timer C handler, ten times a second and
 * for each tick that has something to do here.  The rest is only counted, there: what this
 * looks at each time has to be looked at there as well. */
short tick_left;

void timer_tick(struct tframe *tf)
{
    static ulong load_at, vec_at;
    struct proc *p;

    ticks++;
    tick_left = debug_level >= 3 ? 0 : HZ / 10 - 1;
    if (!curproc)
        return;

    if (debug_level >= 3)
        frame_check(curproc, tf);

    if (idling)
        idle_ticks++;
    if (!idling) {
        if (!(tf->sr & SR_SUPER))
            curproc->hogs = 0;
        else if (curproc->hogs < HOG)
            curproc->hogs++;
        if (tf->sr & SR_SUPER) {
            curproc->systime++;
            cpu0_sys++;
        } else {
            curproc->usrtime++;
            cpu0_user++;
        }
        if (curproc->lim_cpu &&
            TICKS2MS(curproc->systime + curproc->usrtime) > (ulong)curproc->lim_cpu)
            post_sig(curproc, SIGXCPU);
    }


    /* timeouts and alarms */
    if (due_any && (long)(ticks - due_at) >= 0)
      for (due_any = 0, p = proclist; p; p = p->gnext) {
        if (p->tmo_when && (long)(ticks - p->tmo_when) >= 0) {
            p->tmo_when = 0;
            p->timed_out = 1;
            ntimeouts--;
            wakeup_proc(p);
        }
        if (p->alarm && (long)(ticks - p->alarm) >= 0) {
            p->alarm = 0;
            post_sig(p, SIGALRM);
        }
        if (p->tmo_when)
            timeout_due(p->tmo_when);
        if (p->alarm)
            timeout_due(p->alarm);
    }

    if (!idling && curproc->nice <= -20 && !curproc->rt_off)
        rt_watch(curproc);

    if (vs_tosfront) {
        tos_keyvec();
        tos_tick();
    }
    if (ev_waiters)
        ev_check();

    if (ticks - load_at >= 5 * HZ) {
        load_at = ticks;
        calc_load();
    }

    /* once a second: is anybody taking our trap vectors away? */
    if (ticks - vec_at >= HZ) {
        vec_at = ticks;
        if (*(void **)0x84 != (void *)trap1_entry)  vectors_lost |= 1;
        if (*(void **)0xb4 != (void *)trap13_entry) vectors_lost |= 2;
        if (*(void **)0xb8 != (void *)trap14_entry) vectors_lost |= 4;
    }

    con_checkkeys();

    if (!idling && curproc->state == S_RUN && --curproc->slice <= 0) {
        if (rq_head) {
            need_resched = 1;
        } else {                    /* nobody waits: another slice */
            curproc->hog = 1;
            curproc->slice = slice_for(curproc);
        }
    }

    kbd_window();
    preempt_check(tf);
    if (need_resched && (tf->sr & SR_SUPER)) {
        if (!rt_held && rq_real())
            rt_hold(tf);
        else if ((ulong)tf == curproc->systop - TF_FULL)    /* else in the kernel: that looks itself */
            back_soon(curproc);
    }

    /* a signal may be waiting for a CPU bound user process */
    if (curproc->sigpending && sig_deliverable(curproc) &&
        (!(tf->sr & SR_SUPER) || hog(tf))) {
        /* We interrupted user code and the ROM handler has already
         * acknowledged the MFP, so it is safe to drop to IPL 0 here:
         * the default action may terminate the process, which closes
         * files through the ROM and needs interrupts (and _hz_200). */
        spl(SR_SUPER);
        check_sigs(tf);
    }
}

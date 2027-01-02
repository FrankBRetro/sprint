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
 * pipe.c - Fpipe, named pipes (U:\PIPE\name) and pseudo terminals.
 *
 * A pipe has two FIFOs of PIPESIZ bytes:
 *   a: server -> client      b: client -> server
 * The server is whoever created a named pipe with Fcreate; clients open
 * it with Fopen.  As in MiNT, a named pipe is bidirectional: what the
 * server writes the clients read, and the other way round.  Fpipe pipes
 * and pipes created with the read-only attribute (0x01) are one way and
 * use FIFO a only.
 *
 * Pseudo terminals: a named pipe created with the hidden attribute
 * (0x02), whose name starts with "TTY" (the TosWin convention), or whose
 * client first asks for a terminal ioctl, gives the client side a
 * terminal: TIOCGETP/SETN, TIOCGETC/SETC, process
 * group, window size, cooked/cbreak/raw input with echo, ^C ^\ ^Z
 * signals, CR -> NL on input and NL -> CR NL on output.  The server
 * (a terminal window such as MSTerm or SprWin) sees raw bytes.
 *
 * Readers and writers copy to and from their own buffers themselves, so
 * this works with Pfork'd processes whose memory is swapped.  Pipes are
 * used from the lock-free "safe" path: a per-FIFO busy flag serialises
 * the data copies while leaving interrupts enabled.
 *
 * Writing to a FIFO with no readers raises SIGPIPE and returns EPIPE.
 * Reading from an empty FIFO with no writers returns 0 (end of file).
 */

#include "sprint.h"
#include "tty.h"

struct fifo {
    short readers, writers;
    short unopened;         /* named pipe nobody has opened for writing
                               yet: reads wait instead of seeing EOF */
    short busy;
    long head, tail, count;
    char buf[PIPESIZ];
};

struct pipe {
    struct pipe *next;
    char name[32];
    short named;
    short oneway;
    short tty;
    short opens;
    struct fifo a, b;
    /* pseudo terminal state (client side) */
    struct sgttyb sg;
    struct tchars tc;
    struct ltchars ltc;
    struct winsize ws;
    short pgrp;
    char line[256];          /* cooked input being edited */
    short linelen;
    char ready[258];         /* completed cooked line not yet read */
    short readylen, readypos;
    short stopped;           /* ^S: output held */
    short lnext_in, lnext_rd;  /* ^V seen by the input / by the reader */
};

/* what a file descriptor on a pipe points at */
struct pend {
    struct pipe *p;
    short client;
};

static struct pipe *named_pipes;

#define RFIFO(e) ((e)->p->oneway ? &(e)->p->a : ((e)->client ? &(e)->p->a : &(e)->p->b))
#define WFIFO(e) ((e)->p->oneway ? &(e)->p->a : ((e)->client ? &(e)->p->b : &(e)->p->a))

/* ---------------- FIFOs ---------------- */

/* Readers wait for data and writers wait for space on different
 * channels.  With one channel, two writers on a full FIFO woke each
 * other before each went to sleep, and spun for ever (ls ... in two
 * jobs on one terminal used all the CPU). */
#define DATA_CHAN(f)  ((void *)&(f)->head)
#define SPACE_CHAN(f) ((void *)&(f)->tail)

static void fifo_lock(struct fifo *f)
{
    ushort sr = spl7();
    while (f->busy)
        sleep(&f->busy, S_IOWAIT);
    f->busy = 1;
    spl(sr);
}

static void fifo_unlock(struct fifo *f)
{
    f->busy = 0;
    wakeup(&f->busy);
}

/* Read up to n bytes; blocks for at least one unless nowait.
 * Returns 0 at end of file (empty, no writers). */
static long fifo_read(struct fifo *f, char *buf, long n, short nowait)
{
    long done = 0;

    while (done == 0) {
        ushort sr = spl7();
        if (f->count == 0) {
            if ((f->writers <= 0 && !f->unopened) || nowait) {
                spl(sr);
                return 0;
            }
            if (sleep(DATA_CHAN(f), S_WAIT) == EINTR) {
                spl(sr);
                return EINTR;
            }
            spl(sr);
            continue;
        }
        spl(sr);
        fifo_lock(f);
        while (done < n && f->count > 0) {
            long chunk = PIPESIZ - f->tail;
            if (chunk > f->count) chunk = f->count;
            if (chunk > n - done) chunk = n - done;
            kmemcpy(buf + done, f->buf + f->tail, chunk);
            f->tail = (f->tail + chunk) % PIPESIZ;
            sr = spl7();
            f->count -= chunk;
            spl(sr);
            done += chunk;
        }
        fifo_unlock(f);
    }
    wakeup(SPACE_CHAN(f));
    select_wake(f);
    return done;
}

static long fifo_write(struct fifo *f, const char *buf, long n, short nowait,
                       short sigpipe)
{
    long done = 0;

    while (done < n) {
        ushort sr = spl7();
        if (f->readers <= 0) {
            spl(sr);
            if (sigpipe)
                post_sig(curproc, SIGPIPE);
            return done ? done : EPIPE;
        }
        if (f->count == PIPESIZ) {
            if (nowait) {
                spl(sr);
                return done;
            }
            wakeup(DATA_CHAN(f));       /* readers only */
            if (sleep(SPACE_CHAN(f), S_WAIT) == EINTR) {
                spl(sr);
                return done ? done : EINTR;
            }
            spl(sr);
            continue;
        }
        spl(sr);
        fifo_lock(f);
        while (done < n && f->count < PIPESIZ) {
            long chunk = PIPESIZ - f->head;
            if (chunk > PIPESIZ - f->count) chunk = PIPESIZ - f->count;
            if (chunk > n - done) chunk = n - done;
            kmemcpy(f->buf + f->head, buf + done, chunk);
            f->head = (f->head + chunk) % PIPESIZ;
            sr = spl7();
            f->count += chunk;
            spl(sr);
            done += chunk;
        }
        fifo_unlock(f);
        wakeup(DATA_CHAN(f));
        select_wake(f);
    }
    return done;
}

/* ---------------- pseudo terminal line discipline ----------------
 *
 * The server side (the terminal window) writes keyboard input and reads
 * output; the client side (the shell and its jobs) is the terminal.
 *
 * As keys arrive (server writes): ^C ^\ ^Z raise SIGINT/SIGQUIT/SIGTSTP
 * in the foreground group, ^S/^Q stop and restart output, ^V passes the
 * next key on literally.  When the client reads: line editing in cooked
 * mode (erase, ^U kill, ^W word erase, ^R reprint, ^D end of file), ^Y
 * delayed suspend.  A process outside the foreground group gets SIGTTIN
 * when it reads, and SIGTTOU when it writes with TOSTOP set.  Closing
 * the window (the server end) sends SIGHUP to the foreground group.
 */

/* a special character, unless disabled (0 or -1) */
static short is_sc(char c, char sc)
{
    return sc != 0 && sc != (char)-1 && c == sc;
}

static void tty_out(struct pipe *p, const char *s, long n)
{
    fifo_write(&p->b, s, n, 1, 0);          /* never block on echo */
}

/* echo one character; control characters as ^X with ECHOCTL */
static void tty_echo1(struct pipe *p, char c)
{
    if (!(p->sg.sg_flags & T_ECHO))
        return;
    if ((p->sg.sg_flags & T_ECHOCTL) && (uchar)c < 32 && c != '\t' &&
        c != '\n' && c != '\r') {
        char t[2];
        t[0] = '^';
        t[1] = (char)(c + '@');
        tty_out(p, t, 2);
    } else {
        tty_out(p, &c, 1);
    }
}

static void tty_echo(struct pipe *p, const char *s, long n)
{
    if (p->sg.sg_flags & T_ECHO)
        tty_out(p, s, n);
}

/* how many columns the echo of c took */
static short echo_width(struct pipe *p, char c)
{
    return ((p->sg.sg_flags & T_ECHOCTL) && (uchar)c < 32 && c != '\t') ? 2 : 1;
}

static void rubout(struct pipe *p)
{
    short w;
    if (p->linelen <= 0)
        return;
    w = echo_width(p, p->line[--p->linelen]);
    while (w--)
        tty_echo(p, "\b \b", 3);
}

static void kill_signal(struct pipe *p, short sig, const char *echo)
{
    kdebug(3, "%s: signal %d to group %d", p->name, sig, p->pgrp);
    if (p->pgrp)
        killgroup(p->pgrp, sig);
    if (echo)
        tty_echo(p, echo, kstrlen(echo));
    p->linelen = 0;
}

/* Signal characters; returns 1 if c was one (and is consumed). */
static short tty_signal(struct pipe *p, char c)
{
    if (p->sg.sg_flags & T_RAW)
        return 0;
    if (is_sc(c, p->tc.t_intrc))
        kill_signal(p, SIGINT, "^C\r\n");
    else if (is_sc(c, p->tc.t_quitc))
        kill_signal(p, SIGQUIT, "^\\\r\n");
    else if (is_sc(c, p->ltc.t_suspc))
        kill_signal(p, SIGTSTP, "^Z\r\n");
    else
        return 0;
    return 1;
}

/* Keyboard input arriving from the terminal window. */
static long tty_input(struct pipe *p, struct fifo *to, const char *buf, long n,
                      short nowait)
{
    char tmp[128];
    long i, k = 0, r;

    for (i = 0; i < n; i++) {
        char c = buf[i];
        if (p->lnext_in) {
            p->lnext_in = 0;            /* after ^V: as it is */
        } else if (!(p->sg.sg_flags & T_RAW)) {
            if (tty_signal(p, c))
                continue;
            if (is_sc(c, p->tc.t_stopc)) {
                p->stopped = 1;
                continue;
            }
            if (is_sc(c, p->tc.t_startc)) {
                p->stopped = 0;
                wakeup(&p->stopped);
                select_wake(&p->b);
                continue;
            }
            if (is_sc(c, p->ltc.t_lnextc))
                p->lnext_in = 1;        /* pass ^V on, the reader needs it too */
        }
        tmp[k++] = c;
        if (k == (long)sizeof(tmp)) {
            r = fifo_write(to, tmp, k, nowait, 1);
            if (r < 0)
                return i ? i : r;
            k = 0;
        }
    }
    if (k > 0) {
        r = fifo_write(to, tmp, k, nowait, 1);
        if (r < 0)
            return r;
    }
    return n;
}

/* Job control for the client side: 0 to go ahead, or an error.
 * As on MiNT it applies only to a process whose controlling terminal
 * (handle -1) is this terminal; other readers and writers just do I/O. */
static long tty_jobctl(struct pipe *p, short sig)
{
    struct proc *me = curproc, *q;
    struct fdesc *ct = getfd(me, -1);

    if (!p->pgrp || !me->pgrp || me->pgrp == p->pgrp)
        return 0;
    if (!ct || ct->ops != &pipe_ops || ((struct pend *)ct->data)->p != p)
        return 0;
    /* a foreground group that no longer exists: let the reader have it,
     * so a shell is never stopped by a job that has gone */
    {
        ushort sr = spl7();
        for (q = proclist; q; q = q->gnext)
            if (q->pgrp == p->pgrp && q->state != S_ZOMBIE && q->state != S_FREE)
                break;
        spl(sr);
    }
    if (!q) {
        p->pgrp = me->pgrp;
        return 0;
    }
    if (me->tk->sa[sig].handler == SIG_IGN || (me->sigmask & (1UL << sig)))
        return sig == SIGTTIN ? EACCDN : 0;
    killgroup(me->pgrp, sig);
    return EINTR;
}

/* Client side read on a pseudo terminal. */
static long tty_read(struct pipe *p, char *buf, long n, short nowait)
{
    short flags = p->sg.sg_flags;
    long r;
    char c;

    if ((r = tty_jobctl(p, SIGTTIN)) != 0)
        return r;
    if ((flags & (T_RAW | T_CBREAK)) == 0) {
        /* cooked: hand out a completed line, assembling one if needed */
        while (p->readypos >= p->readylen) {
            short literal = 0;

            r = fifo_read(&p->a, &c, 1, nowait);
            if (r <= 0)
                return r;
            if (p->lnext_rd) {
                p->lnext_rd = 0;
                literal = 1;
            }
            if (!literal) {
                if (tty_signal(p, c))
                    continue;
                if (is_sc(c, p->ltc.t_lnextc)) {
                    p->lnext_rd = 1;
                    continue;
                }
                if (is_sc(c, p->ltc.t_dsuspc)) {
                    kill_signal(p, SIGTSTP, "^Y\r\n");
                    continue;
                }
                if (c == '\r' && (flags & T_CRMODE))
                    c = '\n';
                if (is_sc(c, p->sg.sg_erase) || c == 127) {
                    rubout(p);
                    continue;
                }
                if (is_sc(c, p->sg.sg_kill)) {
                    while (p->linelen > 0)
                        rubout(p);
                    continue;
                }
                if (is_sc(c, p->ltc.t_werasc)) {
                    while (p->linelen > 0 && p->line[p->linelen - 1] == ' ')
                        rubout(p);
                    while (p->linelen > 0 && p->line[p->linelen - 1] != ' ')
                        rubout(p);
                    continue;
                }
                if (is_sc(c, p->ltc.t_rprntc)) {
                    tty_echo(p, "^R\r\n", 4);
                    tty_echo(p, p->line, p->linelen);
                    continue;
                }
                if (is_sc(c, p->tc.t_eofc)) {
                    kmemcpy(p->ready, p->line, p->linelen);
                    p->readylen = p->linelen;
                    p->readypos = 0;
                    p->linelen = 0;
                    if (p->readylen == 0)
                        return 0;           /* ^D on an empty line: EOF */
                    break;
                }
                if (c == '\n') {
                    tty_echo(p, "\r\n", 2);
                    kmemcpy(p->ready, p->line, p->linelen);
                    p->ready[p->linelen] = '\n';
                    p->readylen = p->linelen + 1;
                    p->readypos = 0;
                    p->linelen = 0;
                    break;
                }
            }
            if (p->linelen < (short)sizeof(p->line) - 1) {
                p->line[p->linelen++] = c;
                tty_echo1(p, c);
            }
        }
        r = p->readylen - p->readypos;
        if (r > n)
            r = n;
        kmemcpy(buf, p->ready + p->readypos, r);
        p->readypos += (short)r;
        return r;
    }

    /* cbreak or raw: whatever has arrived, at least one byte */
    for (;;) {
        long i, k = 0;
        r = fifo_read(&p->a, buf, n, nowait);
        if (r <= 0)
            return r;
        for (i = 0; i < r; i++) {
            c = buf[i];
            if (!(flags & T_RAW)) {
                if (p->lnext_rd) {
                    p->lnext_rd = 0;
                } else {
                    if (tty_signal(p, c))
                        continue;
                    if (is_sc(c, p->ltc.t_lnextc)) {
                        p->lnext_rd = 1;
                        continue;
                    }
                    if (is_sc(c, p->ltc.t_dsuspc)) {
                        kill_signal(p, SIGTSTP, NULL);
                        continue;
                    }
                    if (c == '\r' && (flags & T_CRMODE))
                        c = '\n';
                }
            }
            buf[k++] = c;
        }
        if (k) {
            if (!(flags & T_RAW)) {
                long j;
                for (j = 0; j < k; j++)
                    tty_echo1(p, buf[j]);
            }
            return k;
        }
    }
}

/* Client side write on a pseudo terminal: NL -> CR NL unless raw. */
static long tty_write(struct pipe *p, const char *buf, long n, short nowait)
{
    char tmp[256];
    long i, k = 0, r;

    if ((p->sg.sg_flags & T_TOSTOP) && (r = tty_jobctl(p, SIGTTOU)) != 0)
        return r;
    if ((p->sg.sg_flags & T_RAW) || !(p->sg.sg_flags & T_CRMODE))
        return fifo_write(&p->b, buf, n, nowait, 1);
    for (i = 0; i < n; i++) {
        if (buf[i] == '\n' && (i == 0 || buf[i - 1] != '\r'))
            tmp[k++] = '\r';
        tmp[k++] = buf[i];
        if (k >= (long)sizeof(tmp) - 2 || i == n - 1) {
            r = fifo_write(&p->b, tmp, k, nowait, 1);
            if (r < 0)
                return i ? i : r;
            k = 0;
        }
    }
    return n;
}

/* Server side read (the window fetching output): waits while ^S holds
 * the output. */
static long tty_output(struct pipe *p, struct fifo *from, char *buf, long n,
                       short nowait)
{
    ushort sr = spl7();
    while (p->stopped) {
        if (nowait) {
            spl(sr);
            return 0;
        }
        if (sleep(&p->stopped, S_WAIT) == EINTR) {
            spl(sr);
            return EINTR;
        }
    }
    spl(sr);
    return fifo_read(from, buf, n, nowait);
}

/* DEBUG_LEVEL=4: show what goes through pipes and terminals */
static void trace_data(const char *what, struct pipe *p, const char *buf, long n)
{
    char hex[3 * 12 + 1];
    short i, k = 0;
    static const char digits[] = "0123456789abcdef";

    if (debug_level < 4 || n <= 0)
        return;
    for (i = 0; i < n && i < 12; i++) {
        uchar c = (uchar)buf[i];
        hex[k++] = digits[c >> 4];
        hex[k++] = digits[c & 15];
        hex[k++] = ' ';
    }
    hex[k] = 0;
    kdebug(4, "%d: %s %s %ld: %s%s", curproc->tgid, what,
           p->named ? p->name : "(pipe)", n, hex, n > 12 ? "..." : "");
}

/* ---------------- file descriptor operations ---------------- */

static long pipe_read(struct fdesc *f, char *buf, long n)
{
    struct pend *e = f->data;
    short nowait = (f->flags & O_NDELAY) != 0;
    long r;

    if (e->p->tty && e->client)
        r = tty_read(e->p, buf, n, nowait);
    else if (e->p->tty)
        r = tty_output(e->p, RFIFO(e), buf, n, nowait);
    else
        r = fifo_read(RFIFO(e), buf, n, nowait);
    trace_data(e->client ? "read(client)" : "read(server)", e->p, buf, r);
    return r;
}

static long pipe_write(struct fdesc *f, const char *buf, long n)
{
    struct pend *e = f->data;
    short nowait = (f->flags & O_NDELAY) != 0;

    trace_data(e->client ? "write(client)" : "write(server)", e->p, buf, n);
    if (e->p->tty && e->client)
        return tty_write(e->p, buf, n, nowait);
    if (e->p->tty)
        return tty_input(e->p, WFIFO(e), buf, n, nowait);
    return fifo_write(WFIFO(e), buf, n, nowait, 1);
}

/* Seeking a pipe is meaningless; a terminal answers 0 like the console,
 * since stdio checks the position of every stream it writes to. */
static long pipe_lseek(struct fdesc *f, long w, short how)
{
    struct pend *e = f->data;
    (void)w; (void)how;
    return e->p->tty ? 0 : EACCDN;
}

static long pipe_ioctl(struct fdesc *f, short cmd, void *arg)
{
    struct pend *e = f->data;
    struct pipe *p = e->p;

    switch (cmd) {
    case FIONREAD:
        /* output held by ^S counts as nothing to read, so a window that
         * polls with Finstat never blocks reading and can still take ^Q */
        if (p->tty && !e->client && p->stopped)
            *(long *)arg = 0;
        else
            *(long *)arg = RFIFO(e)->count +
                           ((p->tty && e->client) ? p->readylen - p->readypos : 0);
        return E_OK;
    case FIONWRITE:
        *(long *)arg = PIPESIZ - WFIFO(e)->count;
        return E_OK;
    }
    if (!p->tty) {
        /* A named, two-way pipe becomes a pseudo terminal the first time
         * the program on the client side asks for terminal operations on
         * it.  Terminal windows (MSTerm, SprWin, TosWin) create their
         * pipes in many ways; programs that are not terminal aware, such
         * as the AES message pipes, never ask, so they stay raw. */
        if (!p->named || p->oneway || !e->client ||
            (((ushort)cmd >> 8) != 'T'))
            return EINVFN;
        p->tty = 1;
        kdebug(2, "%d: U:\\PIPE\\%s is now a terminal", curproc->tgid, p->name);
    }
    if (debug_level >= 3) {
        const uchar *a = (const uchar *)arg;
        if (cmd == TIOCSETN)
            kdebug(3, "%d: %s TIOCSETN erase %x kill %x flags %x", curproc->tgid,
                   p->name, a[2], a[3], ((struct sgttyb *)arg)->sg_flags);
        else if (cmd == TIOCSETC || cmd == TIOCSLTC)
            kdebug(3, "%d: %s %s %x %x %x %x %x %x", curproc->tgid, p->name,
                   cmd == TIOCSETC ? "TIOCSETC" : "TIOCSLTC",
                   a[0], a[1], a[2], a[3], a[4], a[5]);
        else
            kdebug(4, "%d: %s tty ioctl %x", curproc->tgid, p->name, cmd);
    }
    switch (cmd) {
    case TIOCGETP:  *(struct sgttyb *)arg = p->sg;  return E_OK;
    case TIOCSETN:  p->sg = *(struct sgttyb *)arg;  return E_OK;
    case TIOCGETC:  *(struct tchars *)arg = p->tc;  return E_OK;
    case TIOCSETC:  p->tc = *(struct tchars *)arg;  return E_OK;
    case TIOCGLTC:  *(struct ltchars *)arg = p->ltc; return E_OK;
    case TIOCSLTC:  p->ltc = *(struct ltchars *)arg; return E_OK;
    case TIOCGPGRP: *(long *)arg = p->pgrp;         return E_OK;
    case TIOCSPGRP: p->pgrp = (short)*(long *)arg;  return E_OK;
    case TIOCGWINSZ: *(struct winsize *)arg = p->ws; return E_OK;
    case TIOCSWINSZ:
        p->ws = *(struct winsize *)arg;
        if (p->pgrp)
            killgroup(p->pgrp, SIGWINCH);
        return E_OK;
    case TIOCFLUSH: {
        char junk[64];
        p->linelen = 0;
        p->readylen = p->readypos = 0;
        while (fifo_read(&p->a, junk, sizeof(junk), 1) > 0)
            ;                           /* typed-ahead input too */
        return E_OK;
    }
    case TIOCGFLAGS:
        *(long *)arg = 0;
        return E_OK;
    case TIOCSFLAGS:
        return E_OK;
    case TIOCSTOP:
        p->stopped = 1;
        return E_OK;
    case TIOCSTART:
        p->stopped = 0;
        wakeup(&p->stopped);
        select_wake(&p->b);
        return E_OK;
    default:
        return EINVFN;
    }
}

static void counts(struct pend *e, short flags, short d)
{
    ushort sr = spl7();
    short acc = flags & O_ACCMODE;
    if (acc != O_WRONLY)
        RFIFO(e)->readers += d;
    if (acc != O_RDONLY) {
        WFIFO(e)->writers += d;
        if (d > 0)
            WFIFO(e)->unopened = 0;
    }
    e->p->opens += d;
    spl(sr);
}

static long pipe_close(struct fdesc *f, short pid)
{
    struct pend *e = f->data;
    struct pipe *p = e->p;
    (void)pid;

    counts(e, f->flags, -1);
    if (p->tty && !e->client && p->pgrp) {
        kdebug(2, "%s: terminal closed, SIGHUP to group %d", p->name, p->pgrp);
        killgroup(p->pgrp, SIGHUP);     /* the window went away */
        p->pgrp = 0;
    }
    p->stopped = 0;
    wakeup(&p->stopped);
    wakeup(DATA_CHAN(&p->a));
    wakeup(SPACE_CHAN(&p->a));
    wakeup(DATA_CHAN(&p->b));
    wakeup(SPACE_CHAN(&p->b));
    select_wake(&p->a);
    select_wake(&p->b);
    if (p->opens <= 0) {
        if (p->named) {
            struct pipe **pp;
            ushort sr = spl7();
            for (pp = &named_pipes; *pp; pp = &(*pp)->next)
                if (*pp == p) {
                    *pp = p->next;
                    break;
                }
            spl(sr);
        }
        kfree(p);
    }
    kfree(e);
    return E_OK;
}

static long pipe_select(struct fdesc *f, short mode)
{
    struct pend *e = f->data;
    struct fifo *r = RFIFO(e), *w = WFIFO(e);

    if (mode == 0) {
        if (e->p->tty && e->client && e->p->readypos < e->p->readylen)
            return 1;
        if (e->p->tty && !e->client && e->p->stopped)
            return 0;                   /* output held by ^S */
        return r->count > 0 || (r->writers <= 0 && !r->unopened);
    }
    return w->count < PIPESIZ || w->readers <= 0;
}

struct devops pipe_ops = {
    "pipe", pipe_read, pipe_write, pipe_lseek, pipe_ioctl, pipe_close,
    pipe_select, NULL, 0
};

/* the FIFOs an Fselect on this pipe end may be woken by */
short pipe_selkeys(struct fdesc *f, void **keys)
{
    struct pend *e = f->data;
    keys[0] = &e->p->a;
    keys[1] = &e->p->b;
    return 2;
}

short pipe_is(struct fdesc *f)
{
    return f->ops == &pipe_ops;
}

short pipe_is_tty(struct fdesc *f)
{
    return pipe_is(f) && ((struct pend *)f->data)->p->tty;
}

static struct pipe *pipe_new(void)
{
    struct pipe *p = kcalloc(sizeof(struct pipe));
    if (!p)
        return NULL;
    p->sg.sg_erase = 8;
    p->sg.sg_kill = 21;
    p->sg.sg_flags = T_ECHO | T_CRMODE;
    p->tc.t_intrc = 3;
    p->tc.t_quitc = 28;
    p->tc.t_startc = 17;
    p->tc.t_stopc = 19;
    p->tc.t_eofc = 4;
    p->tc.t_brkc = -1;
    p->ltc.t_suspc = 26;
    p->ltc.t_dsuspc = 25;
    p->ltc.t_rprntc = 18;
    p->ltc.t_flushc = 15;
    p->ltc.t_werasc = 23;
    p->ltc.t_lnextc = 22;
    p->ws.ws_row = 25;
    p->ws.ws_col = 80;
    return p;
}

static struct fdesc *end_new(struct pipe *p, short client, short mode)
{
    struct fdesc *f = fdesc_new(&pipe_ops, mode);
    struct pend *e = kmalloc(sizeof(struct pend));

    if (!f || !e) {
        kfree(f);
        kfree(e);
        return NULL;
    }
    e->p = p;
    e->client = client;
    f->data = e;
    counts(e, mode, 1);
    return f;
}

/* for lsof.  Interrupts are off */
void pipe_name(struct fdesc *f, char *out)
{
    struct pipe *p = ((struct pend *)f->data)->p;

    if (p->named)
        ksprintf(out, "U:\\PIPE\\%s", p->name);
    else
        ksprintf(out, "%lx", (long)p);      /* both ends have the same number */
}

long f_pipe(short *fds)
{
    struct pipe *p = pipe_new();
    struct fdesc *r, *w;
    long hr, hw;

    if (!p)
        return ENSMEM;
    p->oneway = 1;
    hr = fd_alloc(curproc, 6);
    hw = hr < 0 ? hr : fd_alloc(curproc, (short)(hr + 1));
    if (hr < 0 || hw < 0) {
        kfree(p);
        return ENHNDL;
    }
    r = end_new(p, 1, O_RDONLY);
    w = r ? end_new(p, 0, O_WRONLY) : NULL;
    if (!w) {
        if (r)
            fdesc_put(r, curproc->tgid);     /* frees the pipe */
        else
            kfree(p);
        return ENSMEM;
    }
    setfd(curproc, (short)hr, r);
    setfd(curproc, (short)hw, w);
    fds[0] = (short)hr;
    fds[1] = (short)hw;
    return E_OK;
}

/* returns a struct fdesc * (as long) or an error */
long pipe_open_named(const char *name, short mode, short create, short attr)
{
    struct pipe *p;
    struct fdesc *f;
    ushort sr;

    if (kstrlen(name) >= 31 || kstrchr(name, '\\'))
        return EFILNF;
    sr = spl7();
    for (p = named_pipes; p; p = p->next)
        if (!kstricmp(p->name, name))
            break;
    if (create) {
        if (p) {
            spl(sr);
            return EACCDN;
        }
        spl(sr);
        p = pipe_new();
        if (!p)
            return ENSMEM;
        kstrcpy(p->name, name);
        p->named = 1;
        p->oneway = (attr & 0x01) != 0;
        /* FA_SYSTEM: a terminal.  (FA_HIDDEN, 0x02, is something else.) */
        p->tty = (attr & 0x04) || !kstrnicmp(name, "TTY", 3);
        f = end_new(p, 0, O_RDWR);
        if (!f) {
            kfree(p);
            return ENSMEM;
        }
        /* MiNT: the server's first read waits for a client to connect
         * and write, rather than returning end of file at once */
        RFIFO((struct pend *)f->data)->unopened = 1;
        sr = spl7();
        p->next = named_pipes;
        named_pipes = p;
        spl(sr);
        return (long)f;
    }
    if (!p) {
        spl(sr);
        return EFILNF;
    }
    spl(sr);
    f = end_new(p, 1, mode);
    if (!f)
        return ENSMEM;
    return (long)f;
}

short pipe_name_at(short i, char *name)
{
    struct pipe *p;
    for (p = named_pipes; p && i > 0; p = p->next, i--)
        ;
    if (!p)
        return 0;
    kstrcpy(name, p->name);
    return 1;
}

/* used by the console capture: is anybody still reading? */
short pipe_readers(struct fdesc *f)
{
    struct pend *e = f->data;
    return WFIFO(e)->readers;
}

/* non-blocking write for the console capture; returns bytes taken */
long pipe_write_nb(struct fdesc *f, const char *buf, long n)
{
    struct pend *e = f->data;
    long r = fifo_write(WFIFO(e), buf, n, 1, 0);
    return r < 0 ? 0 : r;
}

/*
 * Tell the user something: an AES alert string goes to the pipe
 * U:\\PIPE\\ALERT, which ALERT.ACC (or another program) has created and
 * reads.  Text that is no alert string yet is split into lines.  Returns 0
 * if nobody is listening.  A message for a full pipe is lost.
 */
#define ALERT_LINE  30
#define ALERT_LINES 5

short kalert(const char *msg)
{
    char buf[ALERT_LINE * ALERT_LINES + 40];
    const char *word;
    short n = 0, line = 0, lines = 1, len;
    struct fdesc *f;
    struct fifo *q;
    long r;

    if (msg[0] == '[')
    {
        for (; msg[n] && n < (short)sizeof(buf) - 1; n++)
            buf[n] = msg[n];
    }
    else
    {
        kstrcpy(buf, "[1][");
        n = 4;
        while (*msg)
        {
            while (*msg && (uchar)*msg <= ' ')
                msg++;
            for (word = msg, len = 0; (uchar)*msg > ' '; msg++)
                len++;
            if (!len)
                break;
            if (len > ALERT_LINE)
                len = ALERT_LINE;
            if (line && line + 1 + len > ALERT_LINE)
            {
                if (++lines > ALERT_LINES)
                    break;
                buf[n++] = '|';
                line = 0;
            }
            if (line)
            {
                buf[n++] = ' ';
                line++;
            }
            line += len;
            for (; len; len--, word++)
                buf[n++] = (*word == '|' || *word == '[' || *word == ']') ? '/' : *word;
        }
        kstrcpy(buf + n, "][ OK ]");
        n += 7;
    }
    buf[n++] = '\0';

    r = pipe_open_named("ALERT", O_WRONLY, 0, 0);
    if (r <= 0)
        return 0;
    f = (struct fdesc *)r;
    q = WFIFO((struct pend *)f->data);
    if (q->readers <= 0)
        n = 0;
    else if (PIPESIZ - q->count >= n)
        pipe_write_nb(f, buf, n);
    fdesc_put(f, curproc->tgid);
    return n != 0;
}

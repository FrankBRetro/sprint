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
 * audio.c - sound of several programs at once: U:\DEV\AUDIO, and the sound
 * calls of the XBIOS (128 to 141).
 *
 * Whoever opens U:\DEV\AUDIO has a sound of his own there, with a rate, a
 * format and a volume of its own (include/spraudio.h), and writes to it; a
 * write waits while there is enough.  The XBIOS calls are the Falcon's, and
 * each process has them for itself: Locksnd() is never refused because of
 * somebody else.
 *
 * The mixing is behind au_call(), which never waits.  In SpriNTtoMac that
 * is the Mac, through a native feature (host/audio.c there).  Without it the
 * device does not exist, and the XBIOS calls are the ROM's.
 *
 * Whoever has to wait sleeps on au_chan; the timer asks 200 times a second
 * while somebody does (compare net.c).
 */

#include "sprint.h"
#include "../include/spraudio.h"

#define NF_AUDIO 100

enum { AU_THERE, AU_OPEN, AU_CLOSE, AU_WRITE, AU_ROOM, AU_CHANGED, AU_RATE, AU_FORMAT, AU_CHANNELS,
       AU_VOLUME, AU_PAUSE, AU_FLUSH, AU_WAITING, AU_PLAYED, AU_LENGTH, AU_BUFFER, AU_PLAY, AU_PLACE,
       AU_MASTER, AU_LIST, AU_VOLUME_OF, AU_KILL };

struct auop {
    long code, h, a, b, c;
};

/* what a process has done with the XBIOS */
struct xsound {
    struct xsound *next;
    short tgid;
    long h;                     /* the stream, 0: none yet */
    short locked;
    short mode;                 /* 0 8 bits stereo, 1 16 bits stereo, 2 8 bits mono */
    short prescale;             /* 0: as on the STE, with ... */
    short steps;                /* ... this one of its four rates */
    short clock;                /* 0: 25.175 MHz, 1: another one, 2: 32 MHz */
    short tell;                 /* bit 0 timer A, bit 1 MFP's line 7 */
    short cmd[7];
};

struct devops au_ops;
extern long nf_feature;
long nf(short op, long a, long b);

static short there;             /* 0: not asked yet, 1: yes, -1: no */
static volatile short armed;
static char au_chan;
static struct xsound *xsounds;

static long au_call(short code, long h, long a, long b)
{
    struct auop o;

    o.code = code;
    o.h = h;
    o.a = a;
    o.b = b;
    o.c = 0;
    return nf(NF_AUDIO, (long)&o, 0);
}

short au_there(void)
{
    if (!there)
        there = nf_feature && au_call(AU_THERE, 0, 0, 0) == 1 ? 1 : -1;
    return there > 0;
}

void au_tick(void)
{
    long r;

    if (!armed)
        return;
    r = au_call(AU_CHANGED, 0, 0, 0);
    if (r == 2)
        armed = 0;
    if (r == 1) {
        wakeup(&au_chan);
        select_wake(NULL);
    }
}

/* ---------- U:\DEV\AUDIO ---------- */

#define H(f) ((long)(f)->data)

long au_dev_open(struct fdesc **out)
{
    struct fdesc *f;
    long h;

    if (!au_there())
        return EFILNF;
    h = au_call(AU_OPEN, 0, (long)curproc->name, curproc->tgid);
    if (h < 0)
        return h;
    f = fdesc_new(&au_ops, O_WRONLY);
    if (!f) {
        au_call(AU_KILL, h, 0, 0);
        return ENSMEM;
    }
    f->data = (void *)h;
    *out = f;
    return E_OK;
}

static long au_wait(void)
{
    armed = 1;
    return sleep(&au_chan, S_WAIT);
}

static long au_write(struct fdesc *f, const char *buf, long n)
{
    long done = 0, r;
    ushort sr;

    if (n < 0)
        return ERANGE;
    while (done < n) {
        sr = spl7();
        r = au_call(AU_WRITE, H(f), (long)buf + done, n - done);
        if (r == EAGAIN && !(f->flags & O_NDELAY)) {
            r = au_wait();
            spl(sr);
            if (r == EINTR)
                return done ? done : EINTR;
            continue;
        }
        spl(sr);
        if (r < 0)
            return done || r == EAGAIN ? done : r;
        done += r;
    }
    return done;
}

static long au_read(struct fdesc *f, char *buf, long n)
{
    return EACCDN;
}

static long au_lseek(struct fdesc *f, long where, short how)
{
    return 0;
}

static long au_close(struct fdesc *f, short pid)
{
    if (f->links <= 0)
        au_call(AU_CLOSE, H(f), 0, 0);
    return E_OK;
}

static long au_select(struct fdesc *f, short mode)
{
    ushort sr;
    long r;

    if (!mode)
        return 0;
    sr = spl7();
    r = au_call(AU_ROOM, H(f), 1, 0);
    if (!r)
        armed = 1;
    spl(sr);
    return r > 0;
}

/* until all of it has been heard */
static long au_drain(struct fdesc *f)
{
    long left, r, was = -1, same = 0;

    while ((left = au_call(AU_WAITING, H(f), 0, 0)) > 0) {
        ushort sr;

        if (au_call(AU_PAUSE, H(f), -1, 0))
            return EAGAIN;
        same = left == was ? same + 1 : 0;
        if (same > 100)                         /* nobody listens */
            return ETIMEDOUT;
        was = left;
        sr = spl7();
        r = sleep_timeout(&au_chan, 4);
        spl(sr);
        if (r == EINTR)
            return EINTR;
    }
    return E_OK;
}

static long au_ioctl(struct fdesc *f, short cmd, void *arg)
{
    static const char code[] = { AU_RATE, AU_FORMAT, AU_CHANNELS, AU_VOLUME, AU_PAUSE, AU_LENGTH };
    long *l = arg;
    long r;

    switch (cmd) {
    case (short)AUDIO_RATE: case (short)AUDIO_FORMAT: case (short)AUDIO_CHANNELS:
    case (short)AUDIO_VOLUME: case (short)AUDIO_PAUSE: case (short)AUDIO_LENGTH:
        r = au_call(code[(uchar)cmd - (uchar)AUDIO_RATE], H(f), *l, 0);
        if (r < 0)
            return r;
        *l = r;
        return E_OK;
    case (short)AUDIO_FLUSH:
        return au_call(AU_FLUSH, H(f), 0, 0);
    case (short)AUDIO_DRAIN:
        return au_drain(f);
    case (short)AUDIO_WAITING:
        *l = au_call(AU_WAITING, H(f), 0, 0);
        return E_OK;
    case (short)AUDIO_PLAYED:
        *l = au_call(AU_PLAYED, H(f), 0, 0);
        return E_OK;
    case (short)AUDIO_MASTER:
        *l = au_call(AU_MASTER, 0, *l, 0);
        return E_OK;
    case (short)AUDIO_LIST:
        return au_call(AU_LIST, 0, *l, (long)arg);
    case (short)AUDIO_VOLUME_OF:
        r = au_call(AU_VOLUME_OF, 0, l[0], l[1]);
        if (r < 0)
            return r;
        l[1] = r;
        return E_OK;
    case FIONREAD:
        *l = 0;
        return E_OK;
    case FIONWRITE:
        *l = au_call(AU_ROOM, H(f), 0, 0);
        return E_OK;
    }
    return EINVFN;
}

struct devops au_ops = {
    "audio", au_read, au_write, au_lseek, au_ioctl, au_close, au_select, NULL, 0
};

/* ---------- the XBIOS calls ---------- */

#define SNDNOTLOCK -128
#define SNDLOCKED  -129

static struct xsound *mine(void)
{
    struct xsound *x;

    for (x = xsounds; x; x = x->next)
        if (x->tgid == curproc->tgid)
            return x;
    x = kmalloc(sizeof(*x));
    if (!x)
        return NULL;
    kmemset(x, 0, sizeof(*x));
    x->tgid = curproc->tgid;
    x->prescale = 1;
    x->steps = 3;
    x->next = xsounds;
    xsounds = x;
    return x;
}

static long play_stream(struct xsound *x)
{
    if (!x->h) {
        long h = au_call(AU_OPEN, 0, (long)curproc->name, curproc->tgid);
        if (h <= 0)
            return 0;
        x->h = h;
    }
    return x->h;
}

static void rate(struct xsound *x)
{
    static const ushort ste[] = { 6258, 12517, 25033, 50066 };
    long r;

    if (!x->h)
        return;
    if (x->prescale <= 0)
        r = ste[x->steps & 3];
    else
        r = (x->clock == 2 ? 32000000L : x->clock == 1 ? 22579200L : 25175000L) / 256 / (x->prescale + 1);
    au_call(AU_RATE, x->h, r, 0);
    au_call(AU_FORMAT, x->h, x->mode == 1 ? 16 : 8, 0);
    au_call(AU_CHANNELS, x->h, x->mode == 2 ? 1 : 2, 0);
}

static void loud(struct xsound *x)
{
    if (x->h)
        au_call(AU_VOLUME, x->h, (long)(256 - x->cmd[0] * 16 / 15) << 16 | (256 - x->cmd[1] * 16 / 15), 0);
}

/* 1: done, *r is the answer; 0: the ROM shall do it */
short au_xbios(short fn, ushort *args, long *r)
{
    struct xsound *x;
    short a = (short)args[1], b = (short)args[2];
    long *l;

    if (fn < 128 || fn > 141 || !au_there())
        return 0;
    x = mine();
    if (!x)
        return 0;
    *r = 0;
    switch (fn) {
    case 128:                                   /* Locksnd */
        *r = x->locked ? SNDLOCKED : 1;
        x->locked = 1;
        break;
    case 129:                                   /* Unlocksnd */
        *r = x->locked ? 0 : SNDNOTLOCK;
        x->locked = 0;
        break;
    case 130:                                   /* Soundcmd */
        if (a < 0 || a > 6) {
            *r = EBADRQ;
            break;
        }
        if (b != -1) {
            if (a == 6)
                x->steps = b & 3;
            else
                x->cmd[a] = a < 2 ? (b & 0xf0) : b;
            if (a == 6)
                rate(x);
            else if (a < 2)
                loud(x);
        }
        *r = a == 6 ? x->steps : x->cmd[a];
        break;
    case 131:                                   /* Setbuffer */
        if (a == 0 && play_stream(x))
            *r = au_call(AU_BUFFER, x->h, *(long *)(args + 2), *(long *)(args + 4));
        break;
    case 132:                                   /* Setmode */
        if (a < 0 || a > 2) {
            *r = EBADRQ;
            break;
        }
        x->mode = a;
        rate(x);
        break;
    case 135:                                   /* Setinterrupt */
        if (a == 0 || a == 1) {
            if (b & 1)
                x->tell |= 1 << a;
            else
                x->tell &= ~(1 << a);
            if (x->h) {
                long on = au_call(AU_PLAY, x->h, -1, 0);
                if (on)
                    au_call(AU_PLAY, x->h, on, x->tell);
            }
            armed = 1;
        }
        break;
    case 136:                                   /* Buffoper */
        if (a == -1) {
            *r = x->h ? au_call(AU_PLAY, x->h, -1, 0) : 0;
            break;
        }
        if (!play_stream(x))
            break;
        rate(x);
        loud(x);
        au_call(AU_PLAY, x->h, a & 3, x->tell);
        armed = 1;
        break;
    case 139:                                   /* Devconnect: src, dst, clock, prescale, protocol */
        if (a == 0) {
            x->clock = (short)args[3];
            x->prescale = (short)args[4];
            rate(x);
        }
        break;
    case 140:                                   /* Sndstatus */
        if (a == 1) {
            if (x->h)
                au_call(AU_PLAY, x->h, 0, 0);
            x->cmd[0] = x->cmd[1] = 0;
            x->tell = 0;
            loud(x);
        }
        break;
    case 141:                                   /* Buffptr */
        l = *(long **)(args + 1);
        l[0] = x->h ? au_call(AU_PLACE, x->h, 0, 0) : 0;
        l[1] = l[2] = l[3] = 0;
        break;
    }
    return 1;
}

/* a process has ended */
void au_exit(struct proc *p)
{
    struct xsound **q = &xsounds, *x;

    while ((x = *q) != NULL) {
        if (x->tgid != p->tgid) {
            q = &x->next;
            continue;
        }
        *q = x->next;
        if (x->h)
            au_call(AU_KILL, x->h, 0, 0);
        kfree(x);
    }
}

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
 * net.c - sockets: the GEMDOS calls of FreeMiNT (0x160 to 0x16e) and
 * U:\DEV\SOCKET, which programs made with the first MiNT-Net use.
 *
 * Here is what a program sees: handles, waiting, Fselect.  The network
 * itself is behind net_call(), which never waits: a provider does what it
 * can at once and says EAGAIN otherwise.  In SpriNTtoMac that is the Mac,
 * through a native feature (host/net.c there), so the machine has the Mac's
 * network and needs no addresses of its own; a stack that runs as a process
 * can take its place on a real machine.
 *
 * Whoever got an EAGAIN sleeps on net_chan.  While somebody does, the timer
 * asks the provider 200 times a second whether anything has changed.
 */

#include "sprint.h"

#define EPROTONOSUP  -305L
#define ESOCKTNOSUP  -306L
#define EOPNOTSUPP   -307L
#define EAFNOSUPPORT -309L
#define ENOTSOCK     -300L
#define ENOTCONN     -318L
#define ETIMEDOUT    -320L
#define EALREADY     -324L
#define EINPROGRESS  -325L
#define EAGAIN       -326L

#define NF_NET   96
#define MSG_DONTWAIT 0x80
#define MSG_WAITALL  0x40
#define SOCKETCALL (('S' << 8) | 100)
#define FIONBIO    (('F' << 8) | 8)

/* what a provider is asked */
enum { NET_THERE, NET_SOCKET, NET_CLOSE, NET_CONNECT, NET_BIND, NET_LISTEN,
       NET_ACCEPT, NET_SEND, NET_RECV, NET_SETOPT, NET_GETOPT, NET_PEER,
       NET_NAME, NET_SHUTDOWN, NET_READY, NET_AVAIL, NET_CHANGED };

struct netop {
    long code, sock, a, b, c, d, e;
};

struct sock {
    long h;                     /* the provider's number, -1: none yet */
    short type;                 /* 1 stream, 2 datagram, 3 raw */
    long rcvtmo, sndtmo;        /* ticks, 0: for ever */
};

struct iov { char *base; long len; };
struct msg {
    void *name; long namelen;
    struct iov *iov; long iovlen;
    void *control; long controllen;
    long flags;
};

extern struct devops net_ops;
extern long nf_feature;
long nf(short op, long a, long b);

static short there;             /* 0: not asked yet, 1: yes, -1: no */
static volatile short armed;    /* somebody waits */
static char net_chan;

static long net_call(short code, struct sock *s, long a, long b, long c, long d, long e)
{
    struct netop o;
    long r;

    o.code = code;
    o.sock = s ? s->h : 0;
    o.a = a; o.b = b; o.c = c; o.d = d; o.e = e;
    r = nf(NF_NET, (long)&o, 0);
    if (r == EAGAIN)
        armed = 1;
    return r;
}

static short net_there(void)
{
    if (!there)
        there = nf_feature && net_call(NET_THERE, NULL, 0, 0, 0, 0, 0) == 1 ? 1 : -1;
    return there > 0;
}

/* the timer: 1 something has changed, 2 nobody waits any more */
void net_tick(void)
{
    long r;

    if (!armed)
        return;
    r = net_call(NET_CHANGED, NULL, 0, 0, 0, 0, 0);
    if (r == 2)
        armed = 0;
    if (r) {
        wakeup(&net_chan);
        select_wake(NULL);
    }
}

static struct sock *getsock(short h, struct fdesc **fp)
{
    struct fdesc *f = getfd(curproc, h);

    if (fp)
        *fp = f;
    return f && f->ops == &net_ops ? f->data : NULL;
}

static long sock_err(short h)
{
    return getfd(curproc, h) ? ENOTSOCK : EIHNDL;
}

/* do it, and wait until it could be done, or for at most tmo ticks */
static long net_do(short nowait, long tmo, short code, struct sock *s,
                   long a, long b, long c, long d, long e)
{
    ulong until = ticks + tmo;
    long r;

    if (s->h < 0)
        return ENOTCONN;
    for (;;) {
        ushort sr = spl7();             /* nothing can change before we sleep */
        r = net_call(code, s, a, b, c, d, e);
        if (r != EAGAIN || nowait || (tmo && (long)(ticks - until) >= 0)) {
            spl(sr);
            return r;
        }
        r = tmo ? sleep_timeout(&net_chan, (long)(until - ticks)) : sleep(&net_chan, S_WAIT);
        spl(sr);
        if (r == EINTR)
            return EINTR;
    }
}

/* ---------- the handle ---------- */

static long nowait(struct fdesc *f, long flags)
{
    return (f->flags & O_NDELAY) || (flags & MSG_DONTWAIT);
}

static long send(struct fdesc *f, const char *buf, long n, long flags, void *to, long tolen)
{
    struct sock *s = f->data;
    long done = 0, r;

    if (n < 0)
        return ERANGE;
    /* all of it, as long as the program is willing to wait */
    do {
        r = net_do(nowait(f, flags), s->sndtmo, NET_SEND, s, (long)buf + done, n - done,
                   flags, (long)to, tolen);
        if (r < 0) {
            if (done)
                return done;
            if (r == EPIPE) {
                post_sig(curproc, SIGPIPE);
                return EPIPE;
            }
            return r;
        }
        done += r;
    } while (s->type == 1 && done < n && !nowait(f, flags));
    return done;
}

static long recv(struct fdesc *f, char *buf, long n, long flags, void *from, long *fromlen)
{
    struct sock *s = f->data;
    long done = 0, r;

    if (n < 0)
        return ERANGE;
    do {
        r = net_do(nowait(f, flags), s->rcvtmo, NET_RECV, s, (long)buf + done, n - done,
                   flags & ~MSG_WAITALL, (long)from, (long)fromlen);
        if (r < 0)
            return done ? done : r;
        done += r;
    } while ((flags & MSG_WAITALL) && s->type == 1 && r > 0 && done < n);
    return done;
}

static long net_read(struct fdesc *f, char *buf, long n)
{
    return recv(f, buf, n, 0, NULL, NULL);
}

static long net_write(struct fdesc *f, const char *buf, long n)
{
    return send(f, buf, n, 0, NULL, 0);
}

static long net_lseek(struct fdesc *f, long where, short how)
{
    return 0;
}

static long net_close(struct fdesc *f, short pid)
{
    struct sock *s = f->data;

    if (f->links > 0)
        return E_OK;
    if (s) {
        if (s->h >= 0)
            net_call(NET_CLOSE, s, 0, 0, 0, 0, 0);
        kfree(s);
        f->data = NULL;
    }
    return E_OK;
}

static long net_select(struct fdesc *f, short mode)
{
    struct sock *s = f->data;
    ushort sr;
    long r;

    if (s->h < 0)
        return 0;
    sr = spl7();
    r = net_call(NET_READY, s, mode, 0, 0, 0, 0);
    if (!r)
        armed = 1;
    spl(sr);
    return r != 0;
}

/* ---------- the calls ---------- */

static long new_handle(long host, short type)
{
    struct sock *s = kmalloc(sizeof(*s));
    struct fdesc *f = fdesc_new(&net_ops, O_RDWR);
    long h = fd_alloc(curproc, 6);

    if (!s || !f || h < 0) {
        kfree(s);
        kfree(f);
        return h < 0 ? h : ENSMEM;
    }
    kmemset(s, 0, sizeof(*s));
    s->h = host;
    s->type = type;
    f->data = s;
    setfd(curproc, (short)h, f);
    return h;
}

static long make(long domain, long type, long proto)
{
    if (domain != 2)
        return EAFNOSUPPORT;
    if (type < 1 || type > 3)
        return ESOCKTNOSUP;
    return net_call(NET_SOCKET, NULL, type, proto, 0, 0, 0);
}

long f_socket(long domain, long type, long proto)
{
    long r, h;

    if (!net_there())
        return EINVFN;
    r = make(domain, type, proto);
    if (r < 0)
        return r;
    h = new_handle(r, (short)type);
    if (h < 0) {
        struct sock s;
        s.h = r;
        net_call(NET_CLOSE, &s, 0, 0, 0, 0, 0);
    }
    return h;
}

long f_socketpair(long domain, long type, long proto, long *fds)
{
    return net_there() ? EOPNOTSUPP : EINVFN;
}

long f_accept(short h, void *addr, long *len)
{
    struct fdesc *f;
    struct sock *s = getsock(h, &f);
    long r, n;

    if (!s)
        return sock_err(h);
    r = net_do(nowait(f, 0), s->rcvtmo, NET_ACCEPT, s, (long)addr, (long)len, 0, 0, 0);
    if (r < 0)
        return r;
    n = new_handle(r, s->type);
    if (n < 0) {
        struct sock t;
        t.h = r;
        net_call(NET_CLOSE, &t, 0, 0, 0, 0, 0);
    }
    return n;
}

long f_connect(short h, void *addr, long len)
{
    struct fdesc *f;
    struct sock *s = getsock(h, &f);
    long r;

    if (!s)
        return sock_err(h);
    if (s->h < 0)
        return ENOTCONN;
    r = net_call(NET_CONNECT, s, (long)addr, len, 0, 0, 0);
    if (r != EAGAIN)
        return r;
    if (nowait(f, 0))
        return EINPROGRESS;
    r = net_do(0, s->sndtmo, NET_CONNECT, s, (long)addr, len, 0, 0, 0);
    return r == EAGAIN ? ETIMEDOUT : r;
}

/* those that never wait */
static long simple(short h, short code, long a, long b, long c, long d)
{
    struct sock *s = getsock(h, NULL);

    if (!s)
        return sock_err(h);
    return s->h < 0 ? ENOTCONN : net_call(code, s, a, b, c, d, 0);
}

long f_bind(short h, void *addr, long len)        { return simple(h, NET_BIND, (long)addr, len, 0, 0); }
long f_listen(short h, long backlog)              { return simple(h, NET_LISTEN, backlog, 0, 0, 0); }
long f_getpeername(short h, void *addr, long *l)  { return simple(h, NET_PEER, (long)addr, (long)l, 0, 0); }
long f_getsockname(short h, void *addr, long *l)  { return simple(h, NET_NAME, (long)addr, (long)l, 0, 0); }
long f_shutdown(short h, long how)                { return simple(h, NET_SHUTDOWN, how, 0, 0, 0); }

long f_sendto(short h, const void *buf, long n, long flags, void *to, long tolen)
{
    struct fdesc *f;

    return getsock(h, &f) ? send(f, buf, n, flags, to, tolen) : sock_err(h);
}

long f_recvfrom(short h, void *buf, long n, long flags, void *from, long *fromlen)
{
    struct fdesc *f;

    return getsock(h, &f) ? recv(f, buf, n, flags, from, fromlen) : sock_err(h);
}

static long total(const struct msg *m)
{
    long i, n = 0;

    for (i = 0; i < m->iovlen; i++) {
        if (m->iov[i].len < 0 || n + m->iov[i].len > 65536L)
            return -1;
        n += m->iov[i].len;
    }
    return n;
}

long f_sendmsg(short h, struct msg *m, long flags)
{
    struct fdesc *f;
    long i, n, at = 0, r;
    char *b;

    if (!getsock(h, &f))
        return sock_err(h);
    if (m->iovlen == 1)
        return send(f, m->iov[0].base, m->iov[0].len, flags, m->name, m->namelen);
    n = total(m);
    if (n < 0)
        return ERANGE;
    b = kmalloc(n + 2);
    if (!b)
        return ENSMEM;
    for (i = 0; i < m->iovlen; i++) {
        kmemcpy(b + at, m->iov[i].base, m->iov[i].len);
        at += m->iov[i].len;
    }
    r = send(f, b, n, flags, m->name, m->namelen);
    kfree(b);
    return r;
}

long f_recvmsg(short h, struct msg *m, long flags)
{
    struct fdesc *f;
    long i, n, at = 0, r;
    char *b;

    if (!getsock(h, &f))
        return sock_err(h);
    m->flags = 0;
    m->controllen = 0;
    if (m->iovlen == 1)
        return recv(f, m->iov[0].base, m->iov[0].len, flags, m->name, m->name ? &m->namelen : NULL);
    n = total(m);
    if (n < 0)
        return ERANGE;
    b = kmalloc(n + 2);
    if (!b)
        return ENSMEM;
    r = recv(f, b, n, flags, m->name, m->name ? &m->namelen : NULL);
    for (i = 0; i < m->iovlen && at < r; i++) {
        n = m->iov[i].len < r - at ? m->iov[i].len : r - at;
        kmemcpy(m->iov[i].base, b + at, n);
        at += n;
    }
    kfree(b);
    return r;
}

#define SOL_SOCKET 0xffffL

long f_setsockopt(short h, long level, long name, long *val, long len)
{
    struct sock *s = getsock(h, NULL);

    /* SO_RCVTIMEO, SO_SNDTIMEO: the waiting is done here */
    if (s && (level & 0xffff) == SOL_SOCKET && (name == 20 || name == 21) && len >= 8) {
        long t = val[0] > 1000000L ? 0 : val[0] * HZ + (val[1] + 1000000L / HZ - 1) / (1000000L / HZ);
        if (name == 20)
            s->rcvtmo = t;
        else
            s->sndtmo = t;
        return E_OK;
    }
    return simple(h, NET_SETOPT, level & 0xffff, name, (long)val, len);
}

long f_getsockopt(short h, long level, long name, long *val, long *len)
{
    return simple(h, NET_GETOPT, level & 0xffff, name, (long)val, (long)len);
}

/* ---------- U:\DEV\SOCKET ---------- */

long net_dev_open(struct fdesc **out)
{
    struct sock *s;
    struct fdesc *f;

    if (!net_there())
        return EFILNF;
    s = kmalloc(sizeof(*s));
    f = fdesc_new(&net_ops, O_RDWR);
    if (!s || !f) {
        kfree(s);
        kfree(f);
        return ENSMEM;
    }
    kmemset(s, 0, sizeof(*s));
    s->h = -1;
    f->data = s;
    *out = f;
    return E_OK;
}

#define W(i) (((short *)arg)[i])
#define L(i) (*(long *)((short *)arg + (i)))

/* lengths of addresses are words there */
static long shortlen(long r, short *to, long len)
{
    if (r >= 0 && to)
        *to = (short)len;
    return r;
}

/* the structures of mintsock.h, by their words */
static long old_call(struct fdesc *f, void *arg)
{
    struct sock *s = f->data;
    long r, len;

    if (W(0) == 0) {                            /* socket: domain, type, protocol */
        if (s->h >= 0)
            return EINVFN;
        r = make(W(1), W(2), W(3));
        if (r < 0)
            return r;
        s->h = r;
        s->type = W(2);
        return E_OK;
    }
    if (W(0) == 4) {                            /* accept: into another open U:\DEV\SOCKET */
        short *lp = (short *)L(3);
        len = lp ? *lp : 0;
        r = net_do(nowait(f, 0), s->rcvtmo, NET_ACCEPT, s, L(1), lp ? (long)&len : 0, 0, 0, 0);
        if (r < 0)
            return r;
        return shortlen(new_handle(r, s->type), lp, len);
    }
    if (s->h < 0)
        return ENOTCONN;
    switch (W(0)) {
    case 2:
        return net_call(NET_BIND, s, L(1), W(3), 0, 0, 0);
    case 3:
        return net_call(NET_LISTEN, s, W(1), 0, 0, 0, 0);
    case 5:
        r = net_call(NET_CONNECT, s, L(1), W(3), 0, 0, 0);
        if (r != EAGAIN)
            return r;
        if (nowait(f, 0))
            return EINPROGRESS;
        return net_do(0, 0, NET_CONNECT, s, L(1), W(3), 0, 0, 0);
    case 6:
    case 7: {
        short *lp = (short *)L(3);
        len = *lp;
        return shortlen(net_call(W(0) == 6 ? NET_NAME : NET_PEER, s, L(1), (long)&len, 0, 0, 0), lp, len);
    }
    case 8:
        return send(f, (char *)L(1), L(3), W(5), NULL, 0);
    case 9:
        return send(f, (char *)L(1), L(3), W(5), (void *)L(6), W(8));
    case 10:
        return recv(f, (char *)L(1), L(3), W(5), NULL, NULL);
    case 11: {
        short *lp = (short *)L(8);
        len = lp ? *lp : 0;
        r = recv(f, (char *)L(1), L(3), W(5), (void *)L(6), lp ? &len : NULL);
        return shortlen(r, lp, len);
    }
    case 12:
        return net_call(NET_SETOPT, s, W(1) & 0xffffL, W(2), L(3), L(5), 0);
    case 13:
        return net_call(NET_GETOPT, s, W(1) & 0xffffL, W(2), L(3), L(5), 0);
    case 14:
        return net_call(NET_SHUTDOWN, s, W(1), 0, 0, 0, 0);
    }
    return EINVFN;
}

static long net_ioctl(struct fdesc *f, short cmd, void *arg)
{
    struct sock *s = f->data;

    switch (cmd) {
    case (short)SOCKETCALL:
        return old_call(f, arg);
    case FIONREAD:
        *(long *)arg = s->h < 0 ? 0 : net_call(NET_AVAIL, s, 0, 0, 0, 0, 0);
        return E_OK;
    case FIONREAD + 1:                          /* FIONWRITE */
        *(long *)arg = net_select(f, 1) ? 4096 : 0;
        return E_OK;
    case FIONBIO:
        f->flags = *(long *)arg ? f->flags | O_NDELAY : f->flags & ~O_NDELAY;
        return E_OK;
    }
    return EINVFN;
}

struct devops net_ops = {
    "socket", net_read, net_write, net_lseek, net_ioctl, net_close,
    net_select, NULL, 0
};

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
 * procfs.c - U:\PROC, as in MiNT.
 *
 * One file per process, named "name.pid" with the pid as three digits
 * (e.g. MSH.004).  Fsfirst/Dreaddir/Fxattr give:
 *   size     memory the process owns
 *   attr     process state: 0x00 running, 0x01 ready, 0x20 waiting,
 *            0x21 waiting for I/O, 0x22 zombie, 0x24 stopped
 *   mode     S_IFMEM | 0644, index = pid, uid/gid of the process
 *   mtime    CPU time used, encoded as a DOS time
 * Opening a process file gives access to its memory (the file offset is
 * the address) and these Fcntl calls:
 *   PPROCADDR  address of a MiNT 1.08 style struct proc snapshot
 *   PBASEADDR  address of the basepage
 *   PCTXTSIZE  size of the saved context
 *   PGETFLAGS / PSETFLAGS  the program flags (prgflags)
 * Deleting a process file sends it SIGTERM.
 */

#include "sprint.h"

#define S_IFMEM   0140000
#define PPROCADDR (('P'<<8)|1)
#define PBASEADDR (('P'<<8)|2)
#define PCTXTSIZE (('P'<<8)|3)
#define PSETFLAGS (('P'<<8)|4)
#define PGETFLAGS (('P'<<8)|5)

static short proc_attr(struct proc *p)
{
    if (p == curproc)
        return 0x00;
    if (p->away)                        /* on another processor */
        return 0;
    switch (p->state) {
    case S_RUN:    return 0x00;
    case S_READY:  return 0x01;
    case S_WAIT:   return 0x20;
    case S_IOWAIT: return 0x21;
    case S_ZOMBIE: return 0x22;
    case S_STOP:   return 0x24;
    default:       return 0x20;
    }
}

static void proc_fname(struct proc *p, char *out)
{
    short i;
    for (i = 0; i < (p->pid < 10000 ? 8 : 7) && p->name[i]; i++)
        out[i] = (char)ktoupper(p->name[i]);
    out[i++] = '.';
    if (p->pid >= 10000)
        out[i++] = (char)('0' + p->pid / 10000);
    if (p->pid >= 1000)
        out[i++] = (char)('0' + (p->pid / 1000) % 10);
    out[i++] = (char)('0' + (p->pid / 100) % 10);
    out[i++] = (char)('0' + (p->pid / 10) % 10);
    out[i++] = (char)('0' + p->pid % 10);
    out[i] = 0;
}

/* U:\PROC listings go by pid, not by position in the process list: new
 * processes go to the front of that list, so counting positions while
 * processes come and go skipped some (ps missed xgem, msh ...).
 * *cursor is the lowest pid wanted; it is set to the pid returned. */
struct proc *proc_at_or_after(short *cursor)
{
    struct proc *p, *best = NULL;
    ushort sr = spl7();

    for (p = proclist; p; p = p->gnext)
        if (p->state != S_FREE && !p->leader && p->pid >= *cursor &&
            (!best || p->pid < best->pid))
            best = p;
    if (best)
        *cursor = best->pid;
    spl(sr);
    return best;
}

short procfs_entry(short *cursor, char *name, uchar *attr, long *size)
{
    struct proc *p;
    ushort sr = spl7();

    p = proc_at_or_after(cursor);
    if (!p) {
        spl(sr);
        return 0;
    }
    proc_fname(p, name);
    *attr = (uchar)proc_attr(p);
    *size = p->tk->memused;
    spl(sr);
    return 1;
}

/* "NAME.PID" (any name, the pid decides) -> process */
struct proc *procfs_lookup(const char *name)
{
    const char *dot = kstrrchr(name, '.');
    short pid = 0;

    if (!dot || !dot[1])
        return NULL;
    for (dot++; *dot >= '0' && *dot <= '9'; dot++)
        pid = pid * 10 + (*dot - '0');
    if (*dot)
        return NULL;
    return pid2proc(pid);
}

void procfs_xattr(struct proc *p, struct xattr *x)
{
    ulong t = TICKS2MS(p->usrtime + p->systime) / 1000;

    kmemset(x, 0, sizeof(*x));
    x->mode = S_IFMEM | 0644;
    x->index = p->pid;
    x->dev = 20;                 /* U: */
    x->nlink = 1;
    x->uid = p->uid;
    x->gid = p->gid;
    x->size = p->tk->memused;
    x->blksize = 1;
    x->nblocks = p->tk->memused;
    /* CPU seconds, encoded as a DOS time (2 s units) */
    x->mtime = x->atime = x->ctime = (short)(((t / 3600) << 11) |
                                             (((t / 60) % 60) << 5) |
                                             ((t % 60) / 2));
    x->attr = proc_attr(p);
}

/* ---------- open process files ---------- */

static struct proc *fd_proc(struct fdesc *f)
{
    struct proc *p = pid2proc((short)(long)f->data);
    return (p && p->state != S_ZOMBIE) ? p : NULL;
}

static long pf_read(struct fdesc *f, char *buf, long n)
{
    if (!fd_proc(f))
        return EIHNDL;
    kmemcpy(buf, (void *)f->pos, n);
    f->pos += n;
    return n;
}

static long pf_write(struct fdesc *f, const char *buf, long n)
{
    if (!fd_proc(f))
        return EIHNDL;
    kmemcpy((void *)f->pos, buf, n);
    f->pos += n;
    return n;
}

static long pf_lseek(struct fdesc *f, long where, short how)
{
    switch (how) {
    case 0: f->pos = where; break;
    case 1: f->pos += where; break;
    default: return ERANGE;
    }
    return f->pos;
}

/*
 * PPROCADDR: tools written for MiNT (ps, top, task managers) read the
 * public part of MiNT's struct proc at the returned address, at offset
 * 4 + 2 * PCTXTSIZE.  SpriNT's own structure is different, so we give
 * them a snapshot laid out as in MiNT 1.08, refreshed on every request.
 */
#define MINT_CTXT 340L           /* what PCTXTSIZE reports */

struct mint_proc_pub {           /* offsets from magic: pid 8, pri 24,
                                    wait_q 26, systime 32, curpri 66 */
    long   magic;
    void  *base;
    short  pid, ppid, pgrp;
    short  ruid, rgid;
    short  euid, egid;
    ushort memflags;
    short  pri;
    short  wait_q;
    long   wait_cond;
    ulong  systime, usrtime;     /* milliseconds */
    ulong  chldstime, chldutime;
    ulong  maxmem, maxdata, maxcore, maxcpu;
    short  domain;
    short  curpri;
    short  suid, sgid;
    char   name[9];
} PACKED2;

typedef char mint_pub_check[(offsetof(struct mint_proc_pub, pid) == 8 &&
    offsetof(struct mint_proc_pub, pri) == 24 &&
    offsetof(struct mint_proc_pub, wait_q) == 26 &&
    offsetof(struct mint_proc_pub, systime) == 32 &&
    offsetof(struct mint_proc_pub, usrtime) == 36 &&
    offsetof(struct mint_proc_pub, curpri) == 66) ? 1 : -1];

static short mint_wait_q(struct proc *p)
{
    if (p == curproc)
        return 0;                /* CURPROC_Q */
    if (p->away)                        /* on another processor */
        return 0;
    switch (p->state) {
    case S_RUN:    return 0;
    case S_READY:  return 1;     /* READY_Q   */
    case S_WAIT:   return 2;     /* WAIT_Q    */
    case S_IOWAIT: return 3;     /* IO_Q      */
    case S_ZOMBIE: return 4;     /* ZOMBIE_Q  */
    case S_STOP:   return 6;     /* STOP_Q    */
    default:       return 2;
    }
}

/* Fill in the public record. */
static void mint_fill(struct proc *p, struct mint_proc_pub *m)
{
    short i;

    m->magic = 0xabcdef98L;
    m->base = p->tk->base;
    m->pid = p->pid;
    m->ppid = p->ppid;
    m->pgrp = p->pgrp;
    m->ruid = p->uid;
    m->rgid = p->gid;
    m->euid = p->euid;
    m->egid = p->egid;
    m->memflags = p->tk->base ? (ushort)p->tk->base->p_flags : 0;
    m->pri = -p->nice;
    m->curpri = -p->nice;
    m->wait_q = mint_wait_q(p);
    m->wait_cond = (long)p->wchan;
    m->systime = TICKS2MS(p->systime);
    m->usrtime = TICKS2MS(p->usrtime);
    m->chldstime = TICKS2MS(p->chsys);
    m->chldutime = TICKS2MS(p->chusr);
    m->maxmem = p->tk->lim_mem;
    m->maxdata = p->tk->lim_data;
    m->maxcore = p->tk->lim_mem;
    m->maxcpu = p->lim_cpu;
    m->domain = p->domain;
    m->suid = p->uid;
    m->sgid = p->gid;
    for (i = 0; i < 8 && p->name[i]; i++)
        m->name[i] = p->name[i];
    m->name[i] = 0;
}

/*
 * The record is written twice: at offset 4 + 2 * PCTXTSIZE, where MiNT
 * 1.08's ps looks for it, and at offset 0, for tools that treat the
 * PPROCADDR result as &p->magic (as later kernels and several task
 * managers do).  The context area it overlays is not filled in by
 * SpriNT anyway.  Tools keep the address and read the memory directly,
 * so the records are refreshed regularly by process 0 (procfs_tick).
 */
static void mint_refresh(struct proc *p)
{
    struct mint_proc_pub m;

    mint_fill(p, &m);
    *(struct mint_proc_pub *)p->mintview = m;
    *(struct mint_proc_pub *)((char *)p->mintview + 4 + 2 * MINT_CTXT) = m;
}

static long mint_view(struct proc *p)
{
    long size = 4 + 2 * MINT_CTXT + sizeof(struct mint_proc_pub);

    if (!p->mintview) {
        void *v = kcalloc(size);  /* we hold the big lock */
        if (!v)
            return 0;
        p->mintview = v;           /* single store: safe against the tick */
    }
    mint_refresh(p);
    return (long)p->mintview;
}

/* Called by process 0 five times a second, holding the big lock:
 * keep the snapshots that tools are watching current. */
void procfs_tick(void)
{
    struct proc *p;

    for (p = proclist; p; p = p->gnext)
        if (p->mintview)
            mint_refresh(p);
}

static long pf_ioctl(struct fdesc *f, short cmd, void *arg)
{
    struct proc *p = fd_proc(f);

    if (!p)
        return EIHNDL;
    switch (cmd) {
    case PPROCADDR: {
        long a = mint_view(p);
        *(long *)arg = a;
        if (a)
            kdebug(3, "procfs: pid %d record %lx, pid at +8 = %d, at +%ld = %d",
                   p->pid, a, *(short *)(a + 8), 4 + 2 * MINT_CTXT + 8,
                   *(short *)(a + 4 + 2 * MINT_CTXT + 8));
        return E_OK;
    }
    case PBASEADDR: *(long *)arg = (long)p->tk->base; return E_OK;
    case PCTXTSIZE: *(long *)arg = MINT_CTXT; return E_OK;
    case PGETFLAGS: *(long *)arg = p->tk->base ? p->tk->base->p_flags : 0; return E_OK;
    case PSETFLAGS:
        if (p->tk->base)
            p->tk->base->p_flags = *(long *)arg;
        return E_OK;
    case FSTAT:     procfs_xattr(p, (struct xattr *)arg); return E_OK;
    case FIONREAD:  *(long *)arg = 0x7fffffffL; return E_OK;
    case FIONWRITE: *(long *)arg = 0x7fffffffL; return E_OK;
    default:        return EINVFN;
    }
}

static long pf_close(struct fdesc *f, short pid)
{
    (void)f; (void)pid;
    return E_OK;
}

static long pf_select(struct fdesc *f, short mode)
{
    (void)f; (void)mode;
    return 1;
}

struct devops procfs_ops = {
    "procfs", pf_read, pf_write, pf_lseek, pf_ioctl, pf_close, pf_select,
    NULL, 0
};

struct fdesc *procfs_open(struct proc *p, short mode)
{
    struct fdesc *f = fdesc_new(&procfs_ops, mode);
    if (f) {
        f->data = (void *)(long)p->pid;
        f->drv = 20;
    }
    return f;
}

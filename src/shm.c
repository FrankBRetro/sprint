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
 * shm.c - U:\SHM, MiNT shared memory.
 *
 *   fd = Fcreate("U:\\SHM\\NAME", 0);
 *   blk = Mxalloc(size, 0x20 | 3);        global memory
 *   Fcntl(fd, blk, SHMSETBLK);            NAME now stands for blk
 *   ... any process:
 *   fd = Fopen("U:\\SHM\\NAME", 2);
 *   blk = Fcntl(fd, 0L, SHMGETBLK);       blk is mapped into this process
 *
 * The name holds a reference to the block, so it outlives the process
 * that made it, until Fdelete("U:\\SHM\\NAME") and the last Mfree.
 * The file can also be read and written: it is the block's contents.
 */

#include "sprint.h"

#define SHMGETBLK (('M' << 8) | 0)
#define SHMSETBLK (('M' << 8) | 1)

struct shm {
    struct shm *next;
    char name[32];
    struct mregion *reg;
    short opens;
    short deleted;
    ushort time, date;
};

static struct shm *shmlist;

static struct shm *find(const char *name)
{
    struct shm *s;
    for (s = shmlist; s; s = s->next)
        if (!s->deleted && !kstricmp(s->name, name))
            return s;
    return NULL;
}

static void drop_ref(struct shm *s)
{
    if (s->reg) {
        ushort sr = spl7();
        if (--s->reg->links <= 0 && !(s->reg->flags & M_KEEP)) {
            spl(sr);
            mem_free_region(s->reg);
        } else {
            spl(sr);
        }
        s->reg = NULL;
    }
}

static void maybe_free(struct shm *s)
{
    struct shm **pp;
    if (!s->deleted || s->opens > 0)
        return;
    drop_ref(s);
    for (pp = &shmlist; *pp; pp = &(*pp)->next)
        if (*pp == s) {
            *pp = s->next;
            break;
        }
    kfree(s);
}

static long len_of(struct shm *s)
{
    return s->reg ? (long)s->reg->len : 0;
}

static long shm_read(struct fdesc *f, char *buf, long n)
{
    struct shm *s = f->data;
    long left = len_of(s) - f->pos;
    if (left <= 0)
        return 0;
    if (n > left)
        n = left;
    kmemcpy(buf, (char *)s->reg->base + f->pos, n);
    f->pos += n;
    return n;
}

static long shm_write(struct fdesc *f, const char *buf, long n)
{
    struct shm *s = f->data;
    long left = len_of(s) - f->pos;
    if (left <= 0)
        return n > 0 ? EACCDN : 0;      /* a block does not grow */
    if (n > left)
        n = left;
    kmemcpy((char *)s->reg->base + f->pos, buf, n);
    f->pos += n;
    return n;
}

static long shm_lseek(struct fdesc *f, long where, short how)
{
    struct shm *s = f->data;
    long np = how == 0 ? where : how == 1 ? f->pos + where : len_of(s) + where;
    if (np < 0)
        return ERANGE;
    f->pos = np;
    return np;
}

void shm_xattr(struct shm *s, struct xattr *x);

static long shm_ioctl(struct fdesc *f, short cmd, void *arg)
{
    struct shm *s = f->data;

    switch (cmd) {
    case SHMSETBLK: {
        struct mregion *r = mem_find(curproc, (ulong)arg, NULL);
        ushort sr;
        if (!r || r->base != (ulong)arg)
            return EIMBA;               /* must be the start of a block */
        if (s->reg)
            return EACCDN;              /* already set */
        sr = spl7();
        r->links++;                     /* the name keeps it alive */
        r->flags |= M_SHARED;           /* Pfork shares it, never copies */
        spl(sr);
        s->reg = r;
        return E_OK;
    }
    case SHMGETBLK: {
        short i;
        if (!s->reg)
            return 0;
        for (i = 0; i < curproc->tk->nmem; i++)
            if (curproc->tk->mem[i].reg == s->reg)
                return (long)s->reg->base;  /* already mapped */
        if (mem_attach(curproc, s->reg) < 0)
            return 0;
        return (long)s->reg->base;
    }
    case FIONREAD:
        *(long *)arg = len_of(s) > f->pos ? len_of(s) - f->pos : 0;
        return E_OK;
    case FIONWRITE:
        *(long *)arg = len_of(s) > f->pos ? len_of(s) - f->pos : 0;
        return E_OK;
    case FSTAT:
        shm_xattr(s, arg);
        return E_OK;
    default:
        return EINVFN;
    }
}

static long shm_close(struct fdesc *f, short pid)
{
    struct shm *s = f->data;
    (void)pid;
    s->opens--;
    maybe_free(s);
    return E_OK;
}

static long shm_select(struct fdesc *f, short mode)
{
    (void)f; (void)mode;
    return 1;
}

static long shm_datime(struct fdesc *f, ushort *td, short set)
{
    struct shm *s = f->data;
    if (set) {
        s->time = td[0];
        s->date = td[1];
    } else {
        td[0] = s->time;
        td[1] = s->date;
    }
    return E_OK;
}

static struct devops shm_ops = {
    "shm", shm_read, shm_write, shm_lseek, shm_ioctl, shm_close,
    shm_select, shm_datime, 0
};

/* name is what follows "U:\SHM\" */
long shm_open(const char *name, short mode, short create, struct fdesc **out)
{
    struct shm *s;
    struct fdesc *f;

    if (!*name || kstrchr(name, '\\') || kstrlen(name) >= 32)
        return create ? EACCDN : EFILNF;
    s = find(name);
    if (create || (mode & O_CREAT)) {
        if (s && (create || (mode & O_EXCL)))
            return EACCDN;              /* MiNT: Fcreate on an existing name fails */
    }
    if (!s) {
        if (!create && !(mode & O_CREAT))
            return EFILNF;
        s = kcalloc(sizeof(*s));
        if (!s)
            return ENSMEM;
        kstrcpy(s->name, name);
        s->time = (ushort)rom_dos("w", 0x2c);
        s->date = (ushort)rom_dos("w", 0x2a);
        s->next = shmlist;
        shmlist = s;
    }
    f = fdesc_new(&shm_ops, create ? O_RDWR : (short)(mode & ~(O_CREAT | O_TRUNC | O_EXCL)));
    if (!f) {
        if (!s->opens && !s->reg) {
            s->deleted = 1;
            maybe_free(s);
        }
        return ENSMEM;
    }
    f->data = s;
    s->opens++;
    *out = f;
    return E_OK;
}

long shm_delete(const char *name)
{
    struct shm *s = find(name);
    if (!s)
        return EFILNF;
    s->deleted = 1;
    maybe_free(s);
    return E_OK;
}

void shm_xattr(struct shm *s, struct xattr *x)
{
    kmemset(x, 0, sizeof(*x));
    x->mode = S_IFREG | 0666;
    x->index = (long)s;
    x->dev = 20;
    x->nlink = 1;
    x->size = len_of(s);
    x->blksize = 1024;
    x->nblocks = (x->size + 1023) / 1024;
    x->mtime = x->atime = x->ctime = (short)s->time;
    x->mdate = x->adate = x->cdate = (short)s->date;
}

long shm_stat(const char *name, struct xattr *x)
{
    struct shm *s = find(name);
    if (!s)
        return EFILNF;
    shm_xattr(s, x);
    return E_OK;
}

/* directory listing: entry i */
short shm_name_at(short i, char *name, long *size)
{
    struct shm *s;
    for (s = shmlist; s; s = s->next) {
        if (s->deleted)
            continue;
        if (i-- == 0) {
            kstrcpy(name, s->name);
            *size = len_of(s);
            return 1;
        }
    }
    return 0;
}

/* for lsof.  Interrupts are off */
void shm_name(struct fdesc *f, char *out)
{
    ksprintf(out, "U:\\SHM\\%s", ((struct shm *)f->data)->name);
}

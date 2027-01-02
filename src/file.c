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
 * file.c - per-process handle tables, path resolution and the TOS file
 * system (ROM GEMDOS pass-through, "tosfs").
 *
 * Every process has its own handle table (-5..31) of struct fdesc
 * pointers; descriptors are shared by Fdup/Fforce/Pfork and reference
 * counted.  Files on real drives are opened through ROM GEMDOS under
 * the big kernel lock and always belong to the kernel's basepage in the
 * ROM's eyes, so ROM handle limits are shared by the whole system.
 *
 * Paths are made absolute against the per-process current drive and
 * directory before reaching the ROM, so ROM GEMDOS's own notion of the
 * current directory is never used.  '/' is accepted as a separator.
 *
 * Drive U: (phase 1):  U:\  lists the drives plus DEV and PIPE,
 * U:\X\... is drive X:, U:\PIPE\name are named pipes (pipe.c) and
 * U:\DEV\{CON,TTY,AUX,PRN,MIDI,NULL} are the character devices.
 * U:\PROC, U:\SHM and loadable file systems arrive in phase 2.
 */

#include "sprint.h"

#define U_DRV 20

/* ---------------- descriptors and handle tables ---------------- */

#define IDX(h) ((h) - MIN_HANDLE)

struct fdesc *fdesc_new(struct devops *ops, short flags)
{
    struct fdesc *f = kcalloc(sizeof(struct fdesc));
    if (f) {
        f->ops = ops;
        f->flags = flags;
        f->links = 1;
        f->rom = -1;
        f->drv = -1;
    }
    return f;
}

void fdesc_get(struct fdesc *f)
{
    ushort sr = spl7();
    f->links++;
    spl(sr);
}

static void flock_release(struct fdesc *f, short pid);

void fdesc_put(struct fdesc *f, short pid)
{
    ushort sr;
    short last;

    if (!f)
        return;
    flock_release(f, pid);
    sr = spl7();
    last = (--f->links == 0);
    spl(sr);
    if (!last)
        return;
    if (f->ops->close) {
        if (f->ops->needs_lock)
            klock();
        f->ops->close(f, pid);
        if (f->ops->needs_lock)
            kunlock();
    }
    kfree(f->name);
    kfree(f);
}

struct fdesc *getfd(struct proc *p, short h)
{
    if (h < MIN_HANDLE || h >= MAX_OPEN)
        return NULL;
    return p->tk->fd[IDX(h)];
}

long setfd(struct proc *p, short h, struct fdesc *f)
{
    struct fdesc *old;
    if (h < MIN_HANDLE || h >= MAX_OPEN)
        return EIHNDL;
    old = p->tk->fd[IDX(h)];
    p->tk->fd[IDX(h)] = f;
    p->tk->fdflags[IDX(h)] = 0;
    if (old)
        fdesc_put(old, p->tgid);
    return E_OK;
}

long fd_alloc(struct proc *p, short min)
{
    short h;
    for (h = min; h < MAX_OPEN; h++)
        if (!p->tk->fd[IDX(h)])
            return h;
    return ENHNDL;
}

void copy_fds(struct proc *from, struct proc *to)
{
    short i;
    for (i = 0; i < NHANDLES; i++) {
        to->tk->fd[i] = from->tk->fd[i];
        to->tk->fdflags[i] = from->tk->fdflags[i];
        if (to->tk->fd[i])
            fdesc_get(to->tk->fd[i]);
    }
}

void close_all_fds(struct proc *p, short cloexec_only)
{
    short i;
    for (i = 0; i < NHANDLES; i++) {
        struct fdesc *f = p->tk->fd[i];
        if (!f)
            continue;
        if (cloexec_only && !(p->tk->fdflags[i] & FD_CLOEXEC))
            continue;
        p->tk->fd[i] = NULL;
        p->tk->fdflags[i] = 0;
        fdesc_put(f, p->tgid);
    }
}

void file_init(struct proc *p0)
{
    p0->tk->fd[IDX(-1)] = con_fdesc(2);
    p0->tk->fd[IDX(-2)] = con_fdesc(1);
    p0->tk->fd[IDX(-3)] = con_fdesc(0);
    p0->tk->fd[IDX(-4)] = con_fdesc(3);
    p0->tk->fd[IDX(-5)] = con_fdesc(3);
    p0->tk->fd[IDX(0)] = con_fdesc(2);
    p0->tk->fd[IDX(1)] = con_fdesc(2);
    p0->tk->fd[IDX(2)] = con_fdesc(2);
}

/* ---------------- paths ---------------- */

static short is_sep(char c)
{
    return c == '\\' || c == '/';
}

/* U: links (sln, Fsymlink on U:) and drive aliases (alias) */
#define NULINK 16
static struct {
    char name[NAME_MAX];
    char target[PATH_MAX];
} ulinks[NULINK];
static char *drv_alias[NDRIVES];

static short ulink_find(const char *name, long len)
{
    short i;
    for (i = 0; i < NULINK; i++)
        if (ulinks[i].name[0] && (long)kstrlen(ulinks[i].name) == len &&
            !kstrnicmp(ulinks[i].name, name, len))
            return i;
    return -1;
}

static long make_abs1(const char *in, char *out, short follow, short depth);

/* Make an absolute "D:\A\B" path.  Returns the drive number.  U: links
 * and drive aliases are followed (make_abs_nf leaves a final U: link
 * alone, for Fdelete, Freadlink and Fxattr on the link itself). */
long make_abs(const char *in, char *out)
{
    return make_abs1(in, out, 1, 0);
}

long make_abs_nf(const char *in, char *out)
{
    return make_abs1(in, out, 0, 0);
}

static long make_abs0(const char *in, char *out);

/* A TOS drive only has 8.3 names, and the ROM is not to be trusted with
 * anything else: cut every part of the path down, as MiNT does.  "My long
 * name.text" is "My long .tex", "a.b.c" is "a.b". */
static void clip83(char *path)
{
    char *s = path, *d = path;
    short n = 0, max = 8;

    for (; *s; s++) {
        if (*s == '\\') {
            n = 0;
            max = 8;
        } else if (*s == '.' && max == 8) {
            n = 0;
            max = 3;
        } else if (*s == '.') {
            max = 0;                    /* a second dot: that's it */
            continue;
        } else if (n++ >= max)
            continue;
        *d++ = *s;
    }
    *d = 0;
}

static long make_abs1(const char *in, char *out, short follow, short depth)
{
    char np[PATH_MAX * 2];
    long drv = make_abs0(in, out);
    short i;
    const char *rest;

    if (drv < 0 || depth > 8)
        return drv < 0 ? drv : ELOOP;
    if (drv != U_DRV && drv_alias[drv]) {
        kstrcpy(np, drv_alias[drv]);
        kstrcat(np, out + 2);
        return make_abs1(np, out, follow, depth + 1);
    }
    if (drv != U_DRV) {
        if (!xfs_drive((short)drv))
            clip83(out + 2);
        return drv;
    }
    if (!out[3])
        return drv;
    rest = kstrchr(out + 3, '\\');
    i = ulink_find(out + 3, rest ? rest - (out + 3) : (long)kstrlen(out + 3));
    if (i < 0 || (!rest && !follow))
        return drv;
    kstrcpy(np, ulinks[i].target);
    if (rest)
        kstrcat(np, rest);
    return make_abs1(np, out, follow, depth + 1);
}

/* sln target U:\name  (and Fsymlink on U:) */
long ulink_make(const char *target, const char *uname)
{
    char abs[PATH_MAX];
    short i, freei = -1;
    long drv = make_abs_nf(uname, abs);

    if (drv < 0)
        return drv;
    if (drv != U_DRV || !abs[3] || kstrchr(abs + 3, '\\'))
        return EACCDN;                  /* only in the root of U: */
    for (i = 0; i < NULINK; i++) {
        if (ulinks[i].name[0] && !kstricmp(ulinks[i].name, abs + 3))
            return EACCDN;
        if (!ulinks[i].name[0] && freei < 0)
            freei = i;
    }
    if (freei < 0)
        return ENSMEM;
    if (kstrlen(abs + 3) >= NAME_MAX || kstrlen(target) >= PATH_MAX)
        return ERANGE;
    kstrcpy(ulinks[freei].name, abs + 3);
    kstrcpy(ulinks[freei].target, target);
    kdebug(2, "U:\\%s -> %s", ulinks[freei].name, target);
    return E_OK;
}

/* alias D: path */
long drive_alias(short drv, const char *path)
{
    if (drv < 0 || drv >= NDRIVES || drv == U_DRV)
        return EDRIVE;
    kfree(drv_alias[drv]);
    drv_alias[drv] = path && *path ? kstrdup(path) : NULL;
    return E_OK;
}

/* abs is "U:\NAME" exactly: is it a link? */
static short ulink_of(const char *abs)
{
    if (abs[0] != 'U' || !abs[3] || kstrchr(abs + 3, '\\'))
        return -1;
    return ulink_find(abs + 3, kstrlen(abs + 3));
}

static long make_abs0(const char *in, char *out)
{
    char tmp[PATH_MAX * 2];
    short drv, n;
    const char *s;
    char *o, *comp;

    if (!in)
        return EPTHNF;
    if (in[0] && in[1] == ':') {
        drv = ktoupper(in[0]) - 'A';
        s = in + 2;
    } else {
        drv = curproc->tk->curdrv;
        s = in;
    }
    if (drv < 0 || drv >= NDRIVES)
        return EDRIVE;

    tmp[0] = 0;
    if (!is_sep(*s)) {
        if (curproc->tk->cwd[drv])
            kstrcpy(tmp, curproc->tk->cwd[drv]);
        kstrcat(tmp, "\\");
    }
    n = (short)kstrlen(tmp);
    while (*s && n < (short)sizeof(tmp) - 1)
        tmp[n++] = is_sep(*s) ? '\\' : *s, s++;
    tmp[n] = 0;

    /* normalise: split on '\', handle "." and "..", drop empties */
    out[0] = (char)('A' + drv);
    out[1] = ':';
    o = out + 2;
    *o = 0;
    comp = tmp;
    while (*comp) {
        char *e;
        while (*comp == '\\')
            comp++;
        if (!*comp)
            break;
        e = comp;
        while (*e && *e != '\\')
            e++;
        if (e - comp == 1 && comp[0] == '.') {
            /* skip */
        } else if (e - comp == 2 && comp[0] == '.' && comp[1] == '.') {
            char *b = kstrrchr(out + 2, '\\');
            if (b)
                *b = 0;
        } else {
            if ((o = out + kstrlen(out)) - out + (e - comp) + 2 >= PATH_MAX)
                return ERANGE;
            *o++ = '\\';
            kmemcpy(o, comp, e - comp);
            o[e - comp] = 0;
        }
        comp = e;
    }
    if (!out[2]) {
        out[2] = '\\';
        out[3] = 0;
    }
    /* U:\X\... is drive X */
    if (drv == U_DRV && out[3] && (out[4] == '\\' || out[4] == 0)) {
        char d = (char)ktoupper(out[3]);
        if (d >= 'A' && d <= 'Z' && d != 'U') {
            out[0] = d;
            if (out[4])
                kstrcpy(out + 2, out + 4);
            else
                out[3] = 0;
            drv = d - 'A';
        }
    }
    return drv;
}

static short u_is(const char *abs, const char *dir)
{
    long l = kstrlen(dir);
    /* abs is "U:\\DIR..." */
    return abs[0] == 'U' && kstrnicmp(abs + 3, dir, l) == 0 &&
           (abs[3 + l] == '\\' || abs[3 + l] == 0);
}

/* ---------------- the TOS file system ---------------- */

/*
 * A file that somebody writes and that is open more than once has one ROM
 * handle for all (as on MiNT), and each descriptor its own position: with
 * several handles the ROM would have several ideas of the file's length and
 * clusters, and lose some of them.  f->data is NULL for all other files.
 */
struct tosfile {
    short links;
    struct fdesc *who;              /* whose position the handle is at */
};

static long tos_turn(struct fdesc *f)
{
    struct tosfile *t = f->data;
    long r;

    if (!t || t->who == f)
        return E_OK;
    r = rom_dos("wlww", 0x42, f->pos, f->rom, 0);
    t->who = r < 0 ? NULL : f;
    return r < 0 ? r : E_OK;
}

static long tos_moved(struct fdesc *f, long r)
{
    if (f->data) {
        if (r > 0)
            f->pos += r;
        else if (r < 0)
            ((struct tosfile *)f->data)->who = NULL;
    }
    return r;
}

static long tos_read(struct fdesc *f, char *buf, long n)
{
    long r = tos_turn(f);

    if (r < 0)
        return r;
    return tos_moved(f, rom_dos("wwll", 0x3f, f->rom, n, buf));
}

static long tos_write(struct fdesc *f, const char *buf, long n)
{
    long r;

    if (f->flags & O_APPEND) {
        r = rom_dos("wlww", 0x42, 0L, f->rom, 2);
        if (f->data && r >= 0) {
            f->pos = r;
            ((struct tosfile *)f->data)->who = f;
        }
    } else if ((r = tos_turn(f)) < 0)
        return r;
    return tos_moved(f, rom_dos("wwll", 0x40, f->rom, n, buf));
}

static long tos_lseek(struct fdesc *f, long where, short how)
{
    long r = tos_turn(f);

    if (r < 0)
        return r;
    r = rom_dos("wlww", 0x42, where, f->rom, how);
    if (f->data && r >= 0)
        f->pos = r;
    return r;
}

static long tos_xattr_name(const char *abs, struct xattr *x);
static long drvmap(void);

static long tos_ioctl(struct fdesc *f, short cmd, void *arg)
{
    long cur, end;
    switch (cmd) {
    case FIONREAD:
        if ((cur = tos_turn(f)) < 0)
            return cur;
        cur = rom_dos("wlww", 0x42, 0L, f->rom, 1);
        end = rom_dos("wlww", 0x42, 0L, f->rom, 2);
        rom_dos("wlww", 0x42, cur, f->rom, 0);
        *(long *)arg = end > cur ? end - cur : 0;
        return E_OK;
    case FIONWRITE:
        *(long *)arg = 0x7fffffffL;
        return E_OK;
    case FSTAT:
        return f->name ? tos_xattr_name(f->name, arg) : EINVFN;
    default:
        return EINVFN;
    }
}

static long tos_close(struct fdesc *f, short pid)
{
    struct tosfile *t = f->data;

    (void)pid;
    if (t) {
        if (t->who == f)
            t->who = NULL;
        if (--t->links > 0)
            return E_OK;
        kfree(t);
        f->data = NULL;
    }
    return rom_dos("ww", 0x3e, f->rom);
}

static long tos_select(struct fdesc *f, short mode)
{
    (void)f; (void)mode;
    return 1;
}

static long tos_datime(struct fdesc *f, ushort *td, short set)
{
    return rom_dos("wlww", 0x57, td, f->rom, set);
}

struct devops tos_ops = {
    "tosfs", tos_read, tos_write, tos_lseek, tos_ioctl, tos_close,
    tos_select, tos_datime, 1
};

/* a file that was deleted or created anew under its handle (file_in_use()) */
static long gone_rw(void) { return EIHNDL; }
static long gone_close(void) { return E_OK; }

static struct devops gone_ops = {
    "gone", (void *)gone_rw, (void *)gone_rw, (void *)gone_rw, (void *)gone_rw,
    (void *)gone_close, tos_select, NULL, 0
};

/* null device */
static long nul_read(struct fdesc *f, char *b, long n) { (void)f; (void)b; (void)n; return 0; }
static long nul_write(struct fdesc *f, const char *b, long n) { (void)f; (void)b; return n; }
static long nul_lseek(struct fdesc *f, long w, short h) { (void)f; (void)w; (void)h; return 0; }
static long nul_ioctl(struct fdesc *f, short c, void *a)
{
    (void)f;
    if (c == FIONREAD) { *(long *)a = 0; return 0; }
    if (c == FIONWRITE) { *(long *)a = 0x7fffffffL; return 0; }
    return EINVFN;
}
static long nul_close(struct fdesc *f, short pid) { (void)f; (void)pid; return 0; }
static long nul_select(struct fdesc *f, short m) { (void)f; (void)m; return 1; }
static struct devops nul_ops = {
    "null", nul_read, nul_write, nul_lseek, nul_ioctl, nul_close,
    nul_select, NULL, 0
};

/* ---------------- Dlock ---------------- */

static short dlocked[NDRIVES];          /* pid + 1 of the locker */

long d_lock(short mode, short drv)
{
    struct proc *p;
    short i;

    if (drv < 0 || drv >= NDRIVES)
        return EDRIVE;
    if (mode & 1) {
        if (dlocked[drv] && dlocked[drv] != curproc->tgid + 1)
            return ELOCKED;
        for (p = proclist; p; p = p->gnext)
            for (i = 0; i < NHANDLES; i++)
                if (p->tk->fd[i] && p->tk->fd[i]->drv == drv)
                    return EACCDN;
        dlocked[drv] = curproc->tgid + 1;
        return E_OK;
    }
    if (dlocked[drv] != curproc->tgid + 1)
        return ENSLOCK;
    dlocked[drv] = 0;
    return E_OK;
}

static long drive_ok(short drv)
{
    if (drv >= 0 && drv < NDRIVES && dlocked[drv] &&
        dlocked[drv] != curproc->tgid + 1)
        return ELOCKED;
    return E_OK;
}

/* ---------------- open / create / close ---------------- */

static struct fdesc *dev_by_name(const char *n)
{
    if (!kstricmp(n, "TTY") && curproc->tk->fd[IDX(-1)]) {
        /* the terminal of the process, not the keyboard and the screen:
         * in a window it is a pseudo terminal with settings of its own */
        struct fdesc *f = curproc->tk->fd[IDX(-1)];
        fdesc_get(f);
        return f;
    }
    if (!kstricmp(n, "CON:") || !kstricmp(n, "CON") || !kstricmp(n, "TTY"))
        return con_fdesc(2);
    if (!kstricmp(n, "AUX:") || !kstricmp(n, "AUX") || !kstricmp(n, "MODEM1"))
        return con_fdesc(1);
    if (!kstricmp(n, "PRN:") || !kstricmp(n, "PRN") || !kstricmp(n, "CENTR"))
        return con_fdesc(0);
    if (!kstricmp(n, "MIDI"))
        return con_fdesc(3);
    if (!kstricmp(n, "NUL:") || !kstricmp(n, "NULL"))
        return fdesc_new(&nul_ops, O_RDWR);
    return NULL;
}

static long install(struct fdesc *f)
{
    long h = fd_alloc(curproc, 6);
    if (h < 0) {
        fdesc_put(f, curproc->tgid);
        return h;
    }
    curproc->tk->fd[IDX(h)] = f;
    curproc->tk->fdflags[IDX(h)] = 0;
    return h;
}

/*
 * Files that are open.  The ROM's GEMDOS looks after this itself, but by the
 * owner of a file, and to it all files are ours.  So a program could delete
 * a file that another one is reading or writing, and its clusters went to
 * the next file while the other one still used them.
 */
static short is_file(struct fdesc *f, const char *abs)
{
    return f && f->name && f->drv == abs[0] - 'A' && !kstricmp(f->name, abs);
}

/* May the file go (Fdelete, Frename, Fcreate)?  EACCDN if another process
 * has it open.  If only the caller himself has, his handles are closed for the
 * ROM, as the ROM would do: they could otherwise become those of another
 * file.  With the big lock. */
static long file_in_use(const char *abs)
{
    struct proc *p;
    struct fdesc *f, **fd;
    short i;

    for (p = proclist; p; p = p->gnext) {
        if (p == curproc || p->leader)          /* threads have the same files */
            continue;
        for (fd = p->tk->fd, i = NHANDLES; --i >= 0; fd++)
            if (*fd && is_file(*fd, abs))
                return EACCDN;
    }
    if (xfs_drive(abs[0] - 'A'))
        return E_OK;
    for (i = 0; i < NHANDLES; i++) {
        f = curproc->tk->fd[i];
        if (is_file(f, abs) && f->ops == &tos_ops) {
            tos_close(f, 0);
            f->ops = &gone_ops;
        }
    }
    return E_OK;
}

/*
 * abs is being opened: if somebody has it open, and he or the caller writes,
 * both use one ROM handle.  Returns it with its tosfile in *tp, or -1 if the
 * file is to be opened as usual.  With the big lock.
 */
static long share_file(const char *abs, short writes, struct tosfile **tp)
{
    struct proc *p;
    struct fdesc *f, *first = NULL, **fd;
    struct tosfile *t = NULL;
    short i, wr = writes, rdonly = 0;
    long r;

    for (p = proclist; p; p = p->gnext) {
        if (p->leader)
            continue;
        for (fd = p->tk->fd, i = NHANDLES; --i >= 0; ) {
            f = *fd++;
            if (!f || !is_file(f, abs) || f->ops != &tos_ops)
                continue;
            if (!first)
                first = f;
            if (f->data)
                t = f->data;
            if ((f->flags & O_ACCMODE) != O_RDONLY)
                wr = 1;
            else if (!f->data)
                rdonly = 1;
        }
    }
    if (!first || (!wr && !t))
        return -1;
    if (t) {
        for (p = proclist; p; p = p->gnext)
            for (i = 0; i < NHANDLES; i++)
                if (is_file(p->tk->fd[i], abs) && p->tk->fd[i]->data == t) {
                    t->links++;
                    *tp = t;
                    return p->tk->fd[i]->rom;
                }
    }

    /* the second one: only readers have it open, or one writer */
    t = kcalloc(sizeof(*t));
    if (!t)
        return ENSMEM;
    r = first->rom;
    if (rdonly) {
        r = rom_dos("wlw", 0x3d, abs, 2);
        if (r < 0) {
            kfree(t);
            return r;
        }
    }
    for (p = proclist; p; p = p->gnext)
        for (i = 0; i < NHANDLES; i++) {
            f = p->tk->fd[i];
            if (!is_file(f, abs) || f->ops != &tos_ops || f->data)
                continue;
            f->pos = rom_dos("wlww", 0x42, 0L, f->rom, 1);
            if (f->pos < 0)
                f->pos = 0;
            if (f->rom != (short)r)
                rom_dos("ww", 0x3e, f->rom);
            f->rom = (short)r;
            f->data = t;
            t->links++;
        }
    t->links++;                     /* the caller's */
    *tp = t;
    return r;
}

static long open_common(const char *name, short mode, short create, short attr)
{
    char abs[PATH_MAX];
    struct fdesc *f;
    struct tosfile *t = NULL;
    long r, drv;

    if (!name)
        return EFILNF;
    if ((f = dev_by_name(name)) != NULL) {
        if (f != curproc->tk->fd[IDX(-1)])      /* shared */
            f->flags = mode;
        return install(f);
    }
    drv = make_abs(name, abs);
    if (drv < 0)
        return drv;
    if (u_is(abs, "DEV")) {
        f = abs[6] ? dev_by_name(abs + 7) : NULL;
        if (!f && abs[6]) {
            r = xfs_dev_open(abs + 7, mode, &f);    /* from an .XDD */
            if (r < 0)
                return r;
            return install(f);
        }
        if (!f)
            return EFILNF;
        if (f != curproc->tk->fd[IDX(-1)])      /* shared */
            f->flags = mode;
        return install(f);
    }
    if (u_is(abs, "KERN")) {
        if (create)
            return EACCDN;
        r = kernfs_open(abs[7] ? abs + 8 : "", mode, &f);
        if (r < 0)
            return r;
        return install(f);
    }
    if (u_is(abs, "PROC")) {
        struct proc *pp;
        if (!abs[7] || !abs[8] || create)
            return EACCDN;
        pp = procfs_lookup(abs + 8);
        if (!pp)
            return EFILNF;
        f = procfs_open(pp, mode);
        return f ? install(f) : ENSMEM;
    }
    if (u_is(abs, "SHM")) {
        if (!abs[6])
            return EACCDN;
        r = shm_open(abs + 7, mode, create, &f);
        if (r < 0)
            return r;
        return install(f);
    }
    if (u_is(abs, "PIPE")) {
        if (!abs[7] || !abs[8])
            return EACCDN;
        r = pipe_open_named(abs + 8, mode & ~(O_CREAT | O_TRUNC | O_EXCL),
                            create, attr);
        if (r == EFILNF && !create && (mode & O_CREAT))
            r = pipe_open_named(abs + 8, O_RDWR, 1, 0);
        if (r < 0)
            return r;
        return install((struct fdesc *)r);
    }
    if (drv == U_DRV)
        return create ? EACCDN : EFILNF;
    if ((r = drive_ok((short)drv)) < 0)
        return r;
    if (xfs_drive((short)drv)) {
        klock();
        r = create || (mode & O_TRUNC) ? file_in_use(abs) : E_OK;
        if (r >= 0)
            r = xfs_open(abs, mode, create, attr, &f);
        if (r >= 0) {
            f->drv = (short)drv;
            f->name = kstrdup(abs);
            r = install(f);
        }
        kunlock();
        return r;
    }

    /* MiNT's Fopen also takes O_CREAT, O_TRUNC and O_EXCL (shells use
     * them for "> file"); the ROM only knows plain open and create. */
    klock();
    if ((create || (mode & (O_ACCMODE | O_CREAT | O_TRUNC))) && xfs_busy(abs)) {
        r = EACCDN;                         /* a mounted image */
    } else if ((create || (mode & O_TRUNC)) && file_in_use(abs) < 0) {
        r = EACCDN;
    } else if (!create && !(mode & (O_TRUNC | O_EXCL)) &&
               (r = share_file(abs, (mode & O_ACCMODE) != O_RDONLY, &t)) != -1) {
        ;                                   /* he and we have one handle */
    } else if (create) {
        r = rom_dos("wlw", 0x3c, abs, attr);
    } else {
        /* not to write only: somebody may come to share it and read */
        r = rom_dos("wlw", 0x3d, abs, (mode & O_ACCMODE) == O_RDONLY ? 0 : 2);
        if (r >= 0 && (mode & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
            rom_dos("ww", 0x3e, (short)r);
            r = EACCDN;                     /* exists */
        } else if (r >= 0 && (mode & O_TRUNC) && (mode & O_ACCMODE) != O_RDONLY) {
            rom_dos("ww", 0x3e, (short)r);
            r = rom_dos("wlw", 0x3c, abs, 0);
        } else if (r == EFILNF && (mode & O_CREAT)) {
            r = rom_dos("wlw", 0x3c, abs, 0);
        }
    }
    if (r < 0) {
        kunlock();
        return r;
    }
    f = fdesc_new(&tos_ops, create ? O_RDWR : (mode & ~(O_CREAT | O_TRUNC | O_EXCL)));
    if (!f) {
        if (!t || --t->links == 0)
            rom_dos("ww", 0x3e, (short)r);
        kunlock();
        return ENSMEM;
    }
    f->rom = (short)r;
    f->data = t;
    f->drv = (short)drv;
    f->name = kstrdup(abs);
    r = install(f);
    kunlock();                      /* now file_in_use() can see it */
    return r;
}

long f_open(const char *name, short mode)
{
    if (mode & 0x1000)              /* O_APPEND as later MiNTs number it */
        mode = (mode & ~0x1000) | O_APPEND;
    return open_common(name, mode, 0, 0);
}

long f_create(const char *name, short attr)
{
    return open_common(name, O_RDWR, 1, attr);
}

long f_close(short h)
{
    struct fdesc *f = getfd(curproc, h);

    if (!f)
        return EIHNDL;
    curproc->tk->fd[IDX(h)] = NULL;
    curproc->tk->fdflags[IDX(h)] = 0;
    fdesc_put(f, curproc->tgid);
    /* TOS semantics: closing a standard handle reverts it to the console */
    if (h >= 0 && h <= 2 && curproc->domain == 0)
        curproc->tk->fd[IDX(h)] = con_fdesc(2);
    return E_OK;
}

/*
 * What a process has open, as text for U:\KERN\<pid>\fd (lsof): "exe", "cwd" or the
 * handle, r, w or u (both), what it is, and its name.  Nothing is kept for this: the
 * names are those that file_in_use() needs.  Each line is copied with interrupts off,
 * as the process may close the file or end meanwhile.  Without buf: how much it can be.
 */
long fd_list(short pid, char *buf, long max)
{
    static const char *const devs[] = { "U:\\DEV\\PRN", "U:\\DEV\\AUX", "U:\\DEV\\CON", "U:\\DEV\\MIDI" };
    char name[PATH_MAX + 8], line[PATH_MAX + 32];
    const char *what;
    struct proc *p;
    struct fdesc *f;
    long n = 0, l;
    short i, m, dev;
    ushort sr;

    if (!buf)
        return (long)(NHANDLES + 2) * (PATH_MAX + 32);
    for (i = -2; i < NHANDLES; i++) {
        name[0] = 0;
        what = NULL;
        m = 0;
        sr = spl7();
        p = pid2proc(pid);
        if (!p || p->state == S_ZOMBIE) {
            spl(sr);
            break;
        }
        if (i == -2) {
            what = "file";
            kstrcpy(name, p->fname);
        } else if (i == -1) {
            what = "dir";
            name[0] = 'A' + p->tk->curdrv;
            name[1] = ':';
            kstrcpy(name + 2, p->tk->cwd[p->tk->curdrv] ? p->tk->cwd[p->tk->curdrv] : "\\");
        } else if ((f = p->tk->fd[i]) != NULL) {
            m = f->flags & O_ACCMODE;
            what = f->ops->name;
            if (f->name) {
                what = "file";
                kstrcpy(name, f->name);
            } else if (f->ops == &con_ops) {
                what = "dev";
                dev = (short)(long)f->data;
                kstrcpy(name, dev >= 0 && dev < 4 ? devs[dev] : "U:\\DEV");
            } else if (f->ops == &nul_ops) {
                what = "dev";
                kstrcpy(name, "U:\\DEV\\NULL");
            } else if (!kstrcmp(what, "pipe"))
                pipe_name(f, name);
            else if (!kstrcmp(what, "shm"))
                shm_name(f, name);
            else if (!kstrcmp(what, "procfs"))
                kstrcpy(name, "U:\\PROC");
            else if (!kstrcmp(what, "kernfs"))
                kstrcpy(name, "U:\\KERN");
        }
        spl(sr);
        if (!what || (i == -2 && !name[0]))
            continue;
        if (i < 0)
            ksprintf(line, "%s r %s %s\n", i == -2 ? "exe" : "cwd", what, name);
        else
            ksprintf(line, "%d %c %s %s\n", i + MIN_HANDLE,
                     m == O_RDONLY ? 'r' : m == O_WRONLY ? 'w' : 'u', what, name);
        l = kstrlen(line);
        if (n + l > max)
            break;
        kmemcpy(buf + n, line, l);
        n += l;
    }
    return n;
}

/* kernel internal: open a file through the ROM, return the ROM handle */
long tos_kopen(const char *abs, short mode)
{
    long r;
    klock();
    r = rom_dos("wlw", 0x3d, abs, mode);
    kunlock();
    return r;
}

/* ---------------- read / write / seek ---------------- */

long f_read(short h, long n, char *buf)
{
    struct fdesc *f = getfd(curproc, h);
    long r;

    if (!f)
        return EIHNDL;
    if ((f->flags & O_ACCMODE) == O_WRONLY)
        return EACCDN;
    if (n <= 0)
        return 0;
    if (f->ops->needs_lock)
        klock();
    r = f->ops->read(f, buf, n);
    if (f->ops->needs_lock)
        kunlock();
    return r;
}

long f_write(short h, long n, const char *buf)
{
    struct fdesc *f = getfd(curproc, h);
    long r;

    if (!f)
        return EIHNDL;
    if ((f->flags & O_ACCMODE) == O_RDONLY && f->ops == &tos_ops)
        return EACCDN;
    if (n <= 0)
        return 0;
    if (f->ops->needs_lock)
        klock();
    r = f->ops->write(f, buf, n);
    if (f->ops->needs_lock)
        kunlock();
    return r;
}

long f_seek(long off, short h, short how)
{
    struct fdesc *f = getfd(curproc, h);
    long r;

    if (!f)
        return EIHNDL;
    if (!f->ops->lseek)
        return EACCDN;
    if (f->ops->needs_lock)
        klock();
    r = f->ops->lseek(f, off, how);
    if (f->ops->needs_lock)
        kunlock();
    return r;
}

long f_dup(short h)
{
    struct fdesc *f = getfd(curproc, h);
    long n;

    if (!f)
        return EIHNDL;
    n = fd_alloc(curproc, 6);
    if (n < 0)
        return n;
    fdesc_get(f);
    curproc->tk->fd[IDX(n)] = f;
    curproc->tk->fdflags[IDX(n)] = 0;
    return n;
}

long f_force(short h, short nh)
{
    struct fdesc *f = getfd(curproc, nh);

    if (h < MIN_HANDLE || h >= MAX_OPEN)
        return EIHNDL;
    if (!f)
        return EIHNDL;
    if (h == nh)
        return E_OK;
    fdesc_get(f);
    setfd(curproc, h, f);
    return E_OK;
}

static long do_ioctl(struct fdesc *f, short cmd, void *arg)
{
    long r;
    if (!f->ops->ioctl)
        return EINVFN;
    if (f->ops->needs_lock)
        klock();
    r = f->ops->ioctl(f, cmd, arg);
    if (f->ops->needs_lock)
        kunlock();
    return r;
}

long f_instat(short h)
{
    struct fdesc *f = getfd(curproc, h);
    long n = 0;

    if (!f)
        return EIHNDL;
    if (do_ioctl(f, FIONREAD, &n) == E_OK)
        return n;
    return f->ops->select && f->ops->select(f, 0) ? 1 : 0;
}

long f_outstat(short h)
{
    struct fdesc *f = getfd(curproc, h);
    long n = 0;

    if (!f)
        return EIHNDL;
    if (do_ioctl(f, FIONWRITE, &n) == E_OK)
        return n;
    return f->ops->select && f->ops->select(f, 1) ? 1 : 0;
}

long f_getchar(short h, short mode)
{
    struct fdesc *f = getfd(curproc, h);
    uchar c;
    long r;

    if (!f)
        return EIHNDL;
    if (f->ops == &con_ops)
        return con_getc((short)(long)f->data);
    r = f_read(h, 1, (char *)&c);
    if (r <= 0)
        return r < 0 ? r : 0x0000ff1aL;      /* MiNT EOF value */
    (void)mode;
    return c;
}

long f_putchar(short h, long ch, short mode)
{
    char c = (char)ch;
    (void)mode;
    return f_write(h, 1, &c);
}

/* ---------------- record locking (Flock / F_SETLK) ---------------- */

#define NFLOCK 32
static struct flk {
    struct fdesc *f;
    short pid;
    long start, len;        /* len 0 = to end of file */
} flocks[NFLOCK];
static char flock_chan;

static short overlap(long s1, long l1, long s2, long l2)
{
    long e1 = l1 ? s1 + l1 : 0x7fffffffL;
    long e2 = l2 ? s2 + l2 : 0x7fffffffL;
    return s1 < e2 && s2 < e1;
}

static struct flk *flock_conflict(struct fdesc *f, long start, long len)
{
    short i;
    for (i = 0; i < NFLOCK; i++) {
        struct flk *k = &flocks[i];
        if (k->f && k->pid != curproc->tgid &&
            (k->f == f || (k->f->name && f->name && !kstricmp(k->f->name, f->name))) &&
            overlap(k->start, k->len, start, len))
            return k;
    }
    return NULL;
}

static void flock_release(struct fdesc *f, short pid)
{
    short i, any = 0;
    for (i = 0; i < NFLOCK; i++)
        if (flocks[i].f == f && flocks[i].pid == pid) {
            flocks[i].f = NULL;
            any = 1;
        }
    if (any)
        wakeup(&flock_chan);
}

static long lock_range(struct fdesc *f, long start, long len, short wait)
{
    short i;
    for (;;) {
        ushort sr = spl7();
        if (!flock_conflict(f, start, len)) {
            for (i = 0; i < NFLOCK && flocks[i].f; i++)
                ;
            if (i == NFLOCK) {
                spl(sr);
                return ENSLOCK;
            }
            flocks[i].f = f;
            flocks[i].pid = curproc->tgid;
            flocks[i].start = start;
            flocks[i].len = len;
            spl(sr);
            return E_OK;
        }
        if (!wait) {
            spl(sr);
            return ELOCKED;
        }
        if (sleep(&flock_chan, S_WAIT) == EINTR) {
            spl(sr);
            return EINTR;
        }
        spl(sr);
    }
}

static long unlock_range(struct fdesc *f, long start, long len)
{
    short i;
    for (i = 0; i < NFLOCK; i++) {
        if (flocks[i].f == f && flocks[i].pid == curproc->tgid &&
            flocks[i].start == start && flocks[i].len == len) {
            flocks[i].f = NULL;
            wakeup(&flock_chan);
            return E_OK;
        }
    }
    return ENSLOCK;
}

long f_lock(short h, short mode, long start, long len)
{
    struct fdesc *f = getfd(curproc, h);
    if (!f)
        return EIHNDL;
    if (mode == 0)
        return unlock_range(f, start, len);
    return lock_range(f, start, len, 0);
}

struct flock_u {
    short l_type;     /* 0 rdlck, 1 wrlck, 2 unlck */
    short l_whence;
    long l_start;
    long l_len;
    short l_pid;
};

/* ---------------- Fcntl ---------------- */

long f_cntl(short h, long arg, short cmd)
{
    struct fdesc *f = getfd(curproc, h);
    struct flock_u *fl;
    long n;

    if (!f)
        return EIHNDL;
    switch (cmd) {
    case F_DUPFD:
        n = fd_alloc(curproc, (short)arg);
        if (n < 0)
            return n;
        fdesc_get(f);
        curproc->tk->fd[IDX(n)] = f;
        curproc->tk->fdflags[IDX(n)] = 0;
        return n;
    case F_GETFD:
        return curproc->tk->fdflags[IDX(h)];
    case F_SETFD:
        curproc->tk->fdflags[IDX(h)] = (uchar)arg;
        return E_OK;
    case F_GETFL:
        return f->flags;
    case F_SETFL:
        f->flags = (f->flags & ~(O_APPEND | O_NDELAY)) |
                   ((short)arg & (O_APPEND | O_NDELAY));
        return E_OK;
    case F_GETLK: {
        struct flk *k;
        fl = (struct flock_u *)arg;
        k = flock_conflict(f, fl->l_start, fl->l_len);
        if (k) {
            fl->l_type = 1;
            fl->l_start = k->start;
            fl->l_len = k->len;
            fl->l_pid = k->pid;
        } else {
            fl->l_type = 2;
        }
        return E_OK;
    }
    case F_SETLK:
    case F_SETLKW:
        fl = (struct flock_u *)arg;
        if (fl->l_type == 2)
            return unlock_range(f, fl->l_start, fl->l_len);
        return lock_range(f, fl->l_start, fl->l_len, cmd == F_SETLKW);
    case FSTAT:
        if (f->ops != &tos_ops) {
            struct xattr *x = (struct xattr *)arg;
            kmemset(x, 0, sizeof(*x));
            x->mode = (pipe_is(f) && !pipe_is_tty(f)) ? (S_IFIFO | 0666) : (S_IFCHR | 0666);
            x->index = (long)f;
            x->dev = U_DRV;
            x->nlink = 1;
            x->blksize = 1024;
            return E_OK;
        }
        /* fall through */
    default:
        return do_ioctl(f, cmd, (void *)arg);
    }
}

/* ---------------- Fselect ---------------- */

long f_select(ushort tmo, long *rf, long *wf, long *xf)
{
    long rin = rf ? *rf : 0, win = wf ? *wf : 0;
    /* MS2TICKS, with one divu: a 32 bit division takes 1,000 cycles */
    long tmo_ticks = tmo > 65530U ? 65535L / (1000 / HZ)
                   : (ushort)(tmo + (1000 / HZ) - 1) / (ushort)(1000 / HZ);
    ulong deadline = ticks + tmo_ticks;
    short h0;

    if (xf)
        *xf = 0;
    /* No handles: just a pause, which programs that poll make all the
     * time (the EmuTOS AES 100 times a second).  Without the loops below. */
    if (!rin && !win) {
        if (rf) *rf = 0;
        if (wf) *wf = 0;
        for (;;) {
            long left = (long)(deadline - ticks);
            if (tmo && left <= 0)
                return 0;
            if ((tmo ? sleep_timeout(select_chan, left)
                     : sleep(select_chan, S_WAIT)) == EINTR)
                return EINTR;
        }
    }
    /* say what we wait on, so only changes to those wake us */
    curproc->nselkey = 0;
    curproc->selall = 0;
    for (h0 = 0; h0 < MAX_OPEN; h0++) {
        struct fdesc *f;
        if (!((rin | win) & (1L << h0)) || !(f = getfd(curproc, h0)))
            continue;
        if (pipe_is(f) && curproc->nselkey <= 6)
            curproc->nselkey += pipe_selkeys(f, curproc->selkey + curproc->nselkey);
        else
            curproc->selall = 1;        /* drivers, devices, many pipes: any wakeup */
    }
    for (;;) {
        long rout = 0, wout = 0;
        short h, count = 0, polled = 0;
        long left;
        ushort sr;

        curproc->sel_woken = 0;
        curproc->selecting = 1;
        for (h = 0; h < MAX_OPEN; h++) {
            struct fdesc *f;
            if (!((rin | win) & (1L << h)))
                continue;
            f = getfd(curproc, h);
            if (!f) {
                curproc->selecting = 0;
                return EIHNDL;
            }
            if (f->ops == &con_ops)
                polled = 1;
            if ((rin & (1L << h)) && f->ops->select && f->ops->select(f, 0)) {
                rout |= 1L << h;
                count++;
            }
            if ((win & (1L << h)) && f->ops->select && f->ops->select(f, 1)) {
                wout |= 1L << h;
                count++;
            }
        }
        if (count || (tmo && (long)(ticks - deadline) >= 0)) {
            curproc->selecting = 0;
            if (rf) *rf = rout;
            if (wf) *wf = wout;
            return count;
        }
        /* console input is not interrupt driven here: poll it */
        left = tmo ? (long)(deadline - ticks) : 0x7fffffffL;
        if (polled && left > 2)
            left = 2;
        sr = spl7();
        if (curproc->sel_woken)
            h = 0;                      /* something changed while we looked */
        else if (left == 0x7fffffffL)
            h = (short)(sleep(select_chan, S_WAIT) == EINTR);
        else
            h = (short)(sleep_timeout(select_chan, left) == EINTR);
        spl(sr);
        if (h) {
            curproc->selecting = 0;
            return EINTR;
        }
    }
}

/* ---------------- names: delete, rename, attributes ---------------- */

static long path_op(const char *name, char *abs)
{
    long drv = make_abs(name, abs);
    if (drv < 0)
        return drv;
    if (drv == U_DRV)
        return EACCDN;
    return drive_ok((short)drv);
}

long f_delete(const char *name)
{
    char abs[PATH_MAX];
    long r = make_abs_nf(name, abs);
    short l;
    if (r < 0)
        return r;
    if ((l = ulink_of(abs)) >= 0) {
        ulinks[l].name[0] = 0;          /* remove the link, not its target */
        return E_OK;
    }
    if (u_is(abs, "SHM"))
        return abs[6] ? shm_delete(abs + 7) : EACCDN;
    if (u_is(abs, "PIPE"))
        return EACCDN;
    if (u_is(abs, "PROC")) {
        struct proc *pp = abs[7] ? procfs_lookup(abs + 8) : NULL;
        if (!pp)
            return EFILNF;
        post_sig(pp, SIGTERM);       /* MiNT: deleting a process file */
        return E_OK;
    }
    if ((r = path_op(name, abs)) < 0)
        return r;
    klock();
    r = xfs_busy(abs) || file_in_use(abs) < 0 ? EACCDN :
        xfs_drive(abs[0] - 'A') ? xfs_delete(abs) : rom_dos("wl", 0x41, abs);
    kunlock();
    return r;
}

long f_rename(short z, const char *o, const char *n)
{
    char a[PATH_MAX], b[PATH_MAX];
    long r;
    (void)z;
    if ((r = path_op(o, a)) < 0 || (r = path_op(n, b)) < 0)
        return r;
    if (a[0] != b[0])
        return ENSAME;
    klock();
    r = xfs_busy(a) || file_in_use(a) < 0 ? EACCDN :
        xfs_drive(a[0] - 'A') ? xfs_rename(a, b) : rom_dos("wwll", 0x56, 0, a, b);
    kunlock();
    return r;
}

long f_attrib(const char *name, short set, short attr)
{
    char abs[PATH_MAX];
    long r;
    if ((r = path_op(name, abs)) < 0)
        return r;
    klock();
    r = xfs_drive(abs[0] - 'A') ? xfs_attrib(abs, set, attr) :
        rom_dos("wlww", 0x43, abs, set, attr);
    kunlock();
    return r;
}

long f_chmod(const char *name, short mode)
{
    char abs[PATH_MAX];
    long a;
    if (path_op(name, abs) == E_OK && xfs_drive(abs[0] - 'A')) {
        klock();
        a = xfs_chmod(abs, mode);
        kunlock();
        return a;
    }
    a = f_attrib(name, 0, 0);
    if (a < 0)
        return a;
    if (mode & 0200)
        a &= ~1L;
    else
        a |= 1;
    return f_attrib(name, 1, (short)(a & 0x27));
}

long f_chown(const char *name, short uid, short gid)
{
    char abs[PATH_MAX];
    long r;
    if (path_op(name, abs) == E_OK && xfs_drive(abs[0] - 'A')) {
        klock();
        r = xfs_chown(abs, uid, gid);
        kunlock();
        return r;
    }
    return EINVFN;          /* TOS file systems have no owners */
}

long f_link(const char *o, const char *n)
{
    char a[PATH_MAX], b[PATH_MAX];
    long r;
    if ((r = path_op(o, a)) < 0 || (r = path_op(n, b)) < 0)
        return r;
    if (a[0] != b[0])
        return ENSAME;
    if (!xfs_drive(a[0] - 'A'))
        return EINVFN;
    klock();
    r = xfs_link(a, b);
    kunlock();
    return r;
}

/* Fsymlink(to, name): the link text is stored as given */
long f_symlink(const char *to, const char *name)
{
    char abs[PATH_MAX];
    long r;
    if (!to)
        return EFILNF;
    if (make_abs_nf(name, abs) == U_DRV)
        return ulink_make(to, abs);
    if ((r = path_op(name, abs)) < 0)
        return r;
    if (!xfs_drive(abs[0] - 'A'))
        return EINVFN;
    klock();
    r = xfs_symlink(to, abs);
    kunlock();
    return r;
}

long f_readlink(short len, char *buf, const char *name)
{
    char abs[PATH_MAX];
    long r;
    short l;
    if (make_abs_nf(name, abs) == U_DRV && (l = ulink_of(abs)) >= 0) {
        if (kstrlen(ulinks[l].target) >= len)
            return ERANGE;
        kstrcpy(buf, ulinks[l].target);
        return E_OK;
    }
    if ((r = path_op(name, abs)) < 0)
        return r;
    if (!xfs_drive(abs[0] - 'A'))
        return EINVFN;
    klock();
    r = xfs_readlink(abs, buf, len);
    kunlock();
    return r;
}

long f_datime(ushort *td, short h, short set)
{
    struct fdesc *f = getfd(curproc, h);
    long r;
    if (!f)
        return EIHNDL;
    if (!f->ops->datime)
        return EINVFN;
    if (f->ops->needs_lock)
        klock();
    r = f->ops->datime(f, td, set);
    if (f->ops->needs_lock)
        kunlock();
    return r;
}

long d_create(const char *n)
{
    char abs[PATH_MAX];
    long r;
    if ((r = path_op(n, abs)) < 0)
        return r;
    klock();
    r = xfs_drive(abs[0] - 'A') ? xfs_mkdir(abs) : rom_dos("wl", 0x39, abs);
    kunlock();
    return r;
}

long d_delete(const char *n)
{
    char abs[PATH_MAX];
    long r;
    struct proc *p;
    short i;

    if ((r = path_op(n, abs)) < 0)
        return r;
    /* refuse to remove somebody's current directory */
    for (p = proclist; p; p = p->gnext)
        for (i = 0; i < NDRIVES; i++)
            if (p->tk->cwd[i] && ((i == abs[0] - 'A' && !kstricmp(p->tk->cwd[i], abs + 2)) ||
                (i == U_DRV && ktoupper(p->tk->cwd[i][1]) == abs[0] && p->tk->cwd[i][2] == '\\' &&
                 !kstricmp(p->tk->cwd[i] + 2, abs + 2))))
                return EACCDN;
    klock();
    r = xfs_drive(abs[0] - 'A') ? xfs_rmdir(abs) : rom_dos("wl", 0x3a, abs);
    kunlock();
    return r;
}

/* ---------------- drives and current directory ---------------- */

static long drvmap(void)
{
    return rom_bios("w", 10) | (1L << U_DRV);
}

long d_setdrv(short d)
{
    if (d >= 0 && d < NDRIVES && (drvmap() & (1L << d)))
        curproc->tk->curdrv = d;
    return drvmap();
}

long d_getdrv(void)
{
    return curproc->tk->curdrv;
}

static long is_dir(const char *abs)
{
    static uchar dta[44];
    long r;

    if (abs[0] != 'U' && xfs_drive(abs[0] - 'A')) {
        klock();
        r = xfs_isdir(abs);
        kunlock();
        return r;
    }
    if (abs[3] == 0)        /* "X:\" */
        return 1;
    if (abs[0] == 'U')
        return (u_is(abs, "DEV") && !abs[6]) || (u_is(abs, "PIPE") && !abs[7]) ||
               (u_is(abs, "SHM") && !abs[6]) ||
               (u_is(abs, "PROC") && !abs[7]) ||
               (u_is(abs, "KERN") && kernfs_isdir(abs[7] ? abs + 8 : ""));
    klock();
    kbase->p_dta = (char *)dta;
    r = rom_dos("wlw", 0x4e, abs, 0x17);
    kunlock();
    return r == 0 && (dta[21] & 0x10);
}

long d_setpath(const char *path)
{
    char abs[PATH_MAX];
    long drv = make_abs(path, abs);
    char *old;

    if (drv < 0)
        return drv;
    if (!is_dir(abs))
        return EPTHNF;
    drv = path[0] && path[1] == ':' ? ktoupper(path[0]) - 'A' : curproc->tk->curdrv;
    if (drv == U_DRV && abs[0] != 'U') {
        /* U:\C\X: that is where U: is now, and C: stays where it was, as on MiNT.
         * The shells of MShell go everywhere that way, once they see a drive U: */
        char u[PATH_MAX + 2];

        u[0] = '\\';
        u[1] = (char)(abs[0] - 'A' + 'a');
        kstrcpy(u + 2, abs[3] ? abs + 2 : "");
        old = curproc->tk->cwd[U_DRV];
        curproc->tk->cwd[U_DRV] = kstrdup(u);
        kfree(old);
        return E_OK;
    }
    drv = abs[0] - 'A';
    old = curproc->tk->cwd[drv];
    curproc->tk->cwd[drv] = abs[3] ? kstrdup(abs + 2) : NULL;
    kfree(old);
    return E_OK;
}

long d_getcwd(char *buf, short d, short len)
{
    short drv = d ? d - 1 : curproc->tk->curdrv;
    const char *c;

    if (drv < 0 || drv >= NDRIVES)
        return EDRIVE;
    c = curproc->tk->cwd[drv] ? curproc->tk->cwd[drv] : "";
    if (kstrlen(c) + 1 > len)
        return ERANGE;
    kstrcpy(buf, c);
    return E_OK;
}

long d_getpath(char *buf, short d)
{
    return d_getcwd(buf, d, PATH_MAX);
}

long d_free(long *buf, short d)
{
    short drv = d ? d - 1 : curproc->tk->curdrv;
    long tmp[4], r;

    if (drv == U_DRV) {
        const char *cwd = curproc->tk->cwd[U_DRV];

        while (cwd && *cwd == '\\')
            cwd++;
        if (cwd && *cwd && (!cwd[1] || cwd[1] == '\\'))        /* U:\C\...: that is C: */
            return d_free(buf, (short)(ktoupper(*cwd) - 'A' + 1));
        buf[2] = 512;
        if (cwd && !kstrnicmp(cwd, "PROC", 4) && (!cwd[4] || cwd[4] == '\\')) {
            /* as on MiNT, in U:\PROC this is the free memory: the MultiTOS
             * desktop shows it as "System Free Memory" */
            buf[0] = (ulong)mem_total_free() / 512;
            buf[1] = (ulong)mem_total() / 512;
            buf[3] = 1;
        } else {
            buf[0] = 0; buf[1] = 1; buf[3] = 2;
        }
        return E_OK;
    }
    klock();
    r = xfs_drive(drv) ? xfs_dfree(drv, tmp) : rom_dos("wlw", 0x36, tmp, drv + 1);
    kunlock();
    if (r == 0)
        kmemcpy(buf, tmp, 16);
    return r;
}

/* ---------------- Fsfirst / Fsnext and synthetic U: listings ---------------- */

#define DTA_MAGIC 0x53505255L      /* "SPRU" */

static short match(const char *pat, const char *name)
{
    /* TOS style: "*.*" matches everything, '*' and '?' wildcards */
    if (!kstrcmp(pat, "*.*") || !kstrcmp(pat, "*"))
        return 1;
    while (*pat) {
        if (*pat == '*') {
            pat++;
            if (!*pat)
                return 1;
            while (*name) {
                if (match(pat, name))
                    return 1;
                name++;
            }
            return 0;
        }
        if (!*name)
            return 0;
        if (*pat != '?' && ktoupper(*pat) != ktoupper(*name))
            return 0;
        pat++; name++;
    }
    return *name == 0;
}

/* entry i of a synthetic directory:
 * 0 = U:\, 1 = U:\DEV, 2 = U:\PIPE, 3 = U:\PROC */
extern short pipe_name_at(short i, char *name);
static short synth_pid;          /* U:\\KERN\\<pid> being listed */
static short synth_entry(short kind, short *ip, char *name, uchar *attr,
                         long *size)
{
    static const char *devs[] = { "CON", "TTY", "AUX", "PRN", "MIDI", "NULL" };
    long map;
    short d, n = 0, i = *ip;

    *attr = 0;
    *size = 0;
    switch (kind) {
    case 0:
        if (i == 0) { kstrcpy(name, "DEV"); *attr = 0x10; return 1; }
        if (i == 1) { kstrcpy(name, "PIPE"); *attr = 0x10; return 1; }
        if (i == 2) { kstrcpy(name, "PROC"); *attr = 0x10; return 1; }
        if (i == 3) { kstrcpy(name, "KERN"); *attr = 0x10; return 1; }
        if (i == 4) { kstrcpy(name, "SHM"); *attr = 0x10; return 1; }
        map = rom_bios("w", 10);
        for (d = 0; d < 26; d++) {
            if (!(map & (1L << d)) || d == U_DRV)
                continue;
            if (n++ == i - 5) {
                name[0] = (char)('A' + d);
                name[1] = 0;
                *attr = 0x10;
                return 1;
            }
        }
        for (d = 0; d < NULINK; d++) {      /* then the links */
            if (!ulinks[d].name[0])
                continue;
            if (n++ == i - 5) {
                kstrcpy(name, ulinks[d].name);
                *attr = 0x10;
                return 1;
            }
        }
        return 0;
    case 6:
        return shm_name_at(i, name, size);
    case 1:
        if (i < 6) { kstrcpy(name, devs[i]); return 1; }
        return xfs_dev_name_at(i - 6, name);
    case 3:
        return procfs_entry(ip, name, attr, size);
    case 4:
        return kernfs_entry(-1, ip, name, attr, size);
    case 5:
        return kernfs_entry(synth_pid, ip, name, attr, size);
    default:
        return pipe_name_at(i, name);
    }
}

static long synth_next(uchar *dta)
{
    short kind = dta[6] & 15;
    short i = (short)((dta[4] << 8) | dta[5]);
    char name[NAME_MAX];
    uchar attr;
    long size;

    synth_pid = (short)(((dta[6] >> 4) << 8) | dta[7]);
    if (kind == 5) {                /* there are few entries, but the number can be long */
        synth_pid |= dta[4] << 12;
        i = dta[5];
    }
    while (synth_entry(kind, &i, name, &attr, &size)) {
        i++;
        if (match((char *)dta + 8, name)) {
            if (kind != 5)
                dta[4] = (uchar)(i >> 8);
            dta[5] = (uchar)i;
            dta[21] = attr;
            *(ushort *)(dta + 22) = 0;
            *(ushort *)(dta + 24) = 0;
            *(long *)(dta + 26) = size;
            kstrncpy((char *)dta + 30, name, 14);
            return E_OK;
        }
    }
    return ENMFIL;
}

/* Windows and the Mac keep long names on a FAT disk in directory entries of
 * their own.  Atari's ROMs take them for files: "A..", with sizes that are
 * none (EmuTOS does not).  This goes on to the next real one. */
static long no_lfn(long r, const uchar *dta)
{
    while (r == 0 && (dta[21] & 0x3f) == 0x0f)
        r = rom_dos("w", 0x4f);
    return r;
}

static long sfirst_into(const char *spec, short attr, uchar *dta)
{
    char abs[PATH_MAX];
    long drv = make_abs(spec, abs);
    long r;

    if (drv < 0)
        return drv;
    if (drv == U_DRV) {
        char *slash = kstrrchr(abs, '\\');
        short kind = -1;
        short pid = 0;
        *slash = 0;
        if (!abs[2])
            kind = 0;
        else if (!kstricmp(abs + 2, "\\DEV"))
            kind = 1;
        else if (!kstricmp(abs + 2, "\\PIPE"))
            kind = 2;
        else if (!kstricmp(abs + 2, "\\PROC"))
            kind = 3;
        else if (!kstricmp(abs + 2, "\\KERN"))
            kind = 4;
        else if (!kstricmp(abs + 2, "\\SHM"))
            kind = 6;
        else if (!kstrnicmp(abs + 2, "\\KERN\\", 6) && kernfs_isdir(abs + 8)) {
            kind = 5;
            pid = (short)katol(abs + 8);
        }
        if (kind < 0)
            return EPTHNF;
        kmemset(dta, 0, 44);
        *(long *)dta = DTA_MAGIC;
        dta[4] = (uchar)(pid >> 12);
        dta[6] = (uchar)(kind | (((pid >> 8) & 15) << 4));
        dta[7] = (uchar)pid;
        kstrncpy((char *)dta + 8, slash + 1, 13);
        return synth_next(dta) == E_OK ? E_OK : EFILNF;
    }
    /* The search state lives in the DTA, and Hatari's GEMDOS drive also
     * keys searches by DTA address, so every search runs on its own DTA:
     * the caller's, or the directory handle's. */
    klock();
    if (xfs_drive((short)drv)) {
        r = xfs_sfirst(abs, attr, dta);
    } else {
        kbase->p_dta = (char *)dta;
        r = no_lfn(rom_dos("wlw", 0x4e, abs, attr), dta);
    }
    kunlock();
    return r;
}

static long snext_into(uchar *dta)
{
    long r;
    if (*(long *)dta == DTA_MAGIC)
        return synth_next(dta);
    if (xfs_is_dta(dta)) {
        klock();
        r = xfs_snext(dta);
        kunlock();
        return r;
    }
    klock();
    kbase->p_dta = (char *)dta;
    r = no_lfn(rom_dos("w", 0x4f), dta);
    kunlock();
    return r;
}

long f_sfirst(const char *spec, short attr)
{
    uchar *dta = (uchar *)curproc->tk->base->p_dta;
    if (!dta)
        return EINTRN;
    return sfirst_into(spec, attr, dta);
}

long f_snext(void)
{
    uchar *dta = (uchar *)curproc->tk->base->p_dta;
    if (!dta)
        return EINTRN;
    return snext_into(dta);
}

long f_setdta(char *dta)
{
    curproc->tk->base->p_dta = dta;
    return E_OK;
}

long f_getdta(void)
{
    return (long)curproc->tk->base->p_dta;
}

/* ---------------- Fxattr ---------------- */

static void fill_xattr(struct xattr *x, const uchar *dta, short drv, long index)
{
    uchar a = dta[21];
    kmemset(x, 0, sizeof(*x));
    x->mode = (a & 0x10) ? (S_IFDIR | 0777) : (S_IFREG | ((a & 1) ? 0555 : 0777));
    x->index = index;
    x->dev = drv;
    x->nlink = 1;
    x->size = *(long *)(dta + 26);
    x->blksize = 1024;
    x->nblocks = (x->size + 1023) / 1024;
    x->mtime = x->atime = x->ctime = *(short *)(dta + 22);
    x->mdate = x->adate = x->cdate = *(short *)(dta + 24);
    x->attr = a;
}

static long name_hash(const char *s)
{
    long h = 5381;
    while (*s)
        h = h * 33 + ktoupper(*s++);
    return h & 0x7fffffffL;
}

static long tos_xattr_name(const char *abs, struct xattr *x)
{
    uchar dta[44];
    long r;

    if (abs[3] == 0 && abs[0] != 'U' && !(drvmap() & (1L << (abs[0] - 'A'))))
        return EDRIVE;                  /* the root of a drive that is not there */
    if (abs[3] == 0 || abs[0] == 'U') {
        kmemset(dta, 0, sizeof(dta));
        dta[21] = 0x10;
        fill_xattr(x, dta, abs[0] - 'A', name_hash(abs));
        if (abs[0] != 'U' || abs[3] == 0)
            return E_OK;
        if (u_is(abs, "DEV")) {
            if (abs[6] && !kstrchr(abs + 7, '\\'))
                x->mode = S_IFCHR | 0666;
            return E_OK;
        }
        if (u_is(abs, "PIPE")) {
            if (abs[7])
                x->mode = S_IFIFO | 0666;
            return E_OK;
        }
        if (u_is(abs, "KERN"))
            return kernfs_xattr(abs[7] ? abs + 8 : "", x);
        if (u_is(abs, "SHM"))
            return abs[6] ? shm_stat(abs + 7, x) : E_OK;
        if (ulink_of(abs) >= 0) {
            x->mode = 0160000 | 0777;   /* S_IFLNK: Fxattr flag 1 */
            x->size = kstrlen(ulinks[ulink_of(abs)].target);
            return E_OK;
        }
        if (u_is(abs, "PROC")) {
            struct proc *pp;
            if (!abs[7])
                return E_OK;
            pp = procfs_lookup(abs + 8);
            if (!pp)
                return EFILNF;
            procfs_xattr(pp, x);
            return E_OK;
        }
        return EFILNF;
    }
    r = sfirst_into(abs, 0x17, dta);
    if (r < 0)
        return r;
    fill_xattr(x, dta, abs[0] - 'A', name_hash(abs));
    return E_OK;
}

long f_xattr(short flag, const char *name, struct xattr *x)
{
    char abs[PATH_MAX];
    long drv = flag ? make_abs_nf(name, abs) : make_abs(name, abs);
    if (drv < 0)
        return drv;
    if (xfs_drive((short)drv)) {
        long r;
        klock();
        r = xfs_xattr(abs, !flag, x);      /* flag 1: do not follow links */
        kunlock();
        return r;
    }
    return tos_xattr_name(abs, x);
}

/* ---------------- Dopendir / Dreaddir ---------------- */

struct dirh {
    ulong magic;
    short flag;
    short started;
    short done;
    char spec[PATH_MAX];
    uchar dta[44];
    struct proc *owner;
};
#define DIRH_MAGIC 0x44495248UL

long d_opendir(const char *name, short flag)
{
    char abs[PATH_MAX];
    struct dirh *d;
    long drv = make_abs(name, abs);

    if (drv < 0)
        return drv;
    if (xfs_drive((short)drv)) {
        long h, r;
        klock();
        r = xfs_opendir(abs, flag, &h);
        kunlock();
        return r < 0 ? r : h;
    }
    if (!is_dir(abs))
        return EPTHNF;
    d = kcalloc(sizeof(*d));
    if (!d)
        return ENSMEM;
    d->magic = DIRH_MAGIC;
    d->flag = flag;
    d->owner = curproc;
    kstrcpy(d->spec, abs);
    if (abs[kstrlen(abs) - 1] != '\\')
        kstrcat(d->spec, "\\");
    kstrcat(d->spec, "*.*");
    return (long)d;
}

static struct dirh *getdir(long h)
{
    struct dirh *d = (struct dirh *)h;
    if (!d || ((ulong)d & 1) || d->magic != DIRH_MAGIC)
        return NULL;
    return d;
}

long d_readdir(short len, long dirh, char *buf)
{
    struct dirh *d = getdir(dirh);
    long r;
    char *name;
    short need;

    if (!d && xfs_is_dirh(dirh)) {
        klock();
        r = xfs_readdir(dirh, len, buf);
        kunlock();
        return r;
    }
    if (!d)
        return EIHNDL;
    if (d->done)
        return ENMFIL;
    if (!d->started) {
        r = sfirst_into(d->spec, 0x17, d->dta);
        d->started = 1;
    } else {
        r = snext_into(d->dta);
    }
    if (r < 0) {
        d->done = 1;
        return ENMFIL;
    }
    name = (char *)d->dta + 30;
    need = (short)kstrlen(name) + 1 + (d->flag ? 0 : 4);
    if (need > len)
        return ERANGE;
    if (d->flag) {
        kstrcpy(buf, name);
    } else {
        *(long *)buf = name_hash(name);
        kstrcpy(buf + 4, name);
    }
    return E_OK;
}

long d_rewind(long dirh)
{
    struct dirh *d = getdir(dirh);
    if (!d && xfs_is_dirh(dirh)) {
        long r;
        klock();
        r = xfs_rewinddir(dirh);
        kunlock();
        return r;
    }
    if (!d)
        return EIHNDL;
    d->started = d->done = 0;
    return E_OK;
}

long d_closedir(long dirh)
{
    struct dirh *d = getdir(dirh);
    if (!d && xfs_is_dirh(dirh)) {
        long r;
        klock();
        r = xfs_closedir(dirh);
        kunlock();
        return r;
    }
    if (!d)
        return EIHNDL;
    d->magic = 0;
    kfree(d);
    return E_OK;
}

/* ---------------- Dpathconf / Dcntl ---------------- */

long d_pathconf(const char *name, short n)
{
    char abs[PATH_MAX];
    long drv = make_abs(name, abs);
    short pipes = (drv == U_DRV && u_is(abs, "PIPE"));

    if (drv < 0)
        return drv;
    if (xfs_drive((short)drv)) {
        long r;
        klock();
        r = xfs_pathconf(abs, n);
        kunlock();
        return r;
    }
    switch (n) {
    case -1: return 6;
    case 0:  return 0x7fffffffL;    /* open files: unlimited       */
    case 1:  return 1;              /* max links                   */
    case 2:  return PATH_MAX;
    case 3:  return pipes ? 31 : 12;
    case 4:  return pipes ? PIPESIZ : 512;
    case 5:  return pipes ? 0 : 2;  /* 2: DOS 8.3 truncation      */
    case 6:  return pipes ? 0 : 1;  /* 1: case insensitive         */
    default: return EINVFN;
    }
}

struct sprinfo {
    ushort version;          /* SpriNT version, major << 8 | minor */
    ushort mint_version;     /* what the MiNT cookie says          */
    short  nprocs;
    short  cpu;
    long   free_mem;
    ulong  ticks;
};

long d_cntl(short cmd, const char *name, long arg)
{
    switch (cmd) {
    case (short)0xde02:                 /* DEV_INSTALL, from an .XDD */
        return xfs_dev_install(name, (struct dev_descr *)arg);
    case (short)0xde00:                 /* DEV_NEWTTY */
    case (short)0xde01:                 /* DEV_NEWBIOS */
        return EINVFN;
    case SPR_CONCAP:
        return con_capture((short)arg);
    case SPR_GETINFO: {
        struct sprinfo *s = (struct sprinfo *)arg;
        struct proc *p;
        short n = 0;
        if (!s)
            return ERANGE;
        for (p = proclist; p; p = p->gnext)
            n++;
        s->version = (SPRINT_MAJOR << 8) | SPRINT_MINOR;
        s->mint_version = mint_version;
        s->nprocs = n;
        s->cpu = cpu_level;
        s->free_mem = mem_total_free();
        s->ticks = ticks;
        return E_OK;
    }
    default:
        if (name) {
            char abs[PATH_MAX];
            long drv = make_abs(name, abs), r;
            if (drv >= 0 && xfs_drive((short)drv)) {
                klock();
                r = xfs_fscntl(abs, cmd, arg);
                kunlock();
                return r;
            }
        }
        return EINVFN;
    }
}

long f_midipipe(short pid, short in, short out)
{
    struct proc *p = pid ? pid2proc(pid) : curproc;
    struct fdesc *fi = getfd(curproc, in), *fo = getfd(curproc, out);

    if (!p)
        return EFILNF;
    if (!fi || !fo)
        return EIHNDL;
    fdesc_get(fi);
    fdesc_get(fo);
    setfd(p, -4, fi);
    setfd(p, -5, fo);
    return E_OK;
}

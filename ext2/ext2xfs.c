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
 * ext2xfs.c - EXT2.XFS: ext2 images on TOS disks as drives.
 *
 * Which images: EXT2.CNF, next to SPRINT.CNF, a line for each:
 *
 *   E: C:\IMAGES\APPS.E2F          a drive letter nobody has yet, the image
 *   F: C:\IMAGES\OLD.E2F RO        for reading only
 *
 * An image that was not closed properly is checked and repaired first.  If
 * it is badly damaged it can only be read.
 *
 * Changes go to the TOS disk at the latest when nothing has been changed
 * for two seconds, or after ten; the image is then marked clean, and the
 * machine can be switched off.
 *
 * Needs SpriNT: on MiNT a file opened by a driver belongs to the process
 * that happens to run.  int is 16 bits here, as in every MiNT 1.08 driver.
 */
#include "../src/mintfs.h"

#ifndef E2_HOST
#define XSTR(x) STR(x)
#define STR(x) #x
/* The kernel calls the first byte of the text segment. */
__asm__(".text\n\t"
        "jmp " XSTR(__USER_LABEL_PREFIX__) "ext2_init");
#endif

#include "e2check.c"            /* and e2core.c with it */

#define E_OK     0L
#define EWRITF  -10L
#define EREADF  -11L
#define EWRPRO  -13L
#define EINVFN  -32L
#define EFILNF  -33L
#define EPTHNF  -34L
#define EACCDN  -36L
#define ENSMEM  -39L
#define EDRIVE  -46L
#define ENMFIL  -49L
#define ERANGE  -64L
#define ENOSPC  -91L

#define NVOL  4
#define NBUFS 32

struct vol {
    short drv;                  /* 0 = A: */
    short used, idle, busyfor;
    long fh;
    struct e2dev dev;
    struct e2fs fs;
    FILEPTR *open;              /* open files, by f->next */
};

static struct kerinfo *K;
static struct sprint_ext *X;
static struct vol vols[NVOL];

extern FILESYS ext2fs;
extern DEVDRV ext2dev;

/* gcc calls these for structures */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n)
{
    char *dp = d;
    const char *sp = s;
    while (n--)
        *dp++ = *sp++;
    return d;
}

void *memset(void *d, int c, __SIZE_TYPE__ n)
{
    char *dp = d;
    while (n--)
        *dp++ = (char)c;
    return d;
}

static void print(const char *s) { (*K->dos_tab[0x09])(s); }

static long err(short e)
{
    switch (e) {
    case E2_ENOENT:     return EFILNF;
    case E2_EEXIST:
    case E2_ECLASH:
    case E2_EISDIR:
    case E2_ENOTEMPTY:
    case E2_EINVAL:
    case E2_EMLINK:
    case E2_ECHECK:     return EACCDN;
    case E2_ENOTDIR:    return EPTHNF;
    case E2_ENOSPC:     return ENOSPC;
    case E2_ENAME:      return ERANGE;
    case E2_EROFS:      return EWRPRO;
    case E2_ENOMEM:     return ENSMEM;
    case E2_EFBIG:      return ERANGE;
    }
    return e < 0 ? EREADF : E_OK;
}

static struct vol *VOL(fcookie *fc)
{
    short i;
    for (i = 0; i < NVOL; i++)
        if (vols[i].used && vols[i].drv == (short)fc->dev)
            return &vols[i];
    return &vols[0];            /* cannot be */
}

static void cookie(fcookie *fc, struct vol *v, e2u32 ino)
{
    fc->fs = &ext2fs;
    fc->dev = (unsigned short)v->drv;
    fc->aux = 0;
    fc->index = (long)ino;
}

/* the seconds since 1970, TOS time taken as it is */
static e2u32 now(void)
{
    unsigned short t = (unsigned short)(*K->dos_tab[0x2c])();   /* Tgettime */
    unsigned short d = (unsigned short)(*K->dos_tab[0x2a])();   /* Tgetdate */
    return (e2u32)(*K->unixtim)(t, d);
}

/* before every change */
static struct e2fs *WR(struct vol *v)
{
    v->fs.now = now();
    v->idle = 0;
    return &v->fs;
}

static short in_use(void *ctx, e2u32 ino)
{
    struct vol *v = ctx;
    FILEPTR *f;

    for (f = v->open; f; f = f->next)
        if ((e2u32)f->fc.index == ino)
            return 1;
    return 0;
}

/* ---------------- the image ---------------- */

static e2s32 dread(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, void *buf)
{
    struct vol *v = ctx;
    long len = (long)(n * bs);
    return (*X->tosio)(SPR_IO_READ, v->fh, (long)(blk * bs), len, buf) == len ? 0 : -1;
}

static e2s32 dwrite(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, const void *buf)
{
    struct vol *v = ctx;
    long len = (long)(n * bs);
    return (*X->tosio)(SPR_IO_WRITE, v->fh, (long)(blk * bs), len, (void *)buf) == len ? 0 : -1;
}

/* once a second, from process 0 */
static long second(void)
{
    short i;

    for (i = 0; i < NVOL; i++) {
        struct vol *v = &vols[i];
        if (!v->used || !v->fs.changed)
            continue;
        v->idle++;
        v->busyfor++;
        if (v->idle >= 2 || v->busyfor >= 10) {
            v->fs.now = now();
            if (v->idle >= 2)
                e2_idle(&v->fs);
            else
                e2_sync(&v->fs);
            v->busyfor = 0;
        }
    }
    return 0;
}

/* ---------------- names ---------------- */

static long ef_root(short drv, fcookie *fc)
{
    short i;
    for (i = 0; i < NVOL; i++)
        if (vols[i].used && vols[i].drv == drv) {
            cookie(fc, &vols[i], E2_ROOT);
            return E_OK;
        }
    return EDRIVE;
}

static long ef_lookup(fcookie *dir, const char *name, fcookie *fc)
{
    struct vol *v = VOL(dir);
    e2u32 ino = (e2u32)dir->index;
    short e;

    if (name[0] && !(name[0] == '.' && !name[1]))
        if ((e = e2_lookup(&v->fs, (e2u32)dir->index, name, &ino)) < 0)
            return err(e);
    cookie(fc, v, ino);
    return E_OK;
}

static long ef_creat(fcookie *dir, const char *name, unsigned short mode,
                     short attrib, fcookie *fc)
{
    struct vol *v = VOL(dir);
    e2u32 ino;
    short e;

    if (attrib & 0x08)
        return EACCDN;              /* a volume label is not a file */
    if (attrib & 1)
        mode &= (unsigned short)~0222;
    e = e2_create(WR(v), (e2u32)dir->index, name, (e2u16)(mode & 07777), &ino);
    if (e < 0)
        return err(e);
    cookie(fc, v, ino);
    return E_OK;
}

static DEVDRV *ef_getdev(fcookie *fc, long *devsp)
{
    struct e2stat st;
    short e = e2_stat(&VOL(fc)->fs, (e2u32)fc->index, &st);

    if (e < 0 || (st.mode & E2_S_IFMT) != E2_S_IFREG) {
        *devsp = e < 0 ? err(e) : EACCDN;
        return 0;
    }
    *devsp = 0;
    return &ext2dev;
}

static void stamp(e2u32 t, short *time, short *date)
{
    unsigned long td = (unsigned long)(*K->dostim)((long)t);
    *time = (short)(td & 0xffff);
    *date = (short)(td >> 16);
}

static long ef_getxattr(fcookie *fc, XATTR *x)
{
    struct vol *v = VOL(fc);
    struct e2stat st;
    short e = e2_stat(&v->fs, (e2u32)fc->index, &st);
    unsigned short m;

    if (e < 0)
        return err(e);
    zero(x, sizeof(*x));
    m = st.mode & 07777;
    switch (st.mode & E2_S_IFMT) {
    case E2_S_IFDIR: m |= MFS_S_IFDIR; break;
    case E2_S_IFLNK: m |= MFS_S_IFLNK; break;
    case 0x2000:                                /* devices of a Linux: */
    case 0x6000: m |= MFS_S_IFCHR; break;       /* only for show */
    case 0x1000: m |= MFS_S_IFIFO; break;
    default:     m |= MFS_S_IFREG; break;
    }
    x->mode = m;
    x->index = (long)st.ino;
    x->dev = (unsigned short)v->drv;
    x->nlink = st.nlink;
    x->uid = st.uid;
    x->gid = st.gid;
    x->size = (long)st.size;
    x->blksize = (long)v->fs.bs;
    x->nblocks = (long)(st.blocks512 / (v->fs.bs / 512));
    stamp(st.mtime, &x->mtime, &x->mdate);
    stamp(st.atime, &x->atime, &x->adate);
    stamp(st.ctime, &x->ctime, &x->cdate);
    if ((st.mode & E2_S_IFMT) == E2_S_IFDIR)
        x->attr = 0x10;
    else if (!(st.mode & 0222))
        x->attr = 1;
    return E_OK;
}

static long setmode(fcookie *fc, unsigned short clear, unsigned short set,
                    short own, short uid, short gid)
{
    struct vol *v = VOL(fc);
    struct e2stat st;
    short e = e2_stat(&v->fs, (e2u32)fc->index, &st);

    if (e < 0)
        return err(e);
    if (own) {
        st.uid = (e2u16)uid;
        st.gid = (e2u16)gid;
    }
    return err(e2_setattr(WR(v), st.ino, (e2u16)((st.mode & ~clear) | set),
                          st.uid, st.gid, st.atime, st.mtime));
}

/* of the TOS attributes only "read only" means something here */
static long ef_chattr(fcookie *fc, short attr)
{
    struct e2stat st;
    if (e2_stat(&VOL(fc)->fs, (e2u32)fc->index, &st) == 0 &&
        ((st.mode & E2_S_IFMT) == E2_S_IFDIR ||
         !(attr & 1) == ((st.mode & 0222) != 0)))
        return E_OK;                /* nothing to change */
    return attr & 1 ? setmode(fc, 0222, 0, 0, 0, 0) : setmode(fc, 0, 0200, 0, 0, 0);
}

static long ef_chown(fcookie *fc, short uid, short gid)
{
    return setmode(fc, 0, 0, 1, uid, gid);
}

static long ef_chmode(fcookie *fc, unsigned short mode)
{
    return setmode(fc, 07777, (unsigned short)(mode & 07777), 0, 0, 0);
}

static long ef_mkdir(fcookie *dir, const char *name, unsigned short mode)
{
    e2u32 ino;
    return err(e2_mkdir(WR(VOL(dir)), (e2u32)dir->index, name, (e2u16)(mode & 07777), &ino));
}

static long ef_rmdir(fcookie *dir, const char *name)
{
    long r = err(e2_rmdir(WR(VOL(dir)), (e2u32)dir->index, name));
    return r == EFILNF ? EPTHNF : r;
}

static long ef_remove(fcookie *dir, const char *name)
{
    return err(e2_unlink(WR(VOL(dir)), (e2u32)dir->index, name));
}

static long ef_getname(fcookie *relto, fcookie *dir, char *path, short size)
{
    (void)relto; (void)dir; (void)path; (void)size;
    return EINVFN;                  /* SpriNT keeps the paths itself */
}

static long ef_rename(fcookie *od, char *on, fcookie *nd, const char *nn)
{
    struct vol *v = VOL(od);
    e2u32 a, b;
    short e;

    if (od->dev != nd->dev)
        return -48L;                /* not the same drive */
    if ((e = e2_lookup(&v->fs, (e2u32)od->index, on, &a)) < 0)
        return err(e);
    /* TOS does not replace files here, and programs count on it */
    if (e2_lookup(&v->fs, (e2u32)nd->index, nn, &b) == 0 && b != a)
        return EACCDN;
    return err(e2_rename(WR(v), (e2u32)od->index, on, (e2u32)nd->index, nn));
}

/* ---------------- directories ---------------- */

static long ef_opendir(DIR *d, short tosflag)
{
    (void)tosflag;
    d->index = 0;
    ((struct e2dir *)d->fsstuff)->pos = 0;
    return E_OK;
}

static long ef_readdir(DIR *d, char *name, short namelen, fcookie *fc)
{
    struct vol *v = VOL(&d->fc);
    struct e2dir p;
    char *nm;
    char sh[13];
    e2u32 ino;
    short e, n;
    long r;

    p = *(struct e2dir *)d->fsstuff;
    /* 256 bytes would be a lot for a kernel stack */
    nm = (*K->kmalloc)(256L);
    if (!nm)
        return ENSMEM;
    for (;;) {
        e = e2_readdir(&v->fs, (e2u32)d->fc.index, &p, nm, &ino);
        if (e <= 0) {
            r = e < 0 ? err(e) : ENMFIL;
            break;
        }
        n = slen(nm);
        if (nm[0] == '.' && (n == 1 || (n == 2 && nm[1] == '.')) &&
            (e2u32)d->fc.index == E2_ROOT)
            continue;               /* the root of a TOS drive has none */
        if (d->flags & 1) {
            if (e2_hidden(&v->fs, (e2u32)d->fc.index, nm) != 0)
                continue;
            e2_short(nm, n, sh);
            if (slen(sh) >= namelen) {
                r = ERANGE;
                break;
            }
            copy(name, sh, (e2u32)slen(sh) + 1);
        } else {
            if (n + 5 > namelen) {
                r = ERANGE;         /* goes on with the next one */
                break;
            }
            p32((e2u8 *)name, 0);
            name[0] = (char)(ino >> 24);
            name[1] = (char)(ino >> 16);
            name[2] = (char)(ino >> 8);
            name[3] = (char)ino;
            copy(name + 4, nm, (e2u32)n + 1);
        }
        cookie(fc, v, ino);
        r = E_OK;
        break;
    }
    (*K->kfree)(nm);
    *(struct e2dir *)d->fsstuff = p;
    return r;
}

static long ef_rewinddir(DIR *d) { return ef_opendir(d, 0); }
static long ef_closedir(DIR *d) { (void)d; return E_OK; }

/* ---------------- the rest ---------------- */

static long ef_pathconf(fcookie *dir, short which)
{
    (void)dir;
    switch (which) {
    case -1: return 6;
    case 0:  return 0x7fffffffL;    /* open files */
    case 1:  return 32000;          /* links */
    case 2:  return 127;            /* path: SpriNT's limit */
    case 3:  return 124;            /* name: what fits into such a path */
    case 4:  return 1024;           /* atomic write */
    case 5:  return 0;              /* long names are refused, not cut */
    case 6:  return 2;              /* case kept, but makes no difference */
    }
    return EINVFN;
}

static long ef_dfree(fcookie *dir, long *buf)
{
    struct vol *v = VOL(dir);
    e2u32 bl, bf, in, inf;

    e2_df(&v->fs, &bl, &bf, &in, &inf);
    buf[0] = v->fs.rdonly ? 0 : (long)bf;
    buf[1] = (long)bl;
    buf[2] = 512;
    buf[3] = (long)(v->fs.bs / 512);
    return E_OK;
}

static long ef_writelabel(fcookie *dir, const char *name)
{
    return err(e2_setlabel(WR(VOL(dir)), name));
}

static long ef_readlabel(fcookie *dir, char *name, short namelen)
{
    char l[17];

    e2_getlabel(&VOL(dir)->fs, l);
    if (!l[0])
        return EFILNF;
    if (namelen < 17)
        l[namelen - 1] = 0;         /* TOS labels are shorter */
    copy(name, l, (e2u32)slen(l) + 1);
    return E_OK;
}

static long ef_symlink(fcookie *dir, const char *name, const char *to)
{
    return err(e2_symlink(WR(VOL(dir)), (e2u32)dir->index, name, to));
}

static long ef_readlink(fcookie *fc, char *buf, short len)
{
    e2s32 r = e2_readlink(&VOL(fc)->fs, (e2u32)fc->index, buf, (e2u32)len);
    return r < 0 ? err((short)r) : E_OK;
}

static long ef_hardlink(fcookie *fd, const char *fn, fcookie *td, const char *tn)
{
    struct vol *v = VOL(fd);
    e2u32 ino;
    short e;

    if (fd->dev != td->dev)
        return -48L;
    if ((e = e2_lookup(&v->fs, (e2u32)fd->index, fn, &ino)) < 0)
        return err(e);
    return err(e2_link(WR(v), ino, (e2u32)td->index, tn));
}

static long ef_fscntl(fcookie *dir, const char *name, short cmd, long arg)
{
    (void)dir; (void)name; (void)cmd; (void)arg;
    return EINVFN;
}

static long ef_dskchng(short drv) { (void)drv; return 0; }
static long ef_release(fcookie *fc) { (void)fc; return E_OK; }
static long ef_dupcookie(fcookie *dst, fcookie *src) { *dst = *src; return E_OK; }

FILESYS ext2fs = {
    0, 0,
    ef_root, ef_lookup, ef_creat, ef_getdev, ef_getxattr, ef_chattr,
    ef_chown, ef_chmode, ef_mkdir, ef_rmdir, ef_remove, ef_getname,
    ef_rename, ef_opendir, ef_readdir, ef_rewinddir, ef_closedir,
    ef_pathconf, ef_dfree, ef_writelabel, ef_readlabel, ef_symlink,
    ef_readlink, ef_hardlink, ef_fscntl, ef_dskchng, ef_release,
    ef_dupcookie
};

/* ---------------- open files ---------------- */

static long fd_open(FILEPTR *f)
{
    struct vol *v = VOL(&f->fc);
    struct e2stat st;
    short e;

    if ((f->flags & 3) != 0) {
        if (v->fs.rdonly)
            return EWRPRO;
        if ((e = e2_stat(&v->fs, (e2u32)f->fc.index, &st)) < 0)
            return err(e);
        if (!(st.mode & 0222))
            return EACCDN;
    }
    f->pos = 0;
    f->next = v->open;
    v->open = f;
    return E_OK;
}

static long fd_close(FILEPTR *f, short pid)
{
    struct vol *v = VOL(&f->fc);
    FILEPTR **p;

    (void)pid;
    if (f->links > 0)
        return E_OK;
    for (p = &v->open; *p; p = &(*p)->next)
        if (*p == f) {
            *p = f->next;
            break;
        }
    if (!in_use(v, (e2u32)f->fc.index))
        return err(e2_release(&v->fs, (e2u32)f->fc.index));
    return E_OK;
}

static long fd_write(FILEPTR *f, const char *buf, long n)
{
    struct vol *v = VOL(&f->fc);
    e2s32 r;

    if (n <= 0)
        return 0;
    r = e2_write(WR(v), (e2u32)f->fc.index, (e2u32)f->pos, buf, (e2u32)n);
    if (r < 0)
        return err((short)r);
    f->pos += (long)r;
    return (long)r;
}

static long fd_read(FILEPTR *f, char *buf, long n)
{
    e2s32 r;

    if (n <= 0)
        return 0;
    r = e2_read(&VOL(&f->fc)->fs, (e2u32)f->fc.index, (e2u32)f->pos, buf, (e2u32)n);
    if (r < 0)
        return err((short)r);
    f->pos += (long)r;
    return (long)r;
}

static long fsize(FILEPTR *f)
{
    struct e2stat st;
    short e = e2_stat(&VOL(&f->fc)->fs, (e2u32)f->fc.index, &st);
    return e < 0 ? err(e) : (long)st.size;
}

static long fd_lseek(FILEPTR *f, long where, short whence)
{
    long size;

    switch (whence) {
    case 0:  break;
    case 1:  where += f->pos; break;
    case 2:
        if ((size = fsize(f)) < 0)
            return size;
        where += size;
        break;
    default: return EINVFN;
    }
    if (where < 0)
        return ERANGE;
    f->pos = where;
    return where;
}

static long fd_ioctl(FILEPTR *f, short mode, void *buf)
{
    struct vol *v = VOL(&f->fc);
    e2u32 a, b, c, d;
    long size;

    switch (mode) {
    case MFS_FIONREAD:
        if ((size = fsize(f)) < 0)
            return size;
        *(long *)buf = size > f->pos ? size - f->pos : 0;
        return E_OK;
    case MFS_FIONWRITE:
        e2_df(&v->fs, &a, &b, &c, &d);
        *(long *)buf = (long)(b * v->fs.bs);
        return E_OK;
    case MFS_FTRUNCATE:
        size = *(long *)buf;
        if (size < 0)
            return ERANGE;
        return err(e2_truncate(WR(v), (e2u32)f->fc.index, (e2u32)size));
    }
    return EINVFN;
}

static long fd_datime(FILEPTR *f, short *td, short rw)
{
    struct vol *v = VOL(&f->fc);
    struct e2stat st;
    e2u32 t;
    short e = e2_stat(&v->fs, (e2u32)f->fc.index, &st);

    if (e < 0)
        return err(e);
    if (!rw) {
        stamp(st.mtime, &td[0], &td[1]);
        return E_OK;
    }
    t = (e2u32)(*K->unixtim)((unsigned short)td[0], (unsigned short)td[1]);
    return err(e2_setattr(WR(v), st.ino, st.mode, st.uid, st.gid, t, t));
}

static long fd_select(FILEPTR *f, long proc, short mode)
{
    (void)f; (void)proc; (void)mode;
    return 1;                       /* always ready */
}

static void fd_unselect(FILEPTR *f, long proc, short mode)
{
    (void)f; (void)proc; (void)mode;
}

DEVDRV ext2dev = {
    fd_open, fd_write, fd_read, fd_lseek, fd_ioctl, fd_datime,
    fd_close, fd_select, fd_unselect, { 0, 0, 0 }
};

/* ---------------- start ---------------- */

static void say_drive(const char *path, short drv)
{
    char d[8];
    copy(d, "  ", 2);
    d[2] = (char)('A' + drv);
    copy(d + 3, ": ", 3);
    print(d);
    print(path);
}

/* mount one; the message is on the screen when it returns */
static void mount(const char *path, short drv, short ro)
{
    struct vol *v = 0;
    struct e2ckres res;
    long size;
    e2u32 len, inodes;
    e2u8 *mem;
    short i, e;
#ifndef E2_HOST
    volatile long *drvbits = (long *)0x4c2L;
#else
    extern long hostbits;
    long *drvbits = &hostbits;
#endif

    say_drive(path, drv);
    for (i = 0; i < NVOL; i++)
        if (!vols[i].used) {
            v = &vols[i];
            break;
        }
    if (!v) {
        print(": too many images\r\n");
        return;
    }
    if (drv < 2 || drv > 25 || drv == 20 || (*drvbits & (1L << drv))) {
        print(": there is a drive of that name\r\n");
        return;
    }
    zero(v, sizeof *v);
    v->drv = drv;
    v->fh = -1;
    if (!ro)
        v->fh = (*X->tosio)(SPR_IO_OPEN, 0L, 2L, 0L, (void *)path);
    if (v->fh < 0) {
        ro = 1;
        v->fh = (*X->tosio)(SPR_IO_OPEN, 0L, 0L, 0L, (void *)path);
    }
    if (v->fh < 0) {
        print(": cannot open it\r\n");
        return;
    }
    size = (*X->tosio)(SPR_IO_SIZE, v->fh, 0L, 0L, (void *)0);
    v->dev.ctx = v;
    v->dev.read = dread;
    v->dev.write = dwrite;
    v->dev.size_k = size > 0 ? (e2u32)size / 1024 : 0;
    len = e2_memsize(v->dev.size_k, 1024, NBUFS) + 4096;
    if (len < 34000UL)
        len = 34000UL;
    mem = (*K->kmalloc)((long)len);
    if (!mem) {
        print(": not enough memory\r\n");
        goto shut;
    }
    e = e2_mount(&v->fs, &v->dev, ro ? E2_RDONLY : 0, mem, len, now());
    if (e == E2_ECHECK) {
        /* the machine went down while it was in use */
        void *cm;
        long clen;

        inodes = g32(v->fs.sb + S_INODES);
        clen = (long)(e2_memsize(v->dev.size_k, 1024, NBUFS) +
                      e2_checkmem(v->dev.size_k, 1024, inodes) + 40000UL);
        print(": not closed properly, checking...");
        /* from the program memory, so that it can be given back */
        cm = (*K->umalloc)(clen);
        if (cm) {
            zero(&res, sizeof res);
            e = e2_check(&v->dev, 1, cm, (e2u32)clen, now(), 0, 0, &res);
            (*K->ufree)(cm);
        } else {
            e = E2_ENOMEM;
        }
        if (e == E2_OK && !res.serious) {
            print(res.problems > 1 ? " repaired" : " all right");
            e = e2_mount(&v->fs, &v->dev, 0, mem, len, now());
        } else {
            print(e == E2_ENOMEM ? " no memory for that" : " badly damaged");
            print(", only for reading");
            ro = 1;
            e = e2_mount(&v->fs, &v->dev, E2_RDONLY, mem, len, now());
        }
    }
    if (e < 0) {
        print(e == E2_EFEATURE ? ": made by something newer than ext2\r\n"
                               : ": not an ext2 image, or damaged\r\n");
        (*K->kfree)(mem);
        goto shut;
    }
    v->fs.in_use = in_use;
    v->fs.use_ctx = v;
    v->used = 1;
    *drvbits |= 1L << drv;
    print(ro ? " (read only)\r\n" : "\r\n");
    return;
shut:
    (*X->tosio)(SPR_IO_CLOSE, v->fh, 0L, 0L, (void *)0);
}

static short white(char c) { return c == ' ' || c == '\t'; }

/* one line of EXT2.CNF */
static void line(char *s)
{
    char *path, *end;
    short ro = 0, drv;

    while (white(*s))
        s++;
    if (!*s || *s == '#')
        return;
    drv = (short)(up(s[0]) - 'A');
    if (s[1] != ':' || drv < 0 || drv > 25) {
        print("EXT2.CNF: not understood: ");
        print(s);
        print("\r\n");
        return;
    }
    for (s += 2; white(*s) || *s == '='; s++)
        ;
    path = s;
    for (end = s; *end; end++)
        ;
    while (end > s && white(end[-1]))
        *--end = 0;
    if (end - s > 3 && white(end[-3]) && up(end[-2]) == 'R' && up(end[-1]) == 'O') {
        ro = 1;
        end -= 3;
        *end = 0;
        while (end > s && white(end[-1]))
            *--end = 0;
    }
    /* the kernel compares it with full paths in upper case or lower */
    for (; *s; s++)
        *s = *s == '/' ? '\\' : up(*s);
    if (path[0] && path[1] == ':' && path[2] == '\\')
        mount(path, drv, ro);
    else
        print("EXT2.CNF: give the image with its drive and path\r\n");
}

FILESYS *ext2_init(struct kerinfo *k)
{
    char *buf, *p, *q;
    char name[140];
    long h, n;
    short i;

    K = k;
    if (k->maj_version != 1 || k->min_version != 8 || !k->sprint ||
        ((long)k->sprint & 1) || k->sprint->magic != SPRINT_EXT_MAGIC) {
        print("EXT2.XFS: needs SpriNT\r\n");
        return 0;
    }
    X = k->sprint;
    for (n = 0; X->confdir[n] && n < 125; n++)
        name[n] = X->confdir[n];
    copy(name + n, "EXT2.CNF", 9);
    h = (*X->tosio)(SPR_IO_OPEN, 0L, 0L, 0L, name);
    if (h < 0)
        return 0;                   /* nothing to do: use no memory */
    buf = (*K->kmalloc)(2048L);
    n = buf ? (*X->tosio)(SPR_IO_READ, h, 0L, 2047L, buf) : -1;
    (*X->tosio)(SPR_IO_CLOSE, h, 0L, 0L, (void *)0);
    if (n > 0) {
        buf[n] = 0;
        print("EXT2.XFS: ext2 images\r\n");
        for (p = buf; *p; p = q) {
            for (q = p; *q && *q != '\n' && *q != '\r'; q++)
                ;
            while (*q == '\n' || *q == '\r')
                *q++ = 0;
            line(p);
        }
    }
    if (buf)
        (*K->kfree)(buf);
    for (i = 0; i < NVOL; i++)
        if (vols[i].used) {
            (*X->every_second)(second);
            return &ext2fs;
        }
    return 0;
}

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
 * ramfs.c - RAMFS.XFS, a RAM disk written to the MiNT 1.08 loadable file
 * system interface.  It is SpriNT's test of that interface, and should
 * load on MiNT/MultiTOS just the same.
 *
 * Drive R: (or the next free letter after it), up to 2 MB.  Long names
 * up to 31 characters, case preserved but not significant, directories,
 * symbolic links, a volume label.  Contents are lost at reset.
 *
 * Build with 16 bit int like every MiNT 1.08 driver:
 *   m68k-atari-mint-gcc -mshort -m68000 -O2 -fomit-frame-pointer \
 *       -ffreestanding -fno-builtin -fno-toplevel-reorder \
 *       -nostdlib -nostartfiles -o ramfs.xfs ramfs.c
 * and put it next to SPRINT.CNF (or in \MULTITOS on MultiTOS).
 */

#include "../src/mintfs.h"

#define XSTR(x) STR(x)
#define STR(x) #x

/* The kernel calls the first byte of the text segment. */
__asm__(".text\n\t"
        "jmp " XSTR(__USER_LABEL_PREFIX__) "ramfs_init");

#define MAXBYTES (2048L * 1024)
#define NAMELEN  32

#define E_OK     0L
#define EINVFN  -32L
#define EFILNF  -33L
#define EPTHNF  -34L
#define EACCDN  -36L
#define ENSMEM  -39L
#define EDRIVE  -46L
#define ENSAME  -48L
#define ENMFIL  -49L
#define ERANGE  -64L

struct node {
    char name[NAMELEN];
    unsigned short mode;
    short attr;
    unsigned short time, date;
    long size, cap;
    char *data;
    struct node *parent, *child, *next;
    long index;
    short opens;
};

static struct kerinfo *K;
static struct node root;
static short mydrv;
static long used;
static long next_index = 2;
static char label[14] = "RAMDISK";

extern FILESYS ramfs;
extern DEVDRV ramdev;

/* ---------------- little helpers (no libc here) ---------------- */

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

static void lcopy(char *d, const char *s, long n)
{
    while (n-- > 0)
        *d++ = *s++;
}

static void lzero(char *d, long n)
{
    while (n-- > 0)
        *d++ = 0;
}

static short slen(const char *s)
{
    short n = 0;
    while (*s++)
        n++;
    return n;
}

static void scopy(char *d, const char *s, short max)
{
    while (*s && max-- > 1)
        *d++ = *s++;
    *d = 0;
}

static char up(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static void stamp(struct node *n)
{
    n->time = (unsigned short)(*K->dos_tab[0x2c])();   /* Tgettime */
    n->date = (unsigned short)(*K->dos_tab[0x2a])();   /* Tgetdate */
}

static struct node *NODE(fcookie *fc)
{
    return (struct node *)fc->index;
}

static void mkcookie(fcookie *fc, struct node *n)
{
    fc->fs = &ramfs;
    fc->dev = (unsigned short)mydrv;
    fc->aux = 0;
    fc->index = (long)n;
}

static struct node *find(struct node *dir, const char *name)
{
    struct node *n;
    for (n = dir->child; n; n = n->next)
        if ((*K->stricmp)(n->name, name) == 0)
            return n;
    return 0;
}

static long newnode(struct node *dir, const char *name, unsigned short mode,
                    struct node **out)
{
    struct node *n;

    if (!name[0] || slen(name) >= NAMELEN)
        return ERANGE;
    if (find(dir, name))
        return EACCDN;
    n = (*K->kmalloc)(sizeof(struct node));
    if (!n)
        return ENSMEM;
    lzero((char *)n, sizeof(*n));
    scopy(n->name, name, NAMELEN);
    n->mode = mode;
    n->parent = dir;
    n->index = next_index++;
    stamp(n);
    n->next = dir->child;
    dir->child = n;
    stamp(dir);
    *out = n;
    return E_OK;
}

static void unlink_node(struct node *n)
{
    struct node **pp = &n->parent->child;
    while (*pp && *pp != n)
        pp = &(*pp)->next;
    if (*pp)
        *pp = n->next;
    stamp(n->parent);
}

static void freenode(struct node *n)
{
    if (n->data) {
        used -= n->cap;
        (*K->kfree)(n->data);
    }
    (*K->kfree)(n);
}

/* make room for size bytes */
static long grow(struct node *n, long size)
{
    long cap;
    char *d;

    if (size <= n->cap)
        return E_OK;
    cap = n->cap ? n->cap : 512;
    while (cap < size)
        cap += cap;
    if (used - n->cap + cap > MAXBYTES)
        return ENSMEM;
    d = (*K->kmalloc)(cap);
    if (!d)
        return ENSMEM;
    if (n->data) {
        lcopy(d, n->data, n->size);
        (*K->kfree)(n->data);
    }
    used += cap - n->cap;
    n->data = d;
    n->cap = cap;
    return E_OK;
}

/* ---------------- the file system ---------------- */

static long rf_root(short drv, fcookie *fc)
{
    if (drv != mydrv)
        return EDRIVE;
    mkcookie(fc, &root);
    return E_OK;
}

static long rf_lookup(fcookie *dir, const char *name, fcookie *fc)
{
    struct node *d = NODE(dir), *n;

    if (!name[0] || (name[0] == '.' && !name[1])) {
        mkcookie(fc, d);
        return E_OK;
    }
    if (name[0] == '.' && name[1] == '.' && !name[2]) {
        mkcookie(fc, d->parent);
        return E_OK;
    }
    n = find(d, name);
    if (!n)
        return EFILNF;
    mkcookie(fc, n);
    return E_OK;
}

static long rf_creat(fcookie *dir, const char *name, unsigned short mode,
                     short attrib, fcookie *fc)
{
    struct node *n;
    long r = newnode(NODE(dir), name, (unsigned short)(MFS_S_IFREG | (mode & 07777)), &n);
    if (r < 0)
        return r;
    n->attr = (short)(attrib & 0x27);
    mkcookie(fc, n);
    return E_OK;
}

static DEVDRV *rf_getdev(fcookie *fc, long *devsp)
{
    struct node *n = NODE(fc);
    if ((n->mode & MFS_S_IFMT) != MFS_S_IFREG) {
        *devsp = EACCDN;
        return 0;
    }
    *devsp = 0;
    return &ramdev;
}

static long rf_getxattr(fcookie *fc, XATTR *x)
{
    struct node *n = NODE(fc);

    lzero((char *)x, sizeof(*x));
    x->mode = n->mode;
    x->index = n->index;
    x->dev = (unsigned short)mydrv;
    x->nlink = 1;
    x->size = n->size;
    x->blksize = 1024;
    x->nblocks = (n->size + 1023) >> 10;
    x->mtime = x->atime = x->ctime = (short)n->time;
    x->mdate = x->adate = x->cdate = (short)n->date;
    x->attr = n->attr;
    if ((n->mode & MFS_S_IFMT) == MFS_S_IFDIR)
        x->attr |= 0x10;
    return E_OK;
}

static long rf_chattr(fcookie *fc, short attr)
{
    NODE(fc)->attr = (short)(attr & 0x27);
    return E_OK;
}

static long rf_chown(fcookie *fc, short uid, short gid)
{
    (void)fc; (void)uid; (void)gid;
    return EINVFN;
}

static long rf_chmode(fcookie *fc, unsigned short mode)
{
    struct node *n = NODE(fc);
    n->mode = (unsigned short)((n->mode & MFS_S_IFMT) | (mode & 07777));
    return E_OK;
}

static long rf_mkdir(fcookie *dir, const char *name, unsigned short mode)
{
    struct node *n;
    return newnode(NODE(dir), name, (unsigned short)(MFS_S_IFDIR | (mode & 07777)), &n);
}

static long rf_rmdir(fcookie *dir, const char *name)
{
    struct node *n = find(NODE(dir), name);
    if (!n)
        return EPTHNF;
    if ((n->mode & MFS_S_IFMT) != MFS_S_IFDIR)
        return EACCDN;
    if (n->child)
        return EACCDN;              /* not empty */
    unlink_node(n);
    freenode(n);
    return E_OK;
}

static long rf_remove(fcookie *dir, const char *name)
{
    struct node *n = find(NODE(dir), name);
    if (!n)
        return EFILNF;
    if ((n->mode & MFS_S_IFMT) == MFS_S_IFDIR)
        return EACCDN;
    if (n->opens > 0)
        return EACCDN;              /* in use */
    unlink_node(n);
    freenode(n);
    return E_OK;
}

static long rf_getname(fcookie *relto, fcookie *dir, char *path, short size)
{
    struct node *stop = NODE(relto), *n;
    char tmp[256];
    short pos = sizeof(tmp) - 1;

    tmp[pos] = 0;
    for (n = NODE(dir); n != stop && n != &root; n = n->parent) {
        short l = slen(n->name);
        if (pos - l - 1 < 0)
            return ERANGE;
        pos -= l;
        lcopy(tmp + pos, n->name, l);
        tmp[--pos] = '\\';
    }
    if (size <= 0)
        size = 128;
    if ((short)(sizeof(tmp) - pos) > size)
        return ERANGE;
    scopy(path, tmp + pos, size);
    return E_OK;
}

static long rf_rename(fcookie *olddir, char *oldname, fcookie *newdir,
                      const char *newname)
{
    struct node *od = NODE(olddir), *nd = NODE(newdir), *n, *p;

    n = find(od, oldname);
    if (!n)
        return EFILNF;
    if (!newname[0] || slen(newname) >= NAMELEN)
        return ERANGE;
    p = find(nd, newname);
    if (p && p != n)
        return EACCDN;
    for (p = nd; p != &root; p = p->parent)
        if (p == n)
            return EACCDN;          /* into itself */
    unlink_node(n);
    scopy(n->name, newname, NAMELEN);
    n->parent = nd;
    n->next = nd->child;
    nd->child = n;
    stamp(nd);
    return E_OK;
}

/* fsstuff holds the next child; index counts "." and ".." */
static long rf_opendir(DIR *d, short tosflag)
{
    (void)tosflag;
    d->index = 0;
    *(struct node **)d->fsstuff = NODE(&d->fc)->child;
    return E_OK;
}

static void tosname(char *out, const char *in)
{
    const char *dot = 0, *p;
    short i;

    for (p = in; *p; p++)
        if (*p == '.' && p != in)
            dot = p;
    for (i = 0, p = in; *p && p != dot && i < 8; p++)
        if (*p != '.' || p == in)
            out[i++] = up(*p);
    if (dot) {
        short k;
        out[i++] = '.';
        for (k = 0, p = dot + 1; *p && k < 3; p++, k++)
            out[i++] = up(*p);
    }
    out[i] = 0;
}

static long rf_readdir(DIR *d, char *name, short namelen, fcookie *fc)
{
    struct node *dir = NODE(&d->fc), *n;
    char tmp[NAMELEN];
    const char *nm;
    long index;

    if (d->index == 0 && dir != &root) {
        d->index = 1;
        nm = ".";
        n = dir;
    } else if (d->index <= 1 && dir != &root) {
        d->index = 2;
        nm = "..";
        n = dir->parent;
    } else {
        d->index = 2;
        n = *(struct node **)d->fsstuff;
        if (!n)
            return ENMFIL;
        *(struct node **)d->fsstuff = n->next;
        nm = n->name;
    }
    index = n->index;
    if (d->flags & 1) {             /* TOS mode: 8.3, upper case */
        if (nm[0] == '.')
            scopy(tmp, nm, sizeof(tmp));
        else
            tosname(tmp, nm);
        if (slen(tmp) >= namelen)
            return ERANGE;
        scopy(name, tmp, namelen);
    } else {
        if (slen(nm) + 4 >= namelen)
            return ERANGE;
        *(long *)name = index;
        scopy(name + 4, nm, namelen - 4);
    }
    mkcookie(fc, n);
    return E_OK;
}

static long rf_rewinddir(DIR *d)
{
    return rf_opendir(d, (short)(d->flags & 1));
}

static long rf_closedir(DIR *d)
{
    (void)d;
    return E_OK;
}

static long rf_pathconf(fcookie *dir, short which)
{
    (void)dir;
    switch (which) {
    case -1: return 6;
    case 0:  return 0x7fffffffL;    /* open files */
    case 1:  return 1;              /* links */
    case 2:  return 128;            /* path */
    case 3:  return NAMELEN - 1;    /* name */
    case 4:  return 1024;           /* atomic write */
    case 5:  return 0;              /* long names are refused, not cut */
    case 6:  return 2;              /* case preserved, not significant */
    default: return EINVFN;
    }
}

static long rf_dfree(fcookie *dir, long *buf)
{
    (void)dir;
    buf[0] = (MAXBYTES - used) >> 10;    /* free clusters */
    buf[1] = MAXBYTES >> 10;             /* clusters */
    buf[2] = 512;                        /* bytes per sector */
    buf[3] = 2;                          /* sectors per cluster */
    return E_OK;
}

static long rf_writelabel(fcookie *dir, const char *name)
{
    (void)dir;
    scopy(label, name, sizeof(label));
    return E_OK;
}

static long rf_readlabel(fcookie *dir, char *name, short namelen)
{
    (void)dir;
    if (slen(label) >= namelen)
        return ERANGE;
    scopy(name, label, namelen);
    return E_OK;
}

static long rf_symlink(fcookie *dir, const char *name, const char *to)
{
    struct node *n;
    long l = slen(to), r;

    r = newnode(NODE(dir), name, (unsigned short)(MFS_S_IFLNK | 0777), &n);
    if (r < 0)
        return r;
    r = grow(n, l + 1);
    if (r < 0) {
        unlink_node(n);
        freenode(n);
        return r;
    }
    lcopy(n->data, to, l + 1);
    n->size = l;
    return E_OK;
}

static long rf_readlink(fcookie *fc, char *buf, short len)
{
    struct node *n = NODE(fc);
    if ((n->mode & MFS_S_IFMT) != MFS_S_IFLNK)
        return EINVFN;
    if (n->size >= len)
        return ERANGE;
    lcopy(buf, n->data, n->size);
    buf[n->size] = 0;
    return E_OK;
}

static long rf_hardlink(fcookie *a, const char *an, fcookie *b, const char *bn)
{
    (void)a; (void)an; (void)b; (void)bn;
    return EINVFN;
}

static long rf_fscntl(fcookie *dir, const char *name, short cmd, long arg)
{
    (void)dir; (void)name; (void)cmd; (void)arg;
    return EINVFN;
}

static long rf_dskchng(short drv)
{
    (void)drv;
    return 0;
}

static long rf_release(fcookie *fc)
{
    (void)fc;
    return E_OK;
}

static long rf_dupcookie(fcookie *dst, fcookie *src)
{
    dst->fs = src->fs;
    dst->dev = src->dev;
    dst->aux = src->aux;
    dst->index = src->index;
    return E_OK;
}

FILESYS ramfs = {
    0, 0,
    rf_root, rf_lookup, rf_creat, rf_getdev, rf_getxattr, rf_chattr,
    rf_chown, rf_chmode, rf_mkdir, rf_rmdir, rf_remove, rf_getname,
    rf_rename, rf_opendir, rf_readdir, rf_rewinddir, rf_closedir,
    rf_pathconf, rf_dfree, rf_writelabel, rf_readlabel, rf_symlink,
    rf_readlink, rf_hardlink, rf_fscntl, rf_dskchng, rf_release,
    rf_dupcookie
};

/* ---------------- open files ---------------- */

static long rd_open(FILEPTR *f)
{
    struct node *n = NODE(&f->fc);
    if ((f->flags & 3) != 0 && (n->attr & 1))
        return EACCDN;              /* read-only file */
    n->opens++;
    f->pos = 0;
    return E_OK;
}

static long rd_write(FILEPTR *f, const char *buf, long len)
{
    struct node *n = NODE(&f->fc);
    long r;

    if (len <= 0)
        return 0;
    r = grow(n, f->pos + len);
    if (r < 0)
        return r;
    if (f->pos > n->size)
        lzero(n->data + n->size, f->pos - n->size);
    lcopy(n->data + f->pos, buf, len);
    f->pos += len;
    if (f->pos > n->size)
        n->size = f->pos;
    stamp(n);
    return len;
}

static long rd_read(FILEPTR *f, char *buf, long len)
{
    struct node *n = NODE(&f->fc);
    long left = n->size - f->pos;

    if (left <= 0)
        return 0;
    if (len > left)
        len = left;
    lcopy(buf, n->data + f->pos, len);
    f->pos += len;
    return len;
}

static long rd_lseek(FILEPTR *f, long where, short whence)
{
    struct node *n = NODE(&f->fc);
    long np;

    switch (whence) {
    case 0:  np = where; break;
    case 1:  np = f->pos + where; break;
    case 2:  np = n->size + where; break;
    default: return EINVFN;
    }
    if (np < 0)
        return ERANGE;
    f->pos = np;
    return np;
}

static long rd_ioctl(FILEPTR *f, short mode, void *buf)
{
    struct node *n = NODE(&f->fc);

    switch (mode) {
    case MFS_FIONREAD:
        *(long *)buf = n->size > f->pos ? n->size - f->pos : 0;
        return E_OK;
    case MFS_FIONWRITE:
        *(long *)buf = MAXBYTES - used;
        return E_OK;
    case MFS_FTRUNCATE: {
        long size = *(long *)buf;
        if (size < 0)
            return ERANGE;
        if (size > n->size) {
            long r = grow(n, size);
            if (r < 0)
                return r;
            lzero(n->data + n->size, size - n->size);
        }
        n->size = size;
        stamp(n);
        return E_OK;
    }
    default:
        return EINVFN;
    }
}

static long rd_datime(FILEPTR *f, short *td, short rwflag)
{
    struct node *n = NODE(&f->fc);
    if (rwflag) {
        n->time = (unsigned short)td[0];
        n->date = (unsigned short)td[1];
    } else {
        td[0] = (short)n->time;
        td[1] = (short)n->date;
    }
    return E_OK;
}

static long rd_close(FILEPTR *f, short pid)
{
    struct node *n = NODE(&f->fc);
    (void)pid;
    if (f->links <= 0 && n->opens > 0)   /* last close of this FILEPTR */
        n->opens--;
    return E_OK;
}

static long rd_select(FILEPTR *f, long proc, short mode)
{
    (void)f; (void)proc; (void)mode;
    return 1;                       /* always ready */
}

static void rd_unselect(FILEPTR *f, long proc, short mode)
{
    (void)f; (void)proc; (void)mode;
}

DEVDRV ramdev = {
    rd_open, rd_write, rd_read, rd_lseek, rd_ioctl, rd_datime,
    rd_close, rd_select, rd_unselect, { 0, 0, 0 }
};

/* ---------------- start ---------------- */

FILESYS *ramfs_init(struct kerinfo *k)
{
    volatile long *drvbits = (long *)0x4c2L;
    short d;

    K = k;
    /* R: if free, else the next free letter; never U: */
    for (d = 'R' - 'A'; d < 26; d++)
        if (d != 'U' - 'A' && !(*drvbits & (1L << d)))
            break;
    if (d >= 26)
        return 0;
    mydrv = d;
    *drvbits |= 1L << d;            /* the kernel runs drivers in supervisor mode */

    lzero((char *)&root, sizeof(root));
    root.mode = MFS_S_IFDIR | 0777;
    root.parent = &root;
    root.index = 1;
    stamp(&root);

    (*K->dos_tab[0x09])("RAMFS.XFS: RAM disk on drive ");      /* Cconws */
    (*K->dos_tab[0x02])((short)('A' + d));                       /* Cconout */
    (*K->dos_tab[0x09])(":\r\n");
    return &ramfs;
}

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

/* e2img.c - see e2img.h */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e2img.h"

#define CHUNK (32L * 1024)
#define NBUF  48

/* ================= the files of this side ================= */

struct tosent {
    char name[256];
    int isdir;
    unsigned long size, time;       /* seconds since 1970                 */
};

#if defined(__MINT__) || defined(__atarist__)

#include <osbind.h>
#define SEP '\\'

static long days(long y, long m, long d)    /* since 1970 */
{
    if (m <= 2) {
        y--;
        m += 12;
    }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 1 - 719468L;
}

static unsigned long totime(unsigned short t, unsigned short d)
{
    return days(1980 + (d >> 9), (d >> 5) & 15, d & 31) * 86400UL +
           (t >> 11) * 3600UL + ((t >> 5) & 63) * 60UL + (t & 31) * 2UL;
}

static void fromtime(unsigned long s, unsigned short *t, unsigned short *d)
{
    long z = s / 86400UL + 719468L, era = z / 146097L, doe = z - era * 146097L;
    long yoe = (doe - doe / 1460 + doe / 36524L - doe / 146096L) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    long y = yoe + era * 400 + (mp >= 10), m = mp < 10 ? mp + 3 : mp - 9;
    unsigned long r = s % 86400UL;

    if (y < 1980)
        y = 1980;
    *d = (unsigned short)(((y - 1980) << 9) | (m << 5) | (doy - (153 * mp + 2) / 5 + 1));
    *t = (unsigned short)(((r / 3600) << 11) | ((r / 60 % 60) << 5) | (r % 60 / 2));
}

unsigned long img_now(void)
{
    return totime((unsigned short)Tgettime(), (unsigned short)Tgetdate());
}

static long rd200(void) { return *(volatile long *)0x4baL; }
unsigned long img_ticks(void) { return (unsigned long)Supexec(rd200); }

static long f_open(const char *n, int wr) { return Fopen(n, wr ? 2 : 0); }
static long f_make(const char *n) { return Fcreate(n, 0); }
static void f_close(long h) { Fclose((short)h); }
static long f_read(long h, void *b, long n) { return Fread((short)h, n, b); }
static long f_write(long h, const void *b, long n) { return Fwrite((short)h, n, (void *)b); }
static long f_seek(long h, unsigned long p) { return Fseek((long)p, (short)h, 0); }
static long f_size(long h)
{
    long n = Fseek(0L, (short)h, 2);
    Fseek(0L, (short)h, 0);
    return n;
}
static void f_delete(const char *n) { Fdelete(n); }
static int f_mkdir(const char *n)
{
    long r = Dcreate(n);
    return r == 0 ? 0 : -1;
}
static void f_settime(const char *n, long h, unsigned long s)
{
    unsigned short td[2];
    (void)n;
    fromtime(s, &td[0], &td[1]);
    Fdatime((void *)td, (short)h, 1);
}

struct lister {
    char dta[44];
    char pat[IMG_PATH];
    int first;
};

static int list_open(struct lister *l, const char *dir)
{
    size_t n = strlen(dir);
    if (n + 6 > sizeof l->pat)
        return -1;
    strcpy(l->pat, dir);
    if (n && l->pat[n - 1] != SEP && l->pat[n - 1] != ':')
        l->pat[n++] = SEP;
    strcpy(l->pat + n, "*.*");
    l->first = 1;
    return 0;
}

static void fromdta(const char *dta, struct tosent *t)
{
    strcpy(t->name, dta + 30);
    t->isdir = (dta[21] & 0x10) != 0;
    t->size = *(const unsigned long *)(dta + 26);
    t->time = totime(*(const unsigned short *)(dta + 22), *(const unsigned short *)(dta + 24));
}

/* 1: an entry.  The DTA is set again each time: others use it too. */
static int list_next(struct lister *l, struct tosent *t)
{
    long r;
    void *old = (void *)Fgetdta();

    do {
        Fsetdta((void *)l->dta);
        r = l->first ? Fsfirst(l->pat, 0x17) : Fsnext();
        l->first = 0;
        Fsetdta(old);
        if (r != 0)
            return 0;
        fromdta(l->dta, t);
    } while (!strcmp(t->name, ".") || !strcmp(t->name, ".."));
    return 1;
}
static void list_close(struct lister *l) { (void)l; }

static int f_stat(const char *n, struct tosent *t)
{
    long dtabuf[11];                /* must be even */
    char *dta = (char *)dtabuf;
    void *old = (void *)Fgetdta();
    long r;

    Fsetdta((void *)dta);
    r = Fsfirst(n, 0x17);
    Fsetdta(old);
    if (r != 0)
        return -1;
    fromdta(dta, t);
    return 0;
}

static unsigned long f_free(const char *path)       /* KB free */
{
    long b[4];
    int d = path[0] && path[1] == ':' ? (path[0] & 0x5f) - 'A' + 1 : 0;
    if (Dfree(b, d) != 0)
        return 0xffffffffUL;
    return (unsigned long)(b[0] * b[3]) * (unsigned long)b[2] / 1024UL;
}

#else   /* the host, for the tests */

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#define SEP '/'

unsigned long img_now(void) { return (unsigned long)time(NULL); }
unsigned long img_ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)(t.tv_sec * 200 + t.tv_nsec / 5000000);
}
static long f_open(const char *n, int wr) { return open(n, wr ? O_RDWR : O_RDONLY); }
static long f_make(const char *n) { return open(n, O_RDWR | O_CREAT | O_TRUNC, 0644); }
static void f_close(long h) { close((int)h); }
static long f_read(long h, void *b, long n) { return read((int)h, b, (size_t)n); }
static long f_write(long h, const void *b, long n) { return write((int)h, b, (size_t)n); }
static long f_seek(long h, unsigned long p) { return lseek((int)h, (off_t)p, SEEK_SET); }
static long f_size(long h) { struct stat s; return fstat((int)h, &s) ? -1 : (long)s.st_size; }
static void f_delete(const char *n) { unlink(n); }
static int f_mkdir(const char *n) { return mkdir(n, 0755); }
static void f_settime(const char *n, long h, unsigned long s)
{
    struct utimbuf u;
    (void)h;
    u.actime = u.modtime = (time_t)s;
    utime(n, &u);
}
struct lister { DIR *d; char path[IMG_PATH]; };
static int f_stat(const char *n, struct tosent *t)
{
    struct stat s;
    const char *b = strrchr(n, '/');
    if (stat(n, &s))
        return -1;
    strcpy(t->name, b ? b + 1 : n);
    t->isdir = S_ISDIR(s.st_mode);
    t->size = (unsigned long)s.st_size;
    t->time = (unsigned long)s.st_mtime;
    return 0;
}
static int list_open(struct lister *l, const char *dir)
{
    strcpy(l->path, dir);
    return (l->d = opendir(*dir ? dir : ".")) ? 0 : -1;
}
static int list_next(struct lister *l, struct tosent *t)
{
    struct dirent *e;
    char p[IMG_PATH + 300];
    while ((e = readdir(l->d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        sprintf(p, "%s/%s", l->path, e->d_name);
        if (f_stat(p, t) == 0)
            return 1;
    }
    return 0;
}
static void list_close(struct lister *l) { closedir(l->d); }
static unsigned long f_free(const char *p) { (void)p; return 0xffffffffUL; }

#endif

long img_rawopen(const char *name) { return f_make(name); }
long img_rawio(long h, long pos, void *buf, long n, int write)
{
    if (f_seek(h, (unsigned long)pos) < 0)
        return -1;
    return write ? f_write(h, buf, n) : f_read(h, buf, n);
}
void img_rawclose(long h, const char *name)
{
    f_close(h);
    f_delete(name);
}

/* ================= the image as a device ================= */

static e2s32 dev_read(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, void *buf)
{
    long h = *(long *)ctx, len = (long)(n * bs);
    if (f_seek(h, (unsigned long)blk * bs) < 0 || f_read(h, buf, len) != len)
        return -1;
    return 0;
}

static e2s32 dev_write(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, const void *buf)
{
    long h = *(long *)ctx, len = (long)(n * bs);
    if (f_seek(h, (unsigned long)blk * bs) < 0 || f_write(h, buf, len) != len)
        return -1;
    return 0;
}

static void dev_init(struct e2dev *d, long *fh, unsigned long size_k)
{
    d->ctx = fh;
    d->read = dev_read;
    d->write = dev_write;
    d->size_k = (e2u32)size_k;
}

const char *img_error(int e)
{
    switch (e) {
    case E2_OK:         return "all right";
    case E2_EIO:        return "the image file could not be read or written";
    case E2_ENOENT:     return "not found";
    case E2_EEXIST:     return "that name exists already";
    case E2_ECLASH:     return "another file there has the same short (8.3) name";
    case E2_ENOSPC:     return "the image is full";
    case E2_ENOTDIR:    return "not a folder";
    case E2_EISDIR:     return "that is a folder";
    case E2_ENOTEMPTY:  return "the folder is not empty";
    case E2_EINVAL:     return "that is not possible";
    case E2_ENAME:      return "not a good name";
    case E2_EROFS:      return "the image is open for reading only";
    case E2_EFORMAT:    return "not an ext2 image, or damaged";
    case E2_EFEATURE:   return "made with features this program does not know (ext3, ext4?)";
    case E2_ECHECK:     return "the image was not closed properly: check it first";
    case E2_ENOMEM:     return "not enough memory";
    case E2_EFBIG:      return "too large";
    case E2_EMLINK:     return "too many folders in there";
    case IMG_EOPEN:     return "cannot open or make the file on the TOS disk";
    case IMG_EREAD:     return "cannot read the file on the TOS disk";
    case IMG_EWRITE:    return "cannot write to the TOS disk (full?)";
    case IMG_ESTOP:     return "stopped";
    case IMG_EDEEP:     return "the path is too long";
    case IMG_EEXIST:    return "there is a file of that name on the TOS disk";
    }
    return "unknown error";
}

const char *img_problem(short k)
{
    switch (k) {
    case CK_BLOCKS:   return "wrong number of blocks";
    case CK_BEYOND:   return "space behind the end of a file";
    case CK_DEAD:     return "deleted file not cleared away";
    case CK_ENTRY:    return "name without a file";
    case CK_TWICE:    return "folder with two names";
    case CK_PARENT:   return "folder with a wrong parent";
    case CK_EMPTY:    return "empty file without a name";
    case CK_LOST:     return "file or folder without a name (goes to lost+found)";
    case CK_LINKS:    return "wrong number of names";
    case CK_BITMAP:   return "wrong list of free space";
    case CK_COUNTS:   return "wrong amount of free space";
    case CK_UNCLEAN:  return "not closed properly";
    case CK_BADBLOCK: return "SERIOUS: impossible block number";
    case CK_SHARED:   return "SERIOUS: two files use the same space";
    case CK_BADDIR:   return "SERIOUS: damaged folder";
    case CK_BADINODE: return "SERIOUS: damaged file record";
    }
    return "?";
}

/* ================= making, opening, closing ================= */

int img_create(const char *file, unsigned long size_k, const char *label,
               img_progress pr, void *ctx)
{
    struct tosent t;
    struct e2dev dev;
    char *buf;
    long h;
    unsigned long k;
    int e = 0, i;
    e2u8 uuid[16];
    unsigned long r = img_now() * 2654435761UL + img_ticks();

    if (size_k < 64 || size_k > 2000000UL)
        return E2_EINVAL;
    if (f_stat(file, &t) == 0)
        return IMG_EEXIST;
    if (f_free(file) < size_k + 32)
        return IMG_EWRITE;
    if (!(buf = calloc(1, CHUNK)))
        return E2_ENOMEM;
    if ((h = f_make(file)) < 0) {
        free(buf);
        return IMG_EOPEN;
    }
    /* All of it now, so that TOS never has to change its FAT for this file
     * again. */
    for (k = 0; k < size_k && !e; k += CHUNK / 1024) {
        long n = CHUNK;
        if (size_k - k < CHUNK / 1024)
            n = (long)(size_k - k) * 1024;
        if (f_write(h, buf, n) != n)
            e = IMG_EWRITE;
        else if (pr && !pr(ctx, file, k, size_k))
            e = IMG_ESTOP;
    }
    if (!e) {
        for (i = 0; i < 16; i++) {
            r = r * 1103515245UL + 12345UL;
            uuid[i] = (e2u8)(r >> 16);
        }
        uuid[6] = (e2u8)((uuid[6] & 0x0f) | 0x40);
        uuid[8] = (e2u8)((uuid[8] & 0x3f) | 0x80);
        dev_init(&dev, &h, size_k);
        e = e2_mkfs(&dev, 1024, 0, label, uuid, (e2u32)img_now(), buf);
    }
    f_close(h);
    free(buf);
    if (e)
        f_delete(file);
    return e;
}

int img_open(struct img *im, const char *file, int rdonly)
{
    long size;
    e2u32 len;
    int e;

    memset(im, 0, sizeof *im);
    if ((im->fh = f_open(file, !rdonly)) < 0)
        return IMG_EOPEN;
    size = f_size(im->fh);
    if (size < 0) {
        f_close(im->fh);
        return IMG_EREAD;
    }
    dev_init(&im->dev, &im->fh, (unsigned long)size / 1024);
    /* enough for blocks of 4 KB too */
    len = e2_memsize(im->dev.size_k, 1024, NBUF);
    if (len < 50000UL)
        len = 50000UL;
    if (!(im->mem = malloc(len))) {
        f_close(im->fh);
        return E2_ENOMEM;
    }
    e = e2_mount(&im->fs, &im->dev, rdonly ? E2_RDONLY : 0, im->mem, len, (e2u32)img_now());
    if (e < 0) {
        free(im->mem);
        f_close(im->fh);
        return e;
    }
    im->open = 1;
    im->rdonly = (short)rdonly;
    return 0;
}

int img_sync(struct img *im)
{
    im->fs.now = (e2u32)img_now();
    return e2_sync(&im->fs);
}

int img_close(struct img *im)
{
    int e;

    if (!im->open)
        return 0;
    im->fs.now = (e2u32)img_now();
    e = e2_unmount(&im->fs);
    f_close(im->fh);
    free(im->mem);
    im->open = 0;
    return e;
}

int img_check(const char *file, int fix, struct e2ckres *res,
              void (*say)(void *, short, e2u32, e2u32), void *ctx)
{
    struct e2dev dev;
    long h, size;
    e2u32 len;
    void *m;
    int e;
    unsigned char sb[1024];
    unsigned long inodes;

    if ((h = f_open(file, fix)) < 0)
        return IMG_EOPEN;
    size = f_size(h);
    if (size < 61440L || f_seek(h, 1024) < 0 || f_read(h, sb, 1024) != 1024) {
        f_close(h);
        return size < 61440L ? E2_EFORMAT : IMG_EREAD;
    }
    dev_init(&dev, &h, (unsigned long)size / 1024);
    inodes = sb[0] | (unsigned long)sb[1] << 8 | (unsigned long)sb[2] << 16;
    len = e2_memsize(dev.size_k, 1024, NBUF) + e2_checkmem(dev.size_k, 1024, (e2u32)inodes) + 40000UL;
    if (!(m = malloc(len))) {
        f_close(h);
        return E2_ENOMEM;
    }
    e = e2_check(&dev, (short)fix, m, len, (e2u32)img_now(), say, ctx, res);
    free(m);
    f_close(h);
    return e;
}

/* ================= paths in the image ================= */

static int issep(char c) { return c == '/' || c == '\\'; }

static int step(struct img *im, const char **p, e2u32 *ino)
{
    char name[256];
    int n = 0;
    struct e2stat st;
    int e;

    while (**p && !issep(**p)) {
        if (n == 255)
            return E2_ENAME;
        name[n++] = *(*p)++;
    }
    name[n] = 0;
    while (issep(**p))
        (*p)++;
    if (!strcmp(name, "."))
        return 0;
    if ((e = e2_stat(&im->fs, *ino, &st)) < 0)
        return e;
    if ((st.mode & E2_S_IFMT) != E2_S_IFDIR)
        return E2_ENOTDIR;
    return e2_lookup(&im->fs, *ino, name, ino);
}

int img_find(struct img *im, const char *path, e2u32 *ino)
{
    int e;
    *ino = E2_ROOT;
    while (issep(*path))
        path++;
    while (*path)
        if ((e = step(im, &path, ino)) < 0)
            return e;
    return 0;
}

int img_parent(struct img *im, const char *path, e2u32 *dir, const char **name)
{
    int e;
    *dir = E2_ROOT;
    while (issep(*path))
        path++;
    for (;;) {
        const char *q = path;
        while (*q && !issep(*q))
            q++;
        if (!*q || !q[1]) {
            *name = path;
            return *path ? 0 : E2_ENAME;
        }
        if ((e = step(im, &path, dir)) < 0)
            return e;
    }
}

/* ================= copying ================= */

struct job {
    struct img *im;
    img_progress pr;
    void *ctx;
    char *buf;
    char tos[IMG_PATH + 260];
    int replace;
};

static int tell(struct job *j, const char *what, unsigned long done, unsigned long of)
{
    return !j->pr || j->pr(j->ctx, what, done, of) ? 0 : IMG_ESTOP;
}

static int put_file(struct job *j, struct tosent *t, e2u32 dir, const char *name)
{
    struct e2fs *fs = &j->im->fs;
    struct e2stat st;
    unsigned long pos = 0;
    long h, n;
    e2u32 ino;
    e2s32 r;
    int e, made = 0;

    if ((h = f_open(j->tos, 0)) < 0)
        return IMG_EOPEN;
    e = e2_create(fs, dir, name, 0644, &ino);
    if (e == E2_EEXIST) {
        if ((e = e2_lookup(fs, dir, name, &ino)) == 0 &&
            (e = e2_stat(fs, ino, &st)) == 0)
            e = (st.mode & E2_S_IFMT) == E2_S_IFREG ? e2_truncate(fs, ino, 0) : E2_EISDIR;
    }
    if (!e)
        made = 1;
    while (!e) {
        if ((e = tell(j, j->tos, pos, t->size)) != 0)
            break;
        if ((n = f_read(h, j->buf, CHUNK)) < 0) {
            e = IMG_EREAD;
            break;
        }
        if (n == 0)
            break;
        r = e2_write(fs, ino, (e2u32)pos, j->buf, (e2u32)n);
        if (r != (e2s32)n)
            e = r < 0 ? (int)r : E2_ENOSPC;
        pos += (unsigned long)n;
    }
    f_close(h);
    if (!e)
        return e2_setattr(fs, ino, 0644, 0, 0, (e2u32)t->time, (e2u32)t->time);
    if (made)
        e2_unlink(fs, dir, name);       /* no half files */
    return e;
}

static int put_any(struct job *j, struct tosent *t, e2u32 dir, const char *name)
{
    struct e2fs *fs = &j->im->fs;
    struct lister *l;
    struct e2stat st;
    e2u32 ino;
    size_t len = strlen(j->tos);
    unsigned long when = t->time;
    int e;

    if (!t->isdir)
        return put_file(j, t, dir, name);
    if ((e = tell(j, j->tos, 0, 0)) != 0)
        return e;
    e = e2_mkdir(fs, dir, name, 0755, &ino);
    if (e == E2_EEXIST) {
        if ((e = e2_lookup(fs, dir, name, &ino)) == 0 && (e = e2_stat(fs, ino, &st)) == 0 &&
            (st.mode & E2_S_IFMT) != E2_S_IFDIR)
            e = E2_ENOTDIR;
    }
    if (e < 0)
        return e;
    if (!(l = malloc(sizeof *l)))
        return E2_ENOMEM;
    if (list_open(l, j->tos) < 0) {
        free(l);
        return IMG_EOPEN;
    }
    while (!e && list_next(l, t)) {
        if (len + strlen(t->name) + 2 > IMG_PATH) {
            e = IMG_EDEEP;
            break;
        }
        j->tos[len] = SEP;
        strcpy(j->tos + len + 1, t->name);
        {
            char nm[256];
            strcpy(nm, t->name);        /* t is used again further down */
            e = put_any(j, t, ino, nm);
        }
        if (e == 0)
            j->tos[len] = 0;            /* else it says where it went wrong */
    }
    list_close(l);
    free(l);
    if (!e)
        e = e2_setattr(fs, ino, 0755, 0, 0, (e2u32)when, (e2u32)when);
    return e;
}

int img_put(struct img *im, const char *tos, e2u32 dir, const char *name,
            img_progress pr, void *ctx)
{
    struct job *j;
    struct tosent t;
    size_t n = strlen(tos);
    int e;

    if (n + 2 > IMG_PATH)
        return IMG_EDEEP;
    if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(CHUNK))) {
        free(j);
        return E2_ENOMEM;
    }
    j->im = im;
    j->pr = pr;
    j->ctx = ctx;
    strcpy(j->tos, tos);
    while (n > 1 && (j->tos[n - 1] == SEP || j->tos[n - 1] == '/'))
        j->tos[--n] = 0;
    im->fs.now = (e2u32)img_now();
    if (n == 2 && j->tos[1] == ':') {           /* a whole drive */
        strcpy(t.name, name);
        t.isdir = 1;
        t.time = im->fs.now;
        e = put_any(j, &t, dir, name);
    } else if (f_stat(j->tos, &t) < 0) {
        e = IMG_EOPEN;
    } else {
        e = put_any(j, &t, dir, name);
    }
    if (e)
        tell(j, j->tos, 0, 0);
    if (img_sync(im) < 0 && !e)
        e = E2_EIO;
    free(j->buf);
    free(j);
    return e;
}

static int get_any(struct job *j, e2u32 ino)
{
    struct e2fs *fs = &j->im->fs;
    struct e2stat st;
    struct tosent t;
    size_t len = strlen(j->tos);
    int e, there;

    if ((e = e2_stat(fs, ino, &st)) < 0)
        return e;
    there = f_stat(j->tos, &t) == 0;
    if ((st.mode & E2_S_IFMT) == E2_S_IFREG) {
        unsigned long pos = 0;
        long h;
        if (there && (t.isdir || !j->replace))
            return IMG_EEXIST;
        if ((h = f_make(j->tos)) < 0)
            return IMG_EOPEN;
        while (!e && pos < st.size) {
            e2s32 r;
            if ((e = tell(j, j->tos, pos, st.size)) != 0)
                break;
            r = e2_read(fs, ino, (e2u32)pos, j->buf, CHUNK);
            if (r <= 0)
                e = r < 0 ? (int)r : E2_EFORMAT;
            else if (f_write(h, j->buf, r) != r)
                e = IMG_EWRITE;
            pos += r > 0 ? (unsigned long)r : 0;
        }
        if (!e)
            f_settime(j->tos, h, st.mtime);
        f_close(h);
        if (e)
            f_delete(j->tos);           /* no half files */
        return e;
    }
    if ((st.mode & E2_S_IFMT) == E2_S_IFDIR) {
        struct e2dir d;
        char *name, s[13];
        e2u32 sub;
        int hid;
        if ((e = tell(j, j->tos, 0, 0)) != 0)
            return e;
        if (there && !t.isdir)
            return IMG_EEXIST;
        if (!there && f_mkdir(j->tos) < 0)
            return IMG_EOPEN;
        if (!(name = malloc(256)))
            return E2_ENOMEM;
        d.pos = 0;
        while ((e = e2_readdir(fs, ino, &d, name, &sub)) == 1) {
            if (!strcmp(name, ".") || !strcmp(name, ".."))
                continue;
            if ((hid = e2_hidden(fs, ino, name)) != 0) {
                e = hid < 0 ? hid : E2_ECLASH;
                break;
            }
            e2_short(name, (short)strlen(name), s);
            if (len + strlen(s) + 2 > IMG_PATH) {
                e = IMG_EDEEP;
                break;
            }
            j->tos[len] = SEP;
            strcpy(j->tos + len + 1, s);
            if ((e = get_any(j, sub)) < 0)
                break;
            j->tos[len] = 0;
        }
        free(name);
        return e < 0 ? e : 0;
    }
    return 0;           /* symbolic links and devices: TOS has none */
}

int img_get(struct img *im, e2u32 ino, const char *tos, int replace,
            img_progress pr, void *ctx)
{
    struct job *j;
    int e;

    if (strlen(tos) + 2 > IMG_PATH)
        return IMG_EDEEP;
    if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(CHUNK))) {
        free(j);
        return E2_ENOMEM;
    }
    j->im = im;
    j->pr = pr;
    j->ctx = ctx;
    j->replace = replace;
    strcpy(j->tos, tos);
    e = get_any(j, ino);
    if (e)
        tell(j, j->tos, 0, 0);
    free(j->buf);
    free(j);
    return e;
}

int img_delete(struct img *im, e2u32 dir, const char *name, img_progress pr, void *ctx)
{
    struct e2fs *fs = &im->fs;
    struct e2stat st;
    struct e2dir d;
    char *sub;
    e2u32 ino, x;
    int e;

    fs->now = (e2u32)img_now();
    if ((e = e2_lookup(fs, dir, name, &ino)) < 0 || (e = e2_stat(fs, ino, &st)) < 0)
        return e;
    if (pr && !pr(ctx, name, 0, 0))
        return IMG_ESTOP;
    if ((st.mode & E2_S_IFMT) != E2_S_IFDIR)
        return e2_unlink(fs, dir, name);
    if (!(sub = malloc(256)))
        return E2_ENOMEM;
    d.pos = 0;
    while ((e = e2_readdir(fs, ino, &d, sub, &x)) == 1) {
        if (!strcmp(sub, ".") || !strcmp(sub, ".."))
            continue;
        if ((e = img_delete(im, ino, sub, pr, ctx)) < 0)
            break;
    }
    free(sub);
    return e < 0 ? e : e2_rmdir(fs, dir, name);
}

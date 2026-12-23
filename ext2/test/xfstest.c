/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * xfstest.c - EXT2.XFS on the host, with a pretended kernel around it.
 *   xfstest IMAGE     (made by e2tool, 4 MB or more)
 */
#define E2_HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define memcpy drv_memcpy
#define memset drv_memset
#include "../ext2xfs.c"
#undef memcpy
#undef memset

long hostbits = 4;                          /* C: is there */
static FILE *im; static const char *imname; static char cnf[200]; static int cnfopen;
static long (*every)(void);
static long tick = 1700000000;
static int writes;
#define DIE(...) do { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); exit(1); } while (0)

static long k_tosio(short op, long h, long pos, long n, void *buf)
{
    switch (op) {
    case SPR_IO_OPEN:
        if (strstr(buf, "EXT2.CNF")) { cnfopen = 1; return 7; }
        if (strcmp(buf, "C:\\IMAGES\\TEST.E2F")) return -33;
        if (!(im = fopen(imname, pos == 2 ? "r+b" : "rb"))) return -33;
        return 9;
    case SPR_IO_CLOSE: if (h == 9) fclose(im); return 0;
    case SPR_IO_READ:
        if (h == 7) { strncpy(buf, cnf, n); return strlen(cnf); }
        fseek(im, pos, SEEK_SET); return fread(buf, 1, n, im);
    case SPR_IO_WRITE: writes++; fseek(im, pos, SEEK_SET); n = fwrite(buf, 1, n, im); fflush(im); return n;
    case SPR_IO_SIZE: fseek(im, 0, SEEK_END); return ftell(im);
    }
    return -32;
}
static long k_every(long (*fn)(void)) { every = fn; return 0; }
static void *k_malloc(long n) { return malloc(n); }
static void k_free(void *p) { free(p); }
static long k_unixtim(unsigned short t, unsigned short d) { struct tm m; memset(&m, 0, sizeof m); m.tm_year = (d >> 9) + 80; m.tm_mon = ((d >> 5) & 15) - 1; m.tm_mday = d & 31; m.tm_hour = t >> 11; m.tm_min = (t >> 5) & 63; m.tm_sec = (t & 31) * 2; return timegm(&m); }
static long k_dostim(long t) { time_t x = t; struct tm *m = gmtime(&x); return (long)((((m->tm_year - 80) << 9) | ((m->tm_mon + 1) << 5) | m->tm_mday) << 16 | (m->tm_hour << 11) | (m->tm_min << 5) | (m->tm_sec / 2)); }
static long d_time() { return k_dostim(tick) & 0xffff; }
static long d_date() { return (k_dostim(tick) >> 16) & 0xffff; }
static char said[2000];
static long d_conws(const char *s) { strcat(said, s); return 0; }
static Func tab[0x140];
static struct kerinfo ki; static struct sprint_ext ext;

static FILESYS *start(void)
{
    memset(vols, 0, sizeof vols); said[0] = 0; hostbits = 4;
    tab[0x2c] = (Func)d_time; tab[0x2a] = (Func)d_date; tab[9] = (Func)d_conws;
    ki.maj_version = 1; ki.min_version = 8; ki.dos_tab = tab; ki.kmalloc = k_malloc; ki.kfree = k_free; ki.umalloc = k_malloc; ki.ufree = k_free; ki.unixtim = k_unixtim; ki.dostim = k_dostim; ki.sprint = &ext;
    ext.magic = SPRINT_EXT_MAGIC; ext.version = 1; ext.confdir = "C:\\SPRINT\\"; ext.tosio = k_tosio; ext.every_second = k_every;
    return ext2_init(&ki);
}

static FILEPTR *op(FILESYS *fs, fcookie *fc, int mode)
{
    FILEPTR *f = calloc(1, sizeof *f); long sp; DEVDRV *d = fs->getdev(fc, &sp);
    if (!d) DIE("getdev %ld", sp);
    f->links = 1; f->flags = mode; f->fc = *fc; f->dev = d;
    if ((sp = d->open(f)) != 0) { free(f); return NULL; }
    return f;
}
static void cl(FILEPTR *f) { long r; f->links = 0; if ((r = f->dev->close(f, 1))) DIE("close %ld", r); free(f); }
static int listing(FILESYS *fs, fcookie *dir, int tos, const char *want)
{
    DIR d; char nm[300]; fcookie fc; long r; int n = 0, got = 0; memset(&d, 0, sizeof d); d.fc = *dir; d.flags = tos;
    if (fs->opendir(&d, tos)) DIE("opendir");
    while ((r = fs->readdir(&d, nm, tos ? 13 : 260, &fc)) == 0) { n++; if (!strcmp(tos ? nm : nm + 4, want)) got++; if (strlen(nm + (tos ? 0 : 4)) > 12 && tos) DIE("long name in TOS mode"); }
    if (r != ENMFIL) DIE("readdir ends with %ld", r);
    if (got != 1) DIE("%s: %d times in %d names", want, got, n);
    return n;
}
static int state(void) { unsigned char b[2]; fseek(im, 1024 + 58, SEEK_SET); if (fread(b, 1, 2, im) != 2) DIE("state"); return b[0] & 1; }

int main(int c, char **v)
{
    FILESYS *fs; fcookie root, d, f, g; FILEPTR *p, *q; XATTR x; long r, i, n; char buf[70000], b2[70000]; short td[2]; long df[4];
    imname = v[1]; strcpy(cnf, "# images\r\nE: c:\\images\\test.e2f\r\n\r\nC: C:\\X.E2F\r\nnonsense\r\nF: C:\\IMAGES\\NONE.E2F RO\r\n");
    if (!(fs = start())) DIE("did not start: %s", said);
    printf("%s", said);
    if (fs->root(5, &root) == 0) DIE("F: is there");
    if (fs->root(4, &root)) DIE("no E:");
    if (!state()) DIE("not clean after mounting");
    if (fs->lookup(&root, "nothing", &f) != EFILNF) DIE("found nothing");
    if ((r = fs->mkdir(&root, "A new folder", 0777))) DIE("mkdir %ld", r);
    if (state()) DIE("still clean after a change");
    if ((r = fs->lookup(&root, "a NEW folder", &d))) DIE("lookup %ld", r);
    if ((r = fs->creat(&d, "Letter to somebody.text", 0100666, 0, &f))) DIE("creat %ld", r);
    if (fs->creat(&d, "letter to SOMEBODY.text", 0666, 0, &g) != EACCDN) DIE("made it twice");
    for (i = 0; i < (long)sizeof buf; i++) buf[i] = (char)(i * 31 + i / 700);
    if (!(p = op(fs, &f, 2))) DIE("open");
    for (n = 0; n < (long)sizeof buf; n += r) if ((r = p->dev->write(p, buf + n, sizeof buf - n > 9999 ? 9999 : (long)sizeof buf - n)) <= 0) DIE("write %ld", r);
    if (p->dev->lseek(p, 0, 2) != (long)sizeof buf || p->dev->lseek(p, -100, 1) != (long)sizeof buf - 100 || p->dev->lseek(p, -1, 0) != ERANGE) DIE("seek");
    p->dev->lseek(p, 5, 0); if (p->dev->read(p, b2, sizeof b2) != (long)sizeof buf - 5 || memcmp(b2, buf + 5, sizeof buf - 5)) DIE("read back");
    n = 0; if (p->dev->ioctl(p, MFS_FIONREAD, &n) || n) DIE("FIONREAD %ld", n);
    td[0] = (short)(12 << 11 | 30 << 5); td[1] = (short)(10 << 9 | 5 << 5 | 17); if (p->dev->datime(p, td, 1)) DIE("datime"); td[0] = td[1] = 0; p->dev->datime(p, td, 0); if (td[0] != (short)(12 << 11 | 30 << 5) || td[1] != (10 << 9 | 5 << 5 | 17)) DIE("datime back");
    if (fs->getxattr(&f, &x) || x.size != (long)sizeof buf || (x.mode & MFS_S_IFMT) != MFS_S_IFREG || x.attr) DIE("xattr");
    /* delete it while it is open, and go on */
    if ((r = fs->remove(&d, "LETTER TO SOMEBODY.TEXT"))) DIE("remove %ld", r);
    every(); every(); every(); if (state()) DIE("clean although a deleted file is open");
    p->dev->lseek(p, 0, 0); if (p->dev->read(p, b2, sizeof b2) != (long)sizeof buf || memcmp(b2, buf, sizeof buf)) DIE("read deleted file");
    if (p->dev->write(p, "more", 4) != 4) DIE("write to deleted file");
    fs->dfree(&root, df); n = df[0]; cl(p); every(); every(); every(); fs->dfree(&root, df); if (df[0] <= n) DIE("space not given back"); if (!state()) DIE("not clean when idle");
    i = writes; every(); every(); if (writes != i) DIE("writes without changes");
    /* names */
    fs->creat(&d, "readme", 0666, 1, &f); if (fs->getxattr(&f, &x) || x.attr != 1) DIE("read only attribute"); if (op(fs, &f, 1)) DIE("wrote to a read only file"); if (!(q = op(fs, &f, 0))) DIE("read a read only file"); cl(q);
    if (fs->chattr(&f, 0) || fs->getxattr(&f, &x) || x.attr) DIE("chattr");
    if ((r = fs->rename(&d, "README", &root, "A longer name for it.txt"))) DIE("rename %ld", r);
    if (fs->mkdir(&root, "other", 0777)) DIE("mkdir 2"); if (fs->rename(&root, "a longer name for it.txt", &root, "OTHER") != EACCDN) DIE("rename onto something");
    { char s[13]; e2_short("A longer name for it.txt", 24, s); if (fs->lookup(&root, s, &g)) DIE("short name %s", s); listing(fs, &root, 1, s); printf("short form %s\n", s); }
    n = listing(fs, &root, 0, "A longer name for it.txt"); if (listing(fs, &root, 1, "OTHER") != n) DIE("counts differ");
    if (fs->symlink(&root, "link", "A longer name for it.txt") || fs->lookup(&root, "link", &g) || fs->readlink(&g, b2, 100) || strcmp(b2, "A longer name for it.txt")) DIE("symlink");
    if (fs->hardlink(&root, "a longer name for it.txt", &d, "second name") || fs->getxattr(&f, &x) || x.nlink != 2) DIE("hardlink");
    if (fs->rmdir(&root, "A new folder") != EACCDN || fs->rmdir(&root, "gone") != EPTHNF || fs->rmdir(&root, "Other")) DIE("rmdir");
    if (fs->writelabel(&root, "MY LABEL") || fs->readlabel(&root, b2, 13) || strcmp(b2, "MY LABEL")) DIE("label");
    /* fill it up */
    if (fs->creat(&d, "big", 0666, 0, &f) || !(p = op(fs, &f, 1))) DIE("big"); while ((r = p->dev->write(p, buf, sizeof buf)) == (long)sizeof buf) ; r = p->dev->write(p, buf, sizeof buf); if (r != ENOSPC) DIE("full gives %ld", r); cl(p); if (fs->remove(&d, "big")) DIE("remove big");
    /* the power goes: no idle, then mount again */
    every(); fs->creat(&d, "just before the crash", 0666, 0, &f); p = op(fs, &f, 1); p->dev->write(p, buf, 5000); vols[0].busyfor = 9; every(); fs->creat(&d, "unwritten", 0666, 0, &f); fclose(im);
    if (!(fs = start())) DIE("no start after the crash: %s", said); printf("%s", said); if (!strstr(said, "checking")) DIE("did not notice the crash");
    fs->root(4, &root); if (fs->lookup(&root, "a new folder", &d) || fs->lookup(&d, "just before the crash", &f) || fs->getxattr(&f, &x) || x.size != 5000) DIE("lost a file that was written");
    fs->remove(&d, "just before the crash"); every(); every(); every(); if (!state()) DIE("not clean"); fclose(im);
    strcpy(cnf, "E: C:\\IMAGES\\TEST.E2F RO"); if (!(fs = start())) DIE("read only: %s", said); printf("%s", said); fs->root(4, &root); if (fs->mkdir(&root, "x", 0777) != EWRPRO) DIE("wrote to a read only image"); fclose(im);
    printf("ok\n"); return 0;
}

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * e2test.c - tests of e2core on the host (Linux; needs e2fsprogs).
 *
 *   e2test random SEED OPS BS SIZE_K   random operations against a model,
 *                                      then e2fsck must find nothing
 *   e2test crash SEED OPS BS EVERY     the same, stopped after every
 *                                      EVERYth block written: e2fsck must be
 *                                      able to repair it, and nothing that
 *                                      was synced and left alone may change
 *   e2test selfcheck SEED OPS BS EVERY  like crash, but e2_check() repairs it
 *                                      and e2fsck must then find nothing
 *   e2test names                       short names
 *   e2test foreign IMAGE               work on an image mke2fs made
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "../e2check.h"

static unsigned char *disk;
static unsigned long dsize;
struct w { unsigned long off, n; unsigned char *d; };
static struct w *wl; static long nw, capw; static int logging;
static long nreads, nwrites, failafter = -1;

static e2s32 rd(void *c, e2u32 b, e2u32 n, e2u32 bs, void *p)
{
    unsigned long o = (unsigned long)b * bs, l = (unsigned long)n * bs;
    if (o + l > dsize) { printf("read past end\n"); abort(); }
    memcpy(p, disk + o, l); nreads++; return 0;
}
static e2s32 wr(void *c, e2u32 b, e2u32 n, e2u32 bs, const void *p)
{
    unsigned long o = (unsigned long)b * bs, l = (unsigned long)n * bs, i;
    if (o + l > dsize) { printf("write past end\n"); abort(); }
    nwrites++;
    if (failafter >= 0 && nwrites > failafter) return -1;
    memcpy(disk + o, p, l);
    if (logging) for (i = 0; i < l; i += 512 * 2) {
        if (nw == capw) wl = realloc(wl, (capw = capw * 2 + 1000) * sizeof *wl);
        wl[nw].off = o + i; wl[nw].n = 1024; wl[nw].d = malloc(1024);
        memcpy(wl[nw++].d, (const char *)p + i, 1024);
    }
    return 0;
}
static struct e2dev dev = { 0, rd, wr, 0 };
static struct e2fs fs;
static void *mem;
#define DIE(...) do { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); exit(1); } while (0)

/* ---- the model ---- */
struct data { unsigned char *d; unsigned long n; int links, isdir, islnk; };
struct node { char name[256]; struct data *v; struct node *child, *next, *up; e2u32 ino; long touched; };
static struct node *root;
static struct node *all[20000]; static int nall;
static long opno, synced;

static unsigned long long rs;
static unsigned rnd(unsigned n) { rs = rs * 6364136223846793005ULL + 1442695040888963407ULL; return (unsigned)(rs >> 33) % n; }

static void collect(struct node *n) { struct node *c; all[nall++] = n; for (c = n->child; c; c = c->next) collect(c); }
static struct node *pick(int dir) { int i, t; nall = 0; collect(root); for (t = 0; t < 60; t++) { i = rnd(nall); if (dir < 0 || all[i]->v->isdir == dir) return all[i]; } return root; }
static struct node *find(struct node *d, const char *nm) { char a[13], b[13]; struct node *c; e2_short(nm, strlen(nm), a); for (c = d->child; c; c = c->next) { e2_short(c->name, strlen(c->name), b); if (!strcmp(a, b)) return c; } return 0; }
static void detach(struct node *n) { struct node **p = &n->up->child; while (*p != n) p = &(*p)->next; *p = n->next; }
static void attach(struct node *d, struct node *n) { n->up = d; n->next = d->child; d->child = n; }
static int inside(struct node *n, struct node *d) { for (; d; d = d->up) if (d == n) return 1; return 0; }
static void mkname(char *s)
{
    static const char *w[] = { "readme", "README", "Long file name", "Another rather long name.text", "x", "a.b.c", ".profile", "PROG.PRG", "data", "Notes from Tuesday.txt" };
    int k = rnd(20);
    if (k < 10) strcpy(s, w[k]); else if (k < 18) sprintf(s, "%s %u.txt", w[rnd(10)], rnd(400)); else { int i, l = 1 + rnd(255); for (i = 0; i < l; i++) s[i] = "abcXYZ019_ "[rnd(11)]; s[l] = 0; if (s[0] == ' ') s[0] = 'q'; }
}
static e2u32 use_ino; static short used(void *c, e2u32 i) { return i == use_ino; }

static void touch(struct node *n) { n->touched = opno; }
static void check_file(struct node *n)
{
    struct e2stat st; unsigned char *b; e2s32 r; e2u32 ino; short e;
    e = e2_lookup(&fs, n->up->ino, n->name, &ino);
    if (e || ino != n->ino) DIE("lookup %s: %d ino %u want %u", n->name, e, ino, n->ino);
    if ((e = e2_stat(&fs, ino, &st))) DIE("stat %s %d", n->name, e);
    if (n->v->isdir) { struct node *c; int l = 2; for (c = n->child; c; c = c->next) l += c->v->isdir; if (st.nlink != l) DIE("dir %s nlink %d want %d", n->name, st.nlink, l); return; }
    if (st.nlink != n->v->links) DIE("%s nlink %d want %d", n->name, st.nlink, n->v->links);
    if (st.size != n->v->n) DIE("%s size %u want %lu", n->name, st.size, n->v->n);
    b = malloc(n->v->n + 1);
    if (n->v->islnk) { r = e2_readlink(&fs, ino, (char *)b, n->v->n + 1); }
    else r = e2_read(&fs, ino, 0, b, n->v->n);
    if (r != (e2s32)n->v->n || (n->v->n && memcmp(b, n->v->d, n->v->n))) DIE("%s content (%d)", n->name, r);
    free(b);
}
static void check_all(struct node *d)
{
    struct e2dir p = { 0 }; char nm[256]; e2u32 ino; int k = 0, m = 0; short e; struct node *c;
    while ((e = e2_readdir(&fs, d->ino, &p, nm, &ino)) == 1) { if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue; c = find(d, nm); if (!c || strcmp(c->name, nm) || c->ino != ino) DIE("listing: %s", nm); k++; }
    if (e) DIE("readdir %d", e);
    for (c = d->child; c; c = c->next) { m++; check_file(c); if (c->v->isdir) check_all(c); }
    if (k != m) DIE("%d entries, want %d", k, m);
}

static void setsize(struct data *v, unsigned long n) { if (!n && !v->d) v->d = malloc(1); v->d = realloc(v->d, n + 1); if (n > v->n) memset(v->d + v->n, 0, n - v->n); v->n = n; }
static long nospc, clash;
static void op(void)
{
    char nm[256]; struct node *d, *n, *t; short e; e2u32 ino; int k = rnd(100); opno++;
    fs.now = 1700000000 + opno;
    if (k < 18) {
        int sym = rnd(12) == 0; d = pick(1); mkname(nm); t = find(d, nm);
        if (sym) { char to[700]; int i, l = 1 + rnd(rnd(2) ? 50 : 650); for (i = 0; i < l; i++) to[i] = 'a' + rnd(26); to[l] = 0; e = e2_symlink(&fs, d->ino, nm, to); if (!e && e2_lookup(&fs, d->ino, nm, &ino)) DIE("sym lookup");
            if (!e && !t) { n = calloc(1, sizeof *n); n->v = calloc(1, sizeof *n->v); setsize(n->v, l); memcpy(n->v->d, to, l); n->v->islnk = 1; goto made; } }
        else { e = e2_create(&fs, d->ino, nm, 0644, &ino);
            if (!e && !t) { n = calloc(1, sizeof *n); n->v = calloc(1, sizeof *n->v); made: n->v->links = 1; n->ino = ino; strcpy(n->name, nm); attach(d, n); touch(n); return; } }
        if (e == E2_ENOSPC) { nospc++; return; }
        if (t && e == E2_ECLASH) { clash++; return; }
        if (t && e == E2_EEXIST) return;
        DIE("create %s: %d", nm, e);
    } else if (k < 24) {
        d = pick(1); mkname(nm); t = find(d, nm); e = e2_mkdir(&fs, d->ino, nm, 0755, &ino);
        if (e == E2_ENOSPC) { nospc++; return; }
        if (t) { if (e != E2_EEXIST && e != E2_ECLASH) DIE("mkdir dup %d", e); return; }
        if (e) DIE("mkdir %d", e);
        n = calloc(1, sizeof *n); n->v = calloc(1, sizeof *n->v); n->v->isdir = 1; n->ino = ino; strcpy(n->name, nm); attach(d, n); touch(n);
    } else if (k < 55) {
        unsigned long pos, len, i; unsigned char *b; e2s32 r; n = pick(0); if (n->v->isdir || n->v->islnk) return;
        pos = rnd(4) ? n->v->n : rnd(n->v->n + 5000); len = 1 + rnd(rnd(3) ? 3000 : 90000); if (rnd(40) == 0) pos += rnd(3000000);
        b = malloc(len); for (i = 0; i < len; i++) b[i] = rnd(256);
        { struct node *q; nall = 0; collect(root); for (i = 0; i < (unsigned)nall; i++) { q = all[i]; if (q->v == n->v) touch(q); } }
        r = e2_write(&fs, n->ino, pos, b, len);
        if (r == E2_ENOSPC) { nospc++; free(b); return; }
        if (r < 0) DIE("write %d", r);
        if ((unsigned long)r < len) nospc++;
        if (r) { if (pos + r > n->v->n) setsize(n->v, pos + r); memcpy(n->v->d + pos, b, r); } free(b);
    } else if (k < 62) {
        unsigned long s; int i; n = pick(0); if (n->v->isdir || n->v->islnk) return; s = rnd(3) ? rnd(n->v->n + 1) : rnd(n->v->n + 40000);
        nall = 0; collect(root); for (i = 0; i < nall; i++) if (all[i]->v == n->v) touch(all[i]);
        e = e2_truncate(&fs, n->ino, s); if (e) DIE("truncate %d", e); setsize(n->v, s);
    } else if (k < 76) {
        n = pick(0); if (n->v->isdir) return; e = e2_unlink(&fs, n->up->ino, n->name); if (e) DIE("unlink %s %d", n->name, e);
        { int i; nall = 0; collect(root); for (i = 0; i < nall; i++) if (all[i]->v == n->v) touch(all[i]); }
        detach(n); if (--n->v->links == 0) free(n->v->d); free(n);
    } else if (k < 80) {
        n = pick(1); if (n == root) return; e = e2_rmdir(&fs, n->up->ino, n->name); if (n->child) { if (e != E2_ENOTEMPTY) DIE("rmdir full %d", e); return; } if (e) DIE("rmdir %d", e); detach(n); free(n);
    } else if (k < 92) {
        n = pick(rnd(3) == 0); if (n == root) return; d = rnd(2) ? n->up : pick(1); if (rnd(6)) mkname(nm); else { strcpy(nm, n->name); nm[0] ^= (nm[0] >= 'a' && nm[0] <= 'z') || (nm[0] >= 'A' && nm[0] <= 'Z') ? 32 : 0; }
        t = find(d, nm); e = e2_rename(&fs, n->up->ino, n->name, d->ino, nm);
        if (e == E2_ENOSPC) { nospc++; return; }
        if (n->v->isdir && d != n->up && inside(n, d)) { if (e != E2_EINVAL) DIE("rename into itself %d", e); return; }
        if (t && t != n) {
            if (strcasecmp(t->name, nm)) { if (e != E2_ECLASH) DIE("rename clash %d", e); return; }
            if (t->v == n->v) { if (e) DIE("rename same %d", e); return; }
            if (t->v->isdir != n->v->isdir) { if (e != E2_EISDIR && e != E2_ENOTDIR) DIE("rename kind %d", e); return; }
            if (t->child) { if (e != E2_ENOTEMPTY) DIE("rename on full %d", e); return; }
            if (e) DIE("rename over %d", e);
            { int i; nall = 0; collect(root); for (i = 0; i < nall; i++) if (all[i]->v == t->v) touch(all[i]); }
            detach(t); if (--t->v->links == 0) free(t->v->d);
        } else if (e) DIE("rename %s -> %s: %d", n->name, nm, e);
        detach(n); strcpy(n->name, nm); attach(d, n); touch(n);
    } else if (k < 96) {
        n = pick(0); if (n->v->isdir) return; d = pick(1); mkname(nm); t = find(d, nm); e = e2_link(&fs, n->ino, d->ino, nm);
        if (e == E2_ENOSPC) { nospc++; return; } if (t) { if (e != E2_EEXIST && e != E2_ECLASH) DIE("link dup %d", e); return; } if (e) DIE("link %d", e);
        t = calloc(1, sizeof *t); t->v = n->v; t->v->links++; t->ino = n->ino; strcpy(t->name, nm); attach(d, t); { int i; nall = 0; collect(root); for (i = 0; i < nall; i++) if (all[i]->v == t->v) touch(all[i]); }
    } else if (k < 97) {        /* delete a file that is open, go on using it */
        struct e2stat st; char b[5000]; n = pick(0); if (n->v->isdir || n->v->islnk || n->v->links != 1) return;
        use_ino = n->ino; if ((e = e2_unlink(&fs, n->up->ino, n->name))) DIE("unlink open %d", e);
        if (rnd(2) && (e = e2_sync(&fs))) DIE("sync %d", e);
        memset(b, 7, sizeof b); { e2s32 r = e2_write(&fs, use_ino, n->v->n, b, sizeof b); if (r < 0 && r != E2_ENOSPC) DIE("write to deleted %d", r); }
        if (e2_stat(&fs, use_ino, &st) || st.nlink) DIE("deleted stat"); ino = use_ino; use_ino = 0;
        if ((e = e2_release(&fs, ino))) DIE("release %d", e); detach(n); free(n->v->d); free(n);
    } else { if ((e = e2_sync(&fs))) DIE("sync %d", e); synced = opno; }
}

static int fsck(const char *f, const char *opt, char *out, size_t max)
{
    char cmd[300]; FILE *p; size_t n; int st;
    sprintf(cmd, "e2fsck %s %s 2>&1", opt, f); p = popen(cmd, "r"); n = fread(out, 1, max - 1, p); out[n] = 0; st = pclose(p); return WEXITSTATUS(st);
}
static void save(const char *f, const unsigned char *d) { FILE *o = fopen(f, "wb"); if (fwrite(d, 1, dsize, o) != dsize) DIE("save"); fclose(o); }
static void start(int bs, unsigned long k, short nbuf)
{
    e2u8 uuid[16]; char work[8192]; short e; int i; e2u32 ml;
    dsize = k * 1024; disk = malloc(dsize); memset(disk, 0xa5, dsize); dev.size_k = k;
    for (i = 0; i < 16; i++) uuid[i] = rnd(256);
    if ((e = e2_mkfs(&dev, bs, 0, "TEST", uuid, 1700000000, work))) DIE("mkfs %d", e);
    ml = e2_memsize(k, bs, nbuf); mem = malloc(ml);
    if ((e = e2_mount(&fs, &dev, 0, mem, ml, 1700000000))) DIE("mount %d", e);
    fs.in_use = used; root = calloc(1, sizeof *root); root->v = calloc(1, sizeof *root->v); root->v->isdir = 1; root->ino = 2;
}
static int own; static void said(void *c, short k, e2u32 a, e2u32 b) { char *o = c; sprintf(o + strlen(o), "[%d %u %u]", k, a, b); }
static int check(short fix, char *o, struct e2ckres *res) { e2u32 ml = e2_memsize(dev.size_k, 1024, 24) + e2_checkmem(dev.size_k, 1024, dev.size_k / 4 + 4000); void *m = malloc(ml); short e; *o = 0; e = e2_check(&dev, fix, m, ml, 1700009999, said, o, res); free(m); return e; }
static int isbad(const char *o)  /* what must never be needed after a crash */
{
    return strstr(o, "multiply-claimed") || strstr(o, "deleted/unused") || strstr(o, "illegal block") || strstr(o, "corrupt") || strstr(o, "invalid inode") || strstr(o, "salvage");
}

int main(int c, char **v)
{
    static char o[200000]; char f[60]; short e; long i, ops;
    sprintf(f, "/tmp/e2t.%d.img", getpid());
    if (c > 1 && !strcmp(v[1], "names")) {
        static const char *t[] = { "README.TXT", "readme.txt", "Long File Name.text", "long file name.TEXT", ".profile", "a.b.c", "x", "archive.tar.gz", "UNTITLED~1.TXT", "\344\366\374 only.doc", "No extension here", "trailing.", "FOO_1-2.C" };
        for (i = 0; i < (long)(sizeof t / sizeof *t); i++) { char s[13]; short r = e2_short(t[i], strlen(t[i]), s); unsigned k; printf("%-22s %-13s %s\n", t[i], s, r ? "shortened" : ""); if (strlen(s) > 12) DIE("long"); if (r) for (k = 0; s[k]; k++) if (!((s[k] >= 'A' && s[k] <= 'Z') || (s[k] >= '0' && s[k] <= '9') || s[k] == '.')) DIE("char"); }
        return 0;
    }
    if (c == 6 && !strcmp(v[1], "random")) {
        rs = atol(v[2]) * 7919 + 1; ops = atol(v[3]); start(atoi(v[4]), atol(v[5]), 8 + rnd(40));
        for (i = 0; i < ops; i++) { op(); if (i % 500 == 499) check_all(root); }
        check_all(root); if ((e = e2_unmount(&fs))) DIE("unmount %d", e);
        save(f, disk); i = fsck(f, "-fn", o, sizeof o); if (i) { printf("%s", o); DIE("e2fsck -fn says %ld (%s)", i, f); }
        { struct e2ckres res; if ((e = check(0, o, &res)) || res.problems) DIE("own check: %d %s", e, o); }
        if ((e = e2_mount(&fs, &dev, E2_RDONLY, mem, e2_memsize(dev.size_k, fs.bs, 8), 0))) DIE("remount %d", e);
        check_all(root); nall = 0; collect(root);
        printf("ok random seed %s bs %s %s KB: %ld ops, %d files left, %ld disk full, %ld clashes, %ld reads %ld writes\n", v[2], v[4], v[5], ops, nall, nospc, clash, nreads, nwrites); unlink(f); return 0;
    }
    if (c == 6 && (!strcmp(v[1], "crash") || (own = !strcmp(v[1], "selfcheck")))) {
        unsigned char *img, *work; long cut, every = atol(v[5]), done = 0, fixed = 0, kept = 0; struct snap { struct node *n; struct data v; } *sn; int ns = 0; struct data *vs;
        rs = atol(v[2]) * 104729 + 3; ops = atol(v[3]); start(atoi(v[4]), 9000, 10 + rnd(20));
        for (i = 0; i < 1500; i++) op();
        if ((e = e2_sync(&fs))) DIE("sync"); check_all(root); img = malloc(dsize); memcpy(img, disk, dsize);
        /* what is there now, by path */
        { static char pth[20000][1]; (void)pth; }
        nall = 0; collect(root); sn = calloc(nall, sizeof *sn); vs = 0; (void)vs;
        { char (*paths)[4096] = calloc(nall, 4096); int j; struct node *q; long base = opno; int np = nall; struct node **nd = malloc(np * sizeof *nd); unsigned char **cd = calloc(np, sizeof *cd); unsigned long *cn = calloc(np, sizeof *cn);
          for (j = 0; j < np; j++) { char t[4096] = ""; nd[j] = all[j]; for (q = all[j]; q->up; q = q->up) { char u[4096]; if (strlen(t) + 300 > 4000) break; sprintf(u, "/%s%s", q->name, t); strcpy(t, u); } strcpy(paths[j], t); if (!all[j]->v->isdir) { cn[j] = all[j]->v->n; cd[j] = malloc(cn[j] + 1); if (cn[j]) memcpy(cd[j], all[j]->v->d, cn[j]); } }
          logging = 1; for (i = 0; i < ops; i++) op(); if ((e = e2_sync(&fs))) DIE("sync"); logging = 0;
          /* left alone: still in the tree under the same path, and never touched.  Freed nodes are
           * not looked at: compare by walking the tree now. */
          { char *alone = calloc(np, 1); int a; nall = 0; collect(root);
            for (a = 0; a < nall; a++) { char t[4096] = ""; int ok = 1; for (q = all[a]; q->up; q = q->up) { char u[4096]; if (q->touched > base) ok = 0; if (strlen(t) + 300 > 4000) { ok = 0; break; } sprintf(u, "/%s%s", q->name, t); strcpy(t, u); } if (!ok || all[a]->v->isdir) continue; for (j = 0; j < np; j++) if (!strcmp(paths[j], t)) { alone[j] = 1; ns++; } }
            work = malloc(dsize); memcpy(work, img, dsize);
            for (cut = 0; cut <= nw; cut++) {
              struct e2fs s2; unsigned char *keep = disk; int r;
              if (cut) memcpy(work + wl[cut - 1].off, wl[cut - 1].d, 1024);
              if (cut % every) continue;
              done++;
              if (own) { static char o2[200000]; struct e2ckres res; long was; disk = malloc(dsize); memcpy(disk, work, dsize); e = check(0, o, &res); was = res.problems; if (e || res.serious) DIE("cut %ld: look %d %s", cut, e, o); if (memcmp(disk, work, dsize)) DIE("cut %ld: looking changed it", cut);
                if ((e = check(1, o, &res)) || res.serious) DIE("cut %ld: repair %d %s", cut, e, o); if (was == 0 && cut && cut < nw) DIE("cut %ld: saw nothing", cut); save(f, disk); if (fsck(f, "-fn", o2, sizeof o2)) { printf("%s\nours: %s\n", o2, o); DIE("cut %ld: e2fsck still unhappy (%s)", cut, f); }
                if ((e = check(0, o, &res)) || res.problems) DIE("cut %ld: second look %d %s", cut, e, o); free(disk); disk = keep; r = 1; o[0] = 0; }
              else { save(f, work); r = fsck(f, "-fy", o, sizeof o); }
              if (r > 1) { printf("%s", o); DIE("cut %ld of %ld: e2fsck %d (%s)", cut, nw, r, f); }
              if (isbad(o)) { printf("%s", o); DIE("cut %ld of %ld: bad damage", cut, nw); }
              fixed += r == 1;
              { FILE *in = fopen(f, "rb"); disk = malloc(dsize); if (fread(disk, 1, dsize, in) != dsize) DIE("read"); fclose(in); }
              { e2u32 ml = e2_memsize(dev.size_k, fs.bs, 16); void *m2 = malloc(ml); if ((e = e2_mount(&s2, &dev, E2_RDONLY, m2, ml, 0))) DIE("mount after %d", e);
                for (j = 0; j < np; j++) if (alone[j]) { char t[4096], *p, *z; e2u32 ino = 2; struct e2stat st; unsigned char *b; e2s32 got; strcpy(t, paths[j]); for (p = t + 1; p; p = z) { z = strchr(p, '/'); if (z) *z++ = 0; if ((e = e2_lookup(&s2, ino, p, &ino))) DIE("cut %ld: lost %s (%d)", cut, paths[j], e); } if (e2_stat(&s2, ino, &st) || st.size != cn[j]) DIE("cut %ld: size of %s", cut, paths[j]); b = malloc(cn[j] + 1); got = (st.mode & 0xf000) == E2_S_IFLNK ? e2_readlink(&s2, ino, (char *)b, cn[j] + 1) : e2_read(&s2, ino, 0, b, cn[j]); if (got != (e2s32)cn[j] || memcmp(b, cd[j], cn[j])) DIE("cut %ld: content of %s", cut, paths[j]); free(b); kept++; }
                free(m2); }
              free(disk); disk = keep;
            } } }
        printf("ok crash seed %s bs %s: %ld block writes, stopped at %ld points, %ld needed repair, %d files left alone checked each time (%ld checks)\n", v[2], v[4], nw, done, fixed, ns, kept); unlink(f); return 0;
    }
    if (c == 5 && !strcmp(v[1], "fuzz")) {      /* fuzz SEED ROUNDS BS */
        long n = atol(v[3]), r, clean = 0, ser = 0, fixed = 0; unsigned char *good; static char o2[200000]; rs = atol(v[2]) * 31337 + 5; start(atoi(v[4]), 3000, 24); for (i = 0; i < 400; i++) op(); if (e2_unmount(&fs)) DIE("unmount"); good = malloc(dsize); memcpy(good, disk, dsize);
        for (r = 0; r < n; r++) { struct e2ckres res; int k = 1 + rnd(4); memcpy(disk, good, dsize); while (k--) { unsigned long at; int w = rnd(4); at = w == 0 ? rnd(dsize) : w == 1 ? 1024 + rnd(200) : w == 2 ? rnd(40) * fs.bs + rnd(fs.bs) : rnd(120) * fs.bs + rnd(fs.bs); disk[at] = rnd(2) ? rnd(256) : disk[at] ^ (1 << rnd(8)); }
            e = check(1, o, &res); if (e) { ser++; continue; } if (res.serious) { ser++; continue; } fixed += res.problems != 0;
            if ((e = check(0, o, &res)) || res.problems) DIE("round %ld: second look %d %s", r, e, o);
            save(f, disk); if (fsck(f, "-fn", o2, sizeof o2)) { clean++; if (strstr(o2, "multiply") || strstr(o2, "Block bitmap differences") || strstr(o2, "ref count") || strstr(o2, "Unattached")) { printf("%s", o2); DIE("round %ld: missed (%s)", r, f); } } }
        printf("ok fuzz seed %s bs %s: %ld rounds, %ld refused, %ld repaired, %ld with small things only e2fsck minds\n", v[2], v[4], n, ser, fixed, clean); unlink(f); return 0;
    }
    if (c == 3 && !strcmp(v[1], "foreign")) {
        FILE *in = fopen(v[2], "rb"); e2u32 ml, ino; struct e2dir p = { 0 }; char nm[256]; int k = 0; fseek(in, 0, SEEK_END); dsize = ftell(in); rewind(in); disk = malloc(dsize); if (fread(disk, 1, dsize, in) != dsize) DIE("read"); fclose(in);
        dev.size_k = dsize / 1024; ml = e2_memsize(dev.size_k, 1024, 32) + 200000; mem = malloc(ml); if ((e = e2_mount(&fs, &dev, 0, mem, ml, 1700000000))) DIE("mount %d", e); fs.in_use = used;
        while ((e = e2_readdir(&fs, 2, &p, nm, &ino)) == 1) k++;
        if (e) DIE("readdir %d", e);
        rs = 99; root = calloc(1, sizeof *root); root->v = calloc(1, sizeof *root->v); root->v->isdir = 1; { struct node *d = calloc(1, sizeof *d); d->v = root->v; if ((e = e2_mkdir(&fs, 2, "made by e2core", 0755, &d->ino))) DIE("mkdir %d", e); root->ino = d->ino; }
        /* names among the many of the big folder */
        if ((e = e2_lookup(&fs, 2, "many", &ino)) == 0) { for (i = 0; i < 300; i++) { e2u32 x; sprintf(nm, "new entry number %ld", i); if ((e = e2_create(&fs, ino, nm, 0644, &x)) && e != E2_ECLASH) DIE("create %d", e); sprintf(nm, "file with a long name %ld", i * 2); if ((e = e2_unlink(&fs, ino, nm))) DIE("unlink %s %d", nm, e); } }
        for (i = 0; i < 2000; i++) op(); check_all(root); if ((e = e2_unmount(&fs))) DIE("unmount");
        save(f, disk); i = fsck(f, "-fn", o, sizeof o); if (i) { printf("%s", o); DIE("e2fsck %ld", i); } { struct e2ckres res; if ((e = check(0, o, &res)) || res.problems) DIE("own check: %d %s", e, o); } printf("ok foreign %s: %d entries in the root\n", v[2], k); unlink(f); return 0;
    }
    return 2;
}

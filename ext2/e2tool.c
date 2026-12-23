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
 * e2tool.c - E2TOOL.TTP: ext2 images from the command line, on plain TOS.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e2img.h"

#if defined(__MINT__) || defined(__atarist__)
long _stksize = 48L * 1024;         /* folders in folders */
#endif

static struct img im;

static int fail(const char *what, int e)
{
    fprintf(stderr, "e2tool: %s: %s\n", what, img_error(e));
    return 1;
}

static int show(void *ctx, const char *what, unsigned long done, unsigned long of)
{
    static char last[IMG_PATH + 260];
    (void)ctx; (void)done; (void)of;
    if (strcmp(last, what)) {
        strncpy(last, what, sizeof last - 1);
        printf("%s\n", what);
        fflush(stdout);
    }
    return 1;
}

static int percent(void *ctx, const char *what, unsigned long done, unsigned long of)
{
    int *old = ctx, p = (int)(done * 10 / of);
    (void)what;
    if (p != *old) {
        *old = p;
        printf(".");
        fflush(stdout);
    }
    return 1;
}

static void found(void *ctx, short kind, e2u32 a, e2u32 b)
{
    int *n = ctx;
    if (++*n <= 100)
        printf("  %s (%lu, %lu)\n", img_problem(kind), (unsigned long)a, (unsigned long)b);
}

static int docheck(const char *file, int fix)
{
    struct e2ckres r;
    int n = 0, e = img_check(file, fix, &r, found, &n);

    if (e < 0)
        return fail(file, e);
    printf("%lu files, %lu folders: ", (unsigned long)r.files, (unsigned long)r.dirs);
    if (!r.problems)
        printf("no problems\n");
    else if (r.serious)
        printf("%lu problems, %lu of them serious; nothing repaired.\n"
               "Copy your files out, or use e2fsck on a Mac or Linux.\n",
               (unsigned long)r.problems, (unsigned long)r.serious);
    else
        printf("%lu problems%s\n", (unsigned long)r.problems, fix ? ", repaired" : "");
    return r.problems && (!fix || r.serious) ? 1 : 0;
}

static int dolist(const char *path)
{
    struct e2stat st;
    struct e2dir d;
    char name[256], s[13];
    e2u32 dir, ino;
    int e;

    if ((e = img_find(&im, path, &dir)) < 0)
        return fail(path, e);
    d.pos = 0;
    while ((e = e2_readdir(&im.fs, dir, &d, name, &ino)) == 1) {
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        if ((e = e2_stat(&im.fs, ino, &st)) < 0)
            break;
        e2_short(name, (short)strlen(name), s);
        if ((st.mode & E2_S_IFMT) == E2_S_IFDIR)
            printf("%-12s  <folder>  %s\n", s, name);
        else
            printf("%-12s %9lu  %s\n", s, (unsigned long)st.size, name);
    }
    return e < 0 ? fail(path, e) : 0;
}

static unsigned long size_arg(const char *s)    /* in KB */
{
    unsigned long n = strtoul(s, (char **)&s, 10);
    return *s == 'k' || *s == 'K' ? n : n * 1024;
}

/* ---- the test: makes an image, uses it, checks it ---- */

static unsigned char pat(unsigned long i, int n) { return (unsigned char)(i * 7 + (i >> 8) + n); }

static int t_file(e2u32 dir, const char *name, unsigned long size, int n, char *buf, long chunk)
{
    e2u32 ino;
    unsigned long p = 0;
    long i;
    int e = e2_create(&im.fs, dir, name, 0644, &ino);

    while (!e && p < size) {
        long m = size - p < (unsigned long)chunk ? (long)(size - p) : chunk;
        for (i = 0; i < m; i++)
            buf[i] = (char)pat(p + i, n);
        if (e2_write(&im.fs, ino, (e2u32)p, buf, (e2u32)m) != m)
            e = E2_EIO;
        p += m;
    }
    return e;
}

static int t_same(e2u32 dir, const char *name, unsigned long size, int n, char *buf, long chunk)
{
    e2u32 ino;
    struct e2stat st;
    unsigned long p = 0;
    long i;
    int e = e2_lookup(&im.fs, dir, name, &ino);

    if (e || (e = e2_stat(&im.fs, ino, &st)) != 0)
        return e;
    if (st.size != size)
        return E2_EFORMAT;
    while (p < size) {
        long m = e2_read(&im.fs, ino, (e2u32)p, buf, (e2u32)chunk);
        if (m <= 0)
            return E2_EIO;
        for (i = 0; i < m; i++)
            if ((unsigned char)buf[i] != pat(p + i, n))
                return E2_EFORMAT;
        p += m;
    }
    return 0;
}

#define BIG (600L * 1024)

/* Speed: only the time in the reading and writing itself counts, not the
 * making of the data.  chunk by chunk through e2core, or through TOS. */
static unsigned long speed(unsigned long ticks_)
{
    return BIG / 1024 * 200 / (ticks_ ? ticks_ : 1);
}

static int t_speed(const char *file, char *buf)
{
    e2u32 ino;
    unsigned long t, iw, ir, tw, tr;
    long p, h;
    char raw[IMG_PATH];
    int e;

    for (p = 0; p < 32768L; p++)
        buf[p] = (char)p;
    if ((e = e2_create(&im.fs, E2_ROOT, "speed", 0644, &ino)) != 0)
        return e;
    t = img_ticks();
    for (p = 0; p < BIG; p += 32768L) {
        long n = BIG - p < 32768L ? BIG - p : 32768L;
        if (e2_write(&im.fs, ino, (e2u32)p, buf, (e2u32)n) != n)
            return E2_EIO;
    }
    if ((e = img_sync(&im)) != 0)
        return e;
    iw = img_ticks() - t;
    t = img_ticks();
    for (p = 0; p < BIG; p += 32768L)
        if (e2_read(&im.fs, ino, (e2u32)p, buf, 32768UL) <= 0)
            return E2_EIO;
    ir = img_ticks() - t;
    if ((e = e2_unlink(&im.fs, E2_ROOT, "speed")) != 0)
        return e;

    /* the same with an ordinary file next to the image */
    if (strlen(file) + 5 > sizeof raw)
        return IMG_EDEEP;
    strcpy(raw, file);
    {
        char *dot = strrchr(raw, '.');
        if (dot && !strchr(dot, '\\') && !strchr(dot, '/'))
            *dot = 0;
        strcat(raw, ".TMP");
    }
    if ((h = img_rawopen(raw)) < 0)
        return IMG_EOPEN;
    t = img_ticks();
    for (p = 0; p < BIG; p += 32768L) {
        long n = BIG - p < 32768L ? BIG - p : 32768L;
        if (img_rawio(h, p, buf, n, 1) != n) {
            img_rawclose(h, raw);
            return IMG_EWRITE;
        }
    }
    tw = img_ticks() - t;
    t = img_ticks();
    for (p = 0; p < BIG; p += 32768L)
        img_rawio(h, p, buf, BIG - p < 32768L ? BIG - p : 32768L, 0);
    tr = img_ticks() - t;
    img_rawclose(h, raw);
    printf("speed in KB/s       writing  reading\n"
           "  in the image      %7lu  %7lu\n"
           "  a plain TOS file  %7lu  %7lu\n", speed(iw), speed(ir), speed(tw), speed(tr));
    return 0;
}
#define T(what, x) do { \
        int e_ = (x); \
        printf("%-46s %s\n", what, e_ ? img_error(e_) : "ok"); \
        fflush(stdout); \
        if (e_) { bad++; goto out; } \
    } while (0)

static int selftest(const char *file)
{
    static const char *names[] = {
        "Long File Name with spaces.text", "README.TXT", "archive.tar.gz",
        ".profile", "another file whose name is a good deal longer than eight and three.document"
    };
    static const unsigned long sizes[] = { 0, 1, 5000, 13000, 70000UL };
    int bad = 0, i = 0, e, dot = -1;
    char *buf = malloc(32768L), name[64], s[13];
    e2u32 dir, sub, x;
    unsigned long t;
    struct e2ckres r;

    if (!buf)
        return fail("test", E2_ENOMEM);
    printf("test image %s, 3 MB\n", file);
    e = img_create(file, 3072, "TEST", percent, &dot);
    printf("\n");
    T("make the image", e);
    T("check the new image", img_check(file, 0, &r, found, &i) ? -1 : r.problems ? E2_EFORMAT : 0);
    T("open", img_open(&im, file, 0));
    T("make a folder", e2_mkdir(&im.fs, E2_ROOT, "A folder with a long name", 0755, &dir));
    for (i = 0; i < 5; i++)
        T(names[i], t_file(dir, names[i], sizes[i], i, buf, 4096 + i * 1000));
    T("write 600 KB", (e = t_file(E2_ROOT, "big", BIG, 9, buf, 32768L)) ? e : img_sync(&im));
    e2_short(names[0], (short)strlen(names[0]), s);
    T("find it by its short name", e2_lookup(&im.fs, dir, s, &x));
    T("find it in upper case", e2_lookup(&im.fs, dir, "LONG FILE NAME WITH SPACES.TEXT", &x));
    e = e2_create(&im.fs, dir, "readme.txt", 0644, &x);
    T("refuse a second name like it", e == E2_EEXIST ? 0 : E2_EINVAL);
    T("rename to a longer name", e2_rename(&im.fs, dir, "README.TXT", E2_ROOT, "Read me before anything else"));
    T("close", img_close(&im));
    T("open again", img_open(&im, file, 0));
    T("read 600 KB and compare", t_same(E2_ROOT, "big", BIG, 9, buf, 32768L));
    T("find the folder", img_find(&im, "/a folder with a long name", &dir));
    for (i = 0; i < 5; i++)
        T(names[i], i == 1 ? t_same(E2_ROOT, "Read me before anything else", 1, 1, buf, 512)
                           : t_same(dir, names[i], sizes[i], i, buf, 3000));
    T("make a folder for many files", e2_mkdir(&im.fs, E2_ROOT, "many", 0755, &sub));
    t = img_ticks();
    for (i = 0, e = 0; i < 100 && !e; i++) {
        sprintf(name, "This is file number %d of 100", i);
        e = t_file(sub, name, 100 + i, i, buf, 1024);
    }
    T("make 100 files", e ? e : img_sync(&im));
    printf("%46s %lu ms each\n", "", (img_ticks() - t) * 5 / 100);
    T("delete them", img_delete(&im, E2_ROOT, "many", NULL, NULL));
    T("delete the big file", e2_unlink(&im.fs, E2_ROOT, "big"));
    T("speed", t_speed(file, buf));
    T("close", img_close(&im));
    i = 0;
    T("check the image", (e = img_check(file, 0, &r, found, &i)) ? e : r.problems ? E2_EFORMAT : 0);
out:
    if (im.open)
        img_close(&im);
    free(buf);
    printf(bad ? "FAILED\n" : "all passed; %s can be deleted\n", file);
    return bad;
}

static int usage(void)
{
    printf("e2tool - ext2 images on TOS disks, Copyright (C) 2026 Francis C Bullen, GPL\n"
           "  e2tool IMAGE new SIZE [LABEL]   make one: 20 is 20 MB, 1440k is 1440 KB\n"
           "  e2tool IMAGE ls [FOLDER]        list (short name, size, long name)\n"
           "  e2tool IMAGE put FILE [FOLDER]  copy a file or a whole folder in\n"
           "  e2tool IMAGE get NAME [FOLDER]  copy out, with 8.3 names\n"
           "  e2tool IMAGE ren NAME NEWNAME   rename or move\n"
           "  e2tool IMAGE mkdir NAME\n"
           "  e2tool IMAGE rm NAME            delete, folders with all in them\n"
           "  e2tool IMAGE df                 free space\n"
           "  e2tool IMAGE check | fix        look for damage | and repair it\n"
           "  e2tool IMAGE test               make a new image and test everything\n");
    return 2;
}

int main(int argc, char **argv)
{
    const char *file, *cmd, *a, *b, *name;
    char out[IMG_PATH], s[13];
    e2u32 dir, dir2, ino, bl, bf, in, inf;
    struct e2stat st;
    int e, dot = -1, ro, rc = 0;

    if (argc < 3)
        return usage();
    file = argv[1];
    cmd = argv[2];
    a = argc > 3 ? argv[3] : "";
    b = argc > 4 ? argv[4] : "";
    if (!strcmp(cmd, "test"))
        return selftest(file);
    if (!strcmp(cmd, "check"))
        return docheck(file, 0);
    if (!strcmp(cmd, "fix"))
        return docheck(file, 1);
    if (!strcmp(cmd, "new")) {
        if (!*a)
            return usage();
        e = img_create(file, size_arg(a), b, percent, &dot);
        printf("\n");
        return e ? fail(file, e) : 0;
    }
    ro = !strcmp(cmd, "ls") || !strcmp(cmd, "get") || !strcmp(cmd, "df");
    if ((e = img_open(&im, file, ro)) < 0)
        return fail(file, e);
    e = 0;
    name = a;
    if (!strcmp(cmd, "ls")) {
        rc = dolist(a);
    } else if (!strcmp(cmd, "df")) {
        e2_df(&im.fs, &bl, &bf, &in, &inf);
        printf("%lu KB free of %lu, room for %lu more files\n",
               (unsigned long)(bf * (im.fs.bs / 1024)), (unsigned long)(bl * (im.fs.bs / 1024)),
               (unsigned long)inf);
    } else if (!*a) {
        rc = usage();
    } else if (!strcmp(cmd, "put")) {
        const char *q = a + strlen(a);
        char nm[256];
        size_t n;
        while (q > a && (q[-1] == '/' || q[-1] == '\\'))
            q--;
        for (n = 0; q > a && q[-1] != '/' && q[-1] != '\\' && q[-1] != ':' && n < 255; n++)
            q--;
        memcpy(nm, q, n);
        nm[n] = 0;
        if ((e = img_find(&im, b, &dir)) == 0)
            e = n ? img_put(&im, a, dir, nm, show, NULL) : E2_ENAME;
    } else if (!strcmp(cmd, "get")) {
        if ((e = img_find(&im, a, &ino)) == 0) {
            for (name = a + strlen(a); name > a && name[-1] != '/' && name[-1] != '\\'; )
                name--;
            if (!*name || strlen(b) + 16 > sizeof out) {
                e = E2_ENAME;
            } else {
                e2_short(name, (short)strlen(name), s);
                strcpy(out, b);
                if (*b && b[strlen(b) - 1] != '/' && b[strlen(b) - 1] != '\\' &&
                    b[strlen(b) - 1] != ':')
#if defined(__MINT__) || defined(__atarist__)
                    strcat(out, "\\");
#else
                    strcat(out, "/");
#endif
                strcat(out, s);
                e = img_get(&im, ino, out, 0, show, NULL);
            }
        }
    } else if (!strcmp(cmd, "mkdir")) {
        if ((e = img_parent(&im, a, &dir, &name)) == 0)
            e = e2_mkdir(&im.fs, dir, name, 0755, &ino);
    } else if (!strcmp(cmd, "rm")) {
        if ((e = img_parent(&im, a, &dir, &name)) == 0)
            e = img_delete(&im, dir, name, NULL, NULL);
    } else if (!strcmp(cmd, "ren") && *b) {
        const char *n2 = b;
        if ((e = img_parent(&im, a, &dir, &name)) == 0) {
            dir2 = dir;                     /* a name alone: same folder */
            if (strchr(b, '/') || strchr(b, '\\'))
                e = img_parent(&im, b, &dir2, &n2);
            if (!e && e2_lookup(&im.fs, dir2, n2, &ino) == 0 && e2_stat(&im.fs, ino, &st) == 0) {
                e2u32 me;
                if (e2_lookup(&im.fs, dir, name, &me) == 0 && me != ino)
                    e = E2_EEXIST;
            }
            if (!e)
                e = e2_rename(&im.fs, dir, name, dir2, n2);
        }
    } else {
        rc = usage();
    }
    if (e < 0)
        rc = fail(a, e);
    if ((e = img_close(&im)) < 0)
        rc = fail(file, e);
    return rc;
}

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
 * setup.c - puts SpriNT into its folder, and SPRBOOT.PRG into AUTO.
 *
 * Nothing that is on the disk already is changed, but for one thing: if AUTO has
 * another kernel or a GDOS, SPRBOOT.PRG has to come before it, and TOS starts what is
 * in AUTO in the order of the directory.  Then those programs are moved out and back.
 *
 * If SpriNT is in the folder already, it is brought up to date and the settings stay.
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <tos.h>
#include "SETUP.H"
#include "e2img.h"

#define BUF 32768L
static char *buf;
static long total, done;                /* KB, and what a file costs besides */
static short stopped;
static char fault[160];
static DTA spare;                       /* when a folder is done, its own is gone */

static const char *bad(const char *what, const char *path)
{
    if (stopped)
        return "Stopped.";
    sprintf(fault, "%s %s", what, path);
    return fault;
}

static long clock_200(void)
{
    return *(volatile long *)0x4ba;
}

/* a file's name: not more than four in a second, or it only flickers */
static const char *not_too_often(const char *name)
{
    static long last;
    long now = Supexec(clock_200);

    if (now - last < 50)
        return NULL;
    last = now;
    return name;
}

static int step(const char *what)
{
    if (!show_step(what, total > 0 ? (done < total ? done * 1000 / total : 1000) : 0))
        stopped = 1;
    return !stopped;
}

int there(const char *path)
{
    DTA d;
    void *old = Fgetdta();
    long r;

    Fsetdta(&d);
    r = Fsfirst(path, 0x17);
    Fsetdta(old);
    return r ? 0 : (d.d_attrib & 0x10) ? 2 : 1;
}

long drive_map(void)
{
    return Dsetdrv(Dgetdrv());
}

long setup_free(int drive)
{
    long i[4];

    if (Dfree(i, drive + 1) < 0)
        return 0;
    return i[0] * (i[3] * i[2] / 512) / 2;
}

/* ---- settings: what an older installation has is kept ---- */

static int starts(const char *s, const char *with)
{
    return !strncmp(s, with, strlen(with));
}

static int keep(const char *rel)
{
    return !strcmp(rel, "SPRINT\\SPRINT.CNF") || starts(rel, "HOME\\") || starts(rel, "IMAGES\\") ||
           strstr(rel, ".INF") != NULL;
}

/* what does not go there at all */
static int leave(SETUP *s, const char *rel)
{
    if (!strcmp(rel, "INSTALL.PRG") || !strcmp(rel, "SPRBOOT.PRG") || !strcmp(rel, "SPRINT\\EXT2.CNF") || !strcmp(rel, "ASSIGN.SYS"))
        return 1;
    if (!s->ramdisk && !strcmp(rel, "SPRINT\\RAMFS.XFS"))
        return 1;
    return !s->xgdos && (!strcmp(rel, "AUTO\\XGDOS.PRG") || !strcmp(rel, "GEMSYS") || !strcmp(rel, "DRIVERS") || !strcmp(rel, "APPS\\XGDOS"));
}

/* ---- files ---- */

static const char *copy(const char *from, const char *to, long size, unsigned long date)
{
    long n;
    int in, out;
    const char *e = NULL;

    if ((in = (int)Fopen(from, 0)) < 0)
        return bad("Cannot read", from);
    if ((out = (int)Fcreate(to, 0)) < 0)
    {
        Fclose(in);
        return bad("Cannot write", to);
    }
    while (!e && (n = Fread(in, BUF, buf)) != 0)
    {
        if (n < 0)
            e = bad("Cannot read", from);
        else if (Fwrite(out, n, buf) != n)
            e = bad("The disk is full:", to);
        else
        {
            done += n / 1024;
            if (!step(NULL))
                e = "Stopped.";
        }
    }
    if (!e)
        Fdatime(&date, out, 1);
    Fclose(in);
    Fclose(out);
    if (e)
        Fdelete(to);
    done += 4;
    return e;
}

static char *load(const char *path, long *size)
{
    DTA d;
    void *old = Fgetdta();
    char *t = NULL;
    int h;

    Fsetdta(&d);
    if (!Fsfirst(path, 7) && (t = malloc(d.d_length + 1)) != NULL)
    {
        if ((h = (int)Fopen(path, 0)) < 0)
        {
            free(t);
            t = NULL;
        }
        else
        {
            *size = Fread(h, d.d_length, t);
            t[*size < 0 ? 0 : *size] = 0;
            Fclose(h);
        }
    }
    Fsetdta(old);
    return t;
}

static const char *save(const char *path, const char *t, long n)
{
    int h = (int)Fcreate(path, 0);

    if (h < 0)
        return bad("Cannot write", path);
    if (Fwrite(h, n, t) != n)
    {
        Fclose(h);
        return bad("The disk is full:", path);
    }
    Fclose(h);
    return NULL;
}

/*
 * Our programs' settings and scripts are written for a package in the root of C: .
 * Here "C:" in front of one of our folders becomes the folder that we are in now.
 * What is right already stays (C:\SPRINT\SPRINT is not another C:\SPRINT).
 */
static const char *relocate(const char *path, const char *root)
{
    static const char *const ours[] = { "APPS", "SPRINT", "GEM", "HOME", "STREX", "DEMOS", "PRINTS", "GEMSYS", "DRIVERS", "IMAGES", "LAUNCH.ACC", NULL };
    long n, i, k, extra = strlen(root);
    int tour = strstr(path, "TOURST.REX") != NULL, any = 0, j, l;
    char *t = load(path, &n), *u, *q;
    const char *e = NULL, *p;

    if (!t)
        return NULL;                    /* not in this package */
    for (i = k = 0; i < n; i++)
        k += t[i] == ':';
    if (n <= 0 || !k || !(u = malloc(n + k * extra + 1)))
    {
        free(t);
        return NULL;
    }
    for (i = 0, q = u; i < n; )
    {
        k = 0;
        if ((t[i] == 'C' || t[i] == 'c') && t[i + 1] == ':' && (!i || !isalnum(t[i - 1])))
        {
            if (t[i + 2] == '\\')
            {
                p = t + i + 3;
                if (!strnicmp(t + i, root, extra) && t[i + extra] == '\\')
                    p = t + i + extra + 1, k = -1;      /* it may be there already */
                for (j = 0; ours[j]; j++)
                {
                    l = strlen(ours[j]);
                    if (!strnicmp(p, ours[j], l) && !isalnum(p[l]))
                        break;
                }
                if (k < 0)
                {
                    k = !ours[j];
                    if (k)              /* C:\SPRINT\SPRWIN.PRG, of a package that was in C:\ */
                        k = !strnicmp(t + i + 3, "SPRINT\\", 7);
                }
                else
                    k = ours[j] != NULL || (i && t[i - 1] == ';' && t[i + 3] < ' ');
            }
            else
                k = tour && t[i + 2] == '\'';           /* 'C:'path in the tour */
        }
        if (k > 0)
        {
            strcpy(q, root);
            q += extra;
            i += 2;
            any = 1;
        }
        else
            *q++ = t[i++];
    }
    if (any)
        e = save(path, u, q - u);
    free(u);
    free(t);
    return e;
}

/* the disk of the tour is not E: */
static const char *other_letter(const char *path, char c)
{
    long n, i;
    char *t = load(path, &n);
    const char *e;

    if (!t)
        return NULL;
    for (i = 0; i < n; i++)
        if (t[i] == 'E' && t[i + 1] == ':' && t[i + 2] == '\\')
            t[i] = c;
    e = save(path, t, n);
    free(t);
    return e;
}

static int is_text(const char *rel)
{
    return strstr(rel, ".REX") || strstr(rel, ".INF") || strstr(rel, ".CNF");
}

/* The package below 'rel' ("" for all of it) */
enum { COPY, COUNT, HERE };             /* here: it is where it is to be, only the paths are changed */

static const char *tree(SETUP *s, const char *rel, int job)
{
    DTA *d = malloc(sizeof(DTA));
    char *from = malloc(400), *to = from + 140, *r = from + 280;
    const char *e = NULL;
    long x;

    if (!d || !from)
    {
        free(d);
        free(from);
        return "There is not enough memory.";
    }
    if (strlen(s->from) + strlen(rel) > 110)
    {
        free(d);
        free(from);
        return bad("This path is too long:", rel);
    }
    sprintf(from, "%s\\%s%s*.*", s->from, rel, *rel ? "\\" : "");
    Fsetdta(d);
    for (x = Fsfirst(from, 0x17); !x && !e; Fsetdta(d), x = Fsnext())
    {
        if (d->d_fname[0] == '.' || (d->d_attrib & 8))
            continue;
        sprintf(r, "%s%s%s", rel, *rel ? "\\" : "", d->d_fname);
        if (leave(s, r))
            continue;
        sprintf(to, "%s\\%s", s->to, r);
        if (d->d_attrib & 0x10)
        {
            if (job == COPY && there(to) != 2 && Dcreate(to) < 0)
                e = bad("Cannot make the folder", to);
            else
                e = tree(s, r, job);
        }
        else if (job == COUNT)
            total += d->d_length / 1024 + 4;
        else if (job == COPY && keep(r) && there(to))
            done += d->d_length / 1024 + 4;
        else
        {
            sprintf(from, "%s\\%s", s->from, r);
            if (job == COPY || is_text(r))
                step(not_too_often(r));
            if (stopped)
                e = "Stopped.";
            else if (job == COPY)
                e = copy(from, to, d->d_length, (unsigned long)d->d_time << 16 | d->d_date);
            if (!e && is_text(r))
                e = relocate(to, s->to);
        }
    }
    Fsetdta(&spare);
    free(d);
    free(from);
    return e;
}

/* "D:\A\B": makes A and B */
static const char *folders(const char *path)
{
    char p[80];
    int i;

    for (i = 3; ; i++)
    {
        if (path[i] && path[i] != '\\')
            continue;
        memcpy(p, path, i);
        p[i] = 0;
        if (there(p) != 2 && Dcreate(p) < 0)
            return bad("Cannot make the folder", p);
        if (!path[i])
            return NULL;
    }
}

/* ---- the disk for long names ---- */

static int making(void *ctx, const char *what, unsigned long d, unsigned long of)
{
    long was = done;
    int ok;

    done += d / 4;                      /* zeros are written faster than files are copied */
    ok = step(NULL);
    done = was;
    return ok;
}

/* the next letter that nobody has: E: to Q: ; R: is for the RAM disk, U: for SpriNT */
static char letter(const char *cnf)
{
    long used = drive_map();
    int i, start = 1;

    for (i = 0; cnf[i]; i++)            /* "E: C:\\X.E2F" in EXT2.CNF, that may not be mounted now */
    {
        if (start && cnf[i + 1] == ':')
            used |= 1L << ((cnf[i] & ~32) - 'A');
        start = cnf[i] == '\n' || cnf[i] == '\r';
    }
    for (i = 4; i < 17; i++)
        if (!(used & (1L << i)))
            return (char)('A' + i);
    return 0;
}

static const char *disks(SETUP *s)
{
    char path[100], cnf[100], *text, *old;
    const char *e, *why;
    long n = 0;
    int r;
    char c;

    sprintf(cnf, "%s\\SPRINT\\EXT2.CNF", s->to);
    old = load(cnf, &n);
    if (!(text = malloc(n + 260)))
        return "There is not enough memory.";
    text[0] = 0;
    if (old)
        strcpy(text, old);
    if (*text && text[strlen(text) - 1] != '\n')
        strcat(text, "\r\n");
    free(old);

    /* the one of the tour, if it is in the package */
    sprintf(path, "%s\\IMAGES\\LONG.E2F", s->to);
    if (there(path) && !strstr(text, "LONG.E2F") && (c = letter(text)) != 0)
    {
        sprintf(text + strlen(text), "%c: %s\r\n", c, path);
        if (c != 'E')
        {
            sprintf(path, "%s\\DEMOS\\STAPLEY\\TOURST.REX", s->to);
            other_letter(path, c);
        }
    }

    e = NULL;
    if (s->image && !strstr(text, "LONGNAME.E2F"))
    {
        if (!(c = letter(text)))
            e = "There is no drive letter left for the disk with long names. All programs are there.";
        else
        {
            sprintf(path, "%s\\IMAGES", s->to);
            if (there(path) != 2)
                Dcreate(path);
            strcat(path, "\\LONGNAME.E2F");
            step("The disk for long names");
            if (!there(path) && (r = img_create(path, s->megs * 1024L, "SPRINT", making, NULL)) != 0)
            {
                why = img_error(r);
                e = bad("The disk for long names:", why ? why : "?");
            }
            else
            {
                sprintf(text + strlen(text), "%c: %s\r\n", c, path);
                s->letter = c;
            }
            done += s->megs * 256L;
        }
    }
    if (!e && *text)
        e = save(cnf, text, strlen(text));
    free(text);
    return e;
}

/* ---- AUTO ---- */

/* another kernel; or a GDOS, if there will be XGDOS */
static int rival(const char *n, int xgdos)
{
    return !strncmp(n, "MINT", 4) || !strncmp(n, "MTOS", 4) || !strncmp(n, "MAGIC", 5) || !strncmp(n, "MAGXBOOT", 8) ||
           !strncmp(n, "GENEVA", 6) || !strcmp(n, "SPRINT.PRG") || xgdos && strstr(n, "GDOS") != NULL;
}

/* AUTO's programs in their order: how many; -1 for none.  'at' is where the first rival is, 'us' where we are */
static int autos(SETUP *s, char (*names)[14], int max, int *at, int *us)
{
    DTA d;
    void *old = Fgetdta();
    char p[20];
    long r;
    int n = 0;

    *at = *us = -1;
    sprintf(p, "%c:\\AUTO\\*.*", 'A' + s->boot);
    Fsetdta(&d);
    for (r = Fsfirst(p, 7); !r && n < max; r = Fsnext())
    {
        int prg = strstr(d.d_fname, ".PRG") != NULL;

        strcpy(names[n], d.d_fname);
        if (*at < 0 && prg && rival(d.d_fname, s->xgdos))
            *at = n;
        if (!strcmp(d.d_fname, "SPRBOOT.PRG"))
            *us = n;
        n++;
    }
    Fsetdta(old);
    return n;
}

#define NAUTO 100
static char names[NAUTO][14];

const char *setup_rival(SETUP *s)
{
    int at, us;

    autos(s, names, NAUTO, &at, &us);
    return at < 0 || us >= 0 && us < at ? NULL : names[at];
}

/* the programs that somebody could want under SpriNT as well: NVDI, for example.  A line for each */
int setup_autos(SETUP *s, char *list, int size)
{
    int at, us, i, k = 0, n = autos(s, names, NAUTO, &at, &us);

    *list = 0;
    for (i = 0; i < n; i++)
    {
        if (!strstr(names[i], ".PRG") || rival(names[i], 0) || !strcmp(names[i], "SPRBOOT.PRG") || strlen(list) + 20 > size)
            continue;
        strcat(list, *list ? "\n  " : "  ");
        strcat(list, names[i]);
        k++;
    }
    return k;
}

/* those with a * in the list go into our own AUTO, with what has the same name (NVDI.INF) */
static const char *own_autos(SETUP *s)
{
    char a[80], b[100], base[14], *p, *dot;
    const char *e = NULL;
    DTA d;
    long r;

    for (p = s->autos; p && *p && !e; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
    {
        if (*p != '*')
            continue;
        strncpy(base, p + 2, 13);
        base[13] = 0;
        if ((dot = strpbrk(base, ".\n")) != NULL)
            *dot = 0;
        sprintf(a, "%c:\\AUTO\\%s.*", 'A' + s->boot, base);
        for (Fsetdta(&d), r = Fsfirst(a, 7); !r && !e; Fsetdta(&d), r = Fsnext())
        {
            sprintf(a, "%c:\\AUTO\\%s", 'A' + s->boot, d.d_fname);
            sprintf(b, "%s\\AUTO\\%s", s->to, d.d_fname);
            e = copy(a, b, d.d_length, (unsigned long)d.d_time << 16 | d.d_date);
        }
        Fsetdta(&spare);
    }
    return e;
}

/* ---- ASSIGN.SYS: the one file that has to be in the root ---- */

/* 1: there is one, and it is not ours */
int setup_assign(SETUP *s)
{
    char p[20], ours[80], *t;
    long n;
    int i, k = 0;

    sprintf(p, "%c:\\ASSIGN.SYS", 'A' + s->boot);
    if (!(t = load(p, &n)))
        return 0;
    sprintf(ours, "%s\\GEMSYS", s->to);
    for (i = 0; i < n && !k; i++)
        k = !strnicmp(t + i, ours, strlen(ours));
    free(t);
    return !k;
}

static const char *assign(SETUP *s)
{
    char p[20], b[20], from[140];
    const char *e;
    int i;

    sprintf(p, "%c:\\ASSIGN.SYS", 'A' + s->boot);
    if (there(p) && !setup_assign(s))
        return NULL;                    /* ours, with its settings */
    if (there(p))
    {
        sprintf(b, "%c:\\ASSIGN.BAK", 'A' + s->boot);
        for (i = 1; there(b) && i < 100; i++)
            sprintf(b, "%c:\\ASSIGN.B%02d", 'A' + s->boot, i);
        if (Frename(0, p, b) < 0)
            return bad("Cannot rename", p);
        strcpy(s->backup, b);
    }
    sprintf(from, "%s\\ASSIGN.SYS", s->from);
    e = copy(from, p, 0, 0x4800UL << 16 | (46 << 9 | 12 << 5 | 30));
    return e ? e : relocate(p, s->to);
}

static const char *autofolder(SETUP *s)
{
    static const char *const hows[] = { "ASK 5", "SPRINT", "USUAL" };
    char a[60], b[60], away[20], inf[100];
    int n, at, us, i, moved;
    const char *e = NULL;

    sprintf(a, "%c:\\AUTO", 'A' + s->boot);
    if (there(a) != 2 && Dcreate(a) < 0)
        return bad("Cannot make the folder", a);
    n = autos(s, names, NAUTO, &at, &us);
    if (n == NAUTO)
        s->first = 0;                   /* so many: better not */
    sprintf(away, "%c:\\SPRAUTO.TMP", 'A' + s->boot);
    moved = n;
    if (s->first && at >= 0 && (us < 0 || us > at))
    {
        if (there(away) || Dcreate(away) < 0)
            return bad("The order in AUTO cannot be changed. Is there an old folder", away);
        sprintf(a, "%c:\\AUTO\\SPRBOOT.PRG", 'A' + s->boot);
        Fdelete(a);
        for (moved = at; moved < n; moved++)
        {
            if (moved == us)
                continue;
            sprintf(a, "%c:\\AUTO\\%s", 'A' + s->boot, names[moved]);
            sprintf(b, "%s\\%s", away, names[moved]);
            if (Frename(0, a, b) < 0)
            {
                e = bad("The order in AUTO cannot be changed:", names[moved]);
                break;
            }
        }
    }
    if (!e)
    {
        sprintf(a, "%s\\SPRBOOT.PRG", s->from);
        sprintf(b, "%c:\\AUTO\\SPRBOOT.PRG", 'A' + s->boot);
        e = copy(a, b, 0, 0x4800UL << 16 | (46 << 9 | 12 << 5 | 30));
    }
    if (!e)
    {
        sprintf(inf, "%s\r\n%s\r\n", s->to, hows[s->how]);
        sprintf(b, "%c:\\AUTO\\SPRBOOT.INF", 'A' + s->boot);
        e = save(b, inf, strlen(inf));
    }
    /* back, in the same order, whatever has happened */
    if (s->first && at >= 0 && (us < 0 || us > at))
    {
        for (i = at; i < moved; i++)
        {
            if (i == us)
                continue;
            sprintf(a, "%c:\\AUTO\\%s", 'A' + s->boot, names[i]);
            sprintf(b, "%s\\%s", away, names[i]);
            if (strcmp(names[i], "SPRBOOT.INF") && Frename(0, b, a) < 0)
                e = bad("Please move this back to AUTO yourself:", b);
            else if (!strcmp(names[i], "SPRBOOT.INF"))
                Fdelete(b);
        }
        Ddelete(away);
    }
    return e;
}

/*
 * The desktop's menu, EMUDESK.INF, names XGDOS's settings, and that program only comes with XGDOS.  Without it those
 * lines go; and when it comes later, to an installation whose settings stay, they come from the package.
 */
static const char *menu(SETUP *s, int had)
{
    static const char ours[] = "\\APPS\\XGDOS\\";
    char a[140], *t, *from = NULL, *p, *q, *z, *u;
    const char *e = NULL;
    long n, m = 0;
    int is, any = 0;

    sprintf(a, "%s\\APPS\\XGDOS\\XGDOSCFG.PRG", s->to);
    is = there(a) == 1;
    sprintf(a, "%s\\EMUDESK.INF", s->to);
    if ((is && had) || !(t = load(a, &n)))
        return NULL;
    for (p = q = t; *p; p = z)
    {
        z = strchr(p, '\n');
        z = z ? z + 1 : p + strlen(p);
        u = strstr(p, ours);
        if (u && u < z)
        {
            any = 1;
            if (!is)
                continue;
        }
        memmove(q, p, z - p);
        q += z - p;
    }
    n = q - t;
    if (!is && any)
        e = save(a, t, n);
    else if (is && !any)
    {
        sprintf(a, "%s\\EMUDESK.INF", s->from);
        if ((from = load(a, &m)) != NULL && (u = malloc(n + m + 1)) != NULL)
        {
            memcpy(u, t, n);
            for (p = from; *p; p = z)
            {
                z = strchr(p, '\n');
                z = z ? z + 1 : p + strlen(p);
                q = strstr(p, ours);
                if (q && q < z)
                {
                    memcpy(u + n, p, z - p);
                    n += z - p;
                }
            }
            sprintf(a, "%s\\EMUDESK.INF", s->to);
            if (!(e = save(a, u, n)))
                e = relocate(a, s->to);
            free(u);
        }
    }
    free(from);
    free(t);
    return e;
}

/* ---- all of it ---- */

/* a file that is not wanted now gets another name, or its own again */
static void aside(SETUP *s, const char *name, const char *off, int away)
{
    char a[80], b[80];

    sprintf(a, "%s\\%s", s->to, name);
    sprintf(b, "%s\\%s", s->to, off);
    if (away && there(a))
    {
        Fdelete(b);
        Frename(0, a, b);
    }
    else if (!away && there(b) && !there(a))
        Frename(0, b, a);
}

static int same(const char *a, const char *b)
{
    return !stricmp(a, b);
}

long setup_need(SETUP *s)
{
    static char counted[128];
    static short xgdos, ram;
    static long kb;

    if (strcmp(counted, s->from) || xgdos != s->xgdos || ram != s->ramdisk)
    {
        total = 0;
        tree(s, "", COUNT);
        kb = total;
        strcpy(counted, s->from);
        xgdos = s->xgdos;
        ram = s->ramdisk;
    }
    return kb + (s->image ? s->megs * 1024L + 64 : 0);
}

const char *setup_check(SETUP *s)
{
    char p[160], *t = s->to;
    int i, n, dot, len;

    sprintf(p, "%s\\AUTO\\SPRINT.PRG", s->from);
    if (!there(p))
        return "INSTALL.PRG has to be started from the folder of the package: AUTO\\SPRINT.PRG is not beside it.";
    for (i = 0; t[i]; i++)
        t[i] = toupper(t[i]);
    len = strlen(t);
    while (len > 3 && t[len - 1] == '\\')
        t[--len] = 0;
    if (t[0] < 'C' || t[0] > 'Z' || t[1] != ':' || t[2] != '\\' || !t[3])
        return "Please give a folder on a hard disk, such as C:\\SPRINT.";
    if (!(drive_map() & (1L << (t[0] - 'A'))) || t[0] == 'U')
        return "There is no such drive.";
    for (i = 3, n = dot = 0; t[i]; i++)
    {
        if (t[i] == '\\')
        {
            if (!n)
                return "There is a \\ too many.";
            n = dot = 0;
        }
        else if (t[i] == '.' && !dot)
            n = dot = 1;
        else if (strchr(" .:*?/\"<>|,;", t[i]) || ++n > (dot ? 4 : 8))
            return "Every name of the path can have 8 letters, a dot, and 3 more. No spaces.";
    }
    if (!strncmp(t + 3, "AUTO", 4) && (!t[7] || t[7] == '\\'))
        return "Not in AUTO, please: every program in there is started.";
    n = strlen(s->from);
    if (!same(s->from, t) && !strnicmp(s->from, t, n) && t[n] == '\\')
        return "Not into the folder of the package, please: it would never end.";
    if (there(t) == 1)
        return "There is a file of that name.";
    return NULL;
}

const char *setup_run(SETUP *s)
{
    const char *e;
    char p[90];
    int here, had;

    s->letter = 0;
    s->backup[0] = 0;
    stopped = 0;
    done = 0;
    if ((e = setup_check(s)) != NULL)
        return e;
    here = same(s->from, s->to);
    sprintf(p, "%s\\APPS\\XGDOS\\XGDOSCFG.PRG", s->to);
    had = there(p) == 1;
    total = 0;
    if (!here)
        tree(s, "", COUNT);
    total += (s->image ? s->megs * 256L : 0) + 16;
    if (!(buf = malloc(BUF)))
        return "There is not enough memory.";
    if (here)
        e = tree(s, "", HERE);
    else if (!(e = folders(s->to)))
        e = tree(s, "", COPY);
    if (!e)
    {
        aside(s, "AUTO\\XGDOS.PRG", "AUTO\\XGDOS.PRX", !s->xgdos);
        aside(s, "SPRINT\\RAMFS.XFS", "SPRINT\\RAMFS.OFF", !s->ramdisk);
        e = own_autos(s);
    }
    if (!e)
        e = menu(s, had);
    if (!e && s->xgdos)
        e = assign(s);
    if (!e)
        e = disks(s);
    if (!e)
    {
        step("The AUTO folder");
        e = autofolder(s);
    }
    free(buf);
    if (!e)
    {
        done = total;
        step("Ready.");
    }
    return e;
}

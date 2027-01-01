/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen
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
 * disktest.c - many changes to a disk, by several programs at once.  It is
 * started by tools/disk-tests.py, which looks at the disk afterwards.
 *
 *   disktest                       C:\DISKTEST.INF says what to do
 *   disktest W drive n ops seed    one worker: in \Wn, \SHARED and the root
 *   disktest F drive n 0 seed      fills the drive until nothing goes in
 *   disktest R drive n ops seed    reads the files that were there before
 *   disktest V drive n 0 seed      writes until it is killed
 *   disktest C drive n ops seed    sets the clock: an UltraSatan has it on the same bus as the disk
 *
 * A worker knows what has to be in each of its files and looks again and
 * again.  At the end that list goes to C:\MAN, outside the disk.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <signal.h>

#define BLOCK   4096L
#define NBLOCK  50                      /* 200 KB at most */
#define NFILE   24

typedef struct
{
    char name[40];                      /* below the drive; "": free */
    long size;
    unsigned short seed[NBLOCK];        /* what is in each block */
} ENTRY;

static ENTRY list[NFILE];
static char drive, me[8], self[64], kind;
static char base = 'C';                 /* where we are: a folder of Hatari's, or a floppy disk */
static unsigned long rnd_state;
static long ops, faults, done;
static unsigned char block[BLOCK] __attribute__((aligned(2)));
static unsigned char space[32768 + 4] __attribute__((aligned(2)));
static unsigned short next_seed;

static unsigned short rnd(void)
{
    rnd_state = rnd_state * 1103515245UL + 12345;
    return rnd_state >> 16;
}

static long below(long n)
{
    return n <= 0 ? 0 : (long)((((unsigned long)rnd() << 15) ^ rnd()) & 0x3fffffffUL) % n;
}

static void line(const char *f, ...)
{
    char b[200];
    va_list v;
    long h;
    char *p;

    va_start(v, f);
    vsnprintf(b, sizeof(b) - 2, f, v);
    va_end(v);
    strcat(b, "\r\n");
    if (base == 'A')                    /* to the printer: that one can be read at once */
    {
        for (p = b; *p; p++)
            Bconout(0, *p);
        return;
    }
    h = Fopen("C:\\DISKTEST.LOG", 1);
    if (h < 0)
        h = Fcreate("C:\\DISKTEST.LOG", 0);
    if (h >= 0)
    {
        Fseek(0, (short)h, 2);
        Fwrite((short)h, strlen(b), b);
        Fclose((short)h);
    }
}

static void fault(const char *what, const char *name, long got, long want)
{
    if (++faults <= 12)
        line("FAIL %c%s on %c, step %ld: %s %s: %ld, not %ld", kind, me, drive, done, what, name, got, want);
}

/* tools/disk-tests.py has the same */
static void pattern(unsigned short seed)
{
    unsigned long *p = (unsigned long *)block, v = seed * 65599UL;
    short i;

    for (i = 0; i < BLOCK / 4; i++, v += 0x01000193UL)
        *p++ = v;
}

static const char *full(const char *name)
{
    static char b[2][64];
    static short k;

    k ^= 1;
    sprintf(b[k], "%c:\\%s", drive, name);
    return b[k];
}

/* what belongs into the file from off on */
static void fill(const ENTRY *f, unsigned char *to, long off, long n)
{
    while (n > 0)
    {
        long in = off % BLOCK, k = BLOCK - in;

        if (k > n)
            k = n;
        pattern(f->seed[off / BLOCK]);
        memcpy(to, block + in, k);
        to += k;
        off += k;
        n -= k;
    }
}

/* in pieces of any size, now and then from an odd address */
static short put(ENTRY *f, short h, long off, long n)
{
    while (n > 0)
    {
        long k = 1 + below(rnd() & 3 ? 9000 : 32768), r;
        unsigned char *b = space + (rnd() & 3 ? 0 : 1);

        if (k > n)
            k = n;
        fill(f, b, off, k);
        r = Fwrite(h, k, b);
        if (r != k)
        {
            if (kind != 'F')
                fault("Fwrite", f->name, r, k);
            return 0;
        }
        off += k;
        n -= k;
        if (!(rnd() & 7))
            Syield();
    }
    return 1;
}

static void new_seeds(ENTRY *f, long from, long to)     /* whole blocks */
{
    for (; from < to; from++)
        f->seed[from] = ++next_seed;
}

static long blocks(long size)
{
    return (size + BLOCK - 1) / BLOCK;
}

static long any_size(void)
{
    short k = rnd() & 7;

    return k < 2 ? below(700) : k < 6 ? below(24000) : below(NBLOCK * BLOCK);
}

static ENTRY *any(void)
{
    short i, k = below(NFILE);

    for (i = 0; i < NFILE; i++, k = (k + 1) % NFILE)
        if (list[k].name[0])
            return &list[k];
    return NULL;
}

static void name_it(char *b)
{
    static const char *const ext[] = { "TXT", "DAT", "C", "PRG" };
    static long count;
    short k = below(8);

    sprintf(b, "%s%c%s_%ld.%s", k == 0 ? "" : k == 1 ? "SHARED\\" : "W", k < 2 ? 'W' : 0, me, count++, ext[rnd() & 3]);
    if (k >= 2)
        sprintf(b, "W%s\\%s%s_%ld.%s", me, k < 5 ? "" : k == 5 ? "A\\" : k == 6 ? "B\\" : "A\\DEEP\\", me, count, ext[rnd() & 3]);
}

/* ---- the steps ---- */

static void create(ENTRY *f)
{
    long h;

    if (!f->name[0])
        name_it(f->name);
    f->size = any_size();
    new_seeds(f, 0, blocks(f->size));
    h = Fcreate(full(f->name), 0);
    if (h < 0)
    {
        fault("Fcreate", f->name, h, 0);
        f->name[0] = 0;
        return;
    }
    put(f, (short)h, 0, f->size);
    h = Fclose((short)h);
    if (h)
        fault("Fclose", f->name, h, 0);
}

static void look(ENTRY *f)
{
    long h = Fopen(full(f->name), 0), off = 0, k, r;
    static unsigned char want[8192];

    if (h < 0)
    {
        fault("Fopen", f->name, h, 0);
        return;
    }
    r = Fseek(0, (short)h, 2);
    if (r != f->size)
        fault("size", f->name, r, f->size);
    Fseek(0, (short)h, 0);
    while (off < f->size)
    {
        k = 1 + below(8192);
        r = Fread((short)h, k, space + (rnd() & 7 ? 0 : 1) * 0);
        if (r != (k < f->size - off ? k : f->size - off))
        {
            fault("Fread", f->name, r, k);
            break;
        }
        fill(f, want, off, r);
        if (memcmp(want, space, r))
        {
            for (k = 0; want[k] == space[k]; k++)
                ;
            fault("contents", f->name, off + k, -1);
            break;
        }
        off += r;
    }
    Fclose((short)h);
}

static void append(ENTRY *f)
{
    long n = below(20000), old = f->size, from = blocks(old), h;

    if (old + n > NBLOCK * BLOCK)
        return;
    h = Fopen(full(f->name), 2);
    if (h < 0)
    {
        fault("Fopen 2", f->name, h, 0);
        return;
    }
    if (Fseek(0, (short)h, 2) != old)
        fault("Fseek 2", f->name, 0, old);
    f->size = old + n;
    new_seeds(f, from, blocks(f->size));
    put(f, (short)h, old, n);
    Fclose((short)h);
}

static void overwrite(ENTRY *f)
{
    long nb = blocks(f->size), from, to, h, end;

    if (!nb)
        return;
    from = below(nb);
    to = from + 1 + below(nb - from);
    h = Fopen(full(f->name), 2);
    if (h < 0)
    {
        fault("Fopen 2", f->name, h, 0);
        return;
    }
    new_seeds(f, from, to);
    end = to * BLOCK < f->size ? to * BLOCK : f->size;
    if (Fseek(from * BLOCK, (short)h, 0) != from * BLOCK)
        fault("Fseek 0", f->name, 0, from * BLOCK);
    put(f, (short)h, from * BLOCK, end - from * BLOCK);
    Fclose((short)h);
}

static void rename_it(ENTRY *f)
{
    char to[40], *a, *b;
    long r;

    name_it(to);
    /* only within a folder on TOS 1.0x; elsewhere it may also move */
    a = strrchr(f->name, '\\');
    b = strrchr(to, '\\');
    if ((a ? a - f->name : 0) != (b ? b - to : 0) || memcmp(f->name, to, a ? a - f->name : 0))
        if (rnd() & 1)
            return;
    r = Frename(0, full(f->name), full(to));
    if (r)
        fault("Frename", f->name, r, 0);
    else
        strcpy(f->name, to);
}

static void delete(ENTRY *f)
{
    long r = Fdelete(full(f->name));

    if (r)
        fault("Fdelete", f->name, r, 0);
    f->name[0] = 0;
}

static void copy(ENTRY *f, ENTRY *g)
{
    long a, b, n;

    if (!g->name[0])
        name_it(g->name);
    g->size = f->size;
    memcpy(g->seed, f->seed, sizeof(g->seed));
    a = Fopen(full(f->name), 0);
    b = Fcreate(full(g->name), 0);
    if (a < 0 || b < 0)
    {
        fault("copy", g->name, a < 0 ? a : b, 0);
        return;
    }
    while ((n = Fread((short)a, 32768, space)) > 0)
        if (Fwrite((short)b, n, space) != n)
        {
            fault("copy, Fwrite", g->name, 0, n);
            break;
        }
    Fclose((short)a);
    Fclose((short)b);
}

static void folders(void)
{
    static short there;
    char a[40], b[40];
    long r;

    sprintf(a, "W%s\\TEMP", me);
    sprintf(b, "W%s\\TEMP\\MORE", me);
    if (!there)
    {
        r = Dcreate(full(a));
        if (!r)
            r = Dcreate(full(b));
    }
    else
    {
        r = Ddelete(full(a));           /* there is something in it */
        if (!r)
            fault("Ddelete of a full folder", a, r, -36);
        r = Ddelete(full(b));
        if (!r)
            r = Ddelete(full(a));
    }
    if (r)
        fault(there ? "Ddelete" : "Dcreate", a, r, 0);
    else
        there = !there;
}

/* does a folder show what it should? */
static void directory(void)
{
    static const char *const where[] = { "", "A\\", "B\\", "A\\DEEP\\" };
    const char *w = where[rnd() & 3];
    char spec[40];
    short i, want = 0, got = 0, n;
    _DTA d, *old = Fgetdta();
    long r;

    sprintf(spec, "W%s\\%s", me, w);
    n = strlen(spec);
    for (i = 0; i < NFILE; i++)
        if (!strncmp(list[i].name, spec, n) && list[i].name[0] && !strchr(list[i].name + n, '\\'))
            want++;
    strcat(spec, "*.*");
    Fsetdta(&d);
    for (r = Fsfirst(full(spec), 0); !r; r = Fsnext())
    {
        got++;
        for (i = 0; i < NFILE; i++)
            if (list[i].name[0] && !strncmp(list[i].name, spec, n) && !strcmp(list[i].name + n, d.dta_name))
                break;
        if (i == NFILE)
            fault("a file that nobody made", d.dta_name, 0, 0);
        else if (list[i].size != d.dta_size)
            fault("size in the folder", list[i].name, d.dta_size, list[i].size);
    }
    Fsetdta(old);
    if (got != want)
        fault("files in the folder", spec, got, want);
}

static void manifest(void)
{
    char n[40];
    FILE *f;
    short i, k;

    sprintf(n, "%c:\\MAN\\%c%c%s.TXT", base, drive, kind, me);
    f = fopen(n, "w");
    if (!f)
    {
        fault("the list", n, 0, 0);
        return;
    }
    for (i = 0; i < NFILE; i++)
        if (list[i].name[0])
        {
            fprintf(f, "%s %ld", list[i].name, list[i].size);
            for (k = 0; k < blocks(list[i].size); k++)
                fprintf(f, " %u", list[i].seed[k]);
            fprintf(f, "\n");
        }
    fprintf(f, "END\n");
    fclose(f);
}

static void worker(void)
{
    char b[40];
    short i;

    sprintf(b, "W%s", me);
    Dcreate(full(b));
    strcat(b, "\\A");
    Dcreate(full(b));
    strcat(b, "\\DEEP");
    Dcreate(full(b));
    sprintf(b, "W%s\\B", me);
    Dcreate(full(b));
    for (done = 0; done < ops && faults < 12; done++)
    {
        ENTRY *f = any(), *g = NULL;
        short k = below(100);

        for (i = 0; i < NFILE && !g; i++)
            if (!list[i].name[0])
                g = &list[i];
        if (!f || (g && k < 22))
            create(g);
        else if (k < 34)
            append(f);
        else if (k < 46)
            overwrite(f);
        else if (k < 62)
            look(f);
        else if (k < 70)
            rename_it(f);
        else if (k < 82)
            delete(f);
        else if (k < 88)
            create(f);                  /* over the old one */
        else if (k < 92)
        {
            if (g)
                copy(f, g);
        }
        else if (k < 95)
            folders();
        else
            directory();
    }
    for (i = 0; i < NFILE; i++)
        if (list[i].name[0])
            look(&list[i]);
    manifest();
    line("%s %c%s on %c: %ld steps", faults ? "FAIL" : "ok  ", kind, me, drive, done);
}

/* until the disk is full, three times with something deleted in between */
static void filler(void)
{
    short i, round, full_ = 0;

    sprintf((char *)space, "W%s", me);
    Dcreate(full((char *)space));
    for (round = 0; round < 3; round++)
    {
        for (i = 0; i < NFILE; i++)
        {
            ENTRY *f = &list[i];
            long h, size;

            if (f->name[0])
                continue;
            sprintf(f->name, "W%s\\F%d_%d.DAT", me, round, i);
            f->size = NBLOCK * BLOCK - below(5000);
            new_seeds(f, 0, NBLOCK);
            h = Fcreate(full(f->name), 0);
            if (h < 0)
            {
                f->name[0] = 0;
                full_++;
                break;
            }
            if (!put(f, (short)h, 0, f->size))
                full_++;
            size = Fseek(0, (short)h, 2);
            Fclose((short)h);
            f->size = size;             /* as much as went in has to be right */
            look(f);
            if (full_ > round)
                break;
        }
        if (round < 2)
            for (i = round; i < NFILE; i += 2)
                if (list[i].name[0])
                    delete(&list[i]);
    }
    for (i = 0; i < NFILE; i++)
        if (list[i].name[0])
            look(&list[i]);
    manifest();
    line("%s %c%s on %c: full %d times", faults || !full_ ? "FAIL" : "ok  ", kind, me, drive, full_);
}

/* \REF\Rn.DAT, n = 0 to 19, from tools/disk-tests.py: size n * 3001 + 17, the seed of a block 1000 * n + its number */
static void reader(void)
{
    for (done = 0; done < ops; done++)
    {
        ENTRY *f = &list[0];
        short n = below(20), i;

        sprintf(f->name, "REF\\R%d.DAT", n);
        f->size = n * 3001L + 17;
        for (i = 0; i < NBLOCK; i++)
            f->seed[i] = 1000 * n + i;
        look(f);
    }
    line("%s %c%s on %c: %ld files read", faults ? "FAIL" : "ok  ", kind, me, drive, done);
}

static void victim(void)
{
    long n = 0;

    Dcreate(full("VICTIM"));
    for (;;)
    {
        ENTRY *f = &list[0];
        long h;

        sprintf(f->name, "VICTIM\\V%s_%ld.DAT", me, n++ % 5);
        f->size = any_size();
        new_seeds(f, 0, blocks(f->size));
        h = Fcreate(full(f->name), 0);
        if (h < 0)
            continue;
        put(f, (short)h, 0, f->size);
        Fclose((short)h);
        if (rnd() & 1)
            Fdelete(full(f->name));
    }
}

static void clock(void)
{
    for (done = 0; done < ops; done++)
    {
        unsigned short d = (47 + below(20)) << 9 | (1 + below(12)) << 5 | (1 + below(28)), t = below(24) << 11 | below(60) << 5;

        Tsetdate(d);
        Tsettime(t);
        if ((unsigned short)Tgetdate() != d)
            fault("the date", "", (unsigned short)Tgetdate(), d);
        Settime((unsigned long)d << 16 | t);
        Fselect(20, 0L, 0L, 0L);
    }
    line("%s %c%s: the clock was set %ld times", faults ? "FAIL" : "ok  ", kind, me, done * 3);
}

/* ---- the one that starts them ---- */

static long start(char k, char drv, int n, long steps, long seed)
{
    char tail[80];
    long r;

    sprintf(tail + 1, "%c %c %d %ld %ld", k, drv, n, steps, seed);
    tail[0] = strlen(tail + 1);
    r = Pexec(100, self, tail, 0L);
    if (r < 0)
        line("FAIL cannot start %s: %ld", tail + 1, r);
    return r;
}

static void master(void)
{
    char b[100], k, drv;
    FILE *f = fopen(base == 'A' ? "A:\\DISKTEST.INF" : "C:\\DISKTEST.INF", "r");
    long pid[16], victims[4], n, seed, kills = 0;
    short np = 0, nv = 0, round = 0, i;
    int w;

    if (!f)
    {
        line("FAIL no C:\\DISKTEST.INF");
        return;
    }
    line("start");
    if (base == 'C')
        Dcreate("C:\\MAN");
    /* "W E 1 200 77": a line as the arguments; "GO": wait for all of them; "SEQ W E 1 200 77": by itself, without MiNT */
    while (fgets(b, sizeof(b), f))
    {
        if (!strncmp(b, "GO", 2))
        {
            line("round %d: %d programs", ++round, np + nv);
            while (np)
            {
                long r = Pwaitpid(-1, 1, 0L);

                if (r > 0)
                {
                    for (i = 0; i < np; i++)
                        if (pid[i] == r >> 16)
                        {
                            if (r & 0xffff)
                                line("FAIL process %ld ended with %lx", r >> 16, r & 0xffff);
                            pid[i] = pid[--np];
                            break;
                        }
                    continue;
                }
                Fselect(300, 0L, 0L, 0L);
                if (nv && !(Random() & 3))  /* one of them dies while it writes, another one begins */
                {
                    i = (Random() & 0x7fff) % nv;
                    Pkill((short)victims[i], SIGKILL);
                    victims[i] = start('V', 'D', 50 + i, 0, kills++ + 1);
                }
            }
            for (i = 0; i < nv; i++)
                Pkill((short)victims[i], SIGKILL);
            for (; nv; nv--)
                kills++;
            Fselect(1000, 0L, 0L, 0L);
            while (Pwaitpid(-1, 1, 0L) > 0)
                ;
            continue;
        }
        if (!strncmp(b, "SEQ ", 4))
        {
            char tail[80];

            b[strcspn(b, "\r\n")] = 0;
            strcpy(tail + 1, b + 4);
            tail[0] = strlen(tail + 1);
            n = Pexec(0, self, tail, 0L);
            if (n)
                line("FAIL %s: %ld", tail + 1, n);
            continue;
        }
        if (sscanf(b, "%c %c %d %ld %ld", &k, &drv, &w, &n, &seed) != 5)
            continue;
        n = start(k, drv, w, n, seed);
        if (n > 0 && k == 'V' && nv < 4)
            victims[nv++] = n;
        else if (n > 0 && np < 16)
            pid[np++] = n;
    }
    fclose(f);
    if (kills)
        line("ok   %ld programs killed while they wrote", kills);
    Sync();
    Fselect(6000, 0L, 0L, 0L);      /* an ext2 image is written back after 2 s */
    line("DONE");
}

int main(int argc, char **argv)
{
    if (!(Drvmap() & 4))
        base = 'A';
    sprintf(self, "%c:\\DISKTEST.PRG", base);
    if (argc < 6)
    {
        master();
        return 0;
    }
    kind = argv[1][0];
    drive = argv[2][0];
    strcpy(me, argv[3]);
    ops = atol(argv[4]);
    rnd_state = atol(argv[5]) * 7919 + 1;
    next_seed = atoi(argv[3]) * 4001;
    if (kind == 'W')
        worker();
    else if (kind == 'F')
        filler();
    else if (kind == 'R')
        reader();
    else if (kind == 'V')
        victim();
    else if (kind == 'C')
        clock();
    return 0;
}

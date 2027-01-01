/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * uptest.c - is the system up?  tools/installer-tests.py puts it on D: and has it started after an installation.
 *
 * It writes what it finds to D:\UPTEST.TXT.  Under SpriNT it also starts the programs that D:\UPTEST.INF names,
 * one after the other ("C:\SPRINT\APPS\TEXT\TEXT.PRG"), looks whether each one is there, and asks it to end.
 * A line of UPTEST.INF with a ? in front is a drive to try: "?E" has to keep a long name.  With a + it is
 * a package that ends by itself: "+D:\UNIXST.PRG".
 *
 * With a * it is started with its arguments, and nobody waits for it.
 *
 * If the first line is "!D:\SPR10ST.PRG", it only starts that.  (TOS 1.62 crashes when a program with a name of seven
 * letters is started from its #Z line, whichever it is.)
 *
 * The desktop starts it as UPSTART.PRG (a #Z line), which is before the desktop is there itself.
 *
 * Before "SHOT name" goes on, D:\UPTEST.GO has to appear: then there is a picture of the screen.
 */
#include <stdio.h>
#include <string.h>
#include <osbind.h>
#include <mint/mintbind.h>
#include <gem.h>

static short me;
static long mint, sprint, ticks;

static void look(void)
{
    long *c = *(long **)0x5a0;

    ticks = *(volatile long *)0x4ba;
    mint = 0;
    for (; c && *c; c += 2)
    {
        if (*c == 0x4d694e54L)          /* MiNT */
            mint = c[1];
        if (*c == 0x53707254L)          /* SprT */
            sprint = c[1];
    }
}

static long now(void)
{
    Supexec(look);
    return ticks;
}

/* the file is closed each time: then it can be read from outside */
static void line(const char *s)
{
    long h = Fopen("D:\\UPTEST.TXT", 2);

    if (h < 0)
        h = Fcreate("D:\\UPTEST.TXT", 0);
    if (h < 0)
        return;
    Fseek(0, (short)h, 2);
    Fwrite((short)h, strlen(s), s);
    Fwrite((short)h, 2, "\r\n");
    Fclose((short)h);
}

/* waits, and throws messages away */
static void wait(long ms)
{
    short msg[8], d, key;
    long end = now() + ms / 5;

    do
        evnt_multi(MU_TIMER | MU_MESAG, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, msg, 50, &d, &d, &d, &d, &key, &d);
    while (now() < end);
}

static void shot(const char *name)
{
    char t[40];
    long end;

    wait(1500);
    Fdelete("D:\\UPTEST.GO");
    sprintf(t, "SHOT %s", name);
    line(t);
    for (end = now() + 200L * 120; Fsfirst("D:\\UPTEST.GO", 0) && now() < end; )
        wait(100);
    Fdelete("D:\\UPTEST.GO");
}

static short find(const char *name)
{
    char t[10];

    sprintf(t, "%-8.8s", name);
    return appl_find(t);
}

static void there(const char *name)
{
    char t[60];
    long start = now();

    while (find(name) < 0 && now() - start < 200L * 60)
        wait(200);
    sprintf(t, "%s %s is %srunning", find(name) >= 0 ? "ok  " : "FAIL", name, find(name) >= 0 ? "" : "not ");
    line(t);
}

static void program(char *path)
{
    char t[200], name[20], *p = strrchr(path, '\\');
    short id = -1, msg[8];
    long start = now();

    strncpy(name, p ? p + 1 : path, 12);
    name[12] = 0;
    if ((p = strchr(name, '.')) != NULL)
        *p = 0;
    shel_write(1, 1, 1, path, "");
    while ((id = find(name)) < 0 && now() - start < 200L * 60)
        wait(200);
    if (id < 0)
    {
        sprintf(t, "FAIL %s does not start", name);
        line(t);
        return;
    }
    wait(4000);
    shot(name);
    id = find(name);
    if (id < 0)
    {
        sprintf(t, "FAIL %s has ended by itself", name);
        line(t);
        return;
    }
    memset(msg, 0, sizeof(msg));
    msg[0] = 50;                        /* AP_TERM */
    msg[1] = me;
    msg[5] = 50;
    appl_write(id, 16, msg);
    start = now();
    while (find(name) >= 0 && now() - start < 200L * 30)
        wait(200);
    sprintf(t, "%s %s starts%s", find(name) < 0 ? "ok  " : "FAIL", name, find(name) < 0 ? " and ends" : ", but does not end");
    line(t);
}

/* starts a program with arguments, "C:\SPRINT\STREX\RX.PRG D:\SYSTEST.REX", and does not wait for it */
static void started(char *path)
{
    static char tail[130];
    char *p = strchr(path, ' ');

    if (p)
    {
        *p++ = 0;
        strncpy(tail + 1, p, 125);
        tail[0] = (char)strlen(tail + 1);
    }
    shel_write(1, 1, 1, path, tail);
}

static void drive(char c)
{
    char name[60], t[120], back[20] = "";
    long h, n = -1;
    int ok;

    sprintf(name, "%c:\\A long name, Small and Capital.text", c);
    if ((h = Fcreate(name, 0)) >= 0)
    {
        Fwrite((short)h, 5, "hello");
        Fclose((short)h);
        if ((h = Fopen(name, 0)) >= 0)
        {
            n = Fread((short)h, 10, back);
            Fclose((short)h);
        }
    }
    ok = n == 5 && !strncmp(back, "hello", 5);
    if (ok)                             /* and it is called so, not A_LONG_N.TEX */
    {
        char p[4] = { c, ':', '\\', 0 }, e[140];
        long d = Dopendir(p, 0);

        ok = 0;
        while (d > 0 && !Dreaddir(sizeof(e), d, e))
            if (!strcmp(e + 4, name + 3))
                ok = 1;
        if (d > 0)
            Dclosedir(d);
    }
    Fdelete(name);
    sprintf(t, "%s drive %c: keeps a long name", ok ? "ok  " : "FAIL", c);
    line(t);
}

static void processes(void)
{
    char t[600] = "     processes:";
    _DTA d, *old = Fgetdta();
    long r;

    Fsetdta(&d);
    for (r = Fsfirst("U:\\PROC\\*.*", 0x17); !r && strlen(t) < 560; r = Fsnext())
        sprintf(t + strlen(t), " %.14s", d.dta_name);
    Fsetdta(old);
    line(t);
}

/* a package: it asks, and somebody outside answers */
static void package(char *path)
{
    char t[200], *p = strrchr(path, '\\');
    short id = -1;
    long start = now();

    sprintf(t, "%.20s", p ? p + 1 : path);
    if ((p = strchr(t, '.')) != NULL)
        *p = 0;
    shel_write(1, 1, 1, path, "");
    while (find(t) < 0 && now() - start < 200L * 30)
        wait(200);
    id = find(t);
    while (find(t) >= 0 && now() - start < 200L * 1200)
        wait(500);
    strcat(t, id < 0 ? ": does not start" : find(t) >= 0 ? ": does not end" : ": has been here");
    memmove(t + 5, t, strlen(t) + 1);
    memcpy(t, strstr(t + 5, "been") ? "ok   " : "FAIL ", 5);
    line(t);
}

static char inf[2000];

int main(void)
{
    char t[200];
    short work_in[12], w[57], h, x, i;
    long n = 0, map;
    char *p, *e;

    if ((i = (short)Fopen("D:\\UPTEST.INF", 0)) > 0)
    {
        n = Fread(i, sizeof(inf) - 1, inf);
        Fclose(i);
    }
    if (*inf == '!')
    {
        inf[strcspn(inf, "\r\n")] = 0;
        Fdelete("D:\\UPTEST.INF");
        Dsetdrv(3);
        Dsetpath("\\");
        Pexec(0, inf + 1, "", 0);
        return 0;
    }
    me = appl_init();
    if (find("UPSTART") == me)          /* started before the desktop: make room for it, and go on beside it */
    {
        shel_write(1, 1, 1, "D:\\UPTEST.PRG", "");
        appl_exit();
        return 0;
    }
    Fdelete("D:\\UPTEST.TXT");
    now();
    map = Dsetdrv(Dgetdrv());
    sprintf(t, "SYSTEM %s kernel %lx.%02lx, AES %x.%02x, GEMDOS %x.%02x", sprint ? "SpriNT" : mint ? "MiNT" : "TOS", mint >> 8 & 255, mint & 255,
            aes_global[0] >> 8, aes_global[0] & 255, (short)Sversion() & 255, (unsigned short)Sversion() >> 8);
    line(t);
    h = graf_handle(&x, &x, &x, &x);
    for (i = 0; i < 10; i++)
        work_in[i] = 1;
    work_in[10] = 2;
    v_opnvwk(work_in, &h, w);
    if (h)
    {
        x = vq_gdos() ? vst_load_fonts(h, 0) : -1;
        sprintf(t, "SCREEN %d x %d, %d colours; GDOS %s, %d fonts", w[0] + 1, w[1] + 1, w[13], x < 0 ? "no" : "yes", x < 0 ? 0 : x);
        line(t);
        if (x >= 0)
            vst_unload_fonts(h, 0);
        v_clsvwk(h);
    }
    strcpy(t, "DRIVES ");
    for (i = 0; i < 26; i++)
        if (map & (1L << i))
            sprintf(t + strlen(t), "%c", 'A' + i);
    line(t);
    sprintf(t, "MEMORY %ld KB of ST RAM free, %ld KB in one piece", (long)Mxalloc(-1, 0) / 1024, (long)Malloc(-1) / 1024);
    line(t);
    if (n > 0 && sprint)
    {
        there("EMUDESK");
        wait(3000);
        processes();
        there("LAUNCH");
        there("SPRPANEL");
        shot("DESKTOP");
        for (p = inf; *p; p = e)
        {
            e = p + strcspn(p, "\r\n");
            while (*e == '\r' || *e == '\n')
                *e++ = 0;
            if (*p == '?')
                drive(p[1]);
            else if (*p == '*')
                started(p + 1);
            else if (*p == '+')
                package(p + 1);
            else if (*p)
                program(p);
        }
    }
    line("DONE");
    appl_exit();
    return 0;
}

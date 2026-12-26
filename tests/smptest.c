/*
 * smptest.c - programs that compute, on several processors
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * smptest [n]: 1 to n copies of itself at the same time.  Each has to come to
 * the same result.  Then copies that are killed, have alarms and signal handlers,
 * and that crash.  The results are also in SMPTEST.LOG.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>

static FILE *log_file;
static int bad;

static void say(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
    if (log_file)
    {
        va_start(ap, fmt);
        vfprintf(log_file, fmt, ap);
        va_end(ap);
        fflush(log_file);
    }
}

static long hz200(void)
{
    return *(volatile long *)0x4ba;
}

static long now(void)
{
    return Supexec(hz200);
}

/* integers and memory */
static unsigned long work_int(long rounds)
{
    static unsigned long a[4096];
    unsigned long x = 12345, s = 0;
    long i, k;

    for (i = 0; i < 4096; i++)
        a[i] = i * 2654435761UL;
    for (k = 0; k < rounds; k++)
        for (i = 0; i < 4096; i++)
        {
            x = x * 1103515245UL + 12345;
            a[i] ^= x >> (i & 7);
            s += a[(x >> 16) & 4095] / ((x & 255) + 1);
        }
    return s;
}

static unsigned long work_float(long rounds)
{
    double x = 0.5, y = 1.0;
    long k;

    for (k = 0; k < rounds; k++)
    {
        x = x * 1.0000001 + 1.0 / (k + 1.0);
        y = y * 0.999999 + x / (y + 3.0);
    }
    return (unsigned long)(x * 1000000.0) ^ (unsigned long)(y * 1000000.0);
}

/* many system calls between short work */
static unsigned long work_calls(long rounds)
{
    unsigned long s = 0;
    long k;

    for (k = 0; k < rounds; k++)
        s += work_int(1 + (k & 3)) + (Pgetpid() > 0) + (Tgetdate() != 0);
    return s;
}

static volatile int alarms, usr;

static void on_alarm(long sig)
{
    (void)sig;
    alarms++;
}

static void on_usr(long sig)
{
    (void)sig;
    usr++;
}

/* what the copies do; the result is the exit code */
static int child(char what, long rounds)
{
    unsigned long s = 0;
    int i;

    switch (what)
    {
    case 'i':
        s = work_int(rounds);
        break;
    case 'f':
        s = work_float(rounds * 500);
        break;
    case 'c':
        s = work_calls(rounds);
        break;
    case 'k':                                   /* for ever: somebody kills it */
        for (;;)
            work_int(100);
    case 'a':                                   /* alarms while it computes */
        Psignal(SIGALRM, on_alarm);
        for (i = 0; i < 3; i++)
        {
            Talarm(1L);
            while (alarms == i)
                s += work_int(1) & 1;
        }
        return alarms == 3 ? 7 : 1;
    case 'u':                                   /* a signal from somebody else */
        Psignal(SIGUSR1, on_usr);
        while (!usr)
            s += work_int(1) & 1;
        return 9;
    }
    s ^= s >> 16;
    return (int)((s ^ (s >> 8)) & 0x7f);
}

static char me[128];

static long start(char what, long rounds)
{
    char arg[128];

    memset(arg, 0, sizeof(arg));
    sprintf(arg + 1, "-%c %ld", what, rounds);
    arg[0] = (char)strlen(arg + 1);
    return Pexec(100, me, arg, 0L);
}

/* waits for one child; its exit code, or 0x100 + the signal */
static int wait_one(long *pid)
{
    long r = Pwait3(0, 0L);

    *pid = r >> 16;
    r &= 0xffff;
    return (r & 0x7f00) ? 0x100 + (int)((r >> 8) & 0x7f) : (int)(r & 0xff);
}

static int verbose = 1;

static void show_cpus(void)
{
    char buf[400];
    long h = Fopen("U:\\KERN\\cpus", 0), n;

    if (h < 0)
        return;
    n = Fread((short)h, sizeof(buf) - 1, buf);
    buf[n > 0 ? n : 0] = 0;
    Fclose((short)h);
    say("%s", buf);
}

static void together(const char *name, char what, long rounds, int most)
{
    long t, pid, alone = 0;
    int n, i, right = -1, r;

    for (n = 1; n <= most; n++)
    {
        t = now();
        for (i = 0; i < n; i++)
            if (start(what, rounds) < 0)
                break;
        n = i;
        for (i = 0; i < n; i++)
        {
            r = wait_one(&pid);
            if (right < 0)
                right = r;
            if (r != right)
            {
                say("  WRONG: %d, not %d\n", r, right);
                bad++;
            }
        }
        t = now() - t;
        if (n == 1)
            alone = t;
        say("%-10s %d at a time: %5ld ms, %ld.%02ld times as much work\n", name, n, t * 5,
            alone * n / (t ? t : 1), alone * n * 100 / (t ? t : 1) % 100);
        if (verbose)
            show_cpus();
    }
}

static void expect(const char *name, int got, int want)
{
    say("%-30s %s (%x)\n", name, got == want ? "ok" : "WRONG", got);
    if (got != want)
        bad++;
}

int main(int argc, char **argv)
{
    long pid, other, p, t;
    int most = 4, i, n;

    if (argc > 1 && argv[1][0] == '-')
        return child(argv[1][1], argc > 2 ? atol(argv[2]) : 100);
    if (argc > 1)
        most = atoi(argv[1]);
    strcpy(me, "C:\\SMPTEST.TOS");
    log_file = fopen("C:\\SMPTEST.LOG", "w");
    show_cpus();

    together("integers", 'i', 1500, most);
    together("floats", 'f', 1500, most);
    together("calls", 'c', 300, most);

    for (i = 0; i < 10; i++)
    {
        pid = start('k', 0);
        t = now();
        while (now() - t < 5 + 7 * i)
            Fselect(5, 0L, 0L, 0L);
        Pkill((short)pid, i & 1 ? SIGKILL : SIGTERM);
        n = wait_one(&p);
        if (n != 0x100 + (i & 1 ? SIGKILL : SIGTERM))
            break;
    }
    expect("killed 10 times", i, 10);
    for (i = 0; i < 4; i++)
        start('a', 0);
    for (n = i = 0; i < 4; i++)
        n += wait_one(&p);
    expect("4 with 3 alarms each", n, 28);
    pid = start('u', 0);
    Fselect(200, 0L, 0L, 0L);
    Pkill((short)pid, SIGUSR1);
    expect("a signal's handler", wait_one(&p), 9);
    other = start('k', 0);
    pid = start('k', 0);
    Fselect(100, 0L, 0L, 0L);
    Pkill((short)pid, SIGSTOP);
    Fselect(50, 0L, 0L, 0L);
    Pkill((short)pid, SIGCONT);
    Fselect(50, 0L, 0L, 0L);
    Pkill((short)pid, SIGKILL);
    wait_one(&p);
    expect("stopped, continued, killed", p == pid, 1);
    Pkill((short)other, SIGKILL);
    wait_one(&p);
    show_cpus();
    say(bad ? "%d WRONG\n" : "all right\n", bad);
    fclose(log_file);

    return bad != 0;
}

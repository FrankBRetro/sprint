/*
 * thrtest.c - threads of one program
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The results are also in THRTEST.LOG.  Works on an ST, too (n threads: less memory).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include "../include/sprthrd.h"

#define STACK 4096

static FILE *log_file;
static int bad, good;

static void check(int ok, const char *fmt, ...)
{
    char s[160];
    va_list ap;

    va_start(ap, fmt);
    vsprintf(s, fmt, ap);
    va_end(ap);
    printf("%s %s\n", ok ? "ok  " : "FAIL", s);
    fflush(stdout);
    if (log_file)
    {
        fprintf(log_file, "%s %s\r\n", ok ? "ok  " : "FAIL", s);
        fflush(log_file);
    }
    if (ok)
        good++;
    else
        bad++;
}

static long hz200(void)
{
    return *(volatile long *)0x4ba;
}

static long now(void)
{
    return Supexec(hz200);
}

/* ---- one counter, one lock ---- */

static thr_mutex lock;
static long counter;
static volatile long pairs[2];

static long adder(void *arg)
{
    long i, n = (long)arg, twice = 0;

    for (i = 0; i < n; i++)
    {
        thr_lock(&lock);
        if (pairs[0] != pairs[1])
            twice++;
        pairs[0]++;
        counter = counter + 1;
        pairs[1]++;
        thr_unlock(&lock);
    }
    return 1000 + twice;
}

/* ---- a queue ---- */

static thr_sem items, room;
static thr_mutex qlock;
static int queue[4], qin, qout;

static long producer(void *arg)
{
    int i;

    for (i = 1; i <= 200; i++)
    {
        thr_take(&room, THR_FOREVER);
        thr_lock(&qlock);
        queue[qin++ & 3] = i;
        thr_unlock(&qlock);
        thr_post(&items);
    }
    return (long)arg;
}

static long consumer(void *arg)
{
    long sum = 0;
    int i;

    (void)arg;
    for (i = 0; i < 200; i++)
    {
        thr_take(&items, THR_FOREVER);
        thr_lock(&qlock);
        sum += queue[qout++ & 3];
        thr_unlock(&qlock);
        thr_post(&room);
    }
    return sum;
}

/* ---- */

static volatile long flag;
static volatile int stop;
static short opened;

static long opener(void *arg)
{
    opened = Fcreate((char *)arg, 0);
    Fwrite(opened, 5, "hello");
    return Pgetpid();
}

static long sleeper(void *arg)
{
    return spr_wait(&flag, 0, (long)arg);
}

static long napper(void *arg)
{
    Fselect((long)arg, 0, 0, 0);
    return 77;
}

static long looper(void *arg)
{
    volatile long n = 0;

    (void)arg;
    while (!stop)
        n++;
    return n > 0;
}

static double part(int k)
{
    double x = 1.0, s = 0;
    int i;

    for (i = 1; i < 300; i++)
    {
        x = x * 1.0000001 + k;
        s += x / i;
    }
    return s;
}

static long floats(void *arg)
{
    double a = part((int)(long)arg), b;
    int i;

    for (i = 0; i < 4; i++)
        if ((b = part((int)(long)arg)) != a)
            return 0;
    return 1;
}

static long ender(void *arg)
{
    (void)arg;
    Pterm(42);
    return 0;
}

static long crasher(void *arg)
{
    *(volatile long *)0xfff00001L = 1;
    return (long)arg;
}

/* what a child of ours does */
static int child(const char *what)
{
    if (what[0] == 'e' || what[0] == 'c')
    {
        spr_thread(napper, (void *)30000L, 0, STACK, 0);
        spr_thread(looper, 0, 0, STACK, 0);
        spr_thread(what[0] == 'e' ? ender : crasher, 0, 0, STACK, 0);
        for (;;)
            Fselect(1000, 0, 0, 0);
    }
    /* the first one goes, with others at work */
    spr_thread(napper, (void *)30000L, 0, STACK, 0);
    spr_thread(looper, 0, 0, STACK, THREAD_DETACHED);
    return 7;
}

static long run(const char *self, const char *what)
{
    char tail[20];

    tail[0] = strlen(what);
    strcpy(tail + 1, what);
    return Pexec(0, self, tail, 0);
}

int main(int argc, char **argv)
{
    static short tid[64];
    long value, t, sum, free0, r;
    int i, n = 32, ok;

    if (argc > 1)
        return child(argv[1]);
    log_file = fopen("THRTEST.LOG", "wb");
    if (!thr_there())
    {
        check(0, "there are no threads here (%ld)", spr_thread_self());
        return 1;
    }
    check(spr_thread_self() == Pgetpid(), "the first one has the number of the process");

    t = now();
    for (i = 0; i < n; i++)
        tid[i] = spr_thread(adder, (void *)500L, 0, STACK, 0);
    for (i = 0, ok = 1; i < n; i++)
        if (tid[i] <= 0)
            ok = 0;
    check(ok, "%d threads (last: %d)", n, tid[n-1]);
    for (i = 0, sum = 0; i < n; i++)
    {
        value = 0;
        r = spr_thread_join(tid[i], &value, THR_FOREVER);
        if (r || value != 1000)
            sum++;
    }
    check(sum == 0 && counter == 500L * n, "one counter: %ld of %ld, %ld of them wrong, %ld ms", counter, 500L * n, sum, (now() - t) * 5);

    /* the kernel keeps what it needed for 32: the second time costs nothing */
    Fselect(200, 0, 0, 0);
    free0 = Mxalloc(-1L, 3);
    for (i = 0; i < n; i++)
        tid[i] = spr_thread(adder, (void *)5L, 0, STACK, 0);
    for (i = 0; i < n; i++)
        spr_thread_join(tid[i], &value, THR_FOREVER);
    Fselect(200, 0, 0, 0);
    check(Mxalloc(-1L, 3) == free0, "memory after 32 more: %ld, %ld", free0, Mxalloc(-1L, 3));

    room.count = 4;
    tid[0] = spr_thread(producer, (void *)5, 0, STACK, 0);
    tid[1] = spr_thread(consumer, 0, 0, STACK, 0);
    r = spr_thread_join(tid[1], &value, 20000);
    check(r == 0 && value == 20100, "a queue: sum %ld (%ld)", value, r);
    r = spr_thread_join(tid[0], &value, 1000);
    check(r == 0 && value == 5, "its other end: %ld (%ld)", value, r);
    r = spr_thread_join(tid[0], &value, 0);
    check(r < 0, "a thread that has gone: %ld", r);

    tid[0] = spr_thread(opener, "THR.TMP", 0, STACK, 0);
    spr_thread_join(tid[0], &value, THR_FOREVER);
    check(value == Pgetpid(), "Pgetpid() is the same for all: %ld", value);
    check(opened > 0 && Fseek(0, opened, 2) == 5 && Fclose(opened) == 0, "a file that another one has opened (%d)", opened);
    Fdelete("THR.TMP");

    t = now();
    r = spr_wait(&flag, 0, 100);
    t = (now() - t) * 5;
    check(r == THR_ETIMEDOUT && t >= 90 && t < 400, "waiting 100 ms: %ld after %ld ms", r, t);
    check(spr_wait(&flag, 1, 100) == THR_EAGAIN, "something else is there");
    for (i = 0; i < 5; i++)
        tid[i] = spr_thread(sleeper, (void *)5000L, 0, STACK, 0);
    Fselect(100, 0, 0, 0);
    r = spr_wakeup(&flag, 2);
    t = spr_wakeup(&flag, 100);
    check(r == 2 && t == 3, "five wait: %ld and %ld are woken", r, t);
    for (i = 0, sum = 0; i < 5; i++)
    {
        spr_thread_join(tid[i], &value, THR_FOREVER);
        sum += value;
    }
    check(sum == 0, "and know it");

    tid[0] = spr_thread(looper, 0, 0, STACK, 0);
    r = spr_thread_join(tid[0], &value, 0);
    t = spr_thread_join(tid[0], &value, 100);
    stop = 1;
    check(r == THR_EAGAIN && t == THR_ETIMEDOUT && spr_thread_join(tid[0], &value, 5000) == 0 && value == 1, "join: %ld, %ld, and it is preempted", r, t);
    stop = 0;

    for (i = 0; i < 4; i++)
        tid[i] = spr_thread(floats, (void *)(long)i, 0, 8192, 0);
    for (i = 0, sum = 0; i < 4; i++)
    {
        spr_thread_join(tid[i], &value, THR_FOREVER);
        sum += value;
    }
    check(sum == 4, "floating point in four of them");

    tid[0] = spr_thread(napper, (void *)2000L, 0, STACK, 0);
    r = Pfork();
    if (r == 0)
        Pterm(0);
    check(r == -36, "no Pfork() with threads: %ld", r);
    check(Pwait3(1, 0) == -33 || Pwait3(1, 0) <= 0, "Pwait3() does not see them");
    spr_thread_join(tid[0], &value, 5000);

    r = run(argv[0] && argv[0][0] ? argv[0] : "THRTEST.TOS", "e");
    check((r & 0xffff) == 42, "Pterm(42) in a thread: %lx", r);
    r = run(argv[0] && argv[0][0] ? argv[0] : "THRTEST.TOS", "m");
    check((r & 0xffff) == 7, "the first one ends: %lx", r);
    r = run(argv[0] && argv[0][0] ? argv[0] : "THRTEST.TOS", "c");
    check((r & 0xffff) != 0 && r > 0, "a crash in a thread: %lx", r);

    Fselect(300, 0, 0, 0);
    r = Mxalloc(-1L, 3);
    check(r >= free0 - 20000, "memory: %ld before, %ld after", free0, r);
    printf("DONE pass=%d fail=%d\n", good, bad);
    if (log_file)
    {
        fprintf(log_file, "DONE pass=%d fail=%d\r\n", good, bad);
        fclose(log_file);
    }
    return bad != 0;
}

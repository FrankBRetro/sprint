/*
 * thraes.c - threads that send messages to the first one, which waits in evnt_multi()
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include "../include/sprthrd.h"

#define MU_MESAG 0x10
#define MU_TIMER 0x20

void thr_aes(void *pb);

static short control[5], global[16], in[16], out[8];
static const void *addr[4];
static void *ao[2];
static void *const pb[6] = { control, global, in, out, addr, ao };

/* only for the first thread */
static short aes(short op, short nin, short nout, short naddr)
{
    control[0] = op;
    control[1] = nin;
    control[2] = nout;
    control[3] = naddr;
    control[4] = 0;
    thr_aes((void *)pb);
    return out[0];
}

static short me;
static thr_mutex m;

static long worker(void *arg)
{
    short msg[8];
    int i;

    for (i = 0; i < 20; i++)
    {
        Fselect(20, 0, 0, 0);
        msg[0] = 0x7001;
        msg[1] = Pgetpid();
        msg[2] = 0;
        msg[3] = (long)arg;
        msg[4] = i;
        thr_lock(&m);
        thr_unlock(&m);
        if (!thr_message(me, msg))
            return -1;
    }
    return 0;
}

int main(void)
{
    FILE *f = fopen("THRAES.LOG", "wb");
    short msg[8], ev;
    short next[8] = { 0 };
    int got = 0, wrong = 0, late = 0, i;
    long tid[8], v, bad = 0;

    me = aes(10, 0, 1, 0);
    for (i = 0; i < 8; i++)
        tid[i] = spr_thread(worker, (void *)(long)i, 0, 4096, 0);
    while (got < 160 && late < 3)
    {
        in[0] = MU_MESAG | MU_TIMER;
        in[14] = 3000;
        in[15] = 0;
        addr[0] = msg;
        ev = aes(25, 16, 7, 1);
        if (ev & MU_MESAG)
        {
            if (msg[0] != 0x7001)
                continue;
            got++;
            if (msg[3] < 0 || msg[3] > 7 || msg[4] != next[msg[3]]++)
                wrong++;
        }
        else
            late++;
    }
    for (i = 0; i < 8; i++)
    {
        v = 1;
        spr_thread_join(tid[i], &v, 3000);
        bad += v != 0;
    }
    if (f)
    {
        fprintf(f, "%s app %d: %d of 160 messages, %d wrong, %d late, %ld threads failed\r\n",
            got == 160 && !wrong && !late && !bad ? "ok  " : "FAIL", me, got, wrong, late, bad);
        fclose(f);
    }
    aes(19, 0, 1, 0);
    return 0;
}

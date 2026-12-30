/*
 * worker.c - a GEM program that computes in a thread, so that its window always answers
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen
 * SPDX-License-Identifier: MIT
 *
 * It counts prime numbers.  The first thread has the window, the menu bar and the events, and sleeps
 * nearly all the time.  The other one has the work, in the class Low: whoever else wants
 * the processor gets it first.  Ten times a second it sends word, and only the number is drawn.
 *
 *   m68k-atari-mint-gcc -O2 -o WORKER.PRG worker.c sprthrd.c sprthrd.S -lgem
 */
#include <stdio.h>
#include <string.h>
#include <gem.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include "sprthrd.h"

#define NEWS 0x4e57                             /* our own message */

static volatile long found, last, news, leave;  /* only the worker writes the first two */
static short win, vh, id, char_h;

static long ticks(void)
{
    return *(volatile long *)0x4ba;             /* 200 a second */
}

static long work(void *arg)
{
    short msg[8] = { NEWS, 0, 0, 0, 0, 0, 0, 0 };
    long n, d, next = 0;

    (void)arg;
    for (n = 2; !leave; n++)
    {
        for (d = 2; d * d <= n && n % d; d++)
            ;
        if (d * d > n)
        {
            last = n;
            found++;
        }
        if (!news && Supexec(ticks) - next > 20)        /* the last one has been read: never more than one waits */
        {
            next = Supexec(ticks);
            news = 1;
            thr_message(id, msg);
        }
    }
    return 0;
}

static void draw(const GRECT *part)             /* only what has changed, and only where one can see it */
{
    GRECT r, w;
    char s[60];

    wind_get(win, WF_WORKXYWH, &w.g_x, &w.g_y, &w.g_w, &w.g_h);
    sprintf(s, " %ld primes, the last one %ld     ", found, last);
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, 0);
    wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w && r.g_h)
    {
        if (rc_intersect(part ? part : &w, &r))
        {
            short c[4] = { r.g_x, r.g_y, r.g_x + r.g_w - 1, r.g_y + r.g_h - 1 };

            vs_clip(vh, 1, c);
            if (part)                           /* WM_REDRAW: the background, too */
                vr_recfl(vh, c);
            v_gtext(vh, w.g_x, w.g_y + 2 * char_h, s);
        }
        wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    graf_mouse(M_ON, 0);
    wind_update(END_UPDATE);
}

int main(void)
{
    static short in[11] = { 1, 1, 1, 1, 1, 1, 1, 0, 1, 0, 2 };
    short out[57], msg[8], n;
    GRECT d, o;
    long tid;

    id = appl_init();
    if (!thr_there())
    {
        form_alert(1, "[1][This needs SpriNT.][ OK ]");
        appl_exit();
        return 1;
    }
    shel_write(9, 1, 0, "", "");                /* we understand AP_TERM */
    vh = graf_handle(&n, &char_h, &n, &n);
    v_opnvwk(in, &vh, out);
    vsf_interior(vh, 0);
    vst_alignment(vh, 0, 3, &n, &n);           /* y is the bottom of the letters */
    graf_mouse(ARROW, 0);
    wind_get(0, WF_WORKXYWH, &d.g_x, &d.g_y, &d.g_w, &d.g_h);
    wind_calc(WC_BORDER, NAME | CLOSER | MOVER, d.g_x + 40, d.g_y + 40, 46 * 8, 3 * char_h, &o.g_x, &o.g_y, &o.g_w, &o.g_h);
    win = wind_create(NAME | CLOSER | MOVER, o.g_x, o.g_y, o.g_w, o.g_h);
    wind_set_str(win, WF_NAME, "Worker");
    wind_open(win, o.g_x, o.g_y, o.g_w, o.g_h);

    tid = spr_thread(work, 0, 0, 4096, 0);
    if (tid > 0)
        Prenice((short)tid, 20);                /* Low */
    for (;;)
    {
        evnt_mesag(msg);                        /* sleeps: no timer, no asking around */
        if (msg[0] == NEWS)
        {
            news = 0;
            draw(0);
        }
        else if (msg[0] == WM_REDRAW)
            draw((GRECT *)&msg[4]);
        else if (msg[0] == WM_TOPPED)
            wind_set(win, WF_TOP, 0, 0, 0, 0);
        else if (msg[0] == WM_MOVED)
            wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
        else if (msg[0] == WM_CLOSED || msg[0] == AP_TERM)
            break;
    }
    leave = 1;
    if (tid > 0)
        spr_thread_join((short)tid, 0, THR_FOREVER);
    wind_close(win);
    wind_delete(win);
    v_clsvwk(vh);
    appl_exit();
    return 0;
}

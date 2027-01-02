/*
 * lines.c - LINES.PRG: a demo for any Atari: lines that move in a window
 *
 * All of it goes through the VDI, so it runs on an ST in any resolution, on a Falcon and on
 * SpriNTtoMac.  The first line of the bundle draws, the last one wipes itself out.
 *
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 */
#include <gem.h>
#include <osbind.h>
#include <stdlib.h>
#include <string.h>

#define KIND    (NAME | CLOSER | FULLER | MOVER | SIZER)
#define MOST    40                      /* lines in a bundle */
#define BUNDLES 2

static short vh, win = -1, colours;
static GRECT work, before;
static short line[BUNDLES][MOST][4];
static short speed[BUNDLES][4], length = 24, at, full;


#ifndef SPRINT64                        /* (a native program for SpriNTtoMac has one) */
static long hz200(void)
{
    return *(volatile long *)0x4ba;
}
#endif


static void begin(void)
{
    short b, i;

    wind_get(win, WF_WORKXYWH, &work.g_x, &work.g_y, &work.g_w, &work.g_h);
    memset(line, 0, sizeof(line));
    for (b = 0; b < BUNDLES; b++)
        for (i = 0; i < 4; i++)
        {
            line[b][0][i] = 1 + rand() % ((i & 1 ? work.g_h : work.g_w) - 2);
            speed[b][i] = (2 + rand() % 4) * (rand() & 1 ? 1 : -1);
        }
    at = 0;
}


/* one line, in all parts of the window that are seen */
static void draw(const short *l, short colour)
{
    short pxy[4], clip[4];
    GRECT r;

    if (!l[0] && !l[1] && !l[2] && !l[3])
        return;
    vsl_color(vh, colour);
    pxy[0] = work.g_x + l[0];
    pxy[1] = work.g_y + l[1];
    pxy[2] = work.g_x + l[2];
    pxy[3] = work.g_y + l[3];
    wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w && r.g_h)
    {
        if (rc_intersect(&work, &r))
        {
            clip[0] = r.g_x;
            clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1;
            clip[3] = r.g_y + r.g_h - 1;
            vs_clip(vh, 1, clip);
            v_pline(vh, 2, pxy);
        }
        wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
}


static void step(void)
{
    static short turn;
    short b, i, next = (at + 1) % length, size;

    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    for (b = 0; b < BUNDLES; b++)
    {
        draw(line[b][next], 1);         /* the oldest one goes */
        for (i = 0; i < 4; i++)
        {
            size = i & 1 ? work.g_h : work.g_w;
            line[b][next][i] = line[b][at][i] + speed[b][i];
            if ((line[b][next][i] < 1) || (line[b][next][i] > size - 2))
            {
                speed[b][i] = -speed[b][i];
                line[b][next][i] = line[b][next][i] < 1 ? 1 : size - 2;
            }
        }
        draw(line[b][next], colours > 2 ? 2 + (turn / 24 + b * 3) % (colours - 2) : 0);
    }
    turn++;
    at = next;
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


/* the ground is black, and all lines again */
static void redraw(const short *area)
{
    short clip[4], b, i;
    GRECT r, a;

    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    vsf_color(vh, 1);
    wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w && r.g_h)
    {
        memcpy(&a, area, sizeof(a));
        if (rc_intersect(&work, &r) && rc_intersect(&a, &r))
        {
            clip[0] = r.g_x;
            clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1;
            clip[3] = r.g_y + r.g_h - 1;
            vs_clip(vh, 1, clip);
            vr_recfl(vh, clip);
        }
        wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    for (b = 0; b < BUNDLES; b++)
        for (i = 0; i < length; i++)
            draw(line[b][i], colours > 2 ? 2 + b * 3 % (colours - 2) : 0);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


int main(void)
{
    static short work_in[11] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 };
    short out[57], msg[8], ev, d, key, i, go = 1;
    GRECT desk;
    long t;

    if (appl_init() < 0)
        return 1;
    vh = graf_handle(&d, &d, &d, &d);
    v_opnvwk(work_in, &vh, out);
    if (!vh)
    {
        appl_exit();
        return 1;
    }
    colours = out[13] > 16 ? 16 : out[13];
    if (aes_global[0] >= 0x0400)
        shel_write(9, 1, 0, NULL, NULL);
    srand((unsigned)Supexec(hz200));
    vsf_interior(vh, FIS_SOLID);
    vswr_mode(vh, MD_REPLACE);

    wind_get(0, WF_WORKXYWH, &desk.g_x, &desk.g_y, &desk.g_w, &desk.g_h);
    win = wind_create(KIND, desk.g_x, desk.g_y, desk.g_w, desk.g_h);
    if (win > 0)
    {
        wind_set_str(win, WF_NAME, "Lines");
        wind_open(win, desk.g_x + desk.g_w / 5, desk.g_y + desk.g_h / 6, desk.g_w / 2, desk.g_h * 3 / 5);
        begin();
    }
    graf_mouse(ARROW, NULL);

    while (go && (win > 0))
    {
        t = Supexec(hz200);
        ev = evnt_multi(MU_MESAG | MU_KEYBD | MU_TIMER, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, 10L, &d, &d, &d, &d, &key, &d);
        if (ev & MU_MESAG)
        {
            switch (msg[0])
            {
            case WM_REDRAW:
                redraw(&msg[4]);
                break;
            case WM_TOPPED:
                wind_set(win, WF_TOP, 0, 0, 0, 0);
                break;
            case WM_FULLED:
                if (!full)
                {
                    wind_get(win, WF_CURRXYWH, &before.g_x, &before.g_y, &before.g_w, &before.g_h);
                    memcpy(&msg[4], &desk, sizeof(desk));
                }
                else
                    memcpy(&msg[4], &before, sizeof(before));
                full = !full;
                wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
                begin();
                break;
            case WM_SIZED:
                full = 0;
                msg[6] = msg[6] < 100 ? 100 : msg[6];
                msg[7] = msg[7] < 60 ? 60 : msg[7];
                wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
                begin();
                break;
            case WM_MOVED:
                wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
                wind_get(win, WF_WORKXYWH, &work.g_x, &work.g_y, &work.g_w, &work.g_h);
                break;
            case WM_CLOSED:
            case AP_TERM:
                go = 0;
                break;
            }
        }
        if (go && (ev & MU_KEYBD))
        {
            i = key & 0xff;
            if ((i == 'q') || (i == 'Q') || (i == 17) || (i == 27))
                go = 0;
        }
        if (go && (ev & MU_TIMER))
        {
            step();
            /* on a fast machine: not more than 60 times a second */
            while (Supexec(hz200) - t < 3)
                evnt_timer(5);
        }
    }

    if (win > 0)
    {
        wind_close(win);
        wind_delete(win);
    }
    v_clsvwk(vh);
    appl_exit();

    return 0;
}

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * pulse.c - PULSE.APP: how busy each processor is, live.  In the manner of the program
 * with this name in BeOS: a bar of 20 lights for each of them, and a button that
 * switches it off and on.  For SpriNTtoMac: a screen with 16 or 32 bits a pixel.
 */
#include "draw.h"

#define LIGHTS      20
#define LIGHT_W     8                   /* with the gap */
#define BAR_H       17
#define ROW_H       (BAR_H + 5)
#define MARGIN      8
#define CHIP        84                  /* the processor on the left */
#define BUTTON      BAR_H
#define BAR_X       (MARGIN + CHIP + 10 + BUTTON + 6)
#define BAR_W       (LIGHTS * LIGHT_W + 3)
#define WIDTH       (BAR_X + BAR_W + MARGIN)
#define TICK        33L                 /* ms: 30 times a second */

#define GREY        0x00d8d8d8UL
#define LIGHT       0x00ffffffUL
#define DARK        0x00909090UL
#define NIGHT       0x00202020UL

#define WF_TAB      0x5755              /* our AES: a title only as wide as it has to be */

static PIC pic;
static WORD vh, planes, win = -1;
static WORD cpus, height;
static GRECT work;


/* the picture of light number i, that is on: from blue over green to bright, red at the end */
static ULONG glow(WORD i)
{
    ULONG r = 50, g = 150 + i * 5, b = 70;

    if (i >= LIGHTS - 3)
    {
        r = 230;
        g = 90;
    }
    else if (i >= LIGHTS - 7)
    {
        r = 220;
        g = 200;
        b = 40;
    }

    return (r << 16) | (g << 8) | b;
}


static WORD row(WORD n)
{
    return MARGIN + n * ROW_H + (cpus * ROW_H < CHIP ? (CHIP - cpus * ROW_H) / 2 : 0);
}


static void draw_bar(WORD n, WORD busy, WORD on)
{
    WORD i, x, lit = min((busy + 25) / 50, LIGHTS);

    pic_box(&pic, BAR_X, row(n), BAR_W, BAR_H, NIGHT);
    pic_frame(&pic, BAR_X, row(n), BAR_W, BAR_H, DARK, LIGHT);
    for (i = 0; i < LIGHTS; i++)
    {
        x = BAR_X + 2 + i * LIGHT_W;
        pic_box(&pic, x, row(n) + 2, LIGHT_W - 1, BAR_H - 4, !on ? 0x00303030UL : i < lit ? glow(i) : 0x00383c38UL);
        if (on && (i < lit))            /* it stands out a little */
            pic_box(&pic, x, row(n) + 2, LIGHT_W - 1, 2, glow(i) + 0x00182018UL);
    }
}


static void draw_button(WORD n, WORD on)
{
    WORD x = BAR_X - 6 - BUTTON, y = row(n);

    pic_box(&pic, x, y, BUTTON, BUTTON, on ? 0x0038b048UL : 0x00a0a0a0UL);
    if (on)
        pic_frame(&pic, x, y, BUTTON, BUTTON, 0x00a0f0a8UL, 0x00186020UL);
    else
        pic_frame(&pic, x, y, BUTTON, BUTTON, 0x00686868UL, 0x00d0d0d0UL);
}


static void draw_chip(void)
{
    WORD y = MARGIN + max(0, (cpus * ROW_H - CHIP) / 2), x = MARGIN, i;

    for (i = 0; i < 9; i++)             /* its feet */
    {
        pic_box(&pic, x + 8 + i * 8, y, 4, CHIP, 0x00b8a860UL);
        pic_box(&pic, x, y + 8 + i * 8, CHIP, 4, 0x00b8a860UL);
    }
    pic_box(&pic, x + 4, y + 4, CHIP - 8, CHIP - 8, 0x00282830UL);
    pic_frame(&pic, x + 4, y + 4, CHIP - 8, CHIP - 8, 0x00686870UL, 0x00101010UL);
    pic_box(&pic, x + 10, y + 10, 5, 5, 0x00505058UL);
}


/* a bit for each processor that is on */
static ULONG which_on(void)
{
    long on = gemdos(0x1f6, SET_CPU, -1);

    if (on < 0)                         /* an older kernel: the first ones */
        on = (1L << spr_setting(SET_CPUS, -1)) - 1;
    return on;
}


static void draw_all(ULONG used)
{
    WORD i;

    pic_box(&pic, 0, 0, pic.w, pic.h, GREY);
    draw_chip();
    for (i = 0; i < cpus; i++)
    {
        draw_button(i, ((used >> i) & 1));
        draw_bar(i, 0, ((used >> i) & 1));
    }
}


/* the text comes from the VDI, on top of the picture */
static void draw_text(ULONG used)
{
    char s[8];
    WORD i, x, y, h;

    h = vd_font(vh, 13);
    x = work.g_x + MARGIN + CHIP / 2;
    y = work.g_y + MARGIN + max(0, (cpus * ROW_H - CHIP) / 2) + CHIP / 2;
    vd_text(vh, x - vd_width(vh, "68030") / 2, y - h + 2, 16, "68030");
    h = vd_font(vh, 6);
    vd_text(vh, x - vd_width(vh, "SpriNT") / 2, y + 6, 17, "SpriNT");
    for (i = 0; i < cpus; i++)
    {
        num(s, i + 1);
        vd_text(vh, work.g_x + BAR_X - 6 - BUTTON + (BUTTON - vd_width(vh, s)) / 2 + 1,
                work.g_y + row(i) + (BUTTON - h) / 2, ((used >> i) & 1) ? 16 : 18, s);
    }
}


/* what of the window is to be drawn: 'part' of the picture */
static void show(const GRECT *part, ULONG used, WORD text)
{
    GRECT r, box;

    wind_update(BEG_UPDATE);
    if (!(text & 2))
        graf_mouse(M_OFF, NULL);
    wind_get(win, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        box.g_x = work.g_x + part->g_x;
        box.g_y = work.g_y + part->g_y;
        box.g_w = part->g_w;
        box.g_h = part->g_h;
        if (rc_intersect(&r, &box))
        {
            vd_clip(vh, &box);
            r.g_x = box.g_x - work.g_x;
            r.g_y = box.g_y - work.g_y;
            r.g_w = box.g_w;
            r.g_h = box.g_h;
            pic_show(vh, &pic, &r, box.g_x, box.g_y, planes);
            if (text)
                draw_text(used);
        }
        wind_get(win, WF_NEXTXYWH, &r);
    }
    if (!(text & 2))
        graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


void gem_main(void)
{
    static BUSY busy[MOST_CPUS];
    static WORD shown[MOST_CPUS];
    static const WORD all = NAME | CLOSER | MOVER;
    GRECT desk, r, whole, part;
    ULONG used, now;
    WORD msg[8], ev, key, clicks, i, lights, was = 0;
    MRETS m;

    appl_init();
    knows_term();
    cpus = cpu_busy(busy);
    vh = v_open();
    planes = v_planes(vh);
    if ((cpus < 1) || (planes < 16))
    {
        form_alert(1, "[1][Pulse needs SpriNTtoMac, and a|workspace with 65,536 colours|or more.][ OK ]");
        v_close(vh);
        appl_exit();
        return;
    }
    vd_colour(vh, 16, LIGHT);
    vd_colour(vh, 17, 0x00a0a0b0UL);
    vd_colour(vh, 18, 0x00606060UL);
    height = max(cpus * ROW_H - 5, CHIP) + 2 * MARGIN;
    if (!pic_new(&pic, WIDTH, height))
    {
        appl_exit();
        return;
    }
    used = which_on();
    draw_all(used);

    wind_get(0, WF_WORKXYWH, &desk);
    r.g_x = desk.g_x;
    r.g_y = desk.g_y;
    r.g_w = WIDTH;
    r.g_h = height;
    wind_calc(0, all, &r, &part);
    part.g_x = desk.g_x;                /* in the bottom left corner */
    part.g_y = desk.g_y + desk.g_h - part.g_h;
    win = wind_create(all, &part);
    if (win > 0)
    {
        wind_name(win, "Pulse");
        wind_set(win, WF_TAB, 3, 0x01ff, 0xcb00, 0);
        wind_open(win, &part);
        wind_get(win, WF_WORKXYWH, &work);
    }
    graf_mouse(0, NULL);
    whole.g_x = whole.g_y = 0;
    whole.g_w = WIDTH;
    whole.g_h = height;

    while (win > 0)
    {
        ev = evnt_multi(MU_MESAG | MU_TIMER | MU_BUTTON, 1, NULL, NULL, msg, TICK, &m, &key, &clicks);
        if (ev & MU_MESAG)
        {
            if ((msg[0] == WM_CLOSED) || (msg[0] == AP_TERM))
                break;
            switch (msg[0])
            {
            case WM_REDRAW:
                show(&whole, used, 1);
                break;
            case WM_TOPPED:
                wind_set(win, WF_TOP, 0, 0, 0, 0);
                break;
            case WM_MOVED:
                wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
                wind_get(win, WF_WORKXYWH, &work);
                break;
            }
        }

        now = which_on();
        if ((ev & MU_BUTTON) && !was)   /* a quick click may be over by now */
        {
            /* the first one stays on: it runs the kernel */
            for (i = 1; i < cpus; i++)
                if ((m.x >= work.g_x + BAR_X - 6 - BUTTON) && (m.x < work.g_x + BAR_X - 6)
                 && (m.y >= work.g_y + row(i)) && (m.y < work.g_y + row(i) + BUTTON))
                {
                    gemdos(0x1f6, SET_CPU, (WORD)((i + 1) | (((now >> i) & 1) ? CPU_OFF : 0)));
                    now = which_on();
                }
        }
        was = m.buttons & 1;
        cpu_busy(busy);
        if (now != used)
        {
            used = now;
            draw_all(used);
            memset(shown, 0, sizeof(shown));
            show(&whole, used, 1);
        }
        for (i = 0; i < cpus; i++)
        {
            lights = min((busy[i].user + busy[i].sys + 25) / 50, LIGHTS);
            if (lights == shown[i])
                continue;
            shown[i] = lights;
            draw_bar(i, busy[i].user + busy[i].sys, ((used >> i) & 1));
            part.g_x = BAR_X;
            part.g_y = row(i);
            part.g_w = BAR_W;
            part.g_h = BAR_H;
            show(&part, used, 0);
        }
    }

    if (win > 0)
    {
        wind_close(win);
        wind_delete(win);
    }
    v_close(vh);
    appl_exit();
}

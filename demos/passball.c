/*
 * passball.c - PASSBALL.APP: two programs that pass a ball to each other
 *
 * It starts itself a second time: two processes, each with a window of its own and memory that the
 * other one cannot see.  The ball is only in one of them.  When it flies out on the side where the
 * other window is, a message goes there: where it is, how fast and in which direction.  From then on
 * it is the other's ball, and he draws it where that path leads into his window.
 *
 * Now and then a window goes to another place and tells the other one; the user can move them, too.
 * The one without the ball waits for a message and takes no time at all.
 *
 * It needs an AES on which several programs run: SpriNT, MultiTOS, MagiC.
 *
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 */
#include <gem.h>
#include <osbind.h>
#include <mint/mintbind.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define KIND        (NAME | INFO | CLOSER | MOVER | SIZER)

/* what they tell each other: messages of the AES, 8 words.  0 type, 1 from whom, 2 no more than these */
#define MSG_PLACE   0x5042              /* 3-6 the inside of my window, 7 my process */
#define MSG_BALL    0x5043              /* 3, 4 where it is on the screen, 5, 6 how fast, 7 how often it has gone over */
#define MSG_BYE     0x5044

#define PART        64                  /* speeds are 64ths of a dot in a tick of 5 ms */
#define FEW         4                   /* bounces, and then it is sent on its way */
#define STAY        3                   /* a window has had it so often: it goes somewhere else */
#define MARGIN      8                   /* white around the ball, which wipes out where it was */
#define MOST_W      48
#define MOST_H      48

static short ap_id, vh, win = -1, colours, partner = -1, its_pid;
static GRECT desk, work, there;         /* there: the inside of the other window */
static short wide, high;                /* the ball */
static short ball, leaving, bounces, passes, had, spot;
static long x, y;                       /* its middle, on the screen, in parts */
static short vx, vy;
static long last;
static unsigned short shape[MOST_H][MOST_W / 16];
static MFDB picture, screen;
static char title[40], info[60];


#ifndef SPRINT64                        /* (a native program for SpriNTtoMac has one) */
static long hz200(void)
{
    return *(volatile long *)0x4ba;
}
#endif


/* round on screens whose dots are not square, too, and with a light on it */
static void make_ball(const short *out)
{
    short i, k, w, h;
    long rx, ry;

    wide = desk.g_w >= 1000 ? 28 : 20;
    high = (short)((long)wide * out[3] / out[4]);
    if (high < 8)
        high = 8;
    if (high > MOST_H - 2 * MARGIN)
        high = MOST_H - 2 * MARGIN;
    w = wide + 2 * MARGIN;
    h = high + 2 * MARGIN;
    rx = wide;
    ry = high;
    for (k = 0; k < h; k++)
        for (i = 0; i < w; i++)
        {
            long dx = 2 * i + 1 - w, dy = 2 * k + 1 - h, lx = 2 * dx + rx * 7 / 10, ly = 2 * dy + ry * 7 / 10;

            if (dx * dx * ry * ry + dy * dy * rx * rx > rx * rx * ry * ry)
                continue;
            if (lx * lx * ry * ry + ly * ly * rx * rx < rx * rx * ry * ry / 9)
                continue;
            shape[k][i >> 4] |= 0x8000 >> (i & 15);
        }
#ifdef SPRINT64
    for (k = 0; k < h; k++)             /* a bitmap has the highest byte first */
        for (i = 0; i < MOST_W / 16; i++)
            shape[k][i] = __builtin_bswap16(shape[k][i]);
#endif
    picture.fd_addr = shape;
    picture.fd_w = MOST_W;
    picture.fd_h = h;
    picture.fd_wdwidth = MOST_W / 16;
    picture.fd_nplanes = 1;
}


static int cut(const GRECT *a, GRECT *b)
{
    short x1 = a->g_x > b->g_x ? a->g_x : b->g_x, y1 = a->g_y > b->g_y ? a->g_y : b->g_y;
    short x2 = a->g_x + a->g_w < b->g_x + b->g_w ? a->g_x + a->g_w : b->g_x + b->g_w;
    short y2 = a->g_y + a->g_h < b->g_y + b->g_h ? a->g_y + a->g_h : b->g_y + b->g_h;

    b->g_x = x1;
    b->g_y = y1;
    b->g_w = x2 - x1;
    b->g_h = y2 - y1;
    return x2 > x1 && y2 > y1;
}


/* the paper and the ball in all parts of the window that are seen; area: only there.  paper 0: only the ball,
 * whose white margin wipes out where it was a moment ago: nothing flickers */
static void draw(const GRECT *area, int paper)
{
    static short pens[2] = { 1, 0 };
    GRECT r, all;
    short p[8];

    wind_get_grect(0, WF_WORKXYWH, &all);
    wind_get_grect(win, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        if (cut(&all, &r) && cut(&work, &r) && (!area || cut(area, &r)))
        {
            p[0] = r.g_x;
            p[1] = r.g_y;
            p[2] = r.g_x + r.g_w - 1;
            p[3] = r.g_y + r.g_h - 1;
            vs_clip(vh, 1, p);
            if (paper)
                vr_recfl(vh, p);
            if (ball)
            {
                p[0] = p[1] = 0;
                p[2] = wide + 2 * MARGIN - 1;
                p[3] = high + 2 * MARGIN - 1;
                p[4] = (short)(x / PART) - wide / 2 - MARGIN;
                p[5] = (short)(y / PART) - high / 2 - MARGIN;
                p[6] = p[4] + p[2];
                p[7] = p[5] + p[3];
                pens[0] = colours > 2 ? 2 : 1;
                vrt_cpyfm(vh, MD_REPLACE, p, &picture, &screen, pens);
            }
        }
        wind_get_grect(win, WF_NEXTXYWH, &r);
    }
    vs_clip(vh, 0, p);
}


static void redraw(const GRECT *area)
{
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    draw(area, 1);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


static void say(void)
{
    if (ball)
        sprintf(info, " My ball: pass %d", passes);
    else if (partner < 0)
        strcpy(info, " Waiting for the other");
    else
        sprintf(info, " Process %d has it", its_pid);
    wind_set_str(win, WF_INFO, info);
}


static void tell(short type, short a, short b, short c, short d, short e)
{
    short msg[8];

    msg[0] = type;
    msg[1] = ap_id;
    msg[2] = 0;
    msg[3] = a;
    msg[4] = b;
    msg[5] = c;
    msg[6] = d;
    msg[7] = e;
    if (partner >= 0)
        appl_write(partner, 16, msg);
}


static void tell_place(void)
{
    wind_get_grect(win, WF_WORKXYWH, &work);
    tell(MSG_PLACE, work.g_x, work.g_y, work.g_w, work.g_h, Pgetpid());
}


/* does this path lead into the other window?  Its middle, and not only a corner of the ball */
static int leads_there(long px, long py)
{
    long l = (long)(there.g_x + wide / 2) * PART, r = (long)(there.g_x + there.g_w - wide / 2) * PART;
    long t = (long)(there.g_y + high / 2) * PART, b = (long)(there.g_y + there.g_h - high / 2) * PART;
    int n;

    if (partner < 0 || !there.g_w)
        return 0;
    for (n = 0; n < 400; n++)           /* 4 ticks at a time, until it is out of the desktop */
    {
        px += vx * 4;
        py += vy * 4;
        if (px >= l && px < r && py >= t && py < b)
            return 1;
        if ((px < (long)desk.g_x * PART && vx < 0) || (px > (long)(desk.g_x + desk.g_w) * PART && vx > 0)
            || (py < (long)desk.g_y * PART && vy < 0) || (py > (long)(desk.g_y + desk.g_h) * PART && vy > 0))
            break;
    }
    return 0;
}


/* off it goes, to somewhere in the other window */
static void aim(void)
{
    long dx, dy, ax, ay, most, fast = desk.g_w / 5;

    if (partner < 0 || !there.g_w)
        return;
    dx = there.g_x + there.g_w / 4 + rand() % (there.g_w / 2 + 1) - x / PART;
    dy = there.g_y + there.g_h / 4 + rand() % (there.g_h / 2 + 1) - y / PART;
    ax = labs(dx);
    ay = labs(dy) * desk.g_w / desk.g_h * 5 / 8;    /* as fast to the eye */
    most = ax > ay ? ax : ay;
    if (!most)
        return;
    fast = fast > 6 * PART ? 6 * PART : fast;
    vx = (short)(dx * fast / most);
    vy = (short)(dy * fast / most);
}


/* everybody has the same places, and takes the next one that is free */
static void go_elsewhere(void)
{
    static const short place[][2] = { { 0, 0 }, { 100, 0 }, { 100, 100 }, { 0, 100 }, { 50, 100 }, { 100, 50 }, { 50, 0 }, { 0, 50 } };
    GRECT o, n;
    short i;

    wind_get_grect(win, WF_CURRXYWH, &o);
    for (i = 0; i < 8; i++)
    {
        spot = (spot + 3) & 7;
        n = o;
        n.g_x = desk.g_x + (short)((long)(desk.g_w - o.g_w) * place[spot][0] / 100);
        n.g_y = desk.g_y + (short)((long)(desk.g_h - o.g_h) * place[spot][1] / 100);
        if (n.g_x < there.g_x + there.g_w + 8 && there.g_x < n.g_x + n.g_w + 8
            && n.g_y < there.g_y + there.g_h + 4 && there.g_y < n.g_y + n.g_h + 20)
            continue;                   /* there is the other one */
        if (n.g_x == o.g_x && n.g_y == o.g_y)
            continue;
        wind_set_grect(win, WF_CURRXYWH, &n);
        break;
    }
    tell_place();
}


/* it goes on for as long as has gone by since the last time */
static void move_ball(void)
{
    long now = Supexec(hz200), n = now - last, was_x = x, was_y = y;
    long l = (long)(work.g_x + wide / 2) * PART, r = (long)(work.g_x + work.g_w - wide / 2) * PART;
    long t = (long)(work.g_y + high / 2) * PART, b = (long)(work.g_y + work.g_h - high / 2) * PART;
    short mx, my, d;
    int hit = 0, hide;

    last = now;
    if (n < 1)
        return;
    while (n > 1 && (labs(vx * n) > (MARGIN - 1L) * PART || labs(vy * n) > (MARGIN - 1L) * PART))
        n--;                            /* no further than its margin wipes out */
    x += vx * n;
    y += vy * n;
    if (!leaving)
    {
        if ((x < l && vx < 0) || (x > r && vx > 0))
            hit |= 1;
        if ((y < t && vy < 0) || (y > b && vy > 0))
            hit |= 2;
        if (hit && was_x >= l && was_x <= r && was_y >= t && was_y <= b && leads_there(x, y))
            leaving = 1;
        else if (hit)
        {
            if (hit & 1)
            {
                vx = -vx;
                x = x < l ? l : r;
            }
            if (hit & 2)
            {
                vy = -vy;
                y = y < t ? t : b;
            }
            if (++bounces >= FEW)
                aim();
        }
    }
    wind_update(BEG_UPDATE);
    graf_mkstate(&mx, &my, &d, &d);     /* the pointer goes only if it is near: else it would flicker */
    hide = labs(mx - x / PART) < wide + 40 && labs(my - y / PART) < high + 40;
    if (hide)
        graf_mouse(M_OFF, NULL);
    draw(NULL, 0);
    if (hide)
        graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
    if (leaving && (x < l - (wide + MARGIN) * PART || x > r + (wide + MARGIN) * PART
                    || y < t - (high + MARGIN) * PART || y > b + (high + MARGIN) * PART))
    {
        ball = leaving = 0;
        tell(MSG_BALL, (short)(x / PART), (short)(y / PART), vx, vy, passes + 1);
        say();
        if (++had >= STAY)
        {
            had = 0;
            go_elsewhere();
        }
    }
}


static void start_ball(void)
{
    ball = 1;
    bounces = 0;
    x = (long)(work.g_x + work.g_w / 2) * PART;
    y = (long)(work.g_y + work.g_h / 2) * PART;
    vx = desk.g_w / 6;
    vx = vx > 6 * PART ? 6 * PART : vx;
    vy = vx * 5 / 8;
    last = Supexec(hz200);
    say();
}


/* the second one: the same program, which is told who has started it */
static void start_other(void)
{
    char path[160], tail[16];
    short n;

    path[0] = 'A' + Dgetdrv();
    path[1] = ':';
    Dgetpath(path + 2, 0);
    strcat(path, "\\PASSBALL.APP");
    n = sprintf(tail + 1, "+%d", ap_id);
    tail[0] = (char)n;
    if (shel_write(1, 1, 1, path, tail) <= 0)
        form_alert(1, "[1][PASSBALL.APP did not start|a second time.][ OK ]");
}


int main(int argc, char **argv)
{
    short in[11], out[57], msg[8], d, i, ev, done = 0;
    GRECT o;

    ap_id = appl_init();
    if (ap_id < 0)
        return 1;
    if (aes_global[1] == 1)
    {
        form_alert(1, "[1][This takes a system on which|several programs run.][ OK ]");
        appl_exit();
        return 1;
    }
    if (aes_global[0] >= 0x400)
        shel_write(9, 1, 0, NULL, NULL);        /* we know AP_TERM */
    if (argc > 1 && argv[1][0] == '+')
        partner = (short)atoi(argv[1] + 1);
    graf_mouse(ARROW, NULL);
    for (i = 0; i < 10; i++)
        in[i] = 1;
    in[10] = 2;
    vh = graf_handle(&d, &d, &d, &d);
    v_opnvwk(in, &vh, out);
    colours = out[13];
    vsf_color(vh, 0);
    vsf_interior(vh, 1);
    vsf_perimeter(vh, 0);
    wind_get_grect(0, WF_WORKXYWH, &desk);
    make_ball(out);
    srand((unsigned)Supexec(hz200));

    o.g_w = desk.g_w * 2 / 5;
    o.g_h = desk.g_h * 2 / 5;
    spot = partner < 0 ? 0 : 2;
    o.g_x = partner < 0 ? desk.g_x : desk.g_x + desk.g_w - o.g_w;
    o.g_y = desk.g_y + (desk.g_h - o.g_h) / 2;
    win = wind_create(KIND, desk.g_x, desk.g_y, desk.g_w, desk.g_h);
    if (win >= 0)
    {
        sprintf(title, " Process %d ", (int)Pgetpid());
        wind_set_str(win, WF_NAME, title);
        wind_set_str(win, WF_INFO, " ");
        wind_open_grect(win, &o);
        wind_get_grect(win, WF_WORKXYWH, &work);
        if (partner < 0)
            start_other();
        tell_place();
        say();
    }
    while (win >= 0 && !done)
    {
        ev = evnt_multi(MU_MESAG | MU_KEYBD | (ball ? MU_TIMER : 0), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, 20, &d, &d, &d, &d, &i, &d);
        if (ev & MU_KEYBD)
            done = (i & 0xff) == 0x11 || (i & 0xff) == 0x1b;    /* ^Q, Esc */
        if (ev & MU_MESAG)
            switch (msg[0])
            {
            case WM_REDRAW:
                o.g_x = msg[4];
                o.g_y = msg[5];
                o.g_w = msg[6];
                o.g_h = msg[7];
                redraw(&o);
                break;
            case WM_TOPPED:
                wind_set(win, WF_TOP, 0, 0, 0, 0);
                break;
            case WM_SIZED:
            case WM_MOVED:
                o.g_x = msg[4];
                o.g_y = msg[5];
                o.g_w = msg[6] < 6 * wide ? 6 * wide : msg[6];
                o.g_h = msg[7] < 8 * high ? 8 * high : msg[7];
                i = work.g_x;
                d = work.g_y;
                wind_set_grect(win, WF_CURRXYWH, &o);
                tell_place();
                if (ball && !leaving)           /* it goes along */
                {
                    x += (long)(work.g_x - i) * PART;
                    y += (long)(work.g_y - d) * PART;
                }
                redraw(&work);
                break;
            case WM_CLOSED:
            case AP_TERM:
                done = 1;
                break;
            case MSG_PLACE:
                i = partner < 0 || !there.g_w;
                partner = msg[1];
                there.g_x = msg[3];
                there.g_y = msg[4];
                there.g_w = msg[5];
                there.g_h = msg[6];
                its_pid = msg[7];
                if (i && argc < 2)              /* he is there: the first one begins */
                {
                    tell_place();
                    start_ball();
                }
                else
                    say();
                break;
            case MSG_BALL:
                x = (long)msg[3] * PART;
                y = (long)msg[4] * PART;
                vx = msg[5];
                vy = msg[6];
                passes = msg[7];
                ball = 1;
                bounces = 0;
                last = Supexec(hz200);
                say();
                break;
            case MSG_BYE:
                partner = -1;
                done = 1;
                break;
            }
        if (ball)
            move_ball();
    }
    tell(MSG_BYE, 0, 0, 0, 0, 0);
    if (win >= 0)
    {
        wind_close(win);
        wind_delete(win);
    }
    v_clsvwk(vh);
    appl_exit();
    return 0;
}

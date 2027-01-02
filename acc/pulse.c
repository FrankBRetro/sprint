/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * pulse.c - PULSE.APP: how busy each processor is, live.  In the manner of the program
 * with this name in BeOS: a bar of 20 lights for each of them, and a button that
 * switches it off and on.  For SpriNTtoMac: a screen with 16 or 32 bits a pixel.
 *
 * With -DGPU it is GPUPULSE.APP: how much SpriNTtoMac uses the Mac's GPU, in all, and for the
 * windows, for 3D in programs and for the live picture of the desktop.
 */
#include "draw.h"

#define LIGHTS      20
#define LIGHT_W     8                   /* with the gap */
#define BAR_H       17
#define ROW_H       (BAR_H + 5)
#define MARGIN      8
#define CHIP        84                  /* the processor on the left */
#ifdef GPU
#define BUTTON      58                  /* here: what the bar is for */
#define ROWS        4
#define MV_GPU      104
#else
#define BUTTON      BAR_H
#endif
#define BAR_X       (MARGIN + CHIP + 10 + BUTTON + 6)
#define BAR_W       (LIGHTS * LIGHT_W + 3)
#define COL_W       (BUTTON + 6 + BAR_W + MARGIN)      /* a second column, with more than 16 */
#define WIDTH       (BAR_X + BAR_W + MARGIN)
#define TICK        33L                 /* ms: 30 times a second */

#define GREY        0x00d8d8d8UL
#define LIGHT       0x00ffffffUL
#define DARK        0x00909090UL
#define NIGHT       0x00202020UL

/* + 16: seen on top of every workspace, also an ST's */
#define WF_TAB      0x5755              /* our AES: a title only as wide as it has to be */

static PIC pic;
static WORD vh, planes, win = -1;
static WORD cpus, height, width;
static WORD rows;                       /* in a column */
static GRECT work;
#ifdef GPU
static WORD busy_now;                    /* thousandths */
#endif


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
    return MARGIN + (n % rows) * ROW_H + (rows * ROW_H < CHIP ? (CHIP - rows * ROW_H) / 2 : 0);
}


static WORD bar_x(WORD n)
{
    return BAR_X + (n / rows) * COL_W;
}


static void draw_bar(WORD n, WORD busy, WORD on)
{
    WORD i, x, lit = min((busy + 10) / 50, LIGHTS);

    pic_box(&pic, bar_x(n), row(n), BAR_W, BAR_H, NIGHT);
    pic_frame(&pic, bar_x(n), row(n), BAR_W, BAR_H, DARK, LIGHT);
    for (i = 0; i < LIGHTS; i++)
    {
        x = bar_x(n) + 2 + i * LIGHT_W;
        pic_box(&pic, x, row(n) + 2, LIGHT_W - 1, BAR_H - 4, !on ? 0x00303030UL : i < lit ? glow(i) : 0x00383c38UL);
        if (on && (i < lit))            /* it stands out a little */
            pic_box(&pic, x, row(n) + 2, LIGHT_W - 1, 2, glow(i) + 0x00182018UL);
    }
}


#ifdef GPU
/* ---- the chip: it turns slowly, drawn in twice the size and then made smaller ---- */

#define BIG     (CHIP * 2)

#ifndef __SPRINT64__
long nf_id(const char *name);
long nf_call(long what, ...);
__asm__(
    ".text\n"
    "       .globl  _nf_id, _nf_call\n"
    "_nf_id:\n"
    "       .word   0x7300\n"
    "       rts\n"
    "_nf_call:\n"
    "       .word   0x7301\n"
    "       rts\n"
);
#endif

static ULONG big[(long)BIG * BIG];
static WORD sine, cosine;               /* of how far it has turned: 16384 is 1 */


/* a quarter of a wave with a polynomial is enough here; 1024 is once around */
static WORD wave(WORD a)
{
    long x, y;
    WORD part = a & 255, quarter = (a >> 8) & 3;

    if (quarter & 1)
        part = 256 - part;
    x = part * 64L;                     /* 0 to 16384 for 90 degrees */
    y = 25736L - (((x * x) >> 14) * (10574L - ((((x * x) >> 14) * 1222L) >> 14)) >> 14);
    y = (x * y) >> 14;
    y = min(y, 16384L);

    return (WORD)((quarter & 2) ? -y : y);
}


/* a point of the chip (z to us) to a place in the picture */
static void place(long x, long y, long z, WORD *p)
{
    long rx, rz, ry, d;

    rx = (x * cosine + z * sine) >> 14;
    rz = (z * cosine - x * sine) >> 14;
    /* one looks a little from above */
    ry = (y * 15800L - rz * 4300L) >> 14;
    rz = (rz * 15800L + y * 4300L) >> 14;
    d = 460L - rz;
    p[0] = (WORD)(BIG / 2 + rx * 430L / d);
    p[1] = (WORD)(BIG / 2 + ry * 430L / d);
}


/* a surface with four corners; returns 0 if one sees it from behind */
static WORD side(const long c[4][3], ULONG colour)
{
    WORD p[4][2], i, k, y, top = BIG, low = 0;
    long turn = 0;

    for (i = 0; i < 4; i++)
    {
        place(c[i][0], c[i][1], c[i][2], p[i]);
        top = min(top, p[i][1]);
        low = max(low, p[i][1]);
    }
    for (i = 0; i < 4; i++)
    {
        k = (i + 1) & 3;
        turn += (long)p[i][0] * p[k][1] - (long)p[k][0] * p[i][1];
    }
    if (turn <= 0)
        return 0;
    for (y = max(top, 0); (y < low) && (y < BIG); y++)
    {
        WORD l = BIG, r = 0, x;
        ULONG *d;

        for (i = 0; i < 4; i++)
        {
            const WORD *a = p[i], *b = p[(i + 1) & 3];

            if ((a[1] <= y) == (b[1] <= y))
                continue;
            x = a[0] + (WORD)((long)(b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]));
            l = min(l, x);
            r = max(r, x);
        }
        l = max(l, 0);
        r = min(r, BIG);
        d = big + (long)y * BIG + l;
        for (x = l; x < r; x++)
            *d++ = colour;
    }

    return 1;
}


/* a rectangle on its front (z above 0) or on its back, as one reads it from there */
static WORD patch(WORD x, WORD y, WORD w, WORD h, WORD z, ULONG colour)
{
    long c[4][3];
    WORD i;

    for (i = 0; i < 4; i++)
    {
        c[i][0] = ((i == 1) || (i == 2)) ? x + w : x;
        c[i][1] = (i >= 2) ? y + h : y;
        c[i][2] = z;
        if (z < 0)
            c[i][0] = -c[i][0];
    }

    return side(c, colour);
}


/* a colour, so light as what looks into this direction: 0 to 256 */
static ULONG lit(ULONG c, WORD l)
{
    ULONG r = ((c >> 16) & 0xff) * l >> 8, g = ((c >> 8) & 0xff) * l >> 8, b = (c & 0xff) * l >> 8;

    return (min(r, 255UL) << 16) | (min(g, 255UL) << 8) | min(b, 255UL);
}


#define HALF    58                      /* the body */
#define THICK   9

static void body(WORD z, WORD l)
{
    /* the letters G P U, of boxes: x, y, w, h */
    static const signed char word[][4] =
    {
        { -39, -12, 20, 5 }, { -39, -7, 5, 14 }, { -39, 7, 20, 5 }, { -24, 1, 5, 6 }, { -30, -1, 11, 4 },
        { -10, -12, 20, 5 }, { -10, -7, 5, 19 }, { 5, -7, 5, 8 }, { -5, -1, 15, 4 },
        { 19, -12, 5, 19 }, { 34, -12, 5, 19 }, { 19, 7, 20, 5 }
    };
    WORD i, k;

    if (!patch(-HALF, -HALF, 2 * HALF, 2 * HALF, z, lit(0x00343440UL, l)))
        return;
    patch(-HALF + 5, -HALF + 5, 2 * HALF - 10, 2 * HALF - 10, z, lit(0x00282832UL, l));
    patch(-HALF + 11, -HALF + 11, 9, 9, z, lit(0x00606070UL, l));
    for (i = 0; i < (WORD)(sizeof(word) / sizeof(word[0])); i++)
        patch(word[i][0], word[i][1] - 4, word[i][2], word[i][3], z, lit(0x00f4f4ffUL, l));
    /* a row of small lights below: so many as it is busy */
    for (k = 0; k < 8; k++)
        patch(-39 + k * 10, 24, 7, 6, z, k * 125 < busy_now ? 0x0060e870UL : lit(0x00405048UL, l));
}


static void chip(WORD turned)
{
    static const signed char way[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    long c[4][3];
    ULONG *a;
    WORD i, k, n, x, y, l;

    sine = wave(turned);
    cosine = wave(turned + 256);
    for (a = big, i = 0; i < BIG; i++)
        for (k = 0; k < BIG; k++)
            *a++ = GREY;
    /* its feet, gold, on all four sides: flat, seen from both sides */
    for (n = 0; n < 4; n++)
        for (i = -4; i <= 4; i++)
            for (k = 0; k < 2; k++)
            {
                WORD at = i * 12 - 3, z = k ? -2 : 2;

                l = 150 + (WORD)(((k ? -1L : 1L) * cosine * 100) >> 14);
                if (way[n][0])
                    patch(way[n][0] > 0 ? HALF - 1 : -HALF - 13, at, 14, 6, z, lit(0x00e0c468UL, l));
                else
                    patch(at, way[n][1] > 0 ? HALF - 1 : -HALF - 13, 6, 14, z, lit(0x00e0c468UL, l));
            }
    /* the four edges of the body */
    for (n = 0; n < 4; n++)
    {
        for (i = 0; i < 4; i++)
        {
            long u = ((i == 1) || (i == 2)) ? 1 : -1, v = (i >= 2) ? 1 : -1;

            if (way[n][0])
            {
                c[i][0] = way[n][0] * HALF;
                c[i][1] = v * HALF;
                c[i][2] = -u * way[n][0] * THICK;
            }
            else
            {
                c[i][0] = u * HALF;
                c[i][1] = way[n][1] * HALF;
                c[i][2] = -v * way[n][1] * THICK;
            }
        }
        l = way[n][0] ? 130 + (WORD)((-(long)way[n][0] * sine * 110) >> 14) : way[n][1] < 0 ? 330 : 90;
        side(c, lit(0x00484856UL, l));
    }
    body(THICK, 175 + (WORD)(((long)cosine * 85) >> 14));
    body(-THICK, 175 - (WORD)(((long)cosine * 85) >> 14));

    /* four pixels into one */
    n = MARGIN + max(0, (rows * ROW_H - CHIP) / 2);
    for (y = 0; y < CHIP; y++)
    {
        const ULONG *s = big + (long)y * 2 * BIG;
        ULONG *d = pic.pix + (long)(n + y) * pic.line + MARGIN;

        for (x = 0; x < CHIP; x++, s += 2)
            *d++ = PIXEL((((s[0] & 0xff00ffUL) + (s[1] & 0xff00ffUL) + (s[BIG] & 0xff00ffUL) + (s[BIG + 1] & 0xff00ffUL) + 0x20002UL) >> 2 & 0xff00ffUL)
                 | (((s[0] & 0xff00UL) + (s[1] & 0xff00UL) + (s[BIG] & 0xff00UL) + (s[BIG + 1] & 0xff00UL) + 0x200UL) >> 2 & 0xff00UL));
    }
}


static const char *const label[ROWS] = { "All", "Windows", "3D", "Live" };
static char gpu_name[28];

/* thousandths of the time since about half a second ago; returns 0 if the host does not know it */
static WORD gpu_busy(BUSY *b)
{
#define STEPS 16
    static struct { ULONG us[3], now, zero; char name[28]; } seen[STEPS];
    static WORD at, some;
    static long nf;
    long c;
    ULONG sum = 0, all, t;
    WORD i, k;

#ifdef __SPRINT64__
    (void)nf, (void)c;
    if (!acc_gpu(MV_GPU, &seen[at]))
        return 0;
#else
    if (!nf)
        nf = getcookie(0x5f5f4e46L /* __NF */, &c) ? nf_id("SPRINTTOMAC") : 0;
    if (!nf || (nf_call(nf + MV_GPU, (long)&seen[at]) != 1))
        return 0;
#endif
    if (!some)
    {
        for (i = 1; i < STEPS; i++)
            seen[i] = seen[0];
        strcpy(gpu_name, seen[0].name);
        some = 1;
    }
    k = at;
    at = (at + 1) % STEPS;
    all = seen[k].now - seen[at].now;
    for (i = 0; i < 3; i++)
    {
        t = seen[k].us[i] - seen[at].us[i];
        t = all >= 1000 ? min(t / (all / 1000), 1000UL) : 0;
        b[i + 1].user = (WORD)t;
        b[i + 1].sys = 0;
        sum += t;
    }
    b[0].user = (WORD)min(sum, 1000UL);
    b[0].sys = 0;

    return ROWS;
}
#define cpu_busy gpu_busy
#endif


static void draw_button(WORD n, WORD on)
{
    WORD x = bar_x(n) - 6 - BUTTON, y = row(n);

#ifdef GPU
    (void)x, (void)y, (void)on;
    return;
#endif
    pic_box(&pic, x, y, BUTTON, BUTTON, on ? 0x0038b048UL : 0x00a0a0a0UL);
    if (on)
        pic_frame(&pic, x, y, BUTTON, BUTTON, 0x00a0f0a8UL, 0x00186020UL);
    else
        pic_frame(&pic, x, y, BUTTON, BUTTON, 0x00686868UL, 0x00d0d0d0UL);
}


static void draw_chip(void)
{
    WORD y = MARGIN + max(0, (rows * ROW_H - CHIP) / 2), x = MARGIN, i;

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
#ifdef GPU
    return (1L << ROWS) - 1;
#else
    long on = gemdos(0x1f6, SET_CPU, -1);

    if ((on < 0) && !(on & 1))          /* an error, from an older kernel: the first ones.  The first one is always on */
        on = (1L << spr_setting(SET_CPUS, -1)) - 1;
    return on;
#endif
}


static void draw_all(ULONG used)
{
    WORD i;

    pic_box(&pic, 0, 0, pic.w, pic.h, GREY);
#ifdef GPU
    chip(60);
    (void)draw_chip;
#else
    draw_chip();
#endif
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

#ifdef GPU
    h = vd_font(vh, 6);
#else
    h = vd_font(vh, 13);
#endif
    x = work.g_x + MARGIN + CHIP / 2;
    y = work.g_y + MARGIN + max(0, (rows * ROW_H - CHIP) / 2) + CHIP / 2;
#ifdef GPU
    vd_text(vh, x - vd_width(vh, gpu_name) / 2, y + CHIP / 2 + 3, 18, gpu_name);
    h = vd_font(vh, 13);
    for (i = 0; i < cpus; i++)
        vd_text(vh, work.g_x + BAR_X - 6 - BUTTON, work.g_y + row(i) + (BAR_H - h) / 2, 18, label[i]);
    return;
#endif
#ifdef __SPRINT64__
    {
        /* the processor that this program runs on: who made it, and which one it is */
        const char *who, *which;

        acc_processor(&who, &which);
        vd_text(vh, x - vd_width(vh, which) / 2, y - h / 2 + 1, 16, which);
        i = vd_font(vh, 6);
        vd_text(vh, x - vd_width(vh, who) / 2, y - h / 2 - i - 2, 17, who);
        vd_text(vh, x - vd_width(vh, "SpriNT") / 2, y + h / 2 + 5, 17, "SpriNT");
        h = i;
    }
#else
    vd_text(vh, x - vd_width(vh, "68030") / 2, y - h + 2, 16, "68030");
    h = vd_font(vh, 6);
    vd_text(vh, x - vd_width(vh, "SpriNT") / 2, y + 6, 17, "SpriNT");
#endif
    for (i = 0; i < cpus; i++)
    {
        num(s, i + 1);
        vd_text(vh, work.g_x + bar_x(i) - 6 - BUTTON + (BUTTON - vd_width(vh, s)) / 2 + 1,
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
    rows = (cpus > 16) ? (cpus + 1) / 2 : cpus;
    width = WIDTH + ((cpus > rows) ? COL_W : 0);
    height = max(rows * ROW_H - 5, CHIP) + 2 * MARGIN;
#ifdef GPU
    height += 8;                        /* its name is below it */
#endif
    if (!pic_new(&pic, width, height))
    {
        appl_exit();
        return;
    }
    used = which_on();
    draw_all(used);

    wind_get(0, WF_WORKXYWH, &desk);
    r.g_x = desk.g_x;
    r.g_y = desk.g_y;
    r.g_w = width;
    r.g_h = height;
    wind_calc(0, all, &r, &part);
    part.g_x = desk.g_x;                /* in the bottom left corner */
    part.g_y = desk.g_y + desk.g_h - part.g_h;
#ifdef GPU
    part.g_x += part.g_w + 8;           /* beside the other one */
#endif
    win = wind_create(all, &part);
    if (win > 0)
    {
#ifdef GPU
        wind_name(win, "GPU Pulse");
#else
        wind_name(win, "Pulse");
#endif
        wind_set(win, WF_TAB, 3 | 16, 0x01ff, 0xcb00, 0);
        wind_open(win, &part);
        wind_get(win, WF_WORKXYWH, &work);
    }
    graf_mouse(0, NULL);
    whole.g_x = whole.g_y = 0;
    whole.g_w = width;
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
#ifdef GPU
            for (i = cpus; i < cpus; i++)
#else
            for (i = 1; i < cpus; i++)
#endif
                if ((m.x >= work.g_x + bar_x(i) - 6 - BUTTON) && (m.x < work.g_x + bar_x(i) - 6)
                 && (m.y >= work.g_y + row(i)) && (m.y < work.g_y + row(i) + BUTTON))
                {
                    gemdos(0x1f6, SET_CPU, (WORD)((i + 1) | (((now >> i) & 1) ? CPU_OFF : 0)));
                    now = which_on();
                }
        }
        was = m.buttons & 1;
        cpu_busy(busy);
#ifdef GPU
        {
            /* once around in about 14 seconds */
            static WORD turned = 60;

            busy_now = busy[0].user;
            turned = (turned + 2) & 1023;
            chip(turned);
            part.g_x = MARGIN;
            part.g_y = MARGIN + max(0, (rows * ROW_H - CHIP) / 2);
            part.g_w = part.g_h = CHIP;
            show(&part, used, 0);
        }
#endif
        if (now != used)
        {
            used = now;
            draw_all(used);
            memset(shown, 0, sizeof(shown));
            show(&whole, used, 1);
        }
        for (i = 0; i < cpus; i++)
        {
            lights = min((busy[i].user + busy[i].sys + 10) / 50, LIGHTS);
            if (lights == shown[i])
                continue;
            shown[i] = lights;
            draw_bar(i, busy[i].user + busy[i].sys, ((used >> i) & 1));
            part.g_x = bar_x(i);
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

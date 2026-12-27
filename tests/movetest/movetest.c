/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * movetest.c - moves, sizes and scrolls a window, and compares the screen with what
 * it is like when everything has been drawn anew.  C:\MT.LOG has the differences.
 *
 * C:\\MT.CNF with a number: opens a workspace with that screen first (see WSO_OPEN; 257
 * is 640 x 200 with one plane on an ST)
 */
#include "gem.h"

#define KIND    (NAME | CLOSER | MOVER | 0x0020 | 0x0004 | 0x0040 | 0x0080 | 0x0100)
#define LINE_H  8
#define MOST    42

static OBJECT tree[1 + 2 * MOST];
static char text[MOST][32];
static WORD win, vdi, top, planes, log_file;
static GRECT desk;
static WORD *was, *now;
static long size;
static WORD faults;

static void put(const char *s)
{
    Fwrite(log_file, (long)strlen(s), s);
}

static void num(WORD n)
{
    char b[8], *p = b + 7;
    WORD minus = n < 0;

    *p = '\0';
    if (minus)
        n = -n;
    do
    {
        *--p = '0' + n % 10;
        n /= 10;
    } while (n);
    if (minus)
        *--p = '-';
    put(p);
    put(" ");
}

static void object(WORD i, WORD type, long spec, WORD x, WORD y, WORD w, WORD h)
{
    OBJECT *o = &tree[i];

    o->ob_next = i ? i + 1 : -1;
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = o->ob_state = 0;
    o->ob_spec.index = spec;
    o->ob_x = x;
    o->ob_y = y;
    o->ob_width = w;
    o->ob_height = h;
}

static void draw(const GRECT *area)
{
    GRECT w, r;
    WORD i, k, n = 1, lines;

    wind_get(win, WF_WORKXYWH, &w);
    lines = w.g_h / LINE_H + 1;
    if (lines > MOST)
        lines = MOST;
    object(0, G_BOX, 0x00001100L, w.g_x, w.g_y, w.g_w, w.g_h);
    for (i = 0; i < lines; i++)
    {
        for (k = 0; k < 24; k++)
            text[i][k] = 'A' + (top + i + k) % 26;
        text[i][24] = '\0';
        object(n++, G_STRING, (long)text[i], 3, i * LINE_H, 24 * 8, LINE_H);
        object(n++, G_BOX, 0x00001171L, 210 + 3 * ((top + i) % 9), i * LINE_H, 40, LINE_H);
    }
    tree[0].ob_head = 1;
    tree[0].ob_tail = n - 1;
    tree[n - 1].ob_next = 0;
    tree[n - 1].ob_flags = LASTOB;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(win, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        if (rc_intersect(area, &r) && rc_intersect(&desk, &r))
            objc_draw(tree, 0, 1, &r);
        wind_get(win, WF_NEXTXYWH, &r);
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

/* until nothing has come for so long */
static void messages(long ms)
{
    WORD msg[8], key, n;
    MRETS m;
    GRECT r;

    while (evnt_multi(MU_MESAG | MU_TIMER, 0, NULL, NULL, msg, ms, &m, &key, &n) & MU_MESAG)
    {
        if (msg[0] == WM_REDRAW)
        {
            r.g_x = msg[4];
            r.g_y = msg[5];
            r.g_w = msg[6];
            r.g_h = msg[7];
            draw(&r);
        }
    }
}

static void take(WORD *to)
{
    MFDB scr, mem;
    WORD p[8];

    memset(&scr, 0, sizeof(scr));
    memset(&mem, 0, sizeof(mem));
    mem.addr = to;
    mem.w = desk.g_x + desk.g_w;
    mem.h = desk.g_y + desk.g_h;
    mem.wdwidth = (mem.w + 15) / 16;
    mem.planes = planes;
    p[0] = p[4] = p[1] = p[5] = 0;
    p[2] = p[6] = mem.w - 1;
    p[3] = p[7] = mem.h - 1;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    vro_cpyfm(vdi, 3, p, &scr, &mem);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

/* form_dial(FMD_FINISH) for the whole screen */
static void all_anew(void)
{
    aes_in[0] = 3;
    aes_in[1] = aes_in[2] = aes_in[3] = aes_in[4] = 0;
    aes_in[5] = desk.g_x;
    aes_in[6] = desk.g_y;
    aes_in[7] = desk.g_w;
    aes_in[8] = desk.g_h;
    aes(51, 9, 1, 0);
}

static WORD check(void)
{
    WORD x, y, words = (desk.g_x + desk.g_w + 15) / 16 * planes, x1 = 9999, x2 = -1, y1 = 9999, y2 = -1;
    WORD *a, *b;

    messages(400);
    take(was);
    all_anew();
    messages(900);
    take(now);
    for (y = 0, a = was, b = now; y < desk.g_y + desk.g_h; y++)
        for (x = 0; x < words; x++, a++, b++)
            if ((y >= desk.g_y) && (*a != *b))
            {
                x1 = min(x1, x / planes * 16);
                x2 = max(x2, x / planes * 16 + 15);
                y1 = min(y1, y);
                y2 = max(y2, y);
            }
    if (x2 < 0)
    {
        put("ok\r\n");
        return 0;
    }
    put("DIFFERENT in ");
    num(x1);
    num(y1);
    num(x2);
    num(y2);
    put("\r\n");
    if (faults < 20)                    /* what it was like, and what it should have been */
    {
        static char name[] = "C:\\MT00.SCR";

        name[5] = '0' + faults / 10;
        name[6] = '0' + faults % 10;
        x = (WORD)Fcreate(name, 0);
        Fwrite(x, size, was);
        Fwrite(x, size, now);
        Fclose(x);
    }
    faults++;

    return 1;
}

static void place(WORD x, WORD y, WORD w, WORD h)
{
    put("to ");
    num(x);
    num(y);
    num(w);
    num(h);
    wind_set(win, WF_CURRXYWH, x, y, w, h);
}

static void scroll(WORD by)
{
    GRECT w, f, r;
    WORD p[8], d = (by < 0 ? -by : by) * LINE_H;
    MFDB scr;

    put("scroll ");
    num(by);
    memset(&scr, 0, sizeof(scr));
    wind_update(BEG_UPDATE);
    wind_get(win, WF_WORKXYWH, &w);
    wind_get(win, WF_FIRSTXYWH, &f);
    rc_intersect(&desk, &f);
    top += by;
    r = w;
    if ((w.g_x == f.g_x) && (w.g_y == f.g_y) && (w.g_w == f.g_w) && (w.g_h == f.g_h) && (d < w.g_h))
    {
        p[0] = p[4] = w.g_x;
        p[2] = p[6] = w.g_x + w.g_w - 1;
        p[1] = w.g_y + (by > 0 ? d : 0);
        p[3] = p[1] + w.g_h - d - 1;
        p[5] = w.g_y + (by > 0 ? 0 : d);
        p[7] = p[5] + w.g_h - d - 1;
        graf_mouse(M_OFF, NULL);
        vro_cpyfm(vdi, 3, p, &scr, &scr);
        graf_mouse(M_ON, NULL);
        if (by > 0)
            r.g_y += w.g_h - d;
        r.g_h = d;
    }
    draw(&r);
    wind_update(END_UPDATE);
}

static WORD random(WORD n)
{
    static unsigned long seed = 20261227L;

    seed = seed * 69069L + 1;

    return (WORD)((seed >> 16) % n);
}

void gem_main(void)
{
    static const WORD first[][4] =
    {
        { 200, 0, 280, 120 }, { -30, 10, 280, 120 }, { 146, 30, 280, 120 }, { 160, 20, 280, 120 },
        { -14, 4, 280, 120 }, { 211, 20, 280, 120 }, { 195, 20, 280, 120 }, { 195, 36, 280, 120 },
        { 211, 30, 280, 120 }, { 520, 30, 280, 120 }, { 99, 90, 280, 120 }, { -1, 10, 280, 120 },
        { 40, 11, 280, 120 }, { -1, 0, 280, 120 }, { -20, 3, 280, 120 }, { -40, 5, 280, 120 }, { -9, 20, 280, 120 }
    };
    char tail[8];
    WORD i, n = 0, bad = 0, x, y, w, h;

    memset(tail, 0, sizeof(tail));
    i = (WORD)Fopen("C:\\MT.CNF", 0);
    if (i >= 0)
    {
        Fread(i, 7L, tail);
        Fclose(i);
    }
    for (i = 0; (tail[i] >= '0') && (tail[i] <= '9'); i++)
        n = n * 10 + tail[i] - '0';
    appl_init();
    if (n && (ws_mine(&i) == 1))
    {
        aes_in[0] = 0x57;
        aes_in[1] = 0;
        aes_in[2] = 0x4000 | n;
        aes_ain[0] = "C:\\MOVETEST.PRG";
        aes_ain[1] = "";
        aes(121, 3, 1, 2);
        appl_exit();
        return;
    }
    vdi = v_open();
    planes = v_planes(vdi);
    wind_get(0, WF_WORKXYWH, &desk);
    size = (desk.g_x + desk.g_w + 15L) / 16 * 2 * planes * (desk.g_y + desk.g_h);
    was = Malloc(size);
    now = Malloc(size);
    log_file = (WORD)Fcreate("C:\\MT.LOG", 0);
    put("planes ");
    num(planes);
    put("\r\n");
    win = wind_create(KIND, &desk);
    wind_name(win, "Moving");
    desk.g_x = 0;
    {
        GRECT r;

        r.g_x = 100;
        r.g_y = desk.g_y + 20;
        r.g_w = 280;
        r.g_h = 120;
        wind_open(win, &r);
    }
    put("open ");
    bad += check();
    for (i = 0; i < (WORD)(sizeof(first) / sizeof(first[0])); i++)
    {
        place(first[i][0], desk.g_y + first[i][1], first[i][2], first[i][3]);
        bad += check();
    }
    w = 280;
    h = 120;
    x = 120;
    y = desk.g_y + 5;
    for (i = 0; i < 90; i++)
    {
        n = random(10);
        if (i >= 60)                    /* all of it to be seen: scrolling copies */
        {
            if (i % 3 == 0)
                place(random(300), desk.g_y + random(40), 240 + random(90), 80 + random(60));
            else
                scroll(random(2) ? 1 + random(4) : -1 - random(4));
            bad += check();
            continue;
        }
        if (n < 5)
        {
            x = random(desk.g_w) - 100;
            y = desk.g_y + random(desk.g_h - 40);
            if (random(2))
                x &= ~15;
            place(x, y, w, h);
        }
        else if (n < 6)
        {
            w = 250 + random(80);
            h = 80 + random(60);
            place(x, y, w, h);
        }
        else
            scroll(random(2) ? 1 + random(4) : -1 - random(4));
        bad += check();
    }
    put("END ");
    num(bad);
    put("\r\n");
    Fclose(log_file);
    messages(100000000L);
}

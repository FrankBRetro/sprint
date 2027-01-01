/*
 * dasher.c - Dasher for the ST: what SpriNT does, at a glance, in a workspace of its own
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen
 * GNU GPL, version 2 or (at your option) any later version: see COPYING
 *
 * It opens a workspace without a desktop, in low resolution with its own 16 colours, and moves
 * there: a menu bar, and below it one window without a frame.  It only measures while that
 * workspace is shown.  The AES says when that changes (MS_SHOWN); in between it waits for that
 * alone, without a timer, and costs nothing but its memory.
 *
 * The page is taller than the screen.  It is moved by the VDI's own blit (the blitter, where there
 * is one): what leaves the window is kept in a picture of the page in memory, and comes back from
 * there.  All drawing is in the page's coordinates, and what is not between top and bottom is left
 * out here, before the VDI is called.  The notes of what is drawn (said, old_row...) are for the
 * page, seen or not; for something that is only seen in part they are made invalid.
 *
 * The numbers come from SpriNT's spr_list() (GEMDOS 0x1fe): the time of the processor and of each
 * process and thread, in ticks of 5 ms; and from U:\KERN.  Only what has changed is drawn; the
 * graphs move by a blit, too.
 *
 * The last part is live, and it is the one that is seen first: a line for each process, with the time of each of its threads in a colour
 * of its own, twice a second, and only while it is on the screen.  The bars are made in a
 * picture in memory by blit.h of SpIDE's library (with the blitter, where there is one), and go to
 * the screen in one piece.
 */
#include <gem.h>
#include <mint/cookie.h>
#include <mint/falcon.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <blit.h>

#define SHW_WORKSPACE   0x57
#define WSO_OPEN        0
#define WSO_MOVE        3
#define WSO_NAME        9
#define WSO_MODE        0x4000
#define AI_WORKSPACE    0x5753
#define AP_TERM         50
#define MS_SHOWN        0x575b          /* word 3: this workspace is shown, or not */
#define NM_SHOWN        0x0400

#define SPR_LIST(what, buf, n) trap_1_wwlw(0x1fe, (short)(what), (long)(buf), (short)(n))

typedef struct
{
    short pid, tgid, ppid;
    char state, cpu;
    unsigned long user, sys, mem;
    char name[16];
    short nice, reserved[3];
} PLIST;

typedef struct
{
    short pid, nice, threads;
    char state, name[10];
    unsigned long time, mem;
    short share;                        /* of the processor, in tenths of a per cent: over the last seconds */
} TASK;

#define MOST    90
#define ROWS    10
#define TICK    2000
#define LIVE    500                     /* for the live part: a part of TICK */
#define LANES   40                      /* its lines, at most */
#define PARTS   16                      /* threads with a part of their own in a line */
#define DOTS    12                      /* threads with a mark behind it */
#define HIST    110                     /* columns of the graphs that are kept */
#define SLOTS   5                       /* programs with a colour of their own */

static PLIST list[MOST];
static TASK now[MOST], was[MOST];
static short nlist, nnow, nwas, nthreads, asleep_n;
static unsigned long cpu_now[3], cpu_was[3];
static short user, kernel, idle;        /* per cent */
static long mem_all, mem_free, mem_large;
static unsigned long up, switches, switches_was, hz_was;
static short rate, load[3];             /* switches a second; the load in hundredths */

typedef struct { short pid; char name[10]; } SLOT;
static SLOT slot[SLOTS];

/* what the graphs show, the newest last */
static struct { unsigned char user, kernel, used, part[SLOTS + 1], load[3]; short rate; } hist[HIST];

static short vh, ap, win = -1, cw, ch, planes;
static GRECT desk;                      /* the window: its height in the page's lines */
/*
 * High resolution: the page has the same lines as on a colour screen with 200, but each is
 * drawn twice as high, so that it fills the monitor and can be read as easily.
 */
static short zoom = 1;
#define LINE(y)     (desk.g_y + ((y) - sy) * zoom)          /* on the screen */
#define LAST(y)     (LINE((y) + 1) - 1)                     /* its last one, there */
static short sy, tall;                  /* the page's line at the top of the window; its height */
static short top, bottom;               /* what may be drawn now, in the page's lines */
static short force;                     /* draw also what has not changed */

/* the colours: pens of the VDI, and what they are in this workspace (thousandths) */
enum { CARD, INK, HOT, GOOD, TASK2, COOL, WARN, OTHER, SOFT, EDGE, PAGE, FAINT, TASK3, TASK4, TASK5, SYSTEM };
static const short rgb[16][3] =
{
    { 110, 140, 220 }, { 930, 950, 1000 }, { 1000, 480, 130 }, { 200, 780, 420 },
    { 850, 350, 850 }, { 150, 720, 900 }, { 1000, 760, 150 }, { 430, 500, 640 },
    { 600, 660, 760 }, { 230, 290, 390 }, {  50,  70, 120 }, { 380, 440, 540 },
    {  80, 720, 560 }, { 930, 850, 350 }, { 960, 430, 430 }, { 280, 330, 560 }
};
static const short load_pen[3] = { COOL, TASK2, WARN };
static const short slot_pen[SLOTS + 1] = { COOL, TASK2, TASK4, TASK3, TASK5, OTHER };

static void colours(void)
{
    short i, c[3];

    if (planes < 4)
        return;
    for (i = 15; i >= 0; i--)
    {
        memcpy(c, rgb[i], sizeof c);
        vs_color(vh, i, c);
    }
}


/* ---- drawing, in the page's coordinates ---- */

static short seen(short y, short h)
{
    return y <= bottom && y + h > top;
}

static short whole(short y, short h)
{
    return y >= top && y + h - 1 <= bottom;
}

static short dark(short p)              /* these are the paper on a monochrome screen */
{
    return p == PAGE || p == CARD || p == EDGE;
}

static void fill(short p, short x, short y, short w, short h)
{
    short xy[4], y2 = y + h - 1;

    if (y < top)
        y = top;
    if (y2 > bottom)
        y2 = bottom;
    if (w < 1 || y2 < y)
        return;
    xy[0] = x; xy[1] = LINE(y); xy[2] = x + w - 1; xy[3] = LAST(y2);
    if (planes < 4)
    {
        vsf_interior(vh, dark(p) || p < TASK2 ? FIS_SOLID : FIS_PATTERN);
        vsf_style(vh, p == OTHER ? 2 : p == SYSTEM ? 4 : p == COOL ? 8 : p == HOT ? 5 : p);
        vsf_color(vh, !dark(p));
    }
    else
        vsf_color(vh, p);
    vr_recfl(vh, xy);
}

/* the letters for high resolution: those of 6 x 6, with each line twice.  They are drawn on the
 * screen once and taken from there: the VDI has no taller ones that are so narrow */
#define LETTERS 95
static unsigned short glyph[LETTERS * 6 / 16 + 3][12];      /* columns of 16 pixels */
static short tall_letters;

static void take_letters(void)
{
    static unsigned short raw[6][LETTERS * 6 / 16 + 3];
    char all[LETTERS + 1];
    short xy[8], i, k, words = (LETTERS * 6 + 15) / 16;
    MFDB screen, mem;

    for (i = 0; i < LETTERS; i++)
        all[i] = ' ' + i;
    all[LETTERS] = 0;
    memset(&mem, 0, sizeof mem);
    mem.fd_addr = raw;
    mem.fd_w = words * 16;
    mem.fd_h = 6;
    mem.fd_wdwidth = LETTERS * 6 / 16 + 3;
    mem.fd_nplanes = 1;
    screen.fd_addr = NULL;
    v_gtext(vh, desk.g_x, desk.g_y, all);
    xy[0] = desk.g_x; xy[2] = desk.g_x + LETTERS * 6 - 1; xy[4] = 0; xy[6] = LETTERS * 6 - 1;
    xy[1] = desk.g_y; xy[3] = desk.g_y + 5; xy[5] = 0; xy[7] = 5;
    vro_cpyfm(vh, S_ONLY, xy, &screen, &mem);
    for (i = 0; i < words; i++)
        for (k = 0; k < 12; k++)
            glyph[i][k] = raw[k / 2][i];
    tall_letters = 1;
}

static void tall_text(short x, short y, const char *s)
{
    static unsigned short line[12][22];                     /* 58 letters */
    short xy[8], n, k, c, from, to, len = strlen(s);
    MFDB screen, mem;

    if (len > 56)
        len = 56;
    memset(line, 0, sizeof line);
    for (n = 0; n < len; n++)
    {
        c = (unsigned char)s[n] - ' ';
        if (c <= 0 || c >= LETTERS)
            continue;
        from = c * 6;
        to = n * 6;
        for (k = 0; k < 12; k++)
        {
            unsigned long v = ((unsigned long)glyph[from >> 4][k] << 16 | glyph[(from >> 4) + 1][k]) << (from & 15);

            v = (v & 0xfc000000UL) >> (to & 15);
            line[k][to >> 4] |= v >> 16;
            line[k][(to >> 4) + 1] |= v;
        }
    }
    memset(&mem, 0, sizeof mem);
    mem.fd_addr = line;
    mem.fd_w = 22 * 16;
    mem.fd_h = 12;
    mem.fd_wdwidth = 22;
    mem.fd_nplanes = 1;
    screen.fd_addr = NULL;
    xy[0] = xy[1] = 0; xy[2] = len * 6 - 1; xy[3] = 11;
    xy[4] = x; xy[5] = LINE(y); xy[6] = x + len * 6 - 1; xy[7] = xy[5] + 11;
    if (len > 0)
        vro_cpyfm(vh, S_ONLY, xy, &mem, &screen);
}

static void text(short p, short x, short y, const char *s)
{
    if (y > bottom || y + 6 <= top)
        return;
    if (tall_letters)
    {
        tall_text(x, y, s);
        return;
    }
    vst_color(vh, planes < 4 ? 1 : p);
    v_gtext(vh, x, LINE(y), s);
}

/* the same, unless it is there already */
static char said[19][24];

static void news(short which, short p, short x, short y, const char *s)
{
    if (!seen(y, 6))
        return;
    if (force || strcmp(said[which], s))
    {
        strcpy(said[which], s);
        text(p, x, y, s);
        if (!whole(y, 6))
            said[which][0] = 1;
    }
}

/* n in so many places, and behind it c: sprintf() takes an 8 MHz machine too long */
static char *number(char *s, long n, short places, char c)
{
    short i = places, minus = n < 0;

    s[i] = c;
    s[i + 1] = 0;
    if (minus)
        n = -n;
    do
        s[--i] = '0' + n % 10;
    while ((n /= 10) && i > 0);
    if (minus && i > 0)
        s[--i] = '-';
    while (i > 0)
        s[--i] = ' ';
    return s;
}

static void card(short x, short y, short w, short h, const char *title)
{
    fill(CARD, x + 1, y + 1, w - 2, h - 2);
    fill(EDGE, x, y, w, 1);
    fill(EDGE, x, y + h - 1, w, 1);
    fill(EDGE, x, y, 1, h);
    fill(EDGE, x + w - 1, y, 1, h);
    text(SOFT, x + 5, y + 4, title);
}

/* a digit of seven bars, w x h */
static void digit(short p, short x, short y, short w, short h, short n)
{
    static const unsigned char bars[11] = { 0x77, 0x24, 0x5d, 0x6d, 0x2e, 0x6b, 0x7b, 0x25, 0x7f, 0x6f, 0 };
    short t = (h > 24) ? 4 : 3, m = (h - t) / 2, b = bars[n];

#define BAR(bit, ax, ay, aw, ah) fill((b & (bit)) ? p : CARD, x + (ax), y + (ay), aw, ah)
    BAR(0x01, t, 0, w - 2 * t, t);
    BAR(0x02, 0, t, t, m - t);
    BAR(0x04, w - t, t, t, m - t);
    BAR(0x08, t, m, w - 2 * t, t);
    BAR(0x10, 0, m + t, t, m - t);
    BAR(0x20, w - t, m + t, t, m - t);
    BAR(0x40, t, h - t, w - 2 * t, t);
}

static void big(short p, short x, short y, short w, short h, short n, short *old)
{
    short d[3], i;

    if (!seen(y, h) || (n == *old && !force))
        return;
    d[0] = (n > 99) ? n / 100 : 10;
    d[1] = (n > 9) ? n / 10 % 10 : 10;
    d[2] = n % 10;
    for (i = 0; i < 3; i++)
        digit(p, x + i * (w + 3), y, w, h, d[i]);
    *old = whole(y, h) ? n : -1;
}


/* ---- the numbers ---- */

enum { G_CPU, G_MEM, G_TASKS, G_RATE, G_LOAD, GRAPHS };
static GRECT g[GRAPHS];
static short pic_ok[GRAPHS];           /* its picture in memory is right */
static long moment = 1, drawn[GRAPHS];  /* the newest column, and that of each graph */


static long read_hz(void)
{
    return *(volatile long *)0x4baL;
}

static short per(unsigned long part, unsigned long all, short whole)
{
    while (all > 0x100000UL)
    {
        all >>= 1;
        part >>= 1;
    }
    return all ? (short)((part * whole + all / 2) / all) : 0;
}

static int by_share(const void *a, const void *b)
{
    const TASK *p = a, *q = b;

    if (p->share != q->share)
        return q->share - p->share;
    return (q->time > p->time) - (q->time < p->time);
}

static void measure(void)
{
    unsigned long c[48], all;
    long n, i, k;
    TASK *t;

    memcpy(was, now, nnow * sizeof *now);
    nwas = nnow;
    n = SPR_LIST(1, list, MOST);
    if (n > MOST)
        n = MOST;
    nlist = n;
    nnow = nthreads = asleep_n = 0;
    for (i = 0; i < n; i++)
    {
        for (k = 0; k < nnow && now[k].pid != list[i].tgid; k++)
            ;
        t = &now[k];
        if (k == nnow)
        {
            memset(t, 0, sizeof *t);
            t->pid = list[i].tgid;
            strncpy(t->name, list[i].name, 8);
            nnow++;
        }
        t->time += list[i].user + list[i].sys;
        t->threads++;
        nthreads++;
        if (list[i].pid == list[i].tgid)
        {
            t->nice = list[i].nice;
            t->mem = list[i].mem;
            t->state = list[i].state;
        }
        else if (list[i].state == 'R')
            t->state = 'R';
    }

    memcpy(cpu_was, cpu_now, sizeof cpu_now);
    n = SPR_LIST(0, c, 16);
    memset(cpu_now, 0, sizeof cpu_now);
    for (i = 0; i < n && i < 16; i++)
        for (k = 0; k < 3; k++)
            cpu_now[k] += c[i * 3 + k];
    all = cpu_now[0] - cpu_was[0] + cpu_now[1] - cpu_was[1] + cpu_now[2] - cpu_was[2];
    user = per(cpu_now[0] - cpu_was[0], all, 100);
    idle = per(cpu_now[2] - cpu_was[2], all, 100);
    kernel = 100 - user - idle;
    if (kernel < 0)
        kernel = 0;
    for (i = 0; i < nnow; i++)
    {
        if (now[i].state == 'S')
            asleep_n++;
        for (k = 0; k < nwas; k++)
            if (was[k].pid == now[i].pid)
                break;
        now[i].share = (k < nwas && now[i].time > was[k].time) ? per(now[i].time - was[k].time, all, 1000) : 0;
        if (k < nwas)                   /* so that the lines do not jump about */
            now[i].share = (now[i].share + was[k].share + 1) / 2;
        if (!now[i].pid)
            now[i].share = 0;
    }
    qsort(now, nnow, sizeof *now, by_share);
    up = Supexec(read_hz) / 200;
}

static char text_buf[2100], old_map[2100];

static char *kern(const char *name)
{
    char path[30];
    long f, n;

    strcpy(path, "U:\\KERN\\");
    strcat(path, name);
    f = Fopen(path, 0);
    if (f < 0)
        return NULL;
    n = Fread((short)f, sizeof text_buf - 1, text_buf);
    Fclose((short)f);
    text_buf[n > 0 ? n : 0] = 0;
    return text_buf;
}

static void more(void)
{
    char *s, *t;
    short i;
    unsigned long hz;

    if ((s = kern("MEMINFO")) != NULL)
    {
        if ((t = strstr(s, "MemTotal:")) != NULL)
            mem_all = atol(t + 9);
        if ((t = strstr(s, "MemFree:")) != NULL)
            mem_free = atol(t + 8);
    }
    mem_large = (long)Malloc(-1L) / 1024;
    if ((s = kern("LOADAVG")) != NULL)
        for (i = 0; i < 3; i++)
        {
            load[i] = (short)strtol(s, &t, 10) * 100;
            if (*t == '.')
                load[i] += (short)strtol(t + 1, &t, 10);
            s = t;
        }
    if ((s = kern("SCHED")) != NULL && (t = strstr(s, "switches:")) != NULL)
    {
        switches = strtoul(t + 9, NULL, 10);
        hz = Supexec(read_hz);
        rate = (switches_was && hz > hz_was) ? (short)((switches - switches_was) * 200 / (hz - hz_was)) : 0;
        switches_was = switches;
        hz_was = hz;
    }
}

static short slot_of(short pid)
{
    short i;

    for (i = 0; i < SLOTS; i++)
        if (slot[i].pid == pid && pid > 0)
            return i;
    return SLOTS;
}

static short share_of(short pid)
{
    short i;

    for (i = 0; i < nnow; i++)
        if (now[i].pid == pid)
            return now[i].share;
    return -1;
}

/* the busiest get a colour, and keep it as long as nobody else needs it much more: returns 1 if
 * one has changed hands */
static short give_colours(void)
{
    short i, k, worst, least, sh, changed = 0;

    for (i = 0; i < SLOTS && i < nnow; i++)
    {
        if (now[i].pid <= 0 || now[i].share < 5 || slot_of(now[i].pid) < SLOTS)
            continue;
        for (k = 0, worst = 0, least = 2000; k < SLOTS; k++)
        {
            sh = slot[k].pid ? share_of(slot[k].pid) : -2;
            if (sh < least)
            {
                least = sh;
                worst = k;
            }
        }
        if (least >= 0 && now[i].share < least + 20)
            continue;
        if (slot[worst].pid)
        {
            for (k = 0; k < HIST; k++)
            {
                hist[k].part[SLOTS] += hist[k].part[worst];
                hist[k].part[worst] = 0;
            }
            changed = 1;
        }
        old_map[0] = 0;                 /* the map has other colours, too */
        slot[worst].pid = now[i].pid;
        strcpy(slot[worst].name, now[i].name);
    }
    return changed;
}

static short used_mem(void)
{
    return mem_all ? per(mem_all - mem_free, mem_all, 100) : 0;
}

static void remember(void)
{
    short i, k, n;

    memset(pic_ok, 0, sizeof pic_ok);
    moment++;
    memmove(hist, hist + 1, sizeof hist - sizeof *hist);
    memset(&hist[HIST - 1], 0, sizeof *hist);
#define H hist[HIST - 1]
    H.user = user;
    H.kernel = kernel;
    H.used = used_mem();
    H.rate = rate;
    for (i = 0; i < 3; i++)
        H.load[i] = load[i] > 400 ? 100 : load[i] / 4;
    for (i = 0, n = 0; i < nnow; i++)
        if ((k = slot_of(now[i].pid)) < SLOTS)
        {
            H.part[k] = (now[i].share + 5) / 10;
            n += H.part[k];
        }
    H.part[SLOTS] = (user + kernel > n) ? user + kernel - n : 0;
}


/* ---- the page ---- */

static short full, half, bar_x, bar_w;
static short old_cpu, old_mem, rate_top = 50;
static struct { char name[10], state, slot; short pid, threads, nice, bar, cent; long kb; } old_row[ROWS];


/* the cards' lines: the first four fill a screen of 200 lines, the others the second one */
#define Y_CPU   3
#define H_CPU   72
#define Y_LIST  78
#define H_LIST  108
#define Y_TASKS 190
#define H_TASKS 72
#define Y_MAP   265
#define H_MAP   43
#define Y_RATE  311
#define H_RATE  62

#define Y_LIVE  376
#define Y_LANE  (Y_LIVE + 14)
static short lanes, h_live;             /* lines for processes; the height of that part */

static void place(short n, short x, short y, short w, short h)
{
    g[n].g_x = x; g[n].g_y = y; g[n].g_w = w; g[n].g_h = h;
}

static void layout(void)
{
    full = desk.g_w - 6;
    half = (full - 3) / 2;
    place(G_CPU, 8, Y_CPU + 42, half - 10, H_CPU - 47);
    place(G_MEM, half + 11, Y_CPU + 42, full - half - 13, H_CPU - 47);
    place(G_TASKS, 8, Y_TASKS + 14, full - 98, H_TASKS - 19);
    place(G_RATE, 8, Y_RATE + 14, half - 10, H_RATE - 19);
    place(G_LOAD, half + 11, Y_RATE + 14, full - half - 13, H_RATE - 19);
    bar_x = 67;
    bar_w = full - 200;
    lanes = nnow + 6;                   /* some more may be started */
    if (lanes < (desk.g_h - 24) / 8)
        lanes = (desk.g_h - 24) / 8;
    if (lanes > LANES)
        lanes = LANES;
    h_live = 17 + lanes * 8;
    tall = Y_LIVE + h_live + 3;
    if (tall < Y_LIVE - 3 + desk.g_h)
        tall = Y_LIVE - 3 + desk.g_h;
}

static short step(void)
{
    return full > 330 ? 6 : 3;
}

/* A part of a column goes to the screen; or, while a graph comes into view line by line, into a
 * picture in memory: 'pic' is that of four planes in the VDI's standard form, without PAGE. */
static unsigned short *pic;
static short pic_words, pic_lines;
#define PIC_SIZE    16000               /* for all, once in the standard form and once in the screen's */
static unsigned short *pic_mem;
static MFDB pics[GRAPHS];

/* the bits of the VDI's 16 pens in the screen's memory */
static const char bits[16] = { 0, 15, 1, 2, 4, 6, 3, 5, 7, 8, 9, 10, 12, 14, 11, 13 };

static void part(short p, short x, short y, short w, short h)
{
    if (!pic)
        fill(p, x, y, w, h);
    else if (h > 0 && w > 0)
    {
        short plane, c = bits[p] ^ bits[PAGE], n;
        unsigned long mask = (0xffffffffUL << (32 - w)) >> (x & 15);

        for (plane = 0; plane < 4; plane++, c >>= 1)
            if (c & 1)
            {
                unsigned short *to = pic + ((long)plane * pic_lines + y) * pic_words + (x >> 4), hi = mask >> 16, lo = mask;

                for (n = h; n > 0; n--, to += pic_words)
                {
                    to[0] |= hi;
                    if (lo)
                        to[1] |= lo;
                }
            }
    }
}

/* one column of a graph whose upper left corner is at x0, y */
static void column(short n, short x, short y, short k)
{
    short h = g[n].g_h, w = step(), i, v, end = y + h, sum = 0;

#define PART(p, value) { sum += (value); v = y + h - (sum > 100 ? 100 : sum) * h / 100; \
                         part(p, x, v, w - 1, end - v); end = v; }
    switch (n)
    {
    case G_CPU:
        PART(COOL, hist[k].user);
        PART(HOT, hist[k].kernel);
        break;
    case G_MEM:
        PART(hist[k].used > 85 ? WARN : GOOD, hist[k].used);
        break;
    case G_TASKS:
        for (i = 0; i <= SLOTS; i++)
            if (hist[k].part[i])
                PART(slot_pen[i], hist[k].part[i]);
        break;
    case G_RATE:
        PART(SOFT, (short)((long)hist[k].rate * 100 / rate_top));
        break;
    }
    if (!pic)
    {
        fill(PAGE, x, y, w - 1, end - y);
        fill(PAGE, x + w - 1, y, 1, h);
    }
    if (n == G_LOAD)                    /* the averages of 1, 5 and 15 minutes: three lines */
    {
        short done[3];

        for (i = 0; i < 3; i++)
        {
            done[i] = v = y + h - 2 - hist[k].load[i] * (h - 2) / 100;
            if ((i < 1 || v > done[0] + 1 || v < done[0] - 1) && (i < 2 || v > done[1] + 1 || v < done[1] - 1))
                part(load_pen[i], x, v, w, 2);
        }
    }
}

/* the whole graph as a picture in the screen's form */
static MFDB *picture(short n, short many)
{
    MFDB std;
    long size, left;
    short i, w = step();
    unsigned short *p;

    if (!pic_ok[n])
    {
        std = pics[n];
        std.fd_stand = 1;
        std.fd_addr = (char *)std.fd_addr + PIC_SIZE;
        pic = std.fd_addr;
        pic_words = std.fd_wdwidth;
        pic_lines = std.fd_h;
        size = 4L * pic_words * pic_lines;          /* in words */
        memset(pic, 0, size * 2);
        for (i = 0; i < many; i++)
            column(n, i * w, 0, HIST - many + i);
        size /= 4;                      /* of one plane */
        for (i = 0; i < 4; i++)
            if (bits[PAGE] & (1 << i))
                for (p = pic + size * i, left = size; left > 0; left--, p++)
                    *p = ~*p;
        pic = NULL;
        vr_trnfm(vh, &std, &pics[n]);
        pic_ok[n] = 1;
    }
    return &pics[n];
}

static void make_pictures(void)
{
    char *at;
    long size;
    short i;

    if (planes != 4 || (pic_mem = malloc(2L * PIC_SIZE)) == NULL)
        return;
    for (i = 0, at = (char *)pic_mem; i < GRAPHS; i++, at += size)
    {
        pics[i].fd_w = (g[i].g_w + 15) & ~15;
        pics[i].fd_h = g[i].g_h;
        pics[i].fd_wdwidth = pics[i].fd_w / 16 + 1;     /* one more, for the last column's mask */
        pics[i].fd_w += 16;
        pics[i].fd_nplanes = 4;
        pics[i].fd_addr = at;
        size = 8L * pics[i].fd_wdwidth * pics[i].fd_h;
        if (at + size > (char *)pic_mem + PIC_SIZE)
            pics[i].fd_addr = NULL;     /* a large screen: column by column */
    }
}

static void graph(short n)
{
    short all, w = step(), x = g[n].g_x, y1 = g[n].g_y, y2 = y1 + g[n].g_h - 1, many = g[n].g_w / w, i, xy[8];
    MFDB screen;

    if (y1 < top)
        y1 = top;
    if (y2 > bottom)
        y2 = bottom;
    if (y2 < y1 || (!force && drawn[n] == moment))
        return;
    all = force || drawn[n] != moment - 1 || !whole(g[n].g_y, g[n].g_h);
    drawn[n] = whole(g[n].g_y, g[n].g_h) ? moment : 0;
    screen.fd_addr = NULL;
    xy[0] = x + w; xy[1] = xy[5] = LINE(y1); xy[2] = x + many * w - 1; xy[3] = xy[7] = LAST(y2);
    xy[4] = x; xy[6] = xy[2] - w;
    if (all && pics[n].fd_addr)
    {
        MFDB *from = picture(n, many);

        xy[0] = 0; xy[2] = many * w - 1; xy[6] = x + many * w - 1;
        xy[1] = y1 - g[n].g_y; xy[3] = y2 - g[n].g_y;
        vro_cpyfm(vh, S_ONLY, xy, from, &screen);
        return;
    }
    if (all)
    {
        for (i = 0; i < many; i++)
            column(n, x + i * w, g[n].g_y, HIST - many + i);
        return;
    }
    vro_cpyfm(vh, S_ONLY, xy, &screen, &screen);
    column(n, x + (many - 1) * w, g[n].g_y, HIST - 1);
}

/* the whole memory of the ST in one strip, from address 0 at the left */
static long phystop(void)
{
    return *(long *)0x42eL;
}

static void map(void)
{
    short x = 8, y = Y_MAP + 14, w = full - 10, h = 15, i, a, b, pen, last = -1;
    long end = Supexec(phystop), base, len;
    char *s, *t, line[24];

    if (!seen(Y_MAP, H_MAP))
        return;
    if ((s = kern("MEMMAP")) == NULL || (!force && !strcmp(s, old_map)))
        return;
    strcpy(old_map, s);
    if (!whole(y, h))
        old_map[0] = 0;
    fill(SYSTEM, x, y, w, h);
    while (*s)
    {
        base = strtol(s, &t, 16);
        len = strtol(t, &t, 10);
        while (*t == 'K' || *t == ' ')
            t++;
        if (!strncmp(t, "free", 4))
            pen = PAGE;
        else if (!strncmp(t, "pid", 3))
        {
            i = (short)atoi(t + 3);
            for (a = 0; a < nlist && list[a].pid != i; a++)
                ;
            pen = slot_pen[slot_of(a < nlist ? list[a].tgid : i)];
        }
        else
            pen = SYSTEM;
        if (base < end && pen != SYSTEM)
        {
            a = (short)((base >> 10) * w / (end >> 10));
            b = (short)(((base >> 10) + len) * w / (end >> 10));
            if (b > w)
                b = w;
            if (b > a)
            {
                fill(pen, x + a, y, b - a, h);
                if (pen == last && b - a > 2)       /* two neighbours */
                    fill(CARD, x + a, y, 1, h);
            }
            last = pen;
        }
        else
            last = -1;
        while (*t && *t != '\n')
            t++;
        s = *t ? t + 1 : t;
    }
    if (force)
    {
        y += h + 5;
        fill(SYSTEM, 8, y, 6, 6);    text(SOFT, 17, y, "system");
        fill(OTHER, 62, y, 6, 6);    text(SOFT, 71, y, "others");
        fill(SOFT, 116, y, 6, 6);    fill(PAGE, 117, y + 1, 4, 4); text(SOFT, 125, y, "free");
    }
    strcpy(line, "largest piece ");
    number(line + 14, mem_large, 5, 'K');
    news(15, SOFT, 3 + full - 5 - 20 * 6, Y_MAP + 34, line);
}

static void row(short i)
{
    short y = Y_LIST + 21 + i * 8, x = bar_x + bar_w + 3, cent, bar, k;
    long kb;
    char s[20];
    TASK *t = (i < nnow) ? &now[i] : NULL;

#define OLD old_row[i]
    if (!t)
    {
        if (OLD.pid != -2 || force)
            fill(CARD, 4, y, full - 2, 8);
        memset(&OLD, 0xff, sizeof OLD);
        if (whole(y, 8))
            OLD.pid = -2;
        return;
    }
    if (OLD.pid == -2 || force)
        memset(&OLD, 0xff, sizeof OLD);
    cent = (t->share + 5) / 10;
    bar = (short)((long)t->share * bar_w / 1000);
    k = slot_of(t->pid);
    if (strcmp(OLD.name, t->name) || (OLD.cent > 0) != (cent > 0))
    {
        strcpy(s, "         ");
        memcpy(s, t->name, strlen(t->name));
        text(cent ? INK : SOFT, 8, y, s);
        strcpy(OLD.name, t->name);
    }
    if (bar != OLD.bar || k != OLD.slot)
    {
        fill(slot_pen[k], bar_x, y + 1, bar, 5);
        fill(EDGE, bar_x + bar, y + 1, bar_w - bar, 5);
        OLD.bar = bar;
        OLD.slot = k;
    }
    if (cent != OLD.cent)
        text(cent ? INK : FAINT, x, y, number(s, OLD.cent = cent, 3, '%'));
    kb = t->mem / 1024;
    if (kb != OLD.kb)
        text(SOFT, x + 27, y, number(s, OLD.kb = kb, 6, 0));
    if (t->threads != OLD.threads)
        text(SOFT, x + 63, y, number(s, OLD.threads = t->threads, 5, 0));
    if (t->nice != OLD.nice)
        text(t->nice ? WARN : SOFT, x + 93, y, number(s, OLD.nice = t->nice, 5, 0));
    OLD.pid = t->pid;
    if (!whole(y, 8))
        memset(&OLD, 0xff, sizeof OLD);
}

/* ---- live: the processes with their threads ---- */

typedef struct
{
    short pid;                          /* -2: an empty line, -1: not known */
    char name[10];
    short parts, right;                 /* what its text says: per cent or seconds */
    unsigned char width[PARTS], state[DOTS];    /* 1: waits, 2: runs */
} LANE;
static LANE lane[LANES], lane_was[LANES];
static struct { short pid; unsigned long time; } live_was[MOST];
static short nlive, since_start, lane_x, lane_w, dots_x, left_out;
static unsigned long live_all;
static const short thread_pen[8] = { COOL, HOT, GOOD, TASK2, WARN, TASK5, TASK3, TASK4 };
static short *strip;                    /* the bars, as on a screen of 320 dots and 16 colours */
static MFDB strip_fdb;
#define BARS    180
static BLIT bars[BARS];
const BLIT *_blit_list;                 /* those of blit.s: see the Makefile */
long _blit_count, _blit_top, _blit_cache;

static void make_strip(void)
{
    lane_x = 60;
    dots_x = full - 2 - DOTS * 4;
    lane_w = dots_x - 34 - lane_x;
    if (lane_w > 250)
        lane_w = 250;                   /* a width is a byte */
    if (planes != 4 || desk.g_w > 320)
        return;
    strip = (short *)Mxalloc(160L * 8 * lanes, 0);      /* where the blitter sees it */
    if ((long)strip <= 0)
        strip = NULL;
    strip_fdb.fd_addr = strip;
    strip_fdb.fd_w = 320;
    strip_fdb.fd_h = lanes * 8;
    strip_fdb.fd_wdwidth = 20;
    strip_fdb.fd_nplanes = 4;
}

/* from now on: what was used before does not count */
static void live_begin(void)
{
    unsigned long c[3];

    nlive = 0;
    SPR_LIST(0, c, 1);
    live_all = c[0] + c[1] + c[2];
}

static void live_measure(void)
{
    static unsigned long used[MOST];
    unsigned long c[48], all = 0, most = 1, sum, t;
    short i, k, n, first = !nlive, v, x, at;
    LANE *l;

    n = (short)SPR_LIST(1, list, MOST);
    nlist = n = n > MOST ? MOST : n;
    k = (short)SPR_LIST(0, c, 16);
    for (i = 0; i < k * 3 && i < 48; i++)
        all += c[i];
    t = all - live_all;
    live_all = all;
    all = t;

    for (i = 0; i < n; i++)
    {
        t = list[i].user + list[i].sys;
        used[i] = since_start ? t : 0;
        if (!since_start)
        {
            k = (i < nlive && live_was[i].pid == list[i].pid) ? i : 0;      /* mostly in the same place */
            while (k < nlive && live_was[k].pid != list[i].pid)
                k++;
            if (k < nlive && t > live_was[k].time)
                used[i] = t - live_was[k].time;
            else if (k == nlive && !first)
                used[i] = t;            /* it is new */
        }
    }
    for (i = 0; i < n; i++)
    {
        live_was[i].pid = list[i].pid;
        live_was[i].time = list[i].user + list[i].sys;
    }
    nlive = n;
    if (since_start)                    /* the longest line is that of the process with the most time */
    {
        for (i = 0; i < n; i = k)
        {
            for (sum = 0, k = i; k < n && list[k].tgid == list[i].tgid; k++)
                sum += used[k];
            if (list[i].tgid > 0 && sum > most)
                most = sum;
        }
        all = most;
    }

    memset(lane, 0, sizeof *lane * lanes);
    left_out = 0;
    for (i = 0, l = lane; i < n; i = k)
    {
        for (k = i; k < n && list[k].tgid == list[i].tgid; k++)
            ;
        if (list[i].tgid <= 0)
            continue;
        if (l == lane + lanes)
        {
            left_out++;
            continue;
        }
        l->pid = list[i].tgid;
        strncpy(l->name, list[i].name, 8);
        l->parts = k - i;
        for (sum = 0, at = 0, v = 0; i < k; i++, v++)
        {
            sum += used[i];
            if (sum > all)
                sum = all;
            x = per(sum, all, lane_w);
            l->width[v < PARTS ? v : PARTS - 1] += x - at;
            at = x;
            if (v < DOTS)
                l->state[v] = list[i].state == 'R' ? 2 : 1;
        }
        l->right = since_start ? (sum / 200 > 32000 ? 32000 : (short)(sum / 200)) : per(sum, all, 100);
        l++;
    }
    for (; l < lane + lanes; l++)
        l->pid = -2;
}

static void live_text(short i, short y)
{
    LANE *l = &lane[i], *o = &lane_was[i];
    short all = o->pid < 0;
    char s[12];

    if (l->pid == -2)
    {
        if (o->pid != -2)
        {
            fill(CARD, 4, y, lane_x - 4, 8);
            fill(CARD, lane_x + lane_w, y, dots_x - lane_x - lane_w, 8);
        }
        return;
    }
    if (all || strcmp(o->name, l->name) || !o->right != !l->right)
    {
        strcpy(s, "        ");
        memcpy(s, l->name, strlen(l->name));
        text(l->right ? INK : SOFT, 8, y, s);
    }
    if (all || o->right != l->right)
    {
        if (!since_start)
            number(s, l->right, 3, '%');
        else if (l->right < 600)
            number(s, l->right, 3, 's');
        else
            number(s, l->right / 60, 3, 'm');
        text(l->right ? INK : FAINT, lane_x + lane_w + 5, y, s);
    }
}

static short same_bar(const LANE *l, const LANE *o)
{
    const short *a = (const short *)l->width, *b = (const short *)o->width;
    short n = l->parts;

    if (o->pid == -1 || (l->pid == -2) != (o->pid == -2) || n != o->parts)
        return 0;
    if (n > PARTS)
        n = PARTS;
    for (; n > 0; n -= 2)
        if (*a++ != *b++)
            return 0;
    return !memcmp(l->state, o->state, l->parts < DOTS ? l->parts : DOTS);
}

/* a rectangle: into the list for the blitter, or by the VDI; y in the lines below Y_LANE */
static short box(short n, short p, short x, short y, short w, short h)
{
    if (!strip)
        fill(p, x, Y_LANE + y, w, h);
    else
        n = blit_fill(bars, n, strip, x, y, w, h, bits[p]);
    return n;
}

/* a bar and the marks of its threads */
static short live_bar(short i, short n)
{
    LANE *l = &lane[i];
    short k, x = lane_x, y = i * 8 + 1, end = lane_x + lane_w;

    if (l->pid == -2 || lane_was[i].pid < 0)
    {
        n = box(n, CARD, lane_x, y - 1, lane_w, 8);
        n = box(n, CARD, dots_x, y - 1, DOTS * 4, 8);
    }
    if (l->pid == -2)
        return n;
    for (k = 0; k < PARTS && k < l->parts; k++)
        if (l->width[k])
        {
            n = box(n, thread_pen[k & 7], x, y, l->width[k], 5);
            x += l->width[k];
        }
    if (x < end)
    {
        n = box(n, PAGE, x, y, end - x, 5);
        n = box(n, EDGE, x, y + 2, end - x, 1);
    }
    n = box(n, CARD, dots_x, y, DOTS * 4, 5);
    for (k = 0; k < DOTS && k < l->parts; k++)
        n = l->state[k] == 2 ? box(n, thread_pen[k & 7], dots_x + k * 4, y, 3, 5)
                             : box(n, thread_pen[k & 7], dots_x + k * 4, y + 3, 3, 2);
    return n;
}

static void live_copy(short from, short to)
{
    MFDB screen;
    short xy[8], y1 = Y_LANE + from * 8, y2 = Y_LANE + to * 8 + 7;

    if (y1 < top)
        y1 = top;
    if (y2 > bottom)
        y2 = bottom;
    if (y2 < y1)
        return;
    screen.fd_addr = NULL;
    xy[0] = xy[4] = lane_x; xy[2] = xy[6] = lane_x + lane_w - 1;
    xy[1] = y1 - Y_LANE; xy[3] = y2 - Y_LANE;
    xy[5] = LINE(y1); xy[7] = LAST(y2);
    vro_cpyfm(vh, S_ONLY, xy, &strip_fdb, &screen);
    for (; from <= to; from++)          /* the marks change seldom */
        if (lane_was[from].pid < 0 || lane[from].parts != lane_was[from].parts || memcmp(lane[from].state, lane_was[from].state, DOTS))
        {
            xy[0] = xy[4] = dots_x; xy[2] = xy[6] = dots_x + DOTS * 4 - 1;
            vro_cpyfm(vh, S_ONLY, xy, &strip_fdb, &screen);
            break;
        }
}

static void live_show(void)
{
    static char moved[LANES];
    short i, y, n = 0, from;
    char s[24];

    if (!seen(Y_LIVE, h_live))
        return;
    if (force)
        for (i = 0; i < lanes; i++)
            lane_was[i].pid = -1;
    for (i = 0; i < lanes; i++)
        if ((moved[i] = seen(Y_LANE + i * 8, 8) && !same_bar(&lane[i], &lane_was[i])) != 0)
        {
            if (n > BARS - PARTS - DOTS - 6)
            {
                blit_run(bars, n);
                n = 0;
            }
            n = live_bar(i, n);
        }
    if (strip)
    {
        blit_run(bars, n);
        for (i = 0; i < lanes; i++)
            if (moved[i])
            {
                for (from = i; i + 1 < lanes && moved[i + 1]; i++)
                    ;
                live_copy(from, i);
            }
    }
    for (i = 0, y = Y_LANE; i < lanes; i++, y += 8)
        if (seen(y, 8) && (moved[i] || lane[i].right != lane_was[i].right || lane[i].pid != lane_was[i].pid))
        {
            live_text(i, y);
            lane_was[i] = lane[i];
            if (!whole(y, 8))
                lane_was[i].pid = -1;
        }
    strcpy(s, "        ");
    if (left_out)
    {
        number(s, left_out, 3, ' ');
        strcpy(s + 4, "more");
    }
    news(18, SOFT, 3 + full - 5 - 8 * 6, Y_LIVE + 4, s);
}


/* what changes; with 'force' all of it between top and bottom, for a strip that comes into view */
static void show(void)
{
    char s[40];
    short i, n, m = half + 6, right;

    if (seen(Y_CPU, H_CPU))
    {
        n = 100 - idle;
        big(n > 85 ? HOT : COOL, 9, Y_CPU + 14, 13, 24, n, &old_cpu);
        right = 3 + half - 5 - 9 * 6;
        strcpy(s, "user "); number(s + 5, user, 3, '%');
        news(0, COOL, right, Y_CPU + 14, s);
        strcpy(s, "sys  "); number(s + 5, kernel, 3, '%');
        news(1, HOT, right, Y_CPU + 22, s);
        number(s, nnow, 3, ' '); strcpy(s + 4, "tasks");
        news(2, SOFT, right, Y_CPU + 30, s);
        graph(G_CPU);

        n = used_mem();
        big(n > 85 ? WARN : GOOD, m + 6, Y_CPU + 14, 13, 24, n, &old_mem);
        right = 3 + full - 5 - 10 * 6;
        strcpy(s, "free "); number(s + 5, mem_free, 5, 0);
        news(3, INK, right, Y_CPU + 14, s);
        strcpy(s, "piece"); number(s + 5, mem_large, 5, 0);
        news(4, SOFT, right, Y_CPU + 22, s);
        strcpy(s, "all  "); number(s + 5, mem_all, 5, 0);
        news(5, SOFT, right, Y_CPU + 30, s);
        graph(G_MEM);
    }
    if (seen(Y_LIST, H_LIST))
    {
        strcpy(s, "up ");
        number(s + 3, up / 3600, 3, ':');
        number(s + 7, up / 60 % 60 + 100, 3, ':');
        number(s + 11, up % 60 + 100, 3, 0);
        s[7] = s[8]; s[8] = s[9]; s[9] = ':'; s[10] = s[12]; s[11] = s[13]; s[12] = 0;
        news(6, SOFT, 3 + full - 5 - 12 * 6, Y_LIST + 4, s);
        for (i = 0; i < ROWS; i++)
            if (seen(Y_LIST + 21 + i * 8, 8))
                row(i);
    }
    if (seen(Y_TASKS, H_TASKS))
    {
        short x = g[G_TASKS].g_x + g[G_TASKS].g_w + 5;

        for (i = 0; i <= SLOTS; i++)
        {
            short y = Y_TASKS + 14 + i * 9;

            if (force)
                fill(slot_pen[i], x, y, 6, 6);
            strcpy(s, "         ");
            n = hist[HIST - 1].part[i];
            if (i == SLOTS)
                memcpy(s, "others", 6);
            else
                memcpy(s, slot[i].name, strlen(slot[i].name));
            number(s + 8, n, 3, '%');
            news(7 + i, n ? INK : FAINT, x + 9, y, s);
        }
        graph(G_TASKS);
    }
    map();
    if (seen(Y_RATE, H_RATE))
    {
        number(s, rate, 5, '/'); s[6] = 's'; s[7] = 0;
        news(13, INK, 3 + half - 5 - 7 * 6, Y_RATE + 4, s);
        for (i = 0; i < 3; i++)
        {
            number(s, load[i] / 100, 2, '.');
            s[3] = '0' + load[i] / 10 % 10;
            s[4] = 0;
            news(i ? 15 + i : 14, load_pen[i], 3 + full - 5 - (14 - i * 5) * 6, Y_RATE + 4, s);
        }
        graph(G_RATE);
        graph(G_LOAD);
    }
    live_show();
}

/* the page's lines from y on are drawn anew */
static void paint(short y, short h)
{
    short xy[4], d;

    top = y;
    bottom = y + h - 1;
    if (top < sy)
        top = sy;
    if (bottom > sy + desk.g_h - 1)
        bottom = sy + desk.g_h - 1;
    if (bottom < top)
        return;
    xy[0] = desk.g_x; xy[2] = desk.g_x + desk.g_w - 1;
    xy[1] = LINE(top); xy[3] = LAST(bottom);
    vs_clip(vh, 1, xy);
    force = 1;
    fill(PAGE, 0, top, desk.g_w, h);
    card(3, Y_CPU, half, H_CPU, "PROCESSOR");
    card(half + 6, Y_CPU, full - half - 3, H_CPU, "MEMORY");
    text(SOFT, 9 + 48, Y_CPU + 32, "%");
    text(SOFT, half + 12 + 48, Y_CPU + 32, "%");
    card(3, Y_LIST, full, H_LIST, "PROCESSES");
    d = bar_x + bar_w + 3;
    text(FAINT, 8, Y_LIST + 13, "NAME");
    text(FAINT, bar_x, Y_LIST + 13, "CPU");
    text(FAINT, d + 27 + 24, Y_LIST + 13, "KB");
    text(FAINT, d + 63 + 12, Y_LIST + 13, "THR");
    text(FAINT, d + 93 + 6, Y_LIST + 13, "NICE");
    card(3, Y_TASKS, full, H_TASKS, "PROCESSOR, BY PROGRAM");
    card(3, Y_MAP, full, H_MAP, "MEMORY, FROM 0 TO THE TOP");
    card(3, Y_RATE, half, H_RATE, "TASK SWITCHES");
    card(half + 6, Y_RATE, full - half - 3, H_RATE, "LOAD");
    card(3, Y_LIVE, full, h_live, since_start ? "PROCESSES AND THREADS, SINCE THEIR START" : "PROCESSES AND THREADS, LIVE");
    show();
    force = 0;
    top = sy;
    bottom = sy + desk.g_h - 1;
    xy[1] = desk.g_y; xy[3] = desk.g_y + desk.g_h * zoom - 1;
    vs_clip(vh, 1, xy);
}

/* a picture of the page, from line 'above' to before line 'known': the others have not been seen yet */
static MFDB page;
static short above, known;

/* lines y to y + h - 1 of the page: from the screen into memory, or back */
static void keep(short y, short h, short back)
{
    MFDB screen;
    short xy[8];

    screen.fd_addr = NULL;
    xy[0] = xy[4] = 0;
    xy[2] = xy[6] = desk.g_w - 1;
    xy[1] = y * zoom; xy[3] = (y + h) * zoom - 1;
    xy[5] = LINE(y); xy[7] = xy[5] + h * zoom - 1;
    if (back)
        vro_cpyfm(vh, S_ONLY, xy, &page, &screen);
    else
    {
        short k, t;

        for (k = 0; k < 4; k++)
        {
            t = xy[k]; xy[k] = xy[k + 4]; xy[k + 4] = t;
        }
        vro_cpyfm(vh, S_ONLY, xy, &screen, &page);
    }
}

static void slide(short d)
{
    MFDB screen;
    short xy[8];

    screen.fd_addr = NULL;
    if (page.fd_addr)
        keep(d > 0 ? sy : sy + desk.g_h + d, d > 0 ? d : -d, 0);
    xy[0] = xy[4] = desk.g_x;
    xy[2] = xy[6] = desk.g_x + desk.g_w - 1;
    xy[1] = desk.g_y + (d > 0 ? d : 0) * zoom;
    xy[3] = desk.g_y + (desk.g_h + (d < 0 ? d : 0)) * zoom - 1;
    xy[5] = xy[1] - d * zoom;
    xy[7] = xy[3] - d * zoom;
    vro_cpyfm(vh, S_ONLY, xy, &screen, &screen);
    sy += d;
    top += d;
    bottom += d;
    if (page.fd_addr && (d > 0 ? sy + desk.g_h <= known : sy >= above))
        keep(d > 0 ? sy + desk.g_h - d : sy, d > 0 ? d : -d, 1);
    else
        paint(d > 0 ? sy + desk.g_h - d : sy, d > 0 ? d : -d);
    if (sy + desk.g_h > known)
        known = sy + desk.g_h;
    if (sy < above)
        above = sy;
}

/* line 'to' of the page goes to the top of the window: some lines at a time */
static void scroll_to(short to)
{
    static short most;                  /* lines at a time: more, if the machine has no blitter */
    short left, was_most = most;
    long t;

    if (to > tall - desk.g_h)
        to = tall - desk.g_h;
    if (to < 0)
        to = 0;
    if (to == sy)
        return;
#ifdef PROF
    long hz0 = Supexec(read_hz);
#endif
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    if (!most)
        most = page.fd_addr ? 8 : 48;
    while ((left = to - sy) != 0)
    {
        short d = left > most ? most : left < -most ? -most : left;

        if (left > 0 && sy + desk.g_h >= known)     /* the first time it is drawn, and not only moved */
        {
            slide(left > 48 ? 48 : left);
            continue;
        }
        if (left < 0 && sy <= above)
        {
            slide(left < -48 ? -48 : left);
            continue;
        }
        if (left > 0 && sy + desk.g_h + d > known)
            d = known - sy - desk.g_h;
        if (left < 0 && sy + d < above)
            d = above - sy;
        t = Supexec(read_hz);
        slide(d);
        if (!was_most && most == 8)
        {
            if (Supexec(read_hz) - t > 10)      /* 50 ms */
                most = 32;
            was_most = 1;
        }
    }
#ifdef PROF
    { FILE *f = fopen("C:\\DASH.LOG", "a"); fprintf(f, "%ld ms\n", (Supexec(read_hz) - hz0) * 5); fclose(f); }
#endif
    show();                             /* what has changed in the meantime */
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

static void make_page(void)
{
    page.fd_w = (desk.g_w + 15) & ~15;
    page.fd_h = tall * zoom;
    page.fd_wdwidth = page.fd_w / 16;
    page.fd_nplanes = planes;
    page.fd_addr = (tall > desk.g_h) ? malloc(2L * page.fd_wdwidth * planes * tall * zoom) : NULL;
    above = sy;
    known = sy + desk.g_h;
}

static void draw(short all)
{
    short most = 50, i;

    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    for (i = HIST - g[G_RATE].g_w / step(); i < HIST; i++)
        while (hist[i].rate > most && most < 12800)
            most *= 2;
    if (most != rate_top)
    {
        rate_top = most;
        pic_ok[G_RATE] = 0;
        drawn[G_RATE] = 0;
    }
    if (all)
        paint(sy, desk.g_h);
    else
        show();
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


/* ---- the program ---- */

static short shown(void)
{
    short many, mine, front, next;

    return !appl_getinfo(AI_WORKSPACE, &many, &mine, &front, &next) || mine == front;
}

static char title_desk[] = " DASHER ", title_file[] = " File ", title_view[] = " View ";
enum { M_ROOT, M_BAR, M_ACTIVE, M_T1, M_T2, M_T3, M_SCREEN, M_B1, M_ABOUT, M_L1, M_A1, M_A2, M_A3, M_A4, M_A5, M_A6,
       M_B2, M_QUIT, M_B3, M_TOP, M_BOTTOM, M_LIVE, M_SINCE, M_COUNT };
static OBJECT menu[M_COUNT];

static void ob(short i, short next, short head, short tail, short type, long spec, short x, short y, short w, short h)
{
    menu[i].ob_next = next; menu[i].ob_head = head; menu[i].ob_tail = tail; menu[i].ob_type = type;
    menu[i].ob_flags = menu[i].ob_state = 0; menu[i].ob_spec.index = spec;
    menu[i].ob_x = x; menu[i].ob_y = y; menu[i].ob_width = w; menu[i].ob_height = h;
}

static void make_menu(short w, short h, short full_w, short full_h)
{
    short i;

    ob(M_ROOT, -1, M_BAR, M_SCREEN, G_IBOX, 0, 0, 0, full_w, full_h);
    ob(M_BAR, M_SCREEN, M_ACTIVE, M_ACTIVE, G_BOX, 0x1100L, 0, 0, full_w, h + 2);
    ob(M_ACTIVE, M_BAR, M_T1, M_T3, G_IBOX, 0, 2 * w, 0, 20 * w, h + 3);
    ob(M_T1, M_T2, -1, -1, G_TITLE, (long)title_desk, 0, 0, 8 * w, h + 3);
    ob(M_T2, M_T3, -1, -1, G_TITLE, (long)title_file, 8 * w, 0, 6 * w, h + 3);
    ob(M_T3, M_ACTIVE, -1, -1, G_TITLE, (long)title_view, 14 * w, 0, 6 * w, h + 3);
    ob(M_SCREEN, M_ROOT, M_B1, M_B3, G_IBOX, 0, 0, h + 3, full_w, full_h - h - 3);
    ob(M_B1, M_B2, M_ABOUT, M_A6, G_BOX, 0xff1100L, 2 * w, 0, 20 * w, 8 * h);
    ob(M_ABOUT, M_L1, -1, -1, G_STRING, (long)"  About Dasher...", 0, 0, 20 * w, h);
    ob(M_L1, M_A1, -1, -1, G_STRING, (long)"--------------------", 0, h, 20 * w, h);
    menu[M_L1].ob_state = OS_DISABLED;
    for (i = M_A1; i <= M_A6; i++)
        ob(i, i < M_A6 ? i + 1 : M_B1, -1, -1, G_STRING, (long)"  ", 0, (i - M_A1 + 2) * h, 20 * w, h);
    ob(M_B2, M_B3, M_QUIT, M_QUIT, G_BOX, 0xff1100L, 10 * w, 0, 14 * w, h);
    ob(M_QUIT, M_B2, -1, -1, G_STRING, (long)"  Quit     ^Q", 0, 0, 14 * w, h);
    ob(M_B3, M_SCREEN, M_TOP, M_SINCE, G_BOX, 0xff1100L, 16 * w, 0, 20 * w, 4 * h);
    ob(M_TOP, M_BOTTOM, -1, -1, G_STRING, (long)"  Top          Home", 0, 0, 20 * w, h);
    ob(M_BOTTOM, M_LIVE, -1, -1, G_STRING, (long)"  Graphs          G", 0, h, 20 * w, h);
    ob(M_LIVE, M_SINCE, -1, -1, G_STRING, (long)"  Threads         T", 0, 2 * h, 20 * w, h);
    ob(M_SINCE, M_B3, -1, -1, G_STRING, (long)"  Since start     S", 0, 3 * h, 20 * w, h);
    menu[M_SINCE].ob_flags = OF_LASTOB;
}

/* the live part is on the screen */
static short live(void)
{
    return sy + desk.g_h > Y_LANE + 8;
}

static void go_live(void)
{
    if (!live())
        live_begin();
    scroll_to(Y_LIVE - 3);
}

/* its lines: since the start of each process, or only now */
static void since(void)
{
    since_start = !since_start;
    menu_icheck(menu, M_SINCE, since_start);
    go_live();
    live_begin();
    live_measure();
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    paint(Y_LIVE, h_live);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

/* low resolution, as shel_write() wants it: for the Falcon VsetMode()'s number, for an ST with a
 * monochrome monitor that of the screen there is */
static short resolution(void)
{
    long video = 0;
    short m;

    if (Getcookie(C__VDO, &video) == C_FOUND && (video >> 16) == 3)
    {
        m = VsetMode(-1);
        return WSO_MODE | 0x80 | (m & 0x30) | 2 | ((m & 0x10) ? 0x100 : 0);
    }
    m = Getrez();
    return (m == 2 || m == 6) ? 0 : WSO_MODE;
}

int main(int argc, char **argv)
{
    short in[11], out[57], msg[8], d, x, key, ev, i, whole_w, whole_h, bw, bh, done = 0, there = 0, mx, my, but, clicks;
    short tick = 0, asleep = 0, told;

    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-there"))
            there = 1;
    ap = appl_init();
    if (ap < 0)
        return 1;
    /* an empty workspace, that is shown at once; then this program goes there */
    if (!there && appl_getinfo(AI_WORKSPACE, &d, &d, &d, &x) && x)       /* there can be another one */
    {
        d = shel_write(SHW_WORKSPACE, WSO_OPEN, resolution(), "", "");
        if (d)
            shel_write(SHW_WORKSPACE, WSO_NAME, d, "Dasher", "");
        if (!d || !shel_write(SHW_WORKSPACE, WSO_MOVE, d, "", ""))
        {
            form_alert(1, "[1][There is not enough memory|for a workspace.][ OK ]");
            appl_exit();
            return 1;
        }
    }
    vh = graf_handle(&bw, &bh, &d, &d);
    for (i = 0; i < 10; i++)
        in[i] = 1;
    in[10] = 2;
    v_opnvwk(in, &vh, out);
    whole_w = out[0] + 1; whole_h = out[1] + 1;
    vq_extnd(vh, 1, out);
    planes = out[4];
    vsf_interior(vh, FIS_SOLID);
    vsf_perimeter(vh, 0);
    vst_alignment(vh, 0, 5, &d, &d);
    vst_height(vh, 4, &d, &d, &cw, &ch);        /* 6 x 6 */
    vswr_mode(vh, MD_REPLACE);
    told = shel_write(9, NM_APTERM | NM_SHOWN, 0, NULL, NULL) == 2;
    colours();
    make_menu(bw, bh, whole_w, whole_h);
    menu_bar(menu, 1);
    wind_get(0, WF_WORKXYWH, &desk.g_x, &desk.g_y, &desk.g_w, &desk.g_h);
    zoom = (planes == 1 && desk.g_h >= 360) ? 2 : 1;
    desk.g_h /= zoom;
    measure();
    layout();
    make_pictures();
    make_strip();
    sy = Y_LIVE - 3;                    /* it begins with the live part; Home or the space bar shows the rest */
    top = sy;
    bottom = sy + desk.g_h - 1;
    win = wind_create(0, desk.g_x, desk.g_y, desk.g_w, desk.g_h * zoom);
    wind_open(win, desk.g_x, desk.g_y, desk.g_w, desk.g_h * zoom);
    if (zoom > 1)
    {
        wind_update(BEG_UPDATE);
        graf_mouse(M_OFF, NULL);
        take_letters();
        graf_mouse(M_ON, NULL);
        wind_update(END_UPDATE);
    }
    graf_mouse(ARROW, NULL);
    live_begin();
    live_measure();
    measure();
    more();
    make_page();

    asleep = told && !shown();          /* it was left at once */
    while (!done)
    {
        ev = evnt_multi(asleep ? MU_MESAG : MU_MESAG | MU_KEYBD | MU_BUTTON | MU_TIMER, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, msg, live() ? LIVE : TICK,
                        &mx, &my, &but, &d, &key, &clicks);
        if (ev & MU_KEYBD)
            switch ((key >> 8) & 0xff)
            {
            case 0x48: scroll_to(sy - 16); break;       /* up */
            case 0x50: scroll_to(sy + 16); break;       /* down */
            case 0x47: scroll_to(0); break;             /* Home */
            case 0x39:                                  /* the space bar: the next screen */
                if (live())
                    scroll_to(0);
                else if (sy)
                    go_live();
                else
                    scroll_to(Y_LIVE - desk.g_h);
                break;
            case 0x22: scroll_to(Y_LIVE - desk.g_h); break;     /* G */
            case 0x14: go_live(); break;                /* T */
            case 0x1f: since(); break;                  /* S */
            case 0x01: done = 1; break;                 /* Esc */
            default:
                if ((key & 0xff) == 17)
                    done = 1;
            }
        if ((ev & MU_BUTTON) && my >= desk.g_y)         /* a click in the lower half goes down */
            scroll_to(my > desk.g_y + desk.g_h * zoom / 2 ? sy + desk.g_h - 1 : sy - desk.g_h + 1);
        if (ev & MU_MESAG)
            switch (msg[0])
            {
            case WM_REDRAW:
                draw(1);
                break;
            case WM_TOPPED:
                wind_set(win, WF_TOP, win, 0, 0, 0);
                break;
            case MN_SELECTED:
                if (msg[4] == M_QUIT)
                    done = 1;
                else if (msg[4] == M_ABOUT)
                    form_alert(1, "[1][Dasher for the ST|What SpriNT does, at a glance|(C) 2026 Francis C Bullen][ OK ]");
                menu_tnormal(menu, msg[3], 1);
                if (msg[4] == M_TOP)
                    scroll_to(0);
                else if (msg[4] == M_BOTTOM)
                    scroll_to(Y_LIVE - desk.g_h);
                else if (msg[4] == M_LIVE)
                    go_live();
                else if (msg[4] == M_SINCE)
                    since();
                break;
            case MS_SHOWN:                      /* the user has gone to another workspace, or is here again */
                asleep = !msg[3];
                if (!asleep)                    /* what was in between does not count */
                {
                    measure();
                    more();
                    live_begin();
                    live_measure();
                    tick = 0;
                }
                break;
            case AP_TERM:
                done = 1;
                break;
            }
        if ((ev & MU_TIMER) && !(ev & MU_MESAG) && !asleep && (told || shown()))
        {
            if (live())
            {
                live_measure();
                if (++tick < TICK / LIVE)
                {
                    wind_update(BEG_UPDATE);
                    v_hide_c(vh);
                    live_show();
                    v_show_c(vh, 1);
                    wind_update(END_UPDATE);
                    continue;
                }
                tick = 0;
            }
            measure();
            more();
            i = give_colours();
            remember();
            if (i)
                drawn[G_TASKS] = 0;
            draw(0);
        }
    }
    menu_bar(menu, 0);
    wind_close(win);
    wind_delete(win);
    v_clsvwk(vh);
    appl_exit();
    return 0;
}

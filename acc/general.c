/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * general.c - GENERAL.CPX: keyboard, mouse, bell, blitter, date and time.
 */
#include "kit.h"

#define Kbrate(a, b)    xbios(35, (int)(a), (int)(b))
#define Blitmode(m)     xbios(64, (int)(m))
#define Settime(t)      xbios(22, (long)(t))
#define Tgetdate()      ((UWORD)gemdos(0x2a))
#define Tsetdate(d)     gemdos(0x2b, (int)(d))
#define Tgettime()      ((UWORD)gemdos(0x2c))
#define Tsettime(t)     gemdos(0x2d, (int)(t))

typedef struct
{
    WORD magic;
    WORD delay, repeat;         /* in 1/50 s */
    WORD dclick;                /* 0 - 4 */
    WORD click, bell, blitter;
} SETTINGS;
K_FITS(SETTINGS);
#define MAGIC   0x5347

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static WORD has_blitter;

enum
{
    ROOT,
    T_DELAY, D_LESS, D_BASE, D_KNOB, D_MORE,
    T_REPEAT, R_LESS, R_BASE, R_KNOB, R_MORE,
    T_DCLICK, DC0, DC1, DC2, DC3, DC4,
    CLICK, BELL, BLIT,
    T_DATE, DATE, TIME,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static char d_text[8], r_text[8];
static char date[9], date_tmpl[] = "__.__.____", date_valid[] = "99999999";
static char time[5], time_tmpl[] = "__:__", time_valid[] = "9999";
static TEDINFO ted[4];

static void field(TEDINFO *t, char *text, char *tmpl, char *valid, WORD len, WORD tlen)
{
    k_text(t, text);
    t->te_ptmplt = tmpl;
    t->te_pvalid = valid;
    t->te_just = 0;
    t->te_txtlen = len;
    t->te_tmplen = tlen;
}


static void build(void)
{
    static char *digit[5] = { "0", "1", "2", "3", "4" };
    WORD i;

    k_text(ted, d_text);
    k_text(ted + 1, r_text);
    field(ted + 2, date, date_tmpl, date_valid, 9, 11);
    field(ted + 3, time, time_tmpl, time_valid, 5, 6);
    k_page(tree);
    k_slider(tree, T_DELAY, 8, "Key delay", ted);
    k_slider(tree, T_REPEAT, 30, "Key repeat", ted + 1);
    k_obj(tree, T_DCLICK, ROOT, G_STRING, 0, "Double click", 8, 54, 96, 16);
    for (i = 0; i < 5; i++)
        k_obj(tree, DC0 + i, ROOT, G_BUTTON, SELECTABLE | 0x0010 /* RBUTTON */, digit[i],
              112 + i * 28, 54, 22, 16);
    k_obj(tree, CLICK, ROOT, G_BUTTON, SELECTABLE, "Key click", 8, 80, 80, 16);
    k_obj(tree, BELL, ROOT, G_BUTTON, SELECTABLE, "Bell", 94, 80, 68, 16);
    k_obj(tree, BLIT, ROOT, G_BUTTON, SELECTABLE, "Blitter", 168, 80, 80, 16);
    k_obj(tree, T_DATE, ROOT, G_STRING, 0, "Date, time", 8, 108, 80, 16);
    k_obj(tree, DATE, ROOT, G_FTEXT, EDITABLE, ted + 2, 104, 108, 80, 16);
    k_obj(tree, TIME, ROOT, G_FTEXT, EDITABLE, ted + 3, 204, 108, 40, 16);
    k_buttons(tree, SAVE);
}


/* ---- the system's settings -------------------------------------------- */

static WORD con_and, con_or;

static long conterm(void)
{
    volatile UBYTE *p = (volatile UBYTE *)0x484;

    *p = (*p & con_and) | con_or;
    return *p;
}


static WORD dclick(WORD speed, WORD set)
{
    aes_in[0] = speed;
    aes_in[1] = set;
    return aes(26, 2, 1, 0);
}


static void read_system(SETTINGS *s)
{
    WORD v = Kbrate(-1, -1), c;

    con_and = 0xff;
    con_or = 0;
    c = (WORD)Supexec(conterm);
    s->magic = MAGIC;
    s->delay = (v >> 8) & 0xff;
    s->repeat = v & 0xff;
    s->dclick = dclick(0, 0);
    s->click = c & 1;
    s->bell = (c & 4) != 0;
    v = Blitmode(-1);
    has_blitter = (v & 2) != 0;
    s->blitter = v & 1;
}


static void set_system(const SETTINGS *s)
{
    Kbrate(s->delay, s->repeat);
    con_and = 0xff & ~5;
    con_or = (s->click ? 1 : 0) | (s->bell ? 4 : 0);
    Supexec(conterm);
    dclick(s->dclick, 1);
    if (Blitmode(-1) & 2)
        Blitmode(s->blitter ? 1 : 0);
}


/* ---- numbers as text --------------------------------------------------- */

static void digits(char *p, WORD v, WORD n)
{
    p[n] = '\0';
    while (n--)
    {
        p[n] = '0' + v % 10;
        v /= 10;
    }
}


static WORD number(const char *p, WORD n)
{
    WORD v = 0;

    while (n--)
    {
        if ((*p < '0') || (*p > '9'))
            return -1;
        v = v * 10 + *p++ - '0';
    }
    return v;
}


static WORD differ(const char *a, const char *b)
{
    while (*a && (*a == *b))
        a++, b++;
    return *a != *b;
}


/* 1/50 s as seconds */
static void seconds(char *p, WORD v)
{
    v *= 2;
    digits(p, v / 100, 1);
    p[1] = '.';
    digits(p + 2, v % 100, 2);
}

static void show_delay(void)
{
    seconds(d_text, now.delay);
}

static void show_repeat(void)
{
    seconds(r_text, now.repeat);
}


static void read_clock(void)
{
    UWORD d = Tgetdate(), t = Tgettime();

    digits(date, d & 31, 2);
    digits(date + 2, (d >> 5) & 15, 2);
    digits(date + 4, 1980 + (d >> 9), 4);
    digits(time, t >> 11, 2);
    digits(time + 2, (t >> 5) & 63, 2);
}


static WORD set_clock(void)
{
    static const char length[13] = { 0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    WORD d = number(date, 2), m = number(date + 2, 2), y = number(date + 4, 4);
    WORD h = number(time, 2), min = number(time + 2, 2);
    UWORD dd, tt;

    if ((m < 1) || (m > 12) || (d < 1) || (d > length[m]) || (y < 1980) || (y > 2099)
        || ((m == 2) && (d == 29) && (y & 3)) || (h < 0) || (h > 23) || (min < 0) || (min > 59))
        return 0;
    dd = ((y - 1980) << 9) | (m << 5) | d;
    tt = (h << 11) | (min << 5);
    Tsetdate(dd);
    Tsettime(tt);
    Settime(((long)dd << 16) | tt);     /* the keyboard's or the battery's */

    return 1;
}


/* ---- the form ---------------------------------------------------------- */

static void to_form(void)
{
    WORD i;

    k_put(tree, T_DELAY, now.delay, 1, 60, show_delay);
    k_put(tree, T_REPEAT, now.repeat, 1, 30, show_repeat);
    for (i = 0; i < 5; i++)
        k_state(tree, DC0 + i, i == now.dclick);
    k_state(tree, CLICK, now.click);
    k_state(tree, BELL, now.bell);
    k_state(tree, BLIT, now.blitter && has_blitter);
    if (!has_blitter)
        tree[BLIT].ob_state |= DISABLED;
}


static void from_form(void)
{
    WORD i;

    for (i = 0; i < 5; i++)
        if (tree[DC0 + i].ob_state & SELECTED)
            now.dclick = i;
    now.click = tree[CLICK].ob_state & SELECTED;
    now.bell = tree[BELL].ob_state & SELECTED;
    if (has_blitter)
        now.blitter = tree[BLIT].ob_state & SELECTED;
}


static char old_date[9], old_time[5];

static void other(WORD o)
{
    if (IS_SLIDER(o, T_DELAY))
        k_slide(tree, T_DELAY, o, &now.delay, 1, 60, 5, show_delay);
    else if (IS_SLIDER(o, T_REPEAT))
        k_slide(tree, T_REPEAT, o, &now.repeat, 1, 30, 5, show_repeat);
}


static WORD ok(void)
{
    from_form();
    if ((differ(date, old_date) || differ(time, old_time)) && !set_clock())
    {
        form_alert(1, "[1][This date or time|does not exist.|(day.month.year)][ OK ]");
        return 0;
    }
    strcpy(old_date, date);
    strcpy(old_time, time);
    set_system(&now);
    before = now;                           /* a Cancel after Save keeps it */

    return 1;
}


static void cancel(void)
{
    set_system(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [D_KNOB] = "Until a held key repeats, s",
    [R_KNOB] = "From one repeat to the next",
    [DC0] = "The slowest", [DC4] = "The quickest",
    [CLICK] = "A sound for every key", [BELL] = "Ctrl-G, and some alerts",
    [BLIT] = "Draw with the blitter chip",
    [DATE] = "Day, month and year",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    k_who();
    if (k_look)                 /* a tick is beside its text */
    {
        tree[CLICK].ob_width = 98;
        tree[BELL].ob_x = 106;
        tree[BELL].ob_width = 58;
    }
    read_system(&now);
    before = now;
    read_clock();
    strcpy(old_date, date);
    strcpy(old_time, time);
    to_form();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &now, sizeof(now));
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;

    x = xcpb;
    if (x->booting)
    {
        if (saved.magic == MAGIC)
            set_system(&saved);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

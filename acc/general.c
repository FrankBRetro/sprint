/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * general.c - GENERAL.CPX: keyboard, mouse, bell, blitter, date and time.
 */
#include "cpx.h"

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
#define MAGIC   0x5347

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static XCPB *x;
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
static TEDINFO ted[4] =
{
    { d_text, "", "", 3, 0, 2, 0x1180, 0, -1, 8, 1 },
    { r_text, "", "", 3, 0, 2, 0x1180, 0, -1, 8, 1 },
    { date, date_tmpl, date_valid, 3, 0, 0, 0x1180, 0, -1, 9, 11 },
    { time, time_tmpl, time_valid, 3, 0, 0, 0x1180, 0, -1, 5, 6 }
};

static void obj(WORD i, WORD parent, WORD type, WORD flags, void *spec, WORD ox, WORD oy, WORD w,
                WORD h)
{
    OBJECT *o = tree + i;

    o->ob_next = parent;
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = flags;
    o->ob_state = 0;
    o->ob_spec.ptr = spec;
    o->ob_x = ox;
    o->ob_y = oy;
    o->ob_width = w;
    o->ob_height = h;
    if (parent < 0)
        return;
    if (tree[parent].ob_head < 0)
        tree[parent].ob_head = i;
    else
        tree[tree[parent].ob_tail].ob_next = i;
    tree[parent].ob_tail = i;
}


static void slider(WORD i, WORD y, char *title, TEDINFO *t)
{
    obj(i, ROOT, G_STRING, 0, title, 8, y, 88, 16);
    obj(i + 1, ROOT, G_BOXCHAR, TOUCHEXIT, (void *)0x04ff1100L, 104, y, 16, 16);
    obj(i + 2, ROOT, G_BOX, TOUCHEXIT, (void *)0x00ff1111L, 121, y, 110, 16);
    obj(i + 3, i + 2, G_BOXTEXT, TOUCHEXIT, t, 0, 0, 40, 16);
    obj(i + 4, ROOT, G_BOXCHAR, TOUCHEXIT, (void *)0x03ff1100L, 232, y, 16, 16);
}


static void build(void)
{
    static char *digit[5] = { "0", "1", "2", "3", "4" };
    WORD i;

    obj(ROOT, -1, G_BOX, FL3DBAK, (void *)0x00001100L, 0, 0, 256, 176);
    slider(T_DELAY, 8, "Key delay", ted);
    slider(T_REPEAT, 30, "Key repeat", ted + 1);
    obj(T_DCLICK, ROOT, G_STRING, 0, "Double click", 8, 54, 96, 16);
    for (i = 0; i < 5; i++)
        obj(DC0 + i, ROOT, G_BUTTON, SELECTABLE | 0x0010 /* RBUTTON */, digit[i], 112 + i * 28, 54,
            22, 16);
    obj(CLICK, ROOT, G_BUTTON, SELECTABLE, "Key click", 8, 80, 80, 16);
    obj(BELL, ROOT, G_BUTTON, SELECTABLE, "Bell", 94, 80, 68, 16);
    obj(BLIT, ROOT, G_BUTTON, SELECTABLE, "Blitter", 168, 80, 80, 16);
    obj(T_DATE, ROOT, G_STRING, 0, "Date, time", 8, 108, 80, 16);
    obj(DATE, ROOT, G_FTEXT, EDITABLE, ted + 2, 104, 108, 80, 16);
    obj(TIME, ROOT, G_FTEXT, EDITABLE, ted + 3, 204, 108, 40, 16);
    obj(SAVE, ROOT, G_BUTTON, SELECTABLE | EXIT, "Save", 8, 148, 72, 18);
    obj(OK, ROOT, G_BUTTON, SELECTABLE | EXIT | DEFAULT, "OK", 92, 148, 72, 18);
    obj(CANCEL, ROOT, G_BUTTON, SELECTABLE | EXIT | LASTOB, "Cancel", 176, 148, 72, 18);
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

static void state(WORD i, WORD on)
{
    tree[i].ob_state = (tree[i].ob_state & ~SELECTED) | (on ? SELECTED : 0);
}


static void to_form(void)
{
    WORD i;

    x->sl_x(tree, D_BASE, D_KNOB, now.delay, 1, 60, show_delay);
    x->sl_x(tree, R_BASE, R_KNOB, now.repeat, 1, 30, show_repeat);
    for (i = 0; i < 5; i++)
        state(DC0 + i, i == now.dclick);
    state(CLICK, now.click);
    state(BELL, now.bell);
    state(BLIT, now.blitter && has_blitter);
    if (!has_blitter)
        tree[BLIT].ob_state |= DISABLED;
    state(SAVE, 0);
    state(OK, 0);
    state(CANCEL, 0);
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


static void slide(WORD first, WORD obj, WORD *v, WORD most, UPDATE f)
{
    MRETS m;
    WORD kx, ky, inc = 0;

    if (obj == first + 1)
        inc = -1;
    else if (obj == first + 4)
        inc = 1;
    else if (obj == first + 2)
    {
        graf_mkstate(&m);
        objc_offset(tree, first + 3, &kx, &ky);
        inc = (m.x < kx) ? -5 : 5;
        obj = -1;
    }
    else
    {
        x->sl_dragx(tree, first + 2, first + 3, 1, most, v, f);
        return;
    }
    x->sl_arrow(tree, first + 2, first + 3, obj, inc, 1, most, v, 1, f);
}


static int call(GRECT *work)
{
    WORD msg[8], o, done = 0, clock_ok;
    char old_date[9], old_time[5];

    read_system(&now);
    before = now;
    read_clock();
    strcpy(old_date, date);
    strcpy(old_time, time);
    to_form();
    tree[ROOT].ob_x = work->g_x;
    tree[ROOT].ob_y = work->g_y;
    objc_draw(tree, ROOT, 8, work);

    while (!done)
    {
        o = x->xform_do(tree, 0, msg);
        if (o == -1)
        {
            if (msg[0] == WM_CLOSED)
                o = OK;
            else if (msg[0] == AC_CLOSE)
                o = CANCEL;
            else
                continue;
            done = 1;
        }
        o &= 0x7fff;
        if ((o >= D_LESS) && (o <= D_MORE))
            slide(T_DELAY, o, &now.delay, 60, show_delay);
        else if ((o >= R_LESS) && (o <= R_MORE))
            slide(T_REPEAT, o, &now.repeat, 30, show_repeat);
        else if ((o == OK) || (o == SAVE))
        {
            from_form();
            clock_ok = 1;
            if (differ(date, old_date) || differ(time, old_time))
                clock_ok = set_clock();
            if (!clock_ok && !done)
                form_alert(1, "[1][This date or time|does not exist.|"
                              "(day.month.year)][ OK ]");
            else
            {
                set_system(&now);
                if ((o == SAVE) && x->alert(0))
                {
                    saved = now;
                    x->save(&saved, sizeof(saved));
                }
                before = now;   /* a Cancel after Save keeps it */
                if (o == OK)
                    done = 1;
            }
            state(o, 0);
            if (!done)
                objc_draw(tree, o, 0, work);
        }
        else if (o == CANCEL)
        {
            set_system(&before);
            done = 1;
        }
    }

    return 0;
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

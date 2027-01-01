/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * clock.c - CLOCK.CPX: date and time, UltraSatan's clock, and the year after
 * 1999 on machines without a clock chip.
 *
 * In SpriNT the kernel looks after all of that (src/clock.c), and we only tell
 * it the time.  For plain TOS, with this panel or Atari's, we set the keyboard
 * and the UltraSatan ourselves, and have SATCLOCK.PRG with us
 * (boot/satclock.c): the tick puts it into the AUTO folder.
 */
#include "kit.h"
#define US_NO_READ_KEYBOARD
#include "../src/usclock.h"

#define Settime(t)      xbios(22, (long)(t))
#define Ikbdws(n, p)    xbios(25, (int)(n), (void *)(p))
#define Tgetdate()      ((UWORD)gemdos(0x2a))
#define Tsetdate(d)     gemdos(0x2b, (int)(d))
#define Tgettime()      ((UWORD)gemdos(0x2c))
#define Tsettime(t)     gemdos(0x2d, (int)(t))
#define Dcreate(p)      gemdos(0x39, (char *)(p))
#define Fclose(h)       gemdos(0x3e, (int)(h))
#define Fdelete(p)      gemdos(0x41, (char *)(p))
#define Fattrib(p)      gemdos(0x43, (char *)(p), 0, 0)
#define Frename(a, b)   gemdos(0x56, 0, (char *)(a), (char *)(b))

/* SATCLOCK.PRG */
__asm__(
"       .text\n"
"       .even\n"
"       .globl  _satclock,_satclock_end\n"
"_satclock:\n"
"       .incbin \"../boot/satclock.prg\"\n"
"_satclock_end:\n"
"       .even\n");
extern const char satclock[], satclock_end[];

typedef struct
{
    WORD none;
} SETTINGS;
K_FITS(SETTINGS);
extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */

enum
{
    ROOT,
    T_DATE, DATE, TIME,
    T_SAT, V_SAT,
    T_FIX, V_FIX,
    FIX, NOTE,
    READ,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static char date[9], date_tmpl[] = "__.__.____", date_valid[] = "99999999";
static char time[5], time_tmpl[] = "__:__", time_valid[] = "9999";
static char old_date[9], old_time[5];
static char v_sat[20], v_fix[20];
static TEDINFO ted[2];

static WORD sprint;             /* SpriNT runs */
static WORD chip;               /* the machine has a clock of its own */
static WORD works;              /* SATCLOCK.PRG is in memory */
static WORD had;                /* it is in the AUTO folder */
static unsigned long from_satan, setting;
static char prg[] = "C:\\AUTO\\SATCLOCK.PRG", prx[] = "C:\\AUTO\\SATCLOCK.PRX";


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
    field(ted, date, date_tmpl, date_valid, 9, 11);
    field(ted + 1, time, time_tmpl, time_valid, 5, 6);
    k_page(tree);
    k_obj(tree, T_DATE, ROOT, G_STRING, 0, "Date, time", 8, 10, 80, 16);
    k_obj(tree, DATE, ROOT, G_FTEXT, EDITABLE, ted, 104, 10, 80, 16);
    k_obj(tree, TIME, ROOT, G_FTEXT, EDITABLE, ted + 1, 204, 10, 40, 16);
    k_obj(tree, T_SAT, ROOT, G_STRING, 0, "UltraSatan", 8, 38, 80, 16);
    k_obj(tree, V_SAT, ROOT, G_STRING, 0, v_sat, 104, 38, 144, 16);
    k_obj(tree, T_FIX, ROOT, G_STRING, 0, "Year fix", 8, 60, 80, 16);
    k_obj(tree, V_FIX, ROOT, G_STRING, 0, v_fix, 104, 60, 144, 16);
    k_obj(tree, FIX, ROOT, G_BUTTON, SELECTABLE, "Year fix for TOS in AUTO", 8, 90, 240, 16);
    k_obj(tree, NOTE, ROOT, G_STRING, 0, "works from the next start on", 16, 112, 224, 16);
    k_obj(tree, READ, ROOT, G_BUTTON, SELECTABLE | EXIT, "Read", 8, 150, 72, 18);
    k_buttons(tree, SAVE);
    tree[SAVE].ob_flags |= HIDETREE;        /* there is nothing to keep for the next start */
}


/* ---- the clocks --------------------------------------------------------- */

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


/* in supervisor mode: is SATCLOCK.PRG in memory, and where the machine started from */
static long look(void)
{
    long *v = *(long **)0xb8;

    works = 0;
    while (!((long)v & 1) && (v[-3] == 0x58425241L))        /* XBRA */
    {
        if (v[-2] == 0x5370436CL)                           /* SpCl */
            works = 1;
        v = (long *)v[-1];
    }
    prg[0] = prx[0] = 'A' + *(WORD *)0x446;
    from_satan = 0;
    if (!sprint && !chip && us_find())
        from_satan = us_read();

    return 0;
}


static void look_round(void)
{
    long v = 0;

    sprint = (x->getcookie(0x53707254L, &v) != 0);          /* SprT */
    v = 0;
    x->getcookie(0x5F4D4348L, &v);                          /* _MCH */
    us_ste = (v >> 16) == 1;
    chip = ((v >> 16) > 1) || (v == 0x00010010L);           /* Mega STE, TT, Falcon */
    Supexec(look);

    if (sprint)
    {
        v = -1;
        if (chip)
            strcpy(v_sat, "not needed");
        else if (!x->getcookie(0x53617443L, &v))            /* SatC, from the kernel */
            strcpy(v_sat, "not known");
        else
            strcpy(v_sat, (v < 0) ? "not found" : "set with the clock");
    }
    else if (chip)
        strcpy(v_sat, "not needed");
    else if (from_satan)
    {
        UWORD d = (UWORD)(from_satan >> 16), t = (UWORD)from_satan;

        digits(v_sat, d & 31, 2);
        v_sat[2] = '.';
        digits(v_sat + 3, (d >> 5) & 15, 2);
        v_sat[5] = '.';
        digits(v_sat + 6, 1980 + (d >> 9), 4);
        v_sat[10] = ' ';
        v_sat[11] = ' ';
        digits(v_sat + 12, t >> 11, 2);
        v_sat[14] = ':';
        digits(v_sat + 15, (t >> 5) & 63, 2);
    }
    else
        strcpy(v_sat, (us_id < 0) ? "not found" : "not set");
    strcpy(v_fix, chip ? "not needed" : sprint ? "SpriNT does it" : works ? "is working" : "not loaded");

    had = Fattrib(prg) >= 0;
    k_state(tree, FIX, had);
    if (chip && !had)
        tree[FIX].ob_state |= DISABLED;
}


/* the UltraSatan's if it has one: without the fix GEMDOS may be wrong */
static void read_clock(void)
{
    UWORD d = Tgetdate(), t = Tgettime();

    if (from_satan)
    {
        d = (UWORD)(from_satan >> 16);
        t = (UWORD)from_satan;
    }
    digits(date, d & 31, 2);
    digits(date + 2, (d >> 5) & 15, 2);
    digits(date + 4, 1980 + (d >> 9), 4);
    digits(time, t >> 11, 2);
    digits(time + 2, (t >> 5) & 63, 2);
    strcpy(old_date, date);
    strcpy(old_time, time);
}


static long set_satan(void)
{
    return us_write(setting);
}


/* 0: there is no such date; -1: the UltraSatan does not take it */
static WORD set_clock(void)
{
    static const char length[13] = { 0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    static unsigned char cmd[7];
    WORD d = number(date, 2), m = number(date + 2, 2), y = number(date + 4, 4);
    WORD h = number(time, 2), min = number(time + 2, 2);
    UWORD dd, tt;

    if ((m < 1) || (m > 12) || (d < 1) || (d > length[m]) || (y < 1980) || (y > 2079)
        || ((m == 2) && (d == 29) && (y & 3)) || (h < 0) || (h > 23) || (min < 0) || (min > 59))
        return 0;
    dd = ((y - 1980) << 9) | (m << 5) | d;
    tt = (h << 11) | (min << 5);
    setting = ((unsigned long)dd << 16) | tt;
    Tsetdate(dd);
    Tsettime(tt);
    Settime(setting);
    if (sprint || chip)
        return 1;
    us_to_packet(cmd, setting);             /* without the fix, the ROM has put the wrong year there */
    Ikbdws(6, cmd);
    if ((us_id >= 0) && Supexec(set_satan))
        return -1;

    return 1;
}


/* ---- SATCLOCK.PRG in the AUTO folder ------------------------------------ */

static WORD put_fix(void)
{
    long n = satclock_end - satclock, r;
    WORD h;

    prg[7] = '\0';
    Dcreate(prg);                           /* (it mostly is there) */
    prg[7] = '\\';
    h = (WORD)Fcreate(prg, 0);
    if (h < 0)
        return 0;
    r = Fwrite(h, n, satclock);
    Fclose(h);
    if (r == n)
        return 1;
    Fdelete(prg);

    return 0;
}


static WORD change_fix(WORD on)
{
    if (on)
        return put_fix();
    Fdelete(prx);

    return Frename(prg, prx) == 0;
}


/* ---- the form ----------------------------------------------------------- */

static void other(WORD o)
{
    if (o != READ)
        return;
    look_round();
    read_clock();
    k_state(tree, READ, 0);
    k_redraw(tree, ROOT);
}


static WORD ok(void)
{
    WORD on = (tree[FIX].ob_state & SELECTED) != 0, r;

    if (differ(date, old_date) || differ(time, old_time))
    {
        r = set_clock();
        if (!r)
        {
            form_alert(1, "[1][This date or time|does not exist.|(day.month.year)][ OK ]");
            return 0;
        }
        if (r < 0)
            form_alert(1, "[1][The UltraSatan does not|take the time.][ OK ]");
    }
    strcpy(old_date, date);
    strcpy(old_time, time);
    if (on != had)
    {
        if (!change_fix(on))
        {
            form_alert(1, "[1][The AUTO folder|cannot be written.][ OK ]");
            return 0;
        }
        had = on;
    }

    return 1;
}


static void cancel(void)
{
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [DATE] = "Day, month and year",
    [TIME] = "Hours and minutes",
    [FIX] = "SATCLOCK.PRG, without SpriNT",
    [READ] = "What the clocks say now",
};


static int call(GRECT *work)
{
    k_hints = hints;
    k_who();
    look_round();
    read_clock();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &saved, sizeof(saved));
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;

    x = xcpb;
    if (x->booting)
        return (CPXINFO *)1L;
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

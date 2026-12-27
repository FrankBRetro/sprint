/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * programs.c - PROGRAMS.CPX: which version of a program starts
 * (shel_write(0x57, 5): WSO_SETTING in aesdefs.h of our AES)
 */
#include "kit.h"

#define MAGIC   0x5350
#define N       1

#define A_SPIDE     15          /* AIS_SPIDE */

typedef struct
{
    WORD magic;
    WORD on[N];
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;

enum
{
    ROOT,
    WHOLE, T1, T2, T3, T4,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];


static void build(void)
{
    static char *const text[] =
    {
        "Programs that are made with", "SpIDE have themes, and one can",
        "see through them.  For one", "alone: Properties, in Apps."
    };
    WORD i;

    k_page(tree);
    k_obj(tree, WHOLE, ROOT, G_BUTTON, SELECTABLE, "Start SpIDE versions", 8, 12, 240, 18);
    for (i = 0; i < 4; i++)
        k_obj(tree, T1 + i, ROOT, G_STRING, 0, text[i], 8, 46 + i * 18, 240, 16);
    k_buttons(tree, SAVE);
}


static WORD number(WORD i)
{
    return A_SPIDE;
}


/* returns 0 if this AES does not know it, else 0x100 | value */
static WORD setting(WORD which, WORD v)
{
    return ws_call(5, (which << 8) | (v & 0xff));
}


/* 0: another AES */
static WORD read_system(SETTINGS *s)
{
    WORD i, v;

    aes_in[0] = 0x5753;         /* appl_getinfo(): is there this kind of shel_write()? */
    if (aes(130, 1, 5, 0) != 1)
        return 0;
    s->magic = MAGIC;
    for (i = 0; i < N; i++)
    {
        v = setting(number(i), 0xff);
        if ((v & 0xff00) != 0x100)
            return 0;
        s->on[i] = v & 1;
    }

    return 1;
}


static void set_system(const SETTINGS *s)
{
    WORD i;

    for (i = 0; i < N; i++)
        setting(number(i), s->on[i] != 0);
}


static void to_form(void)
{
    WORD i;

    for (i = 0; i < N; i++)
        k_state(tree, WHOLE + i, now.on[i]);
}


static void other(WORD o)
{
}


static WORD ok(void)
{
    WORD i;

    for (i = 0; i < N; i++)
        now.on[i] = (tree[WHOLE + i].ob_state & SELECTED) != 0;
    set_system(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    set_system(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [WHOLE] = "Off: the standard ones",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    k_who();
    if (!read_system(&now))
    {
        form_alert(1, "[1][This needs a newer AES|of SpriNT.][ OK ]");
        return 0;
    }
    before = now;
    to_form();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &now, sizeof(now));
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;
    SETTINGS s;

    x = xcpb;
    if (x->booting)
    {
        if ((saved.magic == MAGIC) && read_system(&s))
            set_system(&saved);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

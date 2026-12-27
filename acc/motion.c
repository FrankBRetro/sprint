/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * motion.c - MOTION.CPX: how windows move, and what is drawn on the way
 * (shel_write(0x57, 5): WSO_SETTING in aesdefs.h of our AES)
 */
#include "kit.h"

#define MAGIC   0x534d
#define N       6

/* the numbers of these settings: AIS_xxx */
#define A_OPAQUE    6
#define A_FLY       9
#define A_SNAP      10
#define A_GROW      11
#define A_SOLID     12
#define A_SIZING    13
#define A_SCROLL    14

typedef struct
{
    WORD magic;
    WORD on[N];
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static WORD has_layers;

enum
{
    ROOT,
    WHOLE, SIZING, SCROLL, SNAP, GROW, FLY,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];


static void build(void)
{
    static char *text[N] =
    {
        "Move the whole window", "Draw while its size changes", "Scroll while a slider moves",
        "Windows on whole bytes",
        "Boxes that grow and shrink", "Waves and flying windows"
    };
    WORD i;

    k_page(tree);
    for (i = 0; i < N; i++)
        k_obj(tree, WHOLE + i, ROOT, G_BUTTON, SELECTABLE, text[i], 8, 6 + i * 22, 240, 18);
    k_buttons(tree, SAVE);
}


/* windows that are layers have a setting of their own for the first one */
static WORD number(WORD i)
{
    static const WORD which[N] = { A_SOLID, A_SIZING, A_SCROLL, A_SNAP, A_GROW, A_FLY };

    return ((i == 0) && has_layers) ? A_OPAQUE : which[i];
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
    has_layers = ws_call(7, 0xff) != 0;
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
    if (!has_layers)
        tree[FLY].ob_state = DISABLED;
}


static void other(WORD o)
{
}


static WORD ok(void)
{
    WORD i;

    for (i = 0; i < (has_layers ? N : N - 1); i++)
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
    [WHOLE] = "Off: only its outline", [SIZING] = "Off: only its outline",
    [SCROLL] = "Off: when you let go",
    [SNAP] = "Text is drawn faster", [GROW] = "Off: windows open at once",
    [FLY] = "Off: all is there at once",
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

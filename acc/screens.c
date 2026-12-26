/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * screens.c - SCREENS.CPX: workspaces, windows and dialogs of our AES
 * (shel_write(0x57, 5): WSO_SETTING in its aesdefs.h), and how much more of the
 * processor the workspace that is shown gets (SpriNT, GEMDOS 0x1f6).
 */
#include "kit.h"

#define spr_setting(w, v)   gemdos(0x1f6, (int)(w), (int)(v))
#define SET_VERSION 0
#define SET_BOOST   2

#define MAGIC   0x5343
#define N_AES   4
#define LAYERS  3               /* only in SpriNTtoMac, and in an AES that knows it */

typedef struct
{
    WORD magic;
    WORD boost;                 /* 0 - 2 */
    WORD aes[N_AES];            /* gadgets, dialogs, keys, layers */
} SETTINGS;

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static WORD has_boost, has_layers;

enum
{
    ROOT,
    T1, T_BOOST, B0, B1, B2,
    T2, A0, A1, A2, A3,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];


static void build(void)
{
    static char *boost[3] = { "None", "Some", "Much" };
    static char *text[N_AES] = { "Depth and iconify gadgets", "Dialogs let others go on",
                                 "Control-Alternate-1, 2...", "Windows as layers" };
    WORD i;

    k_page(tree);
    k_obj(tree, T1, ROOT, G_STRING, 0, "The workspace that is shown", 8, 6, 240, 16);
    k_obj(tree, T_BOOST, ROOT, G_STRING, 0, "goes first:", 8, 24, 96, 16);
    for (i = 0; i < 3; i++)
        k_obj(tree, B0 + i, ROOT, G_BUTTON, SELECTABLE | 0x0010 /* RBUTTON */, boost[i],
              104 + i * 50, 24, 44, 16);
    k_obj(tree, T2, ROOT, G_STRING, 0, "Windows, dialogs, keys", 8, 48, 240, 16);
    for (i = 0; i < N_AES; i++)
        k_obj(tree, A0 + i, ROOT, G_BUTTON, SELECTABLE, text[i], 8, 66 + i * 20, 240, 16);
    k_buttons(tree, SAVE);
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
    long r;

    /* appl_getinfo(0x5753): is there this kind of shel_write()? */
    aes_in[0] = 0x5753;
    if (aes(130, 1, 5, 0) != 1)
        return 0;
    s->magic = MAGIC;
    for (i = 0; i < N_AES; i++)
    {
        v = setting(i, 0xff);
        if (i == LAYERS)
        {
            has_layers = ((v & 0xff00) == 0x100) && (ws_call(7, 0xff) != 0);
            if (!has_layers)
                v = 0x101;
        }
        if ((v & 0xff00) != 0x100)
            return 0;
        s->aes[i] = v & 1;
    }
    r = spr_setting(SET_VERSION, -1);
    has_boost = (r > 0) && (r < 0x1000);
    s->boost = has_boost ? (WORD)spr_setting(SET_BOOST, -1) : 0;

    return 1;
}


static void set_system(const SETTINGS *s)
{
    WORD i;

    for (i = 0; i < (has_layers ? N_AES : LAYERS); i++)
        if ((setting(i, 0xff) & 1) != (s->aes[i] != 0))
            setting(i, s->aes[i] != 0);
    if (has_boost)
        spr_setting(SET_BOOST, s->boost);
}


static void to_form(void)
{
    WORD i;

    for (i = 0; i < 3; i++)
    {
        k_state(tree, B0 + i, i == now.boost);
        if (!has_boost)
            tree[B0 + i].ob_state |= DISABLED;
    }
    for (i = 0; i < N_AES; i++)
        k_state(tree, A0 + i, now.aes[i]);
    if (!has_layers)
        tree[A0 + LAYERS].ob_state |= DISABLED;
}


static void other(WORD o)
{
    (void)o;
}


static WORD ok(void)
{
    WORD i;

    for (i = 0; i < 3; i++)
        if (tree[B0 + i].ob_state & SELECTED)
            now.boost = i;
    for (i = 0; i < N_AES; i++)
        now.aes[i] = tree[A0 + i].ob_state & SELECTED;
    set_system(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    set_system(&before);
}


static int call(GRECT *work)
{
    if (!read_system(&now))
    {
        form_alert(1, "[1][This AES has no workspaces.][ OK ]");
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

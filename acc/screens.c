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

#define MAGIC   0x5344
#define N_AES   4
#define N_SOLID 4
#define LAYERS  3               /* only in SpriNTtoMac, and in an AES that knows it */

typedef struct
{
    WORD magic;
    WORD boost;                 /* 0 - 2 */
    WORD aes[N_AES];            /* gadgets, dialogs, keys, layers */
    WORD solid[N_SOLID];        /* menus, dialogs, windows of programs, backgrounds that they bring: how opaque, 10 - 100 */
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static WORD has_boost, has_layers, sliders;      /* how many sliders this AES knows */
static const WORD number[N_SOLID] = { 4, 5, 8, 18 };    /* of these settings: AIS_MENUS, _BOXES, _WINDOWS, _BACKDROP */

enum
{
    ROOT,
    T_BOOST, B0, B1, B2,
    A0, A1, A2, A3,
    MENUS, BOXES = MENUS + K_MORE + 1, WINS = BOXES + K_MORE + 1, DESKS = WINS + K_MORE + 1,
    SAVE = DESKS + K_MORE + 1,
    OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted[N_SOLID];
static char percent[N_SOLID][8];


static void build(void)
{
    static char *boost[3] = { "None", "Some", "Much" };
    static char *text[N_AES] = { "More gadgets", "Free dialogs", "Ctrl-Alt-1, 2", "Layers" };
    WORD i;

    k_page(tree);
    k_obj(tree, T_BOOST, ROOT, G_STRING, 0, "Shown first:", 8, 4, 96, 16);
    for (i = 0; i < 3; i++)
        k_obj(tree, B0 + i, ROOT, G_BUTTON, SELECTABLE | 0x0010 /* RBUTTON */, boost[i],
              108 + i * 48, 4, 44, 16);
    for (i = 0; i < N_AES; i++)
        k_obj(tree, A0 + i, ROOT, G_BUTTON, SELECTABLE, text[i], 8 + (i & 1) * 122, 26 + (i >> 1) * 20, 118, 16);
    k_text(ted, percent[0]);
    k_text(ted + 1, percent[1]);
    k_text(ted + 2, percent[2]);
    k_text(ted + 3, percent[3]);
    k_slider(tree, MENUS, 68, "Menus", ted);
    k_slider(tree, BOXES, 87, "Dialogs", ted + 1);
    k_slider(tree, WINS, 106, "Windows", ted + 2);
    k_slider(tree, DESKS, 125, "Backgrounds", ted + 3);
    k_buttons(tree, SAVE);
}


/* the sliders: how solid they are; only where windows can be layers */
static void show(WORD i)
{
    WORD v = now.solid[i];
    char *d = percent[i];

    if (i >= sliders)
        *d++ = '-';
    else
    {
        if (v >= 100)
            *d++ = '1';
        *d++ = '0' + (v / 10) % 10;
        *d++ = '0' + v % 10;
        *d++ = '%';
    }
    *d = '\0';
}


static void show_menus(void)
{
    show(0);
}


static void show_boxes(void)
{
    show(1);
}


static void show_windows(void)
{
    show(2);
}


static void show_desks(void)
{
    show(3);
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
    for (sliders = 0; has_layers && (sliders < N_SOLID); sliders++)
        if ((setting(number[sliders], 0xff) & 0xff00) != 0x100)
            break;
    for (i = 0; i < N_SOLID; i++)
        s->solid[i] = (i < sliders) ? setting(number[i], 0xff) & 0xff : 100;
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
    for (i = 0; i < sliders; i++)
        if ((s->solid[i] >= 10) && (s->solid[i] <= 100))
            setting(number[i], s->solid[i]);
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
    k_put(tree, MENUS, now.solid[0], 10, 100, show_menus);
    k_put(tree, BOXES, now.solid[1], 10, 100, show_boxes);
    k_put(tree, WINS, now.solid[2], 10, 100, show_windows);
    k_put(tree, DESKS, now.solid[3], 10, 100, show_desks);
}


static void other(WORD o)
{
    if (!has_layers)
        return;
    if (IS_SLIDER(o, MENUS))
        k_slide(tree, MENUS, o, &now.solid[0], 10, 100, 10, show_menus);
    else if (IS_SLIDER(o, BOXES))
        k_slide(tree, BOXES, o, &now.solid[1], 10, 100, 10, show_boxes);
    else if (IS_SLIDER(o, WINS) && (sliders > 2))
        k_slide(tree, WINS, o, &now.solid[2], 10, 100, 10, show_windows);
    else if (IS_SLIDER(o, DESKS) && (sliders > 3))
        k_slide(tree, DESKS, o, &now.solid[3], 10, 100, 10, show_desks);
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


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [B0] = "All workspaces are equal", [B1] = "The one in front is quicker", [B2] = "It comes before all others",
    [A0] = "Iconify, and to the back", [A1] = "Dialogs do not block others",
    [A2] = "Keys go to that workspace", [A3] = "Windows can be seen through",
    [MENUS + K_BASE] = "How solid menus are", [BOXES + K_BASE] = "How solid dialogs are",
    [WINS + K_BASE] = "How solid windows are",
    [DESKS + K_BASE] = "Of programs with own desktops",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    k_who();
    if (k_look)                 /* with a tick there is less room */
    {
        tree[A2].ob_spec.string = "Ctrl-Alt-n";
    }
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

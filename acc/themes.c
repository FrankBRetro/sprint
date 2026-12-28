/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * themes.c - THEMES.CPX: how the title bars of windows look, on SpriNTtoMac, where
 * windows are layers (AIS_THEME of our AES), and whether windows are dragged as they
 * are (AIS_OPAQUE).  A workspace can have a theme of its own (WSO_THEME).  How much one sees through menus and dialogs is in SCREENS.CPX.
 */
#include "kit.h"

#define MAGIC       0x5448
#define AIS_OPAQUE  6
#define AIS_FLY     9
#define AIS_THEME   7
#define AIS_LETTERS 17
#define WSO_THEME   19          /* 0: as the others, n: theme n - 1; 0xfe reads the one of the others */
#define N_THEMES    10
#define N_FONTS     3

typedef struct
{
    WORD magic;
    WORD theme;
    WORD opaque;
    WORD fly;                           /* windows fly away when a program is hidden, and back */
    WORD letters;                       /* the system font: 0 as on the ST, 1 finer, 2 and bold; 1 more */
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;
static WORD here, here_before;  /* WSO_THEME: this workspace's own; not saved, as it goes with that */

enum
{
    ROOT,
    T_THEME, B_THEME, B_HERE, T_FONT, B_FONT, B_OPAQUE, B_FLY, T_1, T_2, SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted, ted2;
static char name[20], fname[20];
static char *themes[N_THEMES] =
{
    "  GEM ", "  Haiku ", "  Windows 95 ", "  Amiga 1.3 ", "  Amiga 3 ",
    "  Classic Mac ", "  Platinum ", "  Aqua ", "  NeXTSTEP ", "  RISC OS "
};
static char *fonts[N_FONTS] = { "  Atari ", "  Smooth ", "  Smooth, bold " };


/* returns 0 if this AES does not know it, else 0x100 | value */
static WORD setting(WORD which, WORD v)
{
    return ws_call(5, (which << 8) | (v & 0xff));
}


static void build(void)
{
    k_page(tree);
    k_obj(tree, T_THEME, ROOT, G_STRING, 0, "Title bars:", 8, 14, 88, 16);
    k_text(&ted, name);
    k_popbutton(tree, B_THEME, &ted, 104, 12, 128);
    k_obj(tree, B_HERE, ROOT, G_BUTTON, SELECTABLE, "Only in this workspace", 8, 34, 240, 16);
    k_obj(tree, T_FONT, ROOT, G_STRING, 0, "Letters:", 8, 58, 88, 16);
    k_text(&ted2, fname);
    k_popbutton(tree, B_FONT, &ted2, 104, 56, 128);
    k_obj(tree, B_OPAQUE, ROOT, G_BUTTON, SELECTABLE, "Drag windows as they are", 8, 80, 240, 16);
    k_obj(tree, B_FLY, ROOT, G_BUTTON, SELECTABLE, "Hide and show them in motion", 8, 98, 240, 16);
    k_obj(tree, T_1, ROOT, G_STRING, 0, "How solid menus and dialogs", 8, 118, 224, 14);
    k_obj(tree, T_2, ROOT, G_STRING, 0, "are: Screens.", 8, 131, 200, 14);
    k_buttons(tree, SAVE);
}


static WORD read_system(SETTINGS *s)
{
    WORD v = ws_call(WSO_THEME, 0xfe);

    if ((v & 0xff00) != 0x100)          /* an older AES */
        v = setting(AIS_THEME, 0xff);
    if (((v & 0xff00) != 0x100) || !ws_call(7, 0xff))
        return 0;
    s->magic = MAGIC;
    s->theme = v & 0xff;
    s->opaque = setting(AIS_OPAQUE, 0xff) & 1;
    s->fly = setting(AIS_FLY, 0xff) & 1;
    v = setting(AIS_LETTERS, 0xff);     /* 0: this AES has none */
    s->letters = ((v & 0xff00) == 0x100) ? (v & 0xff) + 1 : 0;

    return 1;
}


static void set_system(const SETTINGS *s)
{
    SETTINGS is;

    if (!read_system(&is))
        return;
    if ((s->theme != is.theme) && (s->theme >= 0) && (s->theme < N_THEMES))
        setting(AIS_THEME, s->theme);
    if (s->opaque != is.opaque)
        setting(AIS_OPAQUE, s->opaque != 0);
    if (s->fly != is.fly)
        setting(AIS_FLY, s->fly != 0);
    /* (0 also in what an older version of this page has saved) */
    if (is.letters && (s->letters != is.letters) && (s->letters > 0) && (s->letters <= N_FONTS))
        setting(AIS_LETTERS, s->letters - 1);
}


/* one sees it at once: Cancel puts it back */
static void other(WORD o)
{
    WORD i;

    if (o == B_THEME)
    {
        i = k_popup(tree, B_THEME, themes, N_THEMES, here ? here - 1 : now.theme);
        if (i < 0)
            return;
        k_label(name, themes[i]);
        k_redraw(tree, B_THEME);
        if (tree[B_HERE].ob_state & SELECTED)
            here = i + 1;
        else
        {
            here = 0;
            now.theme = i;
        }
        ws_call(WSO_THEME, here);
        set_system(&now);
    }
    if ((o == B_FONT) && now.letters)
    {
        i = k_popup(tree, B_FONT, fonts, N_FONTS, now.letters - 1);
        if ((i < 0) || (i == now.letters - 1))
            return;
        now.letters = i + 1;
        k_label(fname, fonts[i]);
        k_redraw(tree, B_FONT);
        set_system(&now);
    }
}


static WORD ok(void)
{
    now.opaque = tree[B_OPAQUE].ob_state & SELECTED;
    now.fly = tree[B_FLY].ob_state & SELECTED;
    if (!(tree[B_HERE].ob_state & SELECTED))
        here = 0;                       /* as the others again */
    else if (!here)
        here = now.theme + 1;           /* it keeps this one when the others get another */
    ws_call(WSO_THEME, here);
    set_system(&now);
    before = now;
    here_before = here;
    if (!here)
    {
        k_label(name, themes[now.theme < N_THEMES ? now.theme : 0]);
        k_redraw(tree, B_THEME);
    }

    return 1;
}


static void cancel(void)
{
    ws_call(WSO_THEME, here_before);
    set_system(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [B_THEME] = "Like which other system",
    [B_HERE] = "The others keep theirs",
    [B_FONT] = "Of menus, dialogs, MShell",
    [B_OPAQUE] = "Not only their outline",
    [B_FLY] = "They sink and rise",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    if (!read_system(&now))
    {
        form_alert(1, "[1][Themes are for SpriNTtoMac, in a|workspace with 16 million colours.][ OK ]");
        return 0;
    }
    before = now;
    here = ws_call(WSO_THEME, 0xff);
    here = here_before = ((here & 0xff00) == 0x100) ? here & 0xff : 0;
    k_state(tree, B_HERE, here);
    k_label(name, themes[here ? here - 1 : now.theme < N_THEMES ? now.theme : 0]);
    k_label(fname, fonts[now.letters ? now.letters - 1 : 0]);
    if (!now.letters)
        tree[B_FONT].ob_state |= DISABLED;
    k_state(tree, B_OPAQUE, now.opaque);
    k_state(tree, B_FLY, now.fly);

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

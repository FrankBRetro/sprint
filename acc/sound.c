/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * sound.c - SOUND.CPX: the volume and tone of the STE and TT, and the
 * levels of the Falcon.
 *
 * What the STE and TT are set to cannot be read back, so it is remembered in
 * the buffer that the panel keeps for each extension.
 */
#include "kit.h"

#define Soundcmd(m, d)  xbios(130, (int)(m), (int)(d))
#define Giaccess(d, r)  ((WORD)xbios(28, (int)(d), (int)(r)))
#define Offgibit(m)     xbios(29, (int)(m))
#define Ongibit(m)      xbios(30, (int)(m))

#define MAGIC   0x5353

typedef struct
{
    WORD magic;
    /* STE, TT */
    WORD volume, balance, bass, treble, mix;
    /* Falcon: output and input levels (0 - 15), input, speaker */
    WORD left, right, gleft, gright, input, speaker;
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;
static SETTINGS now, before;
static WORD falcon;

enum
{
    ROOT,
    S1,
    S2 = S1 + 5,
    S3 = S2 + 5,
    S4 = S3 + 5,
    T_B1 = S4 + 5, B1, B2, TEST,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted[5];
static char text[4][8], source[12];


/* ---- the STE's and TT's sound chip, behind a serial bus ----------------- */

static WORD mw_value;

static long mw_write(void)
{
    volatile WORD *data = (volatile WORD *)0xffff8922L, *mask = (volatile WORD *)0xffff8924L;
    WORD n;

    *mask = 0x07ff;
    *data = 0x0400 | mw_value;
    for (n = 0; (*mask != 0x07ff) && (n < 1000); n++)     /* it turns while it is sent */
        ;
    for (n = 0; (*mask == 0x07ff) && (n < 20); n++)
        ;
    for (n = 0; (*mask != 0x07ff) && (n < 1000); n++)
        ;
    return 0;
}


static void microwire(WORD reg, WORD value)
{
    mw_value = (reg << 6) | value;
    Supexec(mw_write);
}


/* ---- the settings ------------------------------------------------------- */

/* 1: STE or TT, 2: Falcon, 0: neither */
static WORD machine(void)
{
    long v;

    if (!getcookie(0x5f4d4348L /* _MCH */, &v))
        return 0;
    v >>= 16;
    return (v == 1) || (v == 2) ? 1 : (v == 3) ? 2 : 0;
}


static void set_sound(const SETTINGS *s)
{
    if (!falcon)
    {
        microwire(3, s->volume);
        microwire(5, 20 - ((s->balance > 0) ? s->balance : 0));
        microwire(4, 20 + ((s->balance < 0) ? s->balance : 0));
        microwire(1, s->bass);
        microwire(2, s->treble);
        microwire(0, s->mix ? 1 : 2);
        memcpy(x->get_buffer(), s, sizeof(SETTINGS));
        return;
    }
    Soundcmd(0, (15 - s->left) << 4);       /* attenuation */
    Soundcmd(1, (15 - s->right) << 4);
    Soundcmd(2, s->gleft << 4);             /* gain */
    Soundcmd(3, s->gright << 4);
    Soundcmd(5, s->input);
    if (s->speaker)
        Offgibit(~0x40);
    else
        Ongibit(0x40);
}


static void read_sound(SETTINGS *s)
{
    const SETTINGS *b = x->get_buffer();

    if (!falcon)
    {
        if (b->magic == MAGIC)
        {
            *s = *b;
            return;
        }
        memset(s, 0, sizeof(SETTINGS));     /* as TOS sets it */
        s->magic = MAGIC;
        s->volume = 40;
        s->bass = s->treble = 6;
        s->mix = 1;
        return;
    }
    memset(s, 0, sizeof(SETTINGS));
    s->magic = MAGIC;
    s->left = 15 - (((WORD)Soundcmd(0, -1) >> 4) & 15);
    s->right = 15 - (((WORD)Soundcmd(1, -1) >> 4) & 15);
    s->gleft = ((WORD)Soundcmd(2, -1) >> 4) & 15;
    s->gright = ((WORD)Soundcmd(3, -1) >> 4) & 15;
    s->input = (WORD)Soundcmd(5, -1) & 3;
    s->speaker = !(Giaccess(0, 14) & 0x40);
}


/* ---- the page ----------------------------------------------------------- */

static char *inputs[4] = { "  Microphone ", "  Mic / PSG  ", "  PSG / Mic  ", "  PSG        " };

static void build(void)
{
    WORD i;

    for (i = 0; i < 4; i++)
        k_text(ted + i, text[i]);
    k_text(ted + 4, source);
    k_page(tree);
    k_slider(tree, S1, 10, falcon ? "Left" : "Volume", ted);
    k_slider(tree, S2, 34, falcon ? "Right" : "Balance", ted + 1);
    k_slider(tree, S3, 58, falcon ? "Left input" : "Bass", ted + 2);
    k_slider(tree, S4, 82, falcon ? "Right input" : "Treble", ted + 3);
    if (falcon)
    {
        k_obj(tree, T_B1, ROOT, G_STRING, 0, "Input", 8, 114, 40, 16);
        k_popbutton(tree, B1, ted + 4, 52, 114, 104);
        k_obj(tree, B2, ROOT, G_BUTTON, SELECTABLE, "Speaker", 164, 114, 84, 16);
        k_obj(tree, TEST, ROOT, G_BUTTON, HIDETREE, "", 0, 0, 1, 1);
    }
    else
    {
        k_obj(tree, T_B1, ROOT, G_STRING, HIDETREE, "", 0, 0, 1, 1);
        k_obj(tree, B1, ROOT, G_BUTTON, HIDETREE, "", 0, 0, 1, 1);
        k_obj(tree, B2, ROOT, G_BUTTON, SELECTABLE | TOUCHEXIT, "Beeps and music", 8, 114, 136, 16);
        k_obj(tree, TEST, ROOT, G_BUTTON, SELECTABLE | EXIT, "Test", 164, 114, 84, 16);
    }
    k_buttons(tree, SAVE);
}


static void show(char *p, WORD v)
{
    k_number(p, v);
    set_sound(&now);            /* one hears it at once */
}

static void show1(void)
{
    show(text[0], falcon ? now.left : now.volume);
}

static void show2(void)
{
    WORD b = now.balance;

    if (falcon)
        show(text[1], now.right);
    else
    {
        text[1][0] = (b < 0) ? 'L' : (b > 0) ? 'R' : '\0';
        if (b)
            k_number(text[1] + 1, (b < 0) ? -b : b);
        else
            strcpy(text[1], "0");
        set_sound(&now);
    }
}

static void show3(void)
{
    show(text[2], falcon ? now.gleft : now.bass - 6);
}

static void show4(void)
{
    show(text[3], falcon ? now.gright : now.treble - 6);
}


static void to_form(void)
{
    if (falcon)
    {
        k_put(tree, S1, now.left, 0, 15, show1);
        k_put(tree, S2, now.right, 0, 15, show2);
        k_put(tree, S3, now.gleft, 0, 15, show3);
        k_put(tree, S4, now.gright, 0, 15, show4);
        k_label(source, inputs[now.input]);
        k_state(tree, B2, now.speaker);
    }
    else
    {
        k_put(tree, S1, now.volume, 0, 40, show1);
        k_put(tree, S2, now.balance, -20, 20, show2);
        k_put(tree, S3, now.bass, 0, 12, show3);
        k_put(tree, S4, now.treble, 0, 12, show4);
        k_state(tree, B2, now.mix);
    }
}


static void beep(void)
{
    gemdos(2, 7);
}


static void other(WORD o)
{
    WORD i;

    if (IS_SLIDER(o, S1))
        k_slide(tree, S1, o, falcon ? &now.left : &now.volume, 0, falcon ? 15 : 40, 4, show1);
    else if (IS_SLIDER(o, S2))
        k_slide(tree, S2, o, falcon ? &now.right : &now.balance, falcon ? 0 : -20,
                falcon ? 15 : 20, 4, show2);
    else if (IS_SLIDER(o, S3))
        k_slide(tree, S3, o, falcon ? &now.gleft : &now.bass, 0, falcon ? 15 : 12, 3, show3);
    else if (IS_SLIDER(o, S4))
        k_slide(tree, S4, o, falcon ? &now.gright : &now.treble, 0, falcon ? 15 : 12, 3, show4);
    else if ((o == B1) && falcon)
    {
        i = k_popup(tree, B1, inputs, 4, now.input);
        now.input = i;
        k_label(source, inputs[i]);
        set_sound(&now);
        k_redraw(tree, B1);
    }
    else if (o == TEST)
    {
        now.mix = tree[B2].ob_state & SELECTED;
        set_sound(&now);
        beep();
        k_state(tree, TEST, 0);
        k_redraw(tree, TEST);
    }
    else if (o == B2)
    {
        now.mix = !now.mix;
        set_sound(&now);
        k_state(tree, B2, now.mix);
        k_redraw(tree, B2);
        while (1)                           /* until the button is up */
        {
            MRETS m;

            graf_mkstate(&m);
            if (!(m.buttons & 1))
                break;
            evnt_timer(20L);
        }
    }
}


static WORD ok(void)
{
    if (falcon)
        now.speaker = tree[B2].ob_state & SELECTED;
    set_sound(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    set_sound(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [S1 + K_BASE] = "The loudspeakers",
    [B1] = "What is recorded", [B2] = "The one that is built in",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    read_sound(&now);
    before = now;
    to_form();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &now, sizeof(now));
}


static int no_sound(GRECT *work)
{
    (void)work;
    form_alert(1, "[1][The sound of this computer|has no settings (an STE, TT|or Falcon has).][ OK ]");
    return 0;
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;
    WORD m = machine();

    x = xcpb;
    falcon = (m == 2);
    if (x->booting)
    {
        if (m && (saved.magic == MAGIC))
            set_sound(&saved);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = m ? call : no_sound;

    return &info;
}

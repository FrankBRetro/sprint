/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * window.c - WINDOW.CPX: the colours of the parts of windows, for the
 * active window and the others (wind_set(WF_DCOLOR), AES 3.3 and up).
 * They are for windows that are opened from then on.
 */
#include "kit.h"

#define MAGIC   0x5357
#define PARTS   19              /* W_BOX to W_HELEV */
#define FULLER  4               /* W_FULLER */

typedef struct
{
    WORD magic;
    WORD c[2][PARTS];           /* [0]: the active window */
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;
static SETTINGS now, before;

/*
 * Until the user saves others, with 16 colours or more: grey, for the 3D look of
 * the AES.  Surfaces light grey; the border of the active window black, of the
 * others dark grey, with text in the same colour.
 */
#define ACTIVE  0x1178
#define BEHIND  0x9978
static const SETTINGS grey =
{
    MAGIC,
    {
        /* box, title, closer, name, fuller, info, data, work, sizer, */
        { ACTIVE, ACTIVE, ACTIVE, ACTIVE, ACTIVE, ACTIVE, ACTIVE, 0x8068, ACTIVE,
        /* vbar, up, down, vslide, velev, hbar, left, right, hslide, helev */
          ACTIVE, ACTIVE, ACTIVE, 0x1179, ACTIVE, ACTIVE, ACTIVE, ACTIVE, 0x1179, ACTIVE },
        { BEHIND, BEHIND, BEHIND, BEHIND, BEHIND, BEHIND, BEHIND, 0x8068, BEHIND,
          BEHIND, BEHIND, BEHIND, 0x9979, BEHIND, BEHIND, BEHIND, BEHIND, 0x9979, BEHIND }
    }
};
static WORD part = 3, which;    /* W_NAME; 0: active */
static WORD most;               /* the last colour */

/* the sample window; each part has the number of the AES's part */
enum
{
    ROOT,
    SAMPLE, S_CLOSER, S_NAME, S_FULLER, S_INFO, S_WORK, S_UP, S_VSLIDE, S_VELEV, S_DOWN, S_SIZER,
    S_LEFT, S_HSLIDE, S_HELEV, S_RIGHT,
    B_WHICH, T_PART,
    BORDER, TEXT = BORDER + 5, FILL = TEXT + 5, PATTERN = FILL + 5,
    B_MODE = PATTERN + 5,
    SAVE, OK, CANCEL,
    NOBJ
};

/* small letters, so that they fit into it in every resolution */
static const struct { WORD part, parent, x, y, w, h; char *text, *name; } sample[] =
{
    { 0, ROOT, 8, 6, 118, 60, "", "Frame" },
    { 2, SAMPLE, 0, 0, 14, 12, "\5", "Close box" },
    { 3, SAMPLE, 13, 0, 92, 12, " Title ", "Title" },
    { 4, SAMPLE, 104, 0, 14, 12, "\7", "Full box" },
    { 5, SAMPLE, 0, 11, 118, 11, " Information", "Info line" },
    { 7, SAMPLE, 0, 21, 105, 29, "", "Work area" },
    { 10, SAMPLE, 104, 21, 14, 10, "\1", "Up arrow" },
    { 12, SAMPLE, 104, 30, 14, 11, "", "Slider bar" },
    { 13, S_VSLIDE, 0, 0, 14, 6, "", "Slider" },
    { 11, SAMPLE, 104, 40, 14, 10, "\2", "Down arrow" },
    { 8, SAMPLE, 104, 49, 14, 11, "\6", "Size box" },
    { 15, SAMPLE, 0, 49, 14, 11, "\4", "Left arrow" },
    { 17, SAMPLE, 13, 49, 79, 11, "", "Slider bar" },
    { 18, S_HSLIDE, 0, 0, 40, 11, "", "Slider" },
    { 16, SAMPLE, 91, 49, 14, 11, "\3", "Right arrow" }
};
#define NSAMPLE ((WORD)(sizeof(sample) / sizeof(sample[0])))

static OBJECT tree[NOBJ];
static TEDINFO ted[6], small[NSAMPLE];
static char text[4][8], which_text[14], mode_text[14];
static WORD border, letter, fill, pattern, mode;    /* the colour word's parts */

static char *whichs[2] = { "  Active     ", "  Background " };
static char *modes[2] = { "  Transparent ", "  Opaque      " };


static WORD get_colour(WORD p, WORD *active, WORD *other)
{
    aes_in[0] = 0;
    aes_in[1] = WF_DCOLOR;
    aes_in[2] = p;
    aes_out[2] = aes_out[3] = 0;
    aes(104, 3, 5, 0);
    *active = aes_out[2];
    *other = aes_out[3];
    return aes_out[0];
}


/* older AESs say yes to anything: does a change arrive? */
static WORD possible(void)
{
    WORD a, b, c, d;

    if (!get_colour(3, &a, &b))
        return 0;
    wind_set(0, WF_DCOLOR, 3, a ^ 1, b, 0);
    get_colour(3, &c, &d);
    wind_set(0, WF_DCOLOR, 3, a, b, 0);

    return c == (a ^ 1);
}


static WORD read_system(SETTINGS *s)
{
    WORD i;

    if (!possible())
        return 0;
    s->magic = MAGIC;
    for (i = 0; i < PARTS; i++)
        get_colour(i, &s->c[0][i], &s->c[1][i]);

    return 1;
}


static void set_system(const SETTINGS *s)
{
    WORD i;

    for (i = 0; i < PARTS; i++)
        wind_set(0, WF_DCOLOR, i, s->c[0][i], s->c[1][i], 0);
    /* the boxes for iconify and depth look like the full box */
    for (i = PARTS; i < PARTS + 2; i++)
        wind_set(0, WF_DCOLOR, i, s->c[0][FULLER], s->c[1][FULLER], 0);
}


/* ---- the page ----------------------------------------------------------- */

static void build(void)
{
    WORD i;

    for (i = 0; i < 4; i++)
        k_text(ted + i, text[i]);
    k_text(ted + 4, which_text);
    k_text(ted + 5, mode_text);
    k_page(tree);
    for (i = 0; i < NSAMPLE; i++)
    {
        k_text(small + i, sample[i].text);
        small[i].te_font = 5;
        small[i].te_thickness = 1;
        if (sample[i].part == 5)
            small[i].te_just = 0;
        k_obj(tree, SAMPLE + i, sample[i].parent, G_BOXTEXT, TOUCHEXIT, small + i,
              sample[i].x, sample[i].y, sample[i].w, sample[i].h);
    }
    k_popbutton(tree, B_WHICH, ted + 4, 144, 8, 100);
    k_obj(tree, T_PART, ROOT, G_STRING, 0, "", 144, 54, 96, 16);
    k_slider(tree, BORDER, 74, "Border", ted);
    k_slider(tree, TEXT, 92, "Text", ted + 1);
    k_slider(tree, FILL, 110, "Fill", ted + 2);
    k_slider(tree, PATTERN, 128, "Pattern", ted + 3);
    k_popbutton(tree, B_MODE, ted + 5, 144, 34, 100);
    k_buttons(tree, SAVE);
}


/* the sample in the colours of now */
static void paint(void)
{
    WORD i;

    for (i = 0; i < NSAMPLE; i++)
    {
        small[i].te_color = now.c[which][sample[i].part];
        if (sample[i].part == part)
            tree[T_PART].ob_spec.ptr = sample[i].name;
    }
}


static void merge(void)
{
    now.c[which][part] = (border << 12) | (letter << 8) | (mode << 7) | (pattern << 4) | fill;
    paint();
    k_redraw(tree, SAMPLE);
}

static void show_border(void)
{
    k_number(text[0], border);
}

static void show_text(void)
{
    k_number(text[1], letter);
}

static void show_fill(void)
{
    k_number(text[2], fill);
}

static void show_pattern(void)
{
    k_number(text[3], pattern);
}


static void to_form(void)
{
    WORD c = now.c[which][part];

    border = min((c >> 12) & 15, most);
    letter = min((c >> 8) & 15, most);
    mode = (c >> 7) & 1;
    pattern = (c >> 4) & 7;
    fill = min(c & 15, most);
    k_put(tree, BORDER, border, 0, most, show_border);
    k_put(tree, TEXT, letter, 0, most, show_text);
    k_put(tree, FILL, fill, 0, most, show_fill);
    k_put(tree, PATTERN, pattern, 0, 7, show_pattern);
    k_label(which_text, whichs[which]);
    k_label(mode_text, modes[mode]);
    paint();
}


static void other(WORD o)
{
    if ((o >= SAMPLE) && (o < SAMPLE + NSAMPLE))
    {
        part = sample[o - SAMPLE].part;
        to_form();
        k_redraw(tree, ROOT);
    }
    else if (o == B_WHICH)
    {
        which = k_popup(tree, o, whichs, 2, which);
        to_form();
        k_redraw(tree, ROOT);
    }
    else if (o == B_MODE)
    {
        mode = k_popup(tree, o, modes, 2, mode);
        merge();
        k_label(mode_text, modes[mode]);
        k_redraw(tree, o);
    }
    else if (IS_SLIDER(o, BORDER))
        k_slide(tree, BORDER, o, &border, 0, most, 1, show_border), merge();
    else if (IS_SLIDER(o, TEXT))
        k_slide(tree, TEXT, o, &letter, 0, most, 1, show_text), merge();
    else if (IS_SLIDER(o, FILL))
        k_slide(tree, FILL, o, &fill, 0, most, 1, show_fill), merge();
    else if (IS_SLIDER(o, PATTERN))
        k_slide(tree, PATTERN, o, &pattern, 0, 7, 1, show_pattern), merge();
}


static WORD ok(void)
{
    set_system(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    /* nothing has been set yet */
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [S_NAME] = "Click on the part to change",
    [B_WHICH] = "In front, or behind", [B_MODE] = "How its text is written",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    WORD planes = v_planes(x->handle), o;

    k_hints = hints;
    k_who();
    if (k_look)
    {
        for (o = S_CLOSER - 1; o <= S_RIGHT; o++)   /* a window as GEM has it: the AES draws it */
            tree[o].ob_type |= OB_GEM;
        tree[B_MODE].ob_x = tree[B_WHICH].ob_x = 136;
        tree[B_MODE].ob_width = tree[B_WHICH].ob_width = 112;
    }
    most = (planes >= 4) ? 15 : (1 << planes) - 1;
    if (!read_system(&now))
    {
        form_alert(1, "[1][This AES cannot change the|colours of windows.][ OK ]");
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
        if (((saved.magic == MAGIC) || (v_planes(x->handle) >= 4)) && read_system(&s))
            set_system((saved.magic == MAGIC) ? &saved : &grey);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

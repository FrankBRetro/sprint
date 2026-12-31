/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * look.c - see look.h.
 *
 * It draws an object tree as objc_draw() does, but boxes, buttons and texts with the
 * painters of looks/looks.c.  What it does not know (icons, fields to type in) the AES
 * draws.  The colours are on a workstation of their own: what an extension
 * changes on the panel's own is given to the whole system (give_colours()).
 */
#include "look.h"

void vdi_trap(void *pb);

/* ---- what looks.c wants ----------------------------------------------- */

struct LOOK_
{
    const char *name;
    short least;
    unsigned char rgb[6][3], more[4][3];
    short pen[6], morepen[4], pick, pickink, on;
    char off;
    int (*part)(int part, int x, int y, int w, int h, int state);
};
extern const struct LOOK_ *const _looks[];

enum { PT_BUTTON, PT_KNOB, PT_TOOL, PT_FIELD, PT_CHECK, PT_RADIO, PT_FRAME, PT_TAB, PT_TRACK,
       PT_THUMB, PT_HEAD, PT_BAR, PT_GROOVE, PT_FILL, PT_FOCUS, PT_PANEL, PT_FOLDER };
enum { PS_ON = 1, PS_DEFAULT = 2, PS_OFF = 4, PS_FLAT = 8, PS_FIRST = 16 };
enum { FACE, LIGHT, DARK, INK, MARGIN, DESK };

WORD app_vdi, app_colours = 256, app_paper;
WORD _look_pen[10], _panel_y;

WORD look_theme, look_focus = -1;
static const struct LOOK_ *look;
static WORD solid = 100;
static UBYTE ground[3];

#define FIRST_PEN   246
#define GROUND      245                 /* a little beside the face: only this is seen through */
#define N_LOOKS     9                   /* AIS_THEME 1 to 9 */

static WORD ctl[12], in[80], out[57], pin[10], pout[12];

static void vdi(WORD op, WORD h, WORD npts, WORD nin, const WORD *pts)
{
    const void *pb[5];

    pb[0] = ctl;
    pb[1] = in;
    pb[2] = pts;
    pb[3] = out;
    pb[4] = pout;
    ctl[0] = op;
    ctl[1] = npts;
    ctl[3] = nin;
    ctl[5] = 0;
    ctl[6] = h;
    vdi_trap(pb);
}

static void one(WORD op, WORD h, WORD v)
{
    in[0] = v;
    vdi(op, h, 0, 1, pin);
}

void vswr_mode(int h, int mode)     { one(32, h, mode); }
void vsf_perimeter(int h, int on)   { one(104, h, on); }
void vsf_interior(int h, int kind)  { one(23, h, kind); }
void vsf_style(int h, int style)    { one(24, h, style); }
void vsf_color(int h, int pen)      { one(25, h, pen); }
void vsl_color(int h, int pen)      { one(17, h, pen); }

void vr_recfl(int h, const GRECT *r)
{
    pin[0] = r->g_x;
    pin[1] = r->g_y;
    pin[2] = r->g_x + r->g_w - 1;
    pin[3] = r->g_y + r->g_h - 1;
    vdi(114, h, 2, 0, pin);
}

void v_ellipse(int h, int x, int y, int rx, int ry)
{
    pin[0] = x;
    pin[1] = y;
    pin[2] = rx;
    pin[3] = ry;
    ctl[5] = 5;
    {
        const void *pb[5];

        pb[0] = ctl; pb[1] = in; pb[2] = pin; pb[3] = out; pb[4] = pout;
        ctl[0] = 11; ctl[1] = 2; ctl[3] = 0; ctl[6] = h;
        vdi_trap(pb);
    }
}

void v_pline(int h, int n, const short *points)
{
    vdi(6, h, n, 0, points);
}


/* ---- our side of it --------------------------------------------------- */

static void box(WORD x, WORD y, WORD w, WORD h, WORD pen)
{
    GRECT r;

    if ((w <= 0) || (h <= 0))
        return;
    r.g_x = x;
    r.g_y = y;
    r.g_w = w;
    r.g_h = h;
    vswr_mode(app_vdi, 1);
    vsf_interior(app_vdi, 1);
    vsf_color(app_vdi, pen);
    vr_recfl(app_vdi, &r);
}


static void frame(WORD x, WORD y, WORD w, WORD h, WORD pen)
{
    box(x, y, w, 1, pen);
    box(x, y + h - 1, w, 1, pen);
    box(x, y, 1, h, pen);
    box(x + w - 1, y, 1, h, pen);
}


static void text(WORD x, WORD y, WORD pen, const char *s)
{
    WORD n;

    one(22, app_vdi, pen);
    vswr_mode(app_vdi, 2);              /* transparent */
    for (n = 0; s[n] && (n < 80); n++)
        in[n] = (UBYTE)s[n];
    if (!n)
        return;
    pin[0] = x;
    pin[1] = y;
    vdi(8, app_vdi, 1, n, pin);
}


static WORD part(WORD what, WORD x, WORD y, WORD w, WORD h, WORD state)
{
    return look->part(what, x, y, w, h, state);
}


static void set_colour(WORD pen, const UBYTE *c)
{
    WORD i;

    in[0] = pen;
    for (i = 0; i < 3; i++)
        in[i + 1] = (WORD)(((long)c[i] * 1000 + 127) / 255);
    vdi(14, app_vdi, 0, 4, pin);
}


static WORD ask(WORD which)
{
    WORD v = ws_call(5, (which << 8) | 0xff);

    return ((v & 0xff00) == 0x100) ? (v & 0xff) : -1;
}


/* what 'pick' and 'pickink' of a look mean */
static WORD pen_of(WORD v)
{
    return (v < 0) ? _look_pen[-1 - v] : v;
}


WORD look_read(WORD planes)
{
    WORD theme = 0, s = 100, i;

    if ((planes == 32) && (ws_call(7, 0xff) == 0x101))
    {
        theme = ask(7);
        s = ask(8);
        if ((theme < 0) || (theme > N_LOOKS))
            theme = 0;
        if ((s < 10) || (s > 100))
            s = 100;
    }
    if (theme && !app_vdi)
    {
        app_vdi = v_open();
        if (!app_vdi)
            theme = 0;
        else
        {
            in[0] = 0;
            in[1] = 5;                  /* text is placed by the top of its cell */
            vdi(39, app_vdi, 0, 2, pin);
        }
    }
    if ((theme == look_theme) && (s == solid))
        return 0;
    look_theme = theme;
    solid = s;
    look = theme ? _looks[theme - 1] : NULL;
    for (i = 0; look && (i < 10); i++)
    {
        _look_pen[i] = FIRST_PEN + i;
        set_colour(FIRST_PEN + i, (i < 6) ? look->rgb[i] : look->more[i - 6]);
    }
    if (look)
    {
        for (i = 0; i < 3; i++)
            ground[i] = look->rgb[FACE][i];
        ground[2] += (ground[2] < 128) ? 4 : -4;     /* the host takes +/- 2 for the same */
        set_colour(GROUND, ground);
    }

    return 1;
}


void look_glass(WORD win, WORD on)
{
    if (!look_theme)
        on = 0;
    wind_set(win, 0x5753, on ? solid : 100, 1, ground[0], (ground[1] << 8) | ground[2]);
}


void look_end(void)
{
    if (app_vdi)
        v_close(app_vdi);
    app_vdi = 0;
}


/* a triangle that points: 0 up, 1 down, 2 right, 3 left */
static void arrow(WORD x, WORD y, WORD w, WORD h, WORD way, WORD pen)
{
    WORD i, n = 4;

    x += w / 2;
    y += h / 2;
    for (i = 0; i < n; i++)
        switch (way)
        {
        case 0: box(x - i - 1, y - n / 2 + i, 2 * i + 2, 1, pen); break;
        case 1: box(x - i - 1, y + n / 2 - 1 - i, 2 * i + 2, 1, pen); break;
        case 2: box(x + n / 2 - 1 - i, y - i - 1, 1, 2 * i + 2, pen); break;
        case 3: box(x - n / 2 + i, y - i - 1, 1, 2 * i + 2, pen); break;
        }
}


static void clip_to(const GRECT *r)
{
    pin[0] = r->g_x;
    pin[1] = r->g_y;
    pin[2] = r->g_x + r->g_w - 1;
    pin[3] = r->g_y + r->g_h - 1;
    in[0] = 1;
    vdi(129, app_vdi, 2, 1, pin);
}


/* the ground of the page: seen through, if the user wants that */
static void page(WORD x, WORD y, WORD w, WORD h)
{
    WORD face = _look_pen[FACE];

    _look_pen[FACE] = GROUND;
    box(x, y, w, h, GROUND);
    part(PT_PANEL, x, y, w, h, 0);
    _look_pen[FACE] = face;
}


static WORD parent_of(OBJECT *tree, WORD i)
{
    WORD next;

    for ( ; i > 0; i = next)
    {
        next = tree[i].ob_next;
        if ((next < 0) || (tree[next].ob_tail == i))
            return next;
    }
    return -1;
}


#define SLOT    0x00ff1111L             /* where a slider goes */

/* what a text is written on: 0 the page or a button, 1 paper, 2 a line that is chosen */
static WORD ink(OBJECT *tree, WORD i)
{
    WORD p;

    if (tree[i].ob_state & DISABLED)
        return _look_pen[DARK];
    p = parent_of(tree, i);
    if ((p <= 0) || (tree[p].ob_x < 0) || ((tree[p].ob_type & 0xff) != G_BOX) || (tree[p].ob_flags & FL3DBAK))
        return _look_pen[INK];
    return ((tree[p].ob_spec.index & 0xff) == 0x71) ? pen_of(look->pickink) : 1;
}


static void button(OBJECT *o, WORD x, WORD y, WORD w, WORD h, const char *s, WORD menu)
{
    WORD state = 0, len = strlen(s) * 8, tx, pen;

    if (menu && (len + 20 > w))
        menu = 0;                       /* there is no room for the arrow */

    if (o->ob_state & SELECTED)
        state |= PS_ON;
    if (o->ob_flags & DEFAULT)
        state |= PS_DEFAULT;
    if (o->ob_state & DISABLED)
        state |= PS_OFF;
    part(PT_BUTTON, x, y, w, h, state);
    pen = (state & PS_OFF) ? _look_pen[DARK] : (state & PS_ON) ? pen_of(look->on) : _look_pen[INK];
    tx = x + (w - (menu ? 14 : 0) - len) / 2;
    text(max(tx, x + 4), y + (h - 16) / 2, pen, s);
    if (menu)
        arrow(x + w - 18, y, 16, h, 1, pen);
    else if ((o->ob_type == G_BUTTON) && (o->ob_flags & EXIT) && !(o->ob_state & DISABLED))
        box(tx, y + (h - 16) / 2 + 14, 7, 1, pen);     /* Alternate and this letter */
}


/* one object; 0: the AES has to draw it */
static WORD draw_one(OBJECT *tree, WORD i, WORD x, WORD y)
{
    OBJECT *o = tree + i;
    WORD type = o->ob_type & 0xff, w = o->ob_width, h = o->ob_height, len;
    UBYTE *spec = (UBYTE *)&o->ob_spec.index;       /* a box: character, border, and two for colours */
    const char *s;
    WORD parent = parent_of(tree, i);

    if (o->ob_type & OB_GEM)
        return 0;
    switch (type)
    {
    case G_BOX:
        if (!i || (o->ob_flags & FL3DBAK))
        {
            if (o->ob_state & SHADOWED)             /* a pop-up */
            {
                box(x, y, w, h, _look_pen[FACE]);
                frame(x - 1, y - 1, w + 2, h + 2, 1);
                box(x + 2, y + h + 1, w, 2, _look_pen[DARK]);
                box(x + w + 1, y + 2, 2, h + 1, _look_pen[DARK]);
                return 1;
            }
            _panel_y = y;
            page(x, y, w, h);
            return 1;
        }
        if (o->ob_spec.index == SLOT)
        {
            if (h > w)
            {
                WORD more = (look == _looks[0]) ? 2 : 0;        /* BeOS: up to the arrows, without a gap */

                if (!part(PT_TRACK, x, y - more, w, h + 2 * more, 0))
                    box(x, y, w, h, _look_pen[MARGIN]);
            }
            else
            {
                page(x - 1, y - 1, w + 2, h + 2);
                if (!part(PT_GROOVE, x, y + h / 2 - 2, w, 5, 0))
                    box(x, y + h / 2 - 2, w, 5, _look_pen[DARK]);
            }
            return 1;
        }
        if ((parent > 0) && (tree[parent].ob_height > tree[parent].ob_width)
            && (tree[parent].ob_spec.index == SLOT))
        {
            if (!part(PT_THUMB, x, y, w, h, 0))
                part(PT_KNOB, x, y, w, h, 0);
            return 1;
        }
        if ((parent == 0) && (o->ob_x < 0) && (w >= tree[0].ob_width))      /* the strip */
        {
            if (!part(PT_BAR, x, y, w, h, 0))
            {
                box(x, y, w, h, _look_pen[FACE]);
                box(x, y + h - 1, w, 1, _look_pen[DARK]);
            }
            return 1;
        }
        if (spec[3] == 0x71)                        /* a line of the list: chosen, or not */
            box(x, y, w, h, pen_of(look->pick));
        else
            box(x, y, w, h, app_paper);
        frame(x, y, w, h, _look_pen[DARK]);
        return 1;

    case G_BOXCHAR:
        if (!part(PT_KNOB, x, y, w, h, (o->ob_state & SELECTED) ? PS_ON : 0))
            return 0;
        if ((spec[0] >= 1) && (spec[0] <= 4))
            arrow(x, y, w, h, spec[0] - 1, _look_pen[INK]);
        return 1;

    case G_BUTTON:
        s = o->ob_spec.string;
        if ((o->ob_type & OB_TICK) || !(o->ob_flags & (EXIT | TOUCHEXIT | 0x0010 /* RBUTTON */)))
        {
            page(x, y, w, h);
            part(PT_CHECK, x, y, h, h, ((o->ob_state & SELECTED) ? PS_ON : 0)
                 | ((o->ob_state & DISABLED) ? PS_OFF : 0));
            text(x + 22, y + (h - 16) / 2, ink(tree, i), s);
            return 1;
        }
        button(o, x, y, w, h, s, 0);
        return 1;

    case G_BOXTEXT:
        s = o->ob_spec.ted->te_ptext;
        if ((parent > 0) && (tree[parent].ob_spec.index == SLOT))    /* a knob with its number */
        {
            part(PT_KNOB, x, y, w, h, 0);
            len = strlen(s) * 8;
            text(x + (w - len) / 2, y + (h - 16) / 2, _look_pen[INK], s);
            return 1;
        }
        if (o->ob_state & SHADOWED)                 /* it opens a pop-up */
        {
            button(o, x, y, w, h, s, 1);
            return 1;
        }
        if (o->ob_state & SELECTED)
            box(x, y, w, h, pen_of(look->pick));
        else
            box(x, y, w, h, _look_pen[FACE]);
        text(x, y + (h - 16) / 2, (o->ob_state & SELECTED) ? pen_of(look->pickink) : _look_pen[INK], s);
        return 1;

    case G_STRING:
    case G_TEXT:
        s = (type == G_TEXT) ? o->ob_spec.ted->te_ptext : o->ob_spec.string;
        if (o->ob_flags & EDITABLE)
            return 0;
        len = strlen(s) * 8;
        if ((type == G_TEXT) && (o->ob_spec.ted->te_just != 0))
            x += (o->ob_spec.ted->te_just == 2) ? (w - len) / 2 : w - len;
        if (o->ob_state & SELECTED)
        {
            box((type == G_TEXT) ? x : x, y, (type == G_TEXT) ? len : w, h, pen_of(look->pick));
            text(x, y, pen_of(look->pickink), s);
        }
        else
            text(x, y, ink(tree, i), s);
        if (o->ob_state & CHECKED)                  /* in a pop-up */
            text(x + 2, y, (o->ob_state & SELECTED) ? pen_of(look->pickink) : _look_pen[INK], "\010");
        return 1;

    case G_IBOX:
        return 1;
    }

    return 0;
}


void look_draw(OBJECT *tree, WORD obj, WORD depth, const GRECT *clip)
{
    WORD x, y, i, k, level, up;
    GRECT r, d;

    if (!look_theme)
    {
        objc_draw(tree, obj, depth, clip);
        return;
    }
    clip_to(clip);
    vsf_perimeter(app_vdi, 0);
    graf_mouse(M_OFF, NULL);

    /* down first, then along: each object is before its children and its successors */
    for (i = obj, level = 0; i >= 0; )
    {
        if (!(tree[i].ob_flags & HIDETREE))
        {
            objc_offset(tree, i, &x, &y);
            r.g_x = x - 4;
            r.g_y = y - 4;
            r.g_w = tree[i].ob_width + 8;
            r.g_h = tree[i].ob_height + 8;
            d = *clip;
            if (rc_intersect(&r, &d))
            {
                if (!draw_one(tree, i, x, y))
                {
                    objc_draw(tree, i, 0, clip);
                    clip_to(clip);
                }
                if ((i == look_focus) && i)
                {
                    if (!part(PT_FOCUS, x - 2, y - 2, tree[i].ob_width + 4, tree[i].ob_height + 4, 0))
                        frame(x - 2, y - 2, tree[i].ob_width + 4, tree[i].ob_height + 4, _look_pen[INK]);
                }
            }
            if ((tree[i].ob_head >= 0) && (level < depth))
            {
                i = tree[i].ob_head;
                level++;
                continue;
            }
        }
        for (;;)
        {
            if (!level)
            {
                i = -1;
                break;
            }
            k = tree[i].ob_next;
            up = tree[k].ob_tail == i;
            i = k;
            if (!up)
                break;
            level--;                        /* that was the last one: it is the parent, and done */
        }
    }
    graf_mouse(M_ON, NULL);
}


void look_hint(WORD x, WORD y, const char *s, GRECT *r)
{
    static const UBYTE pale[3] = { 255, 255, 206 };

    set_colour(GROUND - 1, pale);
    r->g_x = x;
    r->g_y = y;
    r->g_w = strlen(s) * 8 + 10;
    r->g_h = 20;
    clip_to(r);
    box(x, y, r->g_w, r->g_h, GROUND - 1);
    frame(x, y, r->g_w, r->g_h, 1);
    text(x + 5, y + 2, 1, s);
}

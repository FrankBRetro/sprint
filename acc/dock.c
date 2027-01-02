/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * dock.c - the launcher's dock, SpriNTtoMac only: the groups one below the other in a window
 * of frosted glass without a frame.  It floats above the others, is dragged by any part of it, and goes into a small icon in the menu bar.  Drawn with the VDI's call for
 * shapes, so with all pixels of the Mac's display.
 */
#include "draw.h"
#include "sprshape.h"
#include "dock.h"

#define WF_GLASS    0x5753
#define WF_TAB      0x5755
#define FLOATS      8
#define EVERYWHERE  16                  /* also over a workspace with an ST's screen */
#define KEEP_CLEAR  64                  /* windows are not opened below it */
#define BLUR        1
#define WSO_LAYERS  7
#define WSO_PLACE   14
#define NO_PRESS    -1
#define FOLD        -2                  /* the button at the top */
#define GAP         -3
#define TOP         16                  /* the strip with the button */
#define END         9
#define ROUND       15
#define SMALL       22                  /* in the menu bar */

/* the glass */
#define CLEAR       45                  /* up to here one sees more of what is below than of the glass: */
#define IS_CLEAR    (solid <= CLEAR)    /* then it is dark, with white names */
#define GLASS_RGB   (IS_CLEAR ? 0x242c33L : 0xf2f5faL)
#define P_NAME      16
#define P_LIGHT     17                  /* the names on dark glass */

static struct
{
    LONG magic;
    WORD x, y;                          /* thousandths; x below -1: so far from the right edge, */
    WORD folded;                        /* -2 is at the edge; y below 0: in the middle */
} state = { 0x444f4b32L, -10, -1, 0 };
static char file[] = "C:\\DOCK.INF";

static DOCKED item[DOCK_MOST];
static char names[DOCK_MOST][16];
static WORD items, win = -1, vh, there, solid, down = NO_PRESS;
static WORD icon, cell_w, cell_h, cols, rows, font_h;
static GRECT r;                         /* the window */
static SHAPES s;
static PIC mini;

long nf_id(const char *name);
long nf_call(long what, ...);

static WORD aes_ws(WORD what, WORD n, const void *p)
{
    aes_in[0] = 0x57;
    aes_in[1] = what;
    aes_in[2] = n;
    aes_ain[0] = (void *)p;
    aes_ain[1] = NULL;

    return aes(121, 3, 1, 2);
}

static WORD same(const char *a, const char *b)
{
    while (*a && (*a == *b))
        a++, b++;

    return *a == *b;
}

static void place_of(WORD n, WORD *x, WORD *y);

static void keep(void)
{
    WORD h = (WORD)Fcreate(file, 0);

    if (h < 0)
        return;
#ifdef __SPRINT64__
    {
        WORD out[5] = { 0x444f, 0x4b32, state.x, state.y, state.folded };

        TURN(out, 10);
        Fwrite(h, 10L, out);
    }
#else
    Fwrite(h, sizeof(state), &state);
#endif
    Fclose(h);
}

void dock_init(WORD drive)
{
    struct { LONG magic; WORD x, y, folded; } was;
    WORD h;

    file[0] = drive;
    h = (WORD)Fopen(file, 0);
    if (h < 0)
        return;
    if (Fread(h, 10L, &was) == 10)
    {
#ifdef __SPRINT64__
        was.magic = TURNED(was.magic);
        TURN(&was.x, 6);
#endif
        if (was.magic == state.magic)
        {
            state.x = was.x;
            state.y = was.y;
        }
        /* an older version kept the left edge: it was wider then, and stayed away from the right */
        if ((was.magic == state.magic) || (was.magic == 0x444f4b31L))
            state.folded = was.folded;
    }
    Fclose(h);
}

static long host(void)
{
    static long nf = -1;
    long cookie;

    if (nf == -1)
        nf = getcookie(0x5f5f4e46L /* __NF */, &cookie) ? nf_id("SPRINTTOMAC") : 0;

    return nf;
}

static WORD moves(void)
{
    return aes_ws(5, (9 << 8) | 0xff, NULL) == 0x101;   /* AIS_FLY */
}

void dock_rings(WORD w, const GRECT *icons, WORD n, WORD hit)
{
    long nf = host();

    if (nf)
        nf_call(nf + 61, (long)w, moves() ? (long)n : 0L, icons, (long)hit);
}

WORD dock_ghost(WORD what, WORD x, WORD y, WORD w, WORD h, const char *svg)
{
    long nf = host();

    if (!nf || !moves())
        return 0;

    return (WORD)nf_call(nf + 62, (long)what, ((long)x << 16) | (UWORD)y, ((long)w << 16) | (UWORD)h, svg, svg ? (long)strlen(svg) : 0L);
}

static void rings(WORD hit)
{
    static GRECT at[DOCK_MOST];
    WORD i, x, y;

    if (win < 0)
        return;
    for (i = 0; i < items; i++)
    {
        place_of(i, &x, &y);
        at[i].g_x = x;
        at[i].g_y = y;
        at[i].g_w = at[i].g_h = icon;
    }
    dock_rings(win, at, items, hit);
}

void dock_suck(WORD w, WORD out, const GRECT *p)
{
    long nf = host();

    if (nf && moves())
        nf_call(nf + 59, (long)w, (long)out, (long)p->g_x, (long)p->g_y, (long)p->g_w, (long)p->g_h);
}

/* ---- how large ---- */

static void measure(const GRECT *desk)
{
    static const WORD size[] = { 48, 40, 32, 28, 24 };      /* rather smaller than a second column */
    WORD i, w;

    font_h = vd_nicefont(vh, 9);
    for (cols = 1; ; cols++)
    {
        for (i = 0; i < 5; i++)
        {
            icon = size[i];
            cell_h = icon + font_h + 6;
            rows = (items + cols - 1) / cols;
            if (TOP + rows * cell_h + END <= desk->g_h - 12)
                break;
        }
        if ((i < 5) || (cols == 4))
            break;
    }
    cell_w = icon + 20;
    for (i = 0; i < items; i++)
    {
        w = vd_width(vh, item[i].name) + 10;
        cell_w = max(cell_w, min(w, 96));
    }
    r.g_w = cols * cell_w + 6;
    r.g_h = TOP + rows * cell_h + END;
    if (state.x < 0)
        r.g_x = desk->g_x + desk->g_w - r.g_w + state.x + 2;
    else
        r.g_x = desk->g_x + (WORD)((long)state.x * desk->g_w / 1000);
    if (state.y < 0)
        r.g_y = desk->g_y + (desk->g_h - r.g_h) / 2;
    else
        r.g_y = desk->g_y + (WORD)((long)state.y * desk->g_h / 1000);
    r.g_x = max(min(r.g_x, desk->g_x + desk->g_w - r.g_w), desk->g_x);
    r.g_y = max(min(r.g_y, desk->g_y + desk->g_h - r.g_h), desk->g_y);
}

/* from the corner of the window */
static void place_of(WORD n, WORD *x, WORD *y)
{
    *x = 3 + (n % cols) * cell_w + (cell_w - icon) / 2;
    *y = TOP + (n / cols) * cell_h + 1;
}

WORD dock_spot(WORD n, GRECT *to)
{
    WORD x, y;

    if (win < 0)
    {
        if (!there)
            return 0;
        to->g_x = aes_ws(WSO_PLACE, -1, NULL);          /* the small one */
        to->g_y = 1;
        to->g_w = to->g_h = SMALL - 4;
        return to->g_x >= 0;
    }
    if ((n < 0) || (n >= items))
        return 0;
    place_of(n, &x, &y);
    to->g_x = r.g_x + x;
    to->g_y = r.g_y + y;
    to->g_w = to->g_h = icon;

    return 1;
}

/* ---- drawing ---- */

static void draw(const GRECT *area)
{
    GRECT c = *area;
    WORD i, x, y, w = r.g_w, h = r.g_h, n;
    char name[16];

    if ((win < 0) || !rc_intersect(&r, &c))
        return;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    vd_clip(vh, &c);
    shp_begin(&s, r.g_x, r.g_y);
    s.w[s.n++] = 17;                    /* what shapes have drawn there before goes */
    s.w[s.n++] = 0;
    s.w[s.n++] = 0;
    s.w[s.n++] = SHP(w);
    s.w[s.n++] = SHP(h);
    shp_rgb(&s, GLASS_RGB);
    shp_round(&s, 0, 0, SHP(w), SHP(h), SHP(ROUND));
    /* an edge of light, and one of shade around it */
    shp_stroke(&s, SHP(1), SHP_ROUND);
    shp_rgb(&s, 0xffffffL);
    shp_alpha(&s, IS_CLEAR ? 80 : 200);
    shp_round(&s, SHP(1), SHP(1), SHP(w - 2), SHP(h - 2), SHP(ROUND - 1));
    shp_stroke(&s, SHP(0.5), SHP_ROUND);
    shp_rgb(&s, 0x203040L);
    shp_alpha(&s, 110);
    shp_round(&s, SHP(0.25), SHP(0.25), SHP(w) - 8, SHP(h) - 8, SHP(ROUND));
    shp_fill(&s);
    /* the strip: something to hold on to, and the button */
    shp_rgb(&s, IS_CLEAR ? 0xffffffL : 0x4a586cL);
    shp_alpha(&s, IS_CLEAR ? 80 : 120);
    shp_round(&s, SHP(w / 2 - 10), SHP(6), SHP(20), SHP(3), SHP(1.5));
    shp_alpha(&s, (down == FOLD) ? 256 : IS_CLEAR ? 110 : 170);
    shp_ellipse(&s, SHP(w - 19), SHP(3), SHP(10), SHP(10));
    shp_alpha(&s, 256);
    shp_rgb(&s, 0xffffffL);
    shp_round(&s, SHP(w - 16.5), SHP(7.25), SHP(5), SHP(1.5), SHP(0.75));
    for (i = 0; i < items; i++)
    {
        place_of(i, &x, &y);
        if (down == i)
        {
            shp_rgb(&s, 0x2060c0L);
            shp_alpha(&s, 90);
            shp_round(&s, SHP(x - 6), SHP(y - 1), SHP(icon + 12), SHP(cell_h - 1), SHP(9));
            shp_alpha(&s, 256);
        }
        if (item[i].svg && (r.g_y + y + icon >= c.g_y) && (r.g_y + y <= c.g_y + c.g_h))
            shp_svg(&s, SHP(x), SHP(y), SHP(icon), SHP(icon), item[i].svg, strlen(item[i].svg));
    }
    shp_draw(vh, &s);
    for (i = 0; i < items; i++)
    {
        place_of(i, &x, &y);
        if ((r.g_y + y + cell_h < c.g_y) || (r.g_y + y > c.g_y + c.g_h))
            continue;
        for (n = 0; item[i].name[n] && (n < 15); n++)
            name[n] = item[i].name[n];
        name[n] = '\0';
        while (n && ((w = vd_width(vh, name)) > cell_w - 2))
            name[--n] = '\0';
        w = vd_width(vh, name);
        x += r.g_x + (icon - w) / 2;
        y += r.g_y + icon + 2;
        vd_text(vh, x, y, IS_CLEAR ? P_LIGHT : P_NAME, name);
    }
    vd_clip(vh, NULL);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

void dock_redraw(const GRECT *area)
{
    draw(area);
}

void dock_glass(WORD glass)
{
    WORD was = IS_CLEAR;

    solid = glass;
    if (win >= 0)
    {
        if (was != IS_CLEAR)
            draw(&r);
        wind_set(win, WF_GLASS, glass, BLUR, (WORD)(GLASS_RGB >> 16), (WORD)GLASS_RGB);
        rings(-1);
    }
}

/* the place in the menu bar: four small boxes in a frame */
static void place_show(void)
{
    static const ULONG c[4] = { 0x3a86ff, 0xea7413, 0x1f9a45, 0xd03a90 };
    WORD h = aes_ws(WSO_PLACE, 1, NULL), i, x, y;

    if (h < 10)
        return;
    if (!mini.pix && !pic_new(&mini, SMALL, h))
        return;
    pic_box(&mini, 0, 0, mini.w, mini.h, 0xffffff);
    x = (SMALL - 13) / 2;
    y = (h - 13) / 2;
    for (i = 0; i < 4; i++)
        pic_box(&mini, x + (i & 1) * 7, y + (i >> 1) * 7, 6, 6, c[i]);
    aes_ws(WSO_PLACE, SMALL, mini.pix);
}

/* ---- the window ---- */

/* a program has this workspace for itself (WF_TAB + 32): the dock waits in the menu bar */
static WORD covered(void)
{
    WORD top[4], tab[4];

    tab[0] = 0;
    if (wind_get(0, WF_TOP, (GRECT *)top) && (top[0] > 0))
        wind_get(top[0], WF_TAB, (GRECT *)tab);

    return tab[0] & 32;
}


static void open_it(WORD genie)
{
    GRECT desk, from;

    wind_get(0, WF_WORKXYWH, &desk);
    measure(&desk);
    win = wind_create(0, &r);
    if (win < 0)
        return;
    wind_set(win, WF_TAB, FLOATS | EVERYWHERE | KEEP_CLEAR, 0, 0, 0);
    dock_glass(solid);
    from.g_x = -1;
    if (genie)
    {
        from.g_x = aes_ws(WSO_PLACE, -1, NULL);
        from.g_y = 1;
        from.g_w = from.g_h = SMALL - 4;
    }
    wind_open(win, &r);
    if (from.g_x >= 0)
        dock_suck(win, 1, &from);
    draw(&r);
    rings(-2);
}

static void close_it(WORD genie)
{
    GRECT to;

    if (win < 0)
        return;
    if (genie)
    {
        to.g_x = aes_ws(WSO_PLACE, -1, NULL);
        to.g_y = 1;
        to.g_w = to.g_h = SMALL - 4;
        if (to.g_x >= 0)
            dock_suck(win, 0, &to);
    }
    wind_close(win);
    wind_delete(win);
    win = -1;
}

WORD dock_show(const DOCKED *list, WORD n, WORD glass)
{
    WORD i;

    if ((aes_ws(WSO_LAYERS, 2, NULL) & 0x101) != 0x101)
    {
        dock_hide();
        return 0;
    }
    n = min(n, DOCK_MOST);
    if (there && (n == items))
    {
        for (i = 0; (i < n) && (list[i].svg == item[i].svg) && same(list[i].name, item[i].name); i++)
            ;
        if (i == n)
            return 1;
    }
    solid = glass;
    items = n;
    for (i = 0; i < n; i++)
    {
        WORD k;

        for (k = 0; (k < 15) && list[i].name[k]; k++)
            names[i][k] = list[i].name[k];
        names[i][k] = '\0';
        item[i].name = names[i];
        item[i].svg = list[i].svg;
    }
    if (!there)
    {
        vh = v_open();
        if (!shp_there(vh))
        {
            v_close(vh);
            return 0;
        }
        vd_colour(vh, P_NAME, 0x101820);
        vd_colour(vh, P_LIGHT, 0xffffffL);
        there = 1;
        place_show();
    }
    if (win >= 0)
        close_it(0);
    if (!state.folded && !covered())
        open_it(0);

    return 1;
}

void dock_hide(void)
{
    if (!there)
        return;
    close_it(0);
    aes_ws(WSO_PLACE, 0, NULL);
    v_close(vh);
    there = 0;
}

WORD dock_there(void)  { return there; }
WORD dock_window(void) { return win; }

void dock_unfold(void)
{
    if (there && (win < 0))
        open_it(1);
}

void dock_fold(void)
{
    if (!there)
        return;
    if (win >= 0)
        close_it(1);
    else
        open_it(1);
    state.folded = win < 0;
    keep();
}

/* ---- the mouse ---- */

static WORD at(WORD x, WORD y)
{
    WORD i, px, py;

    x -= r.g_x;
    y -= r.g_y;
    if ((x >= r.g_w - 24) && (y < TOP))
        return FOLD;
    for (i = 0; i < items; i++)
    {
        place_of(i, &px, &py);
        if ((x >= px) && (x < px + icon) && (y >= py) && (y < py + icon + font_h))
            return i;
    }

    return GAP;
}

/* only this icon, or the button, again */
static void one_of(WORD n)
{
    GRECT c;
    WORD x, y;

    if (n >= 0)
    {
        place_of(n, &x, &y);
        c.g_x = r.g_x + x - 7;
        c.g_y = r.g_y + y - 2;
        c.g_w = icon + 14;
        c.g_h = cell_h + 1;
    }
    else if (n == FOLD)
    {
        c.g_x = r.g_x + r.g_w - 22;
        c.g_y = r.g_y + 2;
        c.g_w = 16;
        c.g_h = 12;
    }
    else
        return;
    draw(&c);
}

static void press(WORD n)
{
    WORD was = down;

    if (n == down)
        return;
    down = n;
    one_of(was);
    one_of(n);
}

WORD dock_clicked(void)
{
    GRECT desk;
    MRETS m;
    WORD x0, y0, x, y, on, moved = 0;

    if (win < 0)
        return -1;
    graf_mkstate(&m);
    on = at(m.x, m.y);
    x0 = m.x;
    y0 = m.y;
    if (on != GAP)
    {
        press(on);
        do
        {
            evnt_timer(15);
            graf_mkstate(&m);
            if ((m.buttons & 1) && ((m.x > x0 + 5) || (m.x < x0 - 5) || (m.y > y0 + 5) || (m.y < y0 - 5)))
            {
                on = GAP;               /* no click: the dock is to be moved */
                break;
            }
        }
        while (m.buttons & 1);
        press(NO_PRESS);
        if (on == FOLD)
            dock_fold();
        if (on != GAP)
            return (on >= 0) ? on : -1;
    }

    /* it comes along with the mouse */
    wind_get(0, WF_WORKXYWH, &desk);
    graf_mouse(4, NULL);                /* a flat hand */
    x0 -= r.g_x;
    y0 -= r.g_y;
    for (;;)
    {
        x = max(min(m.x - x0, desk.g_x + desk.g_w - r.g_w), desk.g_x);
        y = max(min(m.y - y0, desk.g_y + desk.g_h - r.g_h), desk.g_y);
        if ((x != r.g_x) || (y != r.g_y))
        {
            r.g_x = x;
            r.g_y = y;
            wind_set(win, WF_CURRXYWH, x, y, r.g_w, r.g_h);
            moved = 1;
        }
        if (!(m.buttons & 1))           /* (where he has let go counts, too) */
            break;
        evnt_timer(10);
        graf_mkstate(&m);
    }
    graf_mouse(0, NULL);
    if (moved)
    {
        /* in the right half it is the right edge that it stays at, however wide it is */
        x = desk.g_x + desk.g_w - r.g_x - r.g_w;
        if (x < r.g_x - desk.g_x)
            state.x = -2 - x;
        else
            state.x = (WORD)((1000L * (r.g_x - desk.g_x) + desk.g_w - 1) / desk.g_w);
        state.y = (WORD)((1000L * (r.g_y - desk.g_y) + desk.g_h - 1) / desk.g_h);
        keep();
    }

    return -1;
}

/* waves around this icon; back: they run towards it, as a window goes into it */
void dock_wave(WORD n, WORD back)
{
    if ((n >= 0) && (n < items))
        rings(back ? -3 - n : n);
}

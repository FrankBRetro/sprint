/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * panel.c - SPRPANEL.ACC: a control panel that runs control panel extensions
 * (*.CPX), those written for other panels too.
 *
 * The extensions are in \CPX on the boot drive.  At the start each one that
 * asks for it is run once, to put its saved settings into effect.  The
 * others stay on the disk until they are opened; only their headers (512
 * bytes each) are in memory.
 */
#include "cpx.h"
#include "look.h"
#include "kit.h"

#define MAXCPX      32
#define WORKW       256
#define WORKH       176
#define KIND        (NAME | CLOSER | MOVER)

typedef struct
{
    char name[14];
    char *mem;                  /* loaded: its text segment */
    long text, size;            /* ... and all of it */
    CPXINFO *info;
    WORD fixed;                 /* its resource has been fixed */
    CPXHEAD head;
} CPX;

static CPX *cpx[MAXCPX];        /* one Malloc each */
static CPX *shown[MAXCPX];      /* those in the window, in this order */
static WORD ncpx, nshown;
static char cpxpath[60] = "C:"; /* D:\SPRINT\CPX\*.CPX */
#define DIRLEN (strlen(cpxpath) - 5)
static char filename[70];

static WORD win = -1;           /* our window */
static GRECT work;
static CPX *cur;                /* the open extension */
static WORD closing;            /* close the window as well */
static WORD multi;              /* a multitasking AES */
static WORD here;               /* the workspace we are in, 0: there are none */
static WORD go_to;              /* the one to open the window in again */
static WORD planes;
static WORD count;              /* workspaces */

static WORD ev_mask;            /* for extensions that take events */
static MOBLK ev_m1, ev_m2;
static long ev_time;

static XCPB xcpb;

#if LOOKS
static WORD themed = 1;         /* what is in the window is ours, and drawn like the theme */
static const char *const *hints;    /* of the page that is open */
static WORD ours;               /* the open extension is one of ours, and has said so */
#else
#define themed  0
#endif

/* ---- drawing in the window -------------------------------------------- */

static GRECT dirty, part;
static WORD more;

static WORD rect_step(WORD field)
{
    WORD wh = win;

    do
    {
        wind_get(wh, field, &part);
        field = WF_NEXTXYWH;
        if (!part.g_w || !part.g_h)
        {
            more = 0;
            return 0;
        }
    } while (!rc_intersect(&dirty, &part));

    return 1;
}


static void draw_tree(OBJECT *tree, WORD obj, WORD depth, const GRECT *area)
{
    GRECT keep = dirty;

    if (win < 0)
        return;
    dirty = *area;
    wind_update(BEG_UPDATE);
    if (rc_intersect(&work, &dirty))
    {
        WORD ok;

        for (ok = rect_step(WF_FIRSTXYWH); ok; ok = rect_step(WF_NEXTXYWH))
        {
            if (themed)
                look_draw(tree, obj, depth, &part);
            else
                objc_draw(tree, obj, depth, &part);
        }
    }
    wind_update(END_UPDATE);
    dirty = keep;
}


static void obj_rect(OBJECT *tree, WORD obj, GRECT *r)
{
    objc_offset(tree, obj, &r->g_x, &r->g_y);
    r->g_w = tree[obj].ob_width;
    r->g_h = tree[obj].ob_height;
}


static void draw_obj(OBJECT *tree, WORD obj)
{
    GRECT r;

    obj_rect(tree, obj, &r);
    draw_tree(tree, 0, 8, &r);
}


static void set_state(OBJECT *tree, WORD obj, WORD state)
{
    if (tree[obj].ob_state != state)
    {
        tree[obj].ob_state = state;
        draw_obj(tree, obj);
    }
}


/* ---- services: resources ---------------------------------------------- */

static WORD pixels(WORD v, WORD size)
{
    WORD extra = (v >> 8) & 0xff;

    if (extra > 128)
        extra -= 256;
    return (v & 0xff) * size + extra;
}


static void x_obfix(OBJECT *tree, int obj)
{
    OBJECT *o = tree + obj;

    o->ob_x = pixels(o->ob_x, 8);
    o->ob_y = pixels(o->ob_y, 16);
    o->ob_width = pixels(o->ob_width, 8);
    o->ob_height = pixels(o->ob_height, 16);
}


static void x_fix(int nobs, int nfrstr, int nfrimg, int ntree, OBJECT *obj, TEDINFO *ted,
                  char **str, ICONBLK *icon, BITBLK *bit, long *frstr, long *frimg,
                  long *trindex, IMDOPE *imdope)
{
    WORD i;
    long n;

    for (i = 0; i < ntree; i++)
        trindex[i] = (long)(obj + trindex[i]);
    for (i = 0; i < nfrstr; i++)
        frstr[i] = (long)str[frstr[i]];
    for (i = 0; i < nfrimg; i++)
    {
        BITBLK *b = bit + frimg[i];

        frimg[i] = (long)b;
        b->bi_pdata = imdope[(long)b->bi_pdata].image;
    }

    for (i = 0; i < nobs; i++)
    {
        OBJECT *o = obj + i;

        x_obfix(obj, i);
        n = o->ob_spec.index;
        switch (o->ob_type & 0xff)
        {
        case G_TEXT:
        case G_BOXTEXT:
        case G_FTEXT:
        case G_FBOXTEXT:
            {
                TEDINFO *t = ted + n;

                o->ob_spec.ted = t;
                t->te_ptext = str[(long)t->te_ptext];
                t->te_ptmplt = str[(long)t->te_ptmplt];
                t->te_pvalid = str[(long)t->te_pvalid];
            }
            break;
        case G_ICON:
            {
                ICONBLK *b = icon + n;

                o->ob_spec.icon = b;
                b->ib_pmask = imdope[(long)b->ib_pmask].image;
                b->ib_pdata = imdope[(long)b->ib_pdata].image;
                b->ib_ptext = str[(long)b->ib_ptext];
            }
            break;
        case G_IMAGE:
            {
                BITBLK *b = bit + n;

                o->ob_spec.bit = b;
                b->bi_pdata = imdope[(long)b->bi_pdata].image;
            }
            break;
        case G_STRING:
        case G_BUTTON:
        case G_TITLE:
            o->ob_spec.string = str[n];
            break;
        }
    }
}


/* ---- services: the pop-up --------------------------------------------- */

#define MAXROWS     10

/* save (dir 0) or put back (1) what is under a pop-up */
static void under(WORD h, const GRECT *r, void *buf, WORD dir)
{
    MFDB screen, mem;
    WORD pxy[8];

    memset(&screen, 0, sizeof(screen));
    memset(&mem, 0, sizeof(mem));
    mem.addr = buf;
    mem.w = r->g_w;
    mem.h = r->g_h;
    mem.wdwidth = (r->g_w + 15) >> 4;
    mem.planes = planes;
    pxy[dir ? 4 : 0] = r->g_x;
    pxy[dir ? 5 : 1] = r->g_y;
    pxy[dir ? 6 : 2] = r->g_x + r->g_w - 1;
    pxy[dir ? 7 : 3] = r->g_y + r->g_h - 1;
    pxy[dir ? 0 : 4] = 0;
    pxy[dir ? 1 : 5] = 0;
    pxy[dir ? 2 : 6] = r->g_w - 1;
    pxy[dir ? 3 : 7] = r->g_h - 1;
    graf_mouse(M_OFF, NULL);
    if (dir)
        vro_cpyfm(h, 3, pxy, &mem, &screen);
    else
        vro_cpyfm(h, 3, pxy, &screen, &mem);
    graf_mouse(M_ON, NULL);
}


static char up_text[] = "  \001  ", down_text[] = "  \002  ";

static void fill_rows(OBJECT *t, TEDINFO *ted, char **items, WORD rows, WORD n, WORD top, WORD def)
{
    WORD i;

    for (i = 0; i < rows; i++)
    {
        if (t[i + 1].ob_type == G_BOXTEXT)      /* the few that need no scrolling */
        {
            memset(ted + i, 0, sizeof(TEDINFO));
            ted[i].te_ptext = items[i];
            ted[i].te_ptmplt = ted[i].te_pvalid = "";
            ted[i].te_font = 3;
            ted[i].te_color = 0x1180;
            ted[i].te_thickness = -1;
            ted[i].te_txtlen = strlen(items[i]) + 1;
            t[i + 1].ob_spec.ted = ted + i;
            continue;
        }
        t[i + 1].ob_spec.string = items[top + i];
        t[i + 1].ob_state = (top + i == def) ? CHECKED : 0;
    }
    if (top > 0)
    {
        t[1].ob_spec.string = up_text;
        t[1].ob_state = 0;
    }
    if (top + rows < n)
    {
        t[rows].ob_spec.string = down_text;
        t[rows].ob_state = 0;
    }
}


static void pop_draw(OBJECT *t, WORD o, WORD depth, const GRECT *clip)
{
    if (themed)
        look_draw(t, o, depth, clip);
    else
        objc_draw(t, o, depth, clip);
}


/* 'rh': the height of a row; with 20 there are lines between them */
static WORD popup(char **items, WORD n, WORD def, WORD rh, const GRECT *button)
{
    static OBJECT t[MAXROWS + 1];
    static TEDINFO ted[MAXROWS];
    GRECT screen, r, out, line;
    MRETS m;
    WORD i, k, w, rows, top = 0, sel = -1, now, h, first = 1, start, b, arrow, done = 0, kb = -1, ox, oy;
#if LOOKS
    WORD kf;
#endif
    void *buf;

    if (n <= 0)
        return -1;
    wind_get(0, WF_WORKXYWH, &screen);
    rows = min(n, MAXROWS);
    rows = min(rows, (screen.g_h - 4) / rh);
    for (w = 0, i = 0; i < n; i++)
        w = max(w, strlen(items[i]));
    w = max(w * 8, button->g_w);

    if ((def >= rows) && (def < n))
        top = min(def - rows / 2, n - rows);
    r.g_w = w;
    r.g_h = rows * rh;
    r.g_x = min(button->g_x, screen.g_x + screen.g_w - w - 4);
    r.g_x = max(r.g_x, screen.g_x + 2);
    r.g_y = button->g_y - ((def >= 0) ? (def - top) * rh : 0);
    r.g_y = min(r.g_y, screen.g_y + screen.g_h - r.g_h - 4);
    r.g_y = max(r.g_y, screen.g_y + 2);
#if LOOKS
    /* the window is a layer, and a pop-up is drawn into it: the title bar would cover it */
    if (look_theme && (r.g_h <= work.g_h - 5))
    {
        r.g_y = min(r.g_y, work.g_y + work.g_h - r.g_h - 3);
        r.g_y = max(r.g_y, work.g_y + 1);
    }
    kf = look_focus;
    look_focus = -1;
#endif

    memset(t, 0, sizeof(t));
    t[0].ob_next = -1;
    t[0].ob_head = 1;
    t[0].ob_tail = rows;
    t[0].ob_type = G_BOX;
    t[0].ob_state = SHADOWED;
    t[0].ob_spec.index = 0x00ff1100L;
    t[0].ob_x = r.g_x;
    t[0].ob_y = r.g_y;
    t[0].ob_width = r.g_w;
    t[0].ob_height = r.g_h;
    for (i = 1; i <= rows; i++)
    {
        t[i].ob_next = (i == rows) ? 0 : i + 1;
        t[i].ob_head = t[i].ob_tail = -1;
        t[i].ob_type = (rh == 16) ? G_STRING : G_BOXTEXT;
        t[i].ob_y = (i - 1) * rh;
        t[i].ob_width = w;
        t[i].ob_height = rh;
    }
    t[rows].ob_flags = LASTOB;

    /* the outline and the shadow are outside the box */
    out.g_x = r.g_x - 1;
    out.g_y = r.g_y - 1;
    out.g_w = r.g_w + 4;
    out.g_h = r.g_h + 4;

    wind_update(BEG_UPDATE);
    wind_update(BEG_MCTRL);
    h = xcpb.handle;
    buf = Malloc((long)((out.g_w + 15) >> 4) * 2 * out.g_h * planes);
    if (buf && (long)buf > 0)
        under(h, &out, buf, 0);
    else
        buf = NULL;
    fill_rows(t, ted, items, rows, n, top, def);
    pop_draw(t, 0, 1, &out);

    /*
     * press, move and release, or click and click again: a button that goes up
     * at once where it went down leaves the menu open
     */
    graf_mkstate(&m);
    b = m.buttons & 1;
    start = objc_find(t, 0, 1, m.x, m.y);
    for (;;)
    {
        now = (kb > 0) ? kb : objc_find(t, 0, 1, m.x, m.y);
        if (now < 1)
            now = -1;
        if (now != sel)
        {
            for (i = 1; i <= rows; i++)
            {
                WORD st = (t[i].ob_state & ~SELECTED) | ((i == now) ? SELECTED : 0);

                if (st != t[i].ob_state)
                {
                    t[i].ob_state = st;
                    line = out;         /* with the box behind it */
                    line.g_x = r.g_x;
                    line.g_w = r.g_w;
                    line.g_y = r.g_y + t[i].ob_y;
                    line.g_h = rh;
                    pop_draw(t, 0, 1, &line);
                }
            }
            sel = now;
        }
        if (done)
            break;
        /* resting on an arrow scrolls */
        arrow = ((sel == 1) && (top > 0)) || ((sel == rows) && (top + rows < n));
        ox = m.x;
        oy = m.y;
        mouse_key = 0;
        i = evnt_mouse(!b, m.x, m.y, arrow ? 80L : 0L, &m);
        k = mouse_key;
        mouse_key = -1;
        if ((m.x != ox) || (m.y != oy))
            kb = -1;
        if (k)
        {
            if ((k & 0xff) == 13)
                done = 1;
            else if (((k & 0xff) == 27) || (k == 0x6100))
            {
                kb = 0;                     /* none of them */
                sel = -1;
                break;
            }
            else if (k == 0x4800)
                kb = (sel > 1) ? sel - 1 : (sel < 0) ? rows : 1;
            else if (k == 0x5000)
                kb = (sel < 0) ? 1 : (sel < rows) ? sel + 1 : rows;
            continue;
        }
        if (i)
        {
            b = !b;
            if (b)
                first = 0;
            else
            {
                now = objc_find(t, 0, 1, m.x, m.y);
                if (!arrow && (!first || ((now > 0) && (now != start))))
                    done = 1;
                first = 0;
            }
        }
        else if (arrow)
        {
            now = objc_find(t, 0, 1, m.x, m.y);
            if (now != sel)
                continue;
            top += (sel == 1) ? -1 : 1;
            fill_rows(t, ted, items, rows, n, top, def);
            t[sel].ob_state |= SELECTED;
            pop_draw(t, 0, 1, &out);
        }
    }
    if (buf)
    {
        under(h, &out, buf, 1);
        Mfree(buf);
    }
    wind_update(END_MCTRL);
    wind_update(END_UPDATE);
    if (!buf)
        draw_tree(t, 0, 0, &out);
#if LOOKS
    look_focus = kf;
#endif

    return (sel > 0) ? top + sel - 1 : -1;
}


static int x_popup(char **items, int n, int def, int font, const GRECT *button,
                   const GRECT *world)
{
    (void)font;
    (void)world;
    return popup(items, n, def, 16, button);
}


/* ---- services: sliders ------------------------------------------------ */

static void x_size(OBJECT *tree, int base, int slider, int n, int visible, int dir, int minsize)
{
    WORD room = (dir == VERTICAL) ? tree[base].ob_height : tree[base].ob_width;
    long size = (n > visible) ? (long)room * visible / n : room;

    if (size < minsize)
        size = minsize;
    if (dir == VERTICAL)
        tree[slider].ob_height = (WORD)size;
    else
        tree[slider].ob_width = (WORD)size;
}


static WORD place(WORD room, WORD value, WORD lo, WORD hi)
{
    if (hi == lo)
        return 0;
    return (WORD)(((long)room * ((long)value - lo)) / ((long)hi - lo));
}


static void x_slx(OBJECT *tree, int base, int slider, int value, int lo, int hi, UPDATE f)
{
    tree[slider].ob_x = place(tree[base].ob_width - tree[slider].ob_width, value, lo, hi);
    if (f)
        f();
}


/* up is more */
static void x_sly(OBJECT *tree, int base, int slider, int value, int lo, int hi, UPDATE f)
{
    tree[slider].ob_y = place(tree[base].ob_height - tree[slider].ob_height, value, hi, lo);
    if (f)
        f();
}


static WORD clamp(long v, WORD lo, WORD hi)
{
    WORD a = min(lo, hi), b = max(lo, hi);

    return (v < a) ? a : (v > b) ? b : (WORD)v;
}


/* with the line around it */
static void wider(GRECT *r)
{
    r->g_x--;
    r->g_y--;
    r->g_w += 2;
    r->g_h += 2;
}


/*
 * only what changes: the ground where the knob has been, and the knob.  (All
 * of it, from the page up, flickers.)
 */
static void slide(OBJECT *tree, WORD base, WORD slider, WORD v, WORD lo, WORD hi, WORD *var,
                  WORD dir, UPDATE f)
{
    GRECT was, now, all;
    WORD d;

    if (v == *var)
        return;
    *var = v;
    obj_rect(tree, slider, &was);
    if (dir == VERTICAL)
        x_sly(tree, base, slider, v, lo, hi, f);
    else
        x_slx(tree, base, slider, v, lo, hi, f);
    obj_rect(tree, slider, &now);
    obj_rect(tree, base, &all);
    wider(&was);
    wider(&now);
#if LOOKS
    if (look_focus > 0)                     /* there is a frame around it */
    {
        for (d = 0; d < 2; d++)
        {
            wider(&was);
            wider(&now);
            wider(&all);
        }
        if (rc_intersect(&all, &was))
            draw_tree(tree, 0, 8, &was);
        if (rc_intersect(&all, &now))
            draw_tree(tree, 0, 8, &now);
        return;
    }
#endif
    if (dir == VERTICAL)
    {
        d = now.g_y - was.g_y;
        if (d < 0)
            was.g_y = max(was.g_y, now.g_y + now.g_h);
        was.g_h = min(was.g_h, (d < 0) ? -d : d);
    }
    else
    {
        d = now.g_x - was.g_x;
        if (d < 0)
            was.g_x = max(was.g_x, now.g_x + now.g_w);
        was.g_w = min(was.g_w, (d < 0) ? -d : d);
    }
    if (d && rc_intersect(&all, &was))
        draw_tree(tree, base, 0, &was);
    if (rc_intersect(&all, &now))
        draw_tree(tree, slider, 8, &now);
}


static void x_arrow(OBJECT *tree, int base, int slider, int obj, int inc, int lo, int hi,
                    WORD *var, int dir, UPDATE f)
{
    MRETS m;
    WORD first = 1;

    wind_update(BEG_MCTRL);
    if (obj >= 0)
        set_state(tree, obj, tree[obj].ob_state | SELECTED);
    do
    {
        slide(tree, base, slider, clamp((long)*var + inc, lo, hi), lo, hi, var, dir, f);
        evnt_timer(first ? 200L : 20L);
        first = 0;
        graf_mkstate(&m);
    } while (m.buttons & 1);
    if (obj >= 0)
        set_state(tree, obj, tree[obj].ob_state & ~SELECTED);
    wind_update(END_MCTRL);
}


static void drag(OBJECT *tree, WORD base, WORD slider, WORD lo, WORD hi, WORD *var, WORD dir,
                 UPDATE f)
{
    WORD bx, by, sx, sy, room, grip, pos, up;
    MRETS m;

    objc_offset(tree, base, &bx, &by);
    objc_offset(tree, slider, &sx, &sy);
    if (dir == VERTICAL)
        room = tree[base].ob_height - tree[slider].ob_height;
    else
        room = tree[base].ob_width - tree[slider].ob_width;
    if (room <= 0)
        return;

    wind_update(BEG_MCTRL);
    graf_mouse(4, NULL);                    /* the flat hand */
    graf_mkstate(&m);
    up = !(m.buttons & 1);
    grip = (dir == VERTICAL) ? m.y - sy : m.x - sx;
    while (!up)
    {
        long d = (long)hi - lo;

        up = evnt_mouse(0, m.x, m.y, 0L, &m);

        pos = clamp((dir == VERTICAL) ? room - (m.y - by - grip) : m.x - bx - grip, 0, room);
        d = (d * pos + ((d < 0) ? -room / 2 : room / 2)) / room;
        slide(tree, base, slider, clamp(lo + d, lo, hi), lo, hi, var, dir, f);
    }
    graf_mouse(0, NULL);
    wind_update(END_MCTRL);
}


static void x_dragx(OBJECT *tree, int base, int slider, int lo, int hi, WORD *var, UPDATE f)
{
    drag(tree, base, slider, lo, hi, var, 1, f);
}

static void x_dragy(OBJECT *tree, int base, int slider, int lo, int hi, WORD *var, UPDATE f)
{
    drag(tree, base, slider, lo, hi, var, VERTICAL, f);
}


/* ---- services: the rest ----------------------------------------------- */

/* a pointer result is wanted in a0 by some compilers, in d0 by others */
static GRECT *result(void *p)
{
    register long r asm("d0") = (long)p;

    __asm__ volatile ("move.l %0,%%a0" : : "d"(r) : "a0");
    return (GRECT *)r;
}

static GRECT *x_next(void)
{
    if (more && rect_step(WF_NEXTXYWH))
        return result(&part);
    more = 0;
    return result(NULL);
}

static GRECT *x_first(GRECT *r)
{
    dirty = *r;
    more = (win >= 0) && rc_intersect(&work, &dirty);
    if (more && rect_step(WF_FIRSTXYWH))
        return result(&part);
    more = 0;
    return result(NULL);
}

static void *x_buffer(void)
{
    return result(cur->head.buffer);
}

static void x_mask(int mask, MOBLK *m1, MOBLK *m2, long ms)
{
    ev_mask = mask;
    if (m1)
        ev_m1 = *m1;
    if (m2)
        ev_m2 = *m2;
    ev_time = ms;
}

static int x_alert(int id)
{
    static const char *const text[] =
    {
        "[2][Save these settings, for|the next start too?][ OK |Cancel]",
        "[1][There is not enough|memory for this.][ OK ]",
        "[1][The file could not be|read or written.][ OK ]",
        "[1][The file of this extension|was not found in \\CPX.][ OK ]"
    };

    if ((id < 0) || (id > 3))
        return 0;
    return form_alert(1, text[id]) == 1;
}

#if LOOKS
static void tree_draw(OBJECT *tree, WORD obj, WORD depth, const GRECT *clip)
{
    if (themed)
        look_draw(tree, obj, depth, clip);
    else
        objc_draw(tree, obj, depth, clip);
}


static void it_is_mine(const char *const *texts)
{
    ours = themed = 1;
    hints = texts;
    look_glass(win, 1);
}
#endif


static int x_getcookie(long id, long *value)
{
#if LOOKS
    static const LOOKER looker = { 1, it_is_mine, tree_draw };

    if (id == LOOK_COOKIE)              /* not in the jar: only our own extensions ask for it */
    {
        *value = (long)&looker;
        return 1;                       /* also with GEM's look: it may change at any time */
    }
#endif
    return getcookie(id, value);
}

static void x_mfsave(int save, void *mf)
{
    graf_mouse(save ? M_SAVE : M_RESTORE, mf);
}


static char *cpx_file(CPX *c)
{
    memcpy(filename, cpxpath, DIRLEN);
    strcpy(filename + DIRLEN, c->name);
    return filename;
}


/* write to the start of its data segment, in the file */
static int x_save(void *p, long n)
{
    struct { UWORD magic; long text, data; } ph;
    long fd = Fopen(cpx_file(cur), 2);
    WORD ok = 0;

    if (fd < 0)
    {
        x_alert(fd == -33 ? 3 : 2);
        return 0;
    }
    if ((Fseek(sizeof(CPXHEAD), (WORD)fd, 0) >= 0) && (Fread((WORD)fd, 10L, &ph) == 10L)
        && (ph.magic == 0x601a) && (n <= ph.data)
        && (Fseek(sizeof(CPXHEAD) + 28 + ph.text, (WORD)fd, 0) >= 0)
        && (Fwrite((WORD)fd, n, p) == n))
        ok = 1;
    Fclose((WORD)fd);
    if (!ok)
        x_alert(2);

    return ok;
}


/* ---- window messages -------------------------------------------------- */

/*
 * What any open extension needs.  'tree' (may be NULL) moves with the window
 * and is drawn.  Returns the message if it says that the extension must end.
 */
static WORD message(WORD *msg, OBJECT *tree)
{
    GRECT r;

    switch (msg[0])
    {
    case AC_CLOSE:
        if (multi)
            return 0;           /* our window is still there */
        win = -1;               /* the AES has closed it */
        closing = 1;
        return AC_CLOSE;
    case AP_TERM:
        closing = is_app ? 2 : 1;
        return AC_CLOSE;
    case AC_OPEN:
        if (here && msg[5] && (msg[5] != here))
        {
            go_to = msg[5];         /* called from another workspace: go there */
            closing = 1;
            return AC_CLOSE;
        }
        if (win >= 0)
            wind_set(win, WF_TOP, win, 0, 0, 0);
        return 0;
    }

#if LOOKS
    if (msg[0] == MS_THEME)             /* the user has chosen another look */
    {
        if ((win >= 0) && look_read(planes))
        {
            look_glass(win, themed);
            if (tree)
                draw_tree(tree, 0, 8, &work);
        }
        return 0;
    }
#endif

    if ((win < 0) || (msg[3] != win))
        return 0;

    switch (msg[0])
    {
    case WM_CLOSED:
        closing = 1;
        return WM_CLOSED;
    case WM_TOPPED:
        wind_set(win, WF_TOP, win, 0, 0, 0);
        break;
    case WM_MOVED:
        wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
        wind_get(win, WF_WORKXYWH, &work);
        if (tree)
        {
            tree[0].ob_x = work.g_x;
            tree[0].ob_y = work.g_y;
        }
        break;
    case WM_REDRAW:
        if (tree)
        {
            memcpy(&r, msg + 4, sizeof(r));
            draw_tree(tree, 0, 8, &r);
        }
        break;
    }

    return 0;
}


/* TRUE if our window is the active one */
static WORD on_top(void)
{
    GRECT r;

    wind_get(0, WF_TOP, &r);
    return r.g_x == win;
}


/* ---- form_do() in the window ------------------------------------------ */

static WORD next_field(OBJECT *tree, WORD obj, WORD step)
{
    WORD i, last;

    for (last = 0; !(tree[last].ob_flags & LASTOB); last++)
        ;
    for (i = obj + step; (i >= 0) && (i <= last); i += step)
        if ((tree[i].ob_flags & EDITABLE) && !(tree[i].ob_flags & HIDETREE)
            && !(tree[i].ob_state & DISABLED))
            return i;

    return 0;
}


#if LOOKS
/*
 * The same for our own pages in a look: the AES's form_button() would draw GEM's
 * buttons.  Tab and the arrows go to everything that can be used, not only to fields:
 * look_focus.
 */
static void again(OBJECT *tree, WORD o)     /* an object, and the ground behind it */
{
    GRECT r;

    if (o <= 0)
        return;
    obj_rect(tree, o, &r);
    r.g_x -= 4;
    r.g_y -= 4;
    r.g_w += 8;
    r.g_h += 8;
    draw_tree(tree, 0, 8, &r);
}


static WORD usable(OBJECT *tree, WORD o)
{
    UWORD f = tree[o].ob_flags, type = tree[o].ob_type & 0xff;

    if ((f & HIDETREE) || (tree[o].ob_state & DISABLED) || !(f & (SELECTABLE | EXIT | TOUCHEXIT | EDITABLE)))
        return 0;
    /* of a slider the knob only, and of several that exclude each other the chosen one */
    if ((type == G_BOXCHAR) || (type == G_BOX))
        return 0;
    return !(f & RBUTTON) || (tree[o].ob_state & SELECTED);
}


static WORD next_use(OBJECT *tree, WORD o, WORD step)
{
    WORD last, i, n;

    for (last = 0; !(tree[last].ob_flags & LASTOB); last++)
        ;
    for (i = max(o, 0), n = 0; n <= last; n++)
    {
        i += step;
        if (i > last)
            i = 1;
        if (i < 1)
            i = last;
        if (usable(tree, i))
            return i;
    }
    return o;
}


static void focus(OBJECT *tree, WORD o)
{
    WORD was = look_focus;

    look_focus = o;
    if (was != o)
    {
        again(tree, was);
        again(tree, o);
    }
}


static WORD is_knob(OBJECT *tree, WORD o)
{
    return (o > 1) && (tree[o - 1].ob_head == o);
}


static void choose(OBJECT *tree, WORD o)    /* one of several */
{
    WORD i;

    for (i = 1; ; i++)
    {
        if ((tree[i].ob_flags & RBUTTON) && (i != o) && (tree[i].ob_state & SELECTED))
        {
            tree[i].ob_state &= ~SELECTED;
            again(tree, i);
        }
        if (tree[i].ob_flags & LASTOB)
            break;
    }
    tree[o].ob_state |= SELECTED;
    again(tree, o);
}


/* it is used, by a click or a key: what x_form_do() returns then, or 0 to go on */
static WORD use(OBJECT *tree, WORD o, WORD clicks)
{
    UWORD f = tree[o].ob_flags;
    WORD x, y, in, now;
    GRECT r;
    MRETS m;

    if (tree[o].ob_state & DISABLED)
        return 0;
    if (f & RBUTTON)
        choose(tree, o);
    else if ((f & EXIT) && !(f & TOUCHEXIT) && clicks)
    {
        obj_rect(tree, o, &r);
        tree[o].ob_state |= SELECTED;
        again(tree, o);
        graf_mkstate(&m);
        for (in = 1; m.buttons & 1; )
        {
            x = m.x;
            y = m.y;
            evnt_mouse(0, x, y, 0L, &m);
            now = (m.x >= r.g_x) && (m.x < r.g_x + r.g_w) && (m.y >= r.g_y) && (m.y < r.g_y + r.g_h);
            if (now != in)
            {
                in = now;
                tree[o].ob_state ^= SELECTED;
                again(tree, o);
            }
        }
        if (!in)
            return 0;
    }
    else if (f & SELECTABLE)
    {
        tree[o].ob_state ^= SELECTED;
        again(tree, o);
    }
    if (f & (EXIT | TOUCHEXIT))
        return o | ((clicks == 2) ? 0x8000 : 0);
    if (clicks)                             /* until the button is up */
    {
        graf_mkstate(&m);
        while (m.buttons & 1)
            evnt_mouse(0, m.x, m.y, 0L, &m);
    }
    return 0;
}


/* the object with this letter at its start: Alternate */
static WORD letter(OBJECT *tree, WORD key)
{
    const char *const *tables = (const char *const *)xbios(16, -1L, -1L, -1L);
    WORD c = (UBYTE)tables[0][(key >> 8) & 127] | 0x20, i;

    if ((c < 'a') || (c > 'z'))
        return 0;
    for (i = 1; ; i++)
    {
        if (((tree[i].ob_type & 0xff) == G_BUTTON) && !(tree[i].ob_flags & HIDETREE)
            && ((*tree[i].ob_spec.string | 0x20) == c))
            return i;
        if (tree[i].ob_flags & LASTOB)
            return 0;
    }
}


static WORD form_themed(OBJECT *tree, WORD field, WORD *msg)
{
    WORD ev, key, clicks, idx = 0, obj = 0, end, to, i, scan;
    WORD hx = -1, hy = -1, shown_hint = 0;
    GRECT h;
    MOBLK moved;
    MRETS m;

    tree[0].ob_x = work.g_x;
    tree[0].ob_y = work.g_y;
    if (field <= 0)
        field = look_focus;
    if ((field <= 0) || !usable(tree, field))
        field = next_field(tree, 0, 1);
    if (field && (field != look_focus))
        focus(tree, field);
    to = field;
    field = 0;

    for (;;)
    {
        /* the cursor goes where the focus is */
        if (to >= 0)
        {
            if (field)
                objc_edit(tree, field, 0, &idx, 3);
            focus(tree, to);
            field = (to && (tree[to].ob_flags & EDITABLE)) ? to : 0;
            idx = 0;
            if (field)
                objc_edit(tree, field, 0, &idx, 1);
            to = -1;
        }
        if (obj)
            break;

        graf_mkstate(&m);
        moved.m_out = 1;
        moved.m_x = m.x;
        moved.m_y = m.y;
        moved.m_w = moved.m_h = 1;
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD | (hints ? MU_M1 : 0)
                        | ((hints && (hx != m.x || hy != m.y)) ? MU_TIMER : 0),
                        2, &moved, NULL, msg, 900L, &m, &key, &clicks);
        if (shown_hint)
        {
            shown_hint = 0;
            draw_tree(tree, 0, 8, &h);
            if (field)
                objc_edit(tree, field, 0, &idx, 1);     /* it may have been below */
        }
        if (ev == MU_TIMER)
        {
            hx = m.x;
            hy = m.y;
            i = on_top() ? objc_find(tree, 0, 8, hx, hy) : -1;
            if ((i > 0) && !hints[i] && is_knob(tree, i))
                i--;
            if ((i > 0) && hints[i])
            {
                if (field)
                    objc_edit(tree, field, 0, &idx, 3);
                h.g_w = strlen(hints[i]) * 8 + 10;
                h.g_x = max(min(hx, work.g_x + work.g_w - h.g_w - 2), work.g_x + 2);
                h.g_y = (hy + 40 > work.g_y + work.g_h) ? hy - 26 : hy + 18;
                look_hint(h.g_x, h.g_y, hints[i], &h);
                shown_hint = 1;
            }
            continue;
        }
        if (ev & MU_MESAG)
        {
            if (field && ((msg[0] == WM_REDRAW) || (msg[0] == WM_MOVED)))
                objc_edit(tree, field, 0, &idx, 3);
            end = message(msg, tree);
            if (end)
            {
                msg[0] = end;
                return -1;
            }
            if ((msg[0] == WM_REDRAW) || (msg[0] == MS_THEME))
                return -1;                  /* the extension may have something to add */
            if (field && (msg[0] == WM_MOVED))
                objc_edit(tree, field, 0, &idx, 1);
        }
        if (ev & MU_KEYBD)
        {
            WORD c = key & 0xff, f = look_focus;

            scan = (key >> 8) & 0xff;
            if (!c && ((scan >= 0x3b && scan <= 0x44) || key == 0x6200 || key == 0x6100))
            {
                msg[0] = CT_KEY;
                msg[3] = key;
                if (field)
                    objc_edit(tree, field, 0, &idx, 3);
                return -1;
            }
            if (c == 9)
                to = next_use(tree, f, (m.kstate & 3) ? -1 : 1);
            else if ((c == 13) || (scan == 0x72))
            {
                for (i = 1; ; i++)
                {
                    if (tree[i].ob_flags & DEFAULT)
                    {
                        obj = use(tree, i, 0);
                        to = look_focus;
                        break;
                    }
                    if (tree[i].ob_flags & LASTOB)
                        break;
                }
            }
            else if ((m.kstate & 8) && ((i = letter(tree, key)) != 0))
            {
                obj = use(tree, i, 0);
                to = i;
            }
            else if (field && (c || (scan == 0x4b) || (scan == 0x4d) || (scan == 0x53)))
                objc_edit(tree, field, key, &idx, 2);
            else if ((scan == 0x48) || (scan == 0x50))
                to = next_use(tree, f, (scan == 0x48) ? -1 : 1);
            else if (((scan == 0x4b) || (scan == 0x4d)) && (f > 0))
            {
                if (is_knob(tree, f))       /* the arrows of a slider: kit.h */
                    obj = to = f + ((scan == 0x4b) ? K_LESS - K_KNOB : K_MORE - K_KNOB);
                else if (tree[f].ob_flags & RBUTTON)
                {
                    i = f + ((scan == 0x4b) ? -1 : 1);
                    if (tree[i].ob_flags & RBUTTON)
                    {
                        choose(tree, i);
                        to = i;
                    }
                }
                if (obj)
                    to = f;
            }
            else if ((c == ' ') && (f > 0) && !is_knob(tree, f))
            {
                obj = use(tree, f, 0);
                to = f;
            }
        }
        if (!obj && (ev & MU_BUTTON) && on_top())
        {
            i = objc_find(tree, 0, 8, m.x, m.y);
            if (i > 0)
            {
                if (tree[i].ob_flags & (SELECTABLE | EXIT | TOUCHEXIT))
                    obj = use(tree, i, clicks);
                if (usable(tree, i))
                    to = i;
                if (obj && (to < 0))
                    to = look_focus;
            }
        }
    }
    if (field)
        objc_edit(tree, field, 0, &idx, 3);

    return obj;
}
#endif


static int x_form_do(OBJECT *tree, int field, WORD *msg)
{
    WORD ev, key, clicks, idx = 0, obj, go = 1, newkey, nxt, end;
    MRETS m;

#if LOOKS
    if (themed && look_theme)
        return form_themed(tree, field, msg);
#endif
    if (!field || !(tree[field].ob_flags & EDITABLE))
        field = next_field(tree, field, 1);
    tree[0].ob_x = work.g_x;
    tree[0].ob_y = work.g_y;
    if (field)
        objc_edit(tree, field, 0, &idx, 1);

    while (go)
    {
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD, 2, NULL, NULL, msg, 0L, &m, &key,
                        &clicks);
        obj = 0;
        if (ev & MU_MESAG)
        {
            if (field && ((msg[0] == WM_REDRAW) || (msg[0] == WM_MOVED)))
                objc_edit(tree, field, 0, &idx, 3);     /* cursor off */
            end = message(msg, tree);
            if (end)
            {
                msg[0] = end;
                return -1;
            }
            if (field && ((msg[0] == WM_REDRAW) || (msg[0] == WM_MOVED)))
                objc_edit(tree, field, 0, &idx, 1);
            if ((msg[0] == WM_REDRAW) || (themed && (msg[0] == MS_THEME)))
            {
                if (field && (msg[0] == WM_REDRAW))
                    objc_edit(tree, field, 0, &idx, 3);
                return -1;      /* the extension may have something to add */
            }
        }
        if (ev & MU_KEYBD)
        {
            WORD ascii = key & 0xff;

            if (!ascii && (((key >> 8) >= 0x3b && (key >> 8) <= 0x44) || key == 0x6200
                           || key == 0x6100))
            {
                msg[0] = CT_KEY;
                msg[3] = key;
                if (field)
                    objc_edit(tree, field, 0, &idx, 3);
                return -1;
            }
            wind_update(BEG_UPDATE);
            nxt = field;
            go = form_keybd(tree, field, 0, key, &nxt, &newkey);
            if (!go)
                obj = nxt;
            else if (nxt && (nxt != field))
            {
                if (field)
                    objc_edit(tree, field, 0, &idx, 3);
                field = nxt;
                objc_edit(tree, field, 0, &idx, 1);
            }
            else if (newkey && field)
                objc_edit(tree, field, newkey, &idx, 2);
            wind_update(END_UPDATE);
        }
        if (go && (ev & MU_BUTTON) && on_top())
        {
            obj = objc_find(tree, 0, 8, m.x, m.y);
            if (obj >= 0)
            {
                wind_update(BEG_UPDATE);
                go = form_button(tree, obj, clicks, &nxt);
                if (go && nxt && (nxt != field) && (tree[nxt].ob_flags & EDITABLE))
                {
                    if (field)
                        objc_edit(tree, field, 0, &idx, 3);
                    field = nxt;
                    objc_edit(tree, field, 0, &idx, 1);
                }
                wind_update(END_UPDATE);
                if (!go)
                    obj = nxt;
            }
        }
    }
    if (field)
        objc_edit(tree, field, 0, &idx, 3);

    return obj;
}


/* ---- loading ----------------------------------------------------------- */

static long flush(void)
{
    /* the instruction cache still has the old contents: 68030 and up */
    extern long flush_cache(void);

    return flush_cache();
}


static WORD load(CPX *c)
{
    struct { UWORD magic; long text, data, bss, sym, res, flags; UWORD absflag; } __attribute__((packed)) ph;
    long fd, size, first;
    char *mem, *p, *end;
    UBYTE buf[128];
    WORD i, n, err = 2;

    if (c->mem)
        return 1;
    fd = Fopen(cpx_file(c), 0);
    if (fd < 0)
    {
        x_alert(3);
        return 0;
    }
    mem = NULL;
    if ((Fseek(sizeof(CPXHEAD), (WORD)fd, 0) < 0)
        || (Fread((WORD)fd, 28L, &ph) != 28L) || (ph.magic != 0x601a))
        goto fail;
    size = ph.text + ph.data;
    mem = Malloc(size + ph.bss);
    if (!mem || ((long)mem < 0))
    {
        mem = NULL;
        err = 1;
        goto fail;
    }
    if (Fread((WORD)fd, size, mem) != size)
        goto fail;
    if (!ph.absflag)
    {
        if (ph.sym && (Fseek(ph.sym, (WORD)fd, 1) < 0))
            goto fail;
        if (Fread((WORD)fd, 4L, &first) != 4L)
            first = 0;
        if (first)
        {
            p = mem + first;
            end = mem + size - 4;
            if ((first < 0) || (p > end))
                goto fail;
            *(long *)p += (long)mem;
            for (;;)
            {
                n = (WORD)Fread((WORD)fd, (long)sizeof(buf), buf);
                if (n <= 0)
                    break;
                for (i = 0; (i < n) && buf[i]; i++)
                {
                    if (buf[i] == 1)
                    {
                        p += 254;
                        continue;
                    }
                    p += buf[i];
                    if (p > end)
                        goto fail;
                    *(long *)p += (long)mem;
                }
                if (i < n)
                    break;
            }
        }
    }
    Fclose((WORD)fd);
    memset(mem + size, 0, ph.bss);
    Supexec(flush);
    c->mem = mem;
    c->text = ph.text;
    c->size = size + ph.bss;
    c->fixed = 0;
    return 1;

fail:
    Fclose((WORD)fd);
    if (mem)
        Mfree(mem);
    x_alert(err);
    return 0;
}


static void unload(CPX *c)
{
    if (c->mem && !(c->head.flags & CPX_RESIDENT))
    {
        Mfree(c->mem);
        c->mem = NULL;
        c->info = NULL;
    }
}


/* call its first function; the result comes in a0 or in d0 */
extern long call_init(void *entry, XCPB *x, long *a0);

/* is this where its CPXINFO is?  Then that has a function first */
static WORD is_info(CPX *c, long p)
{
    long f;

    if ((p & 1) || (p < (long)c->mem) || (p > (long)c->mem + c->size - (long)sizeof(CPXINFO)))
        return 0;
    f = *(long *)p;
    return (f >= (long)c->mem) && (f < (long)c->mem + c->text);
}


static CPXINFO *init(CPX *c, WORD booting)
{
    long a, d;

    cur = c;
    xcpb.booting = booting;
    xcpb.skip_fix = c->fixed;
    d = call_init(c->mem, &xcpb, &a);
    c->fixed = 1;
    if (booting)
        return NULL;            /* only whether it is there matters then */
    if (is_info(c, a))
        return (CPXINFO *)a;
    return is_info(c, d) ? (CPXINFO *)d : NULL;
}


static void forget_all(void)
{
    WORD i;

    for (i = 0; i < ncpx; i++)
    {
        if (cpx[i]->mem)
            Mfree(cpx[i]->mem);
        Mfree(cpx[i]);
    }
    ncpx = nshown = 0;
}


/*
 * An extension sets colours on our workstation.  With 16 bits and more they would be
 * ours alone: the AES draws with its own.  So ours are the AES's before an extension
 * runs, and what it has changed is the AES's afterwards, which draws all again then
 * and tells the desktop.
 */
static WORD aes_handle(void)
{
    WORD d;

    return graf_handle(&d, &d, &d, &d);
}

static void give_colours(void)
{
    GRECT r;

    if (!v_colours(xcpb.handle, aes_handle()))
        return;
    wind_get(0, WF_WORKXYWH, &r);
    aes_in[0] = 3;              /* form_dial(FMD_FINISH) */
    aes_in[1] = aes_in[2] = aes_in[3] = aes_in[4] = 0;
    aes_in[5] = r.g_x;
    aes_in[6] = r.g_y;
    aes_in[7] = r.g_w;
    aes_in[8] = r.g_h;
    aes(51, 9, 1, 0);
}


static void find_all(void)
{
    DTABUF dta;
    void *old = Fgetdta();
    WORD i, j, r;
    long fd;
    CPX *c;

    forget_all();
    Fsetdta(&dta);
    for (r = Fsfirst(cpxpath, 0); !r && (ncpx < MAXCPX); r = Fsnext())
    {
        c = Malloc(sizeof(CPX));
        if (!c || ((long)c < 0))
            break;
        memset(c, 0, sizeof(CPX));
        strcpy(c->name, dta.name);
        fd = Fopen(cpx_file(c), 0);
        if (fd >= 0)
        {
            if (Fread((WORD)fd, (long)sizeof(CPXHEAD), &c->head) != sizeof(CPXHEAD))
                c->head.magic = 0;
            Fclose((WORD)fd);
        }
        if (c->head.magic != CPX_MAGIC)
        {
            Mfree(c);
            continue;
        }
        /* two versions of the same one: keep the newer */
        for (i = 0; i < ncpx; i++)
            if (cpx[i]->head.id == c->head.id)
                break;
        if (i < ncpx)
        {
            if (cpx[i]->head.version >= c->head.version)
            {
                Mfree(c);
                continue;
            }
            Mfree(cpx[i]);
            cpx[i] = c;
        }
        else
            cpx[ncpx++] = c;
    }
    Fsetdta(old);

    v_colours(aes_handle(), xcpb.handle);
    for (i = 0; i < ncpx; i++)
    {
        c = cpx[i];
        if (c->head.flags & (CPX_BOOTINIT | CPX_SETONLY))
        {
            if (load(c))
            {
                init(c, 1);
                if (c->head.flags & CPX_SETONLY)
                    c->head.flags &= ~CPX_RESIDENT;
                unload(c);
            }
        }
        if (c->head.flags & CPX_SETONLY)
            continue;
        /* in the order of their titles */
        for (j = nshown++; j > 0; j--)
        {
            const char *a = shown[j - 1]->head.i_text, *b = c->head.i_text;

            while (*a && ((*a | 32) == (*b | 32)))
                a++, b++;
            if ((*a | 32) <= (*b | 32))
                break;
            shown[j] = shown[j - 1];
        }
        shown[j] = c;
    }
    cur = NULL;
    give_colours();
}


/* ---- the main view ----------------------------------------------------- */

#define ROWS        4
#define ROWH        33
#define LISTY       40

enum
{
    ROOT, STRIP, TIME, DATE,
    OPTIONS,
    ROW0,                                   /* four times: box, icon, title */
    UP = ROW0 + 3 * ROWS, TRACK, KNOB, DOWN,
    NMENU
};

static OBJECT menu[NMENU];
static ICONBLK icons[ROWS];
static TEDINFO titles[ROWS];
static WORD sel = -1, first;                /* the row that is selected; at the top */

static char time_text[8], date_text[12];
static TEDINFO time_ted = { time_text, "", "", 3, 0, 2, 0x1100, 0, 0, 8, 1 };
static TEDINFO date_ted = { date_text, "", "", 3, 0, 2, 0x1100, 0, 0, 12, 1 };
static TEDINFO option_ted = { "Options", "", "", 3, 0, 2, 0x1180, 0, -1, 8, 1 };


static OBJECT *obj(OBJECT *t, WORD i, WORD parent, WORD type, WORD flags, long spec, WORD x, WORD y,
                   WORD w, WORD h)
{
    OBJECT *o = t + i;

    o->ob_next = parent;
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = flags;
    o->ob_state = 0;
    o->ob_spec.index = spec;
    o->ob_x = x;
    o->ob_y = y;
    o->ob_width = w;
    o->ob_height = h;
    if (parent >= 0)
    {
        if (t[parent].ob_head < 0)
            t[parent].ob_head = i;
        else
            t[t[parent].ob_tail].ob_next = i;
        t[parent].ob_tail = i;
    }

    return o;
}


/* what all our own pages have: the grey ground and the strip with the clock */
static void page(OBJECT *t)
{
    obj(t, ROOT, -1, G_BOX, 0, 0x00001141L, work.g_x, work.g_y, WORKW, WORKH);
    obj(t, STRIP, ROOT, G_BOX, 0, 0x00ff1100L, -1, -1, WORKW + 2, 17);
    obj(t, TIME, STRIP, G_TEXT, 0, (long)&time_ted, 17, 0, 102, 16);
    obj(t, DATE, STRIP, G_TEXT, 0, (long)&date_ted, 143, 0, 104, 16);
}


static void main_tree(void)
{
    WORD i, n, k;

    page(menu);
    obj(menu, OPTIONS, ROOT, G_BOXTEXT, 0, (long)&option_ted, 20, 18, 96, 18)->ob_state = SHADOWED;

    first = min(first, max(nshown - ROWS, 0));
    for (i = 0; i < ROWS; i++)
    {
        CPX *c = (first + i < nshown) ? shown[first + i] : NULL;
        ICONBLK *b = icons + i;
        TEDINFO *t = titles + i;
        WORD on = c && (first + i == sel);      /* selected: white on black */

        k = ROW0 + 3 * i;
        obj(menu, k, ROOT, G_BOX, 0, on ? 0x00ff1171L : 0x00ff1100L, 4, LISTY + i * ROWH, 231,
            ROWH + ((i < ROWS - 1) ? 1 : 0));
        obj(menu, k + 1, k, G_ICON, c ? 0 : HIDETREE, (long)b, 8, 1, 88, 31);
        obj(menu, k + 2, k, G_TEXT, c ? 0 : HIDETREE, (long)t, 94, 9, 134, 16);
        if (!c)
            continue;
        memset(b, 0, sizeof(ICONBLK));
        b->ib_pmask = b->ib_pdata = c->head.icon;
        b->ib_ptext = c->head.i_text;
        b->ib_char = on ? 0x0100 : c->head.i_color & 0xff00;
        b->ib_xicon = 28;
        b->ib_wicon = 32;
        b->ib_hicon = 24;
        n = min(strlen(c->head.i_text) * 6 + 2, 86);
        b->ib_wtext = n;
        b->ib_xtext = (88 - n) / 2;
        b->ib_ytext = 24;
        b->ib_htext = 7;
        c->head.title[17] = '\0';
        memset(t, 0, sizeof(TEDINFO));
        t->te_ptext = c->head.title;
        t->te_ptmplt = t->te_pvalid = "";
        t->te_font = 3;
        t->te_color = on ? 0x1000 : 0x1100;
        t->te_txtlen = 18;
        t->te_tmplen = 1;
    }

    obj(menu, UP, ROOT, G_BOXCHAR, 0, 0x01ff1100L, 235, LISTY, 18, 18);
    obj(menu, TRACK, ROOT, G_BOX, 0, 0x00ff1111L, 235, LISTY + 19, 18, ROWS * ROWH - 38);
    obj(menu, KNOB, TRACK, G_BOX, 0, 0x00ff1100L, 0, 0, 18, 18);
    obj(menu, DOWN, ROOT, G_BOXCHAR, LASTOB, 0x02ff1100L, 235, LISTY + ROWS * ROWH - 18, 18, 18);
    x_size(menu, TRACK, KNOB, max(nshown, 1), ROWS, VERTICAL, 12);
    x_sly(menu, TRACK, KNOB, first, max(nshown - ROWS, 0), 0, NULL);
}


static WORD drawn;                          /* the 'first' that is on the screen */

static void draw_menu(void)
{
    if (win < 0)
        return;
    main_tree();
    drawn = first;
    draw_tree(menu, ROOT, 8, &work);
}


/* ---- the clock --------------------------------------------------------- */

static WORD date_order;                     /* 0 mdy, 1 dmy, 2 ymd */
static char date_sep;

static void two(char *p, WORD v)
{
    p[0] = '0' + v / 10;
    p[1] = '0' + v % 10;
}


/* 'digits' (hhmm, or the date in our order) with its separators */
static void show_digits(WORD which, const char *digits)
{
    char *d = (which == TIME) ? time_text : date_text;
    WORD i, n = 0;

    for (i = 0; i < ((which == TIME) ? 4 : 6); i++)
    {
        if (i && !(i & 1))
            d[n++] = (which == TIME) ? ':' : date_sep;
        d[n++] = digits[i];
    }
    d[n] = '\0';
}


static void get_digits(WORD which, char *digits)
{
    if (which == TIME)
    {
        UWORD t = (UWORD)gemdos(0x2c);

        two(digits, t >> 11);
        two(digits + 2, (t >> 5) & 63);
    }
    else
    {
        UWORD t = (UWORD)gemdos(0x2a);
        WORD y = (80 + (t >> 9)) % 100, m = (t >> 5) & 15, d = t & 31;

        two(digits, (date_order == 0) ? m : (date_order == 1) ? d : y);
        two(digits + 2, (date_order == 1) ? m : (date_order == 0) ? d : m);
        two(digits + 4, (date_order == 2) ? d : y);
    }
}


static void set_digits(WORD which, const char *digits)
{
    static const char length[13] = { 0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    WORD v[3], i, y, m, d;
    UWORD dd = (UWORD)gemdos(0x2a), tt = (UWORD)gemdos(0x2c);

    for (i = 0; i < ((which == TIME) ? 2 : 3); i++)
        v[i] = (digits[2 * i] - '0') * 10 + digits[2 * i + 1] - '0';
    if (which == TIME)
    {
        if ((v[0] > 23) || (v[1] > 59))
            return;
        tt = (v[0] << 11) | (v[1] << 5);
        gemdos(0x2d, (int)tt);
    }
    else
    {
        y = (date_order == 2) ? v[0] : v[2];
        m = (date_order == 0) ? v[0] : v[1];
        d = (date_order == 0) ? v[1] : (date_order == 1) ? v[0] : v[2];
        if (y < 80)
            y += 100;
        if ((m < 1) || (m > 12) || (d < 1) || (d > length[m]) || ((m == 2) && (d == 29) && (y & 3)))
            return;
        dd = ((y - 80) << 9) | (m << 5) | d;
        gemdos(0x2b, (int)dd);
    }
    xbios(22, ((long)dd << 16) | tt);       /* Settime(): the clock itself */
}


static WORD differs(const char *a, const char *b)
{
    while (*a && (*a == *b))
        a++, b++;
    return *a != *b;
}


/* read the clock; TRUE if the texts have changed */
static WORD clock_step(void)
{
    char digits[8], was[2][16];

    strcpy(was[0], time_text);
    strcpy(was[1], date_text);
    get_digits(TIME, digits);
    show_digits(TIME, digits);
    get_digits(DATE, digits);
    show_digits(DATE, digits);

    return differs(was[0], time_text) || differs(was[1], date_text);
}


static void clock_init(void)
{
    long v;

    if (getcookie(0x5f494454L /* _IDT */, &v))
    {
        date_order = (WORD)(v >> 8) & 15;
        date_sep = (char)v;
    }
    else
        date_order = xcpb.country ? 1 : 0;
    if (date_order > 2)
        date_order = 2;
    if ((UBYTE)date_sep <= ' ')
        date_sep = '/';
}


/*
 * the time or the date has been clicked on: digits replace it from the start,
 * Return or a click sets it, Esc leaves it.  Returns the message, if one says
 * that we must end.
 */
static WORD edit_clock(WORD which)
{
    WORD msg[8], key, clicks, ev, n, len = (which == TIME) ? 4 : 6, end = 0, done = 0, obj;
    char digits[8];
    MRETS m;

    get_digits(which, digits);
    n = len;
    set_state(menu, which, SELECTED);
    while (!done)
    {
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD, 1, NULL, NULL, msg, 0L, &m, &key, &clicks);
        if (ev & MU_MESAG)
        {
            end = message(msg, menu);
            if (end)
                return end;
        }
        if (ev & MU_KEYBD)
        {
            WORD c = key & 0xff;

            if ((c >= '0') && (c <= '9'))
            {
                if (n == len)
                {
                    memset(digits, '_', len);
                    n = 0;
                }
                digits[n++] = c;
            }
            else if ((c == 8) && n)
                digits[--n] = '_';
            else if (c == 13)
                done = 1;
            else if (c == 27)
                done = 2;
            show_digits(which, digits);
            draw_obj(menu, which);
        }
        if ((ev & MU_BUTTON) && on_top())
        {
            obj = objc_find(menu, ROOT, 8, m.x, m.y);
            done = (obj == which) ? 0 : 1;
        }
    }
    if ((done == 1) && (n == len))
        set_digits(which, digits);
    clock_step();
    set_state(menu, which, 0);

    return 0;
}


/* ---- About and CPX Info: a page in the window -------------------------- */

#define NLINES  7

static void info_page(char *const *lines)
{
    static OBJECT t[OPTIONS + 2 + NLINES];
    WORD i, n = OPTIONS + 1, msg[8], len, r;

    page(t);
    obj(t, OPTIONS, ROOT, G_BOX, 0, 0x00ff1100L, 14, 24, 228, 144);
    for (i = 0; i < NLINES; i++)
    {
        if (!lines[i])
            continue;
        len = strlen(lines[i]) * 8;
        obj(t, n++, OPTIONS, G_STRING, 0, (long)lines[i], (228 - len) / 2, 6 + i * 15, len, 16);
    }
    obj(t, n, OPTIONS, G_BUTTON, SELECTABLE | DEFAULT | EXIT | LASTOB, (long)"OK", 80, 118, 68, 19);
    draw_tree(t, ROOT, 8, &work);
    do
        r = x_form_do(t, 0, msg);
    while ((r == -1) && (msg[0] == WM_REDRAW));
}


static void about(void)
{
    static char *const lines[NLINES] =
    {
        "SpriNT", "Control Panel", NULL, "Version 1.1", "----------------", "Copyright 2026",
        "Francis C Bullen, GPL"
    };

    info_page(lines);
}


static void cpx_info(CPX *c)
{
    static char name[28], version[28], ident[28], start[28], memory[28];
    static char *const lines[NLINES] = { "CPX Info", NULL, name, version, ident, start, memory };
    WORD i, v = c->head.version;
    char *p;

    strcpy(name, "File:     ");
    strcat(name, c->name);
    strcpy(version, "Version:  ");
    for (p = version + 10, i = 12; i >= 0; i -= 4)
        *p++ = "0123456789ABCDEF"[(v >> i) & 15];
    *p = '\0';
    strcpy(ident, "ID:       ");
    for (p = ident + 10, i = 0; i < 4; i++)
    {
        *p = ((char *)&c->head.id)[i];
        if ((UBYTE)*p < ' ')
            *p = '.';
        p++;
    }
    *p = '\0';
    strcpy(start, "At start: ");
    strcat(start, (c->head.flags & CPX_BOOTINIT) ? "runs" : "-");
    strcpy(memory, "Memory:   ");
    strcat(memory, (c->head.flags & CPX_RESIDENT) ? "resident" : "loaded");
    for (i = 2; i < NLINES; i++)            /* the same width: they line up */
    {
        while (strlen(lines[i]) < 24)
            strcat(lines[i], " ");
    }
    info_page(lines);
}


/*
 * Extensions change the colours of the workspace that the panel is in, and the
 * AES's window colours there; keyboard, sound and ports are there once.
 * The resolution may be another one than the last time.
 */
static void look_around(void)
{
    static WORD opened_in = -1;
    WORD n;

    here = ws_mine(&count);
    if (here == opened_in)
        return;
    opened_in = here;
    n = xcpb.handle;
    xcpb.handle = v_open();
    if (n)
        v_close(n);
    planes = v_planes(xcpb.handle);
#if LOOKS
    look_end();
    look_read(planes);
#endif
}


static WORD open_window(void)
{
    static char title[32];
    GRECT desk, r;

    look_around();
    wind_get(0, WF_WORKXYWH, &desk);
    r.g_x = r.g_y = 0;
    r.g_w = WORKW;
    r.g_h = WORKH;
    wind_calc(0, KIND, &r, &r);
    r.g_x = desk.g_x + (desk.g_w - r.g_w) / 2;
    r.g_y = desk.g_y + (desk.g_h - r.g_h) / 2;
    r.g_x = (r.g_x + 7) & ~7;
    r.g_y = max(r.g_y, desk.g_y);
    win = wind_create(KIND, &r);
    if (win < 0)
        return 0;
    strcpy(title, " CONTROL PANEL ");
    if (here && (count > 1))            /* say what it is that we change */
    {
        strcpy(title, " CONTROL PANEL, WORKSPACE 1 ");
        title[26] = '0' + here;
    }
    wind_name(win, title);
#if LOOKS
    look_read(planes);
    look_glass(win, 1);
#endif
    wind_open(win, &r);
    wind_get(win, WF_WORKXYWH, &work);

    return 1;
}


static void close_window(void)
{
    if (win >= 0)
    {
        wind_close(win);
        wind_delete(win);
    }
    win = -1;
}


/* ---- running an extension ---------------------------------------------- */

/* one that takes its events from us */
static void event_loop(CPX *c)
{
    CPXINFO *f = c->info;
    WORD msg[8], key, clicks, ev, quit = 0, end;
    MRETS m;

    while (!quit)
    {
        ev = evnt_multi(ev_mask | MU_MESAG, (ev_mask & MU_BUTTON) ? 2 : 0, &ev_m1, &ev_m2, msg,
                        ev_time, &m, &key, &clicks);
        if (f->hook && f->hook(ev, msg, &m, &key, &clicks))
            continue;
        if (ev & MU_MESAG)
        {
            end = message(msg, NULL);
            if (end)
            {
                if (f->close)
                    f->close(end == WM_CLOSED);
                return;
            }
            if ((win >= 0) && (msg[3] == win))
            {
                if ((msg[0] == WM_REDRAW) && f->draw)
                {
                    wind_update(BEG_UPDATE);
                    f->draw((GRECT *)(msg + 4));
                    wind_update(END_UPDATE);
                }
                if ((msg[0] == WM_MOVED) && f->wmove)
                    f->wmove(&work);
            }
        }
        if ((ev & MU_TIMER) && f->timer)
            f->timer(&quit);
        if ((ev & MU_KEYBD) && f->key)
            f->key(m.kstate, key, &quit);
        if ((ev & MU_BUTTON) && f->button && on_top())
            f->button(&m, clicks, &quit);
        if ((ev & MU_M1) && f->m1)
            f->m1(&m, &quit);
        if ((ev & MU_M2) && f->m2)
            f->m2(&m, &quit);
    }
}


#if LOOKS
static WORD known(CPX *c)
{
    static const char ids[] = "SGENSSNDSSERSWINSSPRSSCRSTHM";
    WORD i;

    for (i = 0; ids[i]; i += 4)
        if (c->head.id == *(const long *)(ids + i))
            return 1;
    return 0;
}
#endif


static void run(CPX *c)
{
    graf_mouse(2, NULL);        /* the bee */
    if (!load(c))
    {
        graf_mouse(0, NULL);
        return;
    }
    v_colours(aes_handle(), xcpb.handle);
    c->info = init(c, 0);
    graf_mouse(0, NULL);
    if (c->info && c->info->call)
    {
#if LOOKS
        ours = 0;
        hints = NULL;
        look_focus = -1;
        themed = known(c);              /* others count on GEM's look; ours will say who they are */
        look_glass(win, themed);
#endif
        /* it may be smaller than the window */
        obj(menu, ROOT, -1, G_BOX, 0, 0x00001100L, work.g_x, work.g_y, WORKW, WORKH);
        draw_tree(menu, ROOT, 0, &work);
        ev_mask = 0;
        ev_time = 0;
        if (c->info->call(&work))
            event_loop(c);
    }
    unload(c);
    cur = NULL;
#if LOOKS
    ours = 0;
    hints = NULL;
    look_focus = -1;
    themed = 1;
    if (win >= 0)
        look_glass(win, 1);
#endif
    give_colours();
}


static void options(void)
{
    static char *all[4] = { "  About...      ", "  Reload CPXs...", "  Open CPX...   ",
                            "  CPX Info...   " };
    GRECT b;
    WORD i;

    obj_rect(menu, OPTIONS, &b);
    i = popup(all, (sel >= 0) ? 4 : 2, -1, 20, &b);
    if (i == 0)
        about();
    else if (i == 1)
    {
        graf_mouse(2, NULL);
        find_all();
        sel = -1;
        first = 0;
        graf_mouse(0, NULL);
    }
    else if (i == 2)
        run(shown[sel]);
    else if (i == 3)
        cpx_info(shown[sel]);
    if ((i >= 0) && !closing)
        draw_menu();
}


/* the rows, or the parts of them in this area */
static void draw_rows(const GRECT *area)
{
    WORD i;

    for (i = 0; i < ROWS; i++)
        draw_tree(menu, ROW0 + 3 * i, 8, area);
}


/* the list has moved: what stays in sight is copied, and only the rest drawn */
static void list_moved(void)
{
    GRECT all, r, other, strip;
    MFDB screen;
    WORD pxy[8], d = (first - drawn) * ROWH, n = (d < 0) ? -d : d, field;

    drawn = first;
    if (!d)
        return;
    obj_rect(menu, ROW0, &all);
    all.g_w--;                              /* the line next to it is the bar's */
    all.g_h = ROWS * ROWH;
    wind_update(BEG_UPDATE);

    /* one piece of it may be visible, and it must be large enough */
    r.g_w = r.g_h = 0;
    for (field = WF_FIRSTXYWH; ; field = WF_NEXTXYWH)
    {
        wind_get(win, field, &other);
        if (!other.g_w || !other.g_h)
            break;
        if (!rc_intersect(&work, &other) || !rc_intersect(&all, &other))
            continue;
        if (r.g_h)
        {
            r.g_h = 0;
            break;
        }
        r = other;
    }
    if (r.g_h <= n)
        draw_rows(&all);
    else
    {
        memset(&screen, 0, sizeof(screen));
        pxy[0] = pxy[4] = r.g_x;
        pxy[2] = pxy[6] = r.g_x + r.g_w - 1;
        pxy[1] = r.g_y + ((d > 0) ? n : 0);
        pxy[3] = pxy[1] + r.g_h - n - 1;
        pxy[5] = r.g_y + ((d > 0) ? 0 : n);
        pxy[7] = pxy[5] + r.g_h - n - 1;
        graf_mouse(M_OFF, NULL);
        vro_cpyfm(xcpb.handle, 3, pxy, &screen, &screen);
        graf_mouse(M_ON, NULL);

        /* the line under the last row is a little lower than the others */
        strip = r;
        strip.g_h = n + 2;
        if (d > 0)
            strip.g_y = r.g_y + r.g_h - n - 2;
        draw_rows(&strip);
        if (d < 0)
        {
            strip.g_y = r.g_y + r.g_h - 2;
            strip.g_h = 2;
            draw_rows(&strip);
        }
    }
    wind_update(END_UPDATE);
}


/* another row is selected: redraw the two */
static void select(WORD n)
{
    WORD was = sel, i;
    GRECT r;

    sel = n;
    if (sel >= 0)
    {
        first = min(first, sel);
        first = max(first, sel - ROWS + 1);
    }
    main_tree();
    if (drawn != first)
    {
        list_moved();
        draw_obj(menu, TRACK);
    }
    if (was != sel)
        for (i = 0; i < ROWS; i++)
            if ((first + i == was) || (first + i == sel))
            {
                obj_rect(menu, ROW0 + 3 * i, &r);
                r.g_w--;
                draw_rows(&r);
            }
}


static void scrolled(void)
{
    WORD up = menu[UP].ob_state, down = menu[DOWN].ob_state;

    main_tree();
    menu[UP].ob_state = up;                 /* one of them is being held */
    menu[DOWN].ob_state = down;
    list_moved();
}


static void clicked(WORD o, WORD clicks)
{
    WORD most = max(nshown - ROWS, 0), i;

    if ((o == TIME) || (o == DATE))
        edit_clock(o);
    else if (o == OPTIONS)
        options();
    else if ((o >= ROW0) && (o < UP))
    {
        i = first + (o - ROW0) / 3;
        if (i >= nshown)
            return;
        select(i);
        if (clicks == 2)
        {
            run(shown[i]);
            if (!closing)
                draw_menu();
        }
    }
    else if ((o == UP) || (o == DOWN))
        x_arrow(menu, TRACK, KNOB, o, (o == UP) ? -1 : 1, most, 0, &first, VERTICAL, scrolled);
    else if (o == KNOB)
        x_dragy(menu, TRACK, KNOB, most, 0, &first, scrolled);
    else if (o == TRACK)
    {
        MRETS m;
        WORD x, y;

        graf_mkstate(&m);
        objc_offset(menu, KNOB, &x, &y);
        x_arrow(menu, TRACK, KNOB, -1, (m.y < y) ? -ROWS : ROWS, most, 0, &first, VERTICAL, scrolled);
    }
}


static void typed(WORD key)
{
    if ((key == 0x4800) && nshown)
        select((sel > 0) ? sel - 1 : 0);
    else if ((key == 0x5000) && nshown)
        select(min(sel + 1, nshown - 1));
    else if ((key == 0x4700) && nshown)     /* Home */
        select(0);
    else if ((key == 0x4f00) && nshown)     /* End, on keyboards that have it */
        select(nshown - 1);
    else if ((((key | 0x20) & 0xff) >= 'a') && (((key | 0x20) & 0xff) <= 'z'))
    {
        WORD i, n;

        for (i = 1; i <= nshown; i++)       /* the next one with that letter */
        {
            n = (sel + i) % nshown;
            if ((shown[n]->head.title[0] | 0x20) == ((key | 0x20) & 0xff))
            {
                select(n);
                break;
            }
        }
    }
    else if (((key & 0xff) == 13) && (sel >= 0))
    {
        run(shown[sel]);
        if (!closing)
            draw_menu();
    }
}


static void main_view(void)
{
    WORD msg[8], ev, key, clicks, o;
    MRETS m;

    if (win >= 0)
    {
        wind_set(win, WF_TOP, win, 0, 0, 0);
        return;
    }
    if (!open_window())
    {
        form_alert(1, "[1][The control panel cannot|open a window.][ OK ]");
        return;
    }

    closing = 0;
    sel = -1;
    clock_step();
    main_tree();
    while (!closing)
    {
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD | MU_TIMER, 2, NULL, NULL, msg, 5000L, &m,
                        &key, &clicks);
        if ((ev & MU_MESAG) && message(msg, menu))
            break;
        if (ev & MU_KEYBD)
            typed(key);
        if (!closing && (ev & MU_BUTTON) && on_top())
        {
            o = objc_find(menu, ROOT, 8, m.x, m.y);
            if (o > ROOT)
                clicked(o, clicks);
        }
        if (!closing && clock_step())
            draw_obj(menu, STRIP);
    }
    close_window();
}


void gem_main(void)
{
    WORD msg[8];
    long v;

    appl_init();
    xcpb.rsh_fix = x_fix;
    xcpb.rsh_obfix = x_obfix;
    xcpb.popup = x_popup;
    xcpb.sl_size = x_size;
    xcpb.sl_x = x_slx;
    xcpb.sl_y = x_sly;
    xcpb.sl_arrow = x_arrow;
    xcpb.sl_dragx = x_dragx;
    xcpb.sl_dragy = x_dragy;
    xcpb.xform_do = x_form_do;
    xcpb.first_rect = x_first;
    xcpb.next_rect = x_next;
    xcpb.set_mask = x_mask;
    xcpb.alert = x_alert;
    xcpb.save = x_save;
    xcpb.get_buffer = x_buffer;
    xcpb.getcookie = x_getcookie;
    xcpb.country = getcookie(0x5f414b50L /* _AKP */, &v) ? (WORD)((v >> 8) & 0xff) : 3;
    xcpb.mfsave = x_mfsave;
    clock_init();
    multi = (aes_global[1] != 1);
    /*
     * extensions should open a workstation of their own from this handle, but
     * some draw with it: not the AES's, that would upset its own drawing
     */
    look_around();
    cpxpath[0] = 'A' + Dgetdrv();
    root_env(cpxpath);
    strcat(cpxpath, "\\CPX\\*.CPX");

    find_all();
    if (is_app)
        main_view();
    else
    {
        menu_register(ap_id, "  Control Panel");
        if (here)
            ws_call(WSO_FOLLOW, 1);
        for (;;)
        {
            evnt_mesag(msg);
            if (msg[0] != AC_OPEN)
                continue;
            go_to = here ? msg[5] : 0;
            do
            {
                if (go_to)
                    ws_call(WSO_MOVE, go_to);
                go_to = 0;
                main_view();
            } while (go_to);
        }
    }
    forget_all();
#if LOOKS
    look_end();
#endif
    v_close(xcpb.handle);
    appl_exit();
}

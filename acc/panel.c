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

#define MAXCPX      32
#define WORKW       256
#define WORKH       176
#define COLS        3
#define ROWS        4
#define CELLS       (COLS * ROWS)
#define CELLW       84
#define CELLH       38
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
static WORD ncpx, nshown, page;
static char cpxpath[] = "C:\\CPX\\*.CPX";
#define DIRLEN 7                /* "C:\CPX\" */
static char filename[24];

static WORD win = -1;           /* our window */
static GRECT work;
static CPX *cur;                /* the open extension */
static WORD closing;            /* close the window as well */
static WORD multi;              /* a multitasking AES */
static WORD planes;

static WORD ev_mask;            /* for extensions that take events */
static MOBLK ev_m1, ev_m2;
static long ev_time;

static XCPB xcpb;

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
            objc_draw(tree, obj, depth, &part);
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

static void fill_rows(OBJECT *t, char **items, WORD rows, WORD n, WORD top, WORD def)
{
    WORD i;

    for (i = 0; i < rows; i++)
    {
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


static int x_popup(char **items, int n, int def, int font, const GRECT *button,
                   const GRECT *world)
{
    static OBJECT t[MAXROWS + 1];
    GRECT screen, r, out, line;
    MRETS m;
    WORD i, w, rows, top = 0, sel = -1, now, h, first = 1, start;
    void *buf;

    (void)font;
    (void)world;
    if (n <= 0)
        return -1;
    wind_get(0, WF_WORKXYWH, &screen);
    rows = min(n, MAXROWS);
    rows = min(rows, (screen.g_h - 4) / 16);
    for (w = 0, i = 0; i < n; i++)
        w = max(w, strlen(items[i]));
    w = max(w * 8, button->g_w);

    if ((def >= rows) && (def < n))
        top = min(def - rows / 2, n - rows);
    r.g_w = w;
    r.g_h = rows * 16;
    r.g_x = min(button->g_x, screen.g_x + screen.g_w - w - 4);
    r.g_x = max(r.g_x, screen.g_x + 2);
    r.g_y = button->g_y - ((def >= 0) ? (def - top) * 16 : 0);
    r.g_y = min(r.g_y, screen.g_y + screen.g_h - r.g_h - 4);
    r.g_y = max(r.g_y, screen.g_y + 2);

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
        t[i].ob_type = G_STRING;
        t[i].ob_y = (i - 1) * 16;
        t[i].ob_width = w;
        t[i].ob_height = 16;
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
    fill_rows(t, items, rows, n, top, def);
    objc_draw(t, 0, 1, &out);

    /*
     * press, move and release, or click and click again: a button that goes up
     * at once where it went down leaves the menu open
     */
    graf_mkstate(&m);
    start = objc_find(t, 0, 1, m.x, m.y);
    for (;;)
    {
        now = objc_find(t, 0, 1, m.x, m.y);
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
                    line.g_h = 16;
                    objc_draw(t, 0, 1, &line);
                }
            }
            sel = now;
        }
        /* resting on an arrow scrolls */
        if (((sel == 1) && (top > 0)) || ((sel == rows) && (top + rows < n)))
        {
            top += (sel == 1) ? -1 : 1;
            evnt_timer(80L);
            fill_rows(t, items, rows, n, top, def);
            t[sel].ob_state |= SELECTED;
            objc_draw(t, 0, 1, &out);
        }
        else
        {
            WORD b = m.buttons & 1, dummy, msg[8], x = m.x, y = m.y;

            do
            {
                evnt_multi(MU_TIMER, 0, NULL, NULL, msg, 20L, &m, &dummy, &dummy);
                graf_mkstate(&m);
            } while (((m.buttons & 1) == b) && (m.x == x) && (m.y == y));
            if (b && !(m.buttons & 1))
            {
                if (!first || ((sel > 0) && (sel != start)))
                    break;
                first = 0;
            }
            else if (!b && (m.buttons & 1))
                first = 0;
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

    return (sel > 0) ? top + sel - 1 : -1;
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


static void slide(OBJECT *tree, WORD base, WORD slider, WORD v, WORD lo, WORD hi, WORD *var,
                  WORD dir, UPDATE f)
{
    if (v == *var)
        return;
    *var = v;
    if (dir == VERTICAL)
        x_sly(tree, base, slider, v, lo, hi, f);
    else
        x_slx(tree, base, slider, v, lo, hi, f);
    draw_obj(tree, base);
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
    WORD bx, by, sx, sy, room, grip, pos;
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
    graf_mkstate(&m);
    grip = (dir == VERTICAL) ? m.y - sy : m.x - sx;
    while (m.buttons & 1)
    {
        long d = (long)hi - lo;

        pos = clamp((dir == VERTICAL) ? room - (m.y - by - grip) : m.x - bx - grip, 0, room);
        d = (d * pos + ((d < 0) ? -room / 2 : room / 2)) / room;
        slide(tree, base, slider, clamp(lo + d, lo, hi), lo, hi, var, dir, f);
        evnt_timer(20L);
        graf_mkstate(&m);
    }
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

static int x_getcookie(long id, long *value)
{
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
        if (win >= 0)
            wind_set(win, WF_TOP, win, 0, 0, 0);
        return 0;
    }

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


static int x_form_do(OBJECT *tree, int field, WORD *msg)
{
    WORD ev, key, clicks, idx = 0, obj, go = 1, newkey, nxt, end;
    MRETS m;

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
            if (msg[0] == WM_REDRAW)
            {
                if (field)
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
    ncpx = nshown = page = 0;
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
}


/* ---- the main view: the extensions' icons ------------------------------ */

#define O_CELL      1
#define O_PREV      (O_CELL + CELLS)
#define O_INFO      (O_PREV + 1)
#define O_RELOAD    (O_PREV + 2)
#define O_NEXT      (O_PREV + 3)
#define NOBJ        (O_NEXT + 1)

static OBJECT menu[NOBJ];
static ICONBLK icons[CELLS];

static void main_tree(void)
{
    static const struct { WORD x, w; char *s; } button[4] =
    {
        { 4, 24, "\004" }, { 36, 88, "About" }, { 132, 88, "Reload" }, { 228, 24, "\003" }
    };
    WORD i, pages = (nshown + CELLS - 1) / CELLS;
    OBJECT *o;

    memset(menu, 0, sizeof(menu));
    for (i = 0; i < NOBJ; i++)
    {
        menu[i].ob_next = (i == NOBJ - 1) ? 0 : i + 1;
        menu[i].ob_head = menu[i].ob_tail = -1;
    }
    menu[0].ob_next = -1;
    menu[0].ob_head = 1;
    menu[0].ob_tail = NOBJ - 1;
    menu[0].ob_type = G_BOX;
    menu[0].ob_flags = FL3DBAK;
    menu[0].ob_spec.index = 0x00001100L;
    menu[0].ob_x = work.g_x;
    menu[0].ob_y = work.g_y;
    menu[0].ob_width = WORKW;
    menu[0].ob_height = WORKH;

    for (i = 0; i < CELLS; i++)
    {
        ICONBLK *b = icons + i;
        CPX *c;

        o = menu + O_CELL + i;
        o->ob_type = G_ICON;
        o->ob_x = 2 + (i % COLS) * CELLW;
        o->ob_y = 3 + (i / COLS) * CELLH;
        o->ob_width = CELLW;
        o->ob_height = CELLH - 2;
        o->ob_spec.icon = b;
        if (page * CELLS + i >= nshown)
        {
            o->ob_flags = HIDETREE;
            continue;
        }
        o->ob_flags = SELECTABLE | TOUCHEXIT;
        c = shown[page * CELLS + i];
        b->ib_pmask = b->ib_pdata = c->head.icon;
        b->ib_ptext = c->head.i_text;
        b->ib_char = c->head.i_color & 0xff00;
        b->ib_xicon = (CELLW - 32) / 2;
        b->ib_wicon = 32;
        b->ib_hicon = 24;
        b->ib_wtext = min(strlen(c->head.i_text) * 6 + 2, CELLW);
        b->ib_xtext = (CELLW - b->ib_wtext) / 2;
        b->ib_ytext = 26;
        b->ib_htext = 8;
    }
    for (i = 0; i < 4; i++)
    {
        o = menu + O_PREV + i;
        o->ob_type = G_BUTTON;
        o->ob_flags = SELECTABLE | EXIT;
        o->ob_spec.string = button[i].s;
        o->ob_x = button[i].x;
        o->ob_y = WORKH - 20;
        o->ob_width = button[i].w;
        o->ob_height = 16;
    }
    if (pages < 2)
        menu[O_PREV].ob_flags = menu[O_NEXT].ob_flags = HIDETREE;
    menu[O_NEXT].ob_flags |= LASTOB;
}


static WORD open_window(void)
{
    GRECT desk, r;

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
    wind_name(win, " Control Panel ");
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


static void run(CPX *c)
{
    static char title[24];

    graf_mouse(2, NULL);        /* the bee */
    if (!load(c))
    {
        graf_mouse(0, NULL);
        return;
    }
    c->info = init(c, 0);
    graf_mouse(0, NULL);
    if (c->info && c->info->call)
    {
        c->head.title[17] = '\0';
        title[0] = ' ';
        strcpy(title + 1, c->head.title);
        strcat(title, " ");
        wind_name(win, title);
        main_tree();
        draw_tree(menu, 0, 0, &work);   /* it may be smaller than the window */
        ev_mask = 0;
        ev_time = 0;
        if (c->info->call(&work))
            event_loop(c);
        if (win >= 0)
            wind_name(win, " Control Panel ");
    }
    unload(c);
    cur = NULL;
}


static void main_view(void)
{
    WORD msg[8], obj, i;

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
    main_tree();
    while (!closing)
    {
        obj = x_form_do(menu, 0, msg) & 0x7fff;
        if (msg[0] == WM_REDRAW && obj == 0x7fff)
            continue;
        if (obj == 0x7fff || closing)
            continue;
        i = page * CELLS + obj - O_CELL;
        if ((obj >= O_CELL) && (obj < O_CELL + CELLS) && (i < nshown))
        {
            MRETS m;

            do
            {
                evnt_timer(20L);
                graf_mkstate(&m);
            } while (m.buttons & 1);
            run(shown[i]);
        }
        else if (obj == O_PREV)
            page = page ? page - 1 : (nshown - 1) / CELLS;
        else if (obj == O_NEXT)
            page = ((page + 1) * CELLS < nshown) ? page + 1 : 0;
        else if (obj == O_RELOAD)
        {
            graf_mouse(2, NULL);
            find_all();
            graf_mouse(0, NULL);
        }
        else if (obj == O_INFO)
        {
            form_alert(1, "[0][SpriNT Control Panel 1.0|Francis C Bullen, 2026.  GPL.| "
                          "|It runs the extensions (.CPX)|in the folder \\CPX.][ OK ]");
        }
        if (win >= 0)
        {
            main_tree();
            draw_tree(menu, 0, 8, &work);
        }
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
    multi = (aes_global[1] != 1);
    /*
     * extensions should open a workstation of their own from this handle, but
     * some draw with it: not the AES's, that would upset its own drawing
     */
    xcpb.handle = v_open();
    planes = v_planes(xcpb.handle);
    cpxpath[0] += Dgetdrv();
    cpxpath[0] -= 2;            /* it says C: */

    find_all();
    if (is_app)
        main_view();
    else
    {
        menu_register(ap_id, "  Control Panel");
        for (;;)
        {
            evnt_mesag(msg);
            if (msg[0] == AC_OPEN)
                main_view();
        }
    }
    forget_all();
    v_close(xcpb.handle);
    appl_exit();
}

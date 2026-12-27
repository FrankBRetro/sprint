/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * kit.c - see kit.h
 */
#include "kit.h"

XCPB *x;
const char *const *k_hints;
WORD k_look;
static const LOOKER *looker;

void k_obj(OBJECT *tree, WORD i, WORD parent, WORD type, WORD flags, void *spec, WORD ox, WORD oy,
           WORD w, WORD h)
{
    OBJECT *o = tree + i;

    o->ob_next = parent;
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = flags;
    o->ob_state = 0;
    o->ob_spec.ptr = spec;
    o->ob_x = ox;
    o->ob_y = oy;
    o->ob_width = w;
    o->ob_height = h;
    if (parent < 0)
        return;
    if (tree[parent].ob_head < 0)
        tree[parent].ob_head = i;
    else
        tree[tree[parent].ob_tail].ob_next = i;
    tree[parent].ob_tail = i;
}


void k_page(OBJECT *tree)
{
    k_obj(tree, 0, -1, G_BOX, FL3DBAK, (void *)0x00001100L, 0, 0, 256, 176);
}


void k_text(TEDINFO *t, char *text)
{
    memset(t, 0, sizeof(TEDINFO));
    t->te_ptext = text;
    t->te_ptmplt = t->te_pvalid = "";
    t->te_font = 3;
    t->te_just = 2;
    t->te_color = 0x1180;
    t->te_thickness = -1;
    t->te_txtlen = 20;
    t->te_tmplen = 1;
}


void k_state(OBJECT *tree, WORD i, WORD on)
{
    tree[i].ob_state = (tree[i].ob_state & ~SELECTED) | (on ? SELECTED : 0);
}


void k_slider(OBJECT *tree, WORD i, WORD y, char *title, TEDINFO *t)
{
    k_obj(tree, i, 0, G_STRING, 0, title, 8, y, 88, 16);
    k_obj(tree, i + K_LESS, 0, G_BOXCHAR, TOUCHEXIT, (void *)0x04ff1100L, 104, y, 16, 16);
    k_obj(tree, i + K_BASE, 0, G_BOX, TOUCHEXIT, (void *)0x00ff1111L, 121, y, 110, 16);
    k_obj(tree, i + K_KNOB, i + K_BASE, G_BOXTEXT, TOUCHEXIT, t, 0, 0, 40, 16);
    k_obj(tree, i + K_MORE, 0, G_BOXCHAR, TOUCHEXIT, (void *)0x03ff1100L, 232, y, 16, 16);
}


void k_put(OBJECT *tree, WORD i, WORD v, WORD lo, WORD hi, UPDATE f)
{
    x->sl_x(tree, i + K_BASE, i + K_KNOB, v, lo, hi, f);
}


void k_slide(OBJECT *tree, WORD i, WORD obj, WORD *v, WORD lo, WORD hi, WORD step, UPDATE f)
{
    MRETS m;
    WORD kx, ky, inc = 0;

    if (obj == i + K_LESS)
        inc = -1;
    else if (obj == i + K_MORE)
        inc = 1;
    else if (obj == i + K_BASE)
    {
        graf_mkstate(&m);
        objc_offset(tree, i + K_KNOB, &kx, &ky);
        inc = (m.x < kx) ? -step : step;
        obj = -1;
    }
    else
    {
        x->sl_dragx(tree, i + K_BASE, i + K_KNOB, lo, hi, v, f);
        return;
    }
    x->sl_arrow(tree, i + K_BASE, i + K_KNOB, obj, inc, lo, hi, v, 1, f);
}


void k_popbutton(OBJECT *tree, WORD i, TEDINFO *t, WORD ox, WORD oy, WORD w)
{
    k_obj(tree, i, 0, G_BOXTEXT, TOUCHEXIT, t, ox, oy, w, 16);
    tree[i].ob_state = SHADOWED;
}


WORD k_popup(OBJECT *tree, WORD i, char **items, WORD n, WORD now)
{
    GRECT b, w;
    WORD r;

    objc_offset(tree, i, &b.g_x, &b.g_y);
    b.g_w = tree[i].ob_width;
    b.g_h = tree[i].ob_height;
    w.g_x = tree[0].ob_x;
    w.g_y = tree[0].ob_y;
    w.g_w = tree[0].ob_width;
    w.g_h = tree[0].ob_height;
    r = x->popup(items, n, now, 3, &b, &w);

    return (r < 0) ? now : r;
}


void k_label(char *to, const char *item)
{
    char *end = to;

    while (*item == ' ')
        item++;
    while (*item)
        if ((*to++ = *item++) != ' ')
            end = to;
    *end = '\0';
}


void k_redraw(OBJECT *tree, WORD i)
{
    GRECT r, *p;

    objc_offset(tree, i, &r.g_x, &r.g_y);
    r.g_w = tree[i].ob_width;
    r.g_h = tree[i].ob_height;
    wind_update(BEG_UPDATE);
    for (p = x->first_rect(&r); p; p = x->next_rect())
    {
        if (looker)
            looker->draw(tree, 0, 8, p);
        else
            objc_draw(tree, 0, 8, p);
    }
    wind_update(END_UPDATE);
}


void k_buttons(OBJECT *tree, WORD i)
{
    k_obj(tree, i, 0, G_BUTTON, SELECTABLE | EXIT, "Save", 8, 150, 72, 18);
    k_obj(tree, i + 1, 0, G_BUTTON, SELECTABLE | EXIT | DEFAULT, "OK", 92, 150, 72, 18);
    k_obj(tree, i + 2, 0, G_BUTTON, SELECTABLE | EXIT | LASTOB, "Cancel", 176, 150, 72, 18);
}


/* our own panel may have a look; any other one knows nothing of this cookie */
void k_who(void)
{
    long v = 0;

    looker = NULL;
    k_look = 0;
    if (x->getcookie(LOOK_COOKIE, &v) && v && (((const LOOKER *)v)->version >= 1))
    {
        looker = (const LOOKER *)v;
        looker->mine(k_hints);
        k_look = 1;
    }
}


int k_run(OBJECT *tree, GRECT *work, WORD save, void (*other)(WORD o), WORD (*ok)(void),
          void (*cancel)(void), void *saved, const void *now, WORD size)
{
    WORD msg[8], o, done = 0;

    k_who();
    k_state(tree, save, 0);
    k_state(tree, save + 1, 0);
    k_state(tree, save + 2, 0);
    tree[0].ob_x = work->g_x;
    tree[0].ob_y = work->g_y;
    k_redraw(tree, 0);

    while (!done)
    {
        o = x->xform_do(tree, 0, msg);
        if (o == -1)
        {
            if (msg[0] == WM_CLOSED)
                ok();
            else if (msg[0] == AC_CLOSE)
                cancel();
            else
                continue;
            break;
        }
        o &= 0x7fff;
        if (o == save + 2)
        {
            cancel();
            break;
        }
        if ((o == save) || (o == save + 1))
        {
            if (ok())
            {
                if (o != save)
                    done = 1;
                else if (x->alert(0))
                {
                    memcpy(saved, now, size);
                    x->save(saved, size);
                }
            }
            k_state(tree, o, 0);
            if (!done)
                k_redraw(tree, o);
        }
        else
            other(o);
    }

    return 0;
}


char *k_number(char *p, WORD v)
{
    if (v < 0)
    {
        *p++ = '-';
        v = -v;
    }
    if (v >= 10)
        p = k_number(p, v / 10);
    *p++ = '0' + v % 10;
    *p = '\0';

    return p;
}

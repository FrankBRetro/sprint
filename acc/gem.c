/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * gem.c - see gem.h
 */
#include "gem.h"

void aes_trap(void *pb);
void vdi_trap(void *pb);

WORD aes_global[15];
WORD aes_in[16], aes_out[16];
const void *aes_ain[8];
static WORD aes_ctl[5];
static void *aes_aout[2];
static const void *const aes_pb[6] =
{
    aes_ctl, aes_global, aes_in, aes_out, aes_ain, aes_aout
};

WORD aes(WORD op, WORD nin, WORD nout, WORD nain)
{
    aes_ctl[0] = op;
    aes_ctl[1] = nin;
    aes_ctl[2] = nout;
    aes_ctl[3] = nain;
    aes_ctl[4] = 0;
    aes_trap((void *)aes_pb);

    return aes_out[0];
}


static void put_rect(WORD i, const GRECT *r)
{
    aes_in[i] = r->g_x;
    aes_in[i + 1] = r->g_y;
    aes_in[i + 2] = r->g_w;
    aes_in[i + 3] = r->g_h;
}


static void take_rect(GRECT *r)
{
    r->g_x = aes_out[1];
    r->g_y = aes_out[2];
    r->g_w = aes_out[3];
    r->g_h = aes_out[4];
}


WORD appl_init(void)
{
    return aes(10, 0, 1, 0);
}

WORD appl_exit(void)
{
    return aes(19, 0, 1, 0);
}

WORD menu_register(WORD id, const char *name)
{
    aes_in[0] = id;
    aes_ain[0] = name;
    return aes(35, 1, 1, 1);
}

WORD evnt_mesag(WORD *msg)
{
    aes_ain[0] = msg;
    return aes(23, 0, 1, 1);
}

WORD evnt_timer(long ms)
{
    aes_in[0] = (WORD)ms;
    aes_in[1] = (WORD)(ms >> 16);
    return aes(24, 2, 1, 0);
}

WORD evnt_multi(WORD mask, WORD clicks, const MOBLK *m1, const MOBLK *m2, WORD *msg, long ms,
                MRETS *m, WORD *key, WORD *nclicks)
{
    WORD ev;

    memset(aes_in, 0, sizeof(aes_in));
    aes_in[0] = mask;
    aes_in[1] = clicks;
    aes_in[2] = aes_in[3] = 1;
    if (m1)
        memcpy(aes_in + 4, m1, sizeof(MOBLK));
    if (m2)
        memcpy(aes_in + 9, m2, sizeof(MOBLK));
    aes_in[14] = (WORD)ms;
    aes_in[15] = (WORD)(ms >> 16);
    aes_ain[0] = msg;
    ev = aes(25, 16, 7, 1);
    m->x = aes_out[1];
    m->y = aes_out[2];
    m->buttons = aes_out[3];
    m->kstate = aes_out[4];
    *key = aes_out[5];
    *nclicks = aes_out[6];

    return ev;
}

/* SPRINTDIR: the folder that SpriNT is in, if it is not in the root of a drive */
void root_env(char *path)
{
    char *p = NULL;
    WORD i;

    aes_ain[0] = &p;
    aes_ain[1] = "SPRINTDIR=";
    aes(125, 0, 1, 2);                  /* shel_envrn() */
    if (!p)
        return;
    for (i = 0; p[i] && (i < 47); i++)
        path[i] = p[i];
    path[i] = '\0';
}

WORD form_alert(WORD def, const char *str)
{
    aes_in[0] = def;
    aes_ain[0] = str;
    return aes(52, 1, 1, 1);
}

WORD form_keybd(OBJECT *tree, WORD obj, WORD nxt, WORD key, WORD *newobj, WORD *newkey)
{
    aes_in[0] = obj;
    aes_in[1] = key;
    aes_in[2] = nxt;
    aes_ain[0] = tree;
    aes(55, 3, 3, 1);
    *newobj = aes_out[1];
    *newkey = aes_out[2];
    return aes_out[0];
}

WORD form_button(OBJECT *tree, WORD obj, WORD clicks, WORD *newobj)
{
    aes_in[0] = obj;
    aes_in[1] = clicks;
    aes_ain[0] = tree;
    aes(56, 2, 2, 1);
    *newobj = aes_out[1];
    return aes_out[0];
}

WORD objc_draw(OBJECT *tree, WORD start, WORD depth, const GRECT *clip)
{
    aes_in[0] = start;
    aes_in[1] = depth;
    put_rect(2, clip);
    aes_ain[0] = tree;
    return aes(42, 6, 1, 1);
}

WORD objc_find(OBJECT *tree, WORD start, WORD depth, WORD x, WORD y)
{
    aes_in[0] = start;
    aes_in[1] = depth;
    aes_in[2] = x;
    aes_in[3] = y;
    aes_ain[0] = tree;
    return aes(43, 4, 1, 1);
}

WORD objc_offset(OBJECT *tree, WORD obj, WORD *x, WORD *y)
{
    aes_in[0] = obj;
    aes_ain[0] = tree;
    aes(44, 1, 3, 1);
    *x = aes_out[1];
    *y = aes_out[2];
    return aes_out[0];
}

WORD objc_edit(OBJECT *tree, WORD obj, WORD ch, WORD *idx, WORD kind)
{
    aes_in[0] = obj;
    aes_in[1] = ch;
    aes_in[2] = *idx;
    aes_in[3] = kind;
    aes_ain[0] = tree;
    aes(46, 4, 2, 1);
    *idx = aes_out[1];
    return aes_out[0];
}

WORD graf_handle(WORD *cw, WORD *ch, WORD *bw, WORD *bh)
{
    aes(77, 0, 5, 0);
    *cw = aes_out[1];
    *ch = aes_out[2];
    *bw = aes_out[3];
    *bh = aes_out[4];
    return aes_out[0];
}

WORD graf_mouse(WORD form, void *mf)
{
    aes_in[0] = form;
    aes_ain[0] = mf;
    return aes(78, 1, 1, 1);
}

/*
 * wait until the left button is down (or up), the mouse is not at x, y any
 * more, or ms have passed (0: no limit); TRUE if it is the button.  The AES
 * tells us of every click, however short; graf_mkstate() misses some.
 */
WORD mouse_key = -1;                             /* -1: not wanted; else a key comes here */

WORD evnt_mouse(WORD down, WORD x, WORD y, long ms, MRETS *m)
{
    memset(aes_in, 0, sizeof(aes_in));
    aes_in[0] = MU_BUTTON | MU_M1 | (ms ? MU_TIMER : 0) | ((mouse_key >= 0) ? MU_KEYBD : 0);
    aes_in[1] = 1;
    aes_in[2] = 1;
    aes_in[3] = down ? 1 : 0;
    aes_in[4] = 1;                          /* leaves this rectangle */
    aes_in[5] = x;
    aes_in[6] = y;
    aes_in[7] = aes_in[8] = 1;
    aes_in[14] = (WORD)ms;
    aes_in[15] = (WORD)(ms >> 16);
    aes_ain[0] = aes_in;                    /* no messages */
    aes(25, 16, 7, 1);
    m->x = aes_out[1];
    m->y = aes_out[2];
    m->buttons = aes_out[3];
    m->kstate = aes_out[4];
    if (mouse_key >= 0)
        mouse_key = (aes_out[0] & MU_KEYBD) ? aes_out[5] : 0;

    return (aes_out[0] & MU_BUTTON) != 0;
}


void graf_mkstate(MRETS *m)
{
    aes(79, 0, 5, 0);
    memcpy(m, aes_out + 1, sizeof(MRETS));
}

WORD wind_create(WORD kind, const GRECT *r)
{
    aes_in[0] = kind;
    put_rect(1, r);
    return aes(100, 5, 1, 0);
}

WORD wind_open(WORD w, const GRECT *r)
{
    aes_in[0] = w;
    put_rect(1, r);
    return aes(101, 5, 1, 0);
}

WORD wind_close(WORD w)
{
    aes_in[0] = w;
    return aes(102, 1, 1, 0);
}

WORD wind_delete(WORD w)
{
    aes_in[0] = w;
    return aes(103, 1, 1, 0);
}

WORD wind_get(WORD w, WORD field, GRECT *r)
{
    aes_in[0] = w;
    aes_in[1] = field;
    aes(104, 2, 5, 0);
    take_rect(r);
    return aes_out[0];
}

WORD wind_set(WORD w, WORD field, WORD a, WORD b, WORD c, WORD d)
{
    aes_in[0] = w;
    aes_in[1] = field;
    aes_in[2] = a;
    aes_in[3] = b;
    aes_in[4] = c;
    aes_in[5] = d;
    return aes(105, 6, 1, 0);
}

WORD wind_name(WORD w, const char *name)
{
#ifdef __SPRINT64__
    aes_in[0] = w;
    aes_in[1] = WF_NAME;
    aes_ain[0] = name;
    return aes(105, 6, 1, 1);
#else
    return wind_set(w, WF_NAME, (WORD)((long)name >> 16), (WORD)(long)name, 0, 0);
#endif
}

WORD wind_update(WORD how)
{
    aes_in[0] = how;
    return aes(107, 1, 1, 0);
}

WORD wind_calc(WORD type, WORD kind, const GRECT *in, GRECT *out)
{
    aes_in[0] = type;
    aes_in[1] = kind;
    put_rect(2, in);
    aes(108, 6, 5, 0);
    take_rect(out);
    return aes_out[0];
}


/* ---- workspaces ---- */

WORD ws_mine(WORD *count)
{
    *count = 1;
    if ((UWORD)aes_global[0] < 0x0400)
        return 0;
    aes_in[0] = 0x5753;             /* appl_getinfo() */
    aes_out[1] = aes_out[2] = 0;
    if (aes(130, 1, 5, 0) != 1)
        return 0;
    *count = aes_out[1];
    return aes_out[2];
}

WORD ws_call(WORD op, WORD n)
{
    aes_in[0] = 0x57;               /* shel_write() */
    aes_in[1] = op;
    aes_in[2] = n;
    aes_ain[0] = aes_ain[1] = 0;
    return aes(121, 3, 1, 2);
}


/* ---- VDI ---- */

static WORD vdi_ctl[12], vdi_in[16], vdi_out[OUTS], vdi_pin[8], vdi_pout[PTSOUTS];

static void vdi(WORD op, WORD h, WORD nptsin, WORD nin, WORD *ptsin)
{
    void *pb[5];

    pb[0] = vdi_ctl;
    pb[1] = vdi_in;
    pb[2] = ptsin;
    pb[3] = vdi_out;
    pb[4] = vdi_pout;
    vdi_ctl[0] = op;
    vdi_ctl[1] = nptsin;
    vdi_ctl[3] = nin;
    vdi_ctl[5] = (op == 102) ? 1 : 0;
    vdi_ctl[6] = h;
    vdi_trap(pb);
}

WORD v_open(void)
{
    WORD i, h, d;

    h = graf_handle(&d, &d, &d, &d);
    for (i = 0; i < 10; i++)
        vdi_in[i] = 1;
    vdi_in[10] = 2;
    vdi(100, h, 0, 11, vdi_pin);
    return vdi_ctl[6];
}

void v_close(WORD h)
{
    vdi(101, h, 0, 0, vdi_pin);
}

WORD v_planes(WORD h)
{
    vdi_in[0] = 1;
    vdi(102, h, 0, 1, vdi_pin);
    return vdi_out[4];
}

/*
 * With 16 bits and more every workstation has colours of its own.  This gives those
 * of one to another: what differs is set.  Whether anything did.
 */
WORD v_colours(WORD from, WORD to)
{
    WORD i, k, c[3], changed = 0;

    if (v_planes(from) <= 8)
        return 0;
    for (i = 0; i < 256; i++)
    {
        vdi_in[0] = i;
        vdi_in[1] = 0;
        vdi(26, from, 0, 2, vdi_pin);
        for (k = 0; k < 3; k++)
            c[k] = vdi_out[k + 1];
        vdi_in[0] = i;
        vdi_in[1] = 0;
        vdi(26, to, 0, 2, vdi_pin);
        if ((c[0] == vdi_out[1]) && (c[1] == vdi_out[2]) && (c[2] == vdi_out[3]))
            continue;
        vdi_in[0] = i;
        for (k = 0; k < 3; k++)
            vdi_in[k + 1] = c[k];
        vdi(14, to, 0, 4, vdi_pin);
        changed = 1;
    }
    return changed;
}

void vro_cpyfm(WORD h, WORD mode, WORD *pxy, MFDB *src, MFDB *dst)
{
    vdi_in[0] = mode;
#ifdef __SPRINT64__
    _gem_fdb[0] = src;                  /* an address has no room in two words */
    _gem_fdb[1] = dst;
#else
    *(MFDB **)&vdi_ctl[7] = src;
    *(MFDB **)&vdi_ctl[9] = dst;
#endif
    vdi(109, h, 4, 1, pxy);
}


/* ---- the rest ---- */

#ifndef __SPRINT64__                     /* there the computer's own C library has them */
WORD strlen(const char *s)
{
    const char *p = s;

    while (*p)
        p++;
    return (WORD)(p - s);
}

char *strcpy(char *d, const char *s)
{
    char *p = d;

    while ((*p++ = *s++) != 0)
        ;
    return d;
}

char *strcat(char *d, const char *s)
{
    strcpy(d + strlen(d), s);
    return d;
}

void *memset(void *d, int c, unsigned long n)
{
    char *p = d;

    while (n--)
        *p++ = (char)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    char *p = d;
    const char *q = s;

    while (n--)
        *p++ = *q++;
    return d;
}


static long jar;

static long get_jar(void)
{
    jar = *(volatile long *)0x5a0;
    return 0;
}

WORD getcookie(long id, long *value)
{
    long *c;

    Supexec(get_jar);
    for (c = (long *)jar; c && *c; c += 2)
    {
        if (*c == id)
        {
            if (value)
                *value = c[1];
            return 1;
        }
    }

    return 0;
}


#endif


/* b becomes the part of it that is inside a; FALSE if there is none */
WORD rc_intersect(const GRECT *a, GRECT *b)
{
    WORD x = max(a->g_x, b->g_x), y = max(a->g_y, b->g_y);
    WORD x2 = min(a->g_x + a->g_w, b->g_x + b->g_w);
    WORD y2 = min(a->g_y + a->g_h, b->g_y + b->g_h);

    b->g_x = x;
    b->g_y = y;
    b->g_w = x2 - x;
    b->g_h = y2 - y;

    return (b->g_w > 0) && (b->g_h > 0);
}

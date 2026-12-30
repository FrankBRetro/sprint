/* RTPlay: the modules of a folder, in the order of their names, and a window with them: a click plays one.
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <ctype.h>
#include <gem.h>
#include <stdlib.h>
#include <string.h>
#include <tos.h>
#include "LIST.H"

enum { MOST = 1200, POOL = 32000, ROWS_MOST = 64, SHOWN = 36, KIND = NAME | CLOSER | MOVER | FULLER | SIZER | UPARROW | DNARROW | VSLIDE };

short list_window = -1, list_count, list_at = -1;
static char *pool, *folder_name;                /* from Mxalloc: the pointers, the marks, the names */
static char **name;
static char *bad;
static short top, cw, ch;
static char title[80];

/* ---- the folder ---- */

static int before(const char *a, const char *b)
{
    for (; *a && toupper(*a) == toupper(*b); a++, b++)
    {
    }
    return toupper(*a) - toupper(*b);
}
static int order(const void *a, const void *b)
{
    return before(*(char **)a, *(char **)b);
}
static int worth(const char *s)                 /* surely no module: programs and texts */
{
    static const char not[][5] = { ".PRG", ".TOS", ".TTP", ".APP", ".ACC", ".TXT", ".INF", ".RSC", ".DOC", ".S3M", ".XM", ".ZIP", ".LZH" };
    const char *e = strrchr(s, '.');
    int i;
    for (i = 0; e && i < (int)(sizeof not / sizeof not[0]); i++)
    {
        if (!before(e, not[i]))
        {
            return 0;
        }
    }
    return s[0] != '.';
}
static char *add(char *p, const char *s)
{
    if (worth(s) && list_count < MOST && p + strlen(s) + 1 < pool + POOL)
    {
        name[list_count++] = p;
        strcpy(p, s);
        p += strlen(s) + 1;
    }
    return p;
}
int list_read(const char *folder)               /* it ends with a \. How many there are */
{
    static char b[260], mask[260];
    char *p;
    long h;
    list_count = top = 0;
    list_at = -1;
    if (!pool)
    {
        pool = Mxalloc(POOL, 3);
        if ((long)pool <= 0)
        {
            pool = NULL;
            return 0;
        }
        name = (char **)pool;
        bad = pool + MOST * sizeof(char *);
        folder_name = bad + MOST;
    }
    memset(bad, 0, MOST);
    strcpy(folder_name, folder);
    p = folder_name + strlen(folder) + 1;
    h = Dopendir(folder, 0);
    if ((h & 0xff000000) != 0xff000000)
    {
        while (!Dreaddir(sizeof b, h, b))
        {
            p = add(p, b + 4);
        }
        Dclosedir(h);
    }
    else                                        /* a TOS without it */
    {
        char *d = Fgetdta();
        strcpy(mask, folder);
        strcat(mask, "*.*");
        for (h = Fsfirst(mask, 1); !h; h = Fsnext())
        {
            p = add(p, d + 30);
        }
    }
    qsort(name, list_count, sizeof(char *), order);
    list_draw();
    return list_count;
}
int list_find(const char *file)                 /* -1: it is not there */
{
    int i;
    for (i = 0; i < list_count; i++)
    {
        if (!before(name[i], file))
        {
            return i;
        }
    }
    return -1;
}
int list_after(int i)                           /* the next one that may be a module, round and round; -1: there is none */
{
    int k;
    for (k = 0; k < list_count; k++)
    {
        i = i + 1 >= list_count ? 0 : i + 1;
        if (!bad[i])
        {
            return i;
        }
    }
    return -1;
}
int list_path(int i, char *to, int most)
{
    if (i < 0 || i >= list_count || strlen(folder_name) + strlen(name[i]) >= most)
    {
        return 0;
    }
    strcpy(to, folder_name);
    strcat(to, name[i]);
    return 1;
}

/* ---- the window ---- */

static int rows(void)
{
    GRECT r;
    wind_rect(list_window, WF_WORKXYWH, &r);
    return r.h / ch < 1 ? 1 : r.h / ch;
}
static void slider(void)
{
    int n = rows(), rest = list_count - n;
    top = top > rest ? rest : top;
    top = top < 0 ? 0 : top;
    wind_set(list_window, WF_VSLSIZE, rest > 0 ? (int)(1000L * n / list_count) : 1000, 0, 0, 0);
    wind_set(list_window, WF_VSLIDE, rest > 0 ? (int)(1000L * top / rest) : 0, 0, 0, 0);
}
static void paint(const GRECT *area)
{
    static OBJECT tree[ROWS_MOST + 2];
    static char text[ROWS_MOST + 1][SHOWN + 3];
    GRECT r, a, w;
    int i, n;
    wind_rect(list_window, WF_WORKXYWH, &w);
    memset(tree, 0, sizeof tree);
    n = (w.h + ch - 1) / ch;
    n = n > ROWS_MOST ? ROWS_MOST : n;
    n = n > list_count - top ? list_count - top : n;
    tree[0].ob_next = -1;
    tree[0].ob_head = n > 0 ? 1 : -1;
    tree[0].ob_tail = n > 0 ? n : -1;
    tree[0].ob_type = G_BOX;
    tree[0].ob_spec = 0x1070L;
    tree[0].ob_x = w.x;
    tree[0].ob_y = w.y;
    tree[0].ob_width = w.w;
    tree[0].ob_height = w.h;
    for (i = 1; i <= n; i++)
    {
        OBJECT *o = &tree[i];
        int k = top + i - 1;
        o->ob_next = i == n ? 0 : i + 1;
        o->ob_head = o->ob_tail = -1;
        o->ob_type = G_STRING;
        o->ob_state = (k == list_at ? OS_SELECTED : 0) | (bad[k] ? OS_DISABLED : 0);
        strcpy(text[i], " ");
        strncpy(text[i] + 1, name[k], SHOWN);
        text[i][SHOWN + 1] = 0;
        o->ob_spec = (long)text[i];
        o->ob_y = (i - 1) * ch;
        o->ob_width = w.w;
        o->ob_height = ch;
    }
    tree[n > 0 ? n : 0].ob_flags = OF_LASTOB;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    for (wind_rect(list_window, WF_FIRSTXYWH, &r); r.w && r.h; wind_rect(list_window, WF_NEXTXYWH, &r))
    {
        a = *area;
        if (rc_intersect(&r, &a))
        {
            objc_draw(tree, 0, 8, &a);
        }
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}
void list_draw(void)
{
    GRECT r;
    if (list_window < 0)
    {
        return;
    }
    slider();
    wind_rect(list_window, WF_WORKXYWH, &r);
    paint(&r);
}
void list_mark(int i, int is_bad)               /* this one plays, or it was none */
{
    int n;
    if (i < 0 || i >= list_count)
    {
        return;
    }
    if (is_bad)
    {
        bad[i] = 1;
    }
    else
    {
        list_at = i;
        if (list_window >= 0)
        {
            n = rows();
            if (i < top || i >= top + n)
            {
                top = i - n / 2;
            }
        }
    }
    list_draw();
}
static void scroll(int to)
{
    int was = top;
    GRECT r;
    top = to;
    slider();
    if (top != was)
    {
        wind_rect(list_window, WF_WORKXYWH, &r);
        paint(&r);
    }
}
void list_open(int char_w, int char_h)          /* or to the top */
{
    static GRECT last;
    GRECT r, desk;
    int i, wide = 14;
    cw = char_w;
    ch = char_h;
    if (list_window >= 0)
    {
        wind_set(list_window, WF_TOP, list_window, 0, 0, 0);
        return;
    }
    wind_rect(0, WF_WORKXYWH, &desk);
    for (i = 0; i < list_count; i++)
    {
        int n = (int)strlen(name[i]) + 2;
        wide = n > wide ? n : wide;
    }
    wide = wide > SHOWN ? SHOWN : wide;
    r.x = desk.x + desk.w / 2;
    r.y = desk.y + 9 * ch;                      /* below the player */
    r.w = wide * cw;
    r.h = 10 * ch;
    wind_calc(WC_BORDER, KIND, &r, &r);
    r.w = r.w > desk.w ? desk.w : r.w;
    r.x = r.x + r.w > desk.x + desk.w ? desk.x + desk.w - r.w : r.x;
    r.h = r.y + r.h > desk.y + desk.h ? desk.y + desk.h - r.y : r.h;
    if (last.w)
    {
        r = last;
    }
    list_window = wind_create(KIND, &desk);
    if (list_window < 0)
    {
        return;
    }
    strcpy(title, " ");
    strncpy(title + 1, list_count ? folder_name : "Modules", 70);
    strcat(title, " ");
    wind_set(list_window, WF_NAME, (short)((long)title >> 16), (short)(long)title, 0, 0);
    wind_open(list_window, &r);
    last = r;
    i = rows();
    if (list_at >= i)
    {
        top = list_at - i / 2;
    }
    slider();
}
void list_close(void)
{
    if (list_window >= 0)
    {
        wind_close(list_window);
        wind_delete(list_window);
        list_window = -1;
    }
}
void list_message(const short *msg)
{
    GRECT r, now;
    int n = rows();
    r.x = msg[4];
    r.y = msg[5];
    r.w = msg[6];
    r.h = msg[7];
    switch (msg[0])
    {
    case WM_REDRAW:
        paint(&r);
        break;
    case WM_TOPPED:
        wind_set(list_window, WF_TOP, list_window, 0, 0, 0);
        break;
    case WM_CLOSED:
        list_close();
        break;
    case WM_FULLED:
        wind_rect(0, WF_WORKXYWH, &r);
        wind_rect(list_window, WF_CURRXYWH, &now);
        if (now.h == r.h)
        {
            wind_rect(list_window, WF_PREVXYWH, &r);
        }
        else
        {
            r.x = now.x;
            r.w = now.w;
        }
        wind_set(list_window, WF_CURRXYWH, r.x, r.y, r.w, r.h);
        list_draw();
        break;
    case WM_SIZED:
        r.w = r.w < 10 * cw ? 10 * cw : r.w;
        r.h = r.h < 6 * ch ? 6 * ch : r.h;
        wind_set(list_window, WF_CURRXYWH, r.x, r.y, r.w, r.h);
        list_draw();
        break;
    case WM_MOVED:
        wind_set(list_window, WF_CURRXYWH, r.x, r.y, r.w, r.h);
        break;
    case WM_ARROWED:
        scroll(top + (msg[4] == WA_UPPAGE ? 1 - n : msg[4] == WA_DNPAGE ? n - 1 : msg[4] == WA_UPLINE ? -1 : msg[4] == WA_DNLINE ? 1 : 0));
        break;
    case WM_VSLID:
        scroll((int)((long)msg[4] * (list_count - n) / 1000));
        break;
    }
}
int list_click(int x, int y)                    /* which one is there; -1: none */
{
    GRECT r;
    int i;
    wind_rect(list_window, WF_WORKXYWH, &r);
    if (x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h)
    {
        return -1;
    }
    i = top + (y - r.y) / ch;
    return i < list_count ? i : -1;
}

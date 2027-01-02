/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * procbar.c - PROCBAR.ACC lives in the menu bar: a small meter for each processor, a
 * loudspeaker that opens the mixer, and
 * menus that go on while they are open: programs to quit, their memory, and what each
 * process and thread does.  After ProcessController of BeOS.  For SpriNTtoMac: it needs
 * places in the menu bar (WSO_PLACE of our AES) and SpriNT's spr_list().  It is seen in
 * the workspace where it was started: an accessory in the first one, a program anywhere.
 *
 * The menus are windows of ours without a frame, so the AES and all programs work on.
 */
#include "draw.h"

#define WSO_PLACE   14
#define BAR_CLICK   0x5754
#define WF_GLASS    0x5753
#define WF_TAB      0x5755

#define TICK_BAR    50L                 /* ms: 20 times a second */
#define TICK_MENU   30L

#define POINTS      9                   /* of the text in the menus */
#define GAP         5
#define ARROW       10

/* the meter */
#define NIGHT       0x00202850UL
#define WHITE       0x00ffffffUL
#define C_USER      0x004070f0UL
#define C_SYS       0x00e04030UL

/* pens of our workstation */
#define P_BACK      16
#define P_CHOSEN    17
#define P_TEXT      18
#define P_FAINT     19
#define P_USER      20
#define P_SYS       21
#define P_TROUGH    22
#define P_MEM       23
#define P_EDGE      24
#define P_LIGHT     25

#define SPEAKER     20                  /* the little loudspeaker, left of the meters: it opens the mixer */
static const char mixer[] = "C:\\APPS\\MIXER\\MIXER.APP";

static PIC bar;
static WORD mix_w;                      /* SPEAKER, or 0 without a mixer */
static WORD cpus, bar_h, one, gap;      /* of the meter: a bar and what is between two */
static BUSY busy[MOST_CPUS], drawn[MOST_CPUS];

/* ---- the menus ---- */

enum { M_MAIN, M_QUIT, M_MEMORY, M_THREADS, M_ACT };

#define ROWS        60
typedef struct
{
    WORD pid, tgid;                     /* 0: no process (any more) */
    WORD line;                          /* only a line between two groups */
    char name[26];
    char value[12];
    char shown[12];                     /* what is on the screen */
    WORD g1, g2;                        /* the gauge, in pixels: programs or memory, kernel */
    WORD s1, s2;
    ULONG user, sys;                    /* the last time */
    WORD hu[8], hs[8];                  /* the last eight times, for a value that is calm */
} ROW;

typedef struct
{
    WORD win, kind, n;
    GRECT r;
    WORD lh, th;                        /* height of a line, of the text */
    WORD font;                          /* 0: outlines, else the height of the system font */
    WORD xv, xg, wg;                    /* where the value ends, where the gauge begins, its width */
    WORD at;                            /* the line under the mouse, or -1 */
    ROW *row;
} MENU;

static ROW main_row[8], sub_row[ROWS], act_row[12];
static MENU menu, sub, act;             /* the first one; what it opens; for one process or thread */

/* the four classes of priority, after the example of BeOS, and what they are for Prenice() */
#define LEVELS      4
static const struct { WORD nice; const char *name; } level[LEVELS] =
{
    { -20, "Real time" }, { -5, "Display" }, { 0, "Normal" }, { 20, "Low" }
};
static WORD act_pid, act_tgid, act_all; /* for whom; all threads of the process */
static char act_name[20];
static WORD vh, tick;
static WORD covers;                     /* the menus begin at the top of the menu bar */
static PLIST list[200];
static WORD count;
static long when;                       /* 200 Hz clock */
static WORD spans[8];                   /* ticks between the last eight looks */

static WORD leaving, leave_n;           /* the program that was asked to quit, and since when */
static char leave_name[20];


static long hz200(void)
{
#ifdef __SPRINT64__
    return _ticks200();
#else
    return *(volatile long *)0x4ba;
#endif
}


/* ---- the meter ---- */

static void speaker(void)
{
    WORD i, x = 4, y = bar_h / 2;

    for (i = 0; i < 5; i++)             /* the horn, 1 + 2i high */
        pic_box(&bar, x + 3 + i, y - 1 - i, 1, 3 + 2 * i, NIGHT);
    pic_box(&bar, x, y - 1, 3, 3, NIGHT);
    for (i = 0; i < 2; i++)             /* and what comes out of it */
    {
        WORD h = 5 + 4 * i, at = x + 10 + 3 * i;

        pic_box(&bar, at, y - h / 2 + 1, 1, h - 2, C_USER);
        pic_box(&bar, at - 1, y - h / 2, 1, 1, C_USER);
        pic_box(&bar, at - 1, y + h / 2, 1, 1, C_USER);
    }
}


static WORD meter_begin(void)
{
    WORD i;

    cpus = cpu_busy(busy);
    if (cpus < 1)
        return 0;
    aes_in[0] = 0x57;
    aes_in[1] = WSO_PLACE;
    aes_in[2] = 1;
    aes_ain[0] = aes_ain[1] = 0;
    bar_h = aes(121, 3, 1, 2);
    if (bar_h < 8)
        return 0;
    one = (cpus <= 2) ? 9 : (cpus <= 4) ? 7 : (cpus <= 16) ? 5 : 4;
    gap = (cpus <= 16) ? 2 : 1;
    mix_w = Fattrib(mixer, 0, 0) >= 0 ? SPEAKER : 0;
    if (!pic_new(&bar, mix_w + cpus * (one + gap) + 6, bar_h))
        return 0;
    pic_box(&bar, 0, 0, bar.w, bar.h, WHITE);
    if (mix_w)
        speaker();
    for (i = 0; i < cpus; i++)
        drawn[i].user = -1;

    return 1;
}


static void meter(void)
{
    WORD i, x, h, u, s, changed = 0;

    cpu_busy(busy);
    h = bar_h - 6;
    for (i = 0; i < cpus; i++)
    {
        s = (WORD)(((long)busy[i].sys * h + 500) / 1000);
        u = (WORD)(((long)(busy[i].sys + busy[i].user) * h + 500) / 1000) - s;
        if ((u == drawn[i].user) && (s == drawn[i].sys))
            continue;
        drawn[i].user = u;
        drawn[i].sys = s;
        changed = 1;
        x = mix_w + 3 + i * (one + gap);
        pic_box(&bar, x, 2, one, h + 2, 0x00606878UL);
        pic_box(&bar, x + 1, 3, one - 2, h, NIGHT);
        pic_box(&bar, x + 1, 3 + h - s - u, one - 2, u, C_USER);
        pic_box(&bar, x + 1, 3 + h - s, one - 2, s, C_SYS);
    }
    if (!changed)
        return;
    aes_in[0] = 0x57;
    aes_in[1] = WSO_PLACE;
    aes_in[2] = bar.w;
    aes_ain[0] = bar.pix;
    aes_ain[1] = 0;
    aes(121, 3, 1, 2);
}


/* ---- what is in them ---- */

static void look(void)
{
    long t = Supexec(hz200);

    count = spr_list(1, list, 200);
    count = max(0, min(count, 200));
    tick = (tick + 1) & 7;
    spans[tick] = (WORD)min(t - when, 1000);
    when = t;
}


static WORD same(const char *a, const char *b)
{
    while (*a && (*a == *b))
        a++, b++;
    return *a == *b;
}


/* those that everything waits for: nothing may be changed there */
static WORD is_core(const char *name, WORD pid)
{
    return (pid <= 1) || same(name, "gemaes") || same(name, "GEMAES") || same(name, "SCRENMGR") || same(name, "AESSYS");
}


/* the kernel, the AES and we: they are not for quitting */
static WORD is_system(const PLIST *p)
{
    static const char *const names[] = { "gemaes", "GEMAES", "SCRENMGR", "EMUDESK", "SPRINT", "AESSYS" };
    WORD i;

    for (i = 0; i < 6; i++)
        if (same(p->name, names[i]))
            return 1;
    return (p->pid <= 1) || (p->pid == (WORD)gemdos(0x10b));
}


static ROW *new_row(MENU *m, WORD pid, WORD tgid, const char *name)
{
    ROW *r;
    WORD i;

    if (m->n >= ROWS)
        return NULL;
    r = &m->row[m->n++];
    memset(r, 0, sizeof(ROW));
    r->pid = pid;
    r->tgid = tgid;
    for (i = 0; name[i] && (i < 24); i++)
        r->name[i] = name[i];

    return r;
}


static void gauge(ROW *r, WORD w, long part, long of, WORD *g)
{
    long v;

    while (of > 0x7fff)                 /* it is multiplied */
    {
        of >>= 1;
        part = (part >> 1) + (part & 1);
    }
    v = of ? (part * w + of / 2) / of : 0;
    *g = (WORD)min(v, w);
}


static void sub_fill(void)
{
    PLIST *p;
    ROW *r;
    WORD i, k, nr = 0;
    char name[26];

    sub.n = 0;
    if (sub.kind == M_MEMORY)
        new_row(&sub, -1, 0, "In use");
    if (sub.kind == M_THREADS)
        new_row(&sub, -1, 0, "All processors");
    if (sub.kind != M_QUIT)
    {
        r = new_row(&sub, 0, 0, "");
        r->line = 1;
    }
    for (i = 0, p = list; i < count; i++, p++)
    {
        if (!p->pid || (p->state == 'Z'))
            continue;
        if (p->pid != p->tgid)          /* a thread */
        {
            if (sub.kind != M_THREADS)
                continue;
            nr++;
            strcpy(name, "    thread ");
            num(name + 11, nr + 1);
            r = new_row(&sub, p->pid, p->tgid, name);
        }
        else
        {
            nr = 0;
            if ((sub.kind == M_QUIT) && is_system(p))
                continue;
            for (k = 0; k < 15 && p->name[k]; k++)
                name[k] = p->name[k];
            name[k] = 0;
            r = new_row(&sub, p->pid, p->tgid, name);
        }
        if (r)
        {
            r->user = p->user;
            r->sys = p->sys;
        }
    }
    if (!sub.n)
        new_row(&sub, 0, 0, "No program");
}


/* what can be done with the process or thread of line 'from' */
static void act_fill(const ROW *from)
{
    const PLIST *p = NULL, *boss = NULL;
    WORD i, best = 0;
    ROW *r;

    act.n = 0;
    for (i = 0; i < count; i++)
    {
        if (list[i].pid == from->pid)
            p = &list[i];
        if (list[i].pid == from->tgid)
            boss = &list[i];
    }
    if (!p || !boss || is_core(boss->name, boss->pid))
        return;
    act_pid = p->pid;
    act_tgid = p->tgid;
    act_all = p->pid == p->tgid;
    strcpy(act_name, boss->name);
    best = p->nice <= -20 ? 0 : p->nice < 0 ? 1 : p->nice < 20 ? 2 : 3;
    for (i = 0; i < LEVELS; i++)
    {
        r = new_row(&act, i + 1, 0, level[i].name);
        r->g1 = i == best;              /* it has a mark */
    }
    if (is_system(boss))
        return;
    r = new_row(&act, 0, 0, "");
    r->line = 1;
    new_row(&act, 20, 0, "Quit");
    new_row(&act, 21, 0, "End it now...");
}


static void set_level(WORD nice)
{
    WORD i;

    for (i = 0; i < count; i++)
        if ((list[i].pid == act_pid) || (act_all && (list[i].tgid == act_tgid)))
            gemdos(0x127, list[i].pid, nice - list[i].nice);    /* Prenice() */
}


static PLIST *find(WORD pid)
{
    WORD i;

    for (i = 0; i < count; i++)
        if (list[i].pid == pid)
            return &list[i];
    return NULL;
}


/* the values of all lines as they are now; a line that has come stays where it is */
static WORD sub_grown;                  /* all of it has to be drawn */

static void sub_values(void)
{
    GRECT desk;
    ULONG total = 0, most = 1, u, s, all_u = 0, all_s = 0;
    long span = 0;
    PLIST *p;
    ROW *r;
    WORD i, k, known;

    for (i = 0; i < 8; i++)
        span += spans[i];
    if (span < 1)
        span = 1;

    if (sub.kind == M_QUIT)
        return;

    /* those that have come since: at the end, and the menu grows as long as there is room */
    wind_get(0, WF_WORKXYWH, &desk);
    for (i = 0; (i < count) && (sub.r.g_y + (sub.n + 1) * sub.lh + 4 <= desk.g_y + desk.g_h); i++)
    {
        if (!list[i].pid || (list[i].state == 'Z'))
            continue;
        if ((sub.kind != M_THREADS) && (list[i].pid != list[i].tgid))
            continue;
        for (k = known = 0; k < sub.n; k++)
            known |= sub.row[k].pid == list[i].pid;
        if (!known)
        {
            char name[30];

            strcpy(name, list[i].pid != list[i].tgid ? "    " : "");
            strcat(name, list[i].name);
            r = new_row(&sub, list[i].pid, list[i].tgid, name);
            if (!r)
                break;
            r->user = list[i].user;
            r->sys = list[i].sys;
            r->s1 = -1;
        }
    }
    sub_grown = sub.n * sub.lh + 4 > sub.r.g_h;
    if (sub_grown)
    {
        sub.r.g_h = sub.n * sub.lh + 4;
        wind_set(sub.win, WF_CURRXYWH, sub.r.g_x, sub.r.g_y, sub.r.g_w, sub.r.g_h);
    }

    for (i = 0; i < count; i++)
    {
        total += list[i].mem;
        most = max(most, list[i].mem);
    }
    for (i = 0, r = sub.row; i < sub.n; i++, r++)
    {
        if (!r->pid || r->line || (r->pid == -1))
            continue;
        p = find(r->pid);
        if (!p || (p->state == 'Z'))
        {
            strcpy(r->value, "ended");
            r->g1 = r->g2 = 0;
            continue;
        }
        if (sub.kind == M_MEMORY)
        {
            kbytes(r->value, p->mem);
            gauge(r, sub.wg, p->mem, most, &r->g1);
            continue;
        }
        r->hu[tick] = (WORD)min(p->user - r->user, 1000);
        r->hs[tick] = (WORD)min(p->sys - r->sys, 1000);
        r->user = p->user;
        r->sys = p->sys;
        for (k = 0, u = s = 0; k < 8; k++)
        {
            u += r->hu[k];
            s += r->hs[k];
        }
        all_u += u;
        all_s += s;
        gauge(r, sub.wg, s, span, &r->g2);
        gauge(r, sub.wg, u + s, span, &r->g1);
        r->g1 -= r->g2;
        strcpy(num(r->value, min((u + s) * 100 / span, 100)), " %");
    }
    r = sub.row;
    if (r->pid != -1)
        return;
    if (sub.kind == M_MEMORY)
    {
        kbytes(r->value, total);
        r->g1 = 0;
    }
    else
    {
        for (i = 0, u = s = 0; i < cpus; i++)
        {
            u += busy[i].user;
            s += busy[i].sys;
        }
        gauge(r, sub.wg, s, 1000L * cpus, &r->g2);
        gauge(r, sub.wg, u + s, 1000L * cpus, &r->g1);
        r->g1 -= r->g2;
        strcpy(num(r->value, (u + s) / (10L * cpus)), " %");
    }
}


/* ---- drawing ---- */

/* returns the height */
static WORD set_font(MENU *m)
{
    return m->font ? vd_font(vh, m->font) : vd_nicefont(vh, POINTS);
}


static void draw_line(MENU *m, WORD i, WORD all)
{
    ROW *r = &m->row[i];
    WORD y = m->r.g_y + 2 + i * m->lh, x = m->r.g_x, back = (i == m->at) ? P_CHOSEN : P_BACK;
    WORD ty = y + (m->lh - m->th) / 2, w, gh;

    if (r->line)
    {
        if (all)
        {
            vd_box(vh, x + 4, y + m->lh / 2, m->r.g_w - 8, 1, P_EDGE);
            vd_box(vh, x + 4, y + m->lh / 2 + 1, m->r.g_w - 8, 1, P_LIGHT);
        }
        return;
    }
    if (all)
    {
        vd_box(vh, x + 2, y, m->r.g_w - 4, m->lh, back);
        vd_text(vh, x + 2 * GAP - 2 + (m->kind == M_ACT ? 8 : 0), ty, (m->kind != M_MAIN) && !r->pid ? P_FAINT : P_TEXT, r->name);
        if ((m->kind == M_ACT) && r->g1)
            for (w = 0; w < 7; w++)     /* a tick */
                vd_box(vh, x + 5 + w, y + m->lh / 2 + (w < 3 ? w : 4 - w), 1, 2, P_TEXT);
        if (((m->kind == M_MAIN) && r->pid) || ((m->kind == M_THREADS) && (r->pid > 1) && !is_core(r->name, r->pid)))
        {
            /* there is another menu */
            for (w = 0; w < 4; w++)
                vd_box(vh, x + m->r.g_w - ARROW + w, y + m->lh / 2 - 4 + w, 1, 8 - 2 * w, P_TEXT);
        }
    }
    if ((m->kind == M_MAIN) || (m->kind == M_QUIT) || (m->kind == M_ACT))
        return;

    if (all || !same(r->value, r->shown))
    {
        w = vd_width(vh, "0000.0 MB");
        vd_box(vh, m->xv - w, y, w, m->lh, back);
        vd_text(vh, m->xv - vd_width(vh, r->value), ty, r->value[0] == 'e' ? P_FAINT : P_TEXT, r->value);
        strcpy(r->shown, r->value);
    }
    if ((r->pid == -1) && (m->kind == M_MEMORY))
        return;
    if (all || (r->g1 != r->s1) || (r->g2 != r->s2))
    {
        gh = m->lh - 5;
        if (all)
            vd_box(vh, m->xg - 1, y + 2, m->wg + 2, gh + 2, P_EDGE);
        vd_box(vh, m->xg, y + 3, r->g2, gh, P_SYS);
        vd_box(vh, m->xg + r->g2, y + 3, r->g1, gh, m->kind == M_MEMORY ? P_MEM : P_USER);
        vd_box(vh, m->xg + r->g2 + r->g1, y + 3, m->wg - r->g2 - r->g1, gh, P_TROUGH);
        r->s1 = r->g1;
        r->s2 = r->g2;
    }
}


/* line -1: all of them; all 0: only what has changed */
static void draw(MENU *m, WORD line, WORD all)
{
    GRECT r, box;
    WORD i, x, y, w, h;

    if (m->win <= 0)
        return;
    x = m->r.g_x;
    y = m->r.g_y;
    w = m->r.g_w;
    h = m->r.g_h;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    set_font(m);
    wind_get(m->win, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        box = m->r;
        /* as a layer it is all ours, also where it covers the menu bar */
        if (covers || rc_intersect(&r, &box))
        {
            vd_clip(vh, &box);
            if (all && (line < 0))
            {
                vd_box(vh, x, y, w, h, P_BACK);
                vd_box(vh, x, y, w, 1, P_LIGHT);
                vd_box(vh, x, y, 1, h, P_LIGHT);
                vd_box(vh, x, y + h - 1, w, 1, P_EDGE);
                vd_box(vh, x + w - 1, y, 1, h, P_EDGE);
            }
            for (i = 0; i < m->n; i++)
                if ((line < 0) || (line == i))
                    draw_line(m, i, all);
        }
        if (covers)
            break;
        wind_get(m->win, WF_NEXTXYWH, &r);
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}


/* ---- open and close ---- */

static void shut(MENU *m)
{
    if (m->win > 0)
    {
        wind_close(m->win);
        wind_delete(m->win);
    }
    m->win = 0;
    m->n = 0;
    m->at = -1;
}


/* m->n lines; the right edge at 'right', or if there is no room the left one at 'other' */
static void open(MENU *m, WORD right, WORD top, WORD other)
{
    GRECT desk;
    WORD w, i;

    wind_get(0, WF_WORKXYWH, &desk);
    m->font = 0;
    m->th = set_font(m);
    m->lh = m->th + 3;
    if ((long)m->n * m->lh + 4 > desk.g_h - 8)
    {
        m->font = 6;
        m->th = set_font(m);
        m->lh = m->th + 2;
    }
    for (i = 0, w = 0; i < m->n; i++)
        w = max(w, vd_width(vh, m->row[i].name));
    w += 4 * GAP + (m->kind == M_MAIN || m->kind == M_ACT ? ARROW : 0);
    if ((m->kind == M_MEMORY) || (m->kind == M_THREADS))
    {
        m->xv = w + vd_width(vh, "0000.0 MB");
        m->xg = m->xv + GAP;
        m->wg = 100;
        w = m->xg + m->wg + GAP + (m->kind == M_THREADS ? ARROW : 0);
    }
    m->r.g_w = w;
    m->r.g_h = m->n * m->lh + 4;
    m->r.g_h = min(m->r.g_h, desk.g_h - 2);
    m->n = min(m->n, (m->r.g_h - 4) / m->lh);
    m->r.g_x = right - w;
    if (m->r.g_x < desk.g_x)
        m->r.g_x = other;
    m->r.g_y = min(max(top, desk.g_y), desk.g_y + desk.g_h - m->r.g_h);
    m->xv += m->r.g_x;
    m->xg += m->r.g_x;
    m->at = -1;
    m->win = wind_create(0, &m->r);
    if (m->win <= 0)
        return;
    covers = wind_set(m->win, WF_TAB, 4, 0, 0, 0);
    if ((m->kind == M_MAIN) && covers)
        m->r.g_y = 0;
    wind_open(m->win, &m->r);
    /* one sees a little of what is below, blurred, as with the menus of the AES */
    wind_set(m->win, WF_GLASS, 58, 1, 0xe4, (0xe6 << 8) | 0xea);
    draw(m, -1, 1);
}


static WORD inside(const MENU *m, WORD x, WORD y)
{
    return (m->win > 0) && (x >= m->r.g_x) && (x < m->r.g_x + m->r.g_w)
        && (y >= m->r.g_y) && (y < m->r.g_y + m->r.g_h);
}


static WORD line_at(const MENU *m, WORD x, WORD y)
{
    WORD i;

    if (!inside(m, x, y))
        return -1;
    i = (y - m->r.g_y - 2) / m->lh;
    if ((i < 0) || (i >= m->n) || m->row[i].line)
        return -1;
    return i;
}


static void go_to(MENU *m, WORD line)
{
    WORD was = m->at;

    if (was == line)
        return;
    m->at = line;
    if (was >= 0)
        draw(m, was, 1);
    if (line >= 0)
        draw(m, line, 1);
}


/* ---- what is chosen ---- */

static void quit(ROW *r)
{
    WORD msg[8], app;

    if (r->pid <= 0)
        return;
    leaving = r->pid;
    leave_n = 0;
    strcpy(leave_name, r->name);
    aes_ain[0] = (void *)(0xffff0000UL | (UWORD)r->pid);
    app = aes(13, 0, 1, 1);             /* appl_find(): is it known to the AES? */
    if (app < 0)
    {
        Pkill(r->pid, 15);
        return;
    }
    memset(msg, 0, sizeof(msg));
    msg[0] = AP_TERM;
    msg[1] = ap_id;
    msg[5] = AP_TERM;
    aes_in[0] = app;
    aes_in[1] = 16;
    aes_ain[0] = msg;
    aes(12, 2, 1, 1);
}


/* it has been asked to, and has not: after five seconds we ask the user */
static void still_there(void)
{
    char s[200];

    if (!leaving || (++leave_n < 100))
        return;
    leave_n = 0;
    if (Pkill(leaving, 0) < 0)
    {
        leaving = 0;
        return;
    }
    strcpy(s, "[2][");
    strcat(s, leave_name);
    strcat(s, " has not ended yet.|It may be asking something.|End it all the same? What it has|not saved is lost.][ Wait | End it ]");
    if (form_alert(1, s) == 2)
        Pkill(leaving, 9);
    leaving = 0;
}


/* at once: it cannot save anything any more, so we ask */
static void end_it(void)
{
    char s[120];

    strcpy(s, "[2][End ");
    strcat(s, act_name);
    strcat(s, " now?|What it has not saved is lost.][ End it | Cancel ]");
    if (form_alert(2, s) == 1)
        Pkill(act_tgid, 9);
}


static void start(const char *name)
{
    static const char none[] = "";

    aes_in[0] = 1;                      /* shel_write(): at once, with GEM, beside us */
    aes_in[1] = 1;
    aes_in[2] = 100;
    aes_ain[0] = name;
    aes_ain[1] = none;
    aes(121, 3, 1, 2);
}


/* the mixer, or its window to the front if it is there */
static void sound(void)
{
    static const char name[] = "MIXER   ";
    WORD msg[8], app;

    aes_ain[0] = (void *)name;
    app = aes(13, 0, 1, 1);
    if (app < 0)
    {
        start(mixer);
        return;
    }
    memset(msg, 0, sizeof(msg));
    msg[0] = 0x4711;                    /* VA_START: here you are again */
    msg[1] = ap_id;
    aes_in[0] = app;
    aes_in[1] = 16;
    aes_ain[0] = msg;
    aes(12, 2, 1, 1);
}


static void chosen(WORD kind)
{
    static const char pulse[] = "C:\\PULSE.APP";

    if (kind == 5)
        start(pulse);
    else if (kind == 6)
        form_alert(1, "[0][The meters in the menu bar|Blue: programs, red: the kernel| |SpriNT, (C) 2026 Francis C Bullen|GNU GPL v2 or later][ OK ]");
}


/* messages, a while, and the button: until it goes down, or with 'up' until it comes up */
static WORD wait_for(WORD up, WORD *msg, long ms)
{
    memset(aes_in, 0, sizeof(aes_in));
    aes_in[0] = MU_MESAG | MU_TIMER | MU_BUTTON;
    aes_in[1] = 1;
    aes_in[2] = 1;
    aes_in[3] = !up;
    aes_in[14] = (WORD)ms;
    aes_ain[0] = msg;
    return aes(25, 16, 7, 1);
}


/*
 * On its way to a menu that is open beside this one the mouse crosses other lines.  So a
 * line has to be under it for a moment before the menu goes: TRUE, once it was
 */
static WORD rested(WORD where)
{
    static WORD last, n;

    if (where != last)
    {
        last = where;
        n = 0;
    }

    return ++n >= 7;                    /* TICK_MENU each */
}


/* until the user is ready with the menus */
static void menus(WORD *msg)
{
    MRETS m;
    WORD ev, press, i, held, last_kind = 0, last_pid = 0, pick = -1, end = 0, done = 0, moved = 0;
    WORD left = msg[4], width = msg[5], top = msg[7];
    ROW *r;

    vh = v_open();
    if (v_planes(vh) < 16)
        done = 1;
    vd_colour(vh, P_BACK, 0x00e4e6eaUL);
    vd_colour(vh, P_CHOSEN, 0x00a8c0f0UL);
    vd_colour(vh, P_TEXT, 0x00000000UL);
    vd_colour(vh, P_FAINT, 0x00808488UL);
    vd_colour(vh, P_USER, C_USER);
    vd_colour(vh, P_SYS, C_SYS);
    vd_colour(vh, P_TROUGH, 0x00f8f8fcUL);
    vd_colour(vh, P_MEM, 0x0030a050UL);
    vd_colour(vh, P_EDGE, 0x00909498UL);
    vd_colour(vh, P_LIGHT, WHITE);

    menu.row = main_row;
    sub.row = sub_row;
    act.row = act_row;
    act.kind = M_ACT;
    menu.kind = M_MAIN;
    menu.n = 0;
    new_row(&menu, M_QUIT, 0, "Quit an application");
    new_row(&menu, M_MEMORY, 0, "Memory usage");
    new_row(&menu, M_THREADS, 0, "Threads and CPU usage");
    r = new_row(&menu, 0, 0, "");
    r->line = 1;
    new_row(&menu, 0, 0, "Pulse");
    new_row(&menu, 0, 0, "About these meters...");
    for (i = 0; i < 8; i++)
        look();

    wind_update(BEG_MCTRL);
    if (!done)
        open(&menu, left + width, top, left);
    held = 1;                           /* the click that has opened it */
    while (!done && (menu.win > 0))
    {
        ev = wait_for(held, msg, TICK_MENU);
        m.x = aes_out[1];
        m.y = aes_out[2];
        press = held;
        if (ev & MU_BUTTON)
            press = !held;
        if (ev & MU_MESAG)
        {
            if (msg[0] == AP_TERM)
                done = 1;
            else if (msg[0] == WM_REDRAW)
                draw(msg[3] == act.win ? &act : msg[3] == sub.win ? &sub : &menu, -1, 1);
        }
        meter();
        look();
        if (sub.win > 0)
        {
            sub_values();
            draw(&sub, -1, sub_grown);
        }

        /* where is the mouse? */
        if (inside(&act, m.x, m.y))
        {
            moved = 1;
            go_to(&act, line_at(&act, m.x, m.y));
        }
        else if (inside(&sub, m.x, m.y))
        {
            moved = 1;
            go_to(&act, -1);
            i = sub.kind == M_MEMORY ? -1 : line_at(&sub, m.x, m.y);
            if ((act.win > 0) && (i != sub.at) && !rested(100 + i))
                i = sub.at;
            go_to(&sub, i);
            if ((sub.kind == M_THREADS) && (sub.row[max(i, 0)].pid != last_pid) && ((i >= 0) || (act.win > 0)))
            {
                shut(&act);
                last_pid = i < 0 ? 0 : sub.row[i].pid;
                if (last_pid > 1)
                    act_fill(&sub.row[i]);
                if (act.n)
                    open(&act, sub.r.g_x, sub.r.g_y + i * sub.lh, sub.r.g_x + sub.r.g_w);
            }
        }
        else
        {
            go_to(&act, -1);
            if (act.win <= 0)
                go_to(&sub, -1);
            i = line_at(&menu, m.x, m.y);
            if ((i >= 0) && (sub.win > 0) && (i != menu.at) && !rested(i))
                i = menu.at;
            if (i >= 0)
            {
                moved = 1;
                go_to(&menu, i);
                if (menu.row[i].pid != last_kind)
                {
                    shut(&act);
                    shut(&sub);
                    last_pid = 0;
                    last_kind = menu.row[i].pid;
                    if (last_kind)
                    {
                        sub.kind = last_kind;
                        sub_fill();
                        open(&sub, menu.r.g_x, menu.r.g_y + i * menu.lh, menu.r.g_x + menu.r.g_w);
                    }
                }
            }
        }

        if (press)
        {
            if (!held && !inside(&menu, m.x, m.y) && !inside(&sub, m.x, m.y) && !inside(&act, m.x, m.y))
                done = 1;               /* a click beside them */
            held = 1;
        }
        else if (held)
        {
            held = 0;                   /* it comes up: a choice, if it is on something */
            if (!moved)
                continue;
            if (inside(&act, m.x, m.y))
            {
                if (act.at < 0)
                    continue;
                i = act.row[act.at].pid;
                if (i <= LEVELS)
                    set_level(level[i - 1].nice);
                else
                    end = i;
                done = 1;
            }
            else if (inside(&sub, m.x, m.y) && (sub.kind == M_QUIT) && (sub.at >= 0))
            {
                quit(&sub.row[sub.at]);
                done = 1;
            }
            else if (inside(&menu, m.x, m.y) && (menu.at >= 4))
            {
                pick = menu.at + 1;
                done = 1;
            }
        }
    }
    for (graf_mkstate(&m); m.buttons; graf_mkstate(&m))
        evnt_timer(20);                 /* not for the one below */
    shut(&act);
    shut(&sub);
    shut(&menu);
    wind_update(END_MCTRL);
    v_close(vh);
    if (pick > 0)
        chosen(pick);
    if (end == 20)
    {
        static ROW r;

        r.pid = act_tgid;
        strcpy(r.name, act_name);
        quit(&r);
    }
    else if (end == 21)
        end_it();
}


void gem_main(void)
{
    WORD msg[8], ev, key, clicks, n;
    MRETS m;

    appl_init();
    knows_term();
    if (!ws_mine(&n) || !meter_begin())        /* not our AES, or no SpriNTtoMac */
    {
        while (!is_app)
            evnt_mesag(msg);
        appl_exit();
        return;
    }
    for (;;)
    {
        ev = evnt_multi(MU_MESAG | MU_TIMER, 0, NULL, NULL, msg, TICK_BAR, &m, &key, &clicks);
        meter();
        still_there();
        if (!(ev & MU_MESAG))
            continue;
        if ((msg[0] == BAR_CLICK) && mix_w && (msg[6] < msg[4] + mix_w))
            sound();
        else if (msg[0] == BAR_CLICK)
            menus(msg);
        if ((msg[0] == AP_TERM) && is_app)
            break;
    }
    ws_call(WSO_PLACE, 0);
    appl_exit();
}

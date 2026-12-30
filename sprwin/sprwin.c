/*
 * SprWin - TOS programs in GEM windows, for SpriNT
 * Copyright (C) 2026 Francis C Bullen
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/*
 * sprwin.c - a TosWin-style program for SpriNT: runs TOS (text mode)
 * programs inside GEM windows and shows stray console output.
 *
 *  - File / Run program...      pick a .TOS/.TTP/.PRG and run it in a
 *                               new VT52 window (80x25 to start with)
 *  - File / Run with arguments  same, asking for a command line first
 *  - Window / Cycle windows     bring the next SprWin window to the top
 *    and a list of the open windows to pick from
 *  - Options / Capture console  a window that receives everything any
 *                               process writes to the console (GEMDOS
 *                               handles, Cconout/Cconws, BIOS Bconout)
 *                               via the SpriNT kernel's SPR_CONCAP
 *  - any number of windows, as many as the AES allows; each can be
 *    moved, sized and fulled.  Sizing changes the terminal's rows and
 *    columns: the program is told with TIOCSWINSZ (and SIGWINCH)
 *  - each program runs on its own pseudo terminal (U:\PIPE\SPRWINn),
 *    which is its controlling terminal: ^C ^\ ^Z, ^S/^Q, line editing,
 *    cooked/raw modes and the window size work as on MSTerm; arrows send
 *    VT52 cursor sequences
 *  - programs launched from the desktop: SprWin listens on
 *    U:\PIPE\TOSRUN, the MultiTOS/TosWin convention.  An AES that finds
 *    the pipe writes "program arguments" (or "folder program arguments")
 *    into it instead of running a TOS/TTP program full screen, and
 *    SprWin runs it in a new window.  SprWin can also be started with a
 *    program as its arguments (install it as the application for .TOS
 *    and .TTP, or point the TOSRUN environment variable at it): if
 *    another SprWin is running, the program is handed to that one
 *  - Alternate-O run, Alternate-W close window, Control-Tab next
 *    window, Alternate-K console capture, Alternate-Q quit
 *  - text is marked with the mouse (a double click: a word), and goes to
 *    GEM's clipboard with Alternate-C or Control-C; Control-C without marked
 *    text is for the program.  Alternate-V types what the clipboard has
 *  - 200 lines of scrollback per window (arrows / slider)
 *  - a text instead of a program: it is shown in a window, its lines wrapped
 *    to the width of that; arrows, Space, B, Home, End and Esc or Q as in less
 *  - where windows are layers (SpriNTtoMac) one sees through the background, as
 *    much as the control panel says for all programs, or the Options menu for ours
 *
 * The program's handles 0, 1, 2 and -1 are the terminal, so it sees
 * everything a TOS program expects from the console except the BIOS
 * keyboard: programs that read keys with Bconin(2) directly read the
 * real keyboard.
 */

#include <gem.h>
#include <osbind.h>
#include <mintbind.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vt52.h"

#ifndef max
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#define VERSION   "1.0"
#define DEF_COLS  80
#define DEF_ROWS  25
#define MIN_COLS  12
#define MIN_ROWS  3
#define MAX_COLS  250
#define MAX_ROWS  150
#define SCROLLBACK 200
#define KIND      (NAME | CLOSER | FULLER | MOVER | SIZER | \
                   UPARROW | DNARROW | VSLIDE)
#define NSLOTS    10                /* windows listed in the Window menu */
#define SLOTW     30
#define NGLASS    6                 /* how opaque the background is: menu lines */
#define AIS_WINDOWS 8               /* what the user has set for all programs */
#define THEME_CHANGED 0x5448        /* that has changed: from the AES */
#define WF_GLASS  0x5753            /* SpriNT's AES on SpriNTtoMac */
#define SETTINGS  "SPRINT\\SPRWIN.CNF"

#define SPR_CONCAP  (('S' << 8) | 0x43)
#ifndef SIGINT
#define SIGINT  2
#define SIGQUIT 3
#define SIGTSTP 18
#define SIGHUP  1
#endif
#define FD_CLOEXEC_FLAG 1
#define F_SETFD_CMD 2
#ifndef TIOCSPGRP
#define TIOCSPGRP  (('T' << 8) | 7)
#define TIOCSWINSZ (('T' << 8) | 12)
#endif
#define FA_TTY 0x04                 /* Fcreate in U:\PIPE: a pseudo terminal */
#define TOSRUN "U:\\PIPE\\TOSRUN"

struct wsize { short ws_row, ws_col, ws_xpixel, ws_ypixel; };

struct win {
    struct win *next;
    short opaque;                   /* its background, 100: not see-through */
    short handle;
    struct term t;
    short view;              /* lines scrolled back, 0 = live       */
    short in_w, out_r;       /* our handles (the same one for a     */
                             /* pseudo terminal), -1 = none        */
    short pid;               /* child, 0 = none / exited            */
    short console;           /* the console capture window          */
    char *file;              /* a text that is shown: all of it     */
    long size, *line;        /* ... and where its lines begin       */
    long nlines, first;      /* how many; the one at the top        */
    long sel_l0, sel_l1;     /* marked text: lines as line_no() counts, */
    short sel_c0, sel_c1;    /* ... from between two characters to there */
    char *paste;             /* what is still to be typed           */
    long paste_n, paste_at;
    short full;              /* fulled; 'prev' is the size before   */
    GRECT prev;
    char title[100];
};

static long boot_drive(void)
{
    return *(short *)0x446;
}

static short ap_id, vh, wchar, hchar, cw, ch;
static short small_font;
static GRECT desk;
static struct win *wins;
static OBJECT *menu;
static short quit;
static struct win *capwin;
static const short glass[NGLASS] = { 0, 100, 90, 80, 65, 50 };
static short opaque;                /* where windows are layers: what a new one gets; */
                                    /* 0: as the control panel says */
static short only_text;             /* started to show a text: ends with its window */
static short opaque_tick = -1;      /* what the menu says */

/* ------------------------------------------------------------------ */
/* menu, built in code so SprWin needs no resource file                */
/* ------------------------------------------------------------------ */

enum {
    M_ROOT, M_BAR, M_ACTIVE, T_DESK, T_FILE, T_WIN, T_OPT, M_SCREEN,
    B_DESK, I_ABOUT, I_SEP0, I_ACC1, I_ACC2, I_ACC3, I_ACC4, I_ACC5, I_ACC6,
    B_FILE, I_RUN, I_RUNARGS, I_SEP1, I_COPY, I_PASTE, I_SEP4, I_CLOSE, I_QUIT,
    B_WIN, I_CYCLE, I_SEP2, I_SLOT0,
    B_OPT = I_SLOT0 + NSLOTS, I_CAPTURE, I_SMALL, I_SEP3, I_GLASS0,
    M_COUNT = I_GLASS0 + NGLASS
};

static OBJECT mtree[M_COUNT];
static char cap_text[] = "  Capture console  Alt-K ";
static char small_text[] = "  Small font             ";
static char slot_text[NSLOTS][SLOTW + 1];
static struct win *slot_win[NSLOTS];

static void link_child(short parent, short child)
{
    OBJECT *p = &mtree[parent];
    mtree[child].ob_next = parent;
    if (p->ob_head == -1) {
        p->ob_head = p->ob_tail = child;
    } else {
        mtree[p->ob_tail].ob_next = child;
        p->ob_tail = child;
    }
}

static void mk(short i, short type, long spec, short x, short y, short w, short h)
{
    mtree[i].ob_next = mtree[i].ob_head = mtree[i].ob_tail = -1;
    mtree[i].ob_type = type;
    mtree[i].ob_flags = 0;
    mtree[i].ob_state = 0;
    mtree[i].ob_spec.index = spec;
    mtree[i].ob_x = x;
    mtree[i].ob_y = y;
    mtree[i].ob_width = w;
    mtree[i].ob_height = h;
}

/* one sees through the background of the text, blurred, on SpriNTtoMac */
static short has_glass(void)
{
    return shel_write(0x57, 5, (3 << 8) | 0xff, NULL, NULL) & 0x100     /* AIS_LAYERS: known? */
        && shel_write(0x57, 7, 0xff, NULL, NULL);       /* ... and possible on this screen */
}

static void set_glass(struct win *w)
{
    short n = w->opaque;

    if (!n) {                           /* as for all programs */
        long all = shel_write(0x57, 5, (AIS_WINDOWS << 8) | 0xff, NULL, NULL);

        n = (all & 0x100) ? (short)(all & 0xff) : 100;
        if (n < 10 || n > 100)
            n = 100;
    }
    wind_set(w->handle, WF_GLASS, n, 1, 0xff, (short)0xffff);
}

static void settings(short save)
{
    char name[32], buf[40];
    long fd, n;

    sprintf(name, "%c:\\%s", 'A' + (short)Supexec(boot_drive), SETTINGS);
    if (save) {
        fd = Fcreate(name, 0);
        if (fd < 0)
            return;
        sprintf(buf, "OPACITY=%d\r\nSMALL=%d\r\n", opaque, small_font);
        Fwrite((short)fd, (long)strlen(buf), buf);
        Fclose((short)fd);
        return;
    }
    fd = Fopen(name, 0);
    if (fd < 0)
        return;
    n = Fread((short)fd, (long)sizeof(buf) - 1, buf);
    Fclose((short)fd);
    buf[n > 0 ? n : 0] = 0;
    if (!strncmp(buf, "OPACITY=", 8)) {
        opaque = atoi(buf + 8);
        if (opaque < 10 || opaque > 100)
            opaque = 0;
    }
    if (strstr(buf, "SMALL=1"))
        small_font = 1;
}

static void build_menu(void)
{
    static char *titles[] = { " SprWin ", " File ", " Window ", " Options " };
    static char *desk_items[] = {
        "  About SprWin...   ", "--------------------",
        "  Desk Accessory 1  ", "  Desk Accessory 2  ", "  Desk Accessory 3  ",
        "  Desk Accessory 4  ", "  Desk Accessory 5  ", "  Desk Accessory 6  "
    };
    static char *file_items[] = {
        "  Run program...     Alt-O ", "  Run with arguments...     ",
        "---------------------------", "  Copy               Alt-C ",
        "  Paste              Alt-V ",
        "---------------------------", "  Close window       Alt-W ",
        "  Quit               Alt-Q "
    };
    static char cycle_text[] = "  Cycle windows     Ctrl-Tab ";
    static char sep_text[] =   "-----------------------------";
    static char sep3_text[] =  "-------------------------";
    static char glass_text[NGLASS][26];
    short scols = desk.g_w / wchar;
    short x, i, tx[4];

    mk(M_ROOT, G_IBOX, 0L, 0, 0, scols, 25);
    mk(M_BAR, G_BOX, 0x00001100L, 0, 0, scols, 1);
    link_child(M_ROOT, M_BAR);
    mk(M_ACTIVE, G_IBOX, 0L, 2, 0, 0, 1);
    link_child(M_BAR, M_ACTIVE);
    for (i = 0, x = 0; i < 4; i++) {
        short l = (short)strlen(titles[i]);
        mk(T_DESK + i, G_TITLE, (long)titles[i], x, 0, l, 1);
        link_child(M_ACTIVE, T_DESK + i);
        tx[i] = x;
        x += l;
    }
    mtree[M_ACTIVE].ob_width = x;
    mk(M_SCREEN, G_IBOX, 0L, 0, 1, scols, 19);
    link_child(M_ROOT, M_SCREEN);

    mk(B_DESK, G_BOX, 0x00FF1100L, 2 + tx[0], 0, 20, 8);
    link_child(M_SCREEN, B_DESK);
    for (i = 0; i < 8; i++) {
        mk(I_ABOUT + i, G_STRING, (long)desk_items[i], 0, i, 20, 1);
        if (i == 1)
            mtree[I_ABOUT + i].ob_state = OS_DISABLED;
        link_child(B_DESK, I_ABOUT + i);
    }
    mk(B_FILE, G_BOX, 0x00FF1100L, 2 + tx[1], 0, 27, 8);
    link_child(M_SCREEN, B_FILE);
    for (i = 0; i < 8; i++) {
        mk(I_RUN + i, G_STRING, (long)file_items[i], 0, i, 27, 1);
        if (i == 2 || i == 5)
            mtree[I_RUN + i].ob_state = OS_DISABLED;
        link_child(B_FILE, I_RUN + i);
    }
    mk(B_WIN, G_BOX, 0x00FF1100L, 2 + tx[2], 0, 29, 2 + NSLOTS);
    link_child(M_SCREEN, B_WIN);
    mk(I_CYCLE, G_STRING, (long)cycle_text, 0, 0, 29, 1);
    link_child(B_WIN, I_CYCLE);
    mk(I_SEP2, G_STRING, (long)sep_text, 0, 1, 29, 1);
    mtree[I_SEP2].ob_state = OS_DISABLED;
    link_child(B_WIN, I_SEP2);
    for (i = 0; i < NSLOTS; i++) {
        memset(slot_text[i], ' ', SLOTW - 1);
        slot_text[i][SLOTW - 1] = 0;
        mk(I_SLOT0 + i, G_STRING, (long)slot_text[i], 0, 2 + i, 29, 1);
        link_child(B_WIN, I_SLOT0 + i);
    }
    mk(B_OPT, G_BOX, 0x00FF1100L, 2 + tx[3], 0, 25, has_glass() ? 3 + NGLASS : 2);
    link_child(M_SCREEN, B_OPT);
    mk(I_CAPTURE, G_STRING, (long)cap_text, 0, 0, 25, 1);
    link_child(B_OPT, I_CAPTURE);
    mk(I_SMALL, G_STRING, (long)small_text, 0, 1, 25, 1);
    link_child(B_OPT, I_SMALL);
    mk(I_SEP3, G_STRING, (long)sep3_text, 0, 2, 25, 1);
    mtree[I_SEP3].ob_state = OS_DISABLED;
    link_child(B_OPT, I_SEP3);
    for (i = 0; i < NGLASS; i++) {
        if (!glass[i])
            strcpy(glass_text[i], "  Background as set      ");
        else if (glass[i] == 100)
            strcpy(glass_text[i], "  Background solid       ");
        else
            sprintf(glass_text[i], "  Background %d %%        ", glass[i]);
        mk(I_GLASS0 + i, G_STRING, (long)glass_text[i], 0, 3 + i, 25, 1);
        if (glass[i] == opaque)
            mtree[I_GLASS0 + i].ob_state = OS_CHECKED;
        link_child(B_OPT, I_GLASS0 + i);
    }
    if (!has_glass())
        for (i = I_SEP3; i < M_COUNT; i++)
            mtree[i].ob_flags |= OF_HIDETREE;
    mtree[M_COUNT - 1].ob_flags |= OF_LASTOB;

    for (i = 0; i < M_COUNT; i++)
        rsrc_obfix(mtree, i);
    menu = mtree;
}

/* the Window menu lists the open windows, oldest first */
static void update_win_menu(void)
{
    struct win *w, *all[64];
    short n, i, total = 0;

    for (w = wins; w && total < 64; w = w->next)
        all[total++] = w;               /* newest first */
    n = total < NSLOTS ? total : NSLOTS;

    for (i = 0; i < NSLOTS; i++) {
        OBJECT *o = &mtree[I_SLOT0 + i];
        if (i < n) {
            struct win *lw = all[total - 1 - i];   /* oldest first */
            const char *s = lw->title;
            while (*s == ' ')
                s++;
            sprintf(slot_text[i], "  %d %-*.*s", (i + 1) % 10,
                    SLOTW - 5, SLOTW - 5, s);
            slot_win[i] = lw;
            o->ob_flags &= ~OF_HIDETREE;
            o->ob_state &= ~OS_DISABLED;
        } else {
            slot_win[i] = NULL;
            o->ob_flags |= OF_HIDETREE;
        }
    }
    mtree[I_SEP2].ob_flags = n ? 0 : OF_HIDETREE;
    mtree[B_WIN].ob_height = (n ? 2 + n : 1) * hchar;
    if (total > 1)
        mtree[I_CYCLE].ob_state &= ~OS_DISABLED;
    else
        mtree[I_CYCLE].ob_state |= OS_DISABLED;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */
/* ------------------------------------------------------------------ */

static void set_font(void)
{
    short d, cellw, cellh;
    if (small_font && hchar > 8)
        vst_height(vh, 6, &d, &d, &cellw, &cellh);
    else if (small_font)
        vst_height(vh, 4, &d, &d, &cellw, &cellh);
    else
        vst_height(vh, hchar > 8 ? 13 : 6, &d, &d, &cellw, &cellh);
    cw = cellw;
    ch = cellh;
    vst_alignment(vh, 0, 5, &d, &d);
    vst_color(vh, 1);
    vst_effects(vh, 0);
}

static int rect_clip(const GRECT *a, GRECT *b)
{
    short x1 = a->g_x > b->g_x ? a->g_x : b->g_x;
    short y1 = a->g_y > b->g_y ? a->g_y : b->g_y;
    short x2 = (a->g_x + a->g_w < b->g_x + b->g_w) ? a->g_x + a->g_w : b->g_x + b->g_w;
    short y2 = (a->g_y + a->g_h < b->g_y + b->g_h) ? a->g_y + a->g_h : b->g_y + b->g_h;
    b->g_x = x1;
    b->g_y = y1;
    b->g_w = x2 - x1;
    b->g_h = y2 - y1;
    return x2 > x1 && y2 > y1;
}

static void work_area(struct win *w, GRECT *g)
{
    wind_get(w->handle, WF_WORKXYWH, &g->g_x, &g->g_y, &g->g_w, &g->g_h);
}

static short top_handle(void)
{
    short top, d;
    wind_get(0, WF_TOP, &top, &d, &d, &d);
    return top;
}

/* our window on top, or NULL */
static struct win *top_one(void)
{
    struct win *w;
    short h = top_handle();

    for (w = wins; w && w->handle != h; w = w->next)
        ;
    return w;
}

/* the menu shows how opaque the window on top is */
static void tick_glass(void)
{
    struct win *w = top_one();
    short i;

    if (!w || w->opaque == opaque_tick)
        return;
    opaque_tick = w->opaque;
    for (i = 0; i < NGLASS; i++)
        menu_icheck(menu, I_GLASS0 + i, glass[i] == opaque_tick);
}

static short is_top(struct win *w)
{
    return top_handle() == w->handle;
}

/* ---- marked text ---- */

/* the line at a row of the window: it keeps its number when the text scrolls */
static long line_no(struct win *w, short r)
{
    return w->file ? w->first + r : w->t.lines + r - w->view;
}

static short marked(struct win *w)
{
    return w->sel_l0 != w->sel_l1 || w->sel_c0 != w->sel_c1;
}

/* the marked part of a line: from column a up to b, which does not belong to it */
static short marked_part(struct win *w, long l, short *a, short *b)
{
    long l0 = w->sel_l0, l1 = w->sel_l1;
    short c0 = w->sel_c0, c1 = w->sel_c1;

    if (l0 > l1 || (l0 == l1 && c0 > c1)) {
        l0 = w->sel_l1; l1 = w->sel_l0;
        c0 = w->sel_c1; c1 = w->sel_c0;
    }
    if (l < l0 || l > l1)
        return 0;
    *a = l == l0 ? c0 : 0;
    *b = l == l1 ? c1 : w->t.cols;
    return *b > *a;
}

static void draw_rows(struct win *w, const GRECT *work, const GRECT *clip,
                      short r0, short r1)
{
    short pxy[4], r, cols = w->t.cols;
    char line[MAX_COLS + 1];

    pxy[0] = clip->g_x;
    pxy[1] = clip->g_y;
    pxy[2] = clip->g_x + clip->g_w - 1;
    pxy[3] = clip->g_y + clip->g_h - 1;
    vs_clip(vh, 1, pxy);

    vswr_mode(vh, MD_REPLACE);
    vsf_interior(vh, FIS_SOLID);
    vsf_color(vh, 0);
    vr_recfl(vh, pxy);

    vswr_mode(vh, MD_TRANS);
    for (r = r0; r <= r1; r++) {
        short y = work->g_y + r * ch;
        short row = r - w->view;
        unsigned char *a;
        char *s;
        short n, c;

        if (y > clip->g_y + clip->g_h || y + ch < clip->g_y)
            continue;
        if (row < -w->t.hist)
            continue;
        s = term_line(&w->t, row, &a);
        for (n = cols; n > 0 && s[n - 1] == ' '; n--)
            ;
        if (n) {
            memcpy(line, s, n);
            line[n] = 0;
            v_gtext(vh, work->g_x, y, line);
        }
        /* inverse video: XOR a block over each inverse run */
        for (c = 0; c < cols; c++) {
            if (a[c] & 1) {
                short e = c;
                while (e < cols && (a[e] & 1))
                    e++;
                vswr_mode(vh, MD_XOR);
                vsf_color(vh, 1);
                pxy[0] = work->g_x + c * cw;
                pxy[1] = y;
                pxy[2] = work->g_x + e * cw - 1;
                pxy[3] = y + ch - 1;
                vr_recfl(vh, pxy);
                vswr_mode(vh, MD_TRANS);
                c = e;
            }
        }
        if (marked(w) && marked_part(w, line_no(w, r), &n, &c)) {
            vswr_mode(vh, MD_XOR);
            vsf_color(vh, 1);
            pxy[0] = work->g_x + n * cw;
            pxy[1] = y;
            pxy[2] = work->g_x + c * cw - 1;
            pxy[3] = y + ch - 1;
            vr_recfl(vh, pxy);
            vswr_mode(vh, MD_TRANS);
        }
    }
    /* cursor */
    if (w->view == 0 && w->t.curs_on && w->pid && is_top(w) &&
        w->t.cy >= r0 && w->t.cy <= r1) {
        vswr_mode(vh, MD_XOR);
        vsf_color(vh, 1);
        pxy[0] = work->g_x + w->t.cx * cw;
        pxy[1] = work->g_y + w->t.cy * ch;
        pxy[2] = pxy[0] + cw - 1;
        pxy[3] = pxy[1] + ch - 1;
        vr_recfl(vh, pxy);
    }
    vs_clip(vh, 0, pxy);
}

/* repaint 'area' (screen coordinates) of a window, rows r0..r1 */
static void redraw(struct win *w, GRECT *area, short r0, short r1)
{
    GRECT work, rect, a;

    work_area(w, &work);
    if (area) {
        a = *area;
        if (!rect_clip(&work, &a))
            return;
    } else {
        a = work;
        a.g_y = work.g_y + r0 * ch;
        a.g_h = (r1 - r0 + 1) * ch;
    }
    if (!rect_clip(&desk, &a))
        return;
    graf_mouse(M_OFF, NULL);
    wind_update(BEG_UPDATE);
    wind_get(w->handle, WF_FIRSTXYWH, &rect.g_x, &rect.g_y, &rect.g_w, &rect.g_h);
    while (rect.g_w && rect.g_h) {
        if (rect_clip(&a, &rect))
            draw_rows(w, &work, &rect, r0, r1);
        wind_get(w->handle, WF_NEXTXYWH, &rect.g_x, &rect.g_y, &rect.g_w, &rect.g_h);
    }
    wind_update(END_UPDATE);
    graf_mouse(M_ON, NULL);
}

/* the whole work area, including any strip past the last cell */
static void redraw_all(struct win *w)
{
    GRECT work;
    work_area(w, &work);
    redraw(w, &work, 0, w->t.rows - 1);
}

static void update_slider(struct win *w)
{
    if (w->file) {
        long more = w->nlines - w->t.rows;

        wind_set(w->handle, WF_VSLSIZE, more > 0 ? (short)max(1000L * w->t.rows / w->nlines, 1) : 1000, 0, 0, 0);
        wind_set(w->handle, WF_VSLIDE, more > 0 ? (short)(w->first * 1000 / more) : 0, 0, 0, 0);
        return;
    }
    {
    short total = w->t.hist + w->t.rows;
    short size = (short)(1000L * w->t.rows / total);
    short pos = w->t.hist ? (short)(1000L * (w->t.hist - w->view) / w->t.hist) : 1000;
    wind_set(w->handle, WF_VSLSIZE, size, 0, 0, 0);
    wind_set(w->handle, WF_VSLIDE, pos, 0, 0, 0);
    }
}

static void flush_term(struct win *w)
{
    struct term *t = &w->t;

    if (t->bell) {
        t->bell = 0;
        Bconout(2, 7);      /* captured too: fine, it is just a bell */
    }
    if (w->view && t->scrolled) {
        /* keep the scrolled-back view where it is */
        if (w->view < t->hist)
            w->view++;
        update_slider(w);
        redraw(w, NULL, 0, t->rows - 1);
    } else if (t->scrolled) {
        update_slider(w);
        redraw(w, NULL, 0, t->rows - 1);
    } else if (t->dirty_lo <= t->dirty_hi && w->view == 0) {
        redraw(w, NULL, t->dirty_lo, t->dirty_hi);
    }
    term_clean(t);
}

/* ------------------------------------------------------------------ */
/* windows                                                             */
/* ------------------------------------------------------------------ */

static struct win *find_win(short handle)
{
    struct win *w;
    for (w = wins; w; w = w->next)
        if (w->handle == handle)
            return w;
    return NULL;
}

/* ---- a text ---- */

/* one line of the text, as wide as the window: returns where the next one begins */
static long text_line(struct win *w, long at, char *out)
{
    short n = 0, cols = w->t.cols, blank_n = 0;
    long blank = 0;
    char c;

    while (at < w->size) {
        c = w->file[at];
        if (c == '\r' || c == '\n') {
            at++;
            if (c == '\r' && at < w->size && w->file[at] == '\n')
                at++;
            blank = 0;
            break;
        }
        if (n >= cols) {                /* too long: from the last blank on, if there is one */
            if (c == ' ') {
                while (at < w->size && w->file[at] == ' ')
                    at++;
                if (at < w->size && (w->file[at] == '\r' || w->file[at] == '\n'))
                    continue;
                break;
            }
            if (blank && blank_n > cols / 3) {
                at = blank;
                n = blank_n;
            }
            break;
        }
        at++;
        if (c == '\t') {
            do
                if (out)
                    out[n] = ' ';
            while (++n < cols && (n & 7));
        } else {
            if (out)
                out[n] = (c == '\0' || c == '\f' || c == '\033') ? ' ' : c;
            n++;
        }
        if (c == ' ' || c == '\t') {
            blank = at;
            blank_n = n;
        }
    }
    if (out)
        while (n < cols)
            out[n++] = ' ';
    return at;
}

/* where the lines begin: again when the window has another width */
static short text_lines(struct win *w)
{
    long at = 0, n = 0, room = 0, *more, was = w->nlines ? w->line[w->first] : 0;

    free(w->line);
    w->line = NULL;
    w->nlines = 0;
    do {
        if (n == room) {
            room += room / 2 + 500;
            more = realloc(w->line, room * sizeof(long));
            if (!more)
                break;                  /* then only so many */
            w->line = more;
        }
        w->line[n++] = at;
        at = text_line(w, at, NULL);
    } while (at < w->size);
    w->nlines = n;
    for (w->first = 0; w->first + 1 < n && w->line[w->first + 1] <= was; w->first++)
        ;
    return w->line != NULL;
}

/* puts the part that one sees into the terminal's lines */
static void text_show(struct win *w)
{
    unsigned char *a;
    char *s;
    short r;
    long last = max(w->nlines - w->t.rows, 0);

    if (w->first > last)
        w->first = last;
    if (w->first < 0)
        w->first = 0;
    for (r = 0; r < w->t.rows; r++) {
        s = term_line(&w->t, r, &a);
        memset(a, 0, w->t.cols);
        if (w->first + r < w->nlines)
            text_line(w, w->line[w->first + r], s);
        else
            memset(s, ' ', w->t.cols);
    }
}

static void text_go(struct win *w, long first)
{
    long was = w->first;

    w->first = first;
    text_show(w);
    if (w->first == was)
        return;
    update_slider(w);
    redraw(w, NULL, 0, w->t.rows - 1);
}

/* tell the program on the terminal how big it is now */
static void tell_size(struct win *w)
{
    struct wsize ws;
    if (w->console || w->in_w < 0)
        return;
    ws.ws_row = w->t.rows;
    ws.ws_col = w->t.cols;
    ws.ws_xpixel = w->t.cols * cw;
    ws.ws_ypixel = w->t.rows * ch;
    Fcntl(w->in_w, (long)&ws, TIOCSWINSZ);    /* SIGWINCH to its group */
}

/* window border size for a terminal of cols x rows, at most the desk */
static void outer_size(short cols, short rows, short *ww, short *hh)
{
    short x, y;
    wind_calc(WC_BORDER, KIND, 0, 0, cols * cw, rows * ch, &x, &y, ww, hh);
    if (*ww > desk.g_w) *ww = desk.g_w;
    if (*hh > desk.g_h) *hh = desk.g_h;
}

/* Make the terminal fit the window's work area.  With 'snap' the window
 * is then trimmed to a whole number of character cells. */
static void sync_size(struct win *w, short snap)
{
    GRECT g, c;
    short cols, rows;

    work_area(w, &g);
    cols = g.g_w / cw;
    rows = g.g_h / ch;
    if (cols < MIN_COLS) cols = MIN_COLS;
    if (rows < MIN_ROWS) rows = MIN_ROWS;
    if (cols > MAX_COLS) cols = MAX_COLS;
    if (rows > MAX_ROWS) rows = MAX_ROWS;
    if (cols != w->t.cols || rows != w->t.rows) {
        if (term_resize(&w->t, cols, rows) == 0) {
            w->sel_l0 = w->sel_l1 = w->sel_c0 = w->sel_c1 = 0;
            if (w->view > w->t.hist)
                w->view = w->t.hist;
            tell_size(w);
            if (w->file && text_lines(w))
                text_show(w);
        }
    }
    if (snap) {
        short ww, hh;
        wind_get(w->handle, WF_CURRXYWH, &c.g_x, &c.g_y, &c.g_w, &c.g_h);
        outer_size(w->t.cols, w->t.rows, &ww, &hh);
        if (ww != c.g_w || hh != c.g_h)
            wind_set(w->handle, WF_CURRXYWH, c.g_x, c.g_y, ww, hh);
    }
    update_slider(w);
    redraw_all(w);
}

static void top_win(struct win *w)
{
    wind_set(w->handle, WF_TOP, 0, 0, 0, 0);
    redraw_all(w);          /* the cursor is only drawn on the top window */
}

static struct win *open_win(const char *title)
{
    struct win *w = calloc(1, sizeof(*w));
    short x, y, ww, hh;
    static short stagger;

    if (!w)
        return NULL;
    if (term_init(&w->t, DEF_COLS, DEF_ROWS, SCROLLBACK) < 0) {
        free(w);
        return NULL;
    }
    w->in_w = w->out_r = -1;
    outer_size(DEF_COLS, DEF_ROWS, &ww, &hh);
    w->handle = wind_create(KIND, desk.g_x, desk.g_y, desk.g_w, desk.g_h);
    if (w->handle < 0) {
        term_free(&w->t);
        free(w);
        form_alert(1, "[1][SprWin: no more windows.|Close one and try again.][ OK ]");
        return NULL;
    }
    strncpy(w->title, title, sizeof(w->title) - 1);
    wind_set_str(w->handle, WF_NAME, w->title);
    w->opaque = opaque;
    set_glass(w);
    x = desk.g_x + stagger * wchar * 2;
    y = desk.g_y + stagger * hchar;
    if (x + ww > desk.g_x + desk.g_w) x = desk.g_x;
    if (y + hh > desk.g_y + desk.g_h) y = desk.g_y;
    stagger = (stagger + 1) % 8;
    wind_open(w->handle, x, y, ww, hh);
    w->next = wins;
    wins = w;
    /* on a small screen the window is cut to the desk: fewer cells */
    sync_size(w, 0);
    update_win_menu();
    return w;
}

static void close_win(struct win *w)
{
    struct win **pp;

    if (w->pid > 0) {
        Pkill(-w->pid, SIGHUP);
        Pkill(w->pid, SIGHUP);
    }
    /* closing the terminal also sends SIGHUP to its foreground job */
    if (w->in_w >= 0 && w->in_w != w->out_r)
        Fclose(w->in_w);
    if (w->out_r >= 0)
        Fclose(w->out_r);
    if (w->console) {
        Dcntl(SPR_CONCAP, "U:\\DEV\\CON", -1L);
        capwin = NULL;
        menu_icheck(menu, I_CAPTURE, 0);
    }
    wind_close(w->handle);
    wind_delete(w->handle);
    for (pp = &wins; *pp; pp = &(*pp)->next)
        if (*pp == w) {
            *pp = w->next;
            break;
        }
    term_free(&w->t);
    free(w->file);
    free(w->line);
    free(w->paste);
    free(w);
    update_win_menu();
    if (only_text && !wins)
        quit = 1;
}

/* does the name that ends there have the extension of a program? */
static void pump_paste(struct win *w);

static short is_program(const char *name, const char *end)
{
    static const char *const ext[] = { ".TOS", ".TTP", ".PRG", ".APP", ".GTP", ".ACC", ".ACX", ".PRX" };
    short i;

    if (end - name < 5)
        return 0;
    for (i = 0; i < (short)(sizeof(ext) / sizeof(ext[0])); i++)
        if (!strncasecmp(end - 4, ext[i], 4))
            return 1;
    return 0;
}

/* Is all of it the name of a text, or of anything else that isn't a program?  One with
 * arguments may look like an existing file, too: TOS cuts the name. */
static short is_text(const char *name)
{
    const char *dot = strrchr(name, '.'), *back = strrchr(name, '\\'), *p;
    long mode;

    for (p = name; (p = strchr(p, ' ')) != NULL; p++)
        if (is_program(name, p))
            return 0;
    if (is_program(name, name + strlen(name)) || !dot || (back && back > dot))
        return 0;                       /* without an extension: a script, perhaps */
    mode = Fattrib(name, 0, 0);
    return mode >= 0 && !(mode & 0x18);
}

static void open_text(const char *name)
{
    const char *back = strrchr(name, '\\');
    struct win *w;
    char *all;
    long fd = Fopen(name, 0), n;

    if (fd < 0) {
        form_alert(1, "[1][SprWin cannot open that file.][ OK ]");
        return;
    }
    n = Fseek(0L, (short)fd, 2);
    Fseek(0L, (short)fd, 0);
    all = malloc(n > 0 ? n : 1);
    if (all)
        n = Fread((short)fd, n, all);
    Fclose((short)fd);
    if (!all || n < 0) {
        free(all);
        form_alert(1, "[1][There is not enough memory|for this text.][ OK ]");
        return;
    }
    w = open_win(back ? back + 1 : name);
    if (!w) {
        free(all);
        return;
    }
    w->t.curs_on = 0;
    w->file = all;
    w->size = n;
    if (!text_lines(w)) {
        close_win(w);
        return;
    }
    text_show(w);
    update_slider(w);
    redraw_all(w);
}

/* bring the next of our windows to the top (oldest after newest) */
static void cycle_windows(void)
{
    struct win *top = find_win(top_handle()), *w;

    if (!wins)
        return;
    if (!top) {
        w = wins;
    } else {
        /* the list is newest first; the one before 'top' is newer */
        struct win *prev = NULL;
        for (w = wins; w && w != top; w = w->next)
            prev = w;
        if (prev) {
            w = prev;
        } else {
            for (w = wins; w->next; w = w->next)
                ;               /* top was the newest: wrap to the oldest */
        }
    }
    if (w != top)
        top_win(w);
}

static void full_window(struct win *w)
{
    GRECT c;
    wind_get(w->handle, WF_CURRXYWH, &c.g_x, &c.g_y, &c.g_w, &c.g_h);
    if (w->full) {
        wind_set(w->handle, WF_CURRXYWH, w->prev.g_x, w->prev.g_y,
                 w->prev.g_w, w->prev.g_h);
        w->full = 0;
    } else {
        w->prev = c;
        wind_set(w->handle, WF_CURRXYWH, desk.g_x, desk.g_y, desk.g_w, desk.g_h);
        w->full = 1;
    }
    sync_size(w, 0);
}

static void size_window(struct win *w, short x, short y, short ww, short hh)
{
    short mw, mh;
    outer_size(MIN_COLS, MIN_ROWS, &mw, &mh);
    if (ww < mw) ww = mw;
    if (hh < mh) hh = mh;
    w->full = 0;
    wind_set(w->handle, WF_CURRXYWH, x, y, ww, hh);
    sync_size(w, 1);
}

/* ------------------------------------------------------------------ */
/* running programs                                                    */
/* ------------------------------------------------------------------ */

static void say(struct win *w, const char *s)
{
    term_write(&w->t, s, (long)strlen(s));
    flush_term(w);
}

static short noinherit(short h)
{
    Fcntl(h, FD_CLOEXEC_FLAG, F_SETFD_CMD);
    return h;
}

static void set_dir(const char *d)
{
    if (d[0] && d[1] == ':') {
        Dsetdrv((d[0] & 0x5f) - 'A');
        Dsetpath(d[2] ? d + 2 : "\\");
    } else {
        Dsetpath(d[0] ? d : "\\");
    }
}

/* Run 'path' with 'args' in a new window.  It starts in 'cwd', or in its
 * own folder (as from the desktop) when cwd is NULL. */
static void run_program(const char *path, const char *args, const char *cwd)
{
    static short seq;
    char tname[40];
    short srv = -1, cl;
    short s0, s1, s2, sct;
    char cmd[128], olddir[256], dir[256], *slash;
    const char *name;
    short olddrv, tries;
    long pid, l, pg;
    struct win *w;
    char title[100];

    /* a pseudo terminal of our own: we hold the server end */
    for (tries = 0; tries < 50 && srv < 0; tries++) {
        long r;
        sprintf(tname, "U:\\PIPE\\SPRWIN%d", seq++ % 100);
        r = Fcreate(tname, FA_TTY);
        if (r >= 0)
            srv = (short)r;
    }
    if (srv < 0) {
        form_alert(1, "[1][SprWin: cannot create a|terminal in U:\\PIPE.|Is SpriNT running?][ OK ]");
        return;
    }
    noinherit(srv);
    l = Fopen(tname, 2);                    /* the program's end */
    if (l < 0) {
        Fclose(srv);
        form_alert(1, "[1][SprWin: cannot open the terminal][ OK ]");
        return;
    }
    cl = (short)l;

    l = args ? (long)strlen(args) : 0;
    if (l > 125)
        l = 125;
    memset(cmd, 0, sizeof(cmd));
    cmd[0] = (char)l;
    if (l)
        memcpy(cmd + 1, args, l);

    slash = strrchr(path, '\\');
    if (!slash)
        slash = strrchr(path, ':');
    name = slash ? slash + 1 : path;

    /* the window first, so the program starts knowing its size */
    sprintf(title, " %.40s%s%.50s ", name, l ? " " : "", l ? args : "");
    w = open_win(title);
    if (!w) {
        Fclose(cl);
        Fclose(srv);
        return;
    }
    w->in_w = srv;
    w->out_r = srv;
    {
        struct wsize ws;
        ws.ws_row = w->t.rows;
        ws.ws_col = w->t.cols;
        ws.ws_xpixel = w->t.cols * cw;
        ws.ws_ypixel = w->t.rows * ch;
        Fcntl(cl, (long)&ws, TIOCSWINSZ);
    }

    olddrv = Dgetdrv();
    Dgetpath(olddir, 0);
    if (cwd && cwd[0]) {
        set_dir(cwd);
    } else if (slash) {
        short n = (short)(slash - path);
        if (n > (short)sizeof(dir) - 1)
            n = sizeof(dir) - 1;
        memcpy(dir, path, n);
        dir[n] = 0;
        if (*slash == ':') {            /* "C:PROG.TTP" */
            dir[n] = ':';
            dir[n + 1] = 0;
        }
        set_dir(dir);
    }

    /* handles 0, 1, 2 and the controlling terminal (-1) for the child */
    s0 = noinherit((short)Fdup(0));
    s1 = noinherit((short)Fdup(1));
    s2 = noinherit((short)Fdup(2));
    sct = noinherit((short)Fdup(-1));
    Fforce(0, cl);
    Fforce(1, cl);
    Fforce(2, cl);
    Fforce(-1, cl);
    pid = Pexec(100, (char *)path, cmd, NULL);
    Fforce(0, s0);
    Fforce(1, s1);
    Fforce(2, s2);
    Fforce(-1, sct);
    Fclose(s0);
    Fclose(s1);
    Fclose(s2);
    Fclose(sct);
    Dsetdrv(olddrv);
    Dsetpath(olddir[0] ? olddir : "\\");

    if (pid < 0) {
        char msg[120];
        Fclose(cl);
        close_win(w);
        sprintf(msg, "[1][SprWin: cannot run|%.30s|(error %ld)][ OK ]", name, pid);
        form_alert(1, msg);
        return;
    }
    /* its own process group, in the foreground of its terminal */
    Psetpgrp((short)pid, (short)pid);
    pg = pid;
    Fcntl(cl, (long)&pg, TIOCSPGRP);
    Fclose(cl);
    w->pid = (short)pid;
}

static void ask_and_run(short with_args)
{
    static char path[256], name[64];
    char full[320], args[128];
    short button;

    if (!path[0]) {
        path[0] = (char)('A' + Dgetdrv());
        path[1] = ':';
        Dgetpath(path + 2, 0);
        strcat(path, "\\*.T*");
    }
    if (!fsel_exinput(path, name, &button, "Run which TOS program?") || !button)
        return;
    strcpy(full, path);
    {
        char *s = strrchr(full, '\\');
        if (s)
            s[1] = 0;
    }
    strcat(full, name);
    args[0] = 0;
    if (with_args) {
        /* a small dialog built in code: one editable line */
        static char txt[61], tmpl[61], valid[61];
        static TEDINFO ted;
        static OBJECT dlg[5];
        short x, y, wd, ht, exit_obj;

        memset(txt, 0, sizeof(txt));
        memset(tmpl, '_', 60);
        tmpl[60] = 0;
        memset(valid, 'X', 60);
        valid[60] = 0;
        memset(&ted, 0, sizeof(ted));
        ted.te_ptext = txt;
        ted.te_ptmplt = tmpl;
        ted.te_pvalid = valid;
        ted.te_font = 3;
        ted.te_just = 0;
        ted.te_color = 0x1180;
        ted.te_thickness = 0;
        ted.te_txtlen = 61;
        ted.te_tmplen = 61;

        memset(dlg, 0, sizeof(dlg));
        dlg[0].ob_next = -1; dlg[0].ob_head = 1; dlg[0].ob_tail = 4;
        dlg[0].ob_type = G_BOX; dlg[0].ob_spec.index = 0x00021100L;
        dlg[0].ob_state = OS_OUTLINED;
        dlg[0].ob_width = 64; dlg[0].ob_height = 7;
        dlg[1].ob_next = 2; dlg[1].ob_head = dlg[1].ob_tail = -1;
        dlg[1].ob_type = G_STRING; dlg[1].ob_spec.free_string = "Arguments:";
        dlg[1].ob_x = 2; dlg[1].ob_y = 1; dlg[1].ob_width = 10; dlg[1].ob_height = 1;
        dlg[2].ob_next = 3; dlg[2].ob_head = dlg[2].ob_tail = -1;
        dlg[2].ob_type = G_FTEXT; dlg[2].ob_flags = OF_EDITABLE;
        dlg[2].ob_spec.tedinfo = &ted;
        dlg[2].ob_x = 2; dlg[2].ob_y = 3; dlg[2].ob_width = 60; dlg[2].ob_height = 1;
        dlg[3].ob_next = 4; dlg[3].ob_head = dlg[3].ob_tail = -1;
        dlg[3].ob_type = G_BUTTON; dlg[3].ob_spec.free_string = "Run";
        dlg[3].ob_flags = OF_SELECTABLE | OF_DEFAULT | OF_EXIT;
        dlg[3].ob_x = 40; dlg[3].ob_y = 5; dlg[3].ob_width = 9; dlg[3].ob_height = 1;
        dlg[4].ob_next = 0; dlg[4].ob_head = dlg[4].ob_tail = -1;
        dlg[4].ob_type = G_BUTTON; dlg[4].ob_spec.free_string = "Cancel";
        dlg[4].ob_flags = OF_SELECTABLE | OF_EXIT | OF_LASTOB;
        dlg[4].ob_x = 52; dlg[4].ob_y = 5; dlg[4].ob_width = 9; dlg[4].ob_height = 1;
        for (x = 0; x < 5; x++)
            rsrc_obfix(dlg, x);

        form_center(dlg, &x, &y, &wd, &ht);
        wind_update(BEG_UPDATE);
        form_dial(FMD_START, 0, 0, 0, 0, x, y, wd, ht);
        objc_draw(dlg, 0, 8, x, y, wd, ht);
        exit_obj = form_do(dlg, 2) & 0x7fff;
        form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, wd, ht);
        wind_update(END_UPDATE);
        dlg[exit_obj].ob_state &= ~OS_SELECTED;
        if (exit_obj != 3)
            return;
        strncpy(args, txt, sizeof(args) - 1);
        args[sizeof(args) - 1] = 0;
    }
    run_program(full, args, NULL);
}

static void toggle_capture(void)
{
    short p[2];
    long r;

    if (capwin) {
        close_win(capwin);
        return;
    }
    if (Fpipe(p) < 0) {
        form_alert(1, "[1][SprWin: Fpipe failed][ OK ]");
        return;
    }
    r = Dcntl(SPR_CONCAP, "U:\\DEV\\CON", (long)p[1]);
    Fclose(p[1]);             /* the kernel keeps its own reference */
    if (r < 0) {
        Fclose(p[0]);
        form_alert(1, "[1][Console capture needs|the SpriNT kernel.][ OK ]");
        return;
    }
    noinherit(p[0]);
    capwin = open_win(" Console ");
    if (!capwin) {
        Dcntl(SPR_CONCAP, "U:\\DEV\\CON", -1L);
        Fclose(p[0]);
        return;
    }
    capwin->console = 1;
    capwin->out_r = p[0];
    capwin->t.curs_on = 0;
    menu_icheck(menu, I_CAPTURE, 1);
}

/* ------------------------------------------------------------------ */
/* U:\PIPE\TOSRUN: TOS programs launched from the desktop               */
/* ------------------------------------------------------------------ */

static short tosrun_fd = -1;
static char tosrun_buf[512];
static short tosrun_len;

static short is_dir(const char *p)
{
    long a = Fattrib(p, 0, 0);
    return a >= 0 && (a & 0x10);
}

/* "program args" or "folder program args" (the MultiTOS AES form) */
static void tosrun_command(char *s)
{
    char *tok, *rest, *dir = NULL;
    char full[300];
    short l;

    while (*s == ' ' || *s == '\t')
        s++;
    for (l = (short)strlen(s); l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t'); l--)
        s[l - 1] = 0;
    if (!*s)
        return;

    if ((*s == '"' || *s == '\'') && l > 1 && s[l - 1] == *s) {        /* a name with blanks */
        s[l - 1] = 0;
        s++;
    }
    if (is_text(s)) {
        open_text(s);
        return;
    }
    only_text = 0;
    tok = s;
    for (rest = s; *rest && *rest != ' '; rest++)
        ;
    if (*rest)
        *rest++ = 0;
    while (*rest == ' ')
        rest++;

    l = (short)strlen(tok);
    if (*rest && (tok[l - 1] == '\\' || tok[l - 1] == ':' || is_dir(tok))) {
        dir = tok;
        tok = rest;
        for (rest = tok; *rest && *rest != ' '; rest++)
            ;
        if (*rest)
            *rest++ = 0;
        while (*rest == ' ')
            rest++;
    }
    if (dir && !strchr(tok, '\\') && !strchr(tok, ':')) {
        l = (short)strlen(dir);
        sprintf(full, "%.200s%s%.90s", dir,
                (l && dir[l - 1] != '\\' && dir[l - 1] != ':') ? "\\" : "", tok);
    } else {
        strncpy(full, tok, sizeof(full) - 1);
        full[sizeof(full) - 1] = 0;
    }
    if (dir) {
        /* "C:\FOLDER\" is a folder for Dsetpath too, without the slash */
        l = (short)strlen(dir);
        if (l > 3 && dir[l - 1] == '\\')
            dir[l - 1] = 0;
    }
    run_program(full, rest, dir);
}

static void tosrun_open(void)
{
    long r = Fcreate(TOSRUN, 0);
    if (r >= 0)
        tosrun_fd = noinherit((short)r);
}

/* A writer sends one command per open, with or without a newline, so a
 * command ends at a newline (or NUL), or when nothing more has come. */
static void tosrun_poll(void)
{
    short got = 0, i, start;
    long n;

    if (tosrun_fd < 0)
        return;
    while ((n = Finstat(tosrun_fd)) > 0) {
        long room = (long)sizeof(tosrun_buf) - 1 - tosrun_len;
        if (room <= 0)
            break;
        if (n > room)
            n = room;
        n = Fread(tosrun_fd, n, tosrun_buf + tosrun_len);
        if (n <= 0)
            break;
        tosrun_len += (short)n;
        got = 1;
    }
    for (i = start = 0; i < tosrun_len; i++) {
        char c = tosrun_buf[i];
        if (c == '\n' || c == '\r' || c == 0) {
            tosrun_buf[i] = 0;
            if (i > start)
                tosrun_command(tosrun_buf + start);
            start = i + 1;
        }
    }
    if (start) {
        memmove(tosrun_buf, tosrun_buf + start, tosrun_len - start);
        tosrun_len -= start;
    }
    if (tosrun_len && (!got || tosrun_len >= (short)sizeof(tosrun_buf) - 1)) {
        tosrun_buf[tosrun_len] = 0;
        tosrun_len = 0;
        tosrun_command(tosrun_buf);
    }
}

/* ------------------------------------------------------------------ */
/* output                                                              */
/* ------------------------------------------------------------------ */

static short got_output;     /* poll_output read something */

/* read whatever the programs have written; notice programs that exit */
static void poll_output(void)
{
    struct win *w, *next;
    char buf[1024];

    for (w = wins; w; w = next) {
        long n;
        next = w->next;
        pump_paste(w);
        if (w->out_r >= 0) {
            short loops = 8;          /* don't starve the GUI */
            while (loops-- > 0 && (n = Finstat(w->out_r)) > 0) {
                if (n > (long)sizeof(buf))
                    n = sizeof(buf);
                n = Fread(w->out_r, n, buf);
                if (n <= 0)
                    break;
                term_write(&w->t, buf, n);
                got_output = 1;
            }
            flush_term(w);
        }
        if (w->pid > 0) {
            long r = Pwaitpid(w->pid, 1, NULL);
            if (r > 0) {
                char msg[64];
                short code = (short)(r & 0xffff);
                /* drain what is left */
                while ((n = Finstat(w->out_r)) > 0 &&
                       (n = Fread(w->out_r, n > 1024 ? 1024 : n, buf)) > 0)
                    term_write(&w->t, buf, n);
                if ((code & 0xff) == 0 && (code >> 8))
                    sprintf(msg, "\r\n\033p[killed by signal %d]\033q\r\n", code >> 8);
                else
                    sprintf(msg, "\r\n\033p[exited with code %d]\033q\r\n", code);
                w->pid = 0;
                say(w, msg);
                strcat(w->title, "(done) ");
                wind_set_str(w->handle, WF_NAME, w->title);
                update_win_menu();
                if (w->in_w >= 0) {
                    if (w->in_w != w->out_r)
                        Fclose(w->in_w);
                    w->in_w = -1;       /* no more keys to send */
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* the clipboard                                                       */
/* ------------------------------------------------------------------ */

static void unmark(struct win *w)
{
    if (!marked(w))
        return;
    w->sel_l1 = w->sel_l0;
    w->sel_c1 = w->sel_c0;
    redraw(w, NULL, 0, w->t.rows - 1);
}

/* 'name' in the clipboard's folder; there may be none yet */
static void scrap(char *path, const char *name)
{
    char *b;

    path[0] = 0;
    scrp_read(path);
    if (!path[0]) {
        sprintf(path, "%c:\\CLIPBRD", 'A' + (short)Supexec(boot_drive));
        Dcreate(path);
        scrp_write(path);
    }
    b = strrchr(path, '\\');
    if (b && strchr(b, '.'))            /* some leave a file's name there */
        b[1] = 0;
    if (path[0] && path[strlen(path) - 1] != '\\')
        strcat(path, "\\");
    strcat(path, name);
}

static void copy_marked(struct win *w)
{
    char path[300], line[MAX_COLS + 3];
    long l, l1, fd;
    short a, b, n;
    _DTA dta, *old;

    if (!w || !marked(w))
        return;
    graf_mouse(BUSYBEE, NULL);
    /* what is there in other formats is not this text */
    old = Fgetdta();
    Fsetdta(&dta);
    scrap(path, "SCRAP.*");
    while (Fsfirst(path, 0) == 0) {
        scrap(path, dta.dta_name);
        if (Fdelete(path) != 0)
            break;
        scrap(path, "SCRAP.*");
    }
    Fsetdta(old);
    scrap(path, "SCRAP.TXT");
    fd = Fcreate(path, 0);
    if (fd < 0) {                       /* the AES has a name for the folder, but nobody made it */
        scrap(path, "");
        path[strlen(path) - 1] = 0;
        Dcreate(path);
        scrap(path, "SCRAP.TXT");
        fd = Fcreate(path, 0);
    }
    l = w->sel_l0 < w->sel_l1 ? w->sel_l0 : w->sel_l1;
    l1 = w->sel_l0 < w->sel_l1 ? w->sel_l1 : w->sel_l0;
    if (!w->file && l < w->t.lines - w->t.hist)
        l = w->t.lines - w->t.hist;     /* the rest is gone */
    for (; fd >= 0 && l <= l1; l++) {
        short whole = 1;                /* the line ends here in the text, too */

        n = 0;
        if (marked_part(w, l, &a, &b)) {
            if (w->file) {
                long next;

                if (l >= w->nlines)
                    break;
                next = text_line(w, w->line[l], line);
                whole = next >= w->size || w->file[next - 1] == '\n' || w->file[next - 1] == '\r';
                memmove(line, line + a, n = b - a);
                while (n && line[n - 1] == ' ')
                    n--;
                if (!whole && w->file[next - 1] == ' ' && l < l1)
                    line[n++] = ' ';
            } else {
                unsigned char *attr;

                memcpy(line, term_line(&w->t, (short)(l - w->t.lines), &attr) + a, n = b - a);
                while (n && line[n - 1] == ' ')
                    n--;
            }
        }
        if (l < l1 && whole) {
            line[n++] = '\r';
            line[n++] = '\n';
        }
        if (n && Fwrite((short)fd, (long)n, line) != n) {
            Fclose((short)fd);
            fd = -1;
        }
    }
    graf_mouse(ARROW, NULL);
    if (fd < 0)
        form_alert(1, "[1][The text could not be|written to the clipboard.][ OK ]");
    else
        Fclose((short)fd);
    unmark(w);
}

static void paste_text(struct win *w)
{
    char path[300], *p;
    long fd, n, i, j;

    if (!w || w->in_w < 0 || w->pid <= 0)
        return;
    scrap(path, "SCRAP.TXT");
    fd = Fopen(path, 0);
    if (fd < 0)
        return;
    n = Fseek(0L, (short)fd, 2);
    Fseek(0L, (short)fd, 0);
    p = n > 0 ? malloc(n) : NULL;
    n = p ? Fread((short)fd, n, p) : 0;
    Fclose((short)fd);
    for (i = j = 0; i < n; i++)         /* the end of a line is Return */
        if (p[i] == '\n') {
            if (!i || p[i - 1] != '\r')
                p[j++] = '\r';
        } else if (p[i] != 0x1a && p[i])
            p[j++] = p[i];
    free(w->paste);
    w->paste = p;
    w->paste_n = j;
    w->paste_at = 0;
}

/* as much of it as the terminal takes now */
static void pump_paste(struct win *w)
{
    long n, room;

    if (!w->paste)
        return;
    n = w->paste_n - w->paste_at;
    if (w->in_w >= 0 && w->pid > 0 && n > 0) {
        room = Foutstat(w->in_w);
        if (room > 128)
            room = 128;
        if (n > room)
            n = room;
        if (n > 0) {
            n = Fwrite(w->in_w, n, w->paste + w->paste_at);
            if (n > 0)
                w->paste_at += n;
        }
        got_output = 1;                 /* come back soon */
        if (n >= 0 && w->paste_at < w->paste_n)
            return;
    }
    free(w->paste);
    w->paste = NULL;
}

static void scroll_view(struct win *w, short delta);

/* the button went down at x, y: mark text as long as it stays down */
static void mark(short x, short y, short clicks)
{
    struct win *w = find_win(wind_find(x, y));
    GRECT g;
    short b, k, c, r;
    long l;

    if (!w)
        return;
    work_area(w, &g);
    if (x < g.g_x || y < g.g_y || x >= g.g_x + g.g_w || y >= g.g_y + g.g_h)
        return;
    unmark(w);
    r = (y - g.g_y) / ch;
    if (r >= w->t.rows)
        r = w->t.rows - 1;
    if (clicks > 1) {                   /* a word */
        unsigned char *a;
        char *s;

        if (!w->file && r - w->view < -w->t.hist)
            return;
        s = term_line(&w->t, w->file ? r : r - w->view, &a);
        c = (x - g.g_x) / cw;
        if (c >= w->t.cols || s[c] == ' ')
            return;
        for (b = c; b > 0 && s[b - 1] != ' '; b--)
            ;
        while (c < w->t.cols && s[c] != ' ')
            c++;
        w->sel_l0 = w->sel_l1 = line_no(w, r);
        w->sel_c0 = b;
        w->sel_c1 = c;
        redraw(w, NULL, r, r);
        do {
            evnt_timer(20);
            graf_mkstate(&x, &y, &b, &k);
        } while (b & 1);
        return;
    }
    c = (x - g.g_x + cw / 2) / cw;
    if (c > w->t.cols)
        c = w->t.cols;
    w->sel_l0 = w->sel_l1 = line_no(w, r);
    w->sel_c0 = w->sel_c1 = c;
    wind_update(BEG_MCTRL);
    for (;;) {
        graf_mkstate(&x, &y, &b, &k);
        if (!(b & 1))
            break;
        if (y < g.g_y)
            scroll_view(w, 1);
        else if (y >= g.g_y + w->t.rows * ch)
            scroll_view(w, -1);
        r = y < g.g_y ? 0 : (y - g.g_y) / ch;
        if (r >= w->t.rows)
            r = w->t.rows - 1;
        c = x < g.g_x ? 0 : (x - g.g_x + cw / 2) / cw;
        if (c > w->t.cols)
            c = w->t.cols;
        l = line_no(w, r);
        if (l != w->sel_l1 || c != w->sel_c1) {
            short r0 = (short)(w->sel_l1 - line_no(w, 0)), r1 = r;

            w->sel_l1 = l;
            w->sel_c1 = c;
            if (r0 > r1) {
                r1 = r0;
                r0 = r;
            }
            redraw(w, NULL, r0 < 0 ? 0 : r0, r1 >= w->t.rows ? w->t.rows - 1 : r1);
        }
        evnt_timer(20);
    }
    wind_update(END_MCTRL);
}

/* ------------------------------------------------------------------ */
/* input                                                               */
/* ------------------------------------------------------------------ */

static void send_keys(struct win *w, const char *s, long n)
{
    if (w->in_w >= 0 && w->pid > 0)
        Fwrite(w->in_w, n, s);
}

static void key_to_window(struct win *w, short key, short kstate)
{
    unsigned char ascii = (unsigned char)(key & 0xff);
    short scan = (key >> 8) & 0xff;

    /* Control with C and Shift (or marked text), and with V and Shift */
    if (ascii == 3 && ((kstate & 3) || marked(w))) {
        copy_marked(w);
        return;
    }
    if (ascii == 22 && (kstate & 3)) {
        paste_text(w);
        return;
    }
    if (w->file) {
        switch (ascii) {
        case ' ': text_go(w, w->first + w->t.rows - 1); return;
        case 'b': case 'B': text_go(w, w->first - w->t.rows + 1); return;
        case 'g': text_go(w, 0); return;
        case 'G': text_go(w, w->nlines); return;
        case 13: case 'j': text_go(w, w->first + 1); return;
        case 'k': text_go(w, w->first - 1); return;
        case 27: case 'q': case 'Q': close_win(w); return;
        }
        switch (scan) {
        case 0x48: text_go(w, w->first - (kstate & 3 ? w->t.rows - 1 : 1)); break;
        case 0x50: text_go(w, w->first + (kstate & 3 ? w->t.rows - 1 : 1)); break;
        case 0x49: text_go(w, w->first - w->t.rows + 1); break;     /* Page Up, Page Down, End */
        case 0x51: text_go(w, w->first + w->t.rows - 1); break;
        case 0x4f: text_go(w, w->nlines); break;
        case 0x47: text_go(w, kstate & 3 ? w->nlines : 0); break;
        }
        return;
    }
    if (w->console)
        return;
    if (w->view) {                         /* typing returns to live */
        w->view = 0;
        update_slider(w);
        redraw(w, NULL, 0, w->t.rows - 1);
    }
    /* ^C, ^\, ^Z: the terminal turns them into signals */
    if (ascii) {
        char c = (char)ascii;
        send_keys(w, &c, 1);
        return;
    }
    switch (scan) {
    case 0x48: send_keys(w, "\033A", 2); break;
    case 0x50: send_keys(w, "\033B", 2); break;
    case 0x4d: send_keys(w, "\033C", 2); break;
    case 0x4b: send_keys(w, "\033D", 2); break;
    case 0x47: send_keys(w, "\033H", 2); break;
    default: break;
    }
}

static void scroll_view(struct win *w, short delta)
{
    short v;

    if (w->file) {
        text_go(w, w->first - delta);
        return;
    }
    v = w->view + delta;
    if (v < 0) v = 0;
    if (v > w->t.hist) v = w->t.hist;
    if (v == w->view)
        return;
    w->view = v;
    update_slider(w);
    redraw(w, NULL, 0, w->t.rows - 1);
}

static void close_top(void)
{
    struct win *w = find_win(top_handle());
    if (w)
        close_win(w);
}

static short running_count(void)
{
    struct win *w;
    short n = 0;
    for (w = wins; w; w = w->next)
        if (w->pid > 0)
            n++;
    return n;
}

static void ask_quit(void)
{
    short n = running_count();
    char msg[120];
    if (n) {
        sprintf(msg, "[2][%d program%s still running.|Quitting stops %s.][ Quit |Cancel]",
                n, n > 1 ? "s are" : " is", n > 1 ? "them" : "it");
        if (form_alert(2, msg) != 1)
            return;
    }
    quit = 1;
}

static void menu_item(short title, short item)
{
    switch (item) {
    case I_ABOUT:
        form_alert(1, "[1][SprWin " VERSION " for SpriNT|"
                      "TOS programs in GEM windows.|"
                      "(C) 2026 Francis C Bullen|GNU GPL v2 or later][ OK ]");
        break;
    case I_RUN:     ask_and_run(0); break;
    case I_RUNARGS: ask_and_run(1); break;
    case I_COPY:    copy_marked(top_one()); break;
    case I_PASTE:   paste_text(top_one()); break;
    case I_CLOSE:   close_top(); break;
    case I_QUIT:    ask_quit(); break;
    case I_CYCLE:   cycle_windows(); break;
    case I_CAPTURE: toggle_capture(); break;
    case I_SMALL: {
        struct win *w;
        small_font = !small_font;
        menu_icheck(menu, I_SMALL, small_font);
        settings(1);
        set_font();
        /* keep each window's rows and columns: the window changes size */
        for (w = wins; w; w = w->next) {
            GRECT c;
            short ww, hh;
            wind_get(w->handle, WF_CURRXYWH, &c.g_x, &c.g_y, &c.g_w, &c.g_h);
            outer_size(w->t.cols, w->t.rows, &ww, &hh);
            w->full = 0;
            wind_set(w->handle, WF_CURRXYWH, c.g_x, c.g_y, ww, hh);
            sync_size(w, 0);
        }
        break;
    }
    default:
        if (item >= I_GLASS0 && item < I_GLASS0 + NGLASS) {
            /* for the window on top, and for those that come */
            struct win *w = top_one();

            opaque = glass[item - I_GLASS0];
            if (w)
            {
                w->opaque = opaque;
                set_glass(w);
            }
            tick_glass();
            settings(1);
        }
        if (item >= I_SLOT0 && item < I_SLOT0 + NSLOTS) {
            struct win *w = slot_win[item - I_SLOT0];
            short ok = 0;
            struct win *x;
            for (x = wins; x; x = x->next)
                if (x == w)
                    ok = 1;
            if (ok)
                top_win(w);
        }
        break;
    }
    only_text = 0;
    menu_tnormal(menu, title, 1);
}

static void message(short *msg)
{
    struct win *w = find_win(msg[3]);
    GRECT g;

    switch (msg[0]) {
    case MN_SELECTED:
        menu_item(msg[3], msg[4]);
        break;
    case WM_REDRAW:
        if (w) {
            g.g_x = msg[4]; g.g_y = msg[5]; g.g_w = msg[6]; g.g_h = msg[7];
            redraw(w, &g, 0, w->t.rows - 1);
        }
        break;
    case WM_TOPPED:
        if (w)
            top_win(w);
        break;
    case WM_CLOSED:
        if (w)
            close_win(w);
        break;
    case WM_MOVED:
        wind_set(msg[3], WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
        if (w)
            w->full = 0;
        break;
    case WM_SIZED:
        if (w)
            size_window(w, msg[4], msg[5], msg[6], msg[7]);
        break;
    case WM_FULLED:
        if (w)
            full_window(w);
        break;
    case WM_ARROWED:
        if (w) {
            switch (msg[4]) {
            case WA_UPPAGE: scroll_view(w, w->t.rows); break;
            case WA_DNPAGE: scroll_view(w, -w->t.rows); break;
            case WA_UPLINE: scroll_view(w, 1); break;
            case WA_DNLINE: scroll_view(w, -1); break;
            }
        }
        break;
    case THEME_CHANGED:                 /* how solid the windows shall be, perhaps */
        for (w = wins; w; w = w->next)
            if (!w->opaque)
                set_glass(w);
        break;
    case WM_VSLID:
        if (w && w->file) {
            text_go(w, ((w->nlines - w->t.rows) * msg[4] + 500) / 1000);
            break;
        }
        if (w && w->t.hist) {
            short v = w->t.hist - (short)((long)msg[4] * w->t.hist / 1000);
            scroll_view(w, v - w->view);
        }
        break;
    case AP_TERM:
        quit = 1;
        break;
    }
}

/* the command line SprWin itself was started with, as one string */
static void join_args(int argc, char **argv, char *out, short size)
{
    short i, l = 0;
    out[0] = 0;
    for (i = 1; i < argc; i++) {
        short n = (short)strlen(argv[i]);
        if (l + n + 2 > size)
            break;
        if (l)
            out[l++] = ' ';
        memcpy(out + l, argv[i], n);
        l += n;
        out[l] = 0;
    }
}

int main(int argc, char **argv)
{
    short work_in[11], work_out[57], i, d;
    short msg[8], ev, mx, my, mb, ks, key, clicks;
    long tmo = 20;
    char start_cmd[300];

    /* started with a program to run: if a SprWin (or TosWin) is already
     * listening on TOSRUN, hand the program over and leave */
    join_args(argc, argv, start_cmd, sizeof(start_cmd));
    if (start_cmd[0]) {
        long fd = Fopen(TOSRUN, 1);
        if (fd >= 0) {
            Fwrite((short)fd, (long)strlen(start_cmd), start_cmd);
            Fwrite((short)fd, 1L, "\n");
            Fclose((short)fd);
            return 0;
        }
    }

    ap_id = appl_init();
    if (ap_id < 0)
        return 1;
    vh = graf_handle(&wchar, &hchar, &d, &d);
    for (i = 0; i < 10; i++)
        work_in[i] = 1;
    work_in[10] = 2;
    v_opnvwk(work_in, &vh, work_out);
    if (!vh) {
        appl_exit();
        return 1;
    }
    wind_get(0, WF_WORKXYWH, &desk.g_x, &desk.g_y, &desk.g_w, &desk.g_h);
    settings(0);
    set_font();
    build_menu();
    menu_icheck(menu, I_SMALL, small_font);
    update_win_menu();
    menu_bar(menu, 1);
    graf_mouse(ARROW, NULL);
    if (aes_global[0] >= 0x0400)           /* older ones would start a program */
        shel_write(9, 1, 0, NULL, NULL);   /* we understand AP_TERM */
    tosrun_open();
    if (start_cmd[0]) {
        only_text = 1;
        tosrun_command(start_cmd);
        if (!wins)
            only_text = 0;
    }

    while (!quit) {
        /* poll every 20 ms while output is flowing, backing off to
         * 200 ms when all is quiet, so an idle SprWin costs little CPU */
        ev = evnt_multi(MU_MESAG | MU_KEYBD | MU_TIMER | MU_BUTTON,
                        2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, tmo, &mx, &my, &mb, &ks, &key, &clicks);
        if (ev & MU_MESAG)
        {
            message(msg);
            tick_glass();
        }
        if (ev & MU_BUTTON)
            mark(mx, my, clicks);
        if (ev & MU_KEYBD) {
            short scan = (key >> 8) & 0xff;
            if (scan == 0x0f && (ks & (K_ALT | K_CTRL))) { /* with Alternate the AES may take it: the next program */
                cycle_windows();
                continue;
            }
            if (ks & K_ALT) {
                if (scan == 0x18) ask_and_run(0);
                else if (scan == 0x11) close_top();
                else if (scan == 0x10) ask_quit();
                else if (scan == 0x2e) copy_marked(top_one());
                else if (scan == 0x2f) paste_text(top_one());
                else if (scan == 0x25) toggle_capture();
            } else {
                struct win *w = find_win(top_handle());
                if (w)
                    key_to_window(w, key, ks);
            }
        }
        got_output = 0;
        poll_output();
        tosrun_poll();
        if (got_output || (ev & (MU_KEYBD | MU_MESAG | MU_BUTTON)))
            tmo = 20;
        else if (tmo < 200)
            tmo += tmo;
    }

    if (tosrun_fd >= 0)
        Fclose(tosrun_fd);
    while (wins)
        close_win(wins);
    menu_bar(menu, 0);
    v_clsvwk(vh);
    appl_exit();
    return 0;
}

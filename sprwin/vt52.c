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
 * vt52.c - the Atari flavour of VT52, as the TOS console speaks it.
 *
 * The screen and its scrollback live in one ring of 'total' lines;
 * scrolling just moves 'top' and clears the reused line, so fast output
 * costs no memory moves.
 */

#include <stdlib.h>
#include <string.h>
#include "vt52.h"

#define LINE(t, r)  (((t)->top + (r) + (t)->total) % (t)->total)

int term_init(struct term *t, short cols, short rows, short sb)
{
    memset(t, 0, sizeof(*t));
    t->cols = cols;
    t->rows = rows;
    t->sb = sb;
    t->total = sb + rows;
    t->text = malloc((long)t->total * cols);
    t->attr = malloc((long)t->total * cols);
    if (!t->text || !t->attr) {
        free(t->text);
        free(t->attr);
        return -1;
    }
    memset(t->text, ' ', (long)t->total * cols);
    memset(t->attr, 0, (long)t->total * cols);
    t->wrap = 1;
    t->curs_on = 1;
    t->dirty_lo = 0;
    t->dirty_hi = rows - 1;
    return 0;
}

/* Change the screen size, keeping the text.  When the screen gets
 * shorter its top lines go into the scrollback so the cursor line stays
 * on screen; when a full screen gets taller, lines come back out of the
 * scrollback.  Lines are cut or padded on the right, not re-wrapped. */
int term_resize(struct term *t, short cols, short rows)
{
    struct term n;
    short last, shift, r, keep, w;

    if (cols == t->cols && rows == t->rows)
        return 0;
    if (term_init(&n, cols, rows, t->sb) < 0)
        return -1;

    /* the lowest screen line in use: the cursor or text below it */
    for (last = t->rows - 1; last > t->cy; last--) {
        char *s = term_line(t, last, NULL);
        short c;
        for (c = 0; c < t->cols && s[c] == ' '; c++)
            ;
        if (c < t->cols)
            break;
    }
    shift = last >= rows ? last - rows + 1 : 0;
    /* a full screen getting taller takes lines back from the scrollback,
     * so the text stays at the bottom, as on xterm */
    if (rows > t->rows && last == t->rows - 1) {
        shift = t->rows - rows;
        if (-shift > t->hist)
            shift = -t->hist;
    }

    keep = t->hist + shift;
    if (keep > n.sb)
        keep = n.sb;
    n.hist = keep;
    n.top = keep;                      /* row -keep is ring line 0 */
    w = cols < t->cols ? cols : t->cols;
    for (r = -keep; r < rows; r++) {
        short old = r + shift;
        unsigned char *na, *oa;
        char *ns, *os;
        if (old >= t->rows)
            break;
        ns = term_line(&n, r, &na);
        os = term_line(t, old, &oa);
        memcpy(ns, os, w);
        memcpy(na, oa, w);
    }

    n.cx = t->cx < cols ? t->cx : cols - 1;
    n.cy = t->cy - shift;
    if (n.cy < 0) n.cy = 0;
    if (n.cy >= rows) n.cy = rows - 1;
    n.sx = t->sx < cols ? t->sx : cols - 1;
    n.sy = t->sy - shift;
    if (n.sy < 0) n.sy = 0;
    if (n.sy >= rows) n.sy = rows - 1;
    n.esc = t->esc;
    n.yrow = t->yrow;
    n.inv = t->inv;
    n.wrap = t->wrap;
    n.curs_on = t->curs_on;
    n.bell = t->bell;
    n.scrolled = 1;
    n.dirty_lo = 0;
    n.dirty_hi = rows - 1;

    term_free(t);
    *t = n;
    return 0;
}

void term_free(struct term *t)
{
    free(t->text);
    free(t->attr);
    t->text = NULL;
    t->attr = NULL;
}

char *term_line(struct term *t, short row, unsigned char **attr)
{
    long l = LINE(t, row);
    if (attr)
        *attr = t->attr + l * t->cols;
    return t->text + l * t->cols;
}

static void dirty(struct term *t, short a, short b)
{
    if (a < 0) a = 0;
    if (b >= t->rows) b = t->rows - 1;
    if (t->dirty_lo > t->dirty_hi) {
        t->dirty_lo = a;
        t->dirty_hi = b;
        return;
    }
    if (a < t->dirty_lo) t->dirty_lo = a;
    if (b > t->dirty_hi) t->dirty_hi = b;
}

void term_clean(struct term *t)
{
    t->dirty_lo = 1;
    t->dirty_hi = 0;
    t->scrolled = 0;
}

static void clear_cells(struct term *t, short row, short from, short to)
{
    unsigned char *a;
    char *s = term_line(t, row, &a);
    if (to > t->cols)
        to = t->cols;
    if (from < to) {
        memset(s + from, ' ', to - from);
        memset(a + from, 0, to - from);
    }
    dirty(t, row, row);
}

static void scroll_up(struct term *t)
{
    t->top = (t->top + 1) % t->total;
    if (t->hist < t->sb)
        t->hist++;
    t->lines++;
    clear_cells(t, t->rows - 1, 0, t->cols);
    t->scrolled = 1;
    dirty(t, 0, t->rows - 1);
}

/* move lines [from, rows-1] down by one, losing the bottom line */
static void insert_line(struct term *t, short from)
{
    short r;
    for (r = t->rows - 1; r > from; r--) {
        unsigned char *ad, *as;
        char *d = term_line(t, r, &ad);
        char *s = term_line(t, r - 1, &as);
        memcpy(d, s, t->cols);
        memcpy(ad, as, t->cols);
    }
    clear_cells(t, from, 0, t->cols);
    dirty(t, from, t->rows - 1);
}

static void delete_line(struct term *t, short from)
{
    short r;
    for (r = from; r < t->rows - 1; r++) {
        unsigned char *ad, *as;
        char *d = term_line(t, r, &ad);
        char *s = term_line(t, r + 1, &as);
        memcpy(d, s, t->cols);
        memcpy(ad, as, t->cols);
    }
    clear_cells(t, t->rows - 1, 0, t->cols);
    dirty(t, from, t->rows - 1);
}

static void newline(struct term *t)
{
    if (t->cy == t->rows - 1)
        scroll_up(t);
    else
        t->cy++;
}

static void put(struct term *t, unsigned char c)
{
    unsigned char *a;
    char *s;

    if (t->cx >= t->cols) {
        if (!t->wrap) {
            t->cx = t->cols - 1;
        } else {
            t->cx = 0;
            newline(t);
        }
    }
    s = term_line(t, t->cy, &a);
    s[t->cx] = (char)c;
    a[t->cx] = t->inv;
    dirty(t, t->cy, t->cy);
    t->cx++;
}

static void escape(struct term *t, unsigned char c)
{
    short r;

    t->esc = 0;
    dirty(t, t->cy, t->cy);             /* the cursor moves */
    switch (c) {
    case 'A': if (t->cy > 0) t->cy--; break;
    case 'B': if (t->cy < t->rows - 1) t->cy++; break;
    case 'C': if (t->cx < t->cols - 1) t->cx++; break;
    case 'D': if (t->cx > 0) t->cx--; break;
    case 'E':
        for (r = 0; r < t->rows; r++)
            clear_cells(t, r, 0, t->cols);
        t->cx = t->cy = 0;
        break;
    case 'H': t->cx = t->cy = 0; break;
    case 'I':
        if (t->cy > 0)
            t->cy--;
        else
            insert_line(t, 0);
        break;
    case 'J':
        clear_cells(t, t->cy, t->cx, t->cols);
        for (r = t->cy + 1; r < t->rows; r++)
            clear_cells(t, r, 0, t->cols);
        break;
    case 'K': clear_cells(t, t->cy, t->cx, t->cols); break;
    case 'L': insert_line(t, t->cy); t->cx = 0; break;
    case 'M': delete_line(t, t->cy); t->cx = 0; break;
    case 'Y': t->esc = 2; return;
    case 'b': t->esc = 4; return;      /* colours: accepted, not shown */
    case 'c': t->esc = 4; return;
    case 'd':
        for (r = 0; r < t->cy; r++)
            clear_cells(t, r, 0, t->cols);
        clear_cells(t, t->cy, 0, t->cx + 1);
        break;
    case 'e': t->curs_on = 1; break;
    case 'f': t->curs_on = 0; break;
    case 'j': t->sx = t->cx; t->sy = t->cy; break;
    case 'k': t->cx = t->sx; t->cy = t->sy; break;
    case 'l': clear_cells(t, t->cy, 0, t->cols); t->cx = 0; break;
    case 'o': clear_cells(t, t->cy, 0, t->cx + 1); break;
    case 'p': t->inv = 1; break;
    case 'q': t->inv = 0; break;
    case 'v': t->wrap = 1; break;
    case 'w': t->wrap = 0; break;
    default: break;
    }
    dirty(t, t->cy, t->cy);
}

void term_write(struct term *t, const char *buf, long n)
{
    while (n-- > 0) {
        unsigned char c = (unsigned char)*buf++;

        switch (t->esc) {
        case 1:
            escape(t, c);
            continue;
        case 2:
            t->yrow = c - 32;
            t->esc = 3;
            continue;
        case 3:
            dirty(t, t->cy, t->cy);
            t->cy = t->yrow < 0 ? 0 : (t->yrow >= t->rows ? t->rows - 1 : t->yrow);
            t->cx = c - 32;
            if (t->cx < 0) t->cx = 0;
            if (t->cx >= t->cols) t->cx = t->cols - 1;
            t->esc = 0;
            dirty(t, t->cy, t->cy);
            continue;
        case 4:
            t->esc = 0;
            continue;
        }
        switch (c) {
        case 27:
            t->esc = 1;
            break;
        case 7:
            t->bell = 1;
            break;
        case 8:
            if (t->cx > 0) {
                t->cx--;
                dirty(t, t->cy, t->cy);
            }
            break;
        case 9:
            do {
                put(t, ' ');
            } while (t->cx < t->cols && (t->cx & 7));
            break;
        case 10:
        case 11:
        case 12:
            dirty(t, t->cy, t->cy);
            newline(t);
            dirty(t, t->cy, t->cy);
            break;
        case 13:
            t->cx = 0;
            dirty(t, t->cy, t->cy);
            break;
        case 0:
            break;
        default:
            put(t, c);
            break;
        }
    }
}

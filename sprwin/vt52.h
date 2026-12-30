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

/* vt52.h - Atari VT52 terminal emulation with scrollback */

#ifndef SPRWIN_VT52_H
#define SPRWIN_VT52_H

struct term {
    short cols, rows;        /* screen size                          */
    short sb;                /* scrollback capacity in lines         */
    short total;             /* sb + rows                            */
    short top;               /* ring index of screen row 0           */
    short hist;              /* lines of history available           */
    long lines;              /* that have gone up over the top       */
    char *text;              /* total * cols characters              */
    unsigned char *attr;     /* total * cols, bit 0 = inverse        */
    short cx, cy;            /* cursor                               */
    short sx, sy;            /* saved cursor (ESC j / ESC k)         */
    short esc;               /* escape parser state                  */
    short yrow;
    unsigned char inv;
    short wrap;
    short curs_on;
    short dirty_lo, dirty_hi; /* screen rows to repaint, lo > hi: none */
    short scrolled;           /* whole screen moved                  */
    short bell;
};

int   term_init(struct term *t, short cols, short rows, short sb);
void  term_free(struct term *t);
/* new screen size; 0 or -1 if out of memory (the old screen is kept) */
int   term_resize(struct term *t, short cols, short rows);
void  term_write(struct term *t, const char *buf, long n);
/* line of the screen (row 0..rows-1) or history (row < 0, back to -hist) */
char *term_line(struct term *t, short row, unsigned char **attr);
void  term_clean(struct term *t);

#endif

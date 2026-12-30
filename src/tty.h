/*
 * SpriNT - Sprint is Not TOS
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

/* tty.h - MiNT terminal structures, shared by the console and the
 * pseudo terminals in U:\PIPE */

#ifndef SPRINT_TTY_H
#define SPRINT_TTY_H

#define T_CRMODE 0x0001
#define T_CBREAK 0x0002
#define T_ECHO   0x0004
#define T_RAW    0x0010
#define T_TOS    0x0080
#define T_TOSTOP 0x0100   /* background writes raise SIGTTOU */
#define T_XKEY   0x0200
#define T_ECHOCTL 0x0400  /* echo control characters as ^X */

struct sgttyb {
    char sg_ispeed, sg_ospeed;
    char sg_erase, sg_kill;
    short sg_flags;
};
struct tchars {
    char t_intrc, t_quitc, t_startc, t_stopc, t_eofc, t_brkc;
};
struct ltchars {
    char t_suspc, t_dsuspc, t_rprntc, t_flushc, t_werasc, t_lnextc;
};
struct winsize {
    short ws_row, ws_col, ws_xpixel, ws_ypixel;
};

#endif

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * dock.h - the launcher's dock, SpriNTtoMac only: see dock.c
 */
#ifndef ACC_DOCK_H
#define ACC_DOCK_H

#include "gem.h"

#define DOCK_MOST 24

typedef struct
{
    const char *name;
    const char *svg;                    /* NULL: only the name */
} DOCKED;

void dock_init(WORD drive);             /* where it was the last time */
/* here, with these; glass: how solid, 0 to 100.  0: there are no layers here */
WORD dock_show(const DOCKED *list, WORD n, WORD glass);
void dock_hide(void);                   /* before we go to another workspace */
WORD dock_there(void);                  /* in this workspace, also folded */
WORD dock_window(void);                 /* or -1 */
void dock_redraw(const GRECT *area);
void dock_glass(WORD glass);
WORD dock_clicked(void);                /* WM_TOPPED: which one, or -1 */
void dock_wave(WORD n, WORD back);      /* around this icon, or towards it */
void dock_unfold(void);                 /* somebody wants to see it */
void dock_fold(void);                   /* into the menu bar, or out of it */
WORD dock_spot(WORD n, GRECT *r);       /* where this icon is on the screen; 0: nowhere */
/* a window of ours comes out of that place, right after wind_open(), or goes into it, before wind_close() */
/* these icons, from the corner of the window, make waves on its glass; hit: this one was clicked on, -1: none, -2: the window is new */
#define DOCK_RINGS 64
void dock_rings(WORD win, const GRECT *icons, WORD n, WORD hit);
/* an icon that is dragged: what: 0: this one (x, y, and its text), 1: so far away now, 2: no more, 3: it lands there */
WORD dock_ghost(WORD what, WORD x, WORD y, WORD w, WORD h, const char *svg);
void dock_suck(WORD win, WORD out, const GRECT *place);

#endif

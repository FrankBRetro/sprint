/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * look.h - the control panel in the look that the user has chosen for title bars, with
 * the painters of SpIDE's library (looks/).  Only on SpriNTtoMac, where windows are
 * layers with 16 million colours; anywhere else, and with the theme GEM, all of this is
 * objc_draw().  Compiled in with LOOKS=1.
 */
#ifndef ACC_LOOK_H
#define ACC_LOOK_H

#include "gem.h"

/* what the panel tells an extension of ours, through its own function getcookie() */
#define LOOK_COOKIE 0x5370724CL         /* 'SprL' */
typedef struct
{
    WORD version;                       /* 1 */
    void (*mine)(const char *const *hints);     /* "draw my page, too"; hints: one for each object, or NULL */
    void (*draw)(OBJECT *tree, WORD obj, WORD depth, const GRECT *clip);
} LOOKER;

#define MS_THEME    0x5448              /* a message of SpriNT's AES: see faes, aesdefs.h */

/* ob_type of our own pages: more than the AES needs to know */
#define OB_TICK     0x0100              /* on or off: a tick beside the text */
#define OB_GEM      0x0200              /* the AES draws it, whatever the look */

#if LOOKS

extern WORD look_theme;                 /* AIS_THEME, or 0: draw as GEM does */
extern WORD look_focus;                 /* the object with the frame around it, or -1 */

WORD look_read(WORD planes);            /* asks the AES; TRUE if something is new */
void look_glass(WORD win, WORD on);     /* one sees through the window's ground */
void look_draw(OBJECT *tree, WORD obj, WORD depth, const GRECT *clip);
void look_hint(WORD x, WORD y, const char *text, GRECT *r);     /* draws it; r: where */
void look_end(void);

#else

#define look_theme              0
#define look_draw               objc_draw

#endif

#endif

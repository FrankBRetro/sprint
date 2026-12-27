/*
 * formlow.h - what looks.c needs of SpIDE's library, for the control panel
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 * (looks.c itself is under the MIT licence)
 */
#ifndef LOOKS_FORMLOW_H
#define LOOKS_FORMLOW_H

#ifndef NULL
#define NULL ((void *)0)
#endif

typedef struct { short x, y, w, h; } GRECT;

extern int app_vdi, app_colours;
extern short app_paper;
extern short _look_pen[10];
extern short _panel_y;

enum { PT_BUTTON, PT_KNOB, PT_TOOL, PT_FIELD, PT_CHECK, PT_RADIO, PT_FRAME, PT_TAB, PT_TRACK,
       PT_THUMB, PT_HEAD, PT_BAR, PT_GROOVE, PT_FILL, PT_FOCUS, PT_PANEL, PT_FOLDER };
enum { PS_ON = 1, PS_DEFAULT = 2, PS_OFF = 4, PS_FLAT = 8, PS_FIRST = 16 };

struct LOOK_
{
    const char *name;
    short least;
    unsigned char rgb[6][3], more[4][3];
    short pen[6], morepen[4], pick, pickink, on;
    char off;
    int (*part)(int part, int x, int y, int w, int h, int state);
};
extern const struct LOOK_ *const _looks[];

void vswr_mode(int h, int mode);
void vsf_perimeter(int h, int on);
void vsf_interior(int h, int kind);
void vsf_style(int h, int style);
void vsf_color(int h, int pen);
void vsl_color(int h, int pen);
void vr_recfl(int h, const GRECT *r);
void v_ellipse(int h, int x, int y, int rx, int ry);
void v_pline(int h, int n, const short *points);

#endif

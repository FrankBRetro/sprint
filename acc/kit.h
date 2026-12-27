/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * kit.h - what our control panel extensions have in common: a page of
 * objects with sliders, pop-up buttons and Save, OK, Cancel.
 */
#ifndef ACC_KIT_H
#define ACC_KIT_H

#include "cpx.h"
#include "look.h"

extern XCPB *x;                 /* set by each cpx_init() */

/* an object; the parent must be there already */
void k_obj(OBJECT *tree, WORD i, WORD parent, WORD type, WORD flags, void *spec, WORD ox, WORD oy,
           WORD w, WORD h);
void k_page(OBJECT *tree);      /* object 0 */
void k_text(TEDINFO *t, char *text);
void k_state(OBJECT *tree, WORD i, WORD on);

/* a line with a title and a slider: five objects from i on */
#define K_LESS  1
#define K_BASE  2
#define K_KNOB  3
#define K_MORE  4
#define IS_SLIDER(o, i)     (((o) > (i)) && ((o) <= (i) + K_MORE))
void k_slider(OBJECT *tree, WORD i, WORD y, char *title, TEDINFO *t);
void k_put(OBJECT *tree, WORD i, WORD v, WORD lo, WORD hi, UPDATE f);
void k_slide(OBJECT *tree, WORD i, WORD obj, WORD *v, WORD lo, WORD hi, WORD step, UPDATE f);

/* a button that opens a pop-up */
void k_popbutton(OBJECT *tree, WORD i, TEDINFO *t, WORD ox, WORD oy, WORD w);
WORD k_popup(OBJECT *tree, WORD i, char **items, WORD n, WORD now);

void k_label(char *to, const char *item); /* its text without the blanks around it */

/* one for each object, or NULL: what it is for.  Shown where the panel has a look */
extern const char *const *k_hints;
extern WORD k_look;             /* the panel draws our page in its look */

void k_who(void);              /* k_run() asks this itself: sets k_look */

void k_redraw(OBJECT *tree, WORD i);

/* there is room in the file for the settings that Save writes: SAVESIZE in the Makefile */
#define K_FITS(type) typedef char k_fits[sizeof(type) <= SAVESIZE ? 1 : -1]

/* Save, OK and Cancel: the last three objects of the page */
void k_buttons(OBJECT *tree, WORD i);

/*
 * run the page until OK or Cancel.  other(o): any other object;  ok(): put
 * the settings into effect, 0 if they cannot be;  cancel(): undo them.
 */
int k_run(OBJECT *tree, GRECT *work, WORD save, void (*other)(WORD o), WORD (*ok)(void),
          void (*cancel)(void), void *saved, const void *now, WORD size);

char *k_number(char *p, WORD v);    /* returns the end */

#endif

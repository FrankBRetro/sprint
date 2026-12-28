/* ACT.H - what Staple-y does on his own screen, 320 x 200 with 16 colours
 * SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or (at your option) any later version: see COPYING */
#ifndef ACT_H
#define ACT_H
/* He drops in, says it, and is off again. text: pages with || between them, lines with |, four of 34 letters. A page may begin with
 * what he does first: {jump} {hop} {left} {right} {up} {round} {warm} {hot} {red}. boom: the last page is his last one.
 * 1: it is said; 0: the user has pressed Esc; -1: no such screen, or not enough memory */
int act(const char *text, int boom);
int act_letters(void);          /* when nothing else happens: gets one of the letters ready. 0: it has them all */
#endif

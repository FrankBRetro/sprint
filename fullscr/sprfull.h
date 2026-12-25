/* sprfull.h: full screen for a GEM program under SpriNT.
 * Copyright (C) 2026 Francis C Bullen.  This file and fullscr.c are under the MIT
 * licence, so that they can go into any program.  See fullscr.txt */
#ifndef SPRFULL_H
#define SPRFULL_H

#define SPR_COOKIE      0x53707254L     /* 'SprT' in the cookie jar: the kernel is SpriNT */
#define SPR_WORKSPACE   0x57            /* shel_write() mode: workspaces */
#define SPR_FULL        6               /* ... give me the machine, or take it back */
#define SPR_MODE        0x4000          /* + 0 low, 1 medium, 2 high; Falcon: + VsetMode() */

/* Needs the usual shel_write(mode, graphic, cr, command, tail).
 *
 * spr_full(mode)   the workspace's number, or 0: not possible, nothing has changed
 * spr_window()     back to where the program came from
 */
#define spr_full(mode)  shel_write(SPR_WORKSPACE, SPR_FULL, SPR_MODE | (mode), (void *)"", (void *)"")
#define spr_window()    shel_write(SPR_WORKSPACE, SPR_FULL, 0, (void *)"", (void *)"")

/* The joysticks, for a program in a window; 0 if its workspace is not shown.  Only
 * with the cookie.  Port 1 in bits 0 to 7: SPR_FIRE... (port 0, where the mouse is,
 * in bits 8 to 15). */
#define spr_joystick()  trap_1_w(0x1f7)
#define SPR_UP          0x01
#define SPR_DOWN        0x02
#define SPR_LEFT        0x04
#define SPR_RIGHT       0x08
#define SPR_FIRE        0x80

/* Waiting without using the processor, for the main loop: MiNT's Fselect() with
 * nothing to wait for, so it is there under MultiTOS too.  5 ms is the shortest. */
#define spr_nap(ms)     Fselect((ms), 0L, 0L, 0L)

#endif

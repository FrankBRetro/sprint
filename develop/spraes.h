/*
 * spraes.h - what the AES of SpriNT and SpriNTtoMac has beyond AES 4.0
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen
 * SPDX-License-Identifier: MIT
 *
 * Copy what you need.  Everything here goes through calls that other AESs have, too, with
 * numbers that they do not know: they answer 0, and your program does what it did before.
 */
#ifndef SPRAES_H
#define SPRAES_H

/* ---- shel_write(SPR_WS, what, number, "text", "text") ---- */
#define SPR_WS          0x57
#define WSO_OPEN        0       /* + resolution | WSO_MODE, or 0: like this one.  Returns its number, or 0 */
#define WSO_MODE        0x4000
#define WSO_PLANES      0x0100  /* added once or twice, ST low and medium: only 1 or 2 planes */
#define WSO_TOS         0x2000  /* for one program that has the machine */
#define WSO_SHOW        1
#define WSO_CLOSE       2       /* AP_TERM to its programs */
#define WSO_MOVE        3       /* the caller, before it has a window, goes there */
#define WSO_SETTING     5       /* (AIS_... << 8) | value, or | 0xff to read it.  Returns 0x100 | value */
#define WSO_FULL        6       /* WSO_MODE | resolution: the machine for the caller alone; 0: back.  FULLSCR.TXT */
#define WSO_NAME        9       /* its name is the first text, up to 15 letters */
#define WSO_FIND        10      /* the number of the one with that name, or 0 */
#define WSO_NEXT        11      /* what the caller starts next goes there */
#define WSO_PLACE       14      /* SpriNTtoMac: a place in the menu bar, n pixels wide */
#define WSO_DOCUMENT    16      /* the first text is the path of a document that was opened or saved */
#define WSO_THEME       19      /* 0xff: 0x100 | the look of this workspace */
#define WSO_COMMAND     20      /* a command for AES.1, and a buffer whose size is in its first long */

/* for WSO_SETTING.  What the user wants: read it, and leave it as it is */
#define AIS_LAYERS      3       /* SpriNTtoMac: windows are layers */
#define AIS_THEME       7       /* 0 GEM, 1 Haiku, 2 Windows 95, 3 Amiga 1.3, 4 Amiga 3, 5 Classic Mac, 6 Platinum, 7 Aqua, 8 NeXTSTEP, 9 RISC OS */
#define AIS_WINDOWS     8       /* how opaque programs shall make their windows, 10 to 100 */
#define AIS_SNAP        10      /* windows lie on whole bytes: the AES sees to it, do not round */
#define AIS_SIZING      13      /* WM_SIZED comes again and again while the size changes */
#define AIS_SCROLL      14      /* let your own scroll bars scroll while they are dragged */

/* ---- appl_getinfo() ---- */
#define AI_WORKSPACE    0x5753  /* how many there are, the caller's, the one that is shown, the next number */

/* ---- shel_write(9, bits, 0, "", ""): which messages the caller understands ---- */
#define NM_APTERM       0x0001
#define NM_LONGNAME     0x0100  /* fsel_exinput() may return long names: 256 bytes for the path and for the name */
#define NM_SHOWN        0x0400  /* tell me when my workspace goes and comes.  Returns 2 if it will */

/* ---- wind_set(), SpriNTtoMac ---- */
#define WF_GLASS        0x5753  /* opaque 0 to 100, 1: blurred + 2: all colours, 0x00RR, 0xGGBB */
#define WF_GLASSES      0x5754  /* the same for parts of the work area: address of a list, how many */
#define WF_TAB          0x5755  /* the title bar: see WINDOWS.TXT */

/* ---- messages ---- */
#define MS_THEME        0x5448  /* the look or AIS_WINDOWS has changed: ask, and draw again */
#define BAR_CLICK       0x5754  /* a click on the place in the menu bar; 4: x of it, 5: width, 6: x of the mouse */
#define MS_SHOWN        0x575b  /* after NM_SHOWN; 5: 1 if my workspace is shown now, 0 if not */

#endif

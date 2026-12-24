/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * cpxstart.S - start of a control panel extension: cpx_init(XCPB *).
 * The result goes back in both a0 and d0, since panels differ.
 */
        .text
        .globl  _start
_start:
        bra.s   1f
        .ascii  "SCPX"                  | mkcpx.py looks for this
1:      move.l  4(sp),-(sp)
        jsr     _cpx_init
        addq.l  #4,sp
        move.l  d0,a0
        rts

        .data
        .globl  _saved                  | first in DATA: what CPX_Save writes
        .even
_saved: .skip   SAVESIZE

        .bss
        .globl  _is_app
_is_app: .skip  2

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * start.S - start of the small accessories: no C library.
 *
 * An accessory gets its basepage in a0, right before our code (not all AESs
 * leave its parent empty); a program finds its basepage on the stack and gives
 * back the memory it does not need.
 */
        .text
        .globl  _start
_start:
        lea     _start(pc),a1
        move.l  a1,d0
        sub.l   a0,d0
        cmp.l   #256,d0                 | the linker may put a header first
        jcs     program
        cmp.l   #1024,d0
        jhi     program
        move.w  #0,_is_app
        jra     run
program:
        move.l  4(sp),a0
        move.w  #1,_is_app
run:
        move.l  a0,_base
        lea     stacktop,sp
        tst.w   _is_app
        jeq     1f
        move.l  #256,d0
        add.l   12(a0),d0               | text
        add.l   20(a0),d0               | data
        add.l   28(a0),d0               | bss
        move.l  d0,-(sp)
        move.l  a0,-(sp)
        clr.w   -(sp)
        move.w  #0x4a,-(sp)             | Mshrink
        trap    #1
        lea     12(sp),sp
1:      jsr     _gem_main
        clr.w   -(sp)                   | Pterm0; never for an accessory
        trap    #1

| long call_init(void *entry, void *xcpb, long *a0)
        .globl  _call_init,_flush_cache
_call_init:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  44+4(sp),a1
        move.l  44+8(sp),-(sp)
        jsr     (a1)
        addq.l  #4,sp
        move.l  44+12(sp),a1
        move.l  a0,(a1)
        movem.l (sp)+,d2-d7/a2-a6
        rts

| in supervisor mode: the caches, on a 68030 or better (_longframe is not 0)
_flush_cache:
        tst.w   0x59e
        jeq     1f
        move.l  0x10,a0                 | on a 68010 movec exists, CACR does not
        move.l  sp,a1
        move.l  #2f,0x10
        .word   0x4e7a,0x0002           | movec cacr,d0
        or.w    #0x0808,d0              | 68030: clear both
        .word   0x4e7b,0x0002           | movec d0,cacr
        .word   0x4e7a,0x0002
        tst.w   d0                      | bit 15: a 68040's instruction cache
        jpl     2f
        .word   0xf4f8                  | cpusha bc
2:      move.l  a1,sp
        move.l  a0,0x10
1:      moveq   #0,d0
        rts

        .bss
        .globl  _is_app,_base
        .even
_base:  .skip   4
_is_app: .skip  2
        .skip   STACKSIZE
stacktop:
        .skip   4

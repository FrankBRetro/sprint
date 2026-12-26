/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * traps.S - the system calls, for the accessories and the extensions.
 */
        .text
| void aes_trap(void *pb), void vdi_trap(void *pb)
        .globl  _aes_trap,_vdi_trap
_aes_trap:
        move.l  4(sp),d1
        move.l  #200,d0
        jra     1f
_vdi_trap:
        move.l  4(sp),d1
        moveq   #115,d0
1:      movem.l d2/a2,-(sp)
        trap    #2
        movem.l (sp)+,d2/a2
        rts

| short vq_gdos(void)
        .globl  _vq_gdos
_vq_gdos:
        movem.l d2/a2,-(sp)
        moveq   #-2,d0
        trap    #2
        movem.l (sp)+,d2/a2
        rts

| long gemdos(short fn, ...), xbios(short fn, ...): the arguments are where
| the trap wants them, but for our return address
        .globl  _gemdos,_xbios
_gemdos:
        move.l  (sp)+,trapret
        move.l  a2,trapa2
        move.l  d2,trapd2
        trap    #1
        jra     1f
_xbios:
        move.l  (sp)+,trapret
        move.l  a2,trapa2
        move.l  d2,trapd2
        trap    #14
1:      move.l  trapa2,a2
        move.l  trapd2,d2
        move.l  trapret,-(sp)
        rts

        .bss
        .even
trapret: .skip  4
trapa2: .skip   4
trapd2: .skip   4

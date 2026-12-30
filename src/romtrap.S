| SpriNT - Sprint is Not TOS
| Copyright (C) 2026 Francis C Bullen
|
| This program is free software; you can redistribute it and/or modify
| it under the terms of the GNU General Public License as published by
| the Free Software Foundation; either version 2 of the License, or
| (at your option) any later version.
|
| This program is distributed in the hope that it will be useful,
| but WITHOUT ANY WARRANTY; without even the implied warranty of
| MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
| GNU General Public License for more details.
|
| You should have received a copy of the GNU General Public License
| along with this program; if not, write to the Free Software
| Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
|
| romtrap.S - call an original ROM trap handler from supervisor mode.
|
| long rom_trapcall(long (*handler)(void), ushort *args, long nwords)
|
| The words in args[] are pushed so that args[0] (the function number)
| ends up lowest, followed by a fake exception frame with S set, so the
| ROM fetches its parameters from the supervisor stack and rte's back.

#include "asm.h"

	.text
	.globl	SYM(rom_trapcall)

SYM(rom_trapcall):
	movem.l	d2-d7/a2-a6,-(sp)	| 44 bytes
	move.l	48(sp),a2		| handler
	move.l	52(sp),a0		| args
	move.l	56(sp),d1		| nwords
	move.l	sp,a3
	move.l	d1,d2
	add.l	d2,d2
	lea	0(a0,d2.l),a0		| one past the last word
	subq.l	#1,d1
	bmi.s	2f
1:	move.w	-(a0),-(sp)
	dbra	d1,1b
2:	tst.w	SYM(cpu_level)
	beq.s	3f
	move.w	#0x0084,-(sp)		| format 0 frame
3:	pea	4f(pc)
	move.w	sr,-(sp)
	jmp	(a2)
4:	move.l	a3,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

| long super_call(long (*f)(void), struct tframe *tf)
|
| Supexec: call f with d0-d7/a0-a6 as the caller of the trap had them.
| What it leaves in them, d0 excepted, does not get back to the caller.
	.globl	SYM(super_call)

SYM(super_call):
	movem.l	d2-d7/a2-a6,-(sp)	| 44 bytes
	move.l	48(sp),a0		| f
	move.l	52(sp),a1		| tf, d0-d7/a0-a6 come first in it
	pea	1f(pc)			| f returns here
	move.l	a0,-(sp)
	movem.l	(a1),d0-d7/a0-a6
	rts				| to f
1:	movem.l	(sp)+,d2-d7/a2-a6
	rts

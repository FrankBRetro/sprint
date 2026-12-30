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
| switch.S - context switching.
|
| Each process owns a kernel stack.  switch_to() pushes the callee-saved
| registers and SR on the current kernel stack, stores sp/usp in the
| outgoing struct context and loads the incoming one.  Everything the
| interrupted code needs (trap or interrupt frame, saved user registers)
| is already on that process's own kernel stack.
|
| A fresh process has a hand-built kernel stack (proc_setup_frame):
|     11 longs d2-d7/a2-a6, SR word, return address fork_trampoline,
|     then the address of a struct tframe that kreturn will rte through.

#include "asm.h"

	.text
	.globl	SYM(switch_to), SYM(fork_trampoline)

| void switch_to(struct proc *from, struct proc *to)
SYM(switch_to):
	move.l	4(sp),a0
	move.l	8(sp),a1
	move.w	sr,-(sp)
	or.w	#0x0700,sr
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	usp,a2
	move.l	a2,CTX_USP(a0)
	tst.w	SYM(fpu_present)
	beq.s	1f
	move.l	a1,-(sp)
	move.l	a0,-(sp)
	jsr	SYM(fpu_save)
	move.l	(sp)+,a0
	move.l	(sp)+,a1
1:	move.l	sp,CTX_KSP(a0)

	move.l	CTX_KSP(a1),sp
	move.l	CTX_USP(a1),a2
	move.l	a2,usp
	tst.w	SYM(fpu_present)
	beq.s	2f
	move.l	a1,-(sp)
	jsr	SYM(fpu_restore)
	addq.l	#4,sp
2:	movem.l	(sp)+,d2-d7/a2-a6
	move.w	(sp)+,sr
	rts

| First code a new process runs in kernel mode: finish setup in C,
| then leave through the normal exit path.
SYM(fork_trampoline):
	jsr	SYM(fork_child_start)
	move.l	(sp),a1			| the tframe, on the supervisor stack
	move.l	SYM(curproc),a0
	clr.w	PR_SYSBUSY(a0)
	move.l	a1,sp
	bra	SYM(kreturn)

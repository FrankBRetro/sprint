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
| start.S - program entry.  SPRINT.PRG is started by TOS from the AUTO
| folder in user mode with the basepage at 4(sp).  We switch to our own
| boot stack (which becomes pid 0's kernel stack) and call kmain().

#include "asm.h"

	.text
	.globl	SYM(_start)
	.globl	SYM(boot_stack)
	.globl	SYM(boot_stack_top)

SYM(_start):
	move.l	4(sp),a0
	move.l	a0,SYM(kbase)
	lea	SYM(boot_stack_top),sp
	move.l	a0,-(sp)
	jsr	SYM(kmain)
	| kmain() never returns: it becomes the idle loop of pid 0.
1:	bra.s	1b

	.bss
	.even
SYM(boot_stack):
	.space	8192
SYM(boot_stack_top):
	.space	4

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
| fpu.S - 68881/68882 state save and restore.  Only ever called when
| the _FPU cookie says a coprocessor is present (fpu_present).  The FPU
| instructions are written as opcode words so this file assembles in a
| plain 68000 build and the objects all carry the same CPU flags.
|
| Layout inside struct context.fpu (332 bytes):
|   0..215   fsave frame (68882 busy frame is the largest, 216 bytes)
|   216..311 fp0-fp7
|   312..323 fpcr/fpsr/fpiar

#include "asm.h"

	.text
	.globl	SYM(fpu_save), SYM(fpu_restore)

SYM(fpu_save):
	move.l	4(sp),a0
	lea	CTX_FPU(a0),a0
	.word	0xf310			| fsave (a0)
	tst.b	(a0)			| null frame: FPU unused
	beq.s	1f
	.word	0xf228,0xf0ff,216	| fmovem.x fp0-fp7,216(a0)
	.word	0xf228,0xbc00,312	| fmovem.l fpcr/fpsr/fpiar,312(a0)
1:	rts

SYM(fpu_restore):
	move.l	4(sp),a0
	lea	CTX_FPU(a0),a0
	tst.b	(a0)
	beq.s	1f
	.word	0xf228,0x9c00,312	| fmovem.l 312(a0),fpcr/fpsr/fpiar
	.word	0xf228,0xd0ff,216	| fmovem.x 216(a0),fp0-fp7
1:	.word	0xf350			| frestore (a0)
	rts

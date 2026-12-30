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
| xcall.S - calling between the kernel (32 bit int) and MiNT 1.08
| drivers (16 bit int, -mshort).
|
| long xcall_packed(void *fn, ushort *args, long nwords)
|     Push the words in args[] (args[0] lowest, so first argument) and
|     call fn.  The driver may use d0-d1/a0-a1 freely and preserves the
|     rest, as both conventions agree.
|
| Callbacks (the kerinfo functions and the dos_tab/bios_tab entries)
| arrive with a 16 bit argument layout; their thunks hand a pointer to
| the arguments to C (cb_dispatch, xfs_dos_call, xfs_bios_call).

#include "asm.h"

	.text
	.globl	SYM(xcall_packed)

SYM(xcall_packed):
	movem.l	d2-d7/a2-a6,-(sp)	| 44 bytes; the driver may not save
	move.l	48(sp),a2		| fn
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
2:	jsr	(a2)
	move.l	a3,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

| ---------------------------------------------------------------------
| kerinfo callbacks.  CB(name, cfunc, "fmt"): name is what the driver
| calls; cb_dispatch(fmt, cfunc, argp) unpacks the 16 bit arguments.
|   w: signed 16 bit, u: unsigned 16 bit, l: 32 bit,
|   v: the rest is a 16 bit varargs list (passed as a pointer)
| ---------------------------------------------------------------------
#define CB(name, cfunc, fmt)		\
	.globl	SYM(name);		\
SYM(name):				\
	lea	9f(pc),a0;		\
	lea	SYM(cfunc),a1;		\
	bra	cb_common;		\
9:	.asciz	fmt;			\
	.even

cb_common:
	move.l	sp,d0
	addq.l	#4,d0			| the driver's arguments
	move.l	d0,-(sp)
	move.l	a1,-(sp)
	move.l	a0,-(sp)
	jsr	SYM(cb_dispatch)
	lea	12(sp),sp
	rts

	CB(kcb_drvchng,    xk_drvchng,    "u")
	CB(kcb_trace,      xk_trace,      "lv")
	CB(kcb_debug,      xk_debug,      "lv")
	CB(kcb_alert,      xk_alert,      "lv")
	CB(kcb_fatal,      xk_fatal,      "lv")
	CB(kcb_kmalloc,    xk_kmalloc,    "l")
	CB(kcb_kfree,      xk_kfree,      "l")
	CB(kcb_umalloc,    xk_umalloc,    "l")
	CB(kcb_ufree,      xk_ufree,      "l")
	CB(kcb_strnicmp,   xk_strnicmp,   "llw")
	CB(kcb_stricmp,    xk_stricmp,    "ll")
	CB(kcb_strlwr,     xk_strlwr,     "l")
	CB(kcb_strupr,     xk_strupr,     "l")
	CB(kcb_sprintf,    xk_sprintf,    "llv")
	CB(kcb_millis,     xk_millis,     "ll")
	CB(kcb_unixtim,    xk_unixtim,    "uu")
	CB(kcb_dostim,     xk_dostim,     "l")
	CB(kcb_nap,        xk_nap,        "u")
	CB(kcb_sleep,      xk_sleep,      "wl")
	CB(kcb_wake,       xk_wake,       "wl")
	CB(kcb_wakeselect, xk_wakeselect, "l")
	CB(kcb_denyshare,  xk_denyshare,  "ll")
	CB(kcb_denylock,   xk_denylock,   "ll")
	CB(kcb_tosio,      xk_tosio,      "wllll")
	CB(kcb_everysec,   xk_everysec,   "l")

| ---------------------------------------------------------------------
| dos_tab / bios_tab: one 8 byte thunk per function number; the table
| of pointers is filled in by xfs_init().  The arguments on the stack
| are exactly what a trap would see after the function number.
| ---------------------------------------------------------------------
	.globl	SYM(xfs_dos_thunks), SYM(xfs_bios_thunks)

	.even
SYM(xfs_dos_thunks):
	.set	fnum, 0
	.rept	0x140
	move.w	#fnum,d0
	bra.w	dos_common
	.set	fnum, fnum + 1
	.endr

SYM(xfs_bios_thunks):
	.set	fnum, 0
	.rept	12
	move.w	#fnum,d0
	bra.w	bios_common
	.set	fnum, fnum + 1
	.endr

dos_common:
	move.l	sp,d1
	addq.l	#4,d1
	move.l	d1,-(sp)		| argp
	ext.l	d0
	move.l	d0,-(sp)		| function number
	jsr	SYM(xfs_dos_call)
	addq.l	#8,sp
	rts

bios_common:
	move.l	sp,d1
	addq.l	#4,d1
	move.l	d1,-(sp)
	ext.l	d0
	move.l	d0,-(sp)
	jsr	SYM(xfs_bios_call)
	addq.l	#8,sp
	rts

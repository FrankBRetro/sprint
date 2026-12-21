| SpriNT - Sprint is Not TOS
| Copyright (C) 2026 Frank C. Bullen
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
| entry.S - kernel entry points: trap #1 (GEMDOS), trap #13 (BIOS),
| trap #14 (XBIOS), Timer C (200 Hz scheduler tick) and the CPU
| exceptions that become signals.
|
| Every entry saves d0-d7/a0-a6 on top of the CPU frame, giving a
| struct tframe (sprint.h) that C code can read and modify.  All exits
| go through kreturn, which delivers signals and reschedules.

#include "asm.h"

	.text
	.globl	SYM(trap1_entry), SYM(trap13_entry), SYM(trap14_entry)
	.globl	SYM(timerc_entry), SYM(kreturn)
	.globl	SYM(buserr_entry), SYM(addrerr_entry), SYM(illegal_entry)
	.globl	SYM(zerodiv_entry), SYM(chk_entry), SYM(trapv_entry)
	.globl	SYM(priv_entry)
	.globl	SYM(sig_tramp), SYM(sig_tramp_end)

| ---------------------------------------------------------------------
| Fast pass-through test shared by the trap entries.  We hand the call
| straight to the ROM when:
|   - the kernel is not running yet (kernel_ready == 0)
|   - the caller is in supervisor mode AND either we are already inside
|     ROM code (rom_depth != 0: the ROM calling itself, GEMDOS -> BIOS)
|     or it runs at raised IPL (interrupt handlers calling the BIOS)
| A user mode caller is never ROM code or an interrupt handler, so its
| calls always come to the kernel.
| ---------------------------------------------------------------------
#define PASS_TEST(lbl)		\
	tst.w	SYM(kernel_ready);	\
	beq.s	lbl;			\
	btst	#5,(sp);		\
	beq.s	9f;			\
	tst.w	SYM(rom_depth);		\
	bne.s	lbl;			\
	btst	#0,(sp);		\
	bne.s	lbl;			\
	btst	#1,(sp);		\
	bne.s	lbl;			\
	btst	#2,(sp);		\
	bne.s	lbl;			\
9:

| GEMDOS variant: never called from interrupt code, and a program in
| supervisor mode may well have raised the IPL itself (mintlib does
| while it reads the cookie jar), so only kernel_ready and ROM nesting
| matter here.
#define PASS_TEST1(lbl)		\
	tst.w	SYM(kernel_ready);	\
	beq.s	lbl;			\
	btst	#5,(sp);		\
	beq.s	9f;			\
	tst.w	SYM(rom_depth);		\
	bne.s	lbl;			\
9:

| compute the argument pointer into a0 from the saved frame (sp -> tframe)
#define ARGPTR(lbl1, lbl2)		\
	btst	#5,TF_SR(sp);		\
	bne.s	lbl1;			\
	move.l	usp,a0;			\
	bra.s	lbl2;			\
lbl1:	lea	TF_PC+4(sp),a0;		\
	tst.w	SYM(cpu_level);		\
	beq.s	lbl2;			\
	addq.l	#2,a0;			\
lbl2:

SYM(trap1_entry):
	PASS_TEST1(t1pass)
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t1a, t1b)
	cmp.w	#0x20,(a0)		| Super() is done right here
	beq	t1super
	move.l	a0,-(sp)
	pea	4(sp)
	jsr	SYM(dos_dispatch)
	addq.l	#8,sp
	move.l	d0,TF_D0(sp)
	bra	SYM(kreturn)
t1pass:
	move.l	SYM(old_trap1),-(sp)
	rts

| ---------------------------------------------------------------------
| Super(stack), entirely in assembler as TOS does it, so nothing in C
| can come between the request and the stack switch.  a0 -> arguments,
| sp -> tframe.  d1/a1/a2 are free: do_super restores all registers.
|   Super(1)          inquire: -1 supervisor, 0 user
|   Super(0|ssp) from user mode: enter supervisor mode, SSP = ssp or
|                     the current USP; returns the old SSP
|   Super(ssp) from supervisor mode: back to user mode, USP = current
|                     stack, SSP = ssp
| ---------------------------------------------------------------------
t1super:
	move.l	2(a0),d1
	cmp.l	#1,d1
	bne.s	2f
	moveq	#0,d0
	btst	#5,TF_SR(sp)
	beq.s	1f
	moveq	#-1,d0
1:	move.l	d0,TF_D0(sp)
	bra	SYM(kreturn)
2:	btst	#5,TF_SR(sp)
	bne.s	3f
	tst.l	d1			| user -> supervisor
	bne.s	4f
	move.l	usp,a1
	move.l	a1,d1
4:	lea	TF_PC+4(sp),a2		| old SSP: just above this frame
	tst.w	SYM(cpu_level)
	beq.s	5f
	addq.l	#2,a2
5:	move.l	a2,TF_D0(sp)
	addq.w	#1,SYM(super_count)
	move.l	d1,SYM(super_sp)
	move.w	#1,SYM(super_req)
	bra	do_super
3:	clr.l	TF_D0(sp)		| supervisor -> user
	move.l	d1,SYM(super_sp)
	move.w	#2,SYM(super_req)
	bra	do_super

SYM(trap13_entry):
	PASS_TEST(t13pass)
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t13a, t13b)
	move.l	a0,-(sp)
	pea	4(sp)
	jsr	SYM(bios_dispatch)
	addq.l	#8,sp
	move.l	d0,TF_D0(sp)
	bra	SYM(kreturn)
t13pass:
	move.l	SYM(old_trap13),-(sp)
	rts

SYM(trap14_entry):
	PASS_TEST(t14pass)
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t14a, t14b)
	move.l	a0,-(sp)
	pea	4(sp)
	jsr	SYM(xbios_dispatch)
	addq.l	#8,sp
	move.l	d0,TF_D0(sp)
	bra	SYM(kreturn)
t14pass:
	move.l	SYM(old_trap14),-(sp)
	rts

| ---------------------------------------------------------------------
| kreturn: common exit.  sp -> struct tframe.
| kernel_exit() delivers signals, may reschedule, and may request a
| Super() stack switch through super_req / super_sp.
| ---------------------------------------------------------------------
SYM(kreturn):
	move.l	sp,-(sp)
	jsr	SYM(kernel_exit)
	addq.l	#4,sp
	tst.w	SYM(super_req)
	bne.s	do_super
	movem.l	(sp)+,d0-d7/a0-a6
	rte

do_super:
	or.w	#0x0700,sr		| globals in use until rte
	cmp.w	#1,SYM(super_req)
	bne.s	super_leave
| --- enter supervisor mode on the stack in super_sp ---
	move.l	SYM(super_sp),a0
	tst.w	SYM(cpu_level)
	beq.s	1f
	clr.w	-(a0)			| format 0 frame
1:	move.l	TF_PC(sp),-(a0)
	move.w	TF_SR(sp),d0
	or.w	#0x2000,d0
	move.w	d0,-(a0)
	move.l	a0,SYM(super_sp)
	clr.w	SYM(super_req)
	movem.l	(sp)+,d0-d7/a0-a6
	move.l	SYM(super_sp),sp
	rte
| --- back to user mode: ssp := super_sp, usp := current stack ---
super_leave:
	move.l	SYM(super_sp),a0
	tst.w	SYM(cpu_level)
	beq.s	2f
	clr.w	-(a0)
2:	move.l	TF_PC(sp),-(a0)
	move.w	TF_SR(sp),d0
	and.w	#0xdfff,d0		| user mode, IPL kept as TOS does: user
					| code at IPL 3 is normal on the ST
	move.w	d0,-(a0)
	move.l	a0,SYM(super_sp)
	lea	TF_PC+4(sp),a0
	tst.w	SYM(cpu_level)
	beq.s	3f
	addq.l	#2,a0
3:	move.l	a0,usp
	clr.w	SYM(super_req)
	movem.l	(sp)+,d0-d7/a0-a6
	move.l	SYM(super_sp),sp
	rte

| ---------------------------------------------------------------------
| Timer C, 200 Hz.  Run the ROM handler first (it services the MFP,
| calls etv_timer for the AES, keyboard repeat ...) with a fake frame
| so it returns to us, then do our tick: timeouts, accounting and
| preemption.  The ROM handler clears the MFP in-service bit before it
| returns, so switching tasks afterwards is safe.
| ---------------------------------------------------------------------
SYM(timerc_entry):
	tst.w	SYM(cpu_level)
	beq.s	1f
	move.w	#0x0114,-(sp)		| format 0, vector offset $114
1:	pea	tc_back(pc)
	move.w	sr,-(sp)
	move.l	SYM(old_timerc),-(sp)
	rts
tc_back:
	tst.w	SYM(kernel_ready)
	beq.s	tc_out
	movem.l	d0-d7/a0-a6,-(sp)
	move.l	sp,-(sp)
	jsr	SYM(timer_tick)
	addq.l	#4,sp
	movem.l	(sp)+,d0-d7/a0-a6
tc_out:
	rte

| ---------------------------------------------------------------------
| CPU exceptions.  From user mode they become signals; from supervisor
| mode they go to the previous handler (TOS shows bombs).
| ---------------------------------------------------------------------
SYM(buserr_entry):
	move.w	#2,SYM(exc_vec)
	bra.s	group0
SYM(addrerr_entry):
	move.w	#3,SYM(exc_vec)
group0:
	tst.w	SYM(kernel_ready)
	beq	pass_old
	tst.w	SYM(cpu_level)
	bne.s	normalise
	| 68000 group 0 frame: fc.w addr.l ir.w sr.w pc.l -> sr at 8(sp)
	btst	#5,8(sp)
	bne	pass_old
	addq.l	#8,sp			| leave sr/pc
	bra	user_exc

SYM(illegal_entry):
	move.w	#4,SYM(exc_vec)
	bra.s	group12
SYM(zerodiv_entry):
	move.w	#5,SYM(exc_vec)
	bra.s	group12
SYM(chk_entry):
	move.w	#6,SYM(exc_vec)
	bra.s	group12
SYM(trapv_entry):
	move.w	#7,SYM(exc_vec)
	bra.s	group12
SYM(priv_entry):
	move.w	#8,SYM(exc_vec)
group12:
	tst.w	SYM(kernel_ready)
	beq	pass_old
	btst	#5,(sp)
	bne	pass_old
	tst.w	SYM(cpu_level)
	beq	user_exc
	| fall through: 68010+ frames may be format 2 (12 bytes)

| Turn any 68010+ exception frame into a plain format 0 frame so the
| common code (and signal delivery) only sees one layout.  The faulting
| instruction is abandoned; a handler that returns resumes at the PC
| the CPU reported.
normalise:
	btst	#5,(sp)
	bne	pass_old
	or.w	#0x0700,sr
	move.l	d0,SYM(exc_d0)
	move.l	a0,SYM(exc_a0)
	move.w	(sp),SYM(exc_sr)
	move.l	2(sp),SYM(exc_pc)
	move.w	6(sp),d0
	lsr.w	#8,d0
	lsr.w	#4,d0
	lea	fmt_size(pc),a0
	move.b	0(a0,d0.w),d0
	and.w	#0xff,d0
	add.w	d0,sp
	clr.w	-(sp)
	move.l	SYM(exc_pc),-(sp)
	move.w	SYM(exc_sr),-(sp)
	move.l	SYM(exc_a0),a0
	move.l	SYM(exc_d0),d0
user_exc:
	movem.l	d0-d7/a0-a6,-(sp)
	move.l	sp,-(sp)
	move.w	SYM(exc_vec),d0
	ext.l	d0
	move.l	d0,-(sp)
	jsr	SYM(exception_signal)
	addq.l	#8,sp
	bra	SYM(kreturn)

pass_old:
	subq.l	#4,sp
	move.l	a0,-(sp)
	move.w	SYM(exc_vec),a0
	add.l	a0,a0
	add.l	a0,a0
	add.l	#SYM(old_exc),a0
	move.l	(a0),4(sp)
	move.l	(sp)+,a0
	rts

| frame sizes in bytes for 68010/20/30/40 stack frame formats 0..15
fmt_size:
	.byte	8, 8, 12, 12, 16, 8, 8, 60, 58, 20, 32, 92, 8, 8, 8, 8
	.even

| ---------------------------------------------------------------------
| User mode signal return stub.  A handler is entered with this as its
| return address; the struct sigctx sits above the signal number.
| ---------------------------------------------------------------------
SYM(sig_tramp):
	addq.l	#4,sp			| drop signal number
	move.w	#0x11a,-(sp)		| Psigreturn
	trap	#1
	illegal				| not reached
SYM(sig_tramp_end):

	.bss
	.even
	.globl	SYM(exc_vec)
SYM(exc_vec):	.space	2
	.globl	SYM(super_count)
SYM(super_count):	.space	2
SYM(exc_sr):	.space	2
SYM(exc_pc):	.space	4
SYM(exc_d0):	.space	4
SYM(exc_a0):	.space	4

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
	.globl	SYM(timerc_entry), SYM(vbl_entry), SYM(ikbd_entry), SYM(kreturn)
	.globl	SYM(own_ikbd_entry)
	.globl	SYM(buserr_entry), SYM(addrerr_entry), SYM(illegal_entry)
	.globl	SYM(zerodiv_entry), SYM(chk_entry), SYM(trapv_entry)
	.globl	SYM(other_entry), SYM(resched_entry)
	.globl	SYM(priv_entry), SYM(linef_entry), SYM(nmi_entry)
	.globl	SYM(sig_tramp), SYM(sig_tramp_end)

| ---------------------------------------------------------------------
| Fast pass-through test shared by the trap entries.  We hand the call
| straight to the ROM when:
|   - the kernel is not running yet (kernel_ready == 0)
|   - the caller is in supervisor mode AND either we are already inside
|     ROM code (rom_depth != 0: the ROM calling itself, GEMDOS -> BIOS)
|     or it runs at raised IPL (interrupt handlers calling the BIOS)
| The TOS leaves IPL 3 behind in what it interrupts, so supervisor code at 1 to 3
| need not be an interrupt; it is left alone all the same, except in a program that
| has the machine (tos_traps): we must know what it tells the keyboard.
| The third exception: a program that has called Super() and waits for a key or the
| next picture.  In the ROM it would wait for all the others, too (OWN_TEST).
| A user mode caller is never ROM code or an interrupt handler, so its
| calls always come to the kernel.
| ---------------------------------------------------------------------
#define PASS_TEST(lbl, own)	\
	tst.w	SYM(kernel_ready);	\
	beq	lbl;			\
	btst	#5,(sp);		\
	beq.s	9f;			\
	tst.w	SYM(rom_depth);		\
	bne	lbl;			\
	btst	#2,(sp);		\
	bne	lbl;			\
	tst.w	SYM(tos_traps);		\
	bne.s	9f;			\
	btst	#0,(sp);		\
	bne	own;			\
	btst	#1,(sp);		\
	bne	own;			\
9:

| Supervisor mode at IPL 1 to 3, sp -> the exception frame: is it a function from
| 'first' to 'last', called by the program's own code?  Then to 'lbl'.
	.macro	OWN_TEST first, last, lbl
	movem.l	d0-d2/a0-a2,-(sp)
	lea	24+6(sp),a1
	tst.w	SYM(cpu_level)
	beq.s	8f
	addq.l	#2,a1
8:	move.w	(a1),d1
	sub.w	#\first,d1
	cmp.w	#\last-\first,d1
	bhi.s	7f
	move.l	24+2(sp),-(sp)
	jsr	SYM(own_code)
	addq.l	#4,sp
	bra.s	9f
7:	moveq	#0,d0
9:	tst.l	d0
	movem.l	(sp)+,d0-d2/a0-a2
	bne	\lbl
	.endm

| GEMDOS variant: never called from interrupt code, and a program in
| supervisor mode may well have raised the IPL itself (mintlib does
| while it reads the cookie jar), so only kernel_ready and ROM nesting
| matter here.
#define PASS_TEST1(lbl)		\
	tst.w	SYM(kernel_ready);	\
	beq	lbl;			\
	btst	#5,(sp);		\
	beq.s	9f;			\
	tst.w	SYM(rom_depth);		\
	bne	lbl;			\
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

| ---------------------------------------------------------------------
| ENTER / LEAVE: run the kernel on the process's own system stack, with
| its own copy of the caller's registers and exception frame.
|
| The caller may be in supervisor mode on a stack that is small, and that
| other processes use too.  The MultiTOS AES is: its trap #2 handler
| switches to a private stack, around Pexec it leaves only 128 bytes, and
| while a process waits in an AES call (Pmsg, Psemaphore) others run the
| AES on the same stack.  That works on MiNT because it copies the frame
| into the process structure and puts it back just before returning; the
| memory in between may be overwritten.  So we do the same: only the
| struct tframe goes on the caller's stack, the kernel works on a copy at
| the top of the system stack, and LEAVE writes that back.
|
| We stay on the current stack, without a copy, when it already is the
| system stack (an interrupt or a trap from kernel code), or when the
| system stack is in use and the code running now has a stack of its own
| (the ROM, or a Supexec function).  A trap from user mode always starts
| afresh.
|
| ENTER: sp -> tframe.  Afterwards a1 and 4(sp) = the tframe to use, and
|        (sp) = where it came from, or 0 if it was not copied.
|        Keeps a0, uses all the other registers.
| LEAVE: undoes it; sp -> the caller's tframe again.  Uses all registers.
| An interrupt at any point in either sees a consistent state: sp is
| inside the system stack before sysbusy is set and after it is cleared.
| ---------------------------------------------------------------------
#define ENTER				\
	move.l	sp,a1;			\
	move.l	SYM(curproc),a2;	\
	btst	#5,TF_SR(sp);		\
	beq.s	7f;			\
	move.l	sp,d0;			\
	sub.l	PR_SYSLO(a2),d0;	\
	cmp.l	#SYSSTACK_SIZE,d0;	\
	bls.s	8f;			\
	tst.w	PR_SYSBUSY(a2);		\
	bne.s	8f;			\
7:	move.l	PR_SYSTOP(a2),sp;	\
	move.w	#1,PR_SYSBUSY(a2);	\
	lea	-TF_FULL(sp),sp;	\
	movem.l	(a1),d0-d7/a2-a6;	\
	movem.l	d0-d7/a2-a6,(sp);	\
	movem.l	52(a1),d0-d3;		\
	movem.l	d0-d3,52(sp);		\
	move.l	sp,d0;			\
	move.l	d0,-(sp);		\
	move.l	a1,-(sp);		\
	move.l	d0,a1;			\
	bra.s	9f;			\
8:	move.l	a1,-(sp);		\
	clr.l	-(sp);			\
9:

| The format word at 66 exists only on the 68010 and up; on a 68000 the
| caller's arguments start there.
#define LEAVE				\
	move.l	(sp),d0;		\
	beq.s	8f;			\
	move.l	d0,a1;			\
	lea	8(sp),a2;		\
	movem.l	(a2),d0-d7/a3-a6;	\
	movem.l	d0-d7/a3-a6,(a1);	\
	movem.l	48(a2),d0-d3;		\
	movem.l	d0-d3,48(a1);		\
	move.w	64(a2),64(a1);		\
	tst.w	SYM(cpu_level);		\
	beq.s	7f;			\
	move.w	66(a2),66(a1);		\
7:	move.l	SYM(curproc),a0;	\
	clr.w	PR_SYSBUSY(a0);		\
	move.l	a1,sp;			\
	bra.s	9f;			\
8:	move.l	4(sp),sp;		\
9:

SYM(trap1_entry):
	PASS_TEST1(t1pass)
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t1a, t1b)
	cmp.w	#0x20,(a0)		| Super() is done right here
	beq	t1super
	ENTER
	move.l	a0,-(sp)
	move.l	a1,-(sp)
	jsr	SYM(dos_dispatch)
	addq.l	#8,sp
	move.l	4(sp),a1		| tframe
	move.l	d0,TF_D0(a1)
	bra	kexit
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
	move.l	a2,-(sp)
	clr.l	-(sp)
	move.l	d1,-(sp)
	jsr	SYM(super_stack)
	addq.l	#8,sp
	move.l	d0,d1
	move.l	SYM(curproc),a0
	move.l	(sp)+,PR_OLDSSP(a0)
	or.w	#0x0700,sr		| a real-time thread must not come in between: these two are there once
	move.l	d1,SYM(super_sp)
	move.w	#1,SYM(super_req)
	bra	do_super
3:	clr.l	TF_D0(sp)		| supervisor -> user
	pea	1.w
	move.l	d1,-(sp)
	jsr	SYM(super_stack)
	addq.l	#8,sp
	move.l	d0,d1
	or.w	#0x0700,sr		| a real-time thread must not come in between: these two are there once
	move.l	d1,SYM(super_sp)
	move.w	#2,SYM(super_req)
	bra	do_super

SYM(trap13_entry):
	PASS_TEST(t13pass, t13own)
t13go:
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t13a, t13b)
	ENTER
	move.l	a0,-(sp)
	move.l	a1,-(sp)
	jsr	SYM(bios_dispatch)
	addq.l	#8,sp
	move.l	4(sp),a1		| tframe
	move.l	d0,TF_D0(a1)
	bra	kexit
t13own:
	OWN_TEST 0, 2, t13go		| Getmpb, Bconstat, Bconin
t13pass:
	move.l	SYM(old_trap13),-(sp)
	rts

SYM(trap14_entry):
	PASS_TEST(t14pass, t14own)
t14go:
	movem.l	d0-d7/a0-a6,-(sp)
	ARGPTR(t14a, t14b)
	cmp.w	#38,(a0)		| Supexec() is done right here
	beq	t14super
	ENTER
	move.l	a0,-(sp)
	move.l	a1,-(sp)
	jsr	SYM(xbios_dispatch)
	addq.l	#8,sp
	move.l	4(sp),a1		| tframe
	move.l	d0,TF_D0(a1)
	bra	kexit
t14own:
	OWN_TEST 37, 37, t14go		| Vsync
t14pass:
	move.l	SYM(old_trap14),-(sp)
	rts

| ---------------------------------------------------------------------
| Supexec(f): f runs in supervisor mode where the caller's supervisor stack
| is, with the caller's registers, as with the TOS: startup codes find their
| variables through a4 in there (Lattice C, LINES.APP).  What it leaves in them,
| d0 excepted, does not get back.  Some programs run in there from the
| beginning to the end, with GEMDOS, dialogs and all.  So for the kernel this
| is the same as after Super(): the program's own code, not the ROM's.
| ---------------------------------------------------------------------
t14super:
	move.l	2(a0),a0
	pea	t14back(pc)		| f returns here
	move.l	a0,-(sp)
	movem.l	8(sp),d0-d7/a0-a6
	rts				| to f
t14back:
	move.l	d0,TF_D0(sp)
	bra	SYM(kreturn)

| ---------------------------------------------------------------------
| kreturn: common exit.  sp -> struct tframe.  kexit: the same after ENTER.
| kernel_exit() delivers signals, may reschedule, and may request a
| Super() stack switch through super_req / super_sp.
| ---------------------------------------------------------------------
SYM(kreturn):
	ENTER
kexit:
	move.l	4(sp),-(sp)		| tframe
	jsr	SYM(kernel_exit)
	addq.l	#4,sp
	LEAVE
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
| Programs for the ST that have hooked an interrupt call the old handler
| as a 68000 would: return address, sr, jump.  From the 68010 on there is
| a word more, with the number of the vector, and without it the rte takes
| the caller's stack for it.  So look whether it is there, and add it.
| ---------------------------------------------------------------------
	.macro	WHOLE vec
	tst.w	SYM(cpu_level)
	beq.s	9f
	cmp.w	#\vec,6(sp)
	beq.s	9f
	subq.l	#2,sp
	move.l	2(sp),(sp)
	move.w	6(sp),4(sp)
	move.w	#\vec,6(sp)
9:
	.endm

| ---------------------------------------------------------------------
| Timer C, 200 Hz.  Run the ROM handler first (it services the MFP,
| calls etv_timer for the AES, keyboard repeat ...) with a fake frame
| so it returns to us, then do our tick: timeouts, accounting and
| preemption.  The ROM handler clears the MFP in-service bit before it
| returns, so switching tasks afterwards is safe.
| ---------------------------------------------------------------------
SYM(timerc_entry):
	WHOLE	0x0114
	tst.w	SYM(tc_alone)		| VS_ALONE: the TOS's variables are not in order
	beq.s	2f
	addq.l	#1,0x4ba.w
	move.b	#0xdf,0xfffffa11.w
	bra.s	tc_back
2:
	tst.w	SYM(cpu_level)
	beq.s	1f
	move.w	#0x0114,-(sp)		| format 0, vector offset $114
1:	pea	tc_back(pc)
	move.w	sr,-(sp)
	move.l	SYM(old_timerc),-(sp)
	rts
tc_back:
	tst.w	SYM(kernel_ready)
	beq	tc_out
| Most ticks have nothing to do but to count.  That is done here, with little stack and few
| cycles: on an ST timer_tick() 200 times a second took a tenth of the processor.  It is
| called ten times a second (tick_left), and whenever it could have something to do.
	movem.l	d0/a0-a1,-(sp)
	subq.w	#1,SYM(tick_left)
	bmi	tc_all
	move.l	SYM(kbd_iorec),a1	| a key: con_checkkeys()
	move.w	8(a1),d0
	cmp.w	SYM(key_seen),d0
	bne	tc_all
	move.w	SYM(idling),d0
	or.w	SYM(sched_words),d0	| need_resched
	or.w	SYM(vs_tosfront),d0
	bne	tc_all
	move.l	SYM(curproc),d0
	beq	tc_all
	move.l	d0,a0
	tst.w	PR_STATE(a0)
	bne	tc_all
	tst.l	PR_SIGPENDING(a0)
	bne	tc_all
	tst.l	PR_LIMCPU(a0)
	bne	tc_all
	cmp.w	#1,PR_SLICE(a0)
	bgt.s	1f
	tst.l	SYM(rq_head)		| the end of its slice: does anybody wait?
	bne	tc_all
	move.w	#1,PR_HOG(a0)
	move.w	SYM(slices_base),d0
	add.w	d0,d0
	addq.w	#1,d0
	move.w	d0,PR_SLICE(a0)
1:
	tst.w	SYM(due_any)
	beq.s	1f
	move.l	SYM(ticks),d0
	addq.l	#1,d0
	sub.l	SYM(due_at),d0
	bpl	tc_all
1:	tst.w	SYM(ev_waiters)		| as ev_check() does
	beq.s	3f
	tst.w	SYM(ev_ended)
	bne.s	tc_all
	move.l	SYM(ev_shared),d0
	beq.s	2f
	move.l	d0,a1
	tst.w	(a1)
	bne.s	tc_all
2:	move.w	SYM(ev_keys),d0
	bmi.s	3f
	move.l	SYM(kbd_shift),a1
	sub.b	(a1),d0
	and.b	#15,d0
	bne.s	tc_all
	move.l	SYM(kbd_iorec),a1
	move.w	6(a1),d0
	cmp.w	8(a1),d0
	bne.s	tc_all
3:	addq.l	#1,SYM(ticks)
	subq.w	#1,PR_SLICE(a0)
	btst	#5,12(sp)
	bne.s	4f
	clr.w	PR_HOGS(a0)
	addq.l	#1,PR_USRTIME(a0)
	addq.l	#1,SYM(cpu0_user)
	movem.l	(sp)+,d0/a0-a1
	rte
4:	cmp.w	#HOG,PR_HOGS(a0)
	bge.s	5f
	addq.w	#1,PR_HOGS(a0)
5:	addq.l	#1,PR_SYSTIME(a0)
	addq.l	#1,SYM(cpu0_sys)
	movem.l	(sp)+,d0/a0-a1
	rte
tc_all:	movem.l	(sp)+,d0/a0-a1
	movem.l	d0-d7/a0-a6,-(sp)
	ENTER
	move.l	a1,-(sp)
	bsr	SYM(kbd_window)
	jsr	SYM(timer_tick)
	addq.l	#4,sp
	LEAVE
	movem.l	(sp)+,d0-d7/a0-a6
tc_out:
	rte

| Trap #2 while a real-time thread has interrupted somebody (rt_hold()): it has to wait until
| he is out of the AES or the VDI.  Or while it runs without its screen (vs_owed).
	.globl	SYM(trap2_entry)
SYM(trap2_entry):
	tst.l	SYM(rt_held)
	bne.s	2f
	tst.l	SYM(vs_owed)
	beq	1f
2:	movem.l	d0-d7/a0-a6,-(sp)
	ENTER
	jsr	SYM(rom_gate)
	LEAVE
	movem.l	(sp)+,d0-d7/a0-a6
1:	move.l	SYM(old_trap2),-(sp)
	rts

| Trace, on a 68000: back_soon() in sched.c has set the bit in the frame of a program that was
| in the ROM when somebody else should have had the processor.  Now it is back.
SYM(resched_entry):
	tst.w	SYM(kernel_ready)
	beq	SYM(other_entry)
	move.l	a0,-(sp)
	move.l	SYM(curproc),a0
	tst.w	PR_BACKSOON(a0)
	move.l	(sp)+,a0
	beq	SYM(other_entry)
	or.w	#0x0600,sr		| before the bit is cleared: a tick would set it again
	and.w	#0x7fff,(sp)
	btst	#5,(sp)			| its first instruction was a trap: after that one
	bne	1f
	movem.l	d0-d7/a0-a6,-(sp)
	ENTER
	move.l	a1,-(sp)
	jsr	SYM(back_now)
	addq.l	#4,sp
	LEAVE
	movem.l	(sp)+,d0-d7/a0-a6
1:	rte

| ---------------------------------------------------------------------
| VBL, once there are several screens (spr_vscreen(), sched.c): the TOS
| draws the mouse pointer now, on the one that is shown.
| ---------------------------------------------------------------------
SYM(vbl_entry):
	WHOLE	0x0070
	tst.w	SYM(screens)
	bne.s	1f
	move.l	SYM(old_vbl),-(sp)
	rts
1:	movem.l	d0-d2/a0-a2,-(sp)
	move.l	0x44e.w,-(sp)
	jsr	SYM(vs_vbl_in)
	move.l	d0,-(sp)
	move.l	SYM(vs_front),a0
	move.l	(a0),0x44e.w
	tst.w	SYM(cpu_level)
	beq.s	2f
	move.w	#0x0070,-(sp)		| format 0, vector offset $70
2:	pea	vbl_back(pc)
	move.w	sr,-(sp)
	move.l	SYM(old_vbl),-(sp)
	rts
vbl_back:
	tst.l	(sp)
	beq.s	1f
	jsr	SYM(vs_vbl_out)
1:	addq.l	#4,sp
	move.l	(sp)+,0x44e.w
	tst.w	SYM(vs_vblraw)
	beq.s	3f
	clr.w	SYM(vs_vblraw)
	move.b	SYM(vs_curlate),d0	| the mouse has moved meanwhile
	beq.s	3f
	clr.b	SYM(vs_curlate)
	move.l	SYM(vs_table),d1
	beq.s	3f
	move.l	d1,a0
	move.l	6(a0),a0		| ->curflag
	or.b	d0,(a0)
3:
	movem.l	(sp)+,d0-d2/a0-a2
	rte

| ---------------------------------------------------------------------
| Keyboard, mouse and MIDI: the TOS keeps the mouse within the limits of
| the screen, which must be those of the one that is shown.
| ---------------------------------------------------------------------
SYM(ikbd_entry):
	WHOLE	0x0118
	tst.w	SYM(screens)
	beq.s	1f
	tst.l	SYM(vs_devtab)
	beq.s	1f
	move.l	a0,-(sp)
	tst.w	SYM(vs_tosfront)	| tos_hotkey() looks at each key
	bne.s	2f
	move.l	SYM(vs_now),a0
	cmp.l	SYM(vs_front),a0
	bne.s	2f
	move.l	(sp)+,a0
1:	move.l	SYM(old_ikbd),-(sp)
	rts
2:	move.l	SYM(vs_devtab),a0
	move.l	(a0),-(sp)
	move.l	SYM(vs_front),a0
	move.l	4(a0),-(sp)
	move.l	SYM(vs_devtab),a0
	move.l	(sp)+,(a0)
	tst.w	SYM(cpu_level)
	beq.s	3f
	move.w	#0x0118,-(sp)		| format 0, vector offset
3:	pea	ikbd_back(pc)
	move.w	sr,-(sp)
	move.l	SYM(old_ikbd),-(sp)
	rts
ikbd_back:
	move.l	SYM(vs_devtab),a0
	move.l	(sp)+,(a0)
	tst.w	SYM(vs_vblraw)
	beq.s	5f
	move.l	SYM(vs_table),a0	| (there, as vs_devtab is)
	move.l	6(a0),a0		| ->curflag
	tst.b	(a0)
	beq.s	5f
	move.b	(a0),SYM(vs_curlate)
	clr.b	(a0)
5:	move.l	(sp)+,a0
	tst.w	SYM(vs_tosfront)
	beq.s	4f
	movem.l	d0-d2/a0-a2,-(sp)
	jsr	SYM(tos_hotkey)
	movem.l	(sp)+,d0-d2/a0-a2
4:	rte

| ikbdsys: the BIOS calls it when the keyboard's ACIA may have a byte.  Has one got lost?
	.globl	SYM(ikbdsys_entry)
SYM(ikbdsys_entry):
	tst.w	SYM(kbd_lost)
	bne.s	1f
	btst	#5,0xfffffc00.w
	bne.s	1f
	move.l	SYM(old_ikbdsys),-(sp)
	rts
1:	movem.l	d0-d2/a0-a2,-(sp)
	jsr	SYM(kbd_resync)
	tst.w	d0
	movem.l	(sp)+,d0-d2/a0-a2
	beq.s	2f
	move.l	SYM(old_ikbdsys),-(sp)
2:	rts

| kbd_window(): a byte from the keyboard or MIDI waits, and we are at IPL 6 or 7: let it in, but no
| timer tick.  Only where nothing is half done that an interrupt from there looks at.
	.globl	SYM(kbd_window)
SYM(kbd_window):
	btst	#4,0xfffffa01.w
	bne.s	2f
	move.w	sr,-(sp)
	or.w	#0x0700,sr
	move.b	0xfffffa15.w,d0
	bclr	#5,0xfffffa15.w			| Timer C keeps for later
	move.w	#0x2500,sr
	nop
	nop
	or.w	#0x0700,sr
	btst	#5,d0
	beq.s	1f
	bset	#5,0xfffffa15.w
1:	move.w	(sp)+,sr
2:	rts

| the same for a program in a TOS workspace that has its own handler
SYM(own_ikbd_entry):
	WHOLE	0x0118
	tst.w	SYM(cpu_level)
	beq.s	1f
	move.w	#0x0118,-(sp)
1:	pea	own_back(pc)
	move.w	sr,-(sp)
	move.l	SYM(own_ikbd),-(sp)
	rts
own_back:
	movem.l	d0-d2/a0-a2,-(sp)
	jsr	SYM(tos_keybyte)
	movem.l	(sp)+,d0-d2/a0-a2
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
	bne	normalise
	| 68000 group 0 frame: fc.w addr.l ir.w sr.w pc.l -> sr at 8(sp)
	btst	#5,8(sp)
	beq.s	1f
	movem.l	d0-d2/a0-a2,-(sp)
	move.l	24+10(sp),-(sp)
	move.w	4+24+8(sp),d0
	bsr	ask_super
	addq.l	#4,sp
	tst.l	d0
	movem.l	(sp)+,d0-d2/a0-a2
	beq	pass_old
1:	addq.l	#8,sp			| leave sr/pc
	bra	user_exc

| may the program be ended, although it is in supervisor mode?  d0.w: its sr,
| 4(sp): its pc.  Returns d0.
ask_super:
	move.l	4(sp),-(sp)
	ext.l	d0
	move.l	d0,-(sp)
	jsr	SYM(super_fault)
	addq.l	#8,sp
	rts

SYM(illegal_entry):
	move.w	#4,SYM(exc_vec)
	bra	group12
| ---------------------------------------------------------------------
| Level 7: SpriNTtoMac's "End the program that hangs".  A program cannot keep it
| out.  C says what to do: 0 nothing (or it has sent a signal), 1 end it here.
| ---------------------------------------------------------------------
SYM(nmi_entry):
	tst.w	SYM(kernel_ready)
	beq.s	1f
	movem.l	d0-d2/a0-a2,-(sp)
	move.l	24+2(sp),-(sp)
	move.w	4+24(sp),d0
	ext.l	d0
	move.l	d0,-(sp)
	jsr	SYM(nmi_stop)
	addq.l	#8,sp
	tst.l	d0
	movem.l	(sp)+,d0-d2/a0-a2
	beq.s	1f
	move.w	#31,SYM(exc_vec)
	tst.w	SYM(cpu_level)
	beq	user_exc
	bra	normal_go
1:	rte
| the traps and exceptions that nobody has a use for: the ROM's answer is that the
| whole machine stands still, or starts again
SYM(other_entry):
	move.w	#9,SYM(exc_vec)
	bra	group12
SYM(linef_entry):
	move.w	#11,SYM(exc_vec)
	bra	group12
SYM(zerodiv_entry):
	move.w	#5,SYM(exc_vec)
	bra	group12
SYM(chk_entry):
	move.w	#6,SYM(exc_vec)
	bra	group12
SYM(trapv_entry):
	move.w	#7,SYM(exc_vec)
	bra	group12
SYM(priv_entry):
	move.w	#8,SYM(exc_vec)
	| MOVE SR,<ea> is legal in user mode on the 68000 but privileged on
	| the 68010 and up.  TOS emulates it in its own handler, so pass it
	| on instead of killing the program with SIGPRIV.
	tst.w	SYM(cpu_level)
	beq	group12
	btst	#5,(sp)
	bne	group12
	movem.l	d0/a0,-(sp)
	move.l	10(sp),a0		| PC of the instruction
	move.w	(a0),d0
	and.w	#0xffc0,d0
	cmp.w	#0x40c0,d0		| move sr,<ea>
	movem.l	(sp)+,d0/a0		| leaves the flags alone
	beq	pass_old
group12:
	tst.w	SYM(kernel_ready)
	beq	pass_old
	tst.w	SYM(cpu_level)
	bne	normalise
	btst	#5,(sp)
	beq	user_exc
	bsr	super_too
	beq	pass_old
	bra	user_exc

| sp -> return address, then the frame.  Z: no
super_too:
	movem.l	d0-d2/a0-a2,-(sp)
	move.l	28+2(sp),-(sp)
	move.w	4+28(sp),d0
	bsr	ask_super
	addq.l	#4,sp
	tst.l	d0
	movem.l	(sp)+,d0-d2/a0-a2
	rts
	| fall through: 68010+ frames may be format 2 (12 bytes)

| Turn any 68010+ exception frame into a plain format 0 frame so the
| common code (and signal delivery) only sees one layout.  The faulting
| instruction is abandoned; a handler that returns resumes at the PC
| the CPU reported.
normalise:
	btst	#5,(sp)
	beq.s	1f
	bsr	super_too
	beq	pass_old
1:
normal_go:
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
	ENTER
	move.l	a1,-(sp)
	move.w	SYM(exc_vec),d0
	ext.l	d0
	move.l	d0,-(sp)
	jsr	SYM(exception_signal)
	addq.l	#8,sp
	bra	kexit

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

| ---------------------------------------------------------------------
| Where the function of a thread returns to, in user mode: what it returns
| is what spr_thread_join() gives.
| ---------------------------------------------------------------------
	.text
	.globl	SYM(thread_end)
SYM(thread_end):
	move.l	d0,-(sp)
	move.w	#0x1f9,-(sp)
	trap	#1

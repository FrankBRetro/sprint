; FTracker: the mixture. Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE)
;
;	long mix_run(const signed char *from, const signed char *table, void *to, int n, long step, long at, int how)
;
; n frames of a voice for one side. from: at most 32 KB from there on; at and step: 16.16; it gives back the new "at".
; how: 0 writes bytes, 1 adds them (table: what each byte is with this volume); 2 writes and 3 adds shorts (table: the volume itself).
; A frame is left and right, so "to" goes on by two of them.
; A 68000 needs 40 cycles for a byte that is written, and 48 for one that is added.
	xdef	_mix_run,_mix_fit
	section	text
_mix_run:
	movem.l	d2-d7/a2-a3,-(sp)
	movem.l	36(sp),a0-a2
	move.l	48(sp),d7		; n
	move.l	52(sp),d3		; step: d6 the whole bytes, d3 the part
	move.l	56(sp),d4		; at: d0 and d4
	move.l	60(sp),d5
	move.l	d4,d0
	clr.w	d0
	swap	d0
	move.l	d3,d6
	clr.w	d6
	swap	d6
	moveq	#0,d1
	cmp.w	#2,d5
	bhs	.shorts
	tst.w	d6
	bne.s	.each
	cmp.w	#$7000,d3		; each byte is heard for more than two frames,
	bhs.s	.each
	cmp.w	#$1000,d3		; and for less than 16
	bls.s	.each
	cmp.w	#32,d7
	bhs	.held
.each:
	move.w	d7,d2
	and.w	#15,d2			; the first round has fewer: into the middle of it
	lsr.w	#4,d7
	neg.w	d2
	and.w	#15,d2
	bne.s	.odd
	subq.w	#1,d7
	bmi	.done
.odd:	sub.w	d2,a2
	sub.w	d2,a2
	subq.l	#2,a2			; all places have an offset, so that all steps are as long: 14 and 16 bytes
	tst.w	d5
	bne	.add
	mulu	#14,d2
	jmp	.set(pc,d2.w)
.set:	rept	16
	move.b	(a0,d0.w),d1
	move.b	(a1,d1.w),REPTN*2+2(a2)
	add.w	d3,d4
	addx.w	d6,d0
	endr
	lea	32(a2),a2
	dbra	d7,.set
	bra	.done
.add:	mulu	#16,d2
	jmp	.plus(pc,d2.w)
.plus:	rept	16
	move.b	(a0,d0.w),d1
	move.b	(a1,d1.w),d2
	add.b	d2,REPTN*2+2(a2)
	add.w	d3,d4
	addx.w	d6,d0
	endr
	lea	32(a2),a2
	dbra	d7,.plus
	bra	.done
;
; The output is faster than the voice, as with 25 and 50 kHz.  Each byte is looked up once, and then written as often as it is heard: q times, or once
; more whenever the part runs over.  For each byte 66 cycles, and 12 for each frame of it or 16 if it is added, instead of 40 and 48 for each frame.
; Then d6 is 2 q, d3 the part of how many frames a byte has, d4 the part of when the next one comes, a3 where q writes begin.
.held:	move.w	d3,d0
	mulu	d7,d0
	moveq	#0,d2
	move.w	d4,d2
	add.l	d2,d0
	move.l	d0,-(sp)		; "at" when all is done
	moveq	#0,d6			; 2^32 / step
	not.w	d6
	divu	d3,d6
	move.w	d6,d2			; q
	move.w	#$ffff,d6
	divu	d3,d6
	move.w	d6,d3
	move.w	d2,d6
	neg.w	d4			; the first one has only what is left of it
	beq.s	.whole
	move.w	d4,d0
	mulu	d6,d0
	mulu	d3,d4
	clr.w	d4
	swap	d4
	add.l	d4,d0
	bra.s	.first
.whole:	move.w	d6,d0
	swap	d0
	move.w	d3,d0
.first:	subq.l	#1,d0
	move.w	d0,d4
	swap	d0
	addq.w	#1,d0
	cmp.w	d7,d0
	bls.s	.fits
	move.w	d7,d0
.fits:	sub.w	d0,d7
	subq.l	#2,a2
	move.w	d6,d2
	add.w	d6,d6
	add.w	d2,d2
	add.w	d2,d2
	tst.w	d5
	bne.s	.adds
	lea	.w0(pc),a3
	suba.w	d2,a3
	bra.s	.h0
.adds:	lea	.w1(pc),a3
	suba.w	d2,a3
	bra	.h1

.h0:	bsr	.some0
.round0:
	move.w	d6,d0			; so many bytes surely fit into the rest
	lsr.w	#1,d0
	addq.w	#1,d0
	moveq	#0,d5
	move.w	d7,d5
	divu	d0,d5
	subq.w	#1,d5
	bmi.s	.tail0
	move.l	a2,d0
	neg.l	d0
	bra.s	.g0
.more0:	move.b	d2,2(a2)
	addq.l	#2,a2
	dbra	d5,.g0
	bra.s	.end0
.g0:	move.b	(a0)+,d1
	move.b	(a1,d1.w),d2
	jmp	(a3)
	rept	16
	move.b	d2,32-REPTN*2(a2)
	endr
.w0:	adda.w	d6,a2
	add.w	d3,d4
	bcs.s	.more0
	dbra	d5,.g0
.end0:	add.l	a2,d0
	lsr.w	#1,d0
	sub.w	d0,d7
	bra.s	.round0
.tail0:
	move.w	d7,d0
	beq.s	.out0
	bsr.s	.some0
.out0:	move.l	(sp)+,d0
	movem.l	(sp)+,d2-d7/a2-a3
	rts
.some0:
	move.b	(a0)+,d1		; the next byte d0 times
	move.b	(a1,d1.w),d2
	bra.s	.s0
.t0:	move.b	d2,2(a2)
	addq.l	#2,a2
.s0:	dbra	d0,.t0
	rts

.h1:	bsr	.some1
.round1:
	move.w	d6,d0			; so many bytes surely fit into the rest
	lsr.w	#1,d0
	addq.w	#1,d0
	moveq	#0,d5
	move.w	d7,d5
	divu	d0,d5
	subq.w	#1,d5
	bmi.s	.tail1
	move.l	a2,d0
	neg.l	d0
	bra.s	.g1
.more1:	add.b	d2,2(a2)
	addq.l	#2,a2
	dbra	d5,.g1
	bra.s	.end1
.g1:	move.b	(a0)+,d1
	move.b	(a1,d1.w),d2
	jmp	(a3)
	rept	16
	add.b	d2,32-REPTN*2(a2)
	endr
.w1:	adda.w	d6,a2
	add.w	d3,d4
	bcs.s	.more1
	dbra	d5,.g1
.end1:	add.l	a2,d0
	lsr.w	#1,d0
	sub.w	d0,d7
	bra.s	.round1
.tail1:
	move.w	d7,d0
	beq.s	.out1
	bsr.s	.some1
.out1:	move.l	(sp)+,d0
	movem.l	(sp)+,d2-d7/a2-a3
	rts
.some1:
	move.b	(a0)+,d1		; the next byte d0 times
	move.b	(a1,d1.w),d2
	bra.s	.s1
.t1:	add.b	d2,2(a2)
	addq.l	#2,a2
.s1:	dbra	d0,.t1
	rts
.shorts:
	move.l	a1,d5
	cmp.w	#3,62(sp)
	beq.s	.more
	bra.s	.n1
.l1:	move.b	(a0,d0.w),d1
	ext.w	d1
	muls	d5,d1
	move.w	d1,(a2)
	addq.l	#4,a2
	add.w	d3,d4
	addx.w	d6,d0
.n1:	dbra	d7,.l1
	bra.s	.done
.l2:	move.b	(a0,d0.w),d1
	ext.w	d1
	muls	d5,d1
	add.w	d1,(a2)
	addq.l	#4,a2
	add.w	d3,d4
	addx.w	d6,d0
.more:	dbra	d7,.l2
.done:	swap	d0
	move.w	d4,d0
	movem.l	(sp)+,d2-d7/a2-a3
	rts

;	long mix_fit(long left, long step)	how many steps go into so many 1/4096 of a byte: left / (step + 1)
_mix_fit:
	move.l	4(sp),d0
	move.l	8(sp),d1
	addq.l	#1,d1
	divu	d1,d0
	bvs.s	.many
	and.l	#$ffff,d0
	rts
.many:	move.l	#$ffff,d0
	rts

;	long mix_div(long a, int b)	a / b, both above 0, b with 16 bits: two instructions of the processor instead of 32 rounds
	xdef	_mix_div
_mix_div:
	move.w	10(sp),d1
	move.l	d2,-(sp)
	moveq	#0,d0
	move.w	8(sp),d0
	divu	d1,d0
	move.w	d0,d2			; the high word of what comes out
	move.w	10(sp),d0		; behind the rest
	divu	d1,d0
	swap	d2
	move.w	d0,d2
	move.l	d2,d0
	move.l	(sp)+,d2
	rts

; void long_names(void): this program knows names of other forms than 8.3 (Pdomain)
	xdef	_long_names
_long_names:
	movem.l	d2/a2,-(sp)
	move.w	#1,-(sp)
	move.w	#$119,-(sp)
	trap	#1
	addq.l	#4,sp
	movem.l	(sp)+,d2/a2
	rts

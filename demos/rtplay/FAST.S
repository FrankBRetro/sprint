; RTPlay: two voices for one side of an STE, mixed by code that is made for just these two pitches.
; Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE)
;
; The unit is a block of 32 frames.  In a block a voice moves on by a whole number of bytes, k or k + 1, so that it is exactly where it has to be at
; the end of each.  For each pair of such numbers there is a piece of code (FAST.C keeps them) that fetches a byte only in the frames where a voice
; has a new one, adds the two only then, and writes.  Nothing is computed about the pitch while it plays: 12 cycles for each frame, 20 for each byte
; of a voice and 8 for each new sum.
;
;	a0, a1	where the two voices are	d0, d1	their volume tables, with the last byte as the low one
;	d2, d3	what these bytes are with the volume	d4	their sum	a2	scratch
;	a3	the output, every second byte	a6	where to go on	a5	FASTRUN	d5, d6	parts of a byte

	xdef	_fast_run,_fast_make
	section	text

FROM_A	equ	0		; struct FASTRUN in FAST.C
FROM_B	equ	4
TABLE_A	equ	8
TABLE_B	equ	12
PART_A	equ	16
PART_B	equ	18
STEP_A	equ	20		; only what is behind the point: the rest is in the choice of the code
STEP_B	equ	22
CODE	equ	24		; k and k', k and k' + 1, k + 1 and k', both + 1
COUNT	equ	40

; void fast_run(FASTRUN *f, char *to): COUNT blocks
_fast_run:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	48(sp),a5
	move.l	52(sp),a3
	movem.l	(a5),a0-a1
	movem.l	TABLE_A(a5),d0-d1
	move.l	d0,a2
	move.b	(a2),d2
	move.l	d1,a2
	move.b	(a2),d3
	move.b	d2,d4
	add.b	d3,d4
	move.w	PART_A(a5),d5
	move.w	PART_B(a5),d6
	lea	.next(pc),a6
.block:	moveq	#0,d7
	add.w	STEP_A(a5),d5
	addx.w	d7,d7
	add.w	STEP_B(a5),d6
	addx.w	d7,d7
	add.w	d7,d7
	add.w	d7,d7
	move.l	CODE(a5,d7.w),a4
	jmp	(a4)
.next:	lea	64(a3),a3
	subq.w	#1,COUNT(a5)
	bne.s	.block
	movem.l	a0-a1,(a5)
	movem.l	d0-d1,TABLE_A(a5)
	move.w	d5,PART_A(a5)
	move.w	d6,PART_B(a5)
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; short *fast_make(short *to, int a, int b): the code for a block in which the voices move on by a and b bytes.  Gives back its end
_fast_make:
	movem.l	d2-d7,-(sp)
	move.l	28(sp),a0
	move.w	34(sp),d0
	move.w	38(sp),d1
	moveq	#16,d2			; in the middle of a frame
	moveq	#16,d3
	moveq	#0,d4			; the frame, times two
.frame:	moveq	#0,d7
	add.w	d0,d2
	move.w	d2,d5
	and.w	#31,d2
	lsr.w	#5,d5
	beq.s	.b
	moveq	#1,d7
	moveq	#0,d6
	bsr.s	.skip
	move.w	#$1018,(a0)+		; move.b (a0)+,d0
	move.l	#$24401412,(a0)+	; move.l d0,a2 / move.b (a2),d2
.b:	add.w	d1,d3
	move.w	d3,d5
	and.w	#31,d3
	lsr.w	#5,d5
	beq.s	.sum
	moveq	#1,d7
	moveq	#1,d6
	bsr.s	.skip
	move.w	#$1219,(a0)+		; move.b (a1)+,d1
	move.l	#$24411612,(a0)+	; move.l d1,a2 / move.b (a2),d3
.sum:	tst.w	d7
	beq.s	.write
	move.l	#$1802d803,(a0)+	; move.b d2,d4 / add.b d3,d4
.write:	tst.w	d4
	bne.s	.far
	move.w	#$1684,(a0)+		; move.b d4,(a3)
	bra.s	.on
.far:	move.w	#$1744,(a0)+		; move.b d4,x(a3)
	move.w	d4,(a0)+
.on:	addq.w	#2,d4
	cmp.w	#64,d4
	bne.s	.frame
	move.w	#$4ed6,(a0)+		; jmp (a6)
	move.l	a0,d0
	movem.l	(sp)+,d2-d7
	rts
; d5 bytes further, of which the last one is fetched: over d5 - 1.  d6: a0 or a1
.skip:	subq.w	#1,d5
	beq.s	.none
	cmp.w	#8,d5
	bhi.s	.lea
	and.w	#7,d5
	ror.w	#7,d5
	or.w	#$5088,d5		; addq.l #x,a0
	or.w	d6,d5
	move.w	d5,(a0)+
.none:	rts
.lea:	tst.w	d6
	bne.s	.lea1
	move.w	#$41e8,(a0)+		; lea x(a0),a0
	move.w	d5,(a0)+
	rts
.lea1:	move.w	#$43e9,(a0)+
	move.w	d5,(a0)+
	rts

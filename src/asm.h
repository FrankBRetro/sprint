/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/* asm.h - helpers for the .S files (preprocessed by gcc) */

#ifndef SPRINT_ASM_H
#define SPRINT_ASM_H

/* a.out m68k-atari-mint prefixes C symbols with "_", the ELF
 * m68k-atari-mintelf toolchain does not.  gcc tells us which. */
#ifndef __USER_LABEL_PREFIX__
#define __USER_LABEL_PREFIX__ _
#endif
#define SPR_CAT2(a, b) a##b
#define SPR_CAT1(a, b) SPR_CAT2(a, b)
#define SYM(x) SPR_CAT1(__USER_LABEL_PREFIX__, x)

/* offsets into struct tframe (sprint.h) */
#define TF_D0   0
#define TF_A0   32
#define TF_SR   60
#define TF_PC   62
#define TF_FMT  66
#define TF_SIZE 60      /* the movem'd register block */
#define TF_FULL 68      /* all of it, with the format word */

/* offsets into struct context */
#define CTX_KSP 0
#define CTX_USP 4
#define CTX_FPU 8

/* offsets into struct proc (checked in sprint.h) */
#define PR_SYSLO   344
#define PR_SYSTOP  348
/* for the clock interrupt: timerc_entry */
#define PR_STATE      390
#define PR_SLICE      394
#define PR_SIGPENDING 418
#define PR_SYSTIME    616
#define PR_USRTIME    620
#define PR_LIMCPU     632
#define PR_HOGS       842
#define PR_BACKSOON   844
#define PR_HOG        416
#define HOG           20        /* ticks in supervisor mode: hog() in sched.c */
#define PR_SYSBUSY 352
#define PR_OLDSSP  354
#define SYSSTACK_SIZE 4096

#endif

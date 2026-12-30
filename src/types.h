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

/* types.h - basic types and error codes. No libc is used in the kernel. */

#ifndef SPRINT_TYPES_H
#define SPRINT_TYPES_H

typedef unsigned char  uchar;
typedef unsigned short ushort;
typedef unsigned long  ulong;
typedef signed char    schar;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define offsetof(t, m) __builtin_offsetof(t, m)
#define PACKED2 __attribute__((packed, aligned(2)))   /* TOS 16-bit alignment */
#define INLINE static __inline__
#define NORETURN __attribute__((noreturn))

/* ---- BIOS errors ---- */
#define E_OK      0L
#define ERROR    -1L
#define EDRVNR   -2L
#define EUNCMD   -3L
#define E_CRC    -4L
#define EBADRQ   -5L
#define E_SEEK   -6L
#define EMEDIA   -7L
#define ESECNF   -8L
#define EPAPER   -9L
#define EWRITF  -10L
#define EREADF  -11L
#define EWRPRO  -13L
#define E_CHNG  -14L
#define EUNDEV  -15L
#define EBADSF  -16L
#define EOTHER  -17L

/* ---- GEMDOS errors ---- */
#define EINVFN  -32L
#define EFILNF  -33L
#define EPTHNF  -34L
#define ENHNDL  -35L
#define EACCDN  -36L
#define EIHNDL  -37L
#define ENSMEM  -39L
#define EIMBA   -40L
#define EDRIVE  -46L
#define ENSAME  -48L
#define ENMFIL  -49L
#define ELOCKED -58L
#define ENSLOCK -59L
#define ERANGE  -64L
#define EINTRN  -65L
#define EPLFMT  -66L
#define EGSBF   -67L

/* ---- MiNT extended errors ----
 * Values follow the MiNT 1.x atarierr.h numbering.  If mintlib on your
 * toolchain maps any of these differently, change them here only. */
#define ELOOP   -80L
#define ETIMEDOUT -320L          /* these two as in MiNTnet */
#define EAGAIN  -326L
#define EPIPE   -81L
#define EINTR  -128L

#endif

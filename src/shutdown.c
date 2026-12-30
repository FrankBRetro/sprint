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

/*
 * shutdown.c - Shutdown() for a machine that is an emulator, like Hatari.
 */

#include "sprint.h"

long nf_ask(const char *name);

/* An illegal instruction on every real machine, so catch that.  Before any
 * vectors of ours are set. */
__asm__ (
    ".globl _nf_ask\n"
    "_nf_ask:\n\t"
    "move.l  4(sp),d1\n\t"
    "movem.l d2/a2,-(sp)\n\t"
    "move.l  0x10.w,a2\n\t"
    "move.w  sr,d2\n\t"
    "or.w    #0x0700,sr\n\t"
    "move.l  #1f,0x10.w\n\t"
    "move.l  sp,a1\n\t"
    "moveq   #0,d0\n\t"
    "move.l  d1,-(sp)\n\t"
    "clr.l   -(sp)\n\t"
    ".short  0x7300\n"
    "1:\tmove.l  a1,sp\n\t"
    "move.l  a2,0x10.w\n\t"
    "move.w  d2,sr\n\t"
    "movem.l (sp)+,d2/a2\n\t"
    "rts"
);

long nf_call(long id, ...);
__asm__ (
    ".globl _nf_call\n"
    "_nf_call:\n\t"
    ".short  0x7301\n\t"
    "rts"
);

/*
 * Shutdown(), as MiNT has it: 0: off, 1: start again, 2: that, and cold.  Only an
 * emulator can do that (native feature NF_SHUTDOWN).  A file system that keeps
 * changes for a while writes them when nothing has changed for two seconds, and
 * marks itself clean then (ext2/README.md): nobody must be there to go on.
 */
long s_hutdown(long how)
{
    static short chan;
    struct proc *p;
    long id = nf_ask("NF_SHUTDOWN");

    if (id <= 0)
        return EINVFN;
    if (how < 0 || how > 2)
        return ERANGE;
    if (curproc->euid)
        return EACCDN;
    for (p = proclist; p; p = p->gnext)
        if (p->pid > 0 && p != curproc && p->state != S_ZOMBIE)
            post_sig(p, SIGTERM);
    sleep_timeout(&chan, 100);
    if (xfs_any())
        sleep_timeout(&chan, 700);
    nf_call(id + how);
    for (;;)                            /* it takes the emulator a moment */
        sleep_timeout(&chan, 200);
}

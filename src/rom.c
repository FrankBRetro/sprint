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
 * rom.c - calling the TOS ROM.
 *
 * The ROM GEMDOS and BIOS are not re-entrant: they keep state in global
 * variables.  While any process is inside ROM code we:
 *   - forbid preemption (curproc->in_rom, checked by the timer tick)
 *   - bump rom_depth, so traps the ROM makes into itself (GEMDOS calls
 *     BIOS) go straight back to the ROM instead of into our dispatcher
 * Calls into ROM GEMDOS are additionally made under the big kernel lock
 * by their callers, so a process that sleeps never leaves ROM state
 * half-updated for another one.
 *
 * ROM GEMDOS sees the kernel's own basepage as the running process, so
 * every file the ROM opens is owned by the kernel; per-process handle
 * tables live in file.c.
 */

#include "sprint.h"

volatile short rom_depth;
long (*old_trap1)(void), (*old_trap13)(void), (*old_trap14)(void);
long (*old_timerc)(void);
void (*old_vbl)(void), (*old_ikbd)(void);
long (*old_exc[12])(void);

void rom_enter(void)
{
    ushort sr;

    if (rt_held || vs_owed)
        rom_gate();
    sr = spl7();
    if (curproc)
        curproc->in_rom++;
    rom_depth++;
    spl(sr);
}

/* the same for Supexec(): that is the program's own code, not the ROM */
void rom_enter_own(void)
{
    ushort sr = spl7();
    if (curproc)
        curproc->in_rom++;
    rom_depth++;
    spl(sr);
}

void rom_leave(void)
{
    ushort sr = spl7();
    rom_depth--;
    if (curproc)
        curproc->in_rom--;
    if (!rom_depth)
        wakeup(&rt_held);               /* rom_gate() */
    spl(sr);
}

static long rom_vcall(long (*h)(void), int setrun, const char *fmt,
                      __builtin_va_list ap)
{
    ushort args[24];
    short n = 0;
    long r;
    struct basepage *oldrun = NULL;

    while (*fmt && n < 22) {
        long v = __builtin_va_arg(ap, long);
        if (*fmt == 'l') {
            args[n++] = (ushort)(v >> 16);
            args[n++] = (ushort)v;
        } else {
            args[n++] = (ushort)v;
        }
        fmt++;
    }
    rom_enter();
    if (setrun && p_run) {
        oldrun = *p_run;
        *p_run = kbase;
    }
    r = rom_trapcall(h, args, n);
    if (setrun && p_run)
        *p_run = oldrun;
    rom_leave();
    return r;
}

long rom_dos(const char *fmt, ...)
{
    __builtin_va_list ap;
    long r;
    __builtin_va_start(ap, fmt);
    r = rom_vcall(old_trap1, 1, fmt, ap);
    __builtin_va_end(ap);
    return r;
}

long rom_bios(const char *fmt, ...)
{
    __builtin_va_list ap;
    long r;
    __builtin_va_start(ap, fmt);
    r = rom_vcall(old_trap13, 0, fmt, ap);
    __builtin_va_end(ap);
    return r;
}

long rom_xbios(const char *fmt, ...)
{
    __builtin_va_list ap;
    long r;
    __builtin_va_start(ap, fmt);
    r = rom_vcall(old_trap14, 0, fmt, ap);
    __builtin_va_end(ap);
    return r;
}

/* Forward a user's BIOS/XBIOS call unchanged.  We do not know the
 * argument layout of every function, so copy a generous fixed amount
 * of the caller's argument area; the ROM only reads what it needs. */
long rom_pass(short trapno, ushort *args)
{
    ushort copy[20];
    short i;
    long r;
    long (*h)(void) = trapno == 1 ? old_trap1 :
                      trapno == 13 ? old_trap13 : old_trap14;
    struct basepage *oldrun = NULL;

    for (i = 0; i < 20; i++)
        copy[i] = args[i];
    rom_enter();
    if (trapno == 1 && p_run) {
        oldrun = *p_run;
        *p_run = kbase;
    }
    r = rom_trapcall(h, copy, 20);
    if (trapno == 1 && p_run)
        *p_run = oldrun;
    rom_leave();
    return r;
}

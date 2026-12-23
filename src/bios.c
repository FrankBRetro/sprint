/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Frank C. Bullen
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
 * bios.c - BIOS (trap #13) and XBIOS (trap #14) dispatch.
 *
 * Character device calls on CON/AUX/PRN/MIDI are handled here so that
 * Bconin sleeps instead of spinning (other processes get the CPU) and
 * Bconout(2) honours console capture.  Disk calls take the big lock.
 * Everything else is forwarded to the ROM as it is; the ROM is not
 * re-entrant, so no process is preempted while inside it.
 */

#include "sprint.h"


static short char_dev(short d)
{
    return d >= 0 && d <= 3;
}

long bios_dispatch(struct tframe *tf, ushort *args)
{
    short fn = (short)args[0];
    short dev = (short)args[1];
    struct proc *p = curproc;
    struct tframe *otf = p->tf;
    long r;

    p->tf = tf;
    if (debug_level >= 4 && fn != 1 && fn != 3 && fn != 8) /* skip polls and output */
        kdebug(4, "%d: BIOS %d (%d) ...", p->pid, fn, dev);
    switch (fn) {
    case 1:                                 /* Bconstat */
        r = char_dev(dev) ? (con_instat(dev) ? -1L : 0) : rom_pass(13, args);
        break;
    case 2:                                 /* Bconin */
        if (char_dev(dev)) {
            p->kpreempt = 1;
            r = con_getc(dev);
            p->kpreempt = 0;
        } else {
            r = rom_pass(13, args);
        }
        break;
    case 3:                                 /* Bconout */
        if (dev == 2) {
            p->kpreempt = 1;
            con_putc(2, (short)args[2]);
            p->kpreempt = 0;
            r = -1;
        } else {
            r = rom_pass(13, args);
        }
        break;
    case 4:                                 /* Rwabs */
    case 7:                                 /* Getbpb */
    case 9:                                 /* Mediach */
        klock();
        r = rom_pass(13, args);
        kunlock();
        break;
    case 8:                                 /* Bcostat */
        r = char_dev(dev) ? (con_outstat(dev) ? -1L : 0) : rom_pass(13, args);
        break;
    default:
        r = rom_pass(13, args);
        break;
    }
    p->tf = otf;
    return r;
}

long xbios_dispatch(struct tframe *tf, ushort *args)
{
    short fn = (short)args[0];
    struct proc *p = curproc;
    struct tframe *otf = p->tf;
    long r;

    p->tf = tf;
    if (debug_level >= 4)
        kdebug(4, "%d: XBIOS %d (%x %x %x %x) ...", p->pid, fn,
               args[1], args[2], args[3], args[4]);
    switch (fn) {
    case 38: {                              /* Supexec */
        long (*f)(void) = (long (*)(void))(((ulong)args[1] << 16) | args[2]);
        extern long super_call(long (*f)(void), struct tframe *tf);
        rom_enter();                        /* no preemption inside */
        /* with the caller's registers, as TOS does: startup codes find
         * their variables through a4 in here (Lattice C, LINES.APP) */
        r = super_call(f, tf);
        rom_leave();
        break;
    }
    case 8: case 9: case 10: case 19:       /* floppy */
    case 42: case 43:                       /* DMAread/DMAwrite */
        klock();
        r = rom_pass(14, args);
        kunlock();
        break;
    default:
        r = rom_pass(14, args);
        break;
    }
    p->tf = otf;
    return r;
}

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
            if (dev == 4 && p->tosvs)           /* the keyboard */
                tos_ikbd((uchar)args[2]);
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

/* Setpalette, Setcolor, EsetColor, EsetPalette, VsetRGB: into the copy that
 * the AES has of the colour registers (16 words, on the TT 256, on the Falcon 256
 * longs) */
static void st_colour(short machine, short n, ushort c)
{
    ushort *w = vs_now->pal;
    ushort tt = (ushort)(((c & 0x777) << 1) | ((c >> 3) & 0x111));

    if (n < 0 || n > 15)
        return;
    if (machine == 3)
        ((ulong *)w)[n] = (((ulong)(tt >> 8) * 0x11) << 24) | ((ulong)(((tt >> 4) & 15) * 0x11) << 16)
                          | (ulong)((tt & 15) * 0x11);
    else
        w[n] = machine == 2 ? tt : c;
}

static long hidden_colours(short fn, ushort *args)
{
    static short machine = -1;
    ulong vdo = 0, *l;
    ushort *w;
    short i, n;

    if (machine < 0) {
        cookie_get(0x5F56444FUL /* _VDO */, &vdo);
        machine = (short)(vdo >> 16);
    }
    switch (fn) {
    case 6:
        w = *(ushort **)(args + 1);
        for (i = 0; i < 16; i++)
            st_colour(machine, i, w[i]);
        break;
    case 7:
        if ((short)args[2] != -1)
            st_colour(machine, (short)args[1], args[2]);
        break;
    case 83:
        if (machine == 2 && (short)args[2] != -1)
            ((ushort *)vs_now->pal)[args[1] & 255] = args[2];
        break;
    case 84:
        w = *(ushort **)(args + 3);
        for (i = (short)args[1], n = (short)args[2]; machine == 2 && i < 256 && n > 0; n--)
            ((ushort *)vs_now->pal)[i++] = *w++;
        break;
    case 93:
        l = *(ulong **)(args + 3);
        for (i = (short)args[1], n = (short)args[2]; machine == 3 && i < 256 && n > 0; n--, l++)
            ((ulong *)vs_now->pal)[i++] = ((*l << 8) & 0xffff0000UL) | (*l & 0xff);
        break;
    }
    return 0;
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
    if (vs_owed && (fn < 8 || fn > 82))      /* about the screen: Physbase, Setcolor, VsetMode... */
        rom_gate();
    switch (fn) {
    case 37:                                /* Vsync */
        if (p->tosvs || (tf->sr & SR_IPLMASK) > 0x0300) {
            r = rom_pass(14, args);
        } else {
            /* In the ROM nobody else would run until then, and if the program has a
             * VBL routine of its own the ROM would wait for ever */
            volatile ulong *frames = (volatile ulong *)0x466;
            ulong f = *frames, t = ticks;
            short n = 0;

            p->kpreempt = 1;
            while (*frames == f && ticks - t < HZ / 10 && (ticks != t || ++n < 20))
                __asm__ volatile ("stop #0x2300" ::: "memory");       /* the clock may be off, too */
            p->kpreempt = 0;
            r = 0;
        }
        break;
    case 38: {                              /* Supexec */
        long (*f)(void) = (long (*)(void))(((ulong)args[1] << 16) | args[2]);
        extern long super_call(long (*f)(void), struct tframe *tf);
        rom_enter_own();                    /* no preemption inside */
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
    case 22: case 23:                       /* Settime, Gettime */
        if (!clock_xbios(fn, args, &r))
            r = rom_pass(14, args);
        break;
    case 25:                                /* Ikbdws */
        if (p->tosvs) {
            uchar *s = *(uchar **)(args + 2);
            short n = (short)args[1];
            do
                tos_ikbd(*s++);
            while (--n >= 0);
        }
        r = rom_pass(14, args);
        break;
    case 6: case 7: case 83: case 84: case 93:
        /* colours: they are set when the workspace is shown again */
        if (screens && vs_now != vs_front && vs_now->pal) {
            r = hidden_colours(fn, args);
            break;
        }
        r = rom_pass(14, args);
        break;
    case 2: case 4: case 5: case 88:
        /* Physbase, Getrez, Setscreen, VsetMode from a program whose
         * workspace is not shown: about its own screen, not the monitor */
        if (screens && vs_now != vs_front) {
            r = 0;
            if (fn == 2)
                r = vs_now->base;
            else if (fn == 4)
                r = vs_now->rez;
            else if (fn == 88)
                r = vs_now->mode;
            else if (*(long *)(args + 1) != -1L && *(long *)(args + 1))
                V_BAS_AD = *(long *)(args + 1);
            break;
        }
        /* fall through */
    default:
        r = rom_pass(14, args);
        break;
    }
    p->tf = otf;
    return r;
}

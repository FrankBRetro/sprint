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
 * clock.c - the date after 1999 on machines without a clock chip.
 *
 * The ST and the STE keep the time in the keyboard, with two digits for the
 * year.  The ROM cannot write 2000 and later there, and reads every such year
 * as 2028; TOS 1.x does not look there at all when it starts.  GEMDOS itself
 * is right until 2107.
 *
 * So the keyboard's clock is ours: it is read once at the start, from then on
 * GEMDOS's clock counts, and whoever sets that sets the keyboard's too.  Years
 * below 80 are 20xx.  Machines with a clock chip are left to the ROM.
 */

#include "sprint.h"

static short ours;                      /* the time is in the keyboard */
volatile uchar clock_packet[8] __asm__("_clock_packet") __attribute__((used));
static ulong old_clockvec __asm__("_old_clockvec") __attribute__((used));

extern void clock_entry(void);
__asm__ (
    ".globl _clock_entry\n"
    "_clock_entry:\n\t"
    "move.l  a1,-(sp)\n\t"
    "lea     _clock_packet,a1\n\t"
    "move.b  1(a0),1(a1)\n\t"
    "move.b  2(a0),2(a1)\n\t"
    "move.b  3(a0),3(a1)\n\t"
    "move.b  4(a0),4(a1)\n\t"
    "move.b  5(a0),5(a1)\n\t"
    "move.b  6(a0),6(a1)\n\t"
    "move.b  (a0),(a1)\n\t"
    "st      7(a1)\n\t"                 /* it is there */
    "move.l  (sp)+,a1\n\t"
    "move.l  _old_clockvec,-(sp)\n\t"
    "rts"
);


static short bcd(uchar c)
{
    return (c >> 4) * 10 + (c & 15);
}

static uchar to_bcd(short n)
{
    return (uchar)(n / 10 << 4 | n % 10);
}


/* the keyboard's clock as GEMDOS has it: date << 16 | time, 0: no answer */
static ulong keyboard_time(void)
{
    static const uchar ask = 0x1c;
    ulong *kv = (ulong *)rom_xbios("w", 34), until;
    volatile uchar *p = clock_packet;
    short year;
    ushort sr;

    p[7] = 0;
    sr = spl7();
    old_clockvec = kv[5];
    kv[5] = (ulong)clock_entry;
    spl(sr);
    rom_xbios("wwl", 25, 0, (long)&ask);
    until = *(volatile ulong *)0x4ba + 40;          /* 200 ms */
    while (!p[7] && (long)(until - *(volatile ulong *)0x4ba) > 0)
        ;
    sr = spl7();
    kv[5] = old_clockvec;
    spl(sr);
    if (!p[7])
        return 0;
    if (p[0] == 0xfc)                   /* the ROMs leave the header out */
        p++;

    year = bcd(p[0]);
    if (year < 80)
        year += 100;
    return (ulong)((year - 80) << 9 | bcd(p[1]) << 5 | bcd(p[2])) << 16
           | (ushort)(bcd(p[3]) << 11 | bcd(p[4]) << 5 | bcd(p[5]) / 2);
}


static void set_keyboard(void)
{
    ushort d = (ushort)rom_dos("w", 0x2a), t = (ushort)rom_dos("w", 0x2c);
    static uchar cmd[7];

    cmd[0] = 0x1b;
    cmd[1] = to_bcd(((d >> 9) + 80) % 100);
    cmd[2] = to_bcd(d >> 5 & 15);
    cmd[3] = to_bcd(d & 31);
    cmd[4] = to_bcd(t >> 11);
    cmd[5] = to_bcd(t >> 5 & 63);
    cmd[6] = to_bcd((t & 31) * 2);
    rom_xbios("wwl", 25, 6, (long)cmd);
}


void clock_init(void)
{
    ulong mch = 0, rom, kbd;
    ushort d;

    cookie_get(0x5F4D4348UL /* _MCH */, &mch);
    if ((mch >> 16) > 1)
        return;
    rom = (ulong)rom_xbios("w", 23);
    kbd = keyboard_time();
    /* the same but for the year: that is where the ROM has it from */
    if (!kbd || ((rom ^ kbd) & 0x01ffffc0UL))
        return;
    ours = 1;
    d = (ushort)(kbd >> 16);
    if (!(d >> 5 & 15) || !(d & 31))
        return;                                     /* nobody has set it yet */
    rom_dos("ww", 0x2b, d);
    rom_dos("ww", 0x2d, (ushort)kbd);
    set_keyboard();
    kdebug(1, "clock: %d-%d-%d from the keyboard", (d >> 9) + 1980, d >> 5 & 15, d & 31);
}


/* Tsetdate, Tsettime: the ROM has told the keyboard, but the wrong year */
long clock_setdate(ushort d)
{
    long r = rom_dos("ww", 0x2b, d);

    if (ours && !r)
        set_keyboard();
    return r;
}

long clock_settime(ushort t)
{
    long r = rom_dos("ww", 0x2d, t);

    if (ours && !r)
        set_keyboard();
    return r;
}


/* Settime, Gettime of the XBIOS: 0: the ROM does it */
short clock_xbios(short fn, ushort *args, long *r)
{
    if (!ours)
        return 0;
    klock();
    if (fn == 23)
        *r = rom_dos("w", 0x2a) << 16 | (ushort)rom_dos("w", 0x2c);
    else
    {
        *r = 0;
        rom_dos("ww", 0x2b, args[1]);
        rom_dos("ww", 0x2d, args[2]);
        set_keyboard();
    }
    kunlock();
    return 1;
}

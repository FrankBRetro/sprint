/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026, 2027 Francis C Bullen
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
 * usclock.h - the clocks of an ST or STE without a clock chip: the one in the
 * keyboard, and the one with a battery in an UltraSatan.  For the kernel
 * (clock.c) and for SATCLOCK.PRG.  In supervisor mode only; times are as
 * GEMDOS has them, date << 16 | time.
 *
 * UltraSatan's commands and the way to talk to the DMA chip are those of
 * EmuTOS (bios/acsi.c, bios/clock.c), GPL v2 or later.
 */

#define HZ200           (*(volatile unsigned long *)0x4ba)
#define FLOCK_          (*(volatile short *)0x43e)
#define DSKBUF          (*(unsigned char **)0x4c6)
#define GPIP            (*(volatile unsigned char *)0xfffffa01)
#define DMA_DATA        (*(volatile unsigned short *)0xffff8604)
#define DMA_MODE        (*(volatile unsigned short *)0xffff8606)
#define DMA_BOTH        (*(volatile unsigned long *)0xffff8604)
#define DMA_ADR(n)      (*(volatile unsigned char *)(0xffff8609 + (n)))

#define M_WRITE         0x100
#define M_FDCS          0x80            /* as all drivers have it while the count is set */
#define M_COUNT         0x10
#define M_ACSI          0x08
#define M_A1            0x02

static volatile short us_id = -1;           /* where the UltraSatan is */
static volatile short us_ste;              /* the STE's DMA chip wants two words, the first STs' one long */


static unsigned char us_bcd(short n)
{
    return (unsigned char)(n / 10 << 4 | n % 10);
}

static inline short us_bin(unsigned char c)
{
    return (c >> 4) * 10 + (c & 15);
}


/* 0: it has answered */
static short us_wait(short ticks)
{
    unsigned long until = HZ200 + ticks;

    while ((long)(until - HZ200) > 0)
        if (!(GPIP & 0x20))
            return 0;
    return (GPIP & 0x20) != 0;          /* another program may have had the time */
}

static void us_pause(void)              /* more than 15 microseconds */
{
    short i;

    for (i = 0; i < 16; i++)
        (void)GPIP;
}

static void us_byte(unsigned char c, unsigned short mode)
{
    if (us_ste)
    {
        DMA_DATA = c;
        __asm__ volatile ("nop");
        DMA_MODE = mode;
    }
    else
        DMA_BOTH = (unsigned long)c << 16 | mode;
}


/* One sector between the device and DSKBUF: 0, the device's status, or -1 */
static short us_command(short id, const char *cmd, short len, short write)
{
    unsigned short mode = write ? M_WRITE | M_FDCS : M_FDCS;
    unsigned long a = (unsigned long)DSKBUF, until = HZ200 + 600;
    short i, r = -1;

    while (FLOCK_)                      /* the floppy, or a disk driver */
        if ((long)(until - HZ200) <= 0)
            return -1;
    FLOCK_ = -1;
    us_pause();
    until = HZ200 + 2;                  /* 5 ms between two commands */
    while ((long)(until - HZ200) > 0)
        ;

    DMA_ADR(4) = (unsigned char)a;
    DMA_ADR(2) = (unsigned char)(a >> 8);
    DMA_ADR(0) = (unsigned char)(a >> 16);
    DMA_MODE = (mode | M_COUNT) ^ M_WRITE;
    us_pause();
    DMA_MODE = mode | M_COUNT;
    us_pause();
    DMA_DATA = 1;

    mode |= M_ACSI;
    DMA_MODE = mode;
    mode |= M_A1;
    for (i = 0; i < len - 1; i++)
    {
        us_byte((unsigned char)cmd[i] | (i ? 0 : id << 5), mode);
        if (us_wait(20))
            goto out;
    }
    us_byte((unsigned char)cmd[i], mode & 0xff00);
    if (us_wait(600))
        goto out;
    DMA_MODE = mode & ~M_WRITE;
    r = DMA_DATA & 0xff;
out:
    DMA_MODE = M_FDCS;
    FLOCK_ = 0;
    return r;
}


/* Looks for it.  A device that is not there costs 0.1 s; without a hard disk nobody is asked. */
static short us_find(void)
{
    static const char inquiry[6] = { 0x12, 0, 0, 0, 32, 0 };
    const unsigned char *b = DSKBUF;
    short i, k;

    us_id = -1;
    if (!(*(unsigned long *)0x4c2 & 0xfffcUL))
        return 0;
    for (i = 0; i < 8; i++)
    {
        for (k = 0; k < 32; k++)
            DSKBUF[k] = 0;
        if (!us_command(i, inquiry, 6, 0) && b[8] == 'J' && b[9] == 'O' && b[10] == 'O' && b[11] == 'K'
            && b[12] == 'I' && b[13] == 'E')
        {
            us_id = i;
            return 1;
        }
    }
    return 0;
}


/* Its time; 0: none, or nobody has set it since the battery came in */
static unsigned long us_read(void)
{
    unsigned char *b = DSKBUF;

    if (us_id < 0)
        return 0;
    b[0] = 0;
    if (us_command(us_id, "\x1f USRdClRTC", 11, 0) || b[0] != 'R' || b[1] != 'T' || b[2] != 'C')
        return 0;
    if (b[3] < 20 || b[3] > 99 || b[4] < 1 || b[4] > 12 || b[5] < 1 || b[5] > 31
        || b[6] > 23 || b[7] > 59 || b[8] > 59)
        return 0;
    return (unsigned long)((b[3] + 20) << 9 | b[4] << 5 | b[5]) << 16
           | (unsigned short)(b[6] << 11 | b[7] << 5 | b[8] >> 1);
}


/* 0: it has taken it */
static short us_write(unsigned long dt)
{
    unsigned short d = dt >> 16, t = (unsigned short)dt;
    unsigned char *b = DSKBUF;
    short i;

    if (us_id < 0 || (d >> 9) < 20 || (d >> 9) > 119)   /* it has 2000 to 2099 */
        return -1;
    if (us_read() == dt)                /* as it is: a write would only cost it the odd second */
        return 0;
    for (i = 0; i < 512; i++)
        b[i] = 0;
    b[0] = 'R';
    b[1] = 'T';
    b[2] = 'C';
    b[3] = (d >> 9) - 20;
    b[4] = d >> 5 & 15;
    b[5] = d & 31;
    b[6] = t >> 11;
    b[7] = t >> 5 & 63;
    b[8] = (t & 31) * 2;
    return us_command(us_id, "\x1f USWrClRTC", 11, 1);
}


/* ---- the keyboard's clock: two digits for the year, and below 80 it is 20xx ---- */

#ifndef US_NO_READ_KEYBOARD
static unsigned long us_from_packet(const volatile unsigned char *p)
{
    short year;

    if (p[0] == 0xfc)                   /* the ROMs leave the header out */
        p++;
    year = us_bin(p[0]);
    if (year < 80)
        year += 100;
    return (unsigned long)((year - 80) << 9 | us_bin(p[1]) << 5 | us_bin(p[2])) << 16
           | (unsigned short)(us_bin(p[3]) << 11 | us_bin(p[4]) << 5 | us_bin(p[5]) / 2);
}
#endif

/* the seven bytes that set it */
static void us_to_packet(unsigned char *cmd, unsigned long dt)
{
    unsigned short d = dt >> 16, t = (unsigned short)dt;

    cmd[0] = 0x1b;
    cmd[1] = us_bcd(((d >> 9) + 80) % 100);
    cmd[2] = us_bcd(d >> 5 & 15);
    cmd[3] = us_bcd(d & 31);
    cmd[4] = us_bcd(t >> 11);
    cmd[5] = us_bcd(t >> 5 & 63);
    cmd[6] = us_bcd((t & 31) * 2);
}

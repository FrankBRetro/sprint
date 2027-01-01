/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen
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
 * blanker.c - BLANKER.PRG, for the AUTO folder of an ST or STE: a dark screen
 * when nobody has touched keyboard, mouse or joystick for some minutes.
 * BLANKER.CPX (acc/blanker.c) has its settings.
 *
 * In colour all registers of the palette become 0; what a program writes there
 * meanwhile is kept for later.  In monochrome the shifter shows a black
 * picture of ours.  The first byte from the keyboard processor brings all of
 * it back at once, still in its interrupt: nobody who reads the colours after
 * a key finds ours.
 */
struct bp
{
    char *lowtpa, *hitpa, *tbase;
    long tlen;
    char *dbase;
    long dlen;
    char *bbase;
    long blen;
};

typedef unsigned long ulong;
typedef unsigned short ushort;
typedef unsigned char uchar;

#include "blanker.h"

__asm__(
"       .text\n"
"       .globl  _start\n"
"_start:\n"
"       move.l  4(%sp),%a0\n"
"       lea     stack_end,%sp\n"
"       move.l  %a0,-(%sp)\n"
"       jsr     _program\n"
"       clr.w   -(%sp)\n"
"       trap    #1\n"

/* in the VBL queue; the CPX finds our settings by what is in front of it */
"       .ascii  \"XBRASBlk\"\n"
"       .long   _set\n"
"_vbl:  jmp     _frame\n"

/* ikbdsys: a byte from the keyboard processor, or only one from MIDI */
"       .ascii  \"XBRASBlk\"\n"
"_old:  .long   0\n"
"_byte: btst    #0,0xfffffc00.w\n"
"       jeq     1f\n"
"       movem.l %d0-%d1/%a0-%a1,-(%sp)\n"
"       jsr     _touched\n"
"       movem.l (%sp)+,%d0-%d1/%a0-%a1\n"
"1:     move.l  _old,-(%sp)\n"
"       rts\n"
"       .globl  _vbl,_old,_byte\n"
);
extern long vbl, old, byte;

#define TRAP(n, push, size, args...) ({ register long r __asm__("d0"); \
    __asm__ volatile (push "trap #" #n "\n\t" "lea " #size "(%%sp),%%sp" : "=r"(r) : args : \
    "d1", "d2", "a0", "a1", "a2", "cc", "memory"); r; })

#define HZ200   (*(volatile ulong *)0x4ba)
#define PALETTE ((volatile ushort *)0xffff8240)
#define REG(a)  (*(volatile uchar *)(0xffff8200 + (a)))

volatile BLANKER set __attribute__((used)) = { 1, 5, 0, 0 };
static volatile ulong since;            /* the last time that somebody was there */
static volatile short dark;             /* 1: colours, 2: monochrome */
static ushort colour[16];
static volatile ushort mask;
static uchar base[3], wide, fine;
static volatile ulong picture;                   /* monochrome: 32000 black bytes */
static volatile short ste;


static void base_is(ulong a)
{
    REG(0x01) = (uchar)(a >> 16);
    REG(0x03) = (uchar)(a >> 8);
    if (ste)
        REG(0x0d) = (uchar)a;           /* last: the others clear it */
}

/* dark, and it stays so whatever a program does */
static void hold(short first)
{
    short i;

    if (dark == 1)
    {
        for (i = 0; i < 16; i++)
        {
            ushort c = PALETTE[i] & mask;

            if (c || first)
            {
                colour[i] = c;
                PALETTE[i] = 0;
            }
        }
        return;
    }
    if (!first && REG(0x01) == (uchar)(picture >> 16) && REG(0x03) == (uchar)(picture >> 8))
        return;
    colour[0] = PALETTE[0];             /* bit 0: black on white */
    PALETTE[0] = 1;
    base[0] = REG(0x01);
    base[1] = REG(0x03);
    if (ste)
    {
        base[2] = REG(0x0d);
        wide = REG(0x0f);
        fine = REG(0x65);
        REG(0x0f) = 0;
        REG(0x65) = 0;
    }
    base_is(picture);
}

static void wake(void)
{
    short i, was = dark;

    dark = 0;
    if (was == 1)
        for (i = 0; i < 16; i++)
            PALETTE[i] = colour[i];
    else if (was == 2)
    {
        PALETTE[0] = colour[0];
        base_is((ulong)base[0] << 16 | base[1] << 8 | base[2]);
        if (ste)
        {
            REG(0x0f) = wide;
            REG(0x65) = fine;
        }
    }
}

/* in the keyboard's interrupt */
void __attribute__((used)) touched(void)
{
    since = HZ200;
    if (dark)
        wake();
}

/* in each VBL */
void __attribute__((used)) frame(void)
{
    ushort sr;

    __asm__ volatile ("move.w %%sr,%0\n\tor.w #0x700,%%sr" : "=d"(sr) : : "cc", "memory");
    if (dark)
        hold(0);
    else if (set.now ? (long)(HZ200 - set.now) >= 0 : set.on && HZ200 - since >= set.minutes * 12000UL)
    {
        short high = (REG(0x60) & 3) == 2;

        set.now = 0;
        since = HZ200;
        if (!high || picture)
        {
            dark = 1 + high;
            hold(1);
        }
    }
    __asm__ volatile ("move.w %0,%%sr" : : "d"(sr) : "cc", "memory");
}


static volatile short mono;
static volatile long there;                      /* what is in the way, 0: nothing */

static long look(void)
{
    long *c = *(long **)0x5a0, **q = *(long ***)0x456;
    short i, n = *(short *)0x454;

    for (; c && *c; c += 2)
        if (*c == 0x5F4D4348L)
        {
            ste = (c[1] >> 16) == 1;
            if ((c[1] >> 16) > 1)
                there = (long)"only for the ST and STE\r\n";
        }
    mask = ste ? 0xfff : 0x777;
    for (i = 0; i < n; i++)
        if (q[i] && !((long)q[i] & 1) && q[i][-3] == 0x58425241L && q[i][-2] == 0x53426C6BL)
            there = (long)"is there already\r\n";
    mono = (REG(0x60) & 3) == 2;
    return 0;
}

static long hook(void)
{
    long **q = *(long ***)0x456;
    short i, n = *(short *)0x454;
    ushort sr;

    since = HZ200;
    for (i = 1; i < n && q[i]; i++)     /* the first one is the AES's */
        ;
    if (i == n)
        return -1;
    __asm__ volatile ("move.w %%sr,%0\n\tor.w #0x700,%%sr" : "=d"(sr) : : "cc", "memory");
    old = ((long *)there)[8];
    ((long *)there)[8] = (long)&byte;
    q[i] = &vbl;
    __asm__ volatile ("move.w %0,%%sr" : : "d"(sr) : "cc", "memory");
    return 0;
}

static void say(const char *s)
{
    TRAP(1, "move.l %1,-(%%sp)\n\tmove.w #9,-(%%sp)\n\t", 6, "r"(s));
}

static long in_super(long (*f)(void))
{
    return TRAP(14, "move.l %1,-(%%sp)\n\tmove.w #38,-(%%sp)\n\t", 6, "r"(f));
}

char stack[1024] __attribute__((aligned(2)));
__asm__(".globl stack_end\n .set stack_end,_stack+1024\n");

void program(struct bp *bp)
{
    long size = 256 + bp->tlen + bp->dlen + bp->blen, i;

    say("\r\nBlanker 1.0: ");
    in_super(look);
    if (there)
    {
        say((const char *)there);
        return;
    }
    if (mono)                           /* a monochrome monitor stays one */
    {
        picture = ((ulong)bp + size + 255) & ~255UL;
        size = picture + 32000 - (ulong)bp;
    }
    if (TRAP(1, "move.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tclr.w -(%%sp)\n\tmove.w #0x4a,-(%%sp)\n\t", 12, "r"(bp), "r"(size)))
        return;
    for (i = 0; picture && i < 32000; i += 4)
        *(long *)(picture + i) = -1;
    there = TRAP(14, "move.w %1,-(%%sp)\n\t", 2, "d"((short)34));
    if (in_super(hook))
    {
        say("no room in the VBL queue\r\n");
        return;
    }
    say("after 5 minutes, or as BLANKER.CPX says\r\n");
    TRAP(1, "clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x31,-(%%sp)\n\t", 8, "r"(size));
}

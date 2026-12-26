/*
 * fullscr.c: a GEM program that goes full screen under SpriNT, and comes back.
 * Copyright (C) 2026 Francis C Bullen.  MIT licence.
 *
 * F in its window: full screen, 320 x 200 in 16 colours.  There it has the
 * keyboard's interrupt, writes to the shifter's registers and is in supervisor
 * mode all the time, as games and emulators do.  F10 or Undo: back.
 * Control-Alternate-1 to 9 always works, too.  FULLSCR.TXT says what happened.
 */
#include <stdio.h>
#include <string.h>
#include <osbind.h>
#include <mint/falcon.h>
#include <mint/mintbind.h>
#include "sprfull.h"

#define R8(a)   (*(volatile unsigned char *)(a))
#define R16(a)  (*(volatile unsigned short *)(a))

static short control[5], global[16], in[16], out[16];
static long ai[8], ao[8];
static void *pb[6] = { control, global, in, out, ai, ao };

static short aes(int op, int ni, int no, int na)
{
    control[0] = op;
    control[1] = ni;
    control[2] = no;
    control[3] = na;
    control[4] = 0;
    __asm__ volatile ("move.l %0,d1\n\tmove.w #200,d0\n\ttrap #2"
                      :: "g"(pb) : "d0", "d1", "d2", "a0", "a1", "a2", "memory", "cc");
    return out[0];
}

static short shel_write(short a, short b, short c, void *cmd, void *tail)
{
    in[0] = a;
    in[1] = b;
    in[2] = c;
    ai[0] = (long)cmd;
    ai[1] = (long)tail;
    return aes(121, 3, 1, 2);
}

/* ---- the machine is ours --------------------------------------------------- */

static volatile unsigned char down[128];     /* is pressed now */
static volatile unsigned char hit[128];      /* was pressed, however short */
static long buffer[2];
static FILE *f;

/* keys only: 'packets' of the mouse and the joysticks are not taken apart here */
__asm__ (
    "_ikbd_irq:\n\t"
    "movem.l d0/a0,-(sp)\n"
    "1:\tbtst   #7,0xfffffc00.w\n\t"
    "jeq     2f\n\t"
    "moveq   #0,d0\n\t"
    "move.b  0xfffffc02.w,d0\n\t"
    "lea     _down,a0\n\t"
    "bclr    #7,d0\n\t"
    "seq     (a0,d0.w)\n\t"
    "jne     2f\n\t"
    "lea     _hit,a0\n\t"
    "st      (a0,d0.w)\n"
    "2:\tbtst   #7,0xfffffc04.w\n\t"
    "jeq     3f\n\t"
    "move.b  0xfffffc06.w,d0\n"
    "3:\tbtst   #4,0xfffffa01.w\n\t"
    "jeq     1b\n\t"
    "move.b  #0xbf,0xfffffa11.w\n\t"
    "movem.l (sp)+,d0/a0\n\t"
    "rte"
);
extern void ikbd_irq(void);

static void bar(long base, short y, short colour)
{
    unsigned short *p = (unsigned short *)(base + y * 160L);
    short i, k;

    for (i = 0; i < 20; i++)
        for (k = 0; k < 4; k++)
            *p++ = (colour >> k & 1) ? 0xffff : 0;
}

/* returns the number of pictures, or -1: not possible */
static long full(void)
{
    static const unsigned short pal[16] = { 0x000, 0x700, 0x730, 0x770, 0x470, 0x070, 0x074, 0x077,
                                            0x047, 0x007, 0x407, 0x707, 0x704, 0x333, 0x555, 0x777 };
    unsigned short old[16];
    void *vec;
    long sp, n = 0, base;
    short i, y = 0, page = 0, ws = 0;
    long jar;
    short sprint = 0, vdo = 0, mode = 0;        /* ST low */

    sp = Super(0L);
    for (jar = *(long *)0x5a0; jar && *(long *)jar; jar += 8)
        if (*(long *)jar == SPR_COOKIE)
            sprint = 1;
        else if (*(long *)jar == 0x5f56444fL)   /* _VDO */
            vdo = *(short *)(jar + 4);
    Super((void *)sp);
    if (vdo == 3)                       /* Falcon: the same as a VsetMode() value */
    {
        /* ask for the monitor: the mode of a screen without VIDEL does not say */
        mode = (VgetMonitor() == 2) ? 0x192 : 0x82 | (VsetMode(-1) & 0x20);
    }

    /* 1. before anything is touched */
    if (sprint)
    {
        ws = spr_full(mode);
        fprintf(f, "workspace %d, Getrez %d, screen %lx\n", ws, Getrez(), (long)Physbase());
        if (!ws)
            return -1;
    }

    /* 2. what the program did without SpriNT too */
    sp = Super(0L);
    Vsync();
    for (i = 0; i < 16; i++)
    {
        old[i] = R16(0xffff8240L + 2 * i);
        R16(0xffff8240L + 2 * i) = pal[i];
    }
    memset((void *)down, 0, sizeof(down));
    memset((void *)hit, 0, sizeof(hit));
    Bconout(4, 0x12);                   /* no mouse */
    vec = (void *)Setexc(0x46, ikbd_irq);
    while (!hit[0x44] && !hit[0x61])
    {
        base = buffer[page];
        for (i = 0; i < 200; i++)
            bar(base, i, (i + y) >> 3 & 15);
        R8(0xffff8201L) = (unsigned char)(base >> 16);
        R8(0xffff8203L) = (unsigned char)(base >> 8);
        page ^= 1;
        y++;
        n++;
        if (sprint)
            spr_nap(20);                /* 3. wait like this, not in a loop */
        else
            Vsync();
    }
    while (down[0x44] || down[0x61])    /* until the key is up */
        if (sprint)
            spr_nap(5);
    Setexc(0x46, vec);
    Bconout(4, 0x08);
    for (i = 0; i < 16; i++)
        R16(0xffff8240L + 2 * i) = old[i];
    Super((void *)sp);

    /* 4. when all is as it was */
    if (sprint)
        fprintf(f, "back %d\n", spr_window());

    return n;
}

int main(void)
{
    static char title[] = " Full screen: F ";
    static char mem[2 * 32000L + 512];
    static struct { short n, h, t; unsigned short type, flags, state; long spec; short x, y, w, h2; }
        white = { -1, -1, -1, 20, 0x20, 0, 0x70, 0, 0, 2000, 1000 };
    short wh, msg[8], ev, what;
    long n;

    if (aes(10, 0, 1, 0) < 0)
        return 1;
    f = fopen("FULLSCR.TXT", "w");
    if (!f)
        return 1;
    setvbuf(f, NULL, _IONBF, 0);
    buffer[0] = ((long)mem + 255) & ~255L;
    buffer[1] = buffer[0] + 32000L;

    in[0] = 0x0b;
    in[1] = 40; in[2] = 50; in[3] = 300; in[4] = 80;
    wh = aes(100, 5, 1, 0);
    in[0] = wh;
    in[1] = 2;
    in[2] = (long)title >> 16;
    in[3] = (short)(long)title;
    aes(105, 6, 1, 0);
    in[0] = wh;
    in[1] = 40; in[2] = 50; in[3] = 300; in[4] = 80;
    aes(101, 5, 1, 0);
    in[0] = 0;
    aes(78, 1, 1, 1);

    for (;;)
    {
        memset(in, 0, sizeof(in));
        in[0] = 0x11;
        ai[0] = (long)msg;
        what = aes(25, 16, 7, 1);
        if ((what & 1) && ((out[5] & 0xdf) == 'F'))
        {
            n = full();
            fprintf(f, "%ld pictures\n", n);
        }
        if (!(what & 0x10))
            continue;
        if (msg[0] == 22)
            break;
        in[0] = wh;
        switch (msg[0])
        {
        case 21:
            in[1] = 10;
            aes(105, 6, 1, 0);
            break;
        case 28:
            in[1] = 5;
            memcpy(in + 2, msg + 4, 8);
            aes(105, 6, 1, 0);
            break;
        case 20:
            in[0] = 1;
            aes(107, 1, 1, 0);
            for (ev = 11; ; ev = 12)
            {
                in[0] = wh;
                in[1] = ev;
                aes(104, 2, 5, 0);
                if (!out[3] || !out[4])
                    break;
                in[0] = in[1] = 0;
                memcpy(in + 2, out + 1, 8);
                ai[0] = (long)&white;
                aes(42, 6, 1, 1);
            }
            in[0] = 0;
            aes(107, 1, 1, 0);
            break;
        }
    }
    in[0] = wh;
    aes(102, 1, 1, 0);
    in[0] = wh;
    aes(103, 1, 1, 0);
    aes(19, 0, 1, 0);

    return 0;
}

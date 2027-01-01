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
 * acsidrv.c - a hard disk driver for tools/disk-tests.py, and for nothing else:
 * it knows only the images that are made there.  With it, the file system on
 * the image is that of Atari's ROM, as on a real machine.
 *
 * In the AUTO folder, before SpriNT.  The partitions of ACSI device 0 (on a
 * Falcon: of the first IDE disk) are D, E and F.
 */
#define US_NO_READ_KEYBOARD
#include "../src/usclock.h"

typedef unsigned long ulong;
typedef unsigned short ushort;
typedef unsigned char uchar;

struct bp
{
    char *lowtpa, *hitpa, *tbase;
    long tlen;
    char *dbase;
    long dlen;
    char *bbase;
    long blen;
};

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

"       .globl  _v_bpb,_v_rw,_v_mediach,_o_bpb,_o_rw,_o_mediach\n"
"_v_bpb:\n"
"       move.w  4(%sp),%d0\n"
"       ext.l   %d0\n"
"       move.l  %d0,-(%sp)\n"
"       jsr     _ours\n"
"       addq.l  #4,%sp\n"
"       tst.l   %d0\n"
"       jeq     1f\n"
"       move.l  %d0,-(%sp)\n"
"       jsr     _getbpb\n"
"       addq.l  #4,%sp\n"
"       rts\n"
"1:     move.l  _o_bpb,%a0\n"
"       jmp     (%a0)\n"
"_v_mediach:\n"
"       move.w  4(%sp),%d0\n"
"       ext.l   %d0\n"
"       move.l  %d0,-(%sp)\n"
"       jsr     _ours\n"
"       addq.l  #4,%sp\n"
"       tst.l   %d0\n"
"       jeq     1f\n"
"       moveq   #0,%d0\n"
"       rts\n"
"1:     move.l  _o_mediach,%a0\n"
"       jmp     (%a0)\n"
/* rwflag.w, buf.l, count.w, recno.w, dev.w, (recno.l) */
"_v_rw: move.w  14(%sp),%d0\n"
"       ext.l   %d0\n"
"       move.l  %d0,-(%sp)\n"
"       jsr     _ours\n"
"       addq.l  #4,%sp\n"
"       tst.l   %d0\n"
"       jeq     1f\n"
"       lea     4(%sp),%a0\n"
"       move.l  %d0,-(%sp)\n"
"       move.l  %a0,-(%sp)\n"
"       jsr     _rw\n"
"       addq.l  #8,%sp\n"
"       rts\n"
"1:     move.l  _o_rw,%a0\n"
"       jmp     (%a0)\n"
);
extern long v_bpb, v_rw, v_mediach;
long o_bpb, o_rw, o_mediach;

#define TRAP(n, push, size, args...) ({ register long r __asm__("d0"); \
    __asm__ volatile (push "trap #" #n "\n\t" "lea " #size "(%%sp),%%sp" : "=r"(r) : args : \
    "d1", "d2", "a0", "a1", "a2", "cc", "memory"); r; })

typedef struct
{
    short recsiz, clsiz, clsizb, rdlen, fsiz, fatrec, datrec, numcl, bflags, more[8];
} BPB;

typedef struct
{
    BPB bpb;
    ulong first, sectors;       /* of 512 bytes */
    short ratio;
} PART;

#define NPART 4
static volatile PART part[NPART];
static volatile short first, parts;
volatile ulong acsi_reads, acsi_writes;

typedef struct bcb
{
    struct bcb *link;
    short drive, type, rec, dirty;
    void *dm;
    char *buf;
} BCB;
static BCB bcb[8];
static volatile ulong where;
static volatile short is_ste;


static volatile short falcon, cache, swapped;

#define IDE(r)      (*(volatile uchar *)(0xfff00000UL + (r)))
#define IDE_DATA    (*(volatile ushort *)0xfff00000UL)

/* any address: a byte at a time if it is odd */
static long ide(ulong sector, uchar *to, short count, short write)
{
    ulong until;
    short i;

    IDE(0x19) = 0xe0 | (sector >> 24 & 15);
    IDE(0x09) = count;
    IDE(0x0d) = sector;
    IDE(0x11) = sector >> 8;
    IDE(0x15) = sector >> 16;
    IDE(0x1d) = write ? 0x30 : 0x20;
    for (; count > 0; count--)
    {
        until = HZ200 + 2000;
        while ((IDE(0x39) & 0x88) != 0x08)          /* not busy, wants data */
            if ((IDE(0x39) & 0x81) == 1 || (long)(until - HZ200) <= 0)
                return write ? -10 : -11;
        for (i = 0; i < 256; i++, to += 2)
        {
            ushort w;

            if (write)
            {
                w = swapped ? to[1] << 8 | to[0] : to[0] << 8 | to[1];
                IDE_DATA = w;
            }
            else
            {
                w = IDE_DATA;
                to[swapped] = w >> 8;
                to[1 - swapped] = w;
            }
        }
    }
    until = HZ200 + 2000;
    while (IDE(0x39) & 0x80)
        if ((long)(until - HZ200) <= 0)
            return -10;
    return (IDE(0x1d) & 1) ? -10 : 0;
}

/* a 68030 may still have in its data cache what the DMA chip has just written over */
static void no_cache(void)
{
    if (cache)
        __asm__ volatile (".chip 68030\n\tmovec %%cacr,%%d0\n\tor.w #0x0808,%%d0\n\tmovec %%d0,%%cacr\n\t.chip 68000" : : : "d0", "memory");
}

/* device 0, count sectors of 512 bytes, an even address: 0, or a BIOS error */
static long transfer(ulong sector, uchar *to, short count, short write)
{
    ushort mode = write ? M_WRITE | M_FDCS : M_FDCS;
    ulong a = (ulong)to, until = HZ200 + 2000;
    uchar cmd[6];
    short i;
    long r = -1;

    if (falcon)
        return ide(sector, to, count, write);
    cmd[0] = write ? 0x0a : 0x08;
    cmd[1] = sector >> 16 & 0x1f;
    cmd[2] = sector >> 8;
    cmd[3] = sector;
    cmd[4] = count;
    cmd[5] = 0;
    while (FLOCK_)
        if ((long)(until - HZ200) <= 0)
            return -1;
    FLOCK_ = -1;
    DMA_ADR(4) = (uchar)a;
    DMA_ADR(2) = (uchar)(a >> 8);
    DMA_ADR(0) = (uchar)(a >> 16);
    DMA_MODE = (mode | M_COUNT) ^ M_WRITE;
    DMA_MODE = mode | M_COUNT;
    DMA_DATA = count;
    mode |= M_ACSI;
    DMA_MODE = mode;
    mode |= M_A1;
    for (i = 0; i < 5; i++)
    {
        us_byte(cmd[i], mode);
        if (us_wait(100))
            goto out;
    }
    us_byte(cmd[5], mode & 0xff00);
    if (us_wait(2000))
        goto out;
    DMA_MODE = mode & ~M_WRITE;
    r = (DMA_DATA & 0xff) ? (write ? -10 : -11) : 0;
out:
    DMA_MODE = M_FDCS;
    FLOCK_ = 0;
    if (!write)
        no_cache();
    if (write)
        acsi_writes += count;
    else
        acsi_reads += count;
    return r;
}

static long sectors(ulong sector, uchar *p, long n, short write)
{
    short i, k;
    long r = 0;

    while (n > 0 && !r)
    {
        if ((ulong)p & 1)               /* the DMA chip has even addresses only */
        {
            k = 1;
            if (write)
                for (i = 0; i < 512; i++)
                    DSKBUF[i] = p[i];
            r = transfer(sector, DSKBUF, 1, write);
            if (!write)
                for (i = 0; i < 512; i++)
                    p[i] = DSKBUF[i];
        }
        else
        {
            k = n > 128 ? 128 : n;
            r = transfer(sector, p, k, write);
        }
        sector += k;
        p += (long)k << 9;
        n -= k;
    }
    return r;
}

/* the partition of a drive as its address, 0: not ours */
long __attribute__((used)) ours(long drive)
{
    return drive >= first && drive < first + parts ? (long)&part[drive - first] : 0;
}

long __attribute__((used)) getbpb(PART *p)
{
    return (long)&p->bpb;
}

long __attribute__((used)) rw(const short *a, PART *p)
{
    short flag = a[0];
    uchar *buf = *(uchar **)(a + 1);
    ushort count = a[3], rec = a[4];

    if (flag & 8)                       /* physical: not from GEMDOS */
        return -5;
    if (!buf)
        return 0;
    if (((ulong)rec + count) * p->ratio > p->sectors)
        return -8;                      /* beyond the end of the partition */
    return sectors(p->first + (ulong)rec * p->ratio, buf, (long)count * p->ratio, flag & 1);
}


static ushort le(const uchar *p)
{
    return p[0] | p[1] << 8;
}

static long look(void)
{
    static uchar mbr[512] __attribute__((aligned(2))), b[512] __attribute__((aligned(2)));
    long *c = *(long **)0x5a0;
    short i, big = 512;
    char *room = (char *)where;

    for (; c && *c; c += 2)
    {
        if (*c == 0x5F4D4348L)
        {
            us_ste = (c[1] >> 16) >= 1;
            falcon = (c[1] >> 16) == 3;
        }
        if (*c == 0x5F435055L)
            cache = c[1] == 30;
    }
    if (falcon && !transfer(0, mbr, 1, 0))
        swapped = mbr[510] == 0xaa;
    if (transfer(0, mbr, 1, 0) || mbr[510] != 0x55 || mbr[511] != 0xaa)
        return -1;
    for (first = 3; *(ulong *)0x4c2 >> first & 1; first++)
        ;
    for (i = 0; i < NPART; i++)
    {
        const uchar *e = mbr + 446 + 16 * i;
        volatile PART *p = &part[parts];
        ushort bps, root, fs, res;
        ulong total;

        if (!e[4])
            continue;
        p->first = le(e + 8) | (ulong)le(e + 10) << 16;
        p->sectors = le(e + 12) | (ulong)le(e + 14) << 16;
        if (transfer(p->first, b, 1, 0))
            return -1;
        bps = le(b + 11);
        res = le(b + 14);
        root = le(b + 17);
        fs = le(b + 22);
        p->ratio = bps / 512;
        total = p->sectors / p->ratio;
        p->bpb.recsiz = bps;
        p->bpb.clsiz = b[13];
        p->bpb.clsizb = bps * b[13];
        p->bpb.rdlen = root / (bps / 32);
        p->bpb.fsiz = fs;
        p->bpb.fatrec = res + fs;
        p->bpb.datrec = res + 2 * fs + p->bpb.rdlen;
        p->bpb.numcl = (total - p->bpb.datrec) / b[13];
        p->bpb.bflags = 1;
        if (bps > big)
            big = bps;
        *(ulong *)0x4c2 |= 1UL << (first + parts);
        parts++;
    }
    if (!parts)
        return -1;
    /* GEMDOS's buffers have to be as large as the largest sector */
    for (i = 0; i < 8; i++)
    {
        bcb[i].link = (i & 3) == 3 ? 0 : &bcb[i + 1];
        bcb[i].drive = -1;
        bcb[i].buf = room + (long)i * big;
    }
    ((BCB **)0x4b2)[0] = &bcb[0];
    ((BCB **)0x4b2)[1] = &bcb[4];
    o_bpb = *(long *)0x472;
    o_rw = *(long *)0x476;
    o_mediach = *(long *)0x47e;
    *(long *)0x472 = (long)&v_bpb;
    *(long *)0x476 = (long)&v_rw;
    *(long *)0x47e = (long)&v_mediach;
    return 0;
}

char stack[2048] __attribute__((aligned(2)));
__asm__(".globl stack_end\n .set stack_end,_stack+2048\n");

void program(struct bp *bp)
{
    long own = 256 + bp->tlen + bp->dlen + bp->blen, size = own + 8 * 8192L;

    TRAP(1, "move.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tclr.w -(%%sp)\n\tmove.w #0x4a,-(%%sp)\n\t", 12, "r"(bp), "r"(size));
    where = (ulong)bp + own;
    if (TRAP(14, "move.l %1,-(%%sp)\n\tmove.w #38,-(%%sp)\n\t", 6, "r"(look)))
    {
        TRAP(1, "move.l %1,-(%%sp)\n\tmove.w #9,-(%%sp)\n\t", 6, "r"("acsidrv: no image of tools/disk-tests.py\r\n"));
        return;
    }
    TRAP(1, "clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x31,-(%%sp)\n\t", 8, "r"(size));
}

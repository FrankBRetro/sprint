/* FTracker: modules that were packed with PowerPacker on an Amiga (from FMUSE).
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <tos.h>
#include <string.h>
#include "TRACK.H"

/* ---- PowerPacker: from the end to the beginning ---- */

typedef struct
{
    const uchar *from, *at;
    unsigned long bits;                         /* the next ones are at the top */
    int have, out;                              /* out: there was nothing left */
} BACK;
static uchar turned[256];                       /* each byte from the other end */

static int back_bits(BACK *b, int n)            /* up to 15 */
{
    int v;
    if (!n)
    {
        return 0;
    }
    while (b->have < n)
    {
        if (b->at <= b->from)
        {
            b->out = 1;
            return 0;
        }
        b->bits |= (unsigned long)turned[*--b->at] << (24 - b->have);
        b->have += 8;
    }
    v = (int)((unsigned short)(b->bits >> 16) >> (16 - n));
    b->bits <<= n;
    b->have -= n;
    return v;
}

int (*unpack_step)(int percent);              /* RTPlay: how far it is; 0 stops it */

uchar *unpack(const uchar *p, long n, long *full)
{
    long size = n < 16 ? 0 : (long)p[n - 4] << 16 | p[n - 3] << 8 | p[n - 2];
    uchar *o, *d;
    BACK b;
    int i, steps = 0;
    for (i = 4; i < 8; i++)
    {
        size = p[i] < 7 || p[i] > 15 ? 0 : size;
    }
    o = size ? Mxalloc(size + 16, 3) : NULL;
    if (!o || p[n - 1] > 32)
    {
        if (o)
        {
            Mfree(o);
        }
        return NULL;
    }
    for (i = 0; i < 256; i++)
    {
        turned[i] = i >> 7 | i >> 5 & 2 | i >> 3 & 4 | i >> 1 & 8 | i << 1 & 16 | i << 3 & 32 | i << 5 & 64 | i << 7 & 128;
    }
    memset(&b, 0, sizeof(b));
    b.from = p + 8;
    b.at = p + n - 4;
    back_bits(&b, p[n - 1]);
    d = o + size;
    while (d > o && !b.out)
    {
        if (unpack_step && !(++steps & 1023) && !unpack_step((int)((o + size - d) / (size / 100 + 1))))
        {
            b.out = 1;
            break;
        }
        long len, off;
        int kind, x;
        if (!back_bits(&b, 1))                  /* bytes as they are */
        {
            len = 1;
            do
            {
                x = back_bits(&b, 2);
                len += x;
            }
            while (x == 3 && !b.out);
            while (len-- && d > o)
            {
                *--d = (uchar)back_bits(&b, 8);
            }
            if (d == o)
            {
                break;
            }
        }
        kind = back_bits(&b, 2);                /* and some that were there before */
        len = kind + 2;
        if (kind == 3)
        {
            off = back_bits(&b, back_bits(&b, 1) ? p[7] : 7);
            do
            {
                x = back_bits(&b, 3);
                len += x;
            }
            while (x == 7 && !b.out);
        }
        else
        {
            off = back_bits(&b, p[4 + kind]);
        }
        if (d + off >= o + size)
        {
            b.out = 1;
        }
        while (len-- && d > o && !b.out)
        {
            d--;
            *d = d[off + 1];
        }
    }
    if (b.out)
    {
        Mfree(o);
        return NULL;
    }
    *full = size;
    memset(o + size, 0, 16);
    return o;
}

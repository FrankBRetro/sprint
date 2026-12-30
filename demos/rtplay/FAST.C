/* RTPlay: the mixture of four voices on a 68000, with code that is made while it plays (see FAST.S).
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <string.h>
#include <tos.h>
#include "TRACK.H"

enum { NOBODY = -1, BLOCK = 32, PLACES = 1024, LARGEST = 960, POOL = 80000L, ONE_MORE = 40, SCRATCH = 1024 };

typedef struct                                  /* FAST.S knows it */
{
    const signed char *from[2];
    const signed char *table[2];
    unsigned short part[2], step[2];
    short *code[4];
    short count;
} FASTRUN;
typedef struct
{
    long key;                                   /* a << 16 | b, + 1; 0: empty */
    short *code;
} PLACE;

void fast_run(FASTRUN *f, char *to);
short *fast_make(short *to, int a, int b);
long mix_div(long a, int b);

static PLACE *place;                            /* and behind it the code */
static short *first, *room, *end;
static short used;
typedef struct
{
    long whole;                                 /* for which the pointers are; -1: for nothing */
    short *code[4];
} PAIR;
static PAIR pairs[2];
static signed char *scratch;

int fast_start(void)                            /* 0: there is no memory for it */
{
    if (place)
    {
        return 1;
    }
    place = Mxalloc(PLACES * sizeof(PLACE) + POOL + 2 * SCRATCH, 3);
    if ((long)place <= 0)
    {
        place = NULL;
        return 0;
    }
    scratch = (signed char *)(place + PLACES);
    first = (short *)(scratch + 2 * SCRATCH);
    end = (short *)((char *)first + POOL);
    room = end;                                 /* so that it is made empty at first */
    pairs[0].whole = pairs[1].whole = -1;
    return 1;
}
static void forget(void)
{
    memset(place, 0, PLACES * sizeof(PLACE));
    room = first;
    used = 0;
    pairs[0].whole = pairs[1].whole = -1;
}
static short *code_for(int a, int b)
{
    long key = ((long)a << 16 | b) + 1;
    int i = ((a << 5) + a + (b << 2) + b) & PLACES - 1;
    PLACE *p = place + i;
    while (p->key)
    {
        if (p->key == key)
        {
            return p->code;
        }
        p = p == place + PLACES - 1 ? place : p + 1;
    }
    p->key = key;
    p->code = room;
    used++;
    room = fast_make(room, a, b);
    return p->code;
}
static void codes(PAIR *q, long whole)          /* the four pieces for the whole bytes a << 16 | b */
{
    int a = (int)(whole >> 16), b = (int)(whole & 0xffff);
    if ((char *)end - (char *)room < 4 * LARGEST || used > PLACES * 3 / 4)
    {
        forget();
    }
    q->code[0] = code_for(a, b);
    q->code[1] = code_for(a, b + 1);
    q->code[2] = code_for(a + 1, b);
    q->code[3] = code_for(a + 1, b + 1);
    q->whole = whole;
}
static int on_again(VOICE *v)                   /* at or behind its end: round. 0: it has ended */
{
    long over = v->pos - v->end, loop = v->next_end - v->next_start;
    if (!v->next_data || loop <= 0)
    {
        v->on = 0;
        v->raw = 0;
        return 0;
    }
    while (over >= loop)
    {
        over -= loop;
    }
    v->data = v->next_data;
    v->pos = v->next_start + over;
    v->end = v->next_end;
    return 1;
}
static void gather(VOICE *v, signed char *to, int n)    /* the next n bytes, and what comes after the end of it */
{
    const signed char *p = v->data + v->pos, *stop = v->data + v->end;
    for (;;)
    {
        while (n && p < stop)
        {
            *to++ = *p++;
            n--;
        }
        if (!n)
        {
            return;
        }
        if (!v->next_data || v->next_end <= v->next_start)
        {
            while (n--)
            {
                *to++ = 0;
            }
            return;
        }
        p = v->next_data + v->next_start;
        stop = v->next_data + v->next_end;
    }
}
int fast_pair(int side, VOICE *a, VOICE *b, const signed char *loud, int mute, char *to, int blocks)       /* 0: nothing is heard, and nothing was written */
{
    static FASTRUN f;
    static short now = NOBODY;                  /* whose pointers it has */
    static const signed char nothing[2];
    PAIR *q = &pairs[side];
    VOICE *v;
    int i, most[2], n;
    long whole, left, start[2];
    if (!a->on && !b->on)
    {
        return 0;
    }
    while (blocks)
    {
        n = blocks;
        whole = 0;
        for (i = 0; i < 2; i++)
        {
            long step;
            v = i ? b : a;
            if (v->on && v->pos >= v->end)
            {
                on_again(v);
            }
            if (!v->on)
            {
                f.from[i] = nothing;
                f.table[i] = loud;              /* volume 0, and the byte 0 */
                f.step[i] = f.part[i] = 0;
                most[i] = 0;
                continue;
            }
            step = v->step5;
            f.step[i] = (unsigned short)step;
            f.part[i] = v->part;
            f.table[i] = loud + (mute & 1 << i ? v->raw : (unsigned short)(v->volume << 8) + v->raw);
            f.from[i] = v->data + v->pos;
            most[i] = ((unsigned short *)&step)[0] + 1;
            whole |= i ? most[1] - 1 : step & 0xffff0000L;
            left = v->end - v->pos;
            if (left < 16384 && (short)left < (short)(most[i]) * (short)n)
            {
                int fit = left < most[i] ? 0 : (int)mix_div(left, most[i]);
                if (!fit)
                {
                    gather(v, scratch + i * SCRATCH, most[i]);
                    f.from[i] = scratch + i * SCRATCH;
                    fit = 1;
                }
                n = fit < n ? fit : n;
            }
            start[i] = (long)f.from[i];
        }
        if (whole != q->whole)
        {
            codes(q, whole);
            now = NOBODY;
        }
        if (now != side)
        {
            now = side;
            f.code[0] = q->code[0];
            f.code[1] = q->code[1];
            f.code[2] = q->code[2];
            f.code[3] = q->code[3];
        }
        f.count = n;
        fast_run(&f, to);
        for (i = 0; i < 2; i++)
        {
            v = i ? b : a;
            if (v->on)
            {
                v->pos += (long)f.from[i] - start[i];
                v->part = f.part[i];
                v->raw = (uchar)(long)f.table[i];
            }
        }
        to += n << 6;
        blocks -= n;
    }
    return 1;
}

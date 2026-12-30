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
 * kmalloc.c - kernel heap.
 *
 * First fit over an address-ordered free list, with coalescing.  The
 * heap grows in KCHUNK pieces taken from ST RAM via mem.c.  All list
 * manipulation runs at spl7 so kmalloc is safe from any kernel path
 * (including the lock-free "safe" system calls), but never from
 * interrupt handlers that might have interrupted a kmalloc in progress -
 * the timer tick does not allocate.
 */

#include "sprint.h"

#define KCHUNK   (32L * 1024)
#define KMAGIC   0x4B4DUL

struct kblk {
    ulong size;             /* including this header                   */
    ushort magic;
    ushort used;            /* KUSED, KFIRST                           */
    struct kblk *next;      /* free list only                          */
};

#define KUSED    1
#define KFIRST   2          /* the first block of a piece from mem.c: blocks
                             * are not merged across pieces, so an empty
                             * piece can go back (kfree) */
#define HEAP_SPARE (12L * 1024)

#define HDR ((ulong)sizeof(struct kblk))

static struct kblk *freelist;
long kheap_total, kheap_free;

static void insert_free(struct kblk *b)
{
    struct kblk **pp = &freelist, *p;

    b->used &= ~KUSED;
    b->magic = KMAGIC;
    while ((p = *pp) != NULL && p < b)
        pp = &p->next;
    b->next = p;
    *pp = b;
    /* merge with following */
    if (p && !(p->used & KFIRST) && (char *)b + b->size == (char *)p) {
        b->size += p->size;
        b->next = p->next;
    }
    /* merge with preceding */
    if (pp != &freelist && !(b->used & KFIRST)) {
        struct kblk *prev = (struct kblk *)((char *)pp - offsetof(struct kblk, next));
        if ((char *)prev + prev->size == (char *)b) {
            prev->size += b->size;
            prev->next = b->next;
        }
    }
}

static int grow(ulong need)
{
    struct mregion *r;
    ulong len = need + HDR > KCHUNK ? (need + HDR + 1023) & ~1023UL : KCHUNK;
    struct kblk *b;

    /* fast RAM, if there is: old programs are in the other, and those that write
     * more into their own memory than there is (what they fetch from a screen
     * with 16 or 32 bits, say) hit whatever comes behind it */
    r = mem_alloc(len, 3, M_KERNEL);
    if (!r)
        return 0;
    b = (struct kblk *)r->base;
    b->size = r->len;
    b->used = KFIRST;
    kheap_total += r->len;
    kheap_free += r->len;
    insert_free(b);
    return 1;
}

/* Return an empty piece to the free memory: a few programs at once make
 * the heap grow, and it should not stay that size.  Keep some room for the
 * next program (its record and kernel stack). */
static void give_back(void)
{
    struct kblk **pp, *b;

    if (kheap_free < KCHUNK + HEAP_SPARE)
        return;
    for (pp = &freelist; (b = *pp) != NULL; pp = &b->next)
        if ((b->used & KFIRST) && b->size >= KCHUNK &&
            kheap_free - (long)b->size >= HEAP_SPARE) {
            struct kblk *next = b->next;
            long size = b->size;

            if (!mem_free_kernel((ulong)b, size))
                continue;               /* only part of a piece */
            *pp = next;
            kheap_total -= size;
            kheap_free -= size;
            return;
        }
}

void kmalloc_init(void)
{
    freelist = NULL;
}

void *kmalloc(ulong n)
{
    struct kblk **pp, *b;
    ushort sr;
    int tries = 0;

    if (n == 0)
        n = 1;
    n = (n + HDR + 3) & ~3UL;
again:
    sr = spl7();
    for (pp = &freelist; (b = *pp) != NULL; pp = &b->next) {
        if (b->size >= n) {
            if (b->size - n >= HDR + 16) {
                struct kblk *rest = (struct kblk *)((char *)b + n);
                rest->size = b->size - n;
                rest->magic = KMAGIC;
                rest->used = 0;
                rest->next = b->next;
                *pp = rest;
                b->size = n;
            } else {
                *pp = b->next;
            }
            b->used |= KUSED;
            b->magic = KMAGIC;
            kheap_free -= b->size;
            spl(sr);
            return (char *)b + HDR;
        }
    }
    spl(sr);
    if (tries++ == 0 && grow(n))
        goto again;
    kdebug(1, "kmalloc: out of memory (%ld bytes)", (long)n);
    return NULL;
}

void *kcalloc(ulong n)
{
    void *p = kmalloc(n);
    if (p)
        kmemset(p, 0, n);
    return p;
}

void kfree(void *p)
{
    struct kblk *b;
    ushort sr;

    if (!p)
        return;
    b = (struct kblk *)((char *)p - HDR);
    if (b->magic != KMAGIC || !(b->used & KUSED)) {
        kdebug(0, "kfree: bad pointer %p", p);
        return;
    }
    sr = spl7();
    kheap_free += b->size;
    insert_free(b);
    give_back();
    spl(sr);
}

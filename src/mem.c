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
 * mem.c - memory management.
 *
 * At boot we take every free block from the ROM's memory pools (ST RAM
 * and, on TOS 2+, alternate/TT RAM) and manage it ourselves.  Each arena
 * is an address-ordered list of struct mregion, free or in use.  A
 * process holds references (struct pregion) to the regions it owns;
 * regions are freed when their reference count drops to zero.
 *
 * Pfork on a machine without memory protection: parent and child need
 * private copies of the same addresses.  The child gets a save buffer
 * holding a copy of each writable region; whenever a process is
 * switched in, regions whose contents belong to somebody else are
 * swapped (mem_swap_in).  Slow for large programs, as on MultiTOS -
 * Pvfork is the fast path.
 *
 * Locking: list manipulation runs at spl7 (it is short); the memory
 * calls are therefore "safe" system calls that run without the big
 * kernel lock.
 */

#include "sprint.h"

#define MAXREGIONS 768
#define MIN_SPLIT  16

static struct mregion regpool[MAXREGIONS];
static struct mregion *regfree;
static struct mregion *st_arena, *tt_arena;
ulong mem_quantum = 16;      /* 8192 when MMU protection is enabled  */

static struct mregion *newreg(void)
{
    struct mregion *r = regfree;
    if (r) {
        regfree = r->next;
        kmemset(r, 0, sizeof(*r));
    }
    return r;
}

#define ARENA_OF(r) (((r)->flags & M_TT) ? tt_arena : st_arena)

static void dropreg(struct mregion *r)
{
    r->flags = 0;
    r->next = regfree;
    regfree = r;
}

static void arena_add(struct mregion **arena, ulong base, ulong len, short tt)
{
    struct mregion *r, **pp;
    ushort sr = spl7();

    r = newreg();
    if (!r) {
        spl(sr);
        return;
    }
    r->base = base;
    r->len = len;
    r->flags = tt ? M_TT : 0;
    for (pp = arena; *pp && (*pp)->base < base; pp = &(*pp)->next)
        ;
    r->next = *pp;
    *pp = r;
    spl(sr);
}

/* On a Falcon the ROM allocates the screen: Setscreen() and Srealloc(),
 * from its own pool, when the video mode changes.  Leave it enough for the
 * largest 256 colour screen (768x480), less on a machine with little RAM.
 * The ROM carves allocations from the start of a free block, so what we
 * leave stays at the end, right below the present screen. */
#define FALCON_SCREEN (768L * 480)

static long screen_reserve(long largest)
{
    ulong vdo = 0;
    long r = FALCON_SCREEN;

    if (!cookie_get(0x5F56444FUL /* _VDO */, &vdo) || (vdo >> 16) != 3)
        return 0;
    if (r > largest / 6)
        r = largest / 6;
    return r & ~15L;
}

/* ST RAM from the ROM.  Not with Malloc() if there is Mxalloc(): we ask for
 * fast RAM in our program header, and would get that.  It must not end up in
 * the arena for programs that do not: they need memory that the hardware can
 * show and play, with addresses of 24 bits, and some count free bytes in a way
 * that goes wrong beyond 512 MB. */
static long rom_st(long n)
{
    return sysbase->os_version >= 0x0200 ? rom_dos("wlw", 0x44, n, 0)
                                         : rom_dos("wl", 0x48, n);
}

static void grab_rom(short tt)
{
    long hold = 0;

    if (!tt) {
        long sz = rom_st(-1L) & ~15L;
        long r = screen_reserve(sz);

        if (r > 0) {
            long blk = rom_st(sz - r);
            if (blk > 0) {
                arena_add(&st_arena, (ulong)blk, (ulong)(sz - r), 0);
                hold = rom_st(r);  /* out of the loop's way */
            }
        }
    }
    for (;;) {
        long sz, blk;
        if (tt)
            sz = rom_dos("wlw", 0x44, -1L, 1);
        else
            sz = rom_st(-1L);
        if (sz < 16384)
            break;
        sz &= ~15L;
        blk = tt ? rom_dos("wlw", 0x44, sz, 1) : rom_st(sz);
        if (blk <= 0)
            break;
        arena_add(tt ? &tt_arena : &st_arena, (ulong)blk, (ulong)sz, tt);
        kdebug(2, "mem: %s %lx-%lx", tt ? "TT" : "ST", blk, blk + sz);
    }
    if (hold > 0)
        rom_dos("wl", 0x49, hold);              /* back to the ROM */
}

void mem_init(void)
{
    int i;

    regfree = NULL;
    for (i = MAXREGIONS - 1; i >= 0; i--)
        dropreg(&regpool[i]);
    st_arena = tt_arena = NULL;
    /* leave the ROM a little working room for its own bookkeeping */
    {
        long keep = rom_st(16384L);
        grab_rom(0);
        if (sysbase->os_version >= 0x0200)
            grab_rom(1);
        if (keep > 0)
            rom_dos("wl", 0x49, keep);
    }
}

long m_addalt(ulong start, long len)
{
    if ((ulong)len < 1024)
        return ERANGE;
    arena_add(&tt_arena, start, (ulong)len, 1);
    mem_frb();
    return E_OK;
}

static struct mregion *arena_alloc(struct mregion *arena, ulong len)
{
    struct mregion *r;
    ulong q = mem_quantum;

    len = (len + q - 1) & ~(q - 1);
    for (r = arena; r; r = r->next) {
        if (!(r->flags & M_INUSE) && r->len >= len) {
            if (r->len - len >= MIN_SPLIT) {
                struct mregion *rest = newreg();
                if (rest) {
                    rest->base = r->base + len;
                    rest->len = r->len - len;
                    rest->flags = r->flags & M_TT;
                    rest->next = r->next;
                    r->next = rest;
                    r->len = len;
                }
            }
            r->flags |= M_INUSE;
            r->links = 0;
            r->in_place = NULL;
            return r;
        }
    }
    return NULL;
}

/* Like arena_alloc, but from the top end of the highest free block that
 * fits.  Used for the kernel's large private blocks (Pfork copies) so
 * they do not end up in the middle of the space programs Malloc from. */
static struct mregion *arena_alloc_top(struct mregion *arena, ulong len)
{
    struct mregion *r, *best = NULL;
    ulong q = mem_quantum;

    len = (len + q - 1) & ~(q - 1);
    for (r = arena; r; r = r->next)
        if (!(r->flags & M_INUSE) && r->len >= len)
            best = r;
    if (!best)
        return NULL;
    if (best->len - len >= MIN_SPLIT) {
        struct mregion *top = newreg();
        if (top) {
            top->base = best->base + best->len - len;
            top->len = len;
            top->flags = (best->flags & M_TT) | M_INUSE;
            top->links = 0;
            top->in_place = NULL;
            top->next = best->next;
            best->next = top;
            best->len -= len;
            return top;
        }
    }
    best->flags |= M_INUSE;
    best->links = 0;
    best->in_place = NULL;
    return best;
}

/* The DMA chip of an ST reaches the first 4 MB only.  For the disks, TOS 2.06 and most
 * hard disk drivers copy through the 64 KB of the cookie _FRB when a program's memory is
 * elsewhere, but only TT and Falcon TOS and some memory boards' drivers set it: without it
 * a file cannot be read from a floppy into fast RAM. */
void mem_frb(void)
{
    struct mregion *r;
    ulong v;

    if (!tt_arena || cookie_get(0x5F465242UL /* _FRB */, &v))
        return;
    r = arena_alloc_top(st_arena, 65536L);
    if (r)
        cookie_set(0x5F465242UL, r->base);
}

/* A small Malloc: in a gap if there is one, else at the top.  Right behind
 * the running program it would cut free memory in two if it stays when
 * the program ends (the AES's own records, for example). */
#define SMALL_ALLOC (16L * 1024)
#define SMALL_GAP   (64L * 1024)
static struct mregion *arena_alloc_small(struct mregion *arena, ulong len)
{
    struct mregion *r;
    ulong q = mem_quantum;

    len = (len + q - 1) & ~(q - 1);
    for (r = arena; r; r = r->next)
        if (!(r->flags & M_INUSE) && r->len >= len && r->len < SMALL_GAP)
            return arena_alloc(r, len);     /* r is the first that fits */
    return arena_alloc_top(arena, len);
}

/* Without a record for what is left over, whoever asked for a few bytes would get all of the free
 * block, and nobody else anything.  So there are always some; their memory is never given back.
 * At spl7. */
#define FEW_REGS  16
#define MORE_REGS 256
static void keep_regs(void)
{
    static short busy;
    struct mregion *r, *m;
    short i;

    for (r = regfree, i = 0; r && i < FEW_REGS; r = r->next)
        i++;
    if (i == FEW_REGS || busy)
        return;
    busy = 1;
    m = tt_arena ? arena_alloc_top(tt_arena, MORE_REGS * sizeof(*m)) : NULL;
    if (!m)
        m = arena_alloc_top(st_arena, MORE_REGS * sizeof(*m));
    busy = 0;
    if (!m)
        return;
    m->flags |= M_KERNEL;
    r = (struct mregion *)m->base;
    for (i = 0; i < MORE_REGS; i++)
        dropreg(r++);
}

/* mode: 0 ST only, 1 TT only, 2 ST preferred, 3 TT preferred */
struct mregion *mem_alloc(ulong len, short mode, short flags)
{
    struct mregion *r = NULL;
    ushort sr;

    if (len == 0)
        return NULL;
    sr = spl7();
    keep_regs();
    if (flags & M_KERNEL) {
        /* kernel blocks (heap, Pfork copies) from the top of memory */
        r = (mode & 3) == 0 ? NULL : arena_alloc_top(tt_arena, len);
        if (!r && (mode & 3) != 1)
            r = arena_alloc_top(st_arena, len);
        goto done;
    }
    switch (mode & 3) {
    case 0: r = arena_alloc(st_arena, len); break;
    case 1: r = arena_alloc(tt_arena, len); break;
    case 2: r = arena_alloc(st_arena, len);
            if (!r) r = arena_alloc(tt_arena, len);
            break;
    case 3: r = arena_alloc(tt_arena, len);
            if (!r) r = arena_alloc(st_arena, len);
            break;
    }
done:
    if (r) {
        r->flags |= flags;
        r->prot = PROT_PRIVATE;
    }
    spl(sr);
    if (r)
        mmu_note_region(r);
    return r;
}

static struct mregion *mem_alloc_small(ulong len, short mode)
{
    struct mregion *r = NULL;
    ushort sr = spl7();

    keep_regs();
    if (mode == 3 || mode == 1)
        r = arena_alloc_small(tt_arena, len);
    if (!r && mode != 1)
        r = arena_alloc_small(st_arena, len);
    if (!r && mode == 2)
        r = arena_alloc_small(tt_arena, len);
    if (r)
        r->prot = PROT_PRIVATE;
    spl(sr);
    if (r)
        mmu_note_region(r);
    return r;
}

static void arena_merge(struct mregion *arena)
{
    struct mregion *r = arena, *n;

    while (r && (n = r->next) != NULL) {
        if (!(r->flags & M_INUSE) && !(n->flags & M_INUSE) &&
            r->base + r->len == n->base) {
            r->len += n->len;
            r->next = n->next;
            dropreg(n);
        } else {
            r = n;
        }
    }
}

static short mem_forked;            /* how many regions are M_FORKED */

void mem_free_region(struct mregion *r)
{
    ushort sr = spl7();
    if (r->flags & M_FORKED)
        mem_forked--;
    r->flags &= M_TT;
    r->links = 0;
    r->in_place = NULL;
    arena_merge(ARENA_OF(r));
    spl(sr);
}

/* Pfork save buffers are whole memory blocks, not kernel heap: they can
 * be large, and must go back to the free pool when a process ends. */
static void *save_alloc(ulong len)
{
    /* From the bottom, like a program's Malloc: these come and go, and
     * the top of memory is kept for the kernel heap, which rarely shrinks.
     * Heap blocks placed while copies filled the top would otherwise end
     * up stranded in the middle of free memory. */
    struct mregion *r = mem_alloc(len, 3, 0);
    if (!r)
        return NULL;
    r->flags |= M_KERNEL;
    return (void *)r->base;
}

static void save_free(void *p)
{
    struct mregion *r;
    short a;

    if (!p)
        return;
    for (a = 0; a < 2; a++)
        for (r = a ? tt_arena : st_arena; r; r = r->next)
            if ((r->flags & M_INUSE) && r->base == (ulong)p) {
                mem_free_region(r);
                return;
            }
    kdebug(1, "save_free: %lx is not a block", (ulong)p);
}

/* kfree(): give the piece of the heap at 'base' back if it is a whole one */
short mem_free_kernel(ulong base, ulong len)
{
    struct mregion *r;

    for (r = st_arena; r; r = r->next)
        if (r->base == base) {
            if (!(r->flags & M_INUSE) || !(r->flags & M_KERNEL) || r->len != len)
                return 0;
            mem_free_region(r);
            return 1;
        }
    return 0;
}

static long arena_largest(struct mregion *r)
{
    ulong best = 0;
    for (; r; r = r->next)
        if (!(r->flags & M_INUSE) && r->len > best)
            best = r->len;
    return best > 0x7ffffff0UL ? 0x7ffffff0L : (long)best;      /* beyond that it would be an error */
}

long mem_largest(short mode)
{
    long a, b;
    ushort sr = spl7();
    a = arena_largest(st_arena);
    b = arena_largest(tt_arena);
    spl(sr);
    switch (mode & 3) {
    case 0: return a;
    case 1: return b;
    default: return a > b ? a : b;
    }
}

long mem_total(void)
{
    ulong t = 0;
    struct mregion *r;
    ushort sr = spl7();
    for (r = st_arena; r; r = r->next)
        t += r->len;
    for (r = tt_arena; r; r = r->next)
        t += r->len;
    spl(sr);
    return t;
}

/* U:\KERN\memmap: blocks of 16K or more, one line each, for finding
 * out what is splitting free memory.  "K" kernel, "F" Pfork-shared. */
long mem_map(char *buf, long max)
{
    struct mregion *r;
    long n = 0;
    short a;

    for (a = 0; a < 2; a++) {
        for (r = a ? tt_arena : st_arena; r; r = r->next) {
            char line[64];
            short owner = -1;
            struct proc *p;
            long l;

            if (r->len < 16L * 1024)
                continue;
            if (r->flags & M_INUSE) {
                for (p = proclist; p && owner < 0; p = p->gnext) {
                    short i;
                    for (i = 0; i < p->tk->nmem; i++)
                        if (p->tk->mem[i].reg == r) {
                            owner = p->pid;
                            break;
                        }
                }
            }
            if (!(r->flags & M_INUSE))
                ksprintf(line, "%lx %ldK free\n", r->base, r->len / 1024);
            else if (owner >= 0)
                ksprintf(line, "%lx %ldK pid %d%s%s\n", r->base, r->len / 1024,
                         owner, r->links > 1 ? "+" : "",
                         (r->flags & M_FORKED) ? " F" : "");
            else
                ksprintf(line, "%lx %ldK %s\n", r->base, r->len / 1024,
                         (r->flags & M_KERNEL) ? "kernel" : "no owner");
            l = kstrlen(line);
            if (n + l >= max)
                return n;
            kmemcpy(buf + n, line, l);
            n += l;
        }
    }
    return n;
}

long mem_total_free(void)
{
    ulong t = 0;
    struct mregion *r;
    ushort sr = spl7();
    for (r = st_arena; r; r = r->next)
        if (!(r->flags & M_INUSE)) t += r->len;
    for (r = tt_arena; r; r = r->next)
        if (!(r->flags & M_INUSE)) t += r->len;
    spl(sr);
    return t;
}

/* ---------- per-process ownership ---------- */

long mem_attach(struct proc *p, struct mregion *r)
{
    ushort sr;

    if (p->tk->nmem >= p->tk->memcap) {
        /* no fixed limit, as on MiNT: grow the table */
        short cap = p->tk->memcap + PREG_STEP;
        struct pregion *n = kmalloc((ulong)cap * sizeof(struct pregion));
        struct pregion *old;
        if (!n)
            return ENSMEM;
        sr = spl7();
        if (p->tk->nmem)
            kmemcpy(n, p->tk->mem, (ulong)p->tk->nmem * sizeof(struct pregion));
        old = p->tk->mem;
        p->tk->mem = n;
        p->tk->memcap = cap;
        spl(sr);
        kfree(old);
    }
    sr = spl7();
    p->tk->mem[p->tk->nmem].reg = r;
    p->tk->mem[p->tk->nmem].save = NULL;
    p->tk->nmem++;
    r->links++;
    p->tk->memused += r->len;
    spl(sr);
    return E_OK;
}

static void unlink_slot(struct proc *p, short i)
{
    struct mregion *r = p->tk->mem[i].reg;
    void *save = p->tk->mem[i].save;

    p->tk->memused -= r->len;
    p->tk->nmem--;
    p->tk->mem[i] = p->tk->mem[p->tk->nmem];
    if (save)
        save_free(save);
    if (r->in_place == p)
        r->in_place = NULL;
    if (--r->links <= 0 && !(r->flags & M_KEEP))
        mem_free_region(r);
}

long mem_detach(struct proc *p, struct mregion *r)
{
    short i;
    for (i = 0; i < p->tk->nmem; i++) {
        if (p->tk->mem[i].reg == r) {
            unlink_slot(p, i);
            return E_OK;
        }
    }
    return EIMBA;
}

void mem_release_all(struct proc *p)
{
    while (p->tk->nmem > 0)
        unlink_slot(p, p->tk->nmem - 1);
}

struct mregion *mem_find(struct proc *p, ulong addr, short *idx)
{
    const struct pregion *m = p->tk->mem;
    short i, n = p->tk->nmem;
    for (i = 0; i < n; i++, m++) {
        struct mregion *r = m->reg;
        if (addr - r->base < r->len) {
            if (idx)
                *idx = i;
            return r;
        }
    }
    return NULL;
}

/* 0 for an address in memory that nobody has */
short mem_inuse(ulong addr)             /* a block that somebody has */
{
    struct mregion *r;
    short a, used = 0;
    ushort sr = spl7();

    for (a = 0; a < 2; a++)
        for (r = a ? tt_arena : st_arena; r; r = r->next)
            if (addr >= r->base && addr < r->base + r->len)
                used = (r->flags & M_INUSE) != 0;
    spl(sr);
    return used;
}

short mem_used(ulong addr)
{
    struct mregion *r;
    short a, used = 1;
    ushort sr = spl7();

    for (a = 0; a < 2; a++)
        for (r = a ? tt_arena : st_arena; r; r = r->next)
            if (addr >= r->base && addr < r->base + r->len)
                used = (r->flags & M_INUSE) != 0;
    spl(sr);
    return used;
}

/* ---------- GEMDOS calls ---------- */

static short default_mode(void)
{
    long f = curproc->tk->base ? curproc->tk->base->p_flags : 0;
    return (f & 4) ? 3 : 0;        /* prgflags bit 2: Malloc from TT RAM */
}

/*
 * Old programs often keep all the memory that they get at the start, or take all of
 * it later: on their machine nobody else wanted some.  Where there is fast RAM the
 * others are not in need of that; but the next old program is.  0: no limit
 */
long mem_oldlimit(long prgflags)
{
    return tt_arena && !(prgflags & 6) ? oldmem : 0;
}

/* how much the current process may have (Psetlimit 2 or 3), 0 = no limit */
long mem_limit(void)
{
    long lim = curproc->tk->lim_mem;

    if (curproc->tk->lim_data && (!lim || curproc->tk->lim_data < lim))
        lim = curproc->tk->lim_data;
    if (!lim)
        lim = maxmem_default;
    return lim ? lim : curproc->tk->base && !curproc->tk->system ? mem_oldlimit(curproc->tk->base->p_flags) : 0;
}

static long limit_left(void)
{
    long lim = mem_limit();
    if (!lim)
        return 0x7fffffffL;
    return lim - curproc->tk->memused;
}

long m_xalloc(long n, short mode)
{
    struct mregion *r;
    short prot = (mode >> 4) & 7;
    long left = limit_left(), l;

again:
    /* A program that is just starting owns nearly everything for a moment
     * (see make_bp()): wait for the rest of it rather than fail. */
    while ((n == -1L || (n > 0 && n <= left)) && someone_starting()) {
        l = mem_largest(mode & 3);
        if (n > 0 && n <= l)
            break;
        pause_tick();
    }

    if (n == -1L) {
        l = mem_largest(mode & 3);
        /* keep a little back for the kernel's own records, so a program
         * that takes "everything" does not stop new processes starting */
        if (l > 256L * 1024)
            l -= 64L * 1024;
        return l < left ? l : (left > 0 ? left : 0);
    }
    if (n <= 0)
        return 0;
    if (n > left)
        return 0;
    r = n <= SMALL_ALLOC ? mem_alloc_small((ulong)n, mode & 3)
                         : mem_alloc((ulong)n, mode & 3, 0);
    if (!r) {
        if (someone_starting())         /* it has started since we looked */
            goto again;
        return 0;
    }
    if (prot)
        r->prot = prot - 1;
    if (mode & 0x4000)
        r->flags |= M_KEEP;
    if (curproc->rommem)
        r->flags |= M_SYSTEM;
    if (mem_attach(curproc->rommem ? rootproc : curproc, r) < 0) {
        mem_free_region(r);
        return 0;
    }
    return (long)r->base;
}

long m_malloc(long n)
{
    return m_xalloc(n, default_mode());
}

long m_free(ulong addr)
{
    short i;
    struct proc *p = curproc;
    struct mregion *r = mem_find(p, addr, &i);

    if (!r) {                       /* VS_ROMMEM */
        r = mem_find(p = rootproc, addr, &i);
        if (r && !(r->flags & M_SYSTEM))
            r = NULL;
    }
    if (!r || r->base != addr)
        return EIMBA;
    if (r->links <= 1)              /* Mxalloc(0x4000): it only stays when its program ends */
        r->flags &= ~M_KEEP;
    unlink_slot(p, i);
    return E_OK;
}

long m_shrink(ulong addr, long newlen)
{
    struct mregion *r = mem_find(curproc, addr, NULL);
    ushort sr;
    ulong q = mem_quantum;

    if (!r || r->base != addr)
        return EIMBA;
    if (newlen < 0 || (ulong)newlen > r->len)
        return EGSBF;
    newlen = (newlen + q - 1) & ~(q - 1);
    if (newlen == 0)
        newlen = q;
    if ((void *)addr == (void *)curproc->tk->base)
        curproc->starting = 0;          /* see make_bp() */
    sr = spl7();
    if (r->len - newlen >= MIN_SPLIT && !(r->flags & M_FORKED)) {
        struct mregion *rest = newreg();
        if (rest) {
            rest->base = r->base + newlen;
            rest->len = r->len - newlen;
            rest->flags = r->flags & M_TT;
            rest->next = r->next;
            r->next = rest;
            curproc->tk->memused -= rest->len;
            r->len = newlen;
            arena_merge(ARENA_OF(r));
        }
    }
    spl(sr);
    return E_OK;
}

/* ---------- Pfork support ---------- */

/* Copy the parts of a forked region that can differ between processes.
 * A program's text is the same in parent and child, so the text of a
 * TPA (after its 256 byte basepage) is left out: on an 8 MHz ST copying
 * runs at about 1.4 MB/s, and every switch between forked processes
 * copies their memory out and in. */
static ulong swap_copy(void *dst, const void *src, struct mregion *r)
{
    ulong len = r->len;

    if (r->flags & M_BASEPAGE) {
        const struct basepage *bp = (const struct basepage *)r->base;
        ulong skip = (ulong)bp->p_tlen;
        if (bp->p_tbase == (char *)r->base + 256 && 256 + skip <= len) {
            kmemcpy(dst, src, 256);
            kmemcpy((char *)dst + 256 + skip, (const char *)src + 256 + skip,
                    len - 256 - skip);
            return len - skip;
        }
    }
    kmemcpy(dst, src, len);
    return len;
}


long mem_fork_copy(struct proc *parent, struct proc *child)
{
    short i;

    for (i = 0; i < parent->tk->nmem; i++) {
        struct pregion *pr = &parent->tk->mem[i];
        struct mregion *r = pr->reg;
        void *buf;

        if (mem_attach(child, r) < 0)
            return ENSMEM;
        if (r->flags & (M_SHARED | M_KERNEL))
            continue;
        /* the child's copy starts identical to the parent's memory */
        buf = save_alloc(r->len);
        if (!buf)
            return ENSMEM;
        if (r->in_place == NULL || r->in_place == parent) {
            swap_copy(buf, (void *)r->base, r);
        } else if (pr->save) {
            swap_copy(buf, pr->save, r);
        }
        child->tk->mem[child->tk->nmem - 1].save = buf;
        if (!pr->save) {
            pr->save = save_alloc(r->len);
            if (!pr->save)
                return ENSMEM;
        }
        if (!(r->flags & M_FORKED))
            mem_forked++;
        r->flags |= M_FORKED;
        if (!r->in_place)
            r->in_place = parent;
    }
    return E_OK;
}

static struct pregion *find_slot(struct proc *p, struct mregion *r)
{
    short i;
    if (!p)
        return NULL;
    for (i = 0; i < p->tk->nmem; i++)
        if (p->tk->mem[i].reg == r)
            return &p->tk->mem[i];
    return NULL;
}

/* Make sure p's private copies of forked regions are in memory.  Runs
 * with preemption disabled (in_rom) but interrupts enabled, since
 * copying a whole TPA can take a while. */
ulong nswaps, swap_bytes, swap_ticks;     /* U:\KERN\sched */

static void swap_in(struct proc *p)
{
    ulong t0 = ticks, bytes = 0;
    /* A Pvfork child runs in its parent's memory: for swapping it *is*
     * the parent, so its writes stay where the parent will see them. */
    struct proc *me = p->vfork_parent ? p->vfork_parent : p;
    short i;

    for (i = 0; i < p->tk->nmem; i++) {
        struct mregion *r = p->tk->mem[i].reg;
        struct pregion *pr, *other;

        if (!(r->flags & M_FORKED) || r->in_place == me)
            continue;                   /* nearly always: every switch */
        pr = find_slot(me, r);
        if (!pr)
            pr = &p->tk->mem[i];
        p->in_rom++;
        other = find_slot(r->in_place, r);
        if (other && other->save)
            bytes += swap_copy(other->save, (void *)r->base, r);
        if (pr->save)
            bytes += swap_copy((void *)r->base, pr->save, r);
        r->in_place = me;
        if (r->links <= 1) {
            r->flags &= ~M_FORKED;
            mem_forked--;
            save_free(pr->save);
            pr->save = NULL;
        }
        p->in_rom--;
    }
    if (bytes) {
        icache_flush();           /* swapped memory may hold code */
        nswaps++;
        swap_bytes += bytes;
        swap_ticks += ticks - t0;
        /* no trace line here: this can run inside the clock interrupt
         * (preempting a program), where writing the trace file through
         * the ROM is not safe.  U:\KERN\sched has the totals. */
    }
}

void mem_swap_in(struct proc *p)
{
    if (!mem_forked)                    /* no Pfork copies: nothing to swap */
        return;
    swap_in(p);
}

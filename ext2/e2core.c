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
 * e2core.c - see e2core.h.
 *
 * Order of writes.  There is no journal, so blocks go out in an order that
 * leaves nothing worse than lost space when the machine stops at any point:
 *
 *   - Changed blocks stay in the buffers.  flush() writes them by class:
 *     bitmaps, data, indirect blocks (deepest first), inodes, directories.
 *     So nothing on the disk points at something not there yet.
 *   - Taking away goes the other way round.  Blocks that are given back, and
 *     links that are taken off an inode, are noted (fr[], un[]) and only
 *     carried out by commit(), after what pointed at them has been written.
 *     Freed blocks can therefore not be used again too early either.
 *   - If all buffers are changed or held, everything is flushed.  A function
 *     must therefore leave its blocks consistent whenever it calls bget().
 *
 * int may be 16 bits here: every number that can be large is an e2u32.
 */
#include "e2core.h"

#define C_BITMAP 1
#define C_DATA   2
#define C_IND1   3          /* pointers to data                           */
#define C_IND2   4
#define C_IND3   5
#define C_INODE  6
#define C_DIR    7

#define INO_SIZE 128        /* what we use of an inode                    */
#define NDIR     12

/* superblock */
#define S_INODES    0
#define S_BLOCKS    4
#define S_RBLOCKS   8
#define S_FBLOCKS   12
#define S_FINODES   16
#define S_FIRST     20
#define S_LOGBS     24
#define S_LOGFS     28
#define S_BPG       32
#define S_FPG       36
#define S_IPG       40
#define S_MTIME     44
#define S_WTIME     48
#define S_MNT       52
#define S_MAXMNT    54
#define S_MAGIC     56
#define S_STATE     58
#define S_ERRORS    60
#define S_LASTCHECK 64
#define S_REV       76
#define S_FIRSTINO  84
#define S_ISIZE     88
#define S_COMPAT    92
#define S_INCOMPAT  96
#define S_ROCOMPAT  100
#define S_UUID      104
#define S_LABEL     120
#define S_LASTMNT   136        /* 64 bytes: where it was mounted last       */

#define INCOMPAT_OK 0x0002UL        /* file type in directory entries     */
#define ROCOMPAT_OK 0x0003UL        /* sparse superblocks, large files    */

/* group descriptor, 32 bytes */
#define G_BBM    0
#define G_IBM    4
#define G_ITAB   8
#define G_FBLK   12
#define G_FINO   14
#define G_DIRS   16

/* inode */
#define I_MODE   0
#define I_UID    2
#define I_SIZE   4
#define I_ATIME  8
#define I_CTIME  12
#define I_MTIME  16
#define I_DTIME  20
#define I_GID    24
#define I_LINKS  26
#define I_BLOCKS 28
#define I_FLAGS  32
#define I_BLOCK  40
#define I_ACL    104
#define I_SIZEHI 108
#define FL_INDEX 0x1000UL
/* inodes laid out in ways this code does not know: compressed, encrypted,
 * extents, data in the inode, names without case */
#define FL_ALIEN 0x50080e04UL

struct inode {
    e2u32 ino;
    e2u8 r[INO_SIZE];
};

/* ---------------- bytes ---------------- */

static e2u16 g16(const e2u8 *p) { return (e2u16)(p[0] | (e2u16)(p[1] << 8)); }
static e2u32 g32(const e2u8 *p)
{
    return (e2u32)p[0] | (e2u32)p[1] << 8 | (e2u32)p[2] << 16 | (e2u32)p[3] << 24;
}
static void p16(e2u8 *p, e2u16 v) { p[0] = (e2u8)v; p[1] = (e2u8)(v >> 8); }
static void p32(e2u8 *p, e2u32 v)
{
    p[0] = (e2u8)v; p[1] = (e2u8)(v >> 8); p[2] = (e2u8)(v >> 16); p[3] = (e2u8)(v >> 24);
}

static void copy(void *dst, const void *src, e2u32 n)
{
    e2u8 *d = dst;
    const e2u8 *s = src;

    if ((((__SIZE_TYPE__)d | (__SIZE_TYPE__)s) & 3) == 0) {
        for (; n >= 16; n -= 16, d += 16, s += 16) {
            ((e2u32 *)d)[0] = ((const e2u32 *)s)[0];
            ((e2u32 *)d)[1] = ((const e2u32 *)s)[1];
            ((e2u32 *)d)[2] = ((const e2u32 *)s)[2];
            ((e2u32 *)d)[3] = ((const e2u32 *)s)[3];
        }
    }
    while (n--)
        *d++ = *s++;
}

static void zero(void *dst, e2u32 n)
{
    volatile e2u8 *d = dst;     /* volatile: must not become memset()     */

    while (n && ((__SIZE_TYPE__)d & 3)) {
        *d++ = 0;
        n--;
    }
    for (; n >= 4; n -= 4, d += 4)
        *(volatile e2u32 *)d = 0;
    while (n--)
        *d++ = 0;
}

static short slen(const char *s)
{
    short n = 0;
    while (s[n] && n < 300)
        n++;
    return n;
}

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

static e2u8 *gdp(struct e2fs *fs, e2u32 g) { return fs->gd + g * 32; }

static void add32(e2u8 *p, e2s32 d) { p32(p, g32(p) + (e2u32)d); }
static void add16(e2u8 *p, short d) { p16(p, (e2u16)(g16(p) + d)); }

/* ---------------- buffers ---------------- */

static short flush(struct e2fs *fs)
{
    short c, i;

    for (c = C_BITMAP; c <= C_DIR; c++)
        for (i = 0; i < fs->nbuf; i++) {
            struct e2buf *b = &fs->buf[i];
            if (b->blk && b->cls == (e2u16)c) {
                if (fs->dev->write(fs->dev->ctx, b->blk, 1, fs->bs, b->data) < 0)
                    return E2_EIO;
                b->cls = 0;
            }
        }
    fs->gone = 0;
    return E2_OK;
}

/* A block's buffer, held until bput().  rd 0: the block is new, all 0. */
static struct e2buf *bget(struct e2fs *fs, e2u32 blk, short rd, short *err)
{
    struct e2buf *b, *v;
    short i, pass;

    if (blk < fs->first || blk >= fs->nblocks || blk == 0) {
        *err = E2_EFORMAT;
        return 0;
    }
    for (i = 0; i < fs->nbuf; i++) {
        b = &fs->buf[i];
        if (b->blk == blk) {
            b->hold++;
            b->lru = ++fs->tick;
            if (!rd)
                zero(b->data, fs->bs);
            return b;
        }
    }
    for (pass = 0; pass < 2; pass++) {
        v = 0;
        for (i = 0; i < fs->nbuf; i++) {
            b = &fs->buf[i];
            if (b->hold || b->cls)
                continue;
            if (!v || !b->blk || (v->blk && b->lru < v->lru))
                v = b;
        }
        if (v)
            break;
        if ((*err = flush(fs)) < 0)
            return 0;
    }
    if (!v) {
        *err = E2_ENOMEM;
        return 0;
    }
    v->blk = 0;
    if (!rd)
        zero(v->data, fs->bs);
    else if (fs->dev->read(fs->dev->ctx, blk, 1, fs->bs, v->data) < 0) {
        *err = E2_EIO;
        return 0;
    }
    v->blk = blk;
    v->hold = 1;
    v->lru = ++fs->tick;
    return v;
}

static void bput(struct e2buf *b) { b->hold--; }
static void mark(struct e2buf *b, short cls) { b->cls = (e2u16)cls; }

/* write a new block at once: something will point at it soon */
static short bwrite(struct e2fs *fs, struct e2buf *b)
{
    if (fs->dev->write(fs->dev->ctx, b->blk, 1, fs->bs, b->data) < 0)
        return E2_EIO;
    b->cls = 0;
    return E2_OK;
}

/* forget the buffers of blocks that are written directly or given back */
static void bdrop(struct e2fs *fs, e2u32 blk, e2u32 n)
{
    short i;
    for (i = 0; i < fs->nbuf; i++) {
        struct e2buf *b = &fs->buf[i];
        if (b->blk >= blk && b->blk - blk < n && b->blk && !b->hold) {
            b->blk = 0;
            b->cls = 0;
        }
    }
}

/* ---------------- inodes ---------------- */

static struct e2buf *ibuf(struct e2fs *fs, e2u32 ino, e2u32 *off, short *err)
{
    e2u32 g, i;

    if (ino == 0 || ino > fs->ninodes) {
        *err = E2_EFORMAT;
        return 0;
    }
    g = (ino - 1) / fs->ipg;
    i = ((ino - 1) % fs->ipg) * fs->isize;
    *off = i % fs->bs;
    return bget(fs, g32(gdp(fs, g) + G_ITAB) + i / fs->bs, 1, err);
}

static short iget(struct e2fs *fs, e2u32 ino, struct inode *ip)
{
    e2u32 off;
    short err = 0;
    struct e2buf *b = ibuf(fs, ino, &off, &err);

    if (!b)
        return err;
    copy(ip->r, b->data + off, INO_SIZE);
    ip->ino = ino;
    bput(b);
    return E2_OK;
}

static short iputback(struct e2fs *fs, struct inode *ip)
{
    e2u32 off;
    short err = 0;
    struct e2buf *b = ibuf(fs, ip->ino, &off, &err);

    if (!b)
        return err;
    copy(b->data + off, ip->r, INO_SIZE);
    mark(b, C_INODE);
    bput(b);
    return E2_OK;
}

static e2u16 fmt(struct inode *ip) { return g16(ip->r + I_MODE) & E2_S_IFMT; }

/* a live inode */
static short ilive(struct e2fs *fs, e2u32 ino, struct inode *ip)
{
    short e = iget(fs, ino, ip);
    if (e < 0)
        return e;
    if (g32(ip->r + I_FLAGS) & FL_ALIEN)
        return E2_EFORMAT;
    return g16(ip->r + I_MODE) == 0 ? E2_ENOENT : E2_OK;
}

static short idir(struct e2fs *fs, e2u32 ino, struct inode *ip)
{
    short e = ilive(fs, ino, ip);
    if (e < 0)
        return e;
    return fmt(ip) == E2_S_IFDIR ? E2_OK : E2_ENOTDIR;
}

/* does i_block[] hold block numbers? */
static short hasblocks(struct inode *ip)
{
    e2u16 f = fmt(ip);
    e2u32 ea = g32(ip->r + I_ACL) ? 1 : 0;

    if (f == E2_S_IFREG || f == E2_S_IFDIR)
        return 1;
    /* a short symbolic link is kept in the inode */
    return f == E2_S_IFLNK && (g32(ip->r + I_SIZE) >= 60 ||
                               (!ea && g32(ip->r + I_BLOCKS) != 0));
}

/* ---------------- in use, and clean ---------------- */

/* The superblock is the 1024 bytes at offset 1024. */
static short sb_write(struct e2fs *fs)
{
    e2u32 sblk = 1024 / fs->bs;
    short e = 0;
    struct e2buf *b;

    if (sblk) {
        return fs->dev->write(fs->dev->ctx, 1, 1, 1024, fs->sb) < 0 ? E2_EIO : E2_OK;
    }
    /* inside block 0, which bget() does not hand out: borrow a buffer */
    b = bget(fs, fs->gdblk, 1, &e);
    if (!b)
        return e;
    if (fs->dev->read(fs->dev->ctx, 0, 1, fs->bs, b->data) < 0)
        e = E2_EIO;
    copy(b->data + 1024, fs->sb, 1024);
    if (e == 0 && fs->dev->write(fs->dev->ctx, 0, 1, fs->bs, b->data) < 0)
        e = E2_EIO;
    b->hold = 0;
    b->blk = 0;
    b->cls = 0;
    return e;
}

/* every function that changes something calls this first */
static short modify(struct e2fs *fs)
{
    if (fs->rdonly)
        return E2_EROFS;
    if (fs->changed)
        return E2_OK;
    fs->changed = 1;
    p16(fs->sb + S_STATE, (e2u16)(g16(fs->sb + S_STATE) & ~1));
    return sb_write(fs);
}

/* ---------------- giving back ---------------- */

static short commit(struct e2fs *fs);

/* Blocks nothing points at any more (in the buffers).  The caller must not
 * hold half-changed blocks: this may commit. */
static short bfree(struct e2fs *fs, e2u32 blk, e2u32 n)
{
    short e;

    if (blk < fs->first || blk >= fs->nblocks)
        return E2_EFORMAT;
    bdrop(fs, blk, n);
    if (fs->nfr) {
        short l = (short)(fs->nfr - 1);
        if (fs->fr[l].blk + fs->fr[l].n == blk) {
            fs->fr[l].n += n;
            return E2_OK;
        }
    }
    if (fs->nfr == E2_NFREE) {
        /* inside commit() everything that pointed at them is dealt with
         * by the flush in here just the same */
        e2u32 save = fs->nun;
        fs->nun = 0;
        e = commit(fs);
        fs->nun = (short)save;
        if (e < 0)
            return e;
    }
    fs->fr[fs->nfr].blk = blk;
    fs->fr[fs->nfr++].n = n;
    return E2_OK;
}

static short setbits(struct e2fs *fs, e2u32 blk, e2u32 n)   /* clear them */
{
    while (n) {
        e2u32 g = (blk - fs->first) / fs->bpg, i = (blk - fs->first) % fs->bpg;
        short err = 0;
        struct e2buf *b = bget(fs, g32(gdp(fs, g) + G_BBM), 1, &err);
        if (!b)
            return err;
        while (n && i < fs->bpg) {
            e2u8 m = (e2u8)(1 << (i & 7));
            if (b->data[i >> 3] & m) {
                b->data[i >> 3] &= (e2u8)~m;
                add16(gdp(fs, g) + G_FBLK, 1);
                add32(fs->sb + S_FBLOCKS, 1);
            }
            i++; blk++; n--;
        }
        fs->meta_dirty = 1;
        mark(b, C_BITMAP);
        bput(b);
    }
    return E2_OK;
}

static short ifree(struct e2fs *fs, e2u32 ino, short isdir)
{
    e2u32 g = (ino - 1) / fs->ipg, i = (ino - 1) % fs->ipg;
    short err = 0;
    struct e2buf *b = bget(fs, g32(gdp(fs, g) + G_IBM), 1, &err);

    if (!b)
        return err;
    if (b->data[i >> 3] & (e2u8)(1 << (i & 7))) {
        b->data[i >> 3] &= (e2u8)~(1 << (i & 7));
        add16(gdp(fs, g) + G_FINO, 1);
        add32(fs->sb + S_FINODES, 1);
        if (isdir)
            add16(gdp(fs, g) + G_DIRS, -1);
        fs->meta_dirty = 1;
    }
    mark(b, C_BITMAP);
    bput(b);
    return E2_OK;
}

static short trunc_blocks(struct e2fs *fs, struct inode *ip, e2u32 keep);

static short free_ea(struct e2fs *fs, struct inode *ip)
{
    e2u32 ea = g32(ip->r + I_ACL);
    short err = 0;
    struct e2buf *b;

    if (!ea)
        return E2_OK;
    p32(ip->r + I_ACL, 0);
    if (!(b = bget(fs, ea, 1, &err)))
        return err;
    if (g32(b->data) == 0xEA020000UL && g32(b->data + 4) > 1) {
        add32(b->data + 4, -1);
        mark(b, C_DATA);
        bput(b);
        return E2_OK;
    }
    bput(b);
    if ((err = iputback(fs, ip)) < 0)
        return err;
    return bfree(fs, ea, 1);
}

/* Take the last things off an inode without names.  Its directory entry
 * must be gone from the disk.  Its bit in the bitmap is still to be cleared
 * (ifree), after a flush(). */
static short idelete(struct e2fs *fs, struct inode *ip)
{
    short e;

    if (hasblocks(ip)) {
        if ((e = trunc_blocks(fs, ip, 0)) < 0)
            return e;
        p32(ip->r + I_SIZE, 0);
    }
    if ((e = free_ea(fs, ip)) < 0)
        return e;
    p32(ip->r + I_DTIME, fs->now ? fs->now : 1);
    p32(ip->r + I_BLOCKS, 0);
    p16(ip->r + I_LINKS, 0);
    p16(ip->r + I_MODE, 0);
    return iputback(fs, ip);
}

static short idelete1(struct e2fs *fs, struct inode *ip)
{
    short e, isdir = fmt(ip) == E2_S_IFDIR;

    if ((e = idelete(fs, ip)) < 0 || (e = flush(fs)) < 0)
        return e;
    return ifree(fs, ip->ino, isdir);
}

/* Carry out what was put off: first write what no longer points there. */
static short commit(struct e2fs *fs)
{
    struct inode in;
    short e, i, n;

    if (fs->nun && !fs->committing) {
        fs->committing = 1;
        if ((e = flush(fs)) < 0)
            goto out;
        n = fs->nun;
        for (i = 0; i < n; i++) {
            if ((e = iget(fs, fs->un[i], &in)) < 0)
                goto out;
            if (g16(in.r + I_LINKS) > 0)
                add16(in.r + I_LINKS, -1);
            p32(in.r + I_CTIME, fs->now);
            if (g16(in.r + I_LINKS) == 0 &&
                g16(in.r + I_MODE) != 0 &&
                !(fs->in_use && fs->in_use(fs->use_ctx, in.ino))) {
                /* bit 31: delete, bit 30: was a directory */
                fs->un[i] |= 0x80000000UL |
                             (fmt(&in) == E2_S_IFDIR ? 0x40000000UL : 0UL);
                e = idelete(fs, &in);
            } else {
                if (g16(in.r + I_LINKS) == 0)
                    fs->orphans++;
                e = iputback(fs, &in);
            }
            if (e < 0)
                goto out;
        }
        if ((e = flush(fs)) < 0)    /* first the inodes, then their bits */
            goto out;
        for (i = 0; i < n; i++)
            if ((fs->un[i] & 0x80000000UL) &&
                (e = ifree(fs, fs->un[i] & 0x3fffffffUL,
                           (fs->un[i] & 0x40000000UL) != 0)) < 0)
                goto out;
        fs->nun = 0;
        fs->committing = 0;
    }
    if (fs->nfr) {
        if ((e = flush(fs)) < 0)
            return e;
        n = fs->nfr;
        fs->nfr = 0;
        for (i = 0; i < n; i++)
            if ((e = setbits(fs, fs->fr[i].blk, fs->fr[i].n)) < 0)
                return e;
    }
    return E2_OK;
out:
    fs->committing = 0;
    return e;
}

/* one name less for an inode */
static short unref(struct e2fs *fs, e2u32 ino)
{
    if (fs->nun == E2_NUNLINK) {
        short e = commit(fs);
        if (e < 0)
            return e;
    }
    fs->un[fs->nun++] = ino;
    return E2_OK;
}

static e2u16 pending(struct e2fs *fs, e2u32 ino)
{
    e2u16 n = 0;
    short i;
    for (i = 0; i < fs->nun; i++)
        n += fs->un[i] == ino;
    return n;
}

/* ---------------- taking blocks and inodes ---------------- */

static e2u32 group_size(struct e2fs *fs, e2u32 g)
{
    e2u32 left = fs->nblocks - fs->first - g * fs->bpg;
    return left < fs->bpg ? left : fs->bpg;
}

/* a 0 bit in a bitmap from bit 'from' on; n if there is none */
static e2u32 findbit(const e2u8 *m, e2u32 from, e2u32 n)
{
    while (from < n) {
        if ((from & 7) == 0 && m[from >> 3] == 0xff) {
            from += 8;
            continue;
        }
        if (!(m[from >> 3] & (e2u8)(1 << (from & 7))))
            return from;
        from++;
    }
    return n;
}

static short balloc(struct e2fs *fs, e2u32 goal, e2u32 *out)
{
    e2u32 g0, g, k, i;
    short err = 0, pass;

    for (pass = 0; pass < 2; pass++) {
        if (goal < fs->first || goal >= fs->nblocks)
            goal = fs->first;
        g0 = (goal - fs->first) / fs->bpg;
        /* the group of the goal is looked at again at the end, from its
         * beginning */
        for (k = 0; k <= fs->groups; k++) {
            e2u32 n, from = k == 0 ? (goal - fs->first) % fs->bpg : 0;
            struct e2buf *b;

            g = (g0 + k) % fs->groups;
            if (g16(gdp(fs, g) + G_FBLK) == 0)
                continue;
            if (!(b = bget(fs, g32(gdp(fs, g) + G_BBM), 1, &err)))
                return err;
            n = group_size(fs, g);
            i = findbit(b->data, from, n);
            if (i < n) {
                b->data[i >> 3] |= (e2u8)(1 << (i & 7));
                mark(b, C_BITMAP);
                bput(b);
                add16(gdp(fs, g) + G_FBLK, -1);
                add32(fs->sb + S_FBLOCKS, -1);
                fs->meta_dirty = 1;
                *out = fs->first + g * fs->bpg + i;
                return E2_OK;
            }
            bput(b);
        }
        if ((!fs->nfr && !fs->nun) || fs->committing)
            break;
        if ((err = commit(fs)) < 0)         /* deleted files' space */
            return err;
    }
    return E2_ENOSPC;
}

static short ialloc(struct e2fs *fs, e2u32 dir, short isdir, e2u32 *out)
{
    e2u32 g0 = (dir - 1) / fs->ipg, g, k, i, best;
    e2u32 firstino = g32(fs->sb + S_REV) ? g32(fs->sb + S_FIRSTINO) : 11;
    short err = 0, pass;

    for (pass = 0; pass < 2; pass++) {
        if (isdir) {                /* spread folders out */
            best = 0;
            for (g = 0; g < fs->groups; g++)
                if (g16(gdp(fs, g) + G_FINO) && g16(gdp(fs, g) + G_FBLK) > best) {
                    best = g16(gdp(fs, g) + G_FBLK);
                    g0 = g;
                }
        }
        for (k = 0; k < fs->groups; k++) {
            struct e2buf *b;
            g = (g0 + k) % fs->groups;
            if (g16(gdp(fs, g) + G_FINO) == 0)
                continue;
            if (!(b = bget(fs, g32(gdp(fs, g) + G_IBM), 1, &err)))
                return err;
            i = findbit(b->data, g == 0 ? firstino - 1 : 0, fs->ipg);
            if (i < fs->ipg) {
                b->data[i >> 3] |= (e2u8)(1 << (i & 7));
                mark(b, C_BITMAP);
                bput(b);
                add16(gdp(fs, g) + G_FINO, -1);
                add32(fs->sb + S_FINODES, -1);
                if (isdir)
                    add16(gdp(fs, g) + G_DIRS, 1);
                fs->meta_dirty = 1;
                *out = g * fs->ipg + i + 1;
                return E2_OK;
            }
            bput(b);
        }
        if (!fs->nun)
            break;
        if ((err = commit(fs)) < 0)
            return err;
    }
    return E2_ENOSPC;
}

/* ---------------- the block map ---------------- */

/* way through the tree for block l: root slot, then up to 3 indexes */
static short path(struct e2fs *fs, e2u32 l, e2u32 *ix)
{
    e2u32 p = fs->ptrs;

    if (l < NDIR) {
        ix[0] = l;
        return 0;
    }
    l -= NDIR;
    if (l < p) {
        ix[0] = 12; ix[1] = l;
        return 1;
    }
    l -= p;
    if (l < p * p) {
        ix[0] = 13; ix[1] = l / p; ix[2] = l % p;
        return 2;
    }
    l -= p * p;
    if (l / p / p < p) {
        ix[0] = 14; ix[1] = l / p / p; ix[2] = l / p % p; ix[3] = l % p;
        return 3;
    }
    return E2_EFBIG;
}

/* Block l of a file: *out, 0 for a hole.  alloc: fill holes; *fresh is set
 * if the block is new.  The inode is changed in *ip only. */
static short bmap(struct e2fs *fs, struct inode *ip, e2u32 l, short alloc,
                  e2u32 *goal, e2u32 *out, short *fresh)
{
    e2u32 ix[4], b, sect = fs->bs / 512;
    short depth = path(fs, l, ix), k, e = 0;
    struct e2buf *pb = 0, *nb;
    e2u8 *slot;

    *fresh = 0;
    if (depth < 0)
        return depth;
    slot = ip->r + I_BLOCK + ix[0] * 4;
    for (k = 0; ; k++) {
        b = g32(slot);
        if (!b) {
            if (!alloc) {
                *out = 0;
                break;
            }
            /* balloc may flush: nothing is half done here */
            if ((e = balloc(fs, *goal, &b)) < 0)
                break;
            *goal = b + 1;
            if (k < depth) {        /* a new indirect block, empty */
                if (!(nb = bget(fs, b, 0, &e)))
                    break;
                mark(nb, (short)(C_IND1 + depth - k - 1));
                bput(nb);
            } else {
                *fresh = 1;
            }
            p32(slot, b);
            add32(ip->r + I_BLOCKS, (e2s32)sect);
            if (pb)
                mark(pb, (short)(C_IND1 + depth - k));
        } else if (b < fs->first || b >= fs->nblocks) {
            e = E2_EFORMAT;
            break;
        }
        if (k == depth) {
            *out = b;
            break;
        }
        if (!(nb = bget(fs, b, 1, &e)))
            break;
        if (pb)
            bput(pb);
        pb = nb;
        slot = pb->data + ix[k + 1] * 4;
    }
    if (pb)
        bput(pb);
    return e;
}

/* Give back what a block of pointers leads to, from its block 'from' on.
 * level 1: pointers to data.  whole: the block itself goes too and nothing
 * points at it any more, so its pointers need not be cleared. */
static short ind_free(struct e2fs *fs, struct inode *ip, e2u32 blk, short level,
                      e2u32 from, short whole)
{
    e2u32 span = 1, i, p, sect = fs->bs / 512;
    short e = 0, k;
    struct e2buf *b;

    for (k = 1; k < level; k++)
        span *= fs->ptrs;
    if (!(b = bget(fs, blk, 1, &e)))
        return e;
    for (i = from / span; i < fs->ptrs; i++) {
        e2u32 sub = i == from / span ? from % span : 0;
        if (!(p = g32(b->data + i * 4)))
            continue;
        if (sub == 0) {
            if (!whole) {
                p32(b->data + i * 4, 0);
                mark(b, (short)(C_IND1 + level - 1));
            }
            if (level > 1 && (e = ind_free(fs, ip, p, (short)(level - 1), 0, 1)) < 0)
                break;
            add32(ip->r + I_BLOCKS, -(e2s32)sect);
            if ((e = bfree(fs, p, 1)) < 0)
                break;
        } else if ((e = ind_free(fs, ip, p, (short)(level - 1), sub, 0)) < 0) {
            break;
        }
    }
    bput(b);
    return e;
}

/* keep the first 'keep' blocks of a file */
static short trunc_blocks(struct e2fs *fs, struct inode *ip, e2u32 keep)
{
    e2u32 p, sect = fs->bs / 512, start, span;
    e2u32 root[15];
    short i, e;

    /* first the inode lets go of everything it can, then that is freed */
    for (i = 0; i < 15; i++) {
        root[i] = 0;
        if (i < NDIR) {
            start = (e2u32)i;
        } else {
            start = NDIR;
            span = fs->ptrs;
            if (i > 12) { start += span; span *= fs->ptrs; }
            if (i > 13) start += span;
        }
        if (start >= keep) {
            root[i] = g32(ip->r + I_BLOCK + i * 4);
            p32(ip->r + I_BLOCK + i * 4, 0);
        }
    }
    if ((e = iputback(fs, ip)) < 0)
        return e;
    for (i = 0; i < 15; i++) {
        if (i >= NDIR) {
            start = NDIR;
            span = fs->ptrs;
            if (i > 12) { start += span; span *= fs->ptrs; }
            if (i > 13) start += span;
            p = g32(ip->r + I_BLOCK + i * 4);
            if (p && start < keep && keep - start < (i < 14 ? span : 0xffffffffUL)) {
                if ((e = ind_free(fs, ip, p, (short)(i - 11), keep - start, 0)) < 0)
                    return e;
            }
            if (root[i] && (e = ind_free(fs, ip, root[i], (short)(i - 11), 0, 1)) < 0)
                return e;
        }
        if (root[i]) {
            add32(ip->r + I_BLOCKS, -(e2s32)sect);
            if ((e = bfree(fs, root[i], 1)) < 0)
                return e;
        }
    }
    return iputback(fs, ip);
}

/* ---------------- reading and writing files ---------------- */

static e2s32 rdwr(struct e2fs *fs, struct inode *ip, e2u32 pos, e2u8 *buf,
                  e2u32 n, short wr)
{
    e2u32 done = 0, goal, blk, bs = fs->bs, m, off, run, nx;
    short e = 0, fresh;
    struct e2buf *b;

    goal = fs->first + (ip->ino - 1) / fs->ipg * fs->bpg;
    if (wr && pos >= bs) {          /* go on behind the block before */
        if (bmap(fs, ip, pos / bs - 1, 0, &goal, &blk, &fresh) == 0 && blk)
            goal = blk + 1;
    }
    while (done < n) {
        off = (pos + done) % bs;
        m = bs - off;
        if (m > n - done)
            m = n - done;
        if ((e = bmap(fs, ip, (pos + done) / bs, wr, &goal, &blk, &fresh)) < 0)
            break;
        if (!blk) {
            zero(buf + done, m);
        } else if (m < bs) {
            if (!(b = bget(fs, blk, (short)!fresh, &e)))
                break;
            if (wr) {
                copy(b->data + off, buf + done, m);
                mark(b, C_DATA);
            } else {
                copy(buf + done, b->data + off, m);
            }
            bput(b);
        } else {
            /* whole blocks: as many as lie together in one go */
            run = 1;
            goal = blk + 1;
            while (run < 256 && n - done >= (run + 1) * bs) {
                short e2 = bmap(fs, ip, (pos + done) / bs + run, wr, &goal, &nx, &fresh);
                if (e2 < 0 || nx != blk + run)
                    break;          /* comes round again above */
                run++;
                goal = blk + run;
            }
            m = run * bs;
            if (wr) {
                bdrop(fs, blk, run);
                if (fs->dev->write(fs->dev->ctx, blk, run, bs, buf + done) < 0) {
                    e = E2_EIO;
                    break;
                }
            } else {
                short i;
                if (fs->dev->read(fs->dev->ctx, blk, run, bs, buf + done) < 0) {
                    e = E2_EIO;
                    break;
                }
                for (i = 0; i < fs->nbuf; i++) {    /* newer in a buffer? */
                    b = &fs->buf[i];
                    if (b->blk && b->cls && b->blk >= blk && b->blk - blk < run)
                        copy(buf + done + (b->blk - blk) * bs, b->data, bs);
                }
            }
        }
        done += m;
    }
    return done ? (e2s32)done : e;
}

e2s32 e2_read(struct e2fs *fs, e2u32 ino, e2u32 pos, void *buf, e2u32 n)
{
    struct inode in;
    e2u32 size;
    short e = ilive(fs, ino, &in);

    if (e < 0)
        return e;
    if (fmt(&in) == E2_S_IFDIR)
        return E2_EISDIR;
    if (fmt(&in) != E2_S_IFREG)
        return E2_EINVAL;
    size = g32(in.r + I_SIZE);
    if (g32(in.r + I_SIZEHI) || size > 0x7fffffffUL)
        return E2_EFBIG;
    if (pos >= size)
        return 0;
    if (n > size - pos)
        n = size - pos;
    return rdwr(fs, &in, pos, buf, n, 0);
}

e2s32 e2_write(struct e2fs *fs, e2u32 ino, e2u32 pos, const void *buf, e2u32 n)
{
    struct inode in;
    e2s32 r;
    short e;

    if ((e = modify(fs)) < 0)
        return e;
    if ((e = ilive(fs, ino, &in)) < 0)
        return e;
    if (fmt(&in) != E2_S_IFREG)
        return fmt(&in) == E2_S_IFDIR ? E2_EISDIR : E2_EINVAL;
    if (g32(in.r + I_SIZEHI) || pos > 0x7fffffffUL || n > 0x7fffffffUL - pos)
        return E2_EFBIG;
    if (n == 0)
        return 0;
    /* If this has to commit to find space, the inode on the disk must not
     * be older than what is in 'in': it is not changed by commit(), as it
     * is not in un[] with its last name unless it is open, and then only
     * its link count is. */
    if (pending(fs, ino)) {
        if ((e = commit(fs)) < 0 || (e = ilive(fs, ino, &in)) < 0)
            return e;
    }
    r = rdwr(fs, &in, pos, (e2u8 *)buf, n, 1);
    if (r > 0 && pos + (e2u32)r > g32(in.r + I_SIZE))
        p32(in.r + I_SIZE, pos + (e2u32)r);
    if (r < (e2s32)n) {
        /* full: give back what was taken for the part that did not fit */
        e = trunc_blocks(fs, &in, (g32(in.r + I_SIZE) + fs->bs - 1) / fs->bs);
        if (e < 0)
            return e;
    }
    p32(in.r + I_MTIME, fs->now);
    p32(in.r + I_CTIME, fs->now);
    if ((e = iputback(fs, &in)) < 0)
        return e;
    return r;
}

short e2_truncate(struct e2fs *fs, e2u32 ino, e2u32 size)
{
    struct inode in;
    e2u32 old, blk, goal = 0;
    short e, fresh;

    if ((e = modify(fs)) < 0)
        return e;
    if (size > 0x7fffffffUL)
        return E2_EFBIG;
    if (pending(fs, ino) && (e = commit(fs)) < 0)
        return e;
    if ((e = ilive(fs, ino, &in)) < 0)
        return e;
    if (fmt(&in) != E2_S_IFREG)
        return fmt(&in) == E2_S_IFDIR ? E2_EISDIR : E2_EINVAL;
    old = g32(in.r + I_SIZE);
    p32(in.r + I_SIZE, size);
    p32(in.r + I_SIZEHI, 0);
    p32(in.r + I_MTIME, fs->now);
    p32(in.r + I_CTIME, fs->now);
    if (size < old) {
        if ((e = trunc_blocks(fs, &in, (size + fs->bs - 1) / fs->bs)) < 0)
            return e;
        if (size % fs->bs) {        /* what follows must read as 0 */
            if ((e = bmap(fs, &in, size / fs->bs, 0, &goal, &blk, &fresh)) < 0)
                return e;
            if (blk) {
                struct e2buf *b = bget(fs, blk, 1, &e);
                if (!b)
                    return e;
                zero(b->data + size % fs->bs, fs->bs - size % fs->bs);
                mark(b, C_DATA);
                bput(b);
            }
        }
    }
    return iputback(fs, &in);
}

short e2_release(struct e2fs *fs, e2u32 ino)
{
    struct inode in;
    short e;

    if (fs->rdonly)
        return E2_OK;
    if (pending(fs, ino))
        return E2_OK;               /* commit() will see it is not open */
    if ((e = iget(fs, ino, &in)) < 0)
        return e;
    if (g16(in.r + I_MODE) == 0 || g16(in.r + I_LINKS) != 0)
        return E2_OK;
    if ((e = modify(fs)) < 0 || (e = flush(fs)) < 0)
        return e;
    if (fs->orphans)
        fs->orphans--;
    return idelete1(fs, &in);
}

/* ---------------- names ---------------- */

static short alnum(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/* allowed in a name that is 8.3 already */
static short tosch(char c)
{
    const char *s = "_-!#$%&@()";
    if (alnum(c))
        return 1;
    while (*s)
        if (*s++ == c)
            return 1;
    return 0;
}

/* The hash of a name.  It is part of the format now: never change it. */
static e2u32 hash(const char *name, short len)
{
    e2u32 h = 5381;

    while (len--) {
        char c = *name++;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        h = ((h << 5) + h) ^ (e2u8)c;
    }
    h &= 0xffffffffUL;
    h ^= h >> 15;
    return h % 1679616UL;           /* 36 ^ 4 */
}

short e2_short(const char *name, short len, char *out)
{
    short i, dot = -1, o = 0, ok = len <= 12;
    e2u32 h;

    if (name[0] == '.' && (len == 1 || (len == 2 && name[1] == '.'))) {
        for (i = 0; i < len; i++)
            out[i] = '.';
        out[len] = 0;
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (name[i] == '.') {
            if (dot >= 0)
                ok = 0;             /* two dots */
            dot = i;
        } else if (ok && !tosch(up(name[i]))) {
            ok = 0;
        }
    }
    if (dot < 0) {
        if (len > 8)
            ok = 0;
    } else if (dot == 0 || dot > 8 || len - dot - 1 > 3 || dot == len - 1) {
        ok = 0;
    }
    if (ok) {
        for (i = 0; i < len; i++)
            out[i] = up(name[i]);
        out[len] = 0;
        return 0;
    }
    h = hash(name, len);
    if (dot <= 0)
        dot = len;
    for (i = 0; i < dot && o < 4; i++)
        if (alnum(up(name[i])))
            out[o++] = up(name[i]);
    for (i = 3; i >= 0; i--) {
        e2u32 q = h / 36;
        short d = (short)(h - q * 36);
        out[o + i] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        h = q;
    }
    o += 4;
    {
        short n = 0;
        for (i = (short)(dot + 1); i < len && n < 3; i++)
            if (alnum(up(name[i]))) {
                if (!n)
                    out[o++] = '.';
                out[o++] = up(name[i]);
                n++;
            }
    }
    out[o] = 0;
    return 1;
}

/* Is want[] the short form of the name?  Most are not, and that shows in
 * the first letters: those are the same in both. */
static short isshort(const char *name, short len, const char *want)
{
    char sh[13];
    short i;

    for (i = 0; i < 4 && i < len; i++) {
        char c = up(name[i]);
        if (!alnum(c))
            break;
        if (c != want[i])
            return 0;
    }
    e2_short(name, len, sh);
    for (i = 0; sh[i] && sh[i] == want[i]; i++)
        ;
    return sh[i] == want[i];
}

static short goodname(const char *s)
{
    short n = slen(s), i;

    if (n < 1 || n > E2_NAMELEN || (s[0] == '.' && (n == 1 || (n == 2 && s[1] == '.'))))
        return E2_ENAME;
    for (i = 0; i < n; i++)
        if (s[i] == '/' || s[i] == '\\' || s[i] == ':' || (e2u8)s[i] < 32)
            return E2_ENAME;
    return n;
}

static short same(const char *a, const char *b, short n, short fold)
{
    while (n--) {
        if (fold ? up(*a) != up(*b) : *a != *b)
            return 0;
        a++; b++;
    }
    return 1;
}

/* ---------------- directories ---------------- */

struct slot {
    e2u32 blk;              /* the block, */
    e2u32 off, prev;        /* the entry in it and the one before (or off) */
    e2u32 ino;
};

/* is there a sound entry at off? */
static short entry_ok(struct e2fs *fs, const e2u8 *d, e2u32 off)
{
    e2u32 rl;
    if (off + 8 > fs->bs)
        return 0;
    rl = g16(d + off + 4);
    return rl >= 8 && !(rl & 3) && off + rl <= fs->bs && (e2u32)d[off + 6] + 8 <= rl;
}

#define M_EXACT 1           /* only this very name                        */
#define M_ANY   2           /* exact, else any case, else the short form  */
#define M_CLASH 3           /* first one with the same short form         */

/* 1: found.  0: not there. */
static short dfind(struct e2fs *fs, struct inode *dp, const char *name, short len,
                   short mode, struct slot *s)
{
    e2u32 l, nb = g32(dp->r + I_SIZE) / fs->bs, off, prev, goal = 0, blk;
    short e = 0, fresh, rank = 0, r;
    char want[13];
    struct e2buf *b;

    if (mode == M_CLASH)
        e2_short(name, len, want);
    else if (mode == M_ANY && len <= 12) {
        for (r = 0; r < len; r++)
            want[r] = up(name[r]);
        want[len] = 0;
    } else
        want[0] = 0;
    for (l = 0; l < nb; l++) {
        if ((e = bmap(fs, dp, l, 0, &goal, &blk, &fresh)) < 0)
            return e;
        if (!blk)
            continue;
        if (!(b = bget(fs, blk, 1, &e)))
            return e;
        for (off = prev = 0; off < fs->bs; prev = off, off += g16(b->data + off + 4)) {
            const e2u8 *d = b->data + off;
            if (!entry_ok(fs, b->data, off)) {
                bput(b);
                return E2_EFORMAT;
            }
            if (!g32(d))
                continue;
            r = 0;
            if (mode != M_CLASH && d[6] == (e2u8)len) {
                if (same((const char *)d + 8, name, len, 0))
                    r = 3;
                else if (mode == M_ANY && same((const char *)d + 8, name, len, 1))
                    r = 2;
            }
            if (!r && want[0] && rank == 0) {
                r = isshort((const char *)d + 8, d[6], want);
            }
            if (r > rank) {
                rank = r;
                s->blk = blk;
                s->off = off;
                s->prev = prev;
                s->ino = g32(d);
                if (r == 3 || mode == M_CLASH) {
                    bput(b);
                    return 1;
                }
            }
        }
        bput(b);
    }
    return rank != 0;
}

static e2u8 ftype(e2u16 mode)
{
    switch (mode & E2_S_IFMT) {
    case E2_S_IFREG: return 1;
    case E2_S_IFDIR: return 2;
    case 0x2000: return 3;
    case 0x6000: return 4;
    case 0x1000: return 5;
    case 0xc000: return 6;
    case E2_S_IFLNK: return 7;
    }
    return 0;
}

static short dtouch(struct e2fs *fs, struct inode *dp)
{
    p32(dp->r + I_MTIME, fs->now);
    p32(dp->r + I_CTIME, fs->now);
    /* an index of the names, made by Linux, is no longer right */
    p32(dp->r + I_FLAGS, g32(dp->r + I_FLAGS) & ~FL_INDEX);
    return iputback(fs, dp);
}

/* add a name; *atblk: the block it went into */
static short dadd(struct e2fs *fs, struct inode *dp, const char *name, short len,
                  e2u32 ino, e2u16 mode, e2u32 *atblk)
{
    e2u32 l, nb = g32(dp->r + I_SIZE) / fs->bs, off, goal, blk, need, used, rl;
    short e = 0, fresh;
    struct e2buf *b;
    e2u8 *d;

    /* A name that was taken out of another block of this directory may be
     * the very one that comes in now: out first, or a crash leaves two. */
    if ((fs->gone == dp->ino || fs->gone == 1) && (e = flush(fs)) < 0)
        return e;
    need = 8 + (((e2u32)len + 3) & ~3UL);
    goal = fs->first + (dp->ino - 1) / fs->ipg * fs->bpg;
    for (l = 0; ; l++) {
        if (l == nb) {
            /* one block more: on the disk before anything points at it */
            if ((e = bmap(fs, dp, l, 1, &goal, &blk, &fresh)) < 0) {
                iputback(fs, dp);   /* it may have got an indirect block */
                return e;
            }
            if (!(b = bget(fs, blk, 0, &e)))
                return e;
            p16(b->data + 4, (e2u16)fs->bs);
            if ((e = bwrite(fs, b)) < 0) {
                bput(b);
                return e;
            }
            p32(dp->r + I_SIZE, (l + 1) * fs->bs);
            if ((e = iputback(fs, dp)) < 0) {
                bput(b);
                return e;
            }
        } else {
            if ((e = bmap(fs, dp, l, 0, &goal, &blk, &fresh)) < 0)
                return e;
            if (!blk)
                continue;
            goal = blk + 1;
            if (!(b = bget(fs, blk, 1, &e)))
                return e;
        }
        for (off = 0; off < fs->bs; off += rl) {
            if (!entry_ok(fs, b->data, off)) {
                bput(b);
                return E2_EFORMAT;
            }
            d = b->data + off;
            rl = g16(d + 4);
            used = g32(d) ? 8 + (((e2u32)d[6] + 3) & ~3UL) : 0;
            if (rl - used < need)
                continue;
            if (used) {
                p16(d + 4, (e2u16)used);
                d += used;
                p16(d + 4, (e2u16)(rl - used));
            }
            p32(d, ino);
            d[6] = (e2u8)len;
            d[7] = g32(fs->sb + S_INCOMPAT) & 2 ? ftype(mode) : 0;
            copy(d + 8, name, (e2u32)len);
            mark(b, C_DIR);
            *atblk = blk;
            bput(b);
            return dtouch(fs, dp);
        }
        bput(b);
    }
}

static short dremove(struct e2fs *fs, struct inode *dp, struct slot *s)
{
    short e = 0;
    struct e2buf *b = bget(fs, s->blk, 1, &e);

    if (!b)
        return e;
    if (s->prev != s->off)
        p16(b->data + s->prev + 4, (e2u16)(g16(b->data + s->prev + 4) +
                                           g16(b->data + s->off + 4)));
    else
        p32(b->data + s->off, 0);
    mark(b, C_DIR);
    bput(b);
    fs->gone = fs->gone == 0 || fs->gone == dp->ino ? dp->ino : 1;
    return dtouch(fs, dp);
}

short e2_readdir(struct e2fs *fs, e2u32 dir, struct e2dir *p, char *name, e2u32 *ino)
{
    struct inode di;
    e2u32 goal = 0, blk, off, want, size;
    short e = idir(fs, dir, &di), fresh;
    struct e2buf *b;

    if (e < 0)
        return e;
    size = g32(di.r + I_SIZE);
    while (p->pos < size) {
        if ((e = bmap(fs, &di, p->pos / fs->bs, 0, &goal, &blk, &fresh)) < 0)
            return e;
        want = p->pos % fs->bs;
        if (blk) {
            if (!(b = bget(fs, blk, 1, &e)))
                return e;
            /* walk from the start: entries may have gone since last time */
            for (off = 0; off < fs->bs; off += g16(b->data + off + 4)) {
                const e2u8 *d = b->data + off;
                if (!entry_ok(fs, b->data, off)) {
                    bput(b);
                    return E2_EFORMAT;
                }
                if (off < want || !g32(d))
                    continue;
                copy(name, d + 8, d[6]);
                name[d[6]] = 0;
                *ino = g32(d);
                p->pos = p->pos - want + off + g16(d + 4);
                bput(b);
                return 1;
            }
            bput(b);
        }
        p->pos = (p->pos / fs->bs + 1) * fs->bs;
    }
    return 0;
}

short e2_lookup(struct e2fs *fs, e2u32 dir, const char *name, e2u32 *ino)
{
    struct inode di;
    struct slot s;
    short e = idir(fs, dir, &di), n = slen(name);

    if (e < 0)
        return e;
    if (n < 1 || n > E2_NAMELEN)
        return E2_ENAME;
    if ((e = dfind(fs, &di, name, n, M_ANY, &s)) < 0)
        return e;
    if (!e)
        return E2_ENOENT;
    *ino = s.ino;
    return E2_OK;
}

short e2_hidden(struct e2fs *fs, e2u32 dir, const char *name)
{
    struct inode di;
    struct slot a, b;
    short e, n = slen(name);

    if (fs->ours)
        return 0;
    if ((e = idir(fs, dir, &di)) < 0)
        return e;
    if ((e = dfind(fs, &di, name, n, M_EXACT, &a)) <= 0)
        return e < 0 ? e : E2_ENOENT;
    if ((e = dfind(fs, &di, name, n, M_CLASH, &b)) < 0)
        return e;
    return e && (a.blk != b.blk || a.off != b.off);
}

/* may this name be made in the directory? */
static short vacant(struct e2fs *fs, struct inode *dp, const char *name, short n)
{
    struct slot s;
    short e = dfind(fs, dp, name, n, M_CLASH, &s), r;
    struct e2buf *b;

    if (e <= 0)
        return e;
    if (!(b = bget(fs, s.blk, 1, &e)))
        return e;
    r = b->data[s.off + 6] == (e2u8)n &&
        same((char *)b->data + s.off + 8, name, n, 1) ? E2_EEXIST : E2_ECLASH;
    bput(b);
    return r;
}

/* the common part of making things: checks, inode; *dp is the directory */
static short newnode(struct e2fs *fs, e2u32 dir, const char *name, e2u16 mode,
                     struct inode *dp, struct inode *ip)
{
    short e, n;

    if ((e = modify(fs)) < 0)
        return e;
    if ((n = goodname(name)) < 0)
        return n;
    /* links and parents that are about to go must not be counted on */
    if (pending(fs, dir) && (e = commit(fs)) < 0)
        return e;
    if ((e = idir(fs, dir, dp)) < 0)
        return e;
    if (g16(dp->r + I_LINKS) == 0)
        return E2_ENOENT;
    if ((e = vacant(fs, dp, name, n)) < 0)
        return e;
    if ((e = ialloc(fs, dir, (short)((mode & E2_S_IFMT) == E2_S_IFDIR), &ip->ino)) < 0)
        return e;
    zero(ip->r, INO_SIZE);
    p16(ip->r + I_MODE, mode);
    p32(ip->r + I_ATIME, fs->now);
    p32(ip->r + I_CTIME, fs->now);
    p32(ip->r + I_MTIME, fs->now);
    p16(ip->r + I_LINKS, 1);
    if ((e = idir(fs, dir, dp)) < 0)    /* ialloc may have committed */
        return e;
    return n;
}

/* making it failed half way: take the inode back */
static short undo(struct e2fs *fs, struct inode *ip, short why)
{
    short e = flush(fs);
    if (e == 0)
        idelete1(fs, ip);
    return why;
}

short e2_create(struct e2fs *fs, e2u32 dir, const char *name, e2u16 mode, e2u32 *ino)
{
    struct inode di, in;
    e2u32 at;
    short e, n = newnode(fs, dir, name, (e2u16)(E2_S_IFREG | (mode & 07777)), &di, &in);

    if (n < 0)
        return n;
    if ((e = iputback(fs, &in)) < 0)
        return e;
    if ((e = dadd(fs, &di, name, n, in.ino, g16(in.r + I_MODE), &at)) < 0)
        return undo(fs, &in, e);
    *ino = in.ino;
    return E2_OK;
}

short e2_symlink(struct e2fs *fs, e2u32 dir, const char *name, const char *to)
{
    struct inode di, in;
    e2u32 at;
    e2u32 len = 0;
    short e, n;

    while (to[len] && len < fs->bs)
        len++;
    if (len == 0 || len >= fs->bs)
        return E2_ENAME;
    n = newnode(fs, dir, name, E2_S_IFLNK | 0777, &di, &in);
    if (n < 0)
        return n;
    if (len < 60) {
        copy(in.r + I_BLOCK, to, len);
        p32(in.r + I_SIZE, len);
    } else {
        /* size first: it says that i_block holds block numbers */
        p32(in.r + I_SIZE, len);
        if (rdwr(fs, &in, 0, (e2u8 *)to, len, 1) != (e2s32)len)
            return undo(fs, &in, E2_ENOSPC);
    }
    if ((e = iputback(fs, &in)) < 0)
        return e;
    if ((e = dadd(fs, &di, name, n, in.ino, E2_S_IFLNK, &at)) < 0)
        return undo(fs, &in, e);
    return E2_OK;
}

e2s32 e2_readlink(struct e2fs *fs, e2u32 ino, char *buf, e2u32 max)
{
    struct inode in;
    e2u32 n;
    e2s32 r;
    short e = ilive(fs, ino, &in);

    if (e < 0)
        return e;
    if (fmt(&in) != E2_S_IFLNK)
        return E2_EINVAL;
    n = g32(in.r + I_SIZE);
    if (n + 1 > max)
        return E2_ENAME;
    if (!hasblocks(&in))
        copy(buf, in.r + I_BLOCK, n);
    else if ((r = rdwr(fs, &in, 0, (e2u8 *)buf, n, 0)) < 0)
        return r;
    buf[n] = 0;
    return (e2s32)n;
}

short e2_mkdir(struct e2fs *fs, e2u32 dir, const char *name, e2u16 mode, e2u32 *ino)
{
    struct inode di, in;
    struct e2buf *b;
    e2u32 at, goal, blk;
    short e = 0, n, fresh;

    n = newnode(fs, dir, name, (e2u16)(E2_S_IFDIR | (mode & 07777)), &di, &in);
    if (n < 0)
        return n;
    if (g16(di.r + I_LINKS) >= 32000)
        return undo(fs, &in, E2_EMLINK);
    goal = fs->first + (in.ino - 1) / fs->ipg * fs->bpg;
    if ((e = bmap(fs, &in, 0, 1, &goal, &blk, &fresh)) < 0)
        return undo(fs, &in, e);
    if (!(b = bget(fs, blk, 0, &e)))
        return e;
    p32(b->data, in.ino);
    p16(b->data + 4, 12);
    b->data[6] = 1;
    b->data[8] = '.';
    p32(b->data + 12, dir);
    p16(b->data + 16, (e2u16)(fs->bs - 12));
    b->data[18] = 2;
    b->data[20] = b->data[21] = '.';
    if (g32(fs->sb + S_INCOMPAT) & 2)
        b->data[7] = b->data[19] = 2;
    e = bwrite(fs, b);
    bput(b);
    if (e < 0)
        return e;
    p32(in.r + I_SIZE, fs->bs);
    p16(in.r + I_LINKS, 2);
    if ((e = iputback(fs, &in)) < 0)
        return e;
    /* balloc may have committed: the parent afresh, and its new link */
    if ((e = idir(fs, dir, &di)) < 0)
        return e;
    add16(di.r + I_LINKS, 1);
    if ((e = dadd(fs, &di, name, n, in.ino, E2_S_IFDIR, &at)) < 0) {
        add16(di.r + I_LINKS, -1);
        iputback(fs, &di);
        return undo(fs, &in, e);
    }
    *ino = in.ino;
    return E2_OK;
}

short e2_link(struct e2fs *fs, e2u32 ino, e2u32 dir, const char *name)
{
    struct inode di, in;
    e2u32 at;
    short e, n;

    if ((e = modify(fs)) < 0)
        return e;
    if ((n = goodname(name)) < 0)
        return n;
    if ((pending(fs, ino) || pending(fs, dir)) && (e = commit(fs)) < 0)
        return e;
    if ((e = idir(fs, dir, &di)) < 0 || (e = ilive(fs, ino, &in)) < 0)
        return e;
    if (fmt(&in) == E2_S_IFDIR)
        return E2_EISDIR;
    if (g16(in.r + I_LINKS) == 0 || g16(di.r + I_LINKS) == 0)
        return E2_ENOENT;
    if (g16(in.r + I_LINKS) >= 32000)
        return E2_EMLINK;
    if ((e = vacant(fs, &di, name, n)) < 0)
        return e;
    add16(in.r + I_LINKS, 1);
    p32(in.r + I_CTIME, fs->now);
    if ((e = iputback(fs, &in)) < 0)
        return e;
    if ((e = dadd(fs, &di, name, n, ino, g16(in.r + I_MODE), &at)) < 0) {
        unref(fs, ino);
        return e;
    }
    return E2_OK;
}

short e2_unlink(struct e2fs *fs, e2u32 dir, const char *name)
{
    struct inode di, in;
    struct slot s;
    short e, n;

    if ((e = modify(fs)) < 0)
        return e;
    if ((n = goodname(name)) < 0)
        return n;
    if ((e = idir(fs, dir, &di)) < 0)
        return e;
    if ((e = dfind(fs, &di, name, n, M_ANY, &s)) <= 0)
        return e < 0 ? e : E2_ENOENT;
    if ((e = iget(fs, s.ino, &in)) < 0)
        return e;
    if (fmt(&in) == E2_S_IFDIR)
        return E2_EISDIR;
    if ((e = dremove(fs, &di, &s)) < 0)
        return e;
    return unref(fs, s.ino);
}

static short dempty(struct e2fs *fs, struct inode *dp)
{
    e2u32 l, off, goal = 0, blk;
    short e = 0, fresh;
    struct e2buf *b;

    for (l = 0; l < g32(dp->r + I_SIZE) / fs->bs; l++) {
        if ((e = bmap(fs, dp, l, 0, &goal, &blk, &fresh)) < 0)
            return e;
        if (!blk)
            continue;
        if (!(b = bget(fs, blk, 1, &e)))
            return e;
        for (off = 0; off < fs->bs; off += g16(b->data + off + 4)) {
            const e2u8 *d = b->data + off;
            if (!entry_ok(fs, b->data, off)) {
                bput(b);
                return E2_EFORMAT;
            }
            if (g32(d) && !(d[8] == '.' && (d[6] == 1 || (d[6] == 2 && d[9] == '.')))) {
                bput(b);
                return 0;
            }
        }
        bput(b);
    }
    return 1;
}

/* an empty directory loses its name in dp: links "." , its name and the
 * ".." of the parent */
static short dgone(struct e2fs *fs, e2u32 parent, e2u32 ino)
{
    short e;
    if ((e = unref(fs, ino)) < 0 || (e = unref(fs, ino)) < 0)
        return e;
    return unref(fs, parent);
}

short e2_rmdir(struct e2fs *fs, e2u32 dir, const char *name)
{
    struct inode di, in;
    struct slot s;
    short e, n;

    if ((e = modify(fs)) < 0)
        return e;
    if ((n = goodname(name)) < 0)
        return n;
    if (fs->nun > E2_NUNLINK - 3 && (e = commit(fs)) < 0)
        return e;                   /* the three below stay together */
    if ((e = idir(fs, dir, &di)) < 0)
        return e;
    if ((e = dfind(fs, &di, name, n, M_ANY, &s)) <= 0)
        return e < 0 ? e : E2_ENOENT;
    if ((e = idir(fs, s.ino, &in)) < 0)
        return e;
    if ((e = dempty(fs, &in)) <= 0)
        return e < 0 ? e : E2_ENOTEMPTY;
    if ((e = dremove(fs, &di, &s)) < 0)
        return e;
    return dgone(fs, dir, s.ino);
}

/* is directory 'what' the directory 'where' or above it? */
static short above(struct e2fs *fs, e2u32 what, e2u32 where)
{
    struct inode in;
    struct slot s;
    short e, depth;

    for (depth = 0; depth < 1000; depth++) {
        if (where == what)
            return 1;
        if (where == E2_ROOT)
            return 0;
        if ((e = idir(fs, where, &in)) < 0)
            return e;
        if ((e = dfind(fs, &in, "..", 2, M_EXACT, &s)) <= 0)
            return e < 0 ? e : E2_EFORMAT;
        where = s.ino;
    }
    return E2_EFORMAT;
}

short e2_rename(struct e2fs *fs, e2u32 odir, const char *oname, e2u32 ndir,
                const char *nname)
{
    /* two inodes at a time: this runs on small kernel stacks.  'in' is the
     * old directory, then the file, the one in its way, the file again, and
     * at the end the old directory */
    struct inode nd, in;
    struct slot os, ns;
    struct e2buf *b;
    e2u32 at, victim = 0;
    short e, on = slen(oname), nn, isdir, self;
    e2u16 mode;

    if ((e = modify(fs)) < 0)
        return e;
    if ((e = goodname(oname)) < 0 || (nn = goodname(nname)) < 0)
        return E2_ENAME;
    if ((fs->nun > E2_NUNLINK - 5 || pending(fs, ndir) || pending(fs, odir)) &&
        (e = commit(fs)) < 0)
        return e;
    if ((e = idir(fs, odir, &in)) < 0 || (e = idir(fs, ndir, &nd)) < 0)
        return e;
    if ((e = dfind(fs, &in, oname, on, M_ANY, &os)) <= 0)
        return e < 0 ? e : E2_ENOENT;
    if ((e = ilive(fs, os.ino, &in)) < 0)
        return e;
    isdir = fmt(&in) == E2_S_IFDIR;
    mode = g16(in.r + I_MODE);
    if (isdir && odir != ndir) {
        if ((e = above(fs, os.ino, ndir)) != 0)
            return e < 0 ? e : E2_EINVAL;
        if (g16(nd.r + I_LINKS) >= 32000)
            return E2_EMLINK;
    }
    /* what has the new name, or a name with the same short form? */
    if ((e = dfind(fs, &nd, nname, nn, M_CLASH, &ns)) < 0)
        return e;
    self = e && ns.blk == os.blk && ns.off == os.off;
    if (self && on == nn) {
        /* to its own name: only if the spelling changes, and then in place */
        if (!(b = bget(fs, os.blk, 1, &e)))
            return e;
        if (same((char *)b->data + os.off + 8, nname, nn, 1)) {
            copy(b->data + os.off + 8, nname, (e2u32)nn);
            mark(b, C_DIR);
            bput(b);
            if ((e = idir(fs, odir, &in)) < 0)
                return e;
            return dtouch(fs, &in);
        }
        bput(b);
    }
    if (e && !self) {
        if ((e = vacant(fs, &nd, nname, nn)) != E2_EEXIST)
            return e;
        if (ns.ino == os.ino)
            return E2_OK;           /* two names of one file: nothing to do */
        if ((e = ilive(fs, ns.ino, &in)) < 0)
            return e;
        if (isdir != (fmt(&in) == E2_S_IFDIR))
            return isdir ? E2_ENOTDIR : E2_EISDIR;
        if (isdir && (e = dempty(fs, &in)) <= 0)
            return e < 0 ? e : E2_ENOTEMPTY;
        victim = ns.ino;
    }

    if (isdir && odir != ndir) {    /* its ".." will count there */
        add16(nd.r + I_LINKS, 1);
        if ((e = iputback(fs, &nd)) < 0)
            return e;
    }
    /* While both names exist the file has two links: whoever stops the
     * machine now loses nothing. */
    if ((e = ilive(fs, os.ino, &in)) < 0)
        return e;
    add16(in.r + I_LINKS, 1);
    if ((e = iputback(fs, &in)) < 0)
        return e;
    if (victim) {
        /* the entry changes over in one go; the spelling stays the old one
         * if only upper and lower case differ */
        if (!(b = bget(fs, ns.blk, 1, &e)))
            return e;
        p32(b->data + ns.off, os.ino);
        if (g32(fs->sb + S_INCOMPAT) & 2)
            b->data[ns.off + 7] = ftype(mode);
        copy(b->data + ns.off + 8, nname, (e2u32)nn);
        mark(b, C_DIR);
        bput(b);
        if ((e = dtouch(fs, &nd)) < 0)
            return e;
    } else if ((e = dadd(fs, &nd, nname, nn, os.ino, mode, &at)) < 0) {
        unref(fs, os.ino);
        if (isdir && odir != ndir)
            unref(fs, ndir);
        return e;
    }
    /* the new name goes to the disk before the old one goes away */
    if ((e = flush(fs)) < 0)
        return e;
    if (isdir && odir != ndir) {
        struct slot ds;
        if ((e = dfind(fs, &in, "..", 2, M_EXACT, &ds)) <= 0)
            return e < 0 ? e : E2_EFORMAT;
        if (!(b = bget(fs, ds.blk, 1, &e)))
            return e;
        p32(b->data + ds.off, ndir);
        mark(b, C_DIR);
        bput(b);
        /* on the disk before the old parent forgets it */
        if ((e = flush(fs)) < 0)
            return e;
    }
    /* find it again: the new entry may have been cut out of the old one */
    if ((e = idir(fs, odir, &in)) < 0)
        return e;
    {
        e2u32 off, prev, stop = 0;
        if (!(b = bget(fs, os.blk, 1, &e)))
            return e;
        for (off = prev = 0; off < fs->bs; prev = off, off += g16(b->data + off + 4)) {
            if (!entry_ok(fs, b->data, off))
                break;
            if (off == os.off) {
                os.prev = prev;
                stop = 1;
                break;
            }
        }
        bput(b);
        if (!stop)
            return E2_EFORMAT;
    }
    if ((e = dremove(fs, &in, &os)) < 0)
        return e;
    if ((e = unref(fs, os.ino)) < 0)
        return e;
    if (isdir && odir != ndir && (e = unref(fs, odir)) < 0)
        return e;
    if (victim) {
        if (isdir)
            return dgone(fs, ndir, victim);
        return unref(fs, victim);
    }
    return E2_OK;
}

/* ---------------- the rest ---------------- */

short e2_stat(struct e2fs *fs, e2u32 ino, struct e2stat *st)
{
    struct inode in;
    short e = ilive(fs, ino, &in);

    if (e < 0)
        return e;
    st->ino = ino;
    st->mode = g16(in.r + I_MODE);
    st->uid = g16(in.r + I_UID);
    st->gid = g16(in.r + I_GID);
    st->nlink = (e2u16)(g16(in.r + I_LINKS) - pending(fs, ino));
    st->size = g32(in.r + I_SIZE);
    st->blocks512 = g32(in.r + I_BLOCKS);
    st->atime = g32(in.r + I_ATIME);
    st->mtime = g32(in.r + I_MTIME);
    st->ctime = g32(in.r + I_CTIME);
    return E2_OK;
}

short e2_setattr(struct e2fs *fs, e2u32 ino, e2u16 mode, e2u16 uid, e2u16 gid,
                 e2u32 atime, e2u32 mtime)
{
    struct inode in;
    short e;

    if ((e = modify(fs)) < 0)
        return e;
    if ((e = ilive(fs, ino, &in)) < 0)
        return e;
    p16(in.r + I_MODE, (e2u16)(fmt(&in) | (mode & 07777)));
    p16(in.r + I_UID, uid);
    p16(in.r + I_GID, gid);
    p32(in.r + I_ATIME, atime);
    p32(in.r + I_MTIME, mtime);
    p32(in.r + I_CTIME, fs->now);
    return iputback(fs, &in);
}

void e2_df(struct e2fs *fs, e2u32 *blocks, e2u32 *bfree_, e2u32 *inodes, e2u32 *ifree_)
{
    e2u32 f = g32(fs->sb + S_FBLOCKS);
    short i;
    for (i = 0; i < fs->nfr; i++)
        f += fs->fr[i].n;
    *blocks = fs->nblocks - fs->first;
    *bfree_ = f;
    *inodes = fs->ninodes;
    *ifree_ = g32(fs->sb + S_FINODES);
}

short e2_sync(struct e2fs *fs)
{
    short e;

    if (fs->rdonly)
        return E2_OK;
    while (fs->nfr || fs->nun)
        if ((e = commit(fs)) < 0)
            return e;
    if ((e = flush(fs)) < 0)
        return e;
    if (fs->meta_dirty) {
        if (fs->dev->write(fs->dev->ctx, fs->gdblk, fs->gdn, fs->bs, fs->gd) < 0)
            return E2_EIO;
        p32(fs->sb + S_WTIME, fs->now);
        if ((e = sb_write(fs)) < 0)
            return e;
        fs->meta_dirty = 0;
    }
    return E2_OK;
}

short e2_unmount(struct e2fs *fs)
{
    return e2_idle(fs);
}

short e2_idle(struct e2fs *fs)
{
    short e;

    if (fs->rdonly || !fs->changed)
        return E2_OK;
    if ((e = e2_sync(fs)) < 0)
        return e;
    if (fs->orphans)
        return E2_OK;           /* their space is not free yet: not clean */
    if (!fs->unclean)
        p16(fs->sb + S_STATE, (e2u16)(g16(fs->sb + S_STATE) | 1));
    p32(fs->sb + S_WTIME, fs->now);
    if ((e = sb_write(fs)) < 0)
        return e;
    fs->changed = 0;
    return E2_OK;
}

void e2_getlabel(struct e2fs *fs, char *out)
{
    copy(out, fs->sb + S_LABEL, 16);
    out[16] = 0;
}

short e2_setlabel(struct e2fs *fs, const char *label)
{
    short i, e = modify(fs);

    if (e < 0)
        return e;
    zero(fs->sb + S_LABEL, 16);
    for (i = 0; i < 16 && label[i]; i++)
        fs->sb[S_LABEL + i] = (e2u8)label[i];
    fs->meta_dirty = 1;
    return E2_OK;
}

static e2u32 al4(e2u32 n) { return (n + 3) & ~3UL; }

e2u32 e2_memsize(e2u32 size_k, e2u32 bs, short nbuf)
{
    e2u32 blocks = size_k / (bs / 1024), groups = (blocks + bs * 8 - 1) / (bs * 8);
    e2u32 gdn = (groups * 32 + bs - 1) / bs;
    return 16 + gdn * bs + (e2u32)nbuf * (al4(sizeof(struct e2buf)) + bs) + 16;
}

short e2_mount(struct e2fs *fs, struct e2dev *dev, short flags, void *mem,
               e2u32 memlen, e2u32 now)
{
    e2u8 *m = mem;
    e2u32 i, need;

    zero(fs, sizeof *fs);
    fs->dev = dev;
    fs->now = now;
    fs->rdonly = flags & E2_RDONLY ? 1 : 0;
    if (dev->size_k < 60)
        return E2_EFORMAT;
    if (dev->read(dev->ctx, 1, 1, 1024, fs->sb) < 0)
        return E2_EIO;
    if (g16(fs->sb + S_MAGIC) != 0xEF53)
        return E2_EFORMAT;
    if (g32(fs->sb + S_LOGBS) > 2)
        return E2_EFEATURE;
    if (g32(fs->sb + S_REV) > 0) {
        if (g32(fs->sb + S_INCOMPAT) & ~INCOMPAT_OK)
            return E2_EFEATURE;
        if ((g32(fs->sb + S_ROCOMPAT) & ~ROCOMPAT_OK) && !fs->rdonly)
            return E2_EFEATURE;
        if ((g32(fs->sb + S_COMPAT) & 4) && !fs->rdonly)
            return E2_EFEATURE;             /* a journal: ext3 */
        fs->isize = g16(fs->sb + S_ISIZE);
        if (g32(fs->sb + S_FIRSTINO) != 11)
            return E2_EFORMAT;
    } else {
        fs->isize = 128;
        zero(fs->sb + S_COMPAT, 12);
    }
    fs->bs = 1024UL << g32(fs->sb + S_LOGBS);
    fs->ptrs = fs->bs / 4;
    fs->nblocks = g32(fs->sb + S_BLOCKS);
    fs->ninodes = g32(fs->sb + S_INODES);
    fs->first = g32(fs->sb + S_FIRST);
    fs->bpg = g32(fs->sb + S_BPG);
    fs->ipg = g32(fs->sb + S_IPG);
    if (fs->isize < 128 || fs->isize > fs->bs || (fs->isize & (fs->isize - 1)) ||
        fs->bpg == 0 || fs->bpg > fs->bs * 8 || fs->ipg == 0 || fs->ipg > fs->bs * 8 ||
        fs->first != (fs->bs == 1024 ? 1UL : 0UL) || fs->nblocks <= fs->first ||
        fs->nblocks > dev->size_k / (fs->bs / 1024))
        return E2_EFORMAT;
    fs->groups = (fs->nblocks - fs->first + fs->bpg - 1) / fs->bpg;
    if (fs->ninodes != fs->groups * fs->ipg)
        return E2_EFORMAT;
    fs->gdblk = fs->first + 1;
    fs->gdn = (fs->groups * 32 + fs->bs - 1) / fs->bs;

    i = (e2u32)((__SIZE_TYPE__)m & 7);
    if (i) {
        m += 8 - i;
        memlen -= 8 - i;
    }
    need = fs->gdn * fs->bs;
    if (memlen < need)
        return E2_ENOMEM;
    fs->gd = m;
    m += need;
    memlen -= need;
    i = memlen / (al4(sizeof(struct e2buf)) + fs->bs);
    if (i < 8)
        return E2_ENOMEM;
    fs->nbuf = (short)(i > 512 ? 512 : i);
    fs->buf = (struct e2buf *)m;
    m += (e2u32)fs->nbuf * al4(sizeof(struct e2buf));
    for (i = 0; i < (e2u32)fs->nbuf; i++) {
        struct e2buf *b = (struct e2buf *)((e2u8 *)fs->buf + 0) + i;
        zero(b, sizeof *b);
        b->data = m + i * fs->bs;
    }
    if (dev->read(dev->ctx, fs->gdblk, fs->gdn, fs->bs, fs->gd) < 0)
        return E2_EIO;
    for (i = 0; i < fs->groups; i++) {
        e2u8 *g = gdp(fs, i);
        e2u32 it = g32(g + G_ITAB);
        if (g32(g + G_BBM) < fs->first || g32(g + G_BBM) >= fs->nblocks ||
            g32(g + G_IBM) < fs->first || g32(g + G_IBM) >= fs->nblocks ||
            it < fs->first || it >= fs->nblocks ||
            fs->nblocks - it < fs->ipg * fs->isize / fs->bs)
            return E2_EFORMAT;
    }
    if (!(g16(fs->sb + S_STATE) & 1) || (g16(fs->sb + S_STATE) & 2)) {
        fs->unclean = 1;
        if (!fs->rdonly && !(flags & E2_FORCE))
            return E2_ECHECK;
    }
    /* Linux puts the folder it mounts it on here.  While our own mark is
     * there no other program has made files in it, so no folder has two
     * names with the same short form. */
    fs->ours = 1;
    for (i = 0; i < 7; i++)
        if (fs->sb[S_LASTMNT + i] != (e2u8)"SpriNT"[i])
            fs->ours = 0;
    p32(fs->sb + S_MTIME, now);         /* written with the first change */
    add16(fs->sb + S_MNT, 1);
    return E2_OK;
}

/* ---------------- making one ---------------- */

static short power(e2u32 n, e2u32 b)
{
    while (n > 1 && n % b == 0)
        n /= b;
    return n == 1;
}

static short has_super(e2u32 g)
{
    return g < 2 || power(g, 3) || power(g, 5) || power(g, 7);
}

static void setrange(e2u8 *m, e2u32 a, e2u32 n)
{
    for (; n; a++, n--)
        m[a >> 3] |= (e2u8)(1 << (a & 7));
}

short e2_mkfs(struct e2dev *dev, e2u32 bs, e2u32 inodes, const char *label,
              const e2u8 *uuid, e2u32 now, void *work)
{
    e2u8 *w = work, *sb = w + bs;       /* a block, and a block with the sb */
    e2u32 nb, first, bpg = bs * 8, groups, ipg, itb, gdn, g, i, last;
    e2u32 freeb = 0, freei = 0;
    short lg = bs == 1024 ? 0 : bs == 2048 ? 1 : 2;

    if (bs != 1024 && bs != 2048 && bs != 4096)
        return E2_EINVAL;
    if (dev->size_k >= 0x200000UL)
        return E2_EFBIG;                    /* TOS files end at 2 GB */
    first = bs == 1024;
    nb = dev->size_k / (bs / 1024);
    if (nb < 64)
        return E2_EINVAL;
    if (!inodes)
        inodes = dev->size_k / 4;
again:
    groups = (nb - first + bpg - 1) / bpg;
    gdn = (groups * 32 + bs - 1) / bs;
    ipg = (inodes + groups - 1) / groups;
    if (ipg < 16)
        ipg = 16;
    i = bs / 128;
    ipg = (ipg + i - 1) / i * i;            /* whole blocks of inodes */
    ipg = (ipg + 7) & ~7UL;
    if (ipg > bpg)
        ipg = bpg;
    itb = ipg / i;
    /* a last group with next to no room is left out */
    last = nb - first - (groups - 1) * bpg;
    if (last < 1 + gdn + 2 + itb + 50) {
        if (groups == 1)
            return E2_EINVAL;
        nb = first + (groups - 1) * bpg;
        goto again;
    }

    /* the groups: bitmaps and inode tables; descriptors at the end */
    for (g = 0; g < groups; g++) {
        e2u32 base = first + g * bpg, size = g == groups - 1 ? last : bpg;
        e2u32 head = has_super(g) ? 1 + gdn : 0, used = head + 2 + itb;

        zero(w, bs);
        setrange(w, 0, used);
        if (g == 0)
            setrange(w, used, 1);           /* the root directory */
        setrange(w, size, bpg - size);
        if (dev->write(dev->ctx, base + head, 1, bs, w) < 0)
            return E2_EIO;
        zero(w, bs);
        if (g == 0)
            setrange(w, 0, 10);
        setrange(w, ipg, bpg - ipg);
        if (dev->write(dev->ctx, base + head + 1, 1, bs, w) < 0)
            return E2_EIO;
        zero(w, bs);
        for (i = 0; i < itb; i++)
            if (!(g == 0 && i == 0) &&
                dev->write(dev->ctx, base + head + 2 + i, 1, bs, w) < 0)
                return E2_EIO;
        freeb += size - used - (g == 0);
        freei += ipg - (g == 0 ? 10 : 0);
    }
    {   /* the root directory */
        e2u32 it = first + 1 + gdn + 2, rb = it + itb;
        e2u8 *in = w + 128;
        p16(in + I_MODE, E2_S_IFDIR | 0755);
        p32(in + I_SIZE, bs);
        p32(in + I_ATIME, now);
        p32(in + I_CTIME, now);
        p32(in + I_MTIME, now);
        p16(in + I_LINKS, 2);
        p32(in + I_BLOCKS, bs / 512);
        p32(in + I_BLOCK, rb);
        if (dev->write(dev->ctx, it, 1, bs, w) < 0)
            return E2_EIO;
        zero(w, bs);
        p32(w, 2); p16(w + 4, 12); w[6] = 1; w[7] = 2; w[8] = '.';
        p32(w + 12, 2); p16(w + 16, (e2u16)(bs - 12)); w[18] = 2; w[19] = 2;
        w[20] = w[21] = '.';
        if (dev->write(dev->ctx, rb, 1, bs, w) < 0)
            return E2_EIO;
    }
    /* superblock and descriptors, all copies, the first one last */
    for (g = groups; g-- > 0; ) {
        e2u32 base = first + g * bpg, k, n;
        if (!has_super(g))
            continue;
        for (k = 0, n = 0; k < gdn; k++) {
            zero(w, bs);
            for (i = 0; i < bs / 32 && n < groups; i++, n++) {
                e2u8 *d = w + i * 32;
                e2u32 b2 = first + n * bpg, h = has_super(n) ? 1 + gdn : 0;
                e2u32 size = n == groups - 1 ? last : bpg;
                p32(d + G_BBM, b2 + h);
                p32(d + G_IBM, b2 + h + 1);
                p32(d + G_ITAB, b2 + h + 2);
                p16(d + G_FBLK, (e2u16)(size - h - 2 - itb - (n == 0)));
                p16(d + G_FINO, (e2u16)(ipg - (n == 0 ? 10 : 0)));
                p16(d + G_DIRS, n == 0);
            }
            if (dev->write(dev->ctx, base + 1 + k, 1, bs, w) < 0)
                return E2_EIO;
        }
        zero(sb, 1024);
        p32(sb + S_INODES, ipg * groups);
        p32(sb + S_BLOCKS, nb);
        p32(sb + S_FBLOCKS, freeb);
        p32(sb + S_FINODES, freei);
        p32(sb + S_FIRST, first);
        p32(sb + S_LOGBS, (e2u32)lg);
        p32(sb + S_LOGFS, (e2u32)lg);
        p32(sb + S_BPG, bpg);
        p32(sb + S_FPG, bpg);
        p32(sb + S_IPG, ipg);
        p32(sb + S_WTIME, now);
        p16(sb + S_MAXMNT, 0xffff);
        p16(sb + S_MAGIC, 0xEF53);
        p16(sb + S_STATE, 1);
        p16(sb + S_ERRORS, 1);
        p32(sb + S_LASTCHECK, now);
        p32(sb + S_REV, 1);
        p32(sb + S_FIRSTINO, 11);
        p16(sb + S_ISIZE, 128);
        p16(sb + 90, (e2u16)g);
        p32(sb + S_INCOMPAT, 2);
        p32(sb + S_ROCOMPAT, 1);
        copy(sb + S_UUID, uuid, 16);
        copy(sb + S_LASTMNT, "SpriNT", 6);
        for (i = 0; i < 16 && label && label[i]; i++)
            sb[S_LABEL + i] = (e2u8)label[i];
        if (g == 0) {
            if (dev->write(dev->ctx, 1, 1, 1024, sb) < 0)
                return E2_EIO;
        } else {
            zero(w, bs);
            copy(w, sb, 1024);
            if (dev->write(dev->ctx, base, 1, bs, w) < 0)
                return E2_EIO;
        }
    }
    return E2_OK;
}

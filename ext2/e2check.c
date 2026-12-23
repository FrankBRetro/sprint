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
 * e2check.c - see e2check.h.  This includes e2core.c, so a program links
 * either e2core.o or, if it wants the check as well, e2check.o.
 */
#include "e2core.c"
#include "e2check.h"

#define F_USED  1           /* the inode is in use                        */
#define F_DIR   2
#define F_SEEN  4           /* directory: has a name                      */
#define F_DONE  8           /* directory: its entries are counted         */
#define F_BAD   16          /* serious trouble, leave it alone            */

struct ck {
    struct e2fs fs;
    e2u8 *map;              /* blocks in use                              */
    e2u8 *fl;               /* F_ per inode                               */
    e2u16 *cnt;             /* names per inode                            */
    short fix;
    void (*say)(void *, short, e2u32, e2u32);
    void *ctx;
    struct e2ckres *res;
    e2u32 nblk, last;       /* of the inode being looked at               */
    e2u32 blocks_now;       /* wrong bits found                           */
};

static void tell(struct ck *c, short kind, e2u32 a, e2u32 b)
{
    c->res->problems++;
    if (kind >= CK_SERIOUS)
        c->res->serious++;
    if (c->say)
        c->say(c->ctx, kind, a, b);
}

static short bit(const e2u8 *m, e2u32 i) { return (m[i >> 3] >> (i & 7)) & 1; }
static void bset(e2u8 *m, e2u32 i) { m[i >> 3] |= (e2u8)(1 << (i & 7)); }

/* a block of inode ino: is it possible, and not taken yet? */
static short claim(struct ck *c, e2u32 ino, e2u32 b)
{
    if (b < c->fs.first || b >= c->fs.nblocks) {
        tell(c, CK_BADBLOCK, ino, b);
        return 0;
    }
    if (bit(c->map, b)) {
        tell(c, CK_SHARED, ino, b);
        return 0;
    }
    bset(c->map, b);
    c->nblk++;
    return 1;
}

/* the blocks behind a block of pointers; base: number of the first */
static short walk(struct ck *c, e2u32 ino, e2u32 blk, short level, e2u32 base)
{
    e2u32 span = 1, i, p;
    short e = 0, k;
    struct e2buf *b;

    for (k = 1; k < level; k++)
        span *= c->fs.ptrs;
    if (!(b = bget(&c->fs, blk, 1, &e)))
        return e;
    for (i = 0; i < c->fs.ptrs; i++) {
        if (!(p = g32(b->data + i * 4)))
            continue;
        if (!claim(c, ino, p)) {
            c->fl[ino] |= F_BAD;
            continue;
        }
        if (level > 1) {
            if ((e = walk(c, ino, p, (short)(level - 1), base + i * span)) < 0)
                break;
        } else {
            c->last = base + i + 1;
        }
    }
    bput(b);
    return e;
}

static short put(struct ck *c, struct inode *ip)
{
    return c->fix ? iputback(&c->fs, ip) : E2_OK;
}

/* pass 1: every inode, and which blocks are used */
static short inodes(struct ck *c)
{
    struct e2fs *fs = &c->fs;
    struct inode in;
    e2u32 ino, p, base, need = 0;
    e2u32 firstino = g32(fs->sb + S_REV) ? g32(fs->sb + S_FIRSTINO) : 11;
    short e, i, again;

    for (ino = 1; ino <= fs->ninodes; ino++) {
        if ((e = iget(fs, ino, &in)) < 0)
            return e;
        if (ino < firstino && ino != E2_ROOT) {
            /* the reserved ones only count for their blocks */
            c->fl[ino] = F_USED;
            c->cnt[ino] = g16(in.r + I_LINKS);
            if (ino != 1 && ino != 7 && ino != 8)
                continue;
        } else {
            if (g16(in.r + I_LINKS) == 0 && g16(in.r + I_MODE) == 0)
                continue;
            if (g16(in.r + I_LINKS) == 0) {
                if (g32(in.r + I_DTIME) == 0) {
                    /* deleted while it was open */
                    tell(c, CK_DEAD, ino, 0);
                    if (c->fix) {
                        if ((e = idelete(fs, &in)) < 0)
                            return e;
                        fs->nfr = 0;        /* the bitmaps are made anew */
                    }
                }
                continue;
            }
            if (g16(in.r + I_MODE) == 0) {
                tell(c, CK_DEAD, ino, 0);
                if (c->fix) {
                    zero(in.r, INO_SIZE);
                    if ((e = iputback(fs, &in)) < 0)
                        return e;
                }
                continue;
            }
            c->fl[ino] = F_USED;
            if (ftype(g16(in.r + I_MODE)) == 0 || (g32(in.r + I_FLAGS) & FL_ALIEN)) {
                tell(c, CK_BADINODE, ino, g16(in.r + I_MODE));
                c->fl[ino] |= F_BAD;
                continue;
            }
            if (fmt(&in) == E2_S_IFDIR) {
                c->fl[ino] |= F_DIR;
                c->res->dirs++;
            } else {
                c->res->files++;
            }
        }
        again = 0;
        if (ino >= firstino && fmt(&in) == E2_S_IFREG && !g32(in.r + I_SIZEHI)) {
            /* Blocks behind the end: written just before the crash.  Take
             * them off first, so that they are not counted. */
            need = (g32(in.r + I_SIZE) + fs->bs - 1) / fs->bs;
            for (i = 14; i >= 0 && !again; i--)
                if ((p = g32(in.r + I_BLOCK + i * 4)) != 0) {
                    base = i < NDIR ? (e2u32)i : NDIR;
                    if (i > 12) base += fs->ptrs;
                    if (i > 13) base += fs->ptrs * fs->ptrs;
                    if (base >= need)
                        again = 1;
                }
        }
        c->nblk = c->last = 0;
        if (g32(in.r + I_ACL)) {
            p = g32(in.r + I_ACL);
            if (p < fs->first || p >= fs->nblocks) {
                tell(c, CK_BADBLOCK, ino, p);
                c->fl[ino] |= F_BAD;
            } else {
                bset(c->map, p);            /* may be shared */
                c->nblk++;
            }
        }
        if (again) {
            tell(c, CK_BEYOND, ino, 0);
            if (c->fix) {
                if ((e = trunc_blocks(fs, &in, need)) < 0)
                    return e;
                fs->nfr = 0;
            }
        }
        if (hasblocks(&in) || ino < firstino) {
            for (i = 0; i < 15; i++) {
                if (!(p = g32(in.r + I_BLOCK + i * 4)))
                    continue;
                if (!claim(c, ino, p)) {
                    c->fl[ino] |= F_BAD;
                    continue;
                }
                if (i < NDIR) {
                    c->last = (e2u32)i + 1;
                    continue;
                }
                base = NDIR;
                if (i > 12) base += fs->ptrs;
                if (i > 13) base += fs->ptrs * fs->ptrs;
                if ((e = walk(c, ino, p, (short)(i - 11), base)) < 0)
                    return e;
            }
        }
        if (ino < firstino && ino != E2_ROOT)
            continue;
        if (fmt(&in) == E2_S_IFREG && !g32(in.r + I_SIZEHI) && !(c->fl[ino] & F_BAD) &&
            !again && c->last > (g32(in.r + I_SIZE) + fs->bs - 1) / fs->bs) {
            /* the same inside an indirect block: now that they are counted,
             * take them off the map again */
            need = (g32(in.r + I_SIZE) + fs->bs - 1) / fs->bs;
            tell(c, CK_BEYOND, ino, 0);
            if (c->fix) {
                e2u32 k, after;
                p32(in.r + I_BLOCKS, c->nblk * (fs->bs / 512));
                if ((e = trunc_blocks(fs, &in, need)) < 0)
                    return e;
                after = g32(in.r + I_BLOCKS) / (fs->bs / 512);
                for (i = 0; i < fs->nfr; i++)
                    for (k = 0; k < fs->fr[i].n; k++)
                        c->map[(fs->fr[i].blk + k) >> 3] &=
                            (e2u8)~(1 << ((fs->fr[i].blk + k) & 7));
                /* more than the list holds went through the bitmaps, which
                 * are only compared with the map: count again */
                if (c->nblk - after > E2_NFREE)
                    return 1;
                fs->nfr = 0;
                c->nblk = after;
            }
        }
        if ((c->fl[ino] & F_DIR) && !(c->fl[ino] & F_BAD) &&
            (g32(in.r + I_SIZE) == 0 || g32(in.r + I_SIZE) % fs->bs)) {
            tell(c, CK_BADDIR, ino, 0);
            c->fl[ino] |= F_BAD;
        }
        if (!(c->fl[ino] & F_BAD) && g32(in.r + I_BLOCKS) != c->nblk * (fs->bs / 512)) {
            tell(c, CK_BLOCKS, ino, c->nblk);
            p32(in.r + I_BLOCKS, c->nblk * (fs->bs / 512));
            if ((e = put(c, &in)) < 0)
                return e;
        }
    }
    return E2_OK;
}

/* pass 2: count the names in one directory */
static short scan(struct ck *c, e2u32 dir, e2u32 parent)
{
    struct e2fs *fs = &c->fs;
    struct inode di;
    e2u32 l, off, prev, blk, goal = 0, ino;
    short e, fresh, dots = 0;
    struct e2buf *b;

    c->fl[dir] |= F_DONE;
    if (c->fl[dir] & F_BAD)
        return E2_OK;
    if ((e = iget(fs, dir, &di)) < 0)
        return e;
    for (l = 0; l < g32(di.r + I_SIZE) / fs->bs; l++) {
        if ((e = bmap(fs, &di, l, 0, &goal, &blk, &fresh)) < 0)
            return e;
        if (!blk)
            continue;
        if (!(b = bget(fs, blk, 1, &e)))
            return e;
        for (off = prev = 0; off < fs->bs; prev = off, off += g16(b->data + off + 4)) {
            e2u8 *d = b->data + off;
            short bad = 0;
            if (!entry_ok(fs, b->data, off)) {
                tell(c, CK_BADDIR, dir, blk);
                c->fl[dir] |= F_BAD;
                break;
            }
            if (!(ino = g32(d)))
                continue;
            if (l == 0 && off == 0) {               /* "." */
                if (d[6] != 1 || d[8] != '.' || ino != dir) {
                    tell(c, CK_BADDIR, dir, blk);
                    c->fl[dir] |= F_BAD;
                    break;
                }
                c->cnt[dir]++;
                dots++;
                continue;
            }
            if (l == 0 && dots == 1 && d[6] == 2 && d[8] == '.' && d[9] == '.') {
                dots++;
                if (ino != parent) {
                    tell(c, CK_PARENT, dir, parent);
                    if (c->fix) {
                        p32(d, parent);
                        mark(b, C_DIR);
                    }
                }
                c->cnt[parent]++;
                continue;
            }
            if (ino > fs->ninodes || !(c->fl[ino] & F_USED)) {
                tell(c, CK_ENTRY, dir, ino);
                bad = 1;
            } else if (c->fl[ino] & F_DIR) {
                if ((c->fl[ino] & F_SEEN) || ino == E2_ROOT) {
                    tell(c, CK_TWICE, dir, ino);    /* moved in a crash */
                    bad = 1;
                } else {
                    c->fl[ino] |= F_SEEN;
                }
            }
            if (bad) {
                if (c->fix) {
                    /* keep prev: the entry is only made empty */
                    p32(d, 0);
                    mark(b, C_DIR);
                }
                continue;
            }
            c->cnt[ino]++;
        }
        bput(b);
    }
    if (dots != 2 && !(c->fl[dir] & F_BAD)) {
        tell(c, CK_BADDIR, dir, 0);
        c->fl[dir] |= F_BAD;
    }
    return E2_OK;
}

/* who does its ".." say is above it?  0: nobody */
static e2u32 parent_of(struct ck *c, e2u32 dir)
{
    struct inode di;
    struct slot s;

    if ((c->fl[dir] & F_BAD) || iget(&c->fs, dir, &di) < 0 ||
        dfind(&c->fs, &di, "..", 2, M_EXACT, &s) != 1)
        return 0;
    return s.ino;
}

/* scan 'top' and everything below it, without recursion */
static short tree(struct ck *c, e2u32 top, e2u32 above_)
{
    struct e2fs *fs = &c->fs;
    e2u32 i, dir;
    short e, more = 1;
    struct inode di;
    struct e2dir p;

    if ((e = scan(c, top, above_)) < 0)
        return e;
    /* Directories found but not looked at yet are F_SEEN without F_DONE.
     * Their parent is wherever the name is: look for it from the parent's
     * side, by going through the directories that are done. */
    while (more) {
        more = 0;
        for (dir = 1; dir <= fs->ninodes; dir++) {
            char name[256];
            if ((c->fl[dir] & (F_DIR | F_DONE | F_BAD)) != (F_DIR | F_DONE))
                continue;
            if (c->fl[dir] & 32)
                continue;                   /* its children are done too */
            c->fl[dir] |= 32;
            if ((e = iget(fs, dir, &di)) < 0)
                return e;
            p.pos = 0;
            while ((e = e2_readdir(fs, dir, &p, name, &i)) == 1) {
                if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))
                    continue;
                if (i <= fs->ninodes && (c->fl[i] & F_DIR) && (c->fl[i] & F_SEEN) &&
                    !(c->fl[i] & F_DONE)) {
                    if ((e = scan(c, i, dir)) < 0)
                        return e;
                    more = 1;
                }
            }
            if (e < 0)
                return e;
        }
    }
    return E2_OK;
}

/* pass 3: bitmaps and counts from what was found */
static short bitmaps(struct ck *c)
{
    struct e2fs *fs = &c->fs;
    e2u32 g, i, n, fb = 0, fi = 0, wb = 0, wi = 0, ucount;
    short e = 0, wrong = 0;
    struct e2buf *b;

    for (g = 0; g < fs->groups; g++) {
        e2u8 *d = gdp(fs, g);
        e2u32 gfb = 0, gfi = 0, gd = 0, base = fs->first + g * fs->bpg;
        short ch = 0;

        if (!(b = bget(fs, g32(d + G_BBM), 1, &e)))
            return e;
        n = group_size(fs, g);
        for (i = 0; i < fs->bpg; i++) {
            short want = i < n ? bit(c->map, base + i) : 1;
            if (!want)
                gfb++;
            if (bit(b->data, i) != want) {
                wb++;
                ch = 1;
                if (c->fix)
                    b->data[i >> 3] ^= (e2u8)(1 << (i & 7));
            }
        }
        if (ch && c->fix)
            mark(b, C_BITMAP);
        bput(b);
        if (!(b = bget(fs, g32(d + G_IBM), 1, &e)))
            return e;
        ch = 0;
        for (i = 0; i < fs->bs * 8; i++) {
            e2u32 ino = g * fs->ipg + i + 1;
            short want = i < fs->ipg ? (c->fl[ino] & F_USED) != 0 : 1;
            if (!want)
                gfi++;
            else if (i < fs->ipg && (c->fl[ino] & F_DIR))
                gd++;
            if (bit(b->data, i) != want) {
                wi++;
                ch = 1;
                if (c->fix)
                    b->data[i >> 3] ^= (e2u8)(1 << (i & 7));
            }
        }
        if (ch && c->fix)
            mark(b, C_BITMAP);
        bput(b);
        if (g16(d + G_FBLK) != (e2u16)gfb || g16(d + G_FINO) != (e2u16)gfi ||
            g16(d + G_DIRS) != (e2u16)gd) {
            wrong = 1;
            p16(d + G_FBLK, (e2u16)gfb);
            p16(d + G_FINO, (e2u16)gfi);
            p16(d + G_DIRS, (e2u16)gd);
        }
        fb += gfb;
        fi += gfi;
    }
    ucount = g32(fs->sb + S_FBLOCKS);
    if (ucount != fb || g32(fs->sb + S_FINODES) != fi)
        wrong = 1;
    p32(fs->sb + S_FBLOCKS, fb);
    p32(fs->sb + S_FINODES, fi);
    fs->meta_dirty = 1;
    if (wb || wi)
        tell(c, CK_BITMAP, wb, wi);
    if (wrong)
        tell(c, CK_COUNTS, 0, 0);
    return E2_OK;
}

static void number(char *s, e2u32 n)
{
    char t[12];
    short i = 0;
    do {
        t[i++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    while (i)
        *s++ = t[--i];
    *s = 0;
}

/* give inode ino a name in lost+found */
static short adopt(struct ck *c, e2u32 ino)
{
    struct e2fs *fs = &c->fs;
    struct inode lf, in;
    char name[16];
    e2u32 dir, at, tag = ino;
    short e;

    e = e2_lookup(fs, E2_ROOT, "lost+found", &dir);
    if (e == E2_ENOENT) {
        if ((e = e2_mkdir(fs, E2_ROOT, "lost+found", 0755, &dir)) < 0)
            return e;
        c->fl[dir] = F_USED | F_DIR | F_SEEN | F_DONE | 32;
        c->cnt[dir] = 2;
        c->cnt[E2_ROOT]++;
    }
    if (e < 0 || (e = idir(fs, dir, &lf)) < 0 || (e = iget(fs, ino, &in)) < 0)
        return e;
    copy(name, "FILE", 4);
    if (c->fl[ino] & F_DIR)
        copy(name, "DIR", 4);
    number(name + (c->fl[ino] & F_DIR ? 3 : 4), tag % 10000);
    while ((e = vacant(fs, &lf, name, slen(name))) == E2_EEXIST || e == E2_ECLASH)
        number(name + (c->fl[in.ino] & F_DIR ? 3 : 4), ++tag % 10000);
    if (e < 0)
        return e;
    if ((e = dadd(fs, &lf, name, slen(name), in.ino, g16(in.r + I_MODE), &at)) < 0)
        return e;
    c->cnt[ino]++;
    if (c->fl[ino] & F_DIR) {
        c->fl[ino] |= F_SEEN;
        return tree(c, ino, dir);
    }
    return E2_OK;
}

/* pass 4: what has no name */
static short lost(struct ck *c)
{
    struct e2fs *fs = &c->fs;
    struct inode in;
    e2u32 ino, up, d, firstino = g32(fs->sb + S_REV) ? g32(fs->sb + S_FIRSTINO) : 11;
    short e, k, pass;

    /* directories first: they bring their files along */
    for (pass = 0; pass < 2; pass++)
        for (ino = firstino; ino <= fs->ninodes; ino++) {
            if (!(c->fl[ino] & F_USED) || (c->fl[ino] & F_BAD))
                continue;
            if ((c->fl[ino] & F_DIR ? 0 : 1) != pass)
                continue;
            if (pass == 0 ? (c->fl[ino] & F_DONE) != 0 : c->cnt[ino] != 0)
                continue;
            d = ino;
            if (pass == 0)
                for (k = 0; k < 100; k++) {         /* the top of its tree */
                    up = parent_of(c, d);
                    if (!up || up > fs->ninodes || up == d ||
                        (c->fl[up] & (F_USED | F_DIR | F_DONE | F_BAD)) != (F_USED | F_DIR))
                        break;
                    d = up;
                }
            if ((e = iget(fs, d, &in)) < 0)
                return e;
            if (pass == 1 && g32(in.r + I_SIZE) == 0 && g32(in.r + I_BLOCKS) == 0) {
                tell(c, CK_EMPTY, d, 0);
                c->fl[d] = 0;
                if (c->fix && (e = idelete1(fs, &in)) < 0)
                    return e;
                continue;
            }
            tell(c, CK_LOST, d, 0);
            if (c->fix) {
                if ((e = adopt(c, d)) < 0)
                    return e;
                if (d != ino)
                    ino--;                          /* this one again */
            } else {
                c->fl[d] |= F_SEEN | F_DONE;
                c->cnt[d] = 0xffff;                 /* no more about it */
                if (d != ino)
                    ino--;
            }
        }
    return E2_OK;
}

/* pass 5 */
static short links(struct ck *c)
{
    struct inode in;
    e2u32 ino, firstino = g32(c->fs.sb + S_REV) ? g32(c->fs.sb + S_FIRSTINO) : 11;
    short e;

    for (ino = E2_ROOT; ino <= c->fs.ninodes; ino++) {
        if (ino > E2_ROOT && ino < firstino)
            continue;
        if (!(c->fl[ino] & F_USED) || (c->fl[ino] & F_BAD) || c->cnt[ino] == 0xffff)
            continue;
        if ((e = iget(&c->fs, ino, &in)) < 0)
            return e;
        if (g16(in.r + I_LINKS) != c->cnt[ino]) {
            tell(c, CK_LINKS, ino, c->cnt[ino]);
            p16(in.r + I_LINKS, c->cnt[ino]);
            if ((e = put(c, &in)) < 0)
                return e;
        }
    }
    return E2_OK;
}

e2u32 e2_checkmem(e2u32 size_k, e2u32 bs, e2u32 inodes)
{
    return size_k / (bs / 1024) / 8 + 8 + (inodes + 1) * 3 + 16 +
           al4(sizeof(struct ck)) + 16;
}

short e2_check(struct e2dev *dev, short fix, void *mem, e2u32 memlen, e2u32 now,
               void (*say)(void *ctx, short kind, e2u32 a, e2u32 b), void *ctx,
               struct e2ckres *res)
{
    struct ck *c = mem;
    struct e2fs *fs = &c->fs;
    e2u8 *m = mem;
    e2u32 used, g, i, need, spare;
    short e, tries = 0;

    zero(res, sizeof *res);
    if (memlen < al4(sizeof *c) + 16)
        return E2_ENOMEM;
again:
    used = al4(sizeof *c) + 8;
    /* how much the lists take is only known from the superblock */
    if (dev->size_k < 60 || dev->read(dev->ctx, 1, 1, 1024, c->fs.sb) < 0)
        return E2_EIO;
    if (g16(c->fs.sb + S_MAGIC) != 0xEF53)
        return E2_EFORMAT;
    need = (g32(c->fs.sb + S_BLOCKS) / 8 + 8 + 3) & ~3UL;
    spare = (g32(c->fs.sb + S_INODES) + 1 + 3) & ~3UL;
    if (g32(c->fs.sb + S_INODES) > 0x1000000UL || memlen < used + need + spare * 3 + 10000)
        return E2_ENOMEM;
    {
        e2u8 *map = m + used, *fl = map + need, *cnt = fl + spare;
        used += need + spare * 3;
        zero(map, need + spare * 3);
        e = e2_mount(fs, dev, (short)(fix ? E2_FORCE : E2_RDONLY), m + used,
                     memlen - used, now);
        if (e < 0)
            return e;
        c->map = map;
        c->fl = fl;
        c->cnt = (e2u16 *)cnt;
    }
    c->fix = fix;
    c->say = say;
    c->ctx = ctx;
    c->res = res;
    if (fix && (e = modify(fs)) < 0)
        return e;
    if (fs->unclean && !tries)
        tell(c, CK_UNCLEAN, 0, 0);
    /* what the file system itself uses */
    for (g = 0; g < fs->groups; g++) {
        e2u32 base = fs->first + g * fs->bpg;
        if (has_super(g) || !(g32(fs->sb + S_ROCOMPAT) & 1))
            for (i = 0; i <= fs->gdn && base + i < fs->nblocks; i++)
                bset(c->map, base + i);
        bset(c->map, g32(gdp(fs, g) + G_BBM));
        bset(c->map, g32(gdp(fs, g) + G_IBM));
        for (i = 0; i < fs->ipg * fs->isize / fs->bs; i++)
            bset(c->map, g32(gdp(fs, g) + G_ITAB) + i);
    }
    if ((e = inodes(c)) != E2_OK) {
        if (e == 1 && tries++ < 1000) {
            /* a file lost very many blocks: write that and count afresh */
            fs->nfr = 0;
            if ((e = flush(fs)) < 0)
                return e;
            res->files = res->dirs = 0;
            goto again;
        }
        return e;
    }
    if (!(c->fl[E2_ROOT] & F_DIR)) {
        tell(c, CK_BADDIR, E2_ROOT, 0);
        return E2_OK;
    }
    c->fl[E2_ROOT] |= F_SEEN;
    if ((e = tree(c, E2_ROOT, E2_ROOT)) < 0)
        return e;
    if (res->serious) {
        /* Repairing on top of this could make it worse.  Nothing but inode
         * counts has been changed so far. */
        if (fix) {
            fs->nfr = 0;
            flush(fs);
        }
        return E2_OK;
    }
    if ((e = bitmaps(c)) < 0 || (e = lost(c)) < 0 || (e = links(c)) < 0)
        return e;
    if (fix) {
        fs->unclean = 0;
        fs->changed = 1;
        p16(fs->sb + S_STATE, 0);
        p32(fs->sb + S_LASTCHECK, now);
        p16(fs->sb + S_MNT, 0);
        fs->meta_dirty = 1;
        return e2_unmount(fs);
    }
    return E2_OK;
}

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
 * e2core.h - ext2 in a file or on a disk: the part that the image program
 * (plain TOS), the EXT2.XFS driver (16 bit int, no libc) and the tests on
 * the host share.  No global variables, no libc, no memory allocation:
 * everything is in struct e2fs and in the memory given to e2_mount().
 *
 * One struct e2fs may be used by one caller at a time; locking is up to
 * the caller for now.
 */
#ifndef E2CORE_H
#define E2CORE_H

typedef unsigned char e2u8;
typedef unsigned short e2u16;
#if defined(__SIZEOF_INT__) && __SIZEOF_INT__ == 4
typedef unsigned int e2u32;
typedef int e2s32;
#else
typedef unsigned long e2u32;
typedef long e2s32;
#endif

/* errors */
#define E2_OK        0
#define E2_EIO      -1      /* the device failed                          */
#define E2_ENOENT   -2      /* no such name                               */
#define E2_EEXIST   -3      /* the name exists (upper/lower case alike)   */
#define E2_ECLASH   -4      /* another name has the same short form       */
#define E2_ENOSPC   -5      /* no free blocks or inodes                   */
#define E2_ENOTDIR  -6
#define E2_EISDIR   -7
#define E2_ENOTEMPTY -8
#define E2_EINVAL   -9
#define E2_ENAME    -10     /* empty, too long, or has / \ : or a control */
#define E2_EROFS    -11     /* mounted read only                          */
#define E2_EFORMAT  -12     /* not ext2, or damaged                       */
#define E2_EFEATURE -13     /* needs something this code does not know    */
#define E2_ECHECK   -14     /* was not unmounted: must be checked first   */
#define E2_ENOMEM   -15
#define E2_EFBIG    -16
#define E2_EMLINK   -17

/* the block device; blocks are fs->bs bytes, 1024 until that is known */
struct e2dev {
    void *ctx;
    /* 0 or negative; byte offsets are blk * bs */
    e2s32 (*read)(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, void *buf);
    e2s32 (*write)(void *ctx, e2u32 blk, e2u32 n, e2u32 bs, const void *buf);
    e2u32 size_k;           /* size in KB                                 */
};

struct e2buf {
    e2u32 blk;              /* 0: unused                                  */
    e2u32 lru;
    e2u8 *data;
    e2u16 hold;
    e2u16 cls;              /* 0: clean, else the write order (e2core.c)  */
};

#define E2_NFREE   64
#define E2_NUNLINK 32

struct e2fs {
    struct e2dev *dev;
    e2u32 bs;
    e2u32 now;              /* the time for new time stamps: caller sets  */
    /* is this file open?  Its blocks are kept until e2_release() */
    short (*in_use)(void *ctx, e2u32 ino);
    void *use_ctx;
    short rdonly;
    short unclean;          /* was not unmounted cleanly                  */
    short changed;          /* marked "in use" on the disk since the last
                             * e2_idle()                                  */
    /* private from here */
    e2u32 nblocks, ninodes, first, bpg, ipg, isize, groups, ptrs;
    e2u32 gdblk, gdn;       /* where the group descriptors are            */
    e2u8 *gd;
    e2u8 sb[1024];
    short meta_dirty;
    struct e2buf *buf;
    short nbuf;
    e2u32 tick;
    struct { e2u32 blk, n; } fr[E2_NFREE];
    short nfr;
    e2u32 un[E2_NUNLINK];
    short nun;
    short committing;
    short orphans;          /* deleted files that are still open          */
    short ours;             /* only this code has written to it           */
    e2u32 gone;             /* directory that lost a name not yet written; 1: several */
};

struct e2stat {
    e2u32 ino, size, blocks512, atime, mtime, ctime;
    e2u16 mode, uid, gid, nlink;
};

/* where a directory listing has got to; start with all 0 */
struct e2dir {
    e2u32 pos;
};

#define E2_S_IFMT  0xf000
#define E2_S_IFREG 0x8000
#define E2_S_IFDIR 0x4000
#define E2_S_IFLNK 0xa000
#define E2_ROOT    2UL
#define E2_NAMELEN 255

/* flags for e2_mount */
#define E2_RDONLY  1
#define E2_FORCE   2        /* mount although it needs checking           */

/* how many bytes of memory e2_mount wants for an image, with nbuf buffers
 * (8 at least; 32 to 64 is sensible) */
e2u32 e2_memsize(e2u32 size_k, e2u32 bs, short nbuf);

/* Make an empty file system.  work: at least 2 * bs bytes.  inodes: 0 for
 * one per 4 KB.  uuid: 16 bytes, any random ones. */
short e2_mkfs(struct e2dev *dev, e2u32 bs, e2u32 inodes, const char *label,
              const e2u8 *uuid, e2u32 now, void *work);

short e2_mount(struct e2fs *fs, struct e2dev *dev, short flags, void *mem,
               e2u32 memlen, e2u32 now);
short e2_sync(struct e2fs *fs);
short e2_unmount(struct e2fs *fs);
/* Nothing has happened for a while: write everything and mark the file
 * system clean, so that the machine can be switched off.  The next change
 * marks it in use again. */
short e2_idle(struct e2fs *fs);
void e2_getlabel(struct e2fs *fs, char *out);       /* 17 bytes */
short e2_setlabel(struct e2fs *fs, const char *label);

short e2_stat(struct e2fs *fs, e2u32 ino, struct e2stat *st);
short e2_setattr(struct e2fs *fs, e2u32 ino, e2u16 mode, e2u16 uid, e2u16 gid,
                 e2u32 atime, e2u32 mtime);
e2s32 e2_read(struct e2fs *fs, e2u32 ino, e2u32 pos, void *buf, e2u32 n);
e2s32 e2_write(struct e2fs *fs, e2u32 ino, e2u32 pos, const void *buf, e2u32 n);
short e2_truncate(struct e2fs *fs, e2u32 ino, e2u32 size);
/* a file that was deleted while in_use() is no longer open */
short e2_release(struct e2fs *fs, e2u32 ino);

/* Names: the exact name first, then without regard to case, then the
 * short form.  Names go up to a 0 byte. */
short e2_lookup(struct e2fs *fs, e2u32 dir, const char *name, e2u32 *ino);
short e2_create(struct e2fs *fs, e2u32 dir, const char *name, e2u16 mode, e2u32 *ino);
short e2_mkdir(struct e2fs *fs, e2u32 dir, const char *name, e2u16 mode, e2u32 *ino);
short e2_symlink(struct e2fs *fs, e2u32 dir, const char *name, const char *to);
e2s32 e2_readlink(struct e2fs *fs, e2u32 ino, char *buf, e2u32 max);
short e2_link(struct e2fs *fs, e2u32 ino, e2u32 dir, const char *name);
short e2_unlink(struct e2fs *fs, e2u32 dir, const char *name);
short e2_rmdir(struct e2fs *fs, e2u32 dir, const char *name);
short e2_rename(struct e2fs *fs, e2u32 odir, const char *oname, e2u32 ndir,
                const char *nname);
/* 1: an entry (name: 256 bytes), 0: the end, or an error */
short e2_readdir(struct e2fs *fs, e2u32 dir, struct e2dir *d, char *name, e2u32 *ino);
void e2_df(struct e2fs *fs, e2u32 *blocks, e2u32 *bfree, e2u32 *inodes, e2u32 *ifree);

/* The 8.3 form of a name (out: 13 bytes).  Names that are 8.3 already are
 * only put into upper case.  Others become up to four letters or digits of
 * the name, four more worked out from the whole of it, and the extension:
 * always the same for a name, whatever else is in the folder.
 * Returns 1 if the name had to be shortened. */
short e2_short(const char *name, short len, char *out);
/* Does an earlier entry of the folder have the same short form?  (Only in
 * images that were made elsewhere.)  Such a file must not be shown to
 * programs that know short names only. */
short e2_hidden(struct e2fs *fs, e2u32 dir, const char *name);

#endif

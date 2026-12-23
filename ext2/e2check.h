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
 * e2check.h - find and repair what a crash leaves behind in an ext2 image.
 *
 * e2core writes in an order that limits a crash to lost space, wrong counts,
 * and files without a name.  Those are repaired.  Anything worse (two files
 * using one block, unreadable directories) is reported and left alone: the
 * image can still be mounted read only, and e2fsck can go further.
 */
#ifndef E2CHECK_H
#define E2CHECK_H
#include "e2core.h"

/* what was found: kind, and two numbers that depend on it */
#define CK_BLOCKS    1      /* inode a: block count wrong                 */
#define CK_BEYOND    2      /* inode a: blocks behind its end             */
#define CK_DEAD      3      /* inode a: deleted, but not cleared away     */
#define CK_ENTRY     4      /* directory a: name of missing inode b       */
#define CK_TWICE     5      /* directory a: second name of directory b    */
#define CK_PARENT    6      /* directory a: ".." is not b                 */
#define CK_EMPTY     7      /* inode a: empty and without a name          */
#define CK_LOST      8      /* inode a: no name, put into lost+found      */
#define CK_LINKS     9      /* inode a: link count, should be b           */
#define CK_BITMAP    10     /* bitmaps: a blocks, b inodes wrong          */
#define CK_COUNTS    11     /* numbers of free blocks and inodes          */
#define CK_UNCLEAN   12     /* was not unmounted                          */
#define CK_SERIOUS   100    /* from here on: not repaired                 */
#define CK_BADBLOCK  100    /* inode a: impossible block number b         */
#define CK_SHARED    101    /* inode a: block b belongs to something else */
#define CK_BADDIR    102    /* directory a is damaged                     */
#define CK_BADINODE  103    /* inode a makes no sense                     */

struct e2ckres {
    e2u32 problems, serious, files, dirs;
};

/* memory e2_check wants on top of e2_memsize() */
e2u32 e2_checkmem(e2u32 size_k, e2u32 bs, e2u32 inodes);

/* Check the unmounted image on dev; fix: repair it too.  mem: as large as
 * e2_memsize() + e2_checkmem().  Returns E2_OK if it could be checked at
 * all: look at *res.  A repaired image may be mounted again unless there
 * is something serious. */
short e2_check(struct e2dev *dev, short fix, void *mem, e2u32 memlen, e2u32 now,
               void (*say)(void *ctx, short kind, e2u32 a, e2u32 b), void *ctx,
               struct e2ckres *res);
#endif

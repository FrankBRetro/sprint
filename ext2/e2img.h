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
 * e2img.h - image files on a TOS disk, and copying folders in and out.
 * Used by the command line tool and by the GEM program.  Compiles on the
 * host as well (for the tests), where the files are ordinary ones.
 */
#ifndef E2IMG_H
#define E2IMG_H
#include "e2check.h"

#define IMG_PATH 512            /* longest path, both sides               */

struct img {
    struct e2dev dev;
    struct e2fs fs;
    long fh;
    void *mem;
    short open, rdonly;
};

/* Called now and then: what is being done, and how much (of 0 if not
 * known).  Returning 0 stops the work. */
typedef int (*img_progress)(void *ctx, const char *what, unsigned long done,
                            unsigned long of);

/* problems on the TOS side, besides the E2_ ones */
#define IMG_EOPEN   -40         /* cannot open or make a TOS file         */
#define IMG_EREAD   -41
#define IMG_EWRITE  -42         /* TOS disk full?                         */
#define IMG_ESTOP   -43         /* stopped by the user                    */
#define IMG_EDEEP   -44         /* path too long                          */
#define IMG_EEXIST  -45         /* there is a file of that name           */

const char *img_error(int e);
const char *img_problem(short kind);    /* text for a CK_ kind            */

int img_create(const char *file, unsigned long size_k, const char *label,
               img_progress pr, void *ctx);
int img_open(struct img *im, const char *file, int rdonly);
int img_sync(struct img *im);
int img_close(struct img *im);
int img_check(const char *file, int fix, struct e2ckres *res,
              void (*say)(void *, short, e2u32, e2u32), void *ctx);

/* a path inside the image, / or \ between the names; "" is the root */
int img_find(struct img *im, const char *path, e2u32 *ino);
/* the folder a path is in, and its last name (in path) */
int img_parent(struct img *im, const char *path, e2u32 *dir, const char **name);

/* Copy a file or a folder with everything in it into folder 'dir' of the
 * image, as 'name'.  Existing files are replaced, folders are filled up. */
int img_put(struct img *im, const char *tos, e2u32 dir, const char *name,
            img_progress pr, void *ctx);
/* Copy file or folder ino to the TOS path 'tos' (which is its new name).
 * What is in it gets 8.3 names there.  replace: overwrite existing files. */
int img_get(struct img *im, e2u32 ino, const char *tos, int replace,
            img_progress pr, void *ctx);
/* delete a file, or a folder with everything in it */
int img_delete(struct img *im, e2u32 dir, const char *name, img_progress pr, void *ctx);

unsigned long img_now(void);
unsigned long img_ticks(void);          /* 200 per second                 */

/* an ordinary file, to compare the speed with */
long img_rawopen(const char *name);
long img_rawio(long h, long pos, void *buf, long n, int write);
void img_rawclose(long h, const char *name);    /* and delete it */
#endif

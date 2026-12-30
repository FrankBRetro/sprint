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
 * mintfs.h - the MiNT 1.08 loadable file system and device driver
 * interface (.XFS / .XDD), as seen from both sides.
 *
 * MiNT 1.08 and its drivers were compiled with 16 bit int (-mshort), so
 * every "int" of the original headers is a short here and all
 * structures are packed to 2 byte alignment.  The kernel never calls
 * these function pointers directly: it goes through xcall(), which
 * builds the 16 bit argument layout (see xfs.c).  Drivers (such as
 * xfs/ramfs.c, compiled with -mshort) can use the prototypes as they
 * are.
 */

#ifndef MINTFS_H
#define MINTFS_H

#define MFS_PACKED __attribute__((packed, aligned(2)))

struct filesys;
struct devdrv;
struct fileptr;
struct dirstruct;

typedef struct mfs_cookie {
    struct filesys *fs;
    unsigned short dev;
    unsigned short aux;
    long index;
} MFS_PACKED fcookie;                   /* 12 bytes */

typedef struct mfs_xattr {
    unsigned short mode;
    long index;
    unsigned short dev;
    unsigned short reserved1;
    unsigned short nlink;
    unsigned short uid;
    unsigned short gid;
    long size;
    long blksize;
    long nblocks;
    short mtime, mdate;
    short atime, adate;
    short ctime, cdate;
    short attr;
    short reserved2;
    long reserved3[2];
} MFS_PACKED XATTR;

typedef struct fileptr {
    short links;
    unsigned short flags;
    long pos;
    long devinfo;
    fcookie fc;
    struct devdrv *dev;
    struct fileptr *next;
} MFS_PACKED FILEPTR;                   /* 32 bytes */

typedef struct dirstruct {
    fcookie fc;
    unsigned short index;
    unsigned short flags;               /* 1: TOS (8.3) names */
    char fsstuff[60];
    struct dirstruct *next;
} MFS_PACKED DIR;

typedef struct mfs_lock {
    short l_type, l_whence;
    long l_start, l_len;
    short l_pid;
} MFS_PACKED LOCK;

typedef struct devdrv {
    long (*open)(FILEPTR *f);
    long (*write)(FILEPTR *f, const char *buf, long n);
    long (*read)(FILEPTR *f, char *buf, long n);
    long (*lseek)(FILEPTR *f, long where, short whence);
    long (*ioctl)(FILEPTR *f, short mode, void *buf);
    long (*datime)(FILEPTR *f, short *timeptr, short rwflag);
    long (*close)(FILEPTR *f, short pid);
    long (*select)(FILEPTR *f, long proc, short mode);
    void (*unselect)(FILEPTR *f, long proc, short mode);
    long reserved[3];
} MFS_PACKED DEVDRV;

typedef struct filesys {
    struct filesys *next;
    long fsflags;
    long (*root)(short drv, fcookie *fc);
    long (*lookup)(fcookie *dir, const char *name, fcookie *fc);
    long (*creat)(fcookie *dir, const char *name, unsigned short mode,
                  short attrib, fcookie *fc);
    DEVDRV *(*getdev)(fcookie *fc, long *devspecial);
    long (*getxattr)(fcookie *file, XATTR *xattr);
    long (*chattr)(fcookie *file, short attr);
    long (*chown)(fcookie *file, short uid, short gid);
    long (*chmode)(fcookie *file, unsigned short mode);
    long (*mkdir)(fcookie *dir, const char *name, unsigned short mode);
    long (*rmdir)(fcookie *dir, const char *name);
    long (*remove)(fcookie *dir, const char *name);
    long (*getname)(fcookie *relto, fcookie *dir, char *pathname, short size);
    long (*rename)(fcookie *olddir, char *oldname, fcookie *newdir,
                   const char *newname);
    long (*opendir)(DIR *dirh, short tosflag);
    long (*readdir)(DIR *dirh, char *name, short namelen, fcookie *fc);
    long (*rewinddir)(DIR *dirh);
    long (*closedir)(DIR *dirh);
    long (*pathconf)(fcookie *dir, short which);
    long (*dfree)(fcookie *dir, long *buf);
    long (*writelabel)(fcookie *dir, const char *name);
    long (*readlabel)(fcookie *dir, char *name, short namelen);
    long (*symlink)(fcookie *dir, const char *name, const char *to);
    long (*readlink)(fcookie *file, char *buf, short len);
    long (*hardlink)(fcookie *fromdir, const char *fromname,
                     fcookie *todir, const char *toname);
    long (*fscntl)(fcookie *dir, const char *name, short cmd, long arg);
    long (*dskchng)(short drv);
    long (*release)(fcookie *fc);       /* 0 in MiNT 1.08 drivers ("zero") */
    long (*dupcookie)(fcookie *dst, fcookie *src);
} MFS_PACKED FILESYS;

#define FS_KNOPARSE       0x01    /* lookup() takes whole paths */
#define FS_CASESENSITIVE  0x02
#define FS_NOXBIT         0x04

typedef long (*Func)();

struct kerinfo {
    short maj_version;
    short min_version;
    unsigned short default_perm;
    short reserved1;
    Func *bios_tab;
    Func *dos_tab;
    void (*drvchng)(unsigned short drv);
    void (*trace)(const char *fmt, ...);
    void (*debug)(const char *fmt, ...);
    void (*alert)(const char *fmt, ...);
    void (*fatal)(const char *fmt, ...);
    void *(*kmalloc)(long size);
    void (*kfree)(void *p);
    void *(*umalloc)(long size);
    void (*ufree)(void *p);
    short (*strnicmp)(const char *a, const char *b, short n);
    short (*stricmp)(const char *a, const char *b);
    char *(*strlwr)(char *s);
    char *(*strupr)(char *s);
    short (*sprintf)(char *buf, const char *fmt, ...);
    void (*millis_time)(unsigned long ms, short *td);
    long (*unixtim)(unsigned short time, unsigned short date);
    long (*dostim)(long t);
    void (*nap)(unsigned short ms);
    void (*sleep)(short que, long cond);
    void (*wake)(short que, long cond);
    void (*wakeselect)(long param);
    short (*denyshare)(FILEPTR *list, FILEPTR *f);
    LOCK *(*denylock)(LOCK *list, LOCK *l);
    struct sprint_ext *sprint;  /* SpriNT only, 0 on MiNT */
    long res2[8];
} MFS_PACKED;

/* What SpriNT offers its own drivers besides.  Check the magic: MiNT may
 * have anything in that place. */
#define SPRINT_EXT_MAGIC 0x53705846UL   /* "SpXF" */
struct sprint_ext {
    unsigned long magic;
    short version;                      /* 1 */
    const char *confdir;                /* "C:\\SPRINT\\": where drivers are */
    /* TOS files that belong to the kernel, not to the process that happens
     * to call the driver.  See SPR_IO_... */
    long (*tosio)(short op, long h, long pos, long n, void *buf);
    /* call fn(), no arguments, about once a second, from process 0 */
    long (*every_second)(long (*fn)(void));
} MFS_PACKED;

#define SPR_IO_OPEN   0     /* buf: absolute path, pos: 0 read, 2 both.  While
                             * it is open nobody can delete, rename or write
                             * to the file by its name.  Returns the handle  */
#define SPR_IO_CLOSE  1
#define SPR_IO_READ   2     /* n bytes at pos; returns how many              */
#define SPR_IO_WRITE  3
#define SPR_IO_SIZE   4

/* Dcntl codes for drivers */
#define DEV_NEWTTY   0xde00
#define DEV_NEWBIOS  0xde01
#define DEV_INSTALL  0xde02

struct dev_descr {
    DEVDRV *driver;
    short dinfo;
    short flags;
    void *tty;
    long reserved[4];
} MFS_PACKED;

/* ioctl codes the kernel and drivers share */
#define MFS_FSTAT     (('F' << 8) | 0)
#define MFS_FIONREAD  (('F' << 8) | 1)
#define MFS_FIONWRITE (('F' << 8) | 2)
#define MFS_FTRUNCATE (('F' << 8) | 4)

/* xattr modes */
#define MFS_S_IFMT   0170000
#define MFS_S_IFCHR  0020000
#define MFS_S_IFDIR  0040000
#define MFS_S_IFREG  0100000
#define MFS_S_IFIFO  0120000
#define MFS_S_IFLNK  0160000

/* sleep queues */
#define MFS_WAIT_Q   2
#define MFS_IO_Q     3
#define MFS_SELECT_Q 7

#endif

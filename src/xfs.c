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
 * xfs.c - loadable file systems (.XFS) and device drivers (.XDD) with
 * the MiNT 1.08 interface.
 *
 * At boot every *.XDD and then every *.XFS in the configuration folder
 * is loaded (relocated, not run) and its entry point called with a
 * pointer to struct kerinfo.  A file system returns its FILESYS; a
 * device driver installs devices in U:\DEV with Dcntl(DEV_INSTALL) and
 * returns non-zero to stay resident.
 *
 * A drive belongs to the first loaded file system whose root() accepts
 * it, otherwise to the ROM (tosfs).  file.c asks xfs_drive() and hands
 * operations on such drives to the functions here.
 *
 * Drivers were built with 16 bit int, so the kernel calls them through
 * xcall() and they call back through the thunks in xcall.S.  All driver
 * code runs under the big kernel lock and is never preempted, as on
 * MiNT; a driver that sleeps (kerinfo->sleep) releases the lock.
 */

#include "sprint.h"
#include "mintfs.h"

#define U_DRV 20
#define MAXLINK 8

long xcall_packed(void *fn, ushort *args, long nwords);
extern char xfs_dos_thunks[], xfs_bios_thunks[];
long load_module(const char *path, struct basepage **bpout);

/* ---------------- calling drivers ---------------- */

/* fmt: 'w' 16 bit, 'l' 32 bit; the arguments are passed as longs */
static long xcall(void *fn, const char *fmt, ...)
{
    ushort args[24];
    short n = 0;
    __builtin_va_list ap;

    if (!fn)
        return EINVFN;
    __builtin_va_start(ap, fmt);
    while (*fmt && n < 22) {
        long v = __builtin_va_arg(ap, long);
        if (*fmt == 'l') {
            args[n++] = (ushort)(v >> 16);
            args[n++] = (ushort)v;
        } else {
            args[n++] = (ushort)v;
        }
        fmt++;
    }
    __builtin_va_end(ap);
    {
        /* MiNT's kernel never preempted drivers, and they rely on it */
        short okp = curproc ? curproc->kpreempt : 0;
        long r;
        if (curproc)
            curproc->kpreempt = 0;
        r = xcall_packed(fn, args, n);
        if (curproc)
            curproc->kpreempt = okp;
        return r;
    }
}

#define FS(fc) ((fc)->fs)

static void rel(fcookie *fc)
{
    if (fc->fs && fc->fs->release)
        xcall((void *)fc->fs->release, "l", fc);
}

static void dup(fcookie *dst, fcookie *src)
{
    if (src->fs && src->fs->release && src->fs->dupcookie)
        xcall((void *)src->fs->dupcookie, "ll", dst, src);
    else
        *dst = *src;
}

/* ---------------- callbacks (kerinfo) ---------------- */

typedef long (*cbfn)(long, long, long, long, long, long);

long cb_dispatch(const char *fmt, cbfn f, const uchar *argp)
{
    long a[6] = { 0, 0, 0, 0, 0, 0 };
    short i = 0;

    while (*fmt && i < 6) {
        switch (*fmt++) {
        case 'w': a[i++] = *(const short *)argp; argp += 2; break;
        case 'u': a[i++] = *(const ushort *)argp; argp += 2; break;
        case 'l': a[i++] = *(const long *)argp; argp += 4; break;
        case 'v': a[i++] = (long)argp; break;
        }
    }
    return f(a[0], a[1], a[2], a[3], a[4], a[5]);
}

/* printf with the 16 bit int of the drivers: %d %u %x %o %c take a
 * word, %ld etc. a long, %s a pointer */
static void mvsprintf(char *out, long max, const char *fmt, const uchar *ap)
{
    char *o = out, *end = out + max - 1;

    while (*fmt && o < end) {
        char tmp[16], *t;
        short lng = 0, left = 0, zero = 0, width = 0;
        ulong v;
        short neg, base;
        const char *s;

        if (*fmt != '%') {
            *o++ = *fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') { lng = 1; fmt++; }
        neg = 0;
        base = 10;
        t = tmp + sizeof(tmp);
        *--t = 0;
        switch (*fmt) {
        case 'd': case 'i':
            if (lng) { long x = *(const long *)ap; ap += 4; if (x < 0) { neg = 1; x = -x; } v = (ulong)x; }
            else { short x = *(const short *)ap; ap += 2; if (x < 0) { neg = 1; x = (short)-x; } v = (ushort)x; }
            goto num;
        case 'u': case 'x': case 'X': case 'o':
            base = *fmt == 'o' ? 8 : *fmt == 'u' ? 10 : 16;
            if (lng) { v = *(const ulong *)ap; ap += 4; }
            else { v = *(const ushort *)ap; ap += 2; }
        num:
            do {
                short d = (short)(v % base);
                *--t = (char)(d < 10 ? '0' + d : 'a' + d - 10);
                v /= base;
            } while (v);
            if (neg)
                *--t = '-';
            s = t;
            break;
        case 'c':
            tmp[0] = (char)*(const short *)ap;
            tmp[1] = 0;
            ap += 2;
            s = tmp;
            break;
        case 's':
            s = *(const char * const *)ap;
            ap += 4;
            if (!s)
                s = "(null)";
            break;
        case '%':
            s = "%";
            break;
        default:
            s = "?";
            break;
        }
        if (*fmt)
            fmt++;
        {
            short l = (short)kstrlen(s);
            if (!left)
                while (width-- > l && o < end)
                    *o++ = zero ? '0' : ' ';
            while (*s && o < end)
                *o++ = *s++;
            if (left)
                while (width-- > l && o < end)
                    *o++ = ' ';
        }
    }
    *o = 0;
}

void xfs_invalidate(short drv);

long xk_drvchng(long drv)   { xfs_invalidate((short)drv); return 0; }

static void xk_say(short lvl, const char *fmt, const uchar *ap)
{
    char buf[200];
    mvsprintf(buf, sizeof(buf), fmt, ap);
    kdebug(lvl, "driver: %s", buf);
}

long xk_trace(long fmt, long ap) { xk_say(4, (const char *)fmt, (const uchar *)ap); return 0; }
long xk_debug(long fmt, long ap) { xk_say(3, (const char *)fmt, (const uchar *)ap); return 0; }
long xk_alert(long fmt, long ap)
{
    char buf[200];
    mvsprintf(buf, sizeof(buf), (const char *)fmt, (const uchar *)ap);
    if (!kalert(buf))
        kprintf("SpriNT driver: %s\r\n", buf);
    return 0;
}
long xk_fatal(long fmt, long ap)
{
    char buf[200];
    mvsprintf(buf, sizeof(buf), (const char *)fmt, (const uchar *)ap);
    panic("driver: %s", buf);
}
long xk_kmalloc(long n)  { return (long)kmalloc((ulong)n); }
long xk_kfree(long p)    { kfree((void *)p); return 0; }
long xk_umalloc(long n)  { return m_xalloc(n, 3); }
long xk_ufree(long p)    { return m_free((ulong)p); }
long xk_strnicmp(long a, long b, long n)
{
    return kstrnicmp((const char *)a, (const char *)b, (short)n);
}
long xk_stricmp(long a, long b) { return kstricmp((const char *)a, (const char *)b); }
long xk_strlwr(long s)
{
    char *p;
    for (p = (char *)s; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p += 'a' - 'A';
    return s;
}
long xk_strupr(long s)
{
    char *p;
    for (p = (char *)s; *p; p++)
        *p = (char)ktoupper(*p);
    return s;
}
long xk_sprintf(long buf, long fmt, long ap)
{
    mvsprintf((char *)buf, 512, (const char *)fmt, (const uchar *)ap);
    return kstrlen((char *)buf);
}

/* time conversions: TOS time/date <-> seconds since 1970 */
static const short mdays[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };

long xk_unixtim(long tm, long dt)
{
    long y = ((dt >> 9) & 127) + 1980, m = (dt >> 5) & 15, d = dt & 31;
    long days;
    if (m < 1) m = 1;
    if (m > 12) m = 12;
    days = (y - 1970) * 365 + (y - 1969) / 4 + mdays[m - 1] + d - 1;
    if (m > 2 && (y & 3) == 0)
        days++;
    return days * 86400L + ((tm >> 11) & 31) * 3600L + ((tm >> 5) & 63) * 60L +
           (tm & 31) * 2;
}

long xk_dostim(long t)
{
    long days = t / 86400L, secs = t % 86400L;
    long y = 1970, m;
    for (;;) {
        long yd = (y & 3) ? 365 : 366;
        if (days < yd)
            break;
        days -= yd;
        y++;
    }
    for (m = 11; m > 0; m--) {
        long md = mdays[m] + ((m >= 2 && (y & 3) == 0) ? 1 : 0);
        if (days >= md)
            break;
    }
    days -= mdays[m] + ((m >= 2 && (y & 3) == 0) ? 1 : 0);
    if (y < 1980)
        y = 1980;
    return (((y - 1980) << 9 | (m + 1) << 5 | (days + 1)) << 16) |
           ((secs / 3600) << 11 | ((secs / 60) % 60) << 5 | (secs % 60) / 2);
}

long xk_millis(long ms, long td)
{
    short *p = (short *)td;
    (void)ms;
    p[0] = (short)rom_dos("w", 0x2c);       /* Tgettime */
    p[1] = (short)rom_dos("w", 0x2a);       /* Tgetdate */
    return 0;
}

static char nap_chan;
long xk_nap(long ms)
{
    ushort sr = spl7();
    sleep_timeout(&nap_chan, MS2TICKS(ms > 0 ? ms : 1));
    spl(sr);
    return 0;
}

/* MiNT's sleep(queue, condition): wait until wake(queue, condition) */
long xk_sleep(long que, long cond)
{
    ushort sr = spl7();
    sleep((void *)cond, que == MFS_IO_Q ? S_IOWAIT : S_WAIT);
    spl(sr);
    return 0;
}
long xk_wake(long que, long cond)  { (void)que; wakeup((void *)cond); return 0; }
long xk_wakeselect(long p)
{
    struct proc *q;
    for (q = proclist; q; q = q->gnext)
        if ((long)q == p) {
            ushort sr = spl7();
            q->sel_woken = 1;
            if (q->state == S_WAIT && q->wchan == select_chan) {
                q->wchan = NULL;
                make_ready(q);
            }
            spl(sr);
            return 0;
        }
    select_wake(NULL);
    return 0;
}
long xk_denyshare(long a, long b)  { (void)a; (void)b; return 0; }
long xk_denylock(long a, long b)   { (void)a; (void)b; return 0; }

extern char kcb_drvchng[], kcb_trace[], kcb_debug[], kcb_alert[], kcb_fatal[],
    kcb_kmalloc[], kcb_kfree[], kcb_umalloc[], kcb_ufree[], kcb_strnicmp[],
    kcb_stricmp[], kcb_strlwr[], kcb_strupr[], kcb_sprintf[], kcb_millis[],
    kcb_unixtim[], kcb_dostim[], kcb_nap[], kcb_sleep[], kcb_wake[],
    kcb_wakeselect[], kcb_denyshare[], kcb_denylock[],
    kcb_tosio[], kcb_everysec[];

static Func dos_tab[0x140], bios_tab[12];
static struct kerinfo kinfo;

/* dos_tab[n](...) from a driver: the arguments are laid out like a trap's */
long xfs_dos_call(long fn, const ushort *argp)
{
    ushort a[18];
    short i;
    a[0] = (ushort)fn;
    for (i = 0; i < 16; i++)
        a[i + 1] = argp[i];
    return dos_dispatch(curproc->tf, a);
}

long xfs_bios_call(long fn, const ushort *argp)
{
    ushort a[18];
    short i;
    a[0] = (ushort)fn;
    for (i = 0; i < 16; i++)
        a[i + 1] = argp[i];
    return bios_dispatch(curproc->tf, a);
}

/* ---------------- SpriNT's own services for drivers ---------------- */

/* files that drivers have open, such as mounted images */
#define NBUSY 8
static struct {
    long h;                             /* ROM handle + 1, 0: free */
    char *name;
} busy[NBUSY];

/* Is abs a file that a driver has open for itself?  The ROM would let
 * anybody delete it, and use its clusters for something else. */
short xfs_busy(const char *abs)
{
    short i;

    for (i = 0; i < NBUSY; i++)
        if (busy[i].h && busy[i].name && !kstricmp(busy[i].name, abs))
            return 1;
    return 0;
}

/* Called by drivers, so with the big lock held. */
long xk_tosio(long op, long h, long pos, long n, long buf)
{
    short i;
    long r;

    switch ((short)op) {
    case SPR_IO_OPEN:
        if (xfs_busy((const char *)buf))
            return EACCDN;
        for (i = 0; i < NBUSY && busy[i].h; i++)
            ;
        if (i == NBUSY)
            return ENHNDL;
        r = rom_dos("wlw", 0x3d, buf, (short)pos);
        if (r < 0)
            return r;
        busy[i].name = kstrdup((const char *)buf);
        if (!busy[i].name) {
            rom_dos("ww", 0x3e, (short)r);
            return ENSMEM;
        }
        busy[i].h = r + 1;
        return r;
    case SPR_IO_CLOSE:
        for (i = 0; i < NBUSY; i++)
            if (busy[i].h == h + 1) {
                kfree(busy[i].name);
                busy[i].name = NULL;
                busy[i].h = 0;
            }
        return rom_dos("ww", 0x3e, (short)h);
    case SPR_IO_READ:
    case SPR_IO_WRITE:
        r = rom_dos("wlww", 0x42, pos, (short)h, 0);
        if (r < 0)
            return r;
        return rom_dos("wwll", (short)op == SPR_IO_READ ? 0x3f : 0x40, (short)h, n, buf);
    case SPR_IO_SIZE:
        return rom_dos("wlww", 0x42, 0L, (short)h, 2);
    }
    return EINVFN;
}

#define NEVERY 4
static void *every[NEVERY];

long xk_everysec(long fn)
{
    short i;

    for (i = 0; i < NEVERY; i++)
        if (!every[i]) {
            every[i] = (void *)fn;
            return E_OK;
        }
    return ENSMEM;
}

/* from process 0, with the big lock held */
void xfs_second(void)
{
    short i;

    for (i = 0; i < NEVERY && every[i]; i++)
        xcall(every[i], "");
}

static struct sprint_ext spr_ext;

static void kinfo_init(void)
{
    short i;

    for (i = 0; i < 0x140; i++)
        dos_tab[i] = (Func)(xfs_dos_thunks + 8 * i);
    for (i = 0; i < 12; i++)
        bios_tab[i] = (Func)(xfs_bios_thunks + 8 * i);
    kinfo.maj_version = 1;
    kinfo.min_version = 8;
    kinfo.default_perm = 0777;
    kinfo.bios_tab = bios_tab;
    kinfo.dos_tab = dos_tab;
    kinfo.drvchng = (void *)kcb_drvchng;
    kinfo.trace = (void *)kcb_trace;
    kinfo.debug = (void *)kcb_debug;
    kinfo.alert = (void *)kcb_alert;
    kinfo.fatal = (void *)kcb_fatal;
    kinfo.kmalloc = (void *)kcb_kmalloc;
    kinfo.kfree = (void *)kcb_kfree;
    kinfo.umalloc = (void *)kcb_umalloc;
    kinfo.ufree = (void *)kcb_ufree;
    kinfo.strnicmp = (void *)kcb_strnicmp;
    kinfo.stricmp = (void *)kcb_stricmp;
    kinfo.strlwr = (void *)kcb_strlwr;
    kinfo.strupr = (void *)kcb_strupr;
    kinfo.sprintf = (void *)kcb_sprintf;
    kinfo.millis_time = (void *)kcb_millis;
    kinfo.unixtim = (void *)kcb_unixtim;
    kinfo.dostim = (void *)kcb_dostim;
    kinfo.nap = (void *)kcb_nap;
    kinfo.sleep = (void *)kcb_sleep;
    kinfo.wake = (void *)kcb_wake;
    kinfo.wakeselect = (void *)kcb_wakeselect;
    kinfo.denyshare = (void *)kcb_denyshare;
    kinfo.denylock = (void *)kcb_denylock;
    spr_ext.magic = SPRINT_EXT_MAGIC;
    spr_ext.version = 1;
    spr_ext.confdir = cnf_dir;
    spr_ext.tosio = (void *)kcb_tosio;
    spr_ext.every_second = (void *)kcb_everysec;
    kinfo.sprint = &spr_ext;
}

/* ---------------- loading ---------------- */

static FILESYS *fslist;
static short nfs, ndev;

static long call_init(struct basepage *bp)
{
    return xcall(bp->p_tbase, "l", &kinfo);
}

static void load_kind(const char *dir, const char *ext, short isfs)
{
    uchar dta[44];
    char spec[PATH_MAX], path[PATH_MAX];
    long r;

    kstrcpy(spec, dir);
    kstrcat(spec, "*.");
    kstrcat(spec, ext);
    kbase->p_dta = (char *)dta;
    r = rom_dos("wlw", 0x4e, spec, 0);
    while (r == 0) {
        struct basepage *bp;
        char name[14];

        kstrncpy(name, (char *)dta + 30, 13);
        name[13] = 0;
        kstrcpy(path, dir);
        kstrcat(path, name);
        if (load_module(path, &bp) < 0) {
            kprintf("SpriNT: cannot load %s\r\n", path);
        } else {
            long v = call_init(bp);
            if (isfs && v != 0 && v != 1) {
                FILESYS *fs = (FILESYS *)v;
                fs->next = fslist;
                fslist = fs;
                nfs++;
                kdebug(1, "loaded file system %s", name);
            } else if (!isfs && v != 0) {
                ndev++;
                kdebug(1, "loaded device driver %s", name);
            } else {
                kdebug(1, "%s declined to install (%ld)", name, v);
            }
        }
        kbase->p_dta = (char *)dta;
        r = rom_dos("w", 0x4f);
    }
}

void xfs_invalidate(short drv);

/* dir is "C:\SPRINT\" or similar */
void xfs_load_all(const char *dir)
{
    kinfo_init();
    klock();
    load_kind(dir, "XDD", 0);
    load_kind(dir, "XFS", 1);
    kunlock();
    if (nfs || ndev)
        kprintf("%d file system(s), %d device driver(s) loaded\r\n", nfs, ndev);
}

/* ---------------- drives ---------------- */

static struct {
    short state;            /* 0 unknown, 1 loaded fs, 2 ROM */
    fcookie root;
} drives[NDRIVES];

void xfs_invalidate(short drv)
{
    if (drv >= 0 && drv < NDRIVES && drives[drv].state == 1) {
        rel(&drives[drv].root);
        drives[drv].state = 0;
    }
}

/* Is drive drv run by a loaded file system? */
short xfs_drive(short drv)
{
    FILESYS *fs;

    if (drv < 0 || drv >= NDRIVES || drv == U_DRV || !fslist)
        return 0;
    if (drives[drv].state == 0) {
        drives[drv].state = 2;
        for (fs = fslist; fs; fs = fs->next) {
            fcookie fc;
            if (xcall((void *)fs->root, "wl", (long)drv, &fc) == E_OK) {
                drives[drv].root = fc;
                drives[drv].state = 1;
                kdebug(2, "drive %c: belongs to a loaded file system", 'A' + drv);
                break;
            }
        }
    }
    return drives[drv].state == 1;
}

/* ---------------- paths ---------------- */

/* Resolve abs ("X:\A\B\C").  With last != NULL the parent directory is
 * returned and the final name copied to last; otherwise the cookie of
 * the whole path.  Symbolic links are followed in the directories on
 * the way, and at the end if follow is set. */
static long walk(const char *abs, fcookie *out, char *last, short follow,
                 short depth)
{
    short drv = abs[0] - 'A';
    fcookie cur, nx;
    const char *p = abs + 2, *stop;
    long r;

    if (!xfs_drive(drv))
        return EDRIVE;
    if (depth > MAXLINK)
        return ELOOP;
    while (*p == '\\')
        p++;
    stop = p + kstrlen(p);
    if (last) {
        const char *b = kstrrchr(p, '\\');
        const char *nm = b ? b + 1 : p;
        if (!*nm)
            return EACCDN;              /* the root has no parent */
        kstrncpy(last, nm, NAME_MAX - 1);
        last[NAME_MAX - 1] = 0;
        stop = b ? b : p;
    }
    dup(&cur, &drives[drv].root);
    if (cur.fs->fsflags & FS_KNOPARSE) {
        if (stop > p) {
            char part[PATH_MAX];
            long l = stop - p;
            kmemcpy(part, p, l);
            part[l] = 0;
            r = xcall((void *)cur.fs->lookup, "lll", &cur, part, &nx);
            rel(&cur);
            if (r < 0)
                return r;
            cur = nx;
        }
        *out = cur;
        return E_OK;
    }
    while (p < stop) {
        char name[NAME_MAX];
        const char *e = p;
        short final;
        XATTR x;

        while (e < stop && *e != '\\')
            e++;
        if (e - p >= NAME_MAX) {
            rel(&cur);
            return ERANGE;
        }
        kmemcpy(name, p, e - p);
        name[e - p] = 0;
        final = (e >= stop);
        r = xcall((void *)cur.fs->lookup, "lll", &cur, name, &nx);
        if (r < 0) {
            rel(&cur);
            return (r == EFILNF && (!final || last)) ? EPTHNF : r;
        }
        if ((!final || last || follow) &&
            xcall((void *)nx.fs->getxattr, "ll", &nx, &x) == E_OK &&
            (x.mode & MFS_S_IFMT) == MFS_S_IFLNK) {
            /* splice the link's text into the path and start again.  Not
             * on the stack: links to links come through here again. */
            struct {
                char target[PATH_MAX], np[PATH_MAX * 2], fixed[PATH_MAX];
            } *w = kmalloc(sizeof(*w));
            char *target = w->target, *np = w->np, *fixed = w->fixed;
            long l;

            r = w ? xcall((void *)nx.fs->readlink, "llw", &nx, target,
                          (long)PATH_MAX) : ENSMEM;
            rel(&nx);
            rel(&cur);
            if (r < 0) {
                kfree(w);
                return r;
            }
            if (target[0] && target[1] == ':') {
                kstrcpy(np, target);
            } else if (target[0] == '\\' || target[0] == '/') {
                np[0] = abs[0]; np[1] = ':'; np[2] = 0;
                kstrcat(np, target);
            } else {
                l = p - abs;
                kmemcpy(np, abs, l);
                np[l] = 0;
                kstrcat(np, target);
            }
            l = kstrlen(np);
            kstrncpy(np + l, e, sizeof(w->np) - l - 1);
            np[sizeof(w->np) - 1] = 0;
            if (last) {
                if (kstrlen(np) + kstrlen(last) + 2 > (long)sizeof(w->np)) {
                    kfree(w);
                    return ERANGE;
                }
                kstrcat(np, "\\");
                kstrcat(np, last);
            }
            r = make_abs(np, fixed);
            if (r >= 0)                 /* links to other drives: later */
                r = fixed[0] != abs[0] ? ENSAME :
                    walk(fixed, out, last, follow, depth + 1);
            kfree(w);
            return r;
        }
        rel(&cur);
        cur = nx;
        p = e;
        while (p < stop && *p == '\\')
            p++;
    }
    *out = cur;
    return E_OK;
}

static long getx(fcookie *fc, XATTR *x)
{
    return xcall((void *)fc->fs->getxattr, "ll", fc, x);
}

/* ---------------- open files ---------------- */

static long xf_read(struct fdesc *f, char *buf, long n)
{
    FILEPTR *fp = f->data;
    return xcall((void *)fp->dev->read, "lll", fp, buf, n);
}

static long xf_write(struct fdesc *f, const char *buf, long n)
{
    FILEPTR *fp = f->data;
    if (f->flags & O_APPEND)
        xcall((void *)fp->dev->lseek, "llw", fp, 0L, 2L);
    return xcall((void *)fp->dev->write, "lll", fp, buf, n);
}

static long xf_lseek(struct fdesc *f, long where, short how)
{
    FILEPTR *fp = f->data;
    return xcall((void *)fp->dev->lseek, "llw", fp, where, (long)how);
}

static long xf_ioctl(struct fdesc *f, short cmd, void *arg)
{
    FILEPTR *fp = f->data;
    if (cmd == FSTAT && fp->fc.fs)
        return getx(&fp->fc, arg);
    return xcall((void *)fp->dev->ioctl, "lwl", fp, (long)cmd, arg);
}

static long xf_close(struct fdesc *f, short pid)
{
    FILEPTR *fp = f->data;
    long r;

    fp->links = 0;                      /* MiNT: links already dropped */
    r = xcall((void *)fp->dev->close, "lw", fp, (long)pid);
    rel(&fp->fc);
    kfree(fp);
    return r;
}

static long xf_select(struct fdesc *f, short mode)
{
    FILEPTR *fp = f->data;
    if (!fp->dev->select)
        return 1;
    return xcall((void *)fp->dev->select, "llw", fp, (long)curproc,
                 (long)(mode ? 1 : 0)) == 1;
}

static long xf_datime(struct fdesc *f, ushort *td, short set)
{
    FILEPTR *fp = f->data;
    return xcall((void *)fp->dev->datime, "llw", fp, td, (long)set);
}

struct devops xfs_ops = {
    "xfs", xf_read, xf_write, xf_lseek, xf_ioctl, xf_close,
    xf_select, xf_datime, 1
};

/* hand a cookie and driver to a new descriptor and open it */
static long open_fp(fcookie *fc, DEVDRV *dev, long devinfo, short mode,
                    struct fdesc **out)
{
    FILEPTR *fp = kcalloc(sizeof(FILEPTR));
    struct fdesc *f;
    long r;

    if (!fp) {
        rel(fc);
        return ENSMEM;
    }
    fp->links = 1;
    fp->flags = (ushort)mode;
    fp->devinfo = devinfo;
    fp->fc = *fc;
    fp->dev = dev;
    r = xcall((void *)dev->open, "l", fp);
    if (r < 0) {
        rel(&fp->fc);
        kfree(fp);
        return r;
    }
    f = fdesc_new(&xfs_ops, (short)(mode & ~(O_CREAT | O_TRUNC | O_EXCL)));
    if (!f) {
        fp->links = 0;
        xcall((void *)dev->close, "lw", fp, (long)curproc->pid);
        rel(&fp->fc);
        kfree(fp);
        return ENSMEM;
    }
    f->data = fp;
    *out = f;
    return E_OK;
}

long xfs_open(const char *abs, short mode, short create, short attr,
              struct fdesc **out)
{
    fcookie dir, fc;
    char name[NAME_MAX];
    XATTR x;
    DEVDRV *dev;
    long r, devsp = 0;
    short made = 0;

    r = walk(abs, &dir, name, 1, 0);
    if (r < 0)
        return r;
    r = xcall((void *)dir.fs->lookup, "lll", &dir, name, &fc);
    if (r == E_OK && getx(&fc, &x) == E_OK &&
        (x.mode & MFS_S_IFMT) == MFS_S_IFLNK) {
        /* opening through a link: resolve the whole path */
        rel(&fc);
        r = walk(abs, &fc, NULL, 1, 0);
    }
    if (create || (mode & O_CREAT)) {
        if (r == E_OK && (mode & O_EXCL) && !create) {
            rel(&fc);
            rel(&dir);
            return EACCDN;
        }
        if (r == EFILNF) {
            r = xcall((void *)dir.fs->creat, "llwwl", &dir, name,
                      (long)((MFS_S_IFREG | 0777) & ~curproc->tk->umask),
                      (long)attr, &fc);
            made = 1;
        } else if (r == E_OK && create) {
            mode |= O_TRUNC;            /* Fcreate on an existing file */
        }
        if (create)
            mode = (mode & ~O_ACCMODE) | O_RDWR;
    }
    rel(&dir);
    if (r < 0)
        return r;
    if (getx(&fc, &x) == E_OK && (x.mode & MFS_S_IFMT) == MFS_S_IFDIR) {
        rel(&fc);
        return EFILNF;                  /* TOS says "file not found" */
    }
    dev = (DEVDRV *)xcall((void *)fc.fs->getdev, "ll", &fc, &devsp);
    if (!dev) {
        rel(&fc);
        return devsp < 0 ? devsp : EACCDN;
    }
    r = open_fp(&fc, dev, devsp, mode, out);
    if (r == E_OK && (mode & O_TRUNC) && !made &&
        (mode & O_ACCMODE) != O_RDONLY) {
        long zero = 0;
        FILEPTR *fp = (*out)->data;
        xcall((void *)dev->ioctl, "lwl", fp, (long)MFS_FTRUNCATE, &zero);
    }
    return r;
}

/* ---------------- name operations ---------------- */

static long with_parent(const char *abs, fcookie *dir, char *name)
{
    return walk(abs, dir, name, 1, 0);
}

long xfs_delete(const char *abs)
{
    fcookie dir;
    char name[NAME_MAX];
    long r = with_parent(abs, &dir, name);
    if (r < 0)
        return r;
    r = xcall((void *)dir.fs->remove, "ll", &dir, name);
    rel(&dir);
    return r;
}

long xfs_rename(const char *a, const char *b)
{
    fcookie da, db;
    char na[NAME_MAX], nb[NAME_MAX];
    long r;

    if ((r = with_parent(a, &da, na)) < 0)
        return r;
    if ((r = with_parent(b, &db, nb)) < 0) {
        rel(&da);
        return r;
    }
    if (da.fs != db.fs)
        r = ENSAME;
    else
        r = xcall((void *)da.fs->rename, "llll", &da, na, &db, nb);
    rel(&da);
    rel(&db);
    return r;
}

long xfs_mkdir(const char *abs)
{
    fcookie dir;
    char name[NAME_MAX];
    long r = with_parent(abs, &dir, name);
    if (r < 0)
        return r;
    r = xcall((void *)dir.fs->mkdir, "llw", &dir, name,
              (long)((MFS_S_IFDIR | 0777) & ~curproc->tk->umask));
    rel(&dir);
    return r;
}

long xfs_rmdir(const char *abs)
{
    fcookie dir;
    char name[NAME_MAX];
    long r = with_parent(abs, &dir, name);
    if (r < 0)
        return r;
    r = xcall((void *)dir.fs->rmdir, "ll", &dir, name);
    rel(&dir);
    return r;
}

long xfs_xattr(const char *abs, short follow, struct xattr *x)
{
    fcookie fc;
    long r = walk(abs, &fc, NULL, follow, 0);
    if (r < 0)
        return r;
    r = getx(&fc, (XATTR *)x);
    rel(&fc);
    return r;
}

long xfs_isdir(const char *abs)
{
    struct xattr x;
    return xfs_xattr(abs, 1, &x) == E_OK && (x.mode & MFS_S_IFMT) == MFS_S_IFDIR;
}

long xfs_attrib(const char *abs, short set, short attr)
{
    fcookie fc;
    XATTR x;
    long r = walk(abs, &fc, NULL, 1, 0);
    if (r < 0)
        return r;
    if (set)
        r = xcall((void *)fc.fs->chattr, "lw", &fc, (long)attr);
    if (r >= 0) {
        r = getx(&fc, &x);
        if (r == E_OK)
            r = x.attr;
    }
    rel(&fc);
    return r;
}

long xfs_chmod(const char *abs, short mode)
{
    fcookie fc;
    long r = walk(abs, &fc, NULL, 1, 0);
    if (r < 0)
        return r;
    r = xcall((void *)fc.fs->chmode, "lw", &fc, (long)(mode & 07777));
    rel(&fc);
    return r;
}

long xfs_chown(const char *abs, short uid, short gid)
{
    fcookie fc;
    long r = walk(abs, &fc, NULL, 1, 0);
    if (r < 0)
        return r;
    r = xcall((void *)fc.fs->chown, "lww", &fc, (long)uid, (long)gid);
    rel(&fc);
    return r;
}

long xfs_link(const char *a, const char *b)
{
    fcookie da, db;
    char na[NAME_MAX], nb[NAME_MAX];
    long r;

    if ((r = with_parent(a, &da, na)) < 0)
        return r;
    if ((r = with_parent(b, &db, nb)) < 0) {
        rel(&da);
        return r;
    }
    r = da.fs != db.fs ? ENSAME :
        xcall((void *)da.fs->hardlink, "llll", &da, na, &db, nb);
    rel(&da);
    rel(&db);
    return r;
}

/* Fsymlink(to, abs): abs is the new link, to is stored as given */
long xfs_symlink(const char *to, const char *abs)
{
    fcookie dir;
    char name[NAME_MAX];
    long r = with_parent(abs, &dir, name);
    if (r < 0)
        return r;
    r = xcall((void *)dir.fs->symlink, "lll", &dir, name, to);
    rel(&dir);
    return r;
}

long xfs_readlink(const char *abs, char *buf, short len)
{
    fcookie fc;
    long r = walk(abs, &fc, NULL, 0, 0);
    if (r < 0)
        return r;
    r = xcall((void *)fc.fs->readlink, "llw", &fc, buf, (long)len);
    rel(&fc);
    return r;
}

long xfs_dfree(short drv, long *buf)
{
    if (!xfs_drive(drv))
        return EDRIVE;
    return xcall((void *)drives[drv].root.fs->dfree, "ll", &drives[drv].root, buf);
}

long xfs_pathconf(const char *abs, short n)
{
    fcookie fc;
    long r = walk(abs, &fc, NULL, 1, 0);
    if (r < 0)
        return r;
    r = xcall((void *)fc.fs->pathconf, "lw", &fc, (long)n);
    rel(&fc);
    return r;
}

long xfs_fscntl(const char *abs, short cmd, long arg)
{
    fcookie dir;
    char name[NAME_MAX];
    long r;

    if (abs[3] == 0) {          /* the root: no parent, pass "" */
        if (!xfs_drive(abs[0] - 'A'))
            return EDRIVE;
        dup(&dir, &drives[abs[0] - 'A'].root);
        name[0] = 0;
    } else if ((r = with_parent(abs, &dir, name)) < 0) {
        return r;
    }
    r = xcall((void *)dir.fs->fscntl, "llwl", &dir, name, (long)cmd, arg);
    rel(&dir);
    return r;
}

/* ---------------- directories ---------------- */

struct xdirh {
    ulong magic;
    DIR d;
    short open;
};
#define XDIR_MAGIC 0x58444952UL         /* "XDIR" */

long xfs_opendir(const char *abs, short flag, long *handle)
{
    struct xdirh *h;
    fcookie fc;
    XATTR x;
    long r = walk(abs, &fc, NULL, 1, 0);

    if (r < 0)
        return r;
    if (getx(&fc, &x) != E_OK || (x.mode & MFS_S_IFMT) != MFS_S_IFDIR) {
        rel(&fc);
        return EPTHNF;
    }
    h = kcalloc(sizeof(*h));
    if (!h) {
        rel(&fc);
        return ENSMEM;
    }
    h->magic = XDIR_MAGIC;
    h->d.fc = fc;
    h->d.flags = flag ? 1 : 0;
    r = xcall((void *)fc.fs->opendir, "lw", &h->d, (long)h->d.flags);
    if (r < 0) {
        rel(&fc);
        kfree(h);
        return r;
    }
    h->open = 1;
    *handle = (long)h;
    return E_OK;
}

struct xdirh *xfs_dirh(long handle)
{
    struct xdirh *h = (struct xdirh *)handle;
    if (!h || (handle & 1) || h->magic != XDIR_MAGIC)
        return NULL;
    return h;
}

short xfs_is_dirh(long handle)
{
    return xfs_dirh(handle) != NULL;
}

long xfs_readdir(long handle, short len, char *buf)
{
    struct xdirh *h = xfs_dirh(handle);
    fcookie fc;
    long r;

    if (!h)
        return EIHNDL;
    r = xcall((void *)h->d.fc.fs->readdir, "llwl", &h->d, buf, (long)len, &fc);
    if (r == E_OK)
        rel(&fc);
    return r;
}

long xfs_rewinddir(long handle)
{
    struct xdirh *h = xfs_dirh(handle);
    if (!h)
        return EIHNDL;
    return xcall((void *)h->d.fc.fs->rewinddir, "l", &h->d);
}

long xfs_closedir(long handle)
{
    struct xdirh *h = xfs_dirh(handle);
    long r;
    if (!h)
        return EIHNDL;
    r = xcall((void *)h->d.fc.fs->closedir, "l", &h->d);
    rel(&h->d.fc);
    h->magic = 0;
    kfree(h);
    return r;
}

/* ---------------- Fsfirst / Fsnext ---------------- */

/* The DTA has no room for a DIR, so searches keep one here, keyed by
 * the DTA's address (as MiNT does).  The DTA holds "SPRX" and a slot. */
#define XDTA_MAGIC 0x53505258UL
#define NSEARCH 16

static struct xsearch {
    uchar *dta;
    struct proc *owner;
    DIR d;
    short open;
    short attr;
    char pat[14];
    ulong used;
} srch[NSEARCH];
static ulong srch_clock;

static void srch_close(struct xsearch *s)
{
    if (s->open) {
        xcall((void *)s->d.fc.fs->closedir, "l", &s->d);
        rel(&s->d.fc);
        s->open = 0;
    }
    s->dta = NULL;
}

static short pat_match(const char *pat, const char *name)
{
    if (!kstrcmp(pat, "*.*") || !kstrcmp(pat, "*"))
        return 1;
    while (*pat) {
        if (*pat == '*') {
            pat++;
            if (!*pat)
                return 1;
            while (*name) {
                if (pat_match(pat, name))
                    return 1;
                name++;
            }
            return 0;
        }
        if (!*name)
            return 0;
        if (*pat != '?' && ktoupper(*pat) != ktoupper(*name))
            return 0;
        pat++;
        name++;
    }
    return *name == 0;
}

static long srch_next(struct xsearch *s)
{
    for (;;) {
        char name[NAME_MAX + 4];
        fcookie fc;
        XATTR x;
        uchar a;
        long r = xcall((void *)s->d.fc.fs->readdir, "llwl", &s->d, name,
                       (long)sizeof(name), &fc);
        if (r < 0) {
            srch_close(s);
            return ENMFIL;
        }
        r = getx(&fc, &x);
        rel(&fc);
        if (r < 0 || !pat_match(s->pat, name))
            continue;
        a = (uchar)x.attr;
        if ((x.mode & MFS_S_IFMT) == MFS_S_IFDIR)
            a |= 0x10;
        /* TOS rules: hidden, system and directories only when asked */
        if ((a & 0x16) & ~s->attr)
            continue;
        s->dta[21] = a;
        *(short *)(s->dta + 22) = x.mtime;
        *(short *)(s->dta + 24) = x.mdate;
        *(long *)(s->dta + 26) = x.size;
        kstrncpy((char *)s->dta + 30, name, 13);
        s->dta[43] = 0;
        return E_OK;
    }
}

long xfs_sfirst(const char *abs, short attr, uchar *dta)
{
    char dir[PATH_MAX], *slash;
    struct xsearch *s = NULL;
    fcookie fc;
    long r;
    short i;

    /* reuse this DTA's slot, or a free one, or the oldest */
    for (i = 0; i < NSEARCH; i++)
        if (srch[i].dta == dta) {
            s = &srch[i];
            srch_close(s);
            break;
        }
    if (!s)
        for (i = 0; i < NSEARCH; i++)
            if (!srch[i].dta) {
                s = &srch[i];
                break;
            }
    if (!s) {
        s = &srch[0];
        for (i = 1; i < NSEARCH; i++)
            if (srch[i].used < s->used)
                s = &srch[i];
        srch_close(s);
    }

    kstrcpy(dir, abs);
    slash = kstrrchr(dir, '\\');
    kstrncpy(s->pat, slash + 1, 13);
    s->pat[13] = 0;
    if (slash == dir + 2)
        slash[1] = 0;                   /* "X:\" */
    else
        *slash = 0;
    if (attr == 0x08) {                 /* volume label */
        r = walk(dir, &fc, NULL, 1, 0);
        if (r < 0)
            return r;
        kmemset(dta, 0, 44);
        r = xcall((void *)fc.fs->readlabel, "llw", &fc, (char *)dta + 30, 13L);
        rel(&fc);
        if (r < 0)
            return EFILNF;
        dta[21] = 0x08;
        return E_OK;
    }
    r = walk(dir, &fc, NULL, 1, 0);
    if (r < 0)
        return r == EFILNF ? EPTHNF : r;
    s->d.fc = fc;
    s->d.index = 0;
    s->d.flags = 1;                     /* TOS names */
    r = xcall((void *)fc.fs->opendir, "lw", &s->d, 1L);
    if (r < 0) {
        rel(&fc);
        return r;
    }
    s->open = 1;
    s->dta = dta;
    s->owner = curproc;
    s->attr = attr;
    s->used = ++srch_clock;
    kmemset(dta, 0, 21);
    *(ulong *)dta = XDTA_MAGIC;
    dta[4] = (uchar)(s - srch);
    r = srch_next(s);
    return r == ENMFIL ? EFILNF : r;
}

short xfs_is_dta(const uchar *dta)
{
    return *(const ulong *)dta == XDTA_MAGIC && dta[4] < NSEARCH;
}

long xfs_snext(uchar *dta)
{
    struct xsearch *s = &srch[dta[4]];
    if (s->dta != dta || !s->open)
        return ENMFIL;
    s->used = ++srch_clock;
    return srch_next(s);
}

/* a process ends: drop its searches */
void xfs_proc_gone(struct proc *p)
{
    short i;
    for (i = 0; i < NSEARCH; i++)
        if (srch[i].dta && srch[i].owner == p)
            srch_close(&srch[i]);
}

/* ---------------- devices from .XDD drivers (U:\DEV) ---------------- */

#define NXDEV 16
static struct {
    char name[14];
    struct dev_descr d;
} xdev[NXDEV];

/* Dcntl(DEV_INSTALL, "U:\DEV\NAME", &descr) */
long xfs_dev_install(const char *path, struct dev_descr *d)
{
    const char *n = kstrrchr(path, '\\');
    short i, free = -1;

    n = n ? n + 1 : path;
    if (!*n || !d)
        return ERANGE;
    for (i = 0; i < NXDEV; i++) {
        if (xdev[i].name[0] && !kstricmp(xdev[i].name, n)) {
            free = i;
            break;
        }
        if (!xdev[i].name[0] && free < 0)
            free = i;
    }
    if (free < 0)
        return ENSMEM;
    kstrncpy(xdev[free].name, n, 13);
    xdev[free].name[13] = 0;
    xdev[free].d = *d;
    kdebug(1, "device U:\\DEV\\%s installed", xdev[free].name);
    return (long)&kinfo;
}

short xfs_dev_name_at(short i, char *name)
{
    short k;
    for (k = 0; k < NXDEV; k++)
        if (xdev[k].name[0] && i-- == 0) {
            kstrcpy(name, xdev[k].name);
            return 1;
        }
    return 0;
}

/* open U:\DEV\name if a driver installed it */
long xfs_dev_open(const char *name, short mode, struct fdesc **out)
{
    short k;
    for (k = 0; k < NXDEV; k++) {
        if (xdev[k].name[0] && !kstricmp(xdev[k].name, name)) {
            fcookie fc;
            kmemset(&fc, 0, sizeof(fc));
            fc.dev = U_DRV;
            fc.index = k;
            return open_fp(&fc, xdev[k].d.driver, xdev[k].d.dinfo, mode, out);
        }
    }
    return EFILNF;
}

/* is there a file system that has been loaded? */
short xfs_any(void)
{
    return fslist != NULL;
}

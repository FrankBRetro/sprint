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
 * exec.c - Pexec and the GEMDOS program loader.
 *
 * Modes (TOS + MiNT):
 *     0  load and go, wait            100  load and go, don't wait
 *     3  load, don't go               200  replace the current program
 *     4  just go (shared memory)      104  just go, don't wait
 *     5  create basepage              106  just go and free, don't wait
 *     6  just go and free             7    create basepage with prgflags
 *
 * Program header: 0x601a, tlen, dlen, blen, slen, reserved, prgflags,
 * absflag.  prgflags bit 0 fastload, bit 1 load into TT RAM, bit 2
 * Malloc from TT RAM, bits 4-5 memory protection mode (used by the
 * 030 MMU code), recorded in basepage p_flags.
 */

#include "sprint.h"

extern void proc_inherit(struct proc *p, struct proc *parent);
extern struct proc *initproc;

struct prghdr {
    ushort magic;
    long tlen, dlen, blen, slen;
    long res1;
    long prgflags;
    ushort absflag;
};

#define MINSTACK 2048L
#define RELBUF (32L * 1024)     /* relocation data read at a time */
#define KERNEL_RESERVE (64L * 1024)

static long env_len(const char *e)
{
    const char *p = e;
    if (!e)
        return 2;
    while (p[0] || p[1])
        p++;
    return (p - e) + 2;
}

/* Who is just loading a program: the block for it is taken already, but the file is still read,
 * for seconds from a floppy disk.  NULL: nobody.  One at a time, by the big lock and make_bp(). */
static struct proc *loader;

/* Is a program still starting, or being loaded?  It owns nearly all the free memory until
 * its startup code gives back what it does not need.  One second at most,
 * for programs that never do.  ('starting' is ticks | 1, so it can be one
 * tick ahead: the difference is signed.) */
short someone_starting(void)
{
    struct proc *p;

    for (p = proclist; p; p = p->gnext) {
        if (p == curproc || p->state == S_ZOMBIE || p->state == S_STOP)
            continue;
        if (p == loader)
            return 1;
        if (p->starting && (long)(ticks - p->starting) < HZ)
            return 1;
    }
    return 0;
}

/*
 * Allocate an environment region and a TPA and fill in a basepage.
 * 'need' is the minimum TPA (0 for mode 5/7).  The regions are not yet
 * attached to any process.
 */
static struct basepage *make_bp(const char *cmd, const char *env, long prgflags,
                                long need, struct mregion **tpa_out,
                                struct mregion **env_out)
{
    struct mregion *envr, *tpa;
    struct basepage *bp;
    long elen, avail, tpalen, lim;
    short mode = (prgflags & 2) ? 3 : 0;

    /* Two programs started one right after the other (Pexec 100): let the
     * first one get going.  On MiNT it runs at once; here the caller goes
     * on, and may be an AES that does not come back to user mode.  Even if
     * there is a block that would do: it is a leftover, and the program would
     * have to live in it. */
    while (someone_starting())
        pause_tick();

    if (!env)
        env = curproc->tk->base ? curproc->tk->base->p_env : NULL;
    elen = env_len(env);
    envr = mem_alloc(elen, (prgflags & 4) ? 3 : 0, 0);
    if (!envr)
        return NULL;
    if (env)
        kmemcpy((void *)envr->base, env, elen);
    else
        kmemset((void *)envr->base, 0, 2);

    avail = mem_largest(mode);
    lim = mem_limit();
    tpalen = avail;
    /* Like TOS we hand over the largest free block, but keep some back
     * when there is plenty: the kernel still has to allocate this
     * process's own records after the TPA has been taken. */
    if (tpalen - need > KERNEL_RESERVE * 2)
        tpalen -= KERNEL_RESERVE;
    if (lim && tpalen > lim)
        tpalen = lim;
    lim = mem_oldlimit(prgflags);       /* and leave it some to ask for */
    if (lim && tpalen > lim - lim / 3)
        tpalen = need + MINSTACK > lim - lim / 3 ? need + MINSTACK : lim - lim / 3;
    if (tpalen < need + MINSTACK || tpalen < 256 + MINSTACK) {
        mem_free_region(envr);
        return NULL;
    }
    tpa = mem_alloc(tpalen, mode, M_BASEPAGE);
    if (!tpa) {
        mem_free_region(envr);
        return NULL;
    }
    switch ((prgflags >> 4) & 3) {
    case 0: tpa->prot = PROT_PRIVATE; break;
    case 1: tpa->prot = PROT_GLOBAL; break;
    case 2: tpa->prot = PROT_SUPER; break;
    default: tpa->prot = PROT_READABLE; break;
    }
    bp = (struct basepage *)tpa->base;
    kmemset(bp, 0, sizeof(*bp));
    bp->p_lowtpa = (char *)tpa->base;
    bp->p_hitpa = (char *)(tpa->base + tpa->len);
    bp->p_tbase = (char *)bp + 256;
    bp->p_env = (char *)envr->base;
    bp->p_parent = curproc->tk->base;
    bp->p_flags = prgflags;
    bp->p_dta = bp->p_cmdlin;
    bp->p_curdrv = (char)curproc->tk->curdrv;
    if (cmd)
        kmemcpy(bp->p_cmdlin, cmd, 128);
    *tpa_out = tpa;
    *env_out = envr;
    return bp;
}

/* The program file: of the ROM's file system or of a loaded one */
struct prgfile {
    struct fdesc *f;            /* NULL: ROM handle h */
    short h;
};

static long prg_open(struct prgfile *pf, const char *path)
{
    long r;

    pf->f = NULL;
    if (xfs_drive(path[0] - 'A'))
        return xfs_open(path, O_RDONLY, 0, 0, &pf->f);
    r = rom_dos("wlw", 0x3d, path, 0);
    pf->h = (short)r;
    return r < 0 ? r : E_OK;
}

static long rd(struct prgfile *pf, void *buf, long n)
{
    if (pf->f)
        return pf->f->ops->read(pf->f, buf, n);
    return rom_dos("wwll", 0x3f, pf->h, n, buf);
}

static void prg_seek(struct prgfile *pf, long pos)
{
    if (pf->f)
        pf->f->ops->lseek(pf->f, pos, 0);
    else
        rom_dos("wlww", 0x42, pos, pf->h, 0);
}

static void prg_close(struct prgfile *pf)
{
    if (pf->f)
        fdesc_put(pf->f, curproc->pid);
    else
        rom_dos("ww", 0x3e, pf->h);
}

/* Load a program file into a fresh TPA.  Caller holds the big lock, and clears loader when it has
 * said who owns that memory. */
static long load_prg(const char *name, const char *cmd, const char *env,
                     struct basepage **bpout, struct mregion **tpa,
                     struct mregion **envr)
{
    char path[PATH_MAX];
    struct prghdr h;
    struct basepage *bp;
    long r, need;
    struct prgfile fh;
    uchar *tb;

    r = make_abs(name, path);
    if (r < 0)
        return r;
    r = prg_open(&fh, path);
    if (r < 0)
        return r;
    if (rd(&fh, &h, 28) != 28 || h.magic != 0x601a) {
        prg_close(&fh);
        return EPLFMT;
    }
    need = 256 + h.tlen + h.dlen + h.blen;
    bp = make_bp(cmd, env, h.prgflags, need, tpa, envr);
    if (!bp) {
        prg_close(&fh);
        return ENSMEM;
    }
    loader = curproc;
    tb = (uchar *)bp->p_tbase;
    bp->p_tlen = h.tlen;
    bp->p_dbase = (char *)tb + h.tlen;
    bp->p_dlen = h.dlen;
    bp->p_bbase = bp->p_dbase + h.dlen;
    bp->p_blen = h.blen;

    if (rd(&fh, tb, h.tlen + h.dlen) != h.tlen + h.dlen) {
        r = EPLFMT;
        goto fail;
    }
    if (h.absflag == 0) {
        long first;
        prg_seek(&fh, 28 + h.tlen + h.dlen + h.slen);
        if (rd(&fh, &first, 4) == 4 && first != 0) {
            ulong base = (ulong)tb;
            uchar *addr = tb + first;
            uchar *last = tb + h.tlen + h.dlen - 4;
            /* The relocation bytes are read into the still unused memory
             * behind the data segment (at least MINSTACK bytes, see
             * make_bp); the BSS part of it is cleared below. */
            uchar *buf = (uchar *)(((ulong)bp->p_bbase + 1) & ~1UL);
            long size = (uchar *)bp->p_hitpa - buf;
            long n, i;

            if (size > RELBUF)
                size = RELBUF;
            if (first < 0 || addr > last) {
                r = EPLFMT;
                goto fail;
            }
            *(ulong *)addr += base;
            for (;;) {
                n = rd(&fh, buf, size);
                if (n <= 0)
                    break;
                for (i = 0; i < n; i++) {
                    uchar c = buf[i];
                    if (c == 0)
                        goto relocated;
                    if (c == 1) {
                        addr += 254;
                    } else {
                        addr += c;
                        if (addr > last) {
                            r = EPLFMT;
                            goto fail;
                        }
                        *(ulong *)addr += base;
                    }
                }
            }
        }
    }
relocated:
    prg_close(&fh);
    /* clear BSS, and the rest of the TPA unless fastload is set */
    if (h.prgflags & 1)
        kmemset(bp->p_bbase, 0, h.blen);
    else
        kmemset(bp->p_bbase, 0, bp->p_hitpa - bp->p_bbase);
    icache_flush();               /* the text was just loaded and relocated */
    *bpout = bp;
    return E_OK;
fail:
    loader = NULL;
    prg_close(&fh);
    mem_free_region(*tpa);
    mem_free_region(*envr);
    return r;
}

/* Load a driver (.XFS/.XDD) like Pexec mode 3 does: relocated, not
 * started.  Its memory belongs to the current process (process 0 at
 * boot) and is kept for good; the TPA is cut back to what the program
 * needs, as MiNT does.  Caller holds the big lock. */
long load_module(const char *path, struct basepage **bpout)
{
    static char nocmd[128];             /* empty command line */
    struct basepage *bp;
    struct mregion *tpa = NULL, *envr = NULL;
    long r = load_prg(path, nocmd, NULL, &bp, &tpa, &envr);

    if (r < 0)
        return r;
    tpa->flags |= M_KEEP;
    envr->flags |= M_KEEP;
    mem_attach(curproc, tpa);
    mem_attach(curproc, envr);
    m_shrink((ulong)bp, 256 + bp->p_tlen + bp->p_dlen + bp->p_blen);
    bp->p_hitpa = (char *)bp + tpa->len;
    loader = NULL;
    *bpout = bp;
    return E_OK;
}

static void set_name(struct proc *p, const char *fname)
{
    const char *b = kstrrchr(fname, '\\');
    short i;

    b = b ? b + 1 : fname;
    if (b[0] && b[1] == ':')
        b += 2;
    for (i = 0; i < 15 && b[i] && b[i] != '.'; i++)
        p->name[i] = b[i];
    p->name[i] = 0;
    kstrncpy(p->fname, fname, PATH_MAX);
}

/* user mode entry frame for a basepage */
static void start_frame(struct tframe *tf, struct basepage *bp, ulong *usp)
{
    ulong sp = ((ulong)bp->p_hitpa - 8) & ~1UL;

    kmemset(tf, 0, sizeof(*tf));
    ((ulong *)sp)[0] = 0;
    ((ulong *)sp)[1] = (ulong)bp;
    tf->pc = (ulong)bp->p_tbase;
    tf->sr = 0x0000;
    tf->a[0] = 0;                 /* not an accessory */
    *usp = sp;
}

/* A new program has none of the signal handlers of the one before it, or
 * of its parent: they are addresses in that program.  Ignored signals stay
 * ignored.  (The MultiTOS AES catches every signal; its children used to
 * run its handlers.) */
static void sig_newprog(struct proc *p)
{
    short i;

    for (i = 0; i < NSIG; i++) {
        if (p->tk->sa[i].handler != SIG_IGN)
            p->tk->sa[i].handler = SIG_DFL;
        p->tk->sa[i].mask = 0;
        p->tk->sa[i].flags = 0;
    }
}

static struct proc *spawn(struct basepage *bp, struct mregion *tpa,
                          struct mregion *envr, short share, const char *fname)
{
    struct proc *c = proc_new();
    struct tframe tf;
    ulong usp;

    if (!c)
        return NULL;
    proc_inherit(c, curproc);
    sig_newprog(c);
    copy_fds(curproc, c);
    close_all_fds(c, 1);          /* FD_CLOEXEC handles stay behind */
    c->tk->base = bp;
    set_name(c, fname ? fname : "");
    if (tpa) {
        mem_attach(c, tpa);
        if (share)
            tpa->flags |= M_SHARED;
    }
    if (envr) {
        mem_attach(c, envr);
        if (share)
            envr->flags |= M_SHARED;
    }
    start_frame(&tf, bp, &usp);
    proc_setup_frame(c, &tf);
    c->ctx.usp = usp;
    bp->p_parent = curproc->tk->base;
    icache_flush();               /* Pexec 4/6: the caller wrote the code */
    return c;
}

static long wait_child(struct proc *c)
{
    short pid = c->pid;
    ushort sr = spl7();

    for (;;) {
        struct proc *q = pid2proc(pid);
        if (!q || q->ppid != curproc->pid) {
            spl(sr);
            return EINTRN;
        }
        if (q->state == S_ZOMBIE) {
            long code = (short)(q->exitcode & 0xffff);
            spl(sr);
            curproc->chusr += q->usrtime + q->chusr;
            curproc->chsys += q->systime + q->chsys;
            proc_free(q);
            return code;
        }
        sleep(curproc, S_IOWAIT);
    }
}

static struct mregion *region_of(ulong addr, short *idx)
{
    return mem_find(curproc, addr, idx);
}

long p_exec(short mode, const char *name, const char *cmd, const char *env)
{
    struct basepage *bp;
    struct mregion *tpa = NULL, *envr = NULL;
    struct proc *c;
    long r;
    short nowait = 0;

    switch (mode) {
    case 0:
    case 100:
        r = load_prg(name, cmd, env, &bp, &tpa, &envr);
        if (r < 0)
            return r;
        c = spawn(bp, tpa, envr, 0, name);
        if (!c) {
            loader = NULL;
            mem_free_region(tpa);
            mem_free_region(envr);
            return ENSMEM;
        }
        c->starting = ticks | 1;
        loader = NULL;
        c->state = S_STOP;
        make_ready(c);
        if (mode == 100)
            return c->pid;
        return wait_child(c);

    case 3:
        r = load_prg(name, cmd, env, &bp, &tpa, &envr);
        if (r < 0)
            return r;
        mem_attach(curproc, tpa);
        mem_attach(curproc, envr);
        loader = NULL;
        return (long)bp;

    case 5:
    case 7:
        bp = make_bp(cmd, env, mode == 7 ? (long)name : 0L, 0, &tpa, &envr);
        if (!bp)
            return ENSMEM;
        mem_attach(curproc, tpa);
        mem_attach(curproc, envr);
        return (long)bp;

    case 104:
    case 106:
        nowait = 1;
        /* fall through */
    case 4:
    case 6: {
        short ti, ei;
        short share = (mode == 4 || mode == 104);
        bp = (struct basepage *)cmd;
        if (!bp)
            return EIMBA;
        tpa = region_of((ulong)bp, &ti);
        envr = bp->p_env ? region_of((ulong)bp->p_env, &ei) : NULL;
        if (!tpa)
            return EIMBA;
        c = spawn(bp, tpa, envr == tpa ? NULL : envr, share,
                  name ? name : curproc->name);
        if (!c)
            return ENSMEM;
        if (!share) {
            /* ownership moves to the child */
            mem_detach(curproc, tpa);
            if (envr && envr != tpa)
                mem_detach(curproc, envr);
        }
        c->state = S_STOP;
        make_ready(c);
        if (nowait)
            return c->pid;
        return wait_child(c);
    }

    case 200:
        if (curproc->tk->users > 1)     /* threads: what would they do in the new one? */
            return EACCDN;
        {
        struct tframe *tf = curproc->tf;
        struct proc *q;
        ulong usp;
        ushort sr;

        r = load_prg(name, cmd, env, &bp, &tpa, &envr);
        if (r < 0)
            return r;
        /* drop the old image (shared with a vfork parent: just unlink) */
        mem_release_all(curproc);
        mem_attach(curproc, tpa);
        mem_attach(curproc, envr);
        sr = spl7();
        for (q = proclist; q; q = q->gnext) {
            if (q->vfork_child == curproc) {
                q->vfork_child = NULL;
                wakeup(&q->vfork_child);
            }
        }
        curproc->vfork_parent = NULL;
        spl(sr);
        close_all_fds(curproc, 1);
        sig_newprog(curproc);
        curproc->sigdepth = 0;
        bp->p_parent = curproc->tk->base ? curproc->tk->base->p_parent : NULL;
        curproc->tk->base = bp;
        curproc->starting = ticks | 1;  /* shells: vfork + exec */
        loader = NULL;
        if (p_run)
            *p_run = bp;
        set_name(curproc, name);
        {
            struct tframe nt;
            start_frame(&nt, bp, &usp);
            sr = spl7();
            kmemcpy(tf, &nt, TF_SIZE_BYTES);
            if (cpu_level)
                tf->fmt = 0;
            if (curproc->wtf)           /* changed on purpose: tell the watch */
                frame_note(curproc, tf, 0x4b);
            spl(sr);
        }
        __asm__ volatile ("move.l %0,%%usp" :: "a"(usp));
        return 0;
    }

    default:
        return EINVFN;
    }
}

/* Used by main.c to start the ROM desktop when no INIT=/GEM= is set. */
struct proc *spawn_rom_gem(void)
{
    struct mregion *tpa, *envr;
    struct basepage *bp = make_bp(NULL, NULL, 0, 0, &tpa, &envr);
    struct proc *c;
    void **exec_os = (void **)0x4fe;

    if (!bp)
        return NULL;
    bp->p_tbase = *exec_os;
    c = spawn(bp, tpa, envr, 0, "GEM");
    if (c) {
        c->state = S_STOP;
        initproc = c;
    }
    return c;
}

struct proc *spawn_file(const char *path, const char *args);

/* Run the programs that come after us in the AUTO folder, as MiNT does: a
 * GDOS, for example, that wants to know that it is not alone.  Called by
 * process 0 before the AES starts, with the big lock.
 * In a folder of our own (SPRBOOT.PRG) there is an AUTO for SpriNT alone, and all
 * that is in it is run. */
void run_auto(void)
{
    char path[OWN_MAX + 24];
    char *name;
    struct {
        char reserved[21], attr;
        ushort time, date;
        long size;
        char name[14];
    } dta;
    long old = rom_dos("w", 0x2f), r;
    short us = own_root[0] != 0, skip, i, pid;

    path[0] = (char)('A' + boot_drive);
    path[1] = ':';
    path[2] = 0;
    if (us)
        kstrcpy(path, own_root);
    kstrcat(path, "\\AUTO\\");
    name = path + kstrlen(path);

    /* Fsfirst afresh each time: the programs search, too */
    for (skip = 0; skip < 100; skip++) {
        kstrcpy(name, "*.PRG");
        rom_dos("wl", 0x1a, &dta);
        r = rom_dos("wlw", 0x4e, path, 0x07);
        for (i = 0; r == 0 && i < skip; i++)
            r = rom_dos("w", 0x4f);
        rom_dos("wl", 0x1a, old);
        if (r != 0)
            break;
        if (!kstricmp(dta.name, "SPRINT.PRG")) {
            us = 1;
        } else if (us) {
            struct proc *c;

            kstrcpy(name, dta.name);
            c = spawn_file(path, NULL);
            if (!c) {
                kprintf("SpriNT: cannot run %s\r\n", path);
                continue;
            }
            kdebug(1, "running %s", path);
            pid = c->pid;
            make_ready(c);
            /* process 0 is not woken when a child ends */
            while ((c = pid2proc(pid)) != NULL && c->state != S_ZOMBIE)
                sleep_timeout(&boot_drive, 4);
            if (c)
                proc_free(c);
        }
    }
}

/* Used by main.c for INIT= / GEM=. */
struct proc *spawn_file(const char *path, const char *args)
{
    struct basepage *bp;
    struct mregion *tpa, *envr;
    struct proc *c;
    char cmd[128];
    long l = args ? kstrlen(args) : 0;

    if (l > 125)
        l = 125;
    kmemset(cmd, 0, sizeof(cmd));
    cmd[0] = (char)l;
    if (l)
        kmemcpy(cmd + 1, args, l);
    if (load_prg(path, cmd, NULL, &bp, &tpa, &envr) < 0)
        return NULL;
    c = spawn(bp, tpa, envr, 0, path);
    loader = NULL;
    if (c)
        c->state = S_STOP;
    return c;
}

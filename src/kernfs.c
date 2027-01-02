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
 * kernfs.c - U:\KERN, the text-file kernel information directory that
 * FreeMiNT added and that current mintlib tools (ps, top, uptime, free)
 * read.  Not part of MiNT 1.08, provided so those tools work.
 *
 *   U:\KERN\loadavg   "1min 5min 15min running/total lastpid"
 *   U:\KERN\uptime    "seconds-up seconds-idle"
 *   U:\KERN\meminfo   MemTotal / MemFree in kB
 *   U:\KERN\memmap    memory blocks of 16K or more and who owns them
 *   U:\KERN\sched     task switches and Pfork memory swapping totals
 *   U:\KERN\version   kernel name and version
 *   U:\KERN\<pid>\stat     Linux /proc/<pid>/stat layout, times in
 *                          200 Hz ticks
 *   U:\KERN\<pid>\status   "Name:", "State:", "Pid:" ... lines
 *   U:\KERN\<pid>\cmdline  program and arguments, NUL separated
 *   U:\KERN\<pid>\fd       what it has open (lsof): see fd_list() in file.c
 *
 * Files are generated when opened, so a reader sees one consistent
 * snapshot.
 */

#include "sprint.h"

void kvsprintf(char *o, const char *fmt, __builtin_va_list ap);
extern ulong idle_ticks;
extern short last_pid_used(void);

#define KBUF 512
#define MAPBUF 2048

static const char *topfiles[] = { "cpus", "loadavg", "meminfo", "memmap", "sched", "uptime", "version" };
static const char *pidfiles[] = { "cmdline", "fd", "stat", "status" };

static char state_letter(struct proc *p)
{
    if (p == curproc)
        return 'R';
    switch (p->state) {
    case S_RUN:
    case S_READY:  return 'R';
    case S_WAIT:   return 'S';
    case S_IOWAIT: return 'D';
    case S_ZOMBIE: return 'Z';
    case S_STOP:   return 'T';
    default:       return 'S';
    }
}

static long add(char *buf, long len, const char *fmt, ...)
{
    char tmp[200];
    long l;
    __builtin_va_list ap;

    __builtin_va_start(ap, fmt);
    kvsprintf(tmp, fmt, ap);
    __builtin_va_end(ap);
    l = kstrlen(tmp);
    if (len + l >= KBUF)
        l = KBUF - 1 - len;
    kmemcpy(buf + len, tmp, l);
    return len + l;
}

/* "123" -> 123, anything else -> -1 */
static short parse_pid(const char *s, const char **rest)
{
    short pid = 0;
    if (*s < '0' || *s > '9')
        return -1;
    while (*s >= '0' && *s <= '9')
        pid = pid * 10 + (*s++ - '0');
    if (*s && *s != '\\')
        return -1;
    *rest = *s ? s + 1 : s;
    return pid;
}

static long gen_pidfile(struct proc *p, const char *file, char *buf)
{
    long n = 0;

    if (!kstricmp(file, "stat")) {
        n = add(buf, n, "%d (%s) %c %d %d %d 0 -1 0 0 0 0 0 ",
                p->pid, p->name, state_letter(p), p->ppid, p->pgrp, p->pgrp);
        n = add(buf, n, "%lu %lu %lu %lu %d %d 1 0 ",
                p->usrtime, p->systime, p->chusr, p->chsys,
                20 - p->nice, p->nice);
        n = add(buf, n, "%lu %lu %lu\n",
                p->start_tick, p->tk->memused, (p->tk->memused + 4095) / 4096);
        return n;
    }
    if (!kstricmp(file, "status")) {
        n = add(buf, n, "Name:\t%s\nState:\t%c\nPid:\t%d\nPPid:\t%d\n",
                p->name, state_letter(p), p->pid, p->ppid);
        n = add(buf, n, "Uid:\t%d\t%d\nGid:\t%d\t%d\nVmSize:\t%ld kB\n",
                p->uid, p->euid, p->gid, p->egid, p->tk->memused / 1024);
        return n;
    }
    if (!kstricmp(file, "fd"))              /* (to read it: kernfs_open()) */
        return fd_list(p->pid, buf, KBUF);
    if (!kstricmp(file, "cmdline")) {
        const char *s = p->fname[0] ? p->fname : p->name;
        long l = kstrlen(s);
        kmemcpy(buf, s, l);
        n = l;
        buf[n++] = 0;
        if (p->tk->base) {
            short alen = (uchar)p->tk->base->p_cmdlin[0];
            short i;
            if (alen > 125)
                alen = 0;
            for (i = 1; i <= alen && n < KBUF - 2; i++) {
                char c = p->tk->base->p_cmdlin[i];
                if (c == ' ') {
                    if (n && buf[n - 1])
                        buf[n++] = 0;
                } else if (c && c != '\r' && c != '\n') {
                    buf[n++] = c;
                }
            }
            if (n && buf[n - 1])
                buf[n++] = 0;
        }
        return n;
    }
    return EFILNF;
}

static long gen_topfile(const char *file, char *buf)
{
    if (!kstricmp(file, "loadavg")) {
        struct proc *p;
        short running = 0, total = 0;
        for (p = proclist; p; p = p->gnext) {
            if (p->state == S_FREE || p->state == S_ZOMBIE)
                continue;
            total++;
            if (p->state == S_RUN || p->state == S_READY)
                running++;
        }
        extern ulong loadavg_fp[3];
        long n = 0;
        short i;
        for (i = 0; i < 3; i++) {
            ulong v = loadavg_fp[i];
            n = add(buf, n, "%lu.%02lu ", v >> 11, ((v & 2047) * 100) >> 11);
        }
        return add(buf, n, "%d/%d %d\n", running, total, last_pid_used());
    }
    if (!kstricmp(file, "cpus")) {      /* as in Linux' /proc/stat: user, system, idle */
        return add(buf, 0, "cpu0 %lu %lu %lu\n", cpu0_user, cpu0_sys, idle_ticks);
    }
    if (!kstricmp(file, "uptime"))
        return add(buf, 0, "%lu.%02lu %lu.%02lu\n",
                   ticks / HZ, (ticks % HZ) / 2, idle_ticks / HZ,
                   (idle_ticks % HZ) / 2);
    if (!kstricmp(file, "meminfo")) {
        extern long mem_total(void);
        long n = add(buf, 0, "MemTotal: %ld kB\n", (ulong)mem_total() / 1024);
        return add(buf, n, "MemFree:  %ld kB\n", (ulong)mem_total_free() / 1024);
    }
    if (!kstricmp(file, "sched")) {
        extern ulong nswitches, nswaps, swap_bytes, swap_ticks;
        long n = add(buf, 0, "switches: %lu\n", nswitches);
        n = add(buf, n, "swaps:    %lu\n", nswaps);
        n = add(buf, n, "swap_kb:  %lu\n", swap_bytes / 1024);
        return add(buf, n, "swap_ms:  %lu\n", TICKS2MS(swap_ticks));
    }
    if (!kstricmp(file, "memmap")) {
        extern long mem_map(char *buf, long max);
        return mem_map(buf, KBUF);
    }
    if (!kstricmp(file, "version"))
        return add(buf, 0, "%s %d.%d, MiNT %d.%02d compatible\n",
                   SPRINT_NAME, SPRINT_MAJOR, SPRINT_MINOR,
                   mint_version >> 8, mint_version & 0xff);
    return EFILNF;
}

/* rest = what follows "U:\KERN\"; fills buf, returns length or error;
 * returns 0 with *isdir set for directories */
static long kern_generate(const char *rest, char *buf, short *isdir)
{
    const char *file;
    short pid;
    struct proc *p;

    *isdir = 0;
    if (!*rest) {
        *isdir = 1;
        return 0;
    }
    pid = parse_pid(rest, &file);
    if (pid < 0)
        return gen_topfile(rest, buf);
    p = pid2proc(pid);
    if (!p)
        return EFILNF;
    if (!*file) {
        *isdir = 1;
        return 0;
    }
    return gen_pidfile(p, file, buf);
}

long kernfs_xattr(const char *rest, struct xattr *x)
{
    char buf[KBUF];
    short isdir;
    long n = kern_generate(rest, buf, &isdir);

    if (n < 0)
        return n;
    kmemset(x, 0, sizeof(*x));
    x->mode = isdir ? (S_IFDIR | 0555) : (S_IFREG | 0444);
    x->index = (long)kstrlen(rest) * 31 + rest[0];
    x->dev = 20;
    x->nlink = 1;
    x->size = n;
    x->blksize = KBUF;
    x->nblocks = 1;
    x->attr = isdir ? 0x11 : 0x01;
    return E_OK;
}

short kernfs_isdir(const char *rest)
{
    char buf[KBUF];
    short isdir;
    return kern_generate(rest, buf, &isdir) >= 0 && isdir;
}

/* directory listings: pid < 0 for U:\KERN itself */
short kernfs_entry(short pid, short *ip, char *name, uchar *attr, long *size)
{
    short i = *ip;
    struct proc *p;
    short k = 0;

    *size = 0;
    if (pid >= 0) {
        if (i >= 4 || !pid2proc(pid))
            return 0;
        kstrcpy(name, pidfiles[i]);
        *attr = 0x01;
        return 1;
    }
    if (i < 7) {
        kstrcpy(name, topfiles[i]);
        *attr = 0x01;
        return 1;
    }
    {
        /* the pid directories, in pid order (see procfs_entry) */
        extern struct proc *proc_at_or_after(short *cursor);
        short cur = i - 7;
        (void)k;
        p = proc_at_or_after(&cur);
        if (!p)
            return 0;
        ksprintf(name, "%d", p->pid);
        *attr = 0x10;
        *ip = 7 + cur;
        return 1;
    }
}

/* ---------- open files: a snapshot in kernel memory ---------- */

struct kfile {
    long len;
    char data[KBUF];
};

static long kf_read(struct fdesc *f, char *buf, long n)
{
    struct kfile *k = f->data;
    if (f->pos >= k->len)
        return 0;
    if (n > k->len - f->pos)
        n = k->len - f->pos;
    kmemcpy(buf, k->data + f->pos, n);
    f->pos += n;
    return n;
}

static long kf_write(struct fdesc *f, const char *buf, long n)
{
    (void)f; (void)buf; (void)n;
    return EACCDN;
}

static long kf_lseek(struct fdesc *f, long where, short how)
{
    struct kfile *k = f->data;
    long np = how == 0 ? where : how == 1 ? f->pos + where : k->len + where;
    if (np < 0)
        return ERANGE;
    f->pos = np;
    return np;
}

static long kf_ioctl(struct fdesc *f, short cmd, void *arg)
{
    struct kfile *k = f->data;
    if (cmd == FIONREAD) {
        *(long *)arg = k->len > f->pos ? k->len - f->pos : 0;
        return E_OK;
    }
    return EINVFN;
}

static long kf_close(struct fdesc *f, short pid)
{
    (void)pid;
    kfree(f->data);
    return E_OK;
}

static long kf_select(struct fdesc *f, short mode)
{
    (void)f; (void)mode;
    return 1;
}

static struct devops kernfs_ops = {
    "kernfs", kf_read, kf_write, kf_lseek, kf_ioctl, kf_close, kf_select,
    NULL, 0
};

long kernfs_open(const char *rest, short mode, struct fdesc **out)
{
    struct kfile *k;
    struct fdesc *f;
    short isdir;
    long n;

    if ((mode & O_ACCMODE) != O_RDONLY)
        return EACCDN;
    {
        extern long mem_map(char *buf, long max);
        short map = !kstricmp(rest, "memmap");  /* longer than the others */
        const char *file = "";
        short pid = parse_pid(rest, &file);
        long max = map ? MAPBUF : KBUF;

        if (pid >= 0 && pid2proc(pid) && !kstricmp(file, "fd"))
            max = fd_list(pid, NULL, 0);
        else
            pid = -1;
        k = kmalloc(sizeof(*k) - KBUF + max);
        if (!k)
            return ENSMEM;
        isdir = 0;
        n = map ? mem_map(k->data, MAPBUF) : pid >= 0 ? fd_list(pid, k->data, max) :
            kern_generate(rest, k->data, &isdir);
    }
    if (n < 0 || isdir) {
        kfree(k);
        return n < 0 ? n : EACCDN;
    }
    k->len = n;
    f = fdesc_new(&kernfs_ops, O_RDONLY);
    if (!f) {
        kfree(k);
        return ENSMEM;
    }
    f->data = k;
    f->drv = 20;
    *out = f;
    return E_OK;
}

static void plist_fill(struct plist *l, struct proc *t, struct proc *p)
{
    short i;

    kmemset(l, 0, sizeof(*l));
    l->pid = t->pid;
    l->tgid = p->pid;
    l->ppid = p->ppid;
    l->state = state_letter(t);
    l->cpu = t == curproc ? 0 : -1;
    l->user = t->usrtime;
    l->sys = t->systime;
    l->nice = t->nice;
    l->mem = t == p && t->state != S_ZOMBIE ? t->tk->memused : 0;
    for (i = 0; i < 15 && t->name[i]; i++)
        l->name[i] = t->name[i];
}

/*
 * 0x1fe, for meters that look 20 times a second.  what 0: three longs for each
 * processor: ticks in programs, in the kernel, idle.  what 1: a struct plist for each
 * process and thread, a thread after its process.  Returns how many there are, at most
 * 'max' of them in buf.
 */
long spr_list(short what, void *buf, short max)
{
    struct proc *p, *t;
    struct plist *l = buf;
    ulong *o = buf;
    short n = 0;

    if (what == 0) {
        if (max > 0) {
            o[0] = cpu0_user;
            o[1] = cpu0_sys;
            o[2] = idle_ticks;
        }
        return 1;
    }
    if (what != 1)
        return EINVFN;
    for (p = proclist; p; p = p->gnext) {
        if (p->leader)
            continue;
        if (n++ < max)
            plist_fill(l++, p, p);
        if (p->tk->users < 2)
            continue;
        for (t = proclist; t; t = t->gnext)
            if (t->leader == p && n++ < max)
                plist_fill(l++, t, p);
    }
    return n;
}

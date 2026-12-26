/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Frank C. Bullen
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
 * dos.c - GEMDOS (trap #1) dispatcher: TOS functions 0x00-0x57 and the
 * MiNT extensions 0xff-0x13c and 0x160-0x16e.
 *
 * Each table entry gives the handler, the argument layout ('w' signed
 * word, 'u' unsigned word, 'l' long) and whether the call needs the big
 * kernel lock (L) or is safe to run concurrently (S).  Most file calls
 * are S here because file.c takes the lock itself, only around the parts
 * that reach the ROM.
 */

#include "sprint.h"

#define S 0
#define L 1
#define P 2      /* may be preempted inside the kernel (PREEMPT_KERNEL) */

typedef long (*sysfn)(long, long, long, long, long, long);

struct sysent {
    sysfn fn;
    const char *args;
    short flags;
};

#define E(f, a, fl) { (sysfn)(f), a, fl }
#define NONE { NULL, "", S }

short super_req;
ulong super_sp;

/* ---------- character I/O on the standard handles ---------- */

static struct fdesc *stdfd(short h)
{
    return getfd(curproc, h);
}

static short is_con(struct fdesc *f)
{
    return f && f->ops == &con_ops && (long)f->data == 2;
}

static long rawin(short h)
{
    struct fdesc *f = stdfd(h);
    uchar c;
    long r;

    if (!f)
        return EIHNDL;
    if (f->ops == &con_ops)
        return con_getc((short)(long)f->data);
    r = f_read(h, 1, (char *)&c);
    if (r <= 0)
        return r < 0 ? r : 0x1a;          /* ^Z at end of file */
    return c;
}

static long c_conin(void)
{
    long c = rawin(0);
    if (c >= 0) {
        char ch = (char)c;
        f_write(1, 1, &ch);
    }
    return c;
}

static long c_conout(short c)
{
    char ch = (char)c;
    f_write(1, 1, &ch);
    return E_OK;
}

static long c_auxin(void)       { return rawin(-2); }
static long c_auxout(short c)   { char ch = (char)c; f_write(-2, 1, &ch); return E_OK; }
static long c_prnout(short c)   { char ch = (char)c; return f_write(-3, 1, &ch) == 1 ? -1L : 0; }
static long c_rawcin(void)      { return rawin(0); }
static long c_necin(void)       { return rawin(0); }

static long c_rawio(short c)
{
    if ((c & 0xff) == 0xff)
        return f_instat(0) > 0 ? rawin(0) : 0;
    return c_conout(c);
}

static long c_conws(const char *s)
{
    return f_write(1, kstrlen(s), s);
}

static long c_conrs(uchar *buf)
{
    short max = buf[0], n = 0;
    struct fdesc *f = stdfd(0);

    if (is_con(f)) {
        char line[260];
        long r = con_read(2, line, max + 2 < 258 ? max + 2 : 258, 1);
        if (r < 0)
            return r;
        while (r > 0 && (line[r - 1] == '\n' || line[r - 1] == '\r'))
            r--;
        if (r > max)
            r = max;
        kmemcpy(buf + 2, line, r);
        buf[1] = (uchar)r;
        return E_OK;
    }
    /* redirected input: line editing with echo to handle 1 */
    for (;;) {
        long c = rawin(0);
        char ch;
        if (c < 0)
            return c;
        ch = (char)c;
        if (ch == '\r' || ch == '\n' || ch == 0x1a) {
            f_write(1, 2, "\r\n");
            break;
        }
        if (ch == 8 || ch == 127) {
            if (n > 0) {
                n--;
                f_write(1, 3, "\b \b");
            }
            continue;
        }
        if (ch == 3) {
            post_sig(curproc, SIGINT);
            break;
        }
        if (n < max) {
            buf[2 + n++] = (uchar)ch;
            f_write(1, 1, &ch);
        }
    }
    buf[1] = (uchar)n;
    return E_OK;
}

static long c_conis(void)  { return f_instat(0) > 0 ? -1L : 0; }
static long c_conos(void)  { return f_outstat(1) > 0 ? -1L : 0; }
static long c_prnos(void)  { return f_outstat(-3) > 0 ? -1L : 0; }
static long c_auxis(void)  { return f_instat(-2) > 0 ? -1L : 0; }
static long c_auxos(void)  { return f_outstat(-2) > 0 ? -1L : 0; }

/* ---------- time, version: the ROM, and clock.c ---------- */

static long t_getdate(void)        { return rom_dos("w", 0x2a); }
static long t_setdate(ushort d)    { return clock_setdate(d); }
static long t_gettime(void)        { return rom_dos("w", 0x2c); }
static long t_settime(ushort t)    { return clock_settime(t); }
static long s_version(void)        { return rom_dos("w", 0x30); }

/* ---------- Super ---------- */

/* A stack that a program names: it may be anything, and we put a frame there.  Then
 * the fault would be ours, with the machine in the middle of a change. */
static short good_stack(ulong sp)
{
    return !(sp & 1) && (sp - (ulong)curproc->kstack - 16 < KSTACK_SIZE
                         || mem_inuse(sp - 16));
}

/* for entry.S, which does Super() itself: 'stack' or a better one */
long super_stack(ulong stack, long leaves)
{
    ulong usp;

    if (curproc && good_stack(stack))
        return stack;
    if (leaves)
        return curproc && curproc->oldssp ? curproc->oldssp : (long)curproc->kstack + KSTACK_SIZE;
    __asm__ volatile ("move.l %%usp,%0" : "=a"(usp));
    return usp;
}

static long s_uper(long stack)
{
    struct tframe *tf = curproc->tf;
    ulong usp;

    if (stack == 1L)
        return (tf->sr & SR_SUPER) ? -1L : 0;
    if (!(tf->sr & SR_SUPER)) {
        __asm__ volatile ("move.l %%usp,%0" : "=a"(usp));
        curproc->superreq = 1;
        curproc->supersp = stack && good_stack((ulong)stack) ? (ulong)stack : usp;
        /* the old supervisor stack: just above this trap's frame */
        return curproc->oldssp = (long)tf + TF_SIZE_BYTES + (cpu_level ? 2 : 0);
    }
    curproc->superreq = 2;
    curproc->supersp = good_stack((ulong)stack) ? (ulong)stack : curproc->oldssp ? (ulong)curproc->oldssp
                       : (ulong)curproc->kstack + KSTACK_SIZE;
    return 0;
}

/* ---------- small adapters ---------- */

/* Srealloc: the ROM owns the Falcon's screen memory (see grab_rom) */
static long s_realloc(long len)
{
    return rom_dos("wl", 0x15, len);
}

static long m_shrink3(short zero, long block, long len)
{
    (void)zero;
    return m_shrink((ulong)block, len);
}


static long p_termres2(long keep, short code) { return p_termres(keep, code); }

/* ---------- tables ---------- */

static const struct sysent dos1[0x5d] = {
    /* 0x00 */ E(p_term0, "", S),
    /* 0x01 */ E(c_conin, "", S),
    /* 0x02 */ E(c_conout, "w", S),
    /* 0x03 */ E(c_auxin, "", S),
    /* 0x04 */ E(c_auxout, "w", S),
    /* 0x05 */ E(c_prnout, "w", S),
    /* 0x06 */ E(c_rawio, "w", S),
    /* 0x07 */ E(c_rawcin, "", S),
    /* 0x08 */ E(c_necin, "", S),
    /* 0x09 */ E(c_conws, "l", S),
    /* 0x0a */ E(c_conrs, "l", S),
    /* 0x0b */ E(c_conis, "", S),
    /* 0x0c */ NONE, /* 0x0d */ NONE,
    /* 0x0e */ E(d_setdrv, "w", S),
    /* 0x0f */ NONE,
    /* 0x10 */ E(c_conos, "", S),
    /* 0x11 */ E(c_prnos, "", S),
    /* 0x12 */ E(c_auxis, "", S),
    /* 0x13 */ E(c_auxos, "", S),
    /* 0x14 */ E(m_addalt, "ll", S),
    /* 0x15 */ E(s_realloc, "l", L), /* 0x16 */ NONE, /* 0x17 */ NONE, /* 0x18 */ NONE,
    /* 0x19 */ E(d_getdrv, "", S),
    /* 0x1a */ E(f_setdta, "l", S),
    /* 0x1b */ NONE, /* 0x1c */ NONE, /* 0x1d */ NONE, /* 0x1e */ NONE,
    /* 0x1f */ NONE,
    /* 0x20 */ E(s_uper, "l", S),
    /* 0x21 */ NONE, /* 0x22 */ NONE, /* 0x23 */ NONE, /* 0x24 */ NONE,
    /* 0x25 */ NONE, /* 0x26 */ NONE, /* 0x27 */ NONE, /* 0x28 */ NONE,
    /* 0x29 */ NONE,
    /* 0x2a */ E(t_getdate, "", L),
    /* 0x2b */ E(t_setdate, "u", L),
    /* 0x2c */ E(t_gettime, "", L),
    /* 0x2d */ E(t_settime, "u", L),
    /* 0x2e */ NONE,
    /* 0x2f */ E(f_getdta, "", S),
    /* 0x30 */ E(s_version, "", L),
    /* 0x31 */ E(p_termres2, "lw", S),
    /* 0x32 */ NONE, /* 0x33 */ NONE, /* 0x34 */ NONE, /* 0x35 */ NONE,
    /* 0x36 */ E(d_free, "lw", S),
    /* 0x37 */ NONE, /* 0x38 */ NONE,
    /* 0x39 */ E(d_create, "l", S),
    /* 0x3a */ E(d_delete, "l", S),
    /* 0x3b */ E(d_setpath, "l", S),
    /* 0x3c */ E(f_create, "lw", S),
    /* 0x3d */ E(f_open, "lw", S),
    /* 0x3e */ E(f_close, "w", S),
    /* 0x3f */ E(f_read, "wll", S | P),
    /* 0x40 */ E(f_write, "wll", S | P),
    /* 0x41 */ E(f_delete, "l", S),
    /* 0x42 */ E(f_seek, "lww", S),
    /* 0x43 */ E(f_attrib, "lww", S),
    /* 0x44 */ E(m_xalloc, "lw", S),
    /* 0x45 */ E(f_dup, "w", S),
    /* 0x46 */ E(f_force, "ww", S),
    /* 0x47 */ E(d_getpath, "lw", S),
    /* 0x48 */ E(m_malloc, "l", S),
    /* 0x49 */ E(m_free, "l", S),
    /* 0x4a */ E(m_shrink3, "wll", S),
    /* 0x4b */ E(p_exec, "wlll", L | P),
    /* 0x4c */ E(p_term, "w", S),
    /* 0x4d */ NONE,
    /* 0x4e */ E(f_sfirst, "lw", S),
    /* 0x4f */ E(f_snext, "", S),
    /* 0x50 */ NONE, /* 0x51 */ NONE, /* 0x52 */ NONE, /* 0x53 */ NONE,
    /* 0x54 */ NONE, /* 0x55 */ NONE,
    /* 0x56 */ E(f_rename, "wll", S),
    /* 0x57 */ E(f_datime, "lww", S),
    /* 0x58 */ NONE, /* 0x59 */ NONE, /* 0x5a */ NONE, /* 0x5b */ NONE,
    /* 0x5c */ E(f_lock, "wwll", S),
};

static const struct sysent dos2[0x13d - 0xff] = {
    /* 0xff  */ E(s_yield, "", S),
    /* 0x100 */ E(f_pipe, "l", S),
    /* 0x101 */ NONE, /* 0x102 */ NONE, /* 0x103 */ NONE,
    /* 0x104 */ E(f_cntl, "wlw", S),
    /* 0x105 */ E(f_instat, "w", S),
    /* 0x106 */ E(f_outstat, "w", S),
    /* 0x107 */ E(f_getchar, "ww", S),
    /* 0x108 */ E(f_putchar, "wlw", S),
    /* 0x109 */ E(p_wait, "", S),
    /* 0x10a */ E(p_nice, "w", S),
    /* 0x10b */ E(p_getpid, "", S),
    /* 0x10c */ E(p_getppid, "", S),
    /* 0x10d */ E(p_getpgrp, "", S),
    /* 0x10e */ E(p_setpgrp, "ww", S),
    /* 0x10f */ E(p_getuid, "", S),
    /* 0x110 */ E(p_setuid, "w", S),
    /* 0x111 */ E(p_kill, "ww", S),
    /* 0x112 */ E(p_signal, "wl", S),
    /* 0x113 */ E(p_vfork, "", L),
    /* 0x114 */ E(p_getgid, "", S),
    /* 0x115 */ E(p_setgid, "w", S),
    /* 0x116 */ E(p_sigblock, "l", S),
    /* 0x117 */ E(p_sigsetmask, "l", S),
    /* 0x118 */ E(p_usrval, "l", S),
    /* 0x119 */ E(p_domain, "w", S),
    /* 0x11a */ E(p_sigreturn, "", S),
    /* 0x11b */ E(p_fork, "", L),
    /* 0x11c */ E(p_wait3, "wl", S),
    /* 0x11d */ E(f_select, "ulll", S | P),
    /* 0x11e */ E(p_rusage, "l", S),
    /* 0x11f */ E(p_setlimit, "wl", S),
    /* 0x120 */ E(t_alarm, "l", S),
    /* 0x121 */ E(p_pause, "", S),
    /* 0x122 */ E(s_ysconf, "w", S),
    /* 0x123 */ E(p_sigpending, "", S),
    /* 0x124 */ E(d_pathconf, "lw", S),
    /* 0x125 */ E(p_msg, "wll", S),
    /* 0x126 */ E(f_midipipe, "www", S),
    /* 0x127 */ E(p_renice, "ww", S),
    /* 0x128 */ E(d_opendir, "lw", S),
    /* 0x129 */ E(d_readdir, "wll", S),
    /* 0x12a */ E(d_rewind, "l", S),
    /* 0x12b */ E(d_closedir, "l", S),
    /* 0x12c */ E(f_xattr, "wll", S),
    /* 0x12d */ E(f_link, "ll", S),
    /* 0x12e */ E(f_symlink, "ll", S),
    /* 0x12f */ E(f_readlink, "wll", S),
    /* 0x130 */ E(d_cntl, "wll", S),
    /* 0x131 */ E(f_chown, "lww", S),
    /* 0x132 */ E(f_chmod, "lw", S),
    /* 0x133 */ E(p_umask, "w", S),
    /* 0x134 */ E(p_semaphore, "wll", S),
    /* 0x135 */ E(d_lock, "ww", S),
    /* 0x136 */ E(p_sigpause, "l", S),
    /* 0x137 */ E(p_sigaction, "wll", S),
    /* 0x138 */ E(p_geteuid, "", S),
    /* 0x139 */ E(p_getegid, "", S),
    /* 0x13a */ E(p_waitpid, "wwl", S),
    /* 0x13b */ E(d_getcwd, "lww", S),
    /* 0x13c */ E(s_alert, "l", S),
};

static const struct sysent dos4[0x152 - 0x150] = {
    /* 0x150 */ NONE,
    /* 0x151 */ E(s_hutdown, "l", S),
};

/* sockets: net.c */
static const struct sysent dos3[0x16f - 0x160] = {
    /* 0x160 */ E(f_socket, "lll", S),
    /* 0x161 */ E(f_socketpair, "llll", S),
    /* 0x162 */ E(f_accept, "wll", S),
    /* 0x163 */ E(f_connect, "wll", S),
    /* 0x164 */ E(f_bind, "wll", S),
    /* 0x165 */ E(f_listen, "wl", S),
    /* 0x166 */ E(f_recvmsg, "wll", S),
    /* 0x167 */ E(f_sendmsg, "wll", S),
    /* 0x168 */ E(f_recvfrom, "wlllll", S),
    /* 0x169 */ E(f_sendto, "wlllll", S),
    /* 0x16a */ E(f_setsockopt, "wllll", S),
    /* 0x16b */ E(f_getsockopt, "wllll", S),
    /* 0x16c */ E(f_getpeername, "wll", S),
    /* 0x16d */ E(f_getsockname, "wll", S),
    /* 0x16e */ E(f_shutdown, "wl", S),
};

static const struct sysent dos_spr[15] = {
    /* 0x1f0 */ E(spr_sleep, "llwu", S),
    /* 0x1f1 */ E(spr_wake, "l", S),
    /* 0x1f2 */ NONE,
    /* 0x1f3 */ E(spr_resched, "", S),
    /* 0x1f4 */ E(spr_vscreen, "wl", S),
    /* 0x1f5 */ E(mem_total_free, "", S),       /* all of it, not the largest piece */
    /* 0x1f6 */ E(spr_setting, "ww", S),
    /* 0x1f7 */ E(spr_joystick, "", S),
    /* 0x1f8 */ E(spr_thread, "lllll", 0),
    /* 0x1f9 */ E(spr_thread_exit, "l", 0),
    /* 0x1fa */ E(spr_thread_join, "wll", 0),
    /* 0x1fb */ E(spr_thread_self, "", S),
    /* 0x1fc */ E(spr_wait, "lll", S),
    /* 0x1fd */ E(spr_wakeup, "ll", S),
    /* 0x1fe */ E(spr_list, "wlw", S),
};

/* Decode the caller's arguments according to the layout string. */
static void decode(const char *fmt, ushort *a, long *out)
{
    short i = 0;
    while (*fmt && i < 6) {
        switch (*fmt++) {
        case 'l':
            out[i++] = ((long)a[0] << 16) | a[1];
            a += 2;
            break;
        case 'u':
            out[i++] = (long)a[0];
            a++;
            break;
        default:
            out[i++] = (long)(short)a[0];
            a++;
            break;
        }
    }
    while (i < 6)
        out[i++] = 0;
}

long sys_call(const struct sysent *e, struct tframe *tf, ushort *args)
{
    struct proc *p = curproc;
    struct tframe *otf = p->tf;
    ushort *oargs = p->uargs;
    short okp = p->kpreempt;
    long a[6], r;

    p->tf = tf;
    p->uargs = args;
    decode(e->args, args, a);
    /* Only calls audited for it may be preempted inside the kernel:
     * Fread/Fwrite (pipes, terminals; ROM files are protected by
     * in_rom, drivers by xcall), Fselect and Pexec (which holds the big
     * lock while it loads, so only lock-free calls overtake it). */
    p->kpreempt = (e->flags & P) ? 1 : 0;
    if (e->flags & L)
        klock();
    r = e->fn(a[0], a[1], a[2], a[3], a[4], a[5]);
    if (e->flags & L)
        kunlock();
    p->kpreempt = okp;
    p->tf = otf;
    p->uargs = oargs;
    return r;
}

/* DEBUG_LEVEL=4: log each call as it starts, so a call that blocks
 * (and never returns) still shows up as the last line of the trace. */
static void trace_entry(short pid, ushort fn, ushort *a)
{
    const char *name = NULL;
    switch (fn) {
    case 0x3c: case 0x3d: case 0x4e: case 0x41: case 0x39: case 0x3a:
    case 0x3b: case 0x43: case 0x128:
        name = (const char *)(((ulong)a[0] << 16) | a[1]);
        break;
    case 0x4b:
        if (a[0] == 0 || a[0] == 3 || a[0] == 100 || a[0] == 200)
            name = (const char *)(((ulong)a[1] << 16) | a[2]);
        break;
    case 0x12c:
        name = (const char *)(((ulong)a[1] << 16) | a[2]);
        break;
    }
    if (name && (fn == 0x3c || fn == 0x3d || fn == 0x4e))
        kdebug(4, "%d: GEMDOS 0x%x \"%s\" mode/attr %x ...", pid, fn, name, a[2]);
    else if (name)
        kdebug(4, "%d: GEMDOS 0x%x \"%s\" ...", pid, fn, name);
    else
        kdebug(4, "%d: GEMDOS 0x%x (%x %x %x %x) ...", pid, fn, a[0], a[1], a[2], a[3]);
}

long dos_dispatch(struct tframe *tf, ushort *args)
{
    ushort fn = args[0];
    const struct sysent *e = NULL;

    if (debug_level >= 3)
        frame_note(curproc, tf, fn);

    if (fn < 0x5d)
        e = &dos1[fn];
    else if (fn >= 0xff && fn < 0x13d)
        e = &dos2[fn - 0xff];
    else if (fn >= 0x150 && fn < 0x152)
        e = &dos4[fn - 0x150];
    else if (fn >= 0x160 && fn < 0x16f)
        e = &dos3[fn - 0x160];
    else if (fn >= SPR_SLEEP && fn < SPR_SLEEP + (short)(sizeof(dos_spr) / sizeof(dos_spr[0])))
        e = &dos_spr[fn - SPR_SLEEP];

    if ((!e || !e->fn) && fn >= 0x58 && debug_level < 3)
        kdebug(2, "%d (%s): GEMDOS 0x%x not implemented", curproc->pid,
               curproc->name, fn);

    if (!e || !e->fn) {
        long r;
        if (fn >= 0x58) {
            if (debug_level >= 3)
                kdebug(3, "%d: GEMDOS 0x%x not implemented", curproc->pid, fn);
            return EINVFN;
        }
        /* some ROM-specific TOS call we don't know: let the ROM do it */
        klock();
        r = rom_pass(1, args);
        kunlock();
        return r;
    }
    if (debug_level >= 3) {
        short pid = curproc->pid;
        long r;
        if (fn == 0x00 || fn == 0x4c || fn == 0x31)   /* no return */
            kdebug(3, "%d: GEMDOS 0x%x (exit)", pid, fn);
        else if (debug_level >= 4)
            trace_entry(pid, fn, args + 1);
        else if (fn == 0x4b && (args[1] == 0 || args[1] == 100 || args[1] == 200 || args[1] == 3))
            kdebug(3, "%d: Pexec(%d, %s)", pid, (short)args[1],
                   (const char *)(((ulong)args[2] << 16) | args[3]));
        r = sys_call(e, tf, args + 1);
        kdebug(3, "%d: GEMDOS 0x%x -> %ld", pid, fn, r);
        return r;
    }
    return sys_call(e, tf, args + 1);
}

/* Super() is acted on by kreturn right before the rte; kernel_exit
 * calls this last so a reschedule cannot get in between. */
void super_commit(void)
{
    if (curproc && curproc->superreq) {
        super_req = curproc->superreq;
        super_sp = curproc->supersp;
        curproc->superreq = 0;
    }
}

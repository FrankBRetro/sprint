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
 * cnf.c - MINT.CNF.
 *
 * Looked for on the boot drive, first match wins:
 *   \SPRINT\SPRINT.CNF  \MULTITOS\MINT.CNF  \MINT\MINT.CNF  \MINT.CNF
 *
 * Understood (keywords are case insensitive, '#' starts a comment):
 *   INIT=path [args]      program to start as process 1
 *   GEM=path [args]       the AES to start (XGEM) if no INIT=
 *   setenv NAME value     environment for everything started at boot
 *   cd path               current directory of the kernel
 *   echo text             print a line
 *   exec path [args]      run a program and wait   (also: run)
 *   ren old new           rename a file
 *   CON=file  PRN=file    redirect the console / printer handles
 *   SLICES=n              time slice in 5 ms ticks (default 2)
 *   MAXMEM=kb             default memory limit per process
 *   OLDMEM=kb             the same for programs that do not ask for fast RAM, on
 *                         machines that have some (default 6144; 0: no limit)
 *   DEBUG_LEVEL=n  DEBUG_DEVNO=n
 *   DEBUG_FILE=path       write debug lines to a file instead of the screen
 *   MINT_VERSION=0x0108   version put in the MiNT cookie
 *   PREEMPT_KERNEL=YES|NO kernel preemption (re-entrancy) on or off
 * Recognised but not acted on until phase 2/3, with a note:
 *   sln, alias, PSEUDODRIVES, BIOSBUF, HARDSCROLL, MEMPROT, SECURELEVEL
 */

#include "sprint.h"

char *init_prog, *gem_prog;
char *init_args, *gem_args;
long maxmem_default;
long oldmem = 6144L * 1024;     /* 0: no limit */
extern short debug_devno, debug_fh;

static char *envbuf;
static long envlen, envcap;

void env_set(const char *name, const char *value)
{
    long nl = kstrlen(name), need;
    char *p, *q;

    if (!envbuf) {
        /* start from the environment TOS gave us */
        const char *e = kbase->p_env;
        long l = 0;
        if (e)
            while (e[l] || e[l + 1])
                l++;
        envcap = l + 2048;
        envbuf = kcalloc(envcap);
        if (!envbuf)
            return;
        if (e && l)
            kmemcpy(envbuf, e, l + 1);
        envlen = e && l ? l + 1 : 0;   /* bytes up to and incl. last NUL */
    }
    /* remove an existing NAME= */
    p = envbuf;
    while (p < envbuf + envlen && *p) {
        long l = kstrlen(p) + 1;
        if (!kstrnicmp(p, name, nl) && p[nl] == '=') {
            kmemcpy(p, p + l, envbuf + envlen - (p + l));
            envlen -= l;
            continue;
        }
        p += l;
    }
    need = nl + 1 + kstrlen(value) + 1;
    if (envlen + need + 1 > envcap)
        return;
    q = envbuf + envlen;
    kstrcpy(q, name);
    kstrcat(q, "=");
    kstrcat(q, value);
    envlen += need;
    envbuf[envlen] = 0;
    kbase->p_env = envbuf;
}

static char *skipws(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

static char *word(char **sp)
{
    char *s = skipws(*sp), *w = s;
    while (*s && *s != ' ' && *s != '\t')
        s++;
    if (*s)
        *s++ = 0;
    *sp = skipws(s);
    return w;
}

static short yes(const char *v)
{
    return !kstricmp(v, "YES") || !kstricmp(v, "ON") || !kstricmp(v, "1") ||
           !kstricmp(v, "TRUE");
}

static void redirect(short h, const char *file)
{
    long fh = f_open(file, O_RDWR);
    if (fh < 0)
        fh = f_create(file, 0);
    if (fh < 0) {
        kprintf("MINT.CNF: cannot open %s\n", file);
        return;
    }
    f_force(h, (short)fh);
    if (h == -1)
        f_force(1, (short)fh);
    f_close((short)fh);
}

static void run(char *rest)
{
    char *prog = word(&rest);
    char cmd[128];
    long l = kstrlen(rest), r;

    if (l > 125)
        l = 125;
    kmemset(cmd, 0, sizeof(cmd));
    cmd[0] = (char)l;
    kmemcpy(cmd + 1, rest, l);
    klock();
    r = p_exec(0, prog, cmd, NULL);
    kunlock();
    if (r < 0)
        kprintf("MINT.CNF: exec %s failed (%ld)\n", prog, r);
}

static void var(char *name, char *val)
{
    char *v = skipws(val);

    if (!kstricmp(name, "INIT") || !kstricmp(name, "GEM")) {
        char *path = word(&v);
        if (!kstricmp(name, "INIT")) {
            init_prog = kstrdup(path);
            init_args = kstrdup(v);
        } else {
            gem_prog = kstrdup(path);
            gem_args = kstrdup(v);
        }
    } else if (!kstricmp(name, "SLICES")) {
        long n = katol(v);
        if (n >= 1 && n <= 50)
            slices_base = (short)n;
    } else if (!kstricmp(name, "MAXMEM")) {
        maxmem_default = katol(v) * 1024L;
    } else if (!kstricmp(name, "OLDMEM")) {
        oldmem = katol(v) * 1024L;
    } else if (!kstricmp(name, "DEBUG_LEVEL")) {
        debug_level = (short)katol(v);
    } else if (!kstricmp(name, "DEBUG_FILE")) {
        char abs[PATH_MAX];
        long fh;
        if (make_abs(v, abs) >= 0) {
            klock();
            fh = rom_dos("wlw", 0x3c, abs, 0);
            kunlock();
            if (fh >= 0)
                debug_fh = (short)fh;
            else
                kprintf("MINT.CNF: cannot create %s\r\n", abs);
        }
    } else if (!kstricmp(name, "DEBUG_DEVNO")) {
        debug_devno = (short)katol(v);
    } else if (!kstricmp(name, "MINT_VERSION")) {
        mint_version = (ushort)katol(v);
        cookie_set(0x4D694E54UL, mint_version);
    } else if (!kstricmp(name, "PREEMPT_KERNEL")) {
        kernel_preempt = yes(v);
    } else if (!kstricmp(name, "CON")) {
        redirect(-1, v);
    } else if (!kstricmp(name, "PRN")) {
        redirect(-3, v);
    } else if (!kstricmp(name, "PSEUDODRIVES") || !kstricmp(name, "BIOSBUF") ||
               !kstricmp(name, "HARDSCROLL") || !kstricmp(name, "MEMPROT") ||
               !kstricmp(name, "SECURELEVEL")) {
        kdebug(1, "MINT.CNF: %s= noted, takes effect in a later phase", name);
    } else {
        kprintf("MINT.CNF: unknown variable %s\n", name);
    }
}

static void line(char *s)
{
    char *eq, *cmd;

    s = skipws(s);
    if (!*s || *s == '#')
        return;
    eq = kstrchr(s, '=');
    if (eq && (!kstrchr(s, ' ') || kstrchr(s, ' ') > eq)) {
        *eq = 0;
        var(s, eq + 1);
        return;
    }
    cmd = word(&s);
    if (!kstricmp(cmd, "setenv")) {
        char *n = word(&s);
        env_set(n, s);
    } else if (!kstricmp(cmd, "echo")) {
        kprintf("%s\n", s);
    } else if (!kstricmp(cmd, "cd")) {
        if (d_setpath(s) < 0)
            kprintf("MINT.CNF: cd %s failed\n", s);
        else if (s[0] && s[1] == ':')
            curproc->tk->curdrv = ktoupper(s[0]) - 'A';
    } else if (!kstricmp(cmd, "exec") || !kstricmp(cmd, "run")) {
        run(s);
    } else if (!kstricmp(cmd, "ren")) {
        char *a = word(&s);
        if (f_rename(0, a, s) < 0)
            kprintf("MINT.CNF: ren %s %s failed\n", a, s);
    } else if (!kstricmp(cmd, "sln")) {
        /* sln C:\BIN U:\BIN : a link in the root of U: */
        char *a = word(&s);
        if (ulink_make(a, s) < 0)
            kprintf("MINT.CNF: sln %s %s failed\n", a, s);
    } else if (!kstricmp(cmd, "alias")) {
        /* alias E: U:\PIPE : drive E: stands for that path */
        char *a = word(&s);
        if (!a[0] || a[1] != ':' || drive_alias(ktoupper(a[0]) - 'A', s) < 0)
            kprintf("MINT.CNF: alias %s %s failed\n", a, s);
    } else if (!kstricmp(cmd, "include")) {
        kprintf("MINT.CNF: include not supported\n");
    } else {
        kprintf("MINT.CNF: unknown command %s\n", cmd);
    }
}

/* where the configuration file was found: .XFS/.XDD load from here */
char cnf_dir[PATH_MAX];

void read_config(void)
{
    static const char *names[] = {
        "\\SPRINT\\SPRINT.CNF", "\\MULTITOS\\MINT.CNF",
        "\\MINT\\MINT.CNF", "\\MINT.CNF", NULL
    };
    char path[PATH_MAX];
    short i;
    long fh = -1, len;
    char *buf, *p;

    for (i = 0; names[i] && (!own_root[0] || !i); i++) {
        path[0] = (char)('A' + boot_drive);
        path[1] = ':';
        path[2] = 0;
        if (own_root[0])
            kstrcpy(path, own_root);
        kstrcat(path, names[i]);
        fh = tos_kopen(path, 0);
        if (fh >= 0)
            break;
    }
    /* without a configuration file, drivers come from \SPRINT\ */
    cnf_dir[0] = (char)('A' + boot_drive);
    cnf_dir[1] = ':';
    cnf_dir[2] = 0;
    if (own_root[0])
        kstrcpy(cnf_dir, own_root);
    kstrcat(cnf_dir, "\\SPRINT\\");
    if (fh < 0) {
        kdebug(1, "no MINT.CNF found");
        xfs_load_all(cnf_dir);
        return;
    }
    kdebug(1, "reading %s", path);
    kstrcpy(cnf_dir, path);
    *(kstrrchr(cnf_dir, '\\') + 1) = 0;     /* drivers load from here */
    klock();
    len = rom_dos("wlww", 0x42, 0L, (short)fh, 2);
    rom_dos("wlww", 0x42, 0L, (short)fh, 0);
    buf = len > 0 && len < 65536L ? kmalloc(len + 1) : NULL;
    if (buf) {
        len = rom_dos("wwll", 0x3f, (short)fh, len, buf);
        if (len < 0)
            len = 0;
        buf[len] = 0;
    }
    rom_dos("ww", 0x3e, (short)fh);
    kunlock();
    /* drivers first, as on MiNT, so the file's commands can use them */
    xfs_load_all(cnf_dir);
    if (!buf)
        return;

    p = buf;
    while (*p) {
        char *e = p;
        while (*e && *e != '\n' && *e != '\r')
            e++;
        if (*e) {
            *e++ = 0;
            while (*e == '\n' || *e == '\r')
                e++;
        }
        {
            char *hash = kstrchr(p, '#');
            /* '#' starts a comment only at the start or after a blank */
            if (hash && (hash == p || hash[-1] == ' ' || hash[-1] == '\t'))
                *hash = 0;
        }
        line(p);
        p = e;
    }
    kfree(buf);
}

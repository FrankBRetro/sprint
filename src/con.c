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
 * con.c - the BIOS character devices as file descriptors:
 *   0 PRN, 1 AUX, 2 CON, 3 MIDI
 *
 * CON has a minimal terminal layer: cooked line input with echo and
 * erase/kill, RAW/CBREAK/ECHO modes, a process group for job control
 * signals (^C ^\ ^Z) and a window size.
 *
 * Console capture: SprWin (or any program) can hand the kernel the
 * write end of a pipe with Dcntl(SPR_CONCAP, "U:\DEV\CON", handle).
 * From then on everything written to CON - through GEMDOS handles,
 * Cconout/Cconws, or BIOS Bconout(2) - goes into that pipe instead of
 * the screen.  Capture stops when SprWin closes its end, or with
 * Dcntl(SPR_CONCAP, ..., -1).
 */

#include "sprint.h"

#include "tty.h"

static struct sgttyb con_sg = { 0, 0, 8, 21, T_TOS | T_ECHO | T_CRMODE };
static struct tchars con_tc = { 3, 28, 17, 19, 4, -1 };
static struct ltchars con_ltc = { 26, 25, 18, 15, 23, 22 };
static struct winsize con_ws = { 25, 80, 640, 400 };
short con_pgrp;

static struct fdesc *capture;
static char con_chan;

struct iorec {
    char *ibuf;
    short ibufsiz;
    volatile short ibufhd, ibuftl;
    short ibuflow, ibufhi;
};
struct iorec *kbd_iorec;                /* for timerc_entry, too */
uchar *kbd_shift = (uchar *)0xe1b;
static void kbd_hook(void);
static short last_tail = -1;
short key_seen;

void con_init(void)
{
    long a;
    short mx, my;

    kbd_iorec = (struct iorec *)rom_xbios("ww", 14, 1);
    if (sysbase->os_version >= 0x0102)
        kbd_shift = (uchar *)sysbase->pkbshift;
    kbd_hook();
    /* text size from the Line-A variables */
    __asm__ volatile (".short 0xa000\n\tmove.l %%a0,%0" : "=d"(a) : : "d0", "d1", "d2", "a0", "a1", "a2");
    mx = *(short *)(a - 44);
    my = *(short *)(a - 42);
    if (mx > 10 && mx < 400 && my > 5 && my < 200) {
        con_ws.ws_col = mx + 1;
        con_ws.ws_row = my + 1;
    }
    con_ws.ws_xpixel = *(short *)(a - 12);
    con_ws.ws_ypixel = *(short *)(a - 4);
}

/* ---------- low level ---------- */

static void bios_out(short dev, const char *buf, long n)
{
    while (n-- > 0)
        rom_bios("www", 3, dev, (uchar)*buf++);
}

static short capture_live(void)
{
    if (!capture)
        return 0;
    if (pipe_readers(capture) <= 0) {
        struct fdesc *f = capture;
        capture = NULL;
        fdesc_put(f, 0);
        return 0;
    }
    return 1;
}

long con_write(short dev, const char *buf, long n)
{
    long done = 0;
    short tries = 0;

    if (dev == 2 && capture_live()) {
        while (done < n) {
            long r = pipe_write_nb(capture, buf + done, n - done);
            if (r > 0) {
                done += r;
                tries = 0;
                continue;
            }
            /* reader is slow: wait a little, then drop the rest */
            if (++tries > 20 || !kernel_ready || curproc->in_rom)
                break;
            sleep_timeout(&con_chan, 1);
        }
        return n;
    }
    bios_out(dev, buf, n);
    return n;
}

void con_putc(short dev, short c)
{
    char ch = (char)c;
    con_write(dev, &ch, 1);
}

long con_instat(short dev)
{
    return rom_bios("ww", 1, dev) ? 1 : 0;
}

long con_outstat(short dev)
{
    return rom_bios("ww", 8, dev) ? 1 : 0;
}

/* Wait for a character; the BIOS device is polled at the tick rate. */
long con_getc(short dev)
{
    while (!rom_bios("ww", 1, dev)) {
        ushort sr = spl7();
        long r = sleep_timeout(&con_chan, 1);
        spl(sr);
        if (r == EINTR)
            return EINTR;
    }
    return rom_bios("ww", 2, dev);
}

static void echo(short dev, char c)
{
    if (dev == 2 && (con_sg.sg_flags & T_ECHO))
        con_write(2, &c, 1);
}

long con_read(short dev, char *buf, long n, short cooked)
{
    long i = 0;

    if (!cooked) {
        while (i < n) {
            long c = con_getc(dev);
            if (c < 0)
                return i ? i : c;
            buf[i++] = (char)c;
            if (dev == 2 && !(con_sg.sg_flags & (T_RAW | T_CBREAK)) &&
                (con_sg.sg_flags & T_ECHO))
                echo(dev, (char)c);
            if (!con_instat(dev))
                break;
        }
        return i;
    }
    /* cooked: a whole line with simple editing */
    for (;;) {
        long c = con_getc(dev);
        char ch;
        if (c < 0)
            return i ? i : c;
        ch = (char)c;
        if (ch == '\r' || ch == '\n') {
            echo(dev, '\r');
            echo(dev, '\n');
            if (i < n) buf[i++] = '\r';
            if (i < n) buf[i++] = '\n';
            return i;
        }
        if (ch == con_sg.sg_erase || ch == 127) {
            if (i > 0) {
                i--;
                if (con_sg.sg_flags & T_ECHO)
                    con_write(2, "\b \b", 3);
            }
            continue;
        }
        if (ch == con_sg.sg_kill) {
            while (i > 0) {
                i--;
                if (con_sg.sg_flags & T_ECHO)
                    con_write(2, "\b \b", 3);
            }
            continue;
        }
        if (ch == con_tc.t_eofc && i == 0 && !(con_sg.sg_flags & T_TOS))
            return 0;
        if (i < n - 2) {
            buf[i++] = ch;
            echo(dev, ch);
        }
    }
}

/* ---------- file descriptor operations ---------- */

static short devof(struct fdesc *f)
{
    return (short)(long)f->data;
}

static long c_read(struct fdesc *f, char *buf, long n)
{
    short dev = devof(f);
    short cooked = (dev == 2) && !(con_sg.sg_flags & (T_RAW | T_CBREAK));
    if (dev == 2 && con_pgrp && curproc->pgrp != con_pgrp &&
        !(con_sg.sg_flags & T_RAW)) {
        killgroup(curproc->pgrp, SIGTTIN);
        return EINTR;
    }
    return con_read(dev, buf, n, cooked);
}

/* '\n' on output becomes "\r\n", so programs written for Unix line
 * endings display correctly on the VT52 console.  This is done in every
 * console mode: a line-editing shell puts the console in RAW mode and
 * the programs it starts inherit that, but the TOS screen never wants a
 * bare line feed.  Only for writes through file handles; BIOS Bconout
 * and the kernel's own messages are passed through as they are. */
static long c_write(struct fdesc *f, const char *buf, long n)
{
    short dev = devof(f);
    char tmp[256];
    long i, k = 0;

    if (dev != 2)
        return con_write(dev, buf, n);
    for (i = 0; i < n; i++) {
        if (buf[i] == '\n' && (i == 0 || buf[i - 1] != '\r'))
            tmp[k++] = '\r';
        tmp[k++] = buf[i];
        if (k >= (long)sizeof(tmp) - 2) {
            con_write(2, tmp, k);
            k = 0;
        }
    }
    if (k)
        con_write(2, tmp, k);
    return n;
}

static long c_ioctl(struct fdesc *f, short cmd, void *arg)
{
    short dev = devof(f);

    switch (cmd) {
    case FIONREAD:
        *(long *)arg = con_instat(dev);
        return E_OK;
    case FIONWRITE:
        *(long *)arg = con_outstat(dev) ? 1 : 0;
        return E_OK;
    }
    if (dev != 2)
        return EINVFN;
    switch (cmd) {
    case TIOCGETP:
        *(struct sgttyb *)arg = con_sg;
        return E_OK;
    case TIOCSETN:
        con_sg = *(struct sgttyb *)arg;
        return E_OK;
    case TIOCGETC:
        *(struct tchars *)arg = con_tc;
        return E_OK;
    case TIOCSETC:
        con_tc = *(struct tchars *)arg;
        return E_OK;
    case TIOCGLTC:
        *(struct ltchars *)arg = con_ltc;
        return E_OK;
    case TIOCSLTC:
        con_ltc = *(struct ltchars *)arg;
        return E_OK;
    case TIOCGPGRP:
        *(long *)arg = con_pgrp;
        return E_OK;
    case TIOCSPGRP:
        con_pgrp = (short)*(long *)arg;
        return E_OK;
    case TIOCGWINSZ:
        *(struct winsize *)arg = con_ws;
        return E_OK;
    case TIOCSWINSZ:
        con_ws = *(struct winsize *)arg;
        if (con_pgrp)
            killgroup(con_pgrp, SIGWINCH);
        return E_OK;
    case TIOCFLUSH:
        while (con_instat(2))
            rom_bios("ww", 2, 2);
        return E_OK;
    case TIOCGFLAGS:
        *(long *)arg = 0;
        return E_OK;
    case TIOCSFLAGS:
    case TIOCSTOP:
    case TIOCSTART:
        return E_OK;
    default:
        return EINVFN;
    }
}

static long c_lseek(struct fdesc *f, long w, short how)
{
    (void)f; (void)w; (void)how;
    return 0;
}

static long c_close(struct fdesc *f, short pid)
{
    (void)f; (void)pid;
    return E_OK;
}

static long c_select(struct fdesc *f, short mode)
{
    short dev = devof(f);
    if (mode == 0)
        return con_instat(dev);
    if (dev == 2 && capture)
        return 1;
    return con_outstat(dev);
}

struct devops con_ops = {
    "con", c_read, c_write, c_lseek, c_ioctl, c_close, c_select, NULL, 0
};

struct fdesc *con_fdesc(short dev)
{
    struct fdesc *f = fdesc_new(&con_ops, O_RDWR);
    if (f)
        f->data = (void *)(long)dev;
    return f;
}

/* ---------- capture ---------- */

long con_capture(short h)
{
    struct fdesc *f, *old;

    if (h < 0) {
        old = capture;
        capture = NULL;
        if (old)
            fdesc_put(old, curproc->pid);
        return E_OK;
    }
    f = getfd(curproc, h);
    if (!f)
        return EIHNDL;
    if (!pipe_is(f) || (f->flags & O_ACCMODE) == O_RDONLY)
        return EACCDN;
    fdesc_get(f);
    old = capture;
    capture = f;
    if (old)
        fdesc_put(old, curproc->pid);
    return E_OK;
}

/* ---------- job control keys, from the timer tick ---------- */

/* Is a key waiting, or are Shift, Control, Alternate not as in 'shift'?
 * Called from the clock interrupt. */
short con_keyevent(short shift)
{
    if (kbd_iorec && kbd_iorec->ibufhd != kbd_iorec->ibuftl)
        return 1;
    return (*kbd_shift & 0x0f) != shift;
}

/* Nobody holds a key: the BIOS stops repeating the last one, and those that
 * nobody has fetched are forgotten.  'raw' is what the TOS calls with each byte
 * from the keyboard: from 2.0 on it stands in front of Kbdvbase().  At spl7. */
void con_nokeys(void (*raw)(void))
{
    struct iorec *io = kbd_iorec;
    uchar scan;

    if (!io)
        return;
    scan = (uchar)io->ibuf[io->ibuftl + 1];
    if (scan >= 0x54 && scan <= 0x5d)           /* a function key with Shift */
        scan -= 0x19;
    else if (scan >= 0x78 && scan <= 0x83)      /* a digit with Alternate */
        scan -= 0x76;
    else if (scan == 0x73 || scan == 0x74)      /* an arrow with Control */
        scan = scan == 0x73 ? 0x4b : 0x4d;
    else if (scan == 0x77)
        scan = 0x47;
    if (scan && scan < 0x80 && sysbase->os_version >= 0x0200) {
        register long d0 __asm__("d0") = scan | 0x80;
        register long a0 __asm__("a0") = (long)io;
        register long a1 __asm__("a1") = (long)raw;

        __asm__ volatile ("movem.l d2-d7/a2-a6,-(sp)\n\tjsr (a1)\n\t"
                          "movem.l (sp)+,d2-d7/a2-a6"
                          : "+d"(d0), "+a"(a0), "+a"(a1) :: "d1", "memory", "cc");
    }
    io->ibufhd = io->ibuftl;
}

/* ---------- bytes from the keyboard that got lost ----------
 *
 * The ACIA holds one byte, and the next one comes 1.3 ms later.  When interrupts are
 * off for longer, one is lost.  If that is the code of a key that goes up, the BIOS
 * repeats that key for ever.  If it is one of the three that say how the mouse has moved,
 * the BIOS takes the rest for something else: a movement becomes a key that is pressed
 * and never let go, or a key that goes up becomes a movement.
 *
 * So we stand in front of the BIOS (ikbdsys in Kbdvbase()).  After a loss we throw
 * away what comes until there is a gap, so that the next byte is the first one of
 * something, and no key is repeated until another one is pressed.
 */
#define KBD_GAP     123                 /* 3.2 ms, in 1/38400 s */
#define KBD_MOST    24                  /* no gap: the mouse moves all the time */

short kbd_lost;                         /* entry.S looks at it */
void (*old_ikbdsys)(void);
static uchar *kbdvbase;                 /* 0x20: ikbdsys, 0x24: in the middle of something */
static short norepeat, norepeat_tail;

/* the time in 1/38400 s: _hz_200 and how far Timer C is */
static ulong kbd_time(void)
{
    ulong hz = *(volatile ulong *)0x4baL;
    uchar left = *(volatile uchar *)0xfffffa23L;

    if (*(volatile uchar *)0xfffffa0dL & 0x20) {    /* a tick that nobody has counted yet */
        hz++;
        left = *(volatile uchar *)0xfffffa23L;
    }
    return hz * 192 + (192 - left);
}

/* From the ACIA interrupt, when a byte is lost or was a moment ago.  Returns whether the
 * BIOS may have this one. */
short kbd_resync(void)
{
    static ulong last;
    static short thrown, in_step;
    volatile uchar *acia = (volatile uchar *)0xfffffc00L;
    uchar st = acia[0], c;
    ulong now;

    if (!(st & 0x80))
        return 1;                       /* it was the MIDI port */
    now = kbd_time();
    if (st & 0x20) {
        c = acia[2];                    /* the same as before: we know that one */
        last = now;
        thrown = in_step = 0;
        if (!kbd_lost) {
            kbd_lost = 1;
            if (kbd_iorec && (*(uchar *)0x484 & 2)) {
                *(uchar *)0x484 &= ~2;
                norepeat_tail = kbd_iorec->ibuftl;
                norepeat = 1;
            }
        }
        return 0;
    }
    if (now - last >= KBD_GAP || in_step == 6) {
        kbd_lost = 0;
        kbdvbase[0x24] = 0;
        return 1;
    }
    c = acia[2];
    last = now;
    /* no gap for a long time: two times three bytes that look like the mouse */
    if (++thrown >= KBD_MOST) {
        if (in_step % 3)
            in_step++;
        else
            in_step = (c & 0xfc) == 0xf8 ? in_step + 1 : 0;
    }
    return 0;
}

/* another key: the BIOS may repeat that one */
static void kbd_repeat(void)
{
    if (norepeat && kbd_iorec->ibuftl != norepeat_tail) {
        norepeat = 0;
        *(uchar *)0x484 |= 2;
    }
}

static void kbd_hook(void)
{
    extern void ikbdsys_entry(void);

    kbdvbase = (uchar *)rom_xbios("w", 34);
    old_ikbdsys = *(void (**)(void))(kbdvbase + 0x20);
    *(void (**)(void))(kbdvbase + 0x20) = ikbdsys_entry;
}

/* From the keyboard interrupt, while a TOS workspace is shown: Control-Alternate
 * with a digit or Tab is for the AES, which does not get to see any keys there. */
void tos_hotkey(void)
{
    static short last = -1;
    struct iorec *io = kbd_iorec;
    uchar *ks = sysbase->os_version >= 0x0102 ? (uchar *)sysbase->pkbshift
                                              : (uchar *)0xe1b;
    short tl;
    uchar scan;

    if (!io || (tl = io->ibuftl) == last)
        return;
    last = tl;
    if ((*ks & 0x0c) != 0x0c)
        return;
    scan = (uchar)io->ibuf[tl + 1];
    if (scan != 0x0f && !(scan >= 0x02 && scan <= 0x0a) && !(scan >= 0x78 && scan <= 0x80))
        return;
    vs_hotkey = (ushort)scan << 8 | 1;
    tl -= 4;                            /* the program does not see it */
    if (tl < 0)
        tl += io->ibufsiz;
    io->ibuftl = last = tl;
}

void con_checkkeys(void)
{
    struct iorec *io = kbd_iorec;
    short tl;
    uchar c;
    short sig = 0;

    key_seen = io ? io->ibuftl : 0;
    if (norepeat)
        kbd_repeat();
    if (!io || !con_pgrp || (con_sg.sg_flags & T_RAW))
        return;
    tl = io->ibuftl;
    if (tl == last_tail)
        return;
    last_tail = tl;
    c = (uchar)io->ibuf[tl + 3];
    if (c == (uchar)con_tc.t_intrc)
        sig = SIGINT;
    else if (c == (uchar)con_tc.t_quitc)
        sig = SIGQUIT;
    else if (c == (uchar)con_ltc.t_suspc && !(con_sg.sg_flags & T_CBREAK))
        sig = SIGTSTP;
    if (!sig)
        return;
    /* swallow the key so the program does not see it as well */
    tl -= 4;
    if (tl < 0)
        tl += io->ibufsiz;
    io->ibuftl = tl;
    last_tail = tl;
    killgroup(con_pgrp, sig);
}

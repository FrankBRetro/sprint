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

/* kprintf.c - kernel messages.  Go to the console (and so to SprWin's
 * console window when capture is on).  Debug output can be sent to a
 * BIOS device instead with DEBUG_DEVNO= in MINT.CNF. */

#include "sprint.h"

void kvsprintf(char *o, const char *fmt, __builtin_va_list ap);

short debug_level = 1;
short debug_devno = -1;     /* -1: console */
short debug_fh = -1;        /* DEBUG_FILE=: ROM handle of the trace file */

/* Debug lines go to the trace file when there is one.  Never from inside
 * the ROM (it is not re-entrant) or before the kernel runs. */
static short to_file(const char *buf, short n)
{
    if (debug_fh < 0 || !kernel_ready || rom_depth)
        return 0;
    rom_dos("wwll", 0x40, debug_fh, (long)n, buf);
    return 1;
}

static void out(short dev, const char *s)
{
    char buf[200];
    short n = 0;
    short file = (dev == -9);

    while (*s) {
        if (*s == '\n')
            buf[n++] = '\r';
        buf[n++] = *s++;
        if (n > 190 || !*s) {
            if (file) {
                if (!to_file(buf, n)) {
                    short i;
                    for (i = 0; i < n; i++)
                        rom_bios("www", 3, 2, (uchar)buf[i]);
                }
            } else if (dev < 0 && kernel_ready) {
                con_write(2, buf, n);
            } else {
                short i;
                for (i = 0; i < n; i++)
                    rom_bios("www", 3, dev < 0 ? 2 : dev, (uchar)buf[i]);
            }
            n = 0;
        }
    }
}

void kputs(const char *s)
{
    out(-1, s);
}

void kprintf(const char *fmt, ...)
{
    char buf[256];
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kvsprintf(buf, fmt, ap);
    __builtin_va_end(ap);
    out(-1, buf);
}

void kdebug(short lvl, const char *fmt, ...)
{
    char buf[256];
    __builtin_va_list ap;

    if (lvl > debug_level)
        return;
    __builtin_va_start(ap, fmt);
    kvsprintf(buf, fmt, ap);
    __builtin_va_end(ap);
    {
        short dev = debug_fh >= 0 ? -9 : debug_devno;
        char stamp[24];
        ulong ms = ticks * (1000 / HZ);
        /* time since boot, so the trace shows where time goes */
        ksprintf(stamp, "[sprint %lu.%c%c%c] ", ms / 1000,
                 (char)('0' + (ms / 100) % 10), (char)('0' + (ms / 10) % 10),
                 (char)('0' + ms % 10));
        out(dev, stamp);
        out(dev, buf);
        out(dev, "\n");
    }
}

void panic(const char *fmt, ...)
{
    char buf[256];
    __builtin_va_list ap;

    spl7();
    kernel_ready = 0;       /* straight to the ROM from here on */
    __builtin_va_start(ap, fmt);
    kvsprintf(buf, fmt, ap);
    __builtin_va_end(ap);
    out(2, "\r\n*** SpriNT PANIC: ");
    out(2, buf);
    out(2, "\r\n*** System halted.\r\n");
    for (;;)
        ;
}

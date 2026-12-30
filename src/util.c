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

/* util.c - string and memory helpers (the kernel links no libc) */

#include "sprint.h"

void kmemcpy(void *d, const void *s, ulong n)
{
    char *dp = d;
    const char *sp = s;

    if ((((ulong)dp | (ulong)sp) & 1) == 0) {
        if (n >= 256) {
            /* big copies (Pfork memory swapping): 44 bytes per movem.
             * The division is done first: it is a libgcc call, which
             * would clobber a0/a1 if the register variables were
             * already loaded. */
            ulong blocks = n / 44;
            register const char *s __asm__("a0") = sp;
            register char *d __asm__("a1") = dp;
            register ulong cnt __asm__("d7") = blocks;
            __asm__ volatile (
                "1:\tmovem.l (%0)+,%%d0-%%d6/%%a2-%%a5\n\t"
                "movem.l %%d0-%%d6/%%a2-%%a5,(%1)\n\t"
                "lea 44(%1),%1\n\t"
                "subq.l #1,%2\n\t"
                "bne.s 1b"
                : "+a"(s), "+a"(d), "+d"(cnt)
                :
                : "d0", "d1", "d2", "d3", "d4", "d5", "d6",
                  "a2", "a3", "a4", "a5", "memory", "cc");
            sp = s;
            dp = d;
            n -= blocks * 44;
        }
        while (n >= 4) {
            *(long *)dp = *(const long *)sp;
            dp += 4; sp += 4; n -= 4;
        }
    }
    while (n--)
        *dp++ = *sp++;
}

/* gcc may emit calls to these for struct copies */
void *memcpy(void *d, const void *s, unsigned long n)
{
    kmemcpy(d, s, n);
    return d;
}

void *memset(void *d, int c, unsigned long n)
{
    kmemset(d, c, n);
    return d;
}

void kmemset(void *d, int c, ulong n)
{
    char *dp = d;

    if (n >= 16) {
        ulong v = (ulong)c & 0xff;
        ulong *lp, i;

        v |= v << 8;
        v |= v << 16;
        if ((ulong)dp & 1) {
            *dp++ = (char)c;
            n--;
        }
        lp = (ulong *)dp;
        /* Exec clears the BSS, or a whole TPA, with this: 32 bytes per
         * turn.  The empty asm keeps gcc from turning the loop into a
         * call of memset(), which calls us. */
        for (i = n >> 5; i; i--) {
            lp[0] = v; lp[1] = v; lp[2] = v; lp[3] = v;
            lp[4] = v; lp[5] = v; lp[6] = v; lp[7] = v;
            lp += 8;
            __asm__ volatile ("" : : : "memory");
        }
        dp = (char *)lp;
        n &= 31;
    }
    while (n--)
        *dp++ = (char)c;
}

long kstrlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return p - s;
}

void kstrcpy(char *d, const char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}

void kstrncpy(char *d, const char *s, long n)
{
    if (n <= 0)
        return;
    while (--n > 0 && *s)
        *d++ = *s++;
    *d = 0;
}

int kstrcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++; b++;
    }
    return (uchar)*a - (uchar)*b;
}

int ktoupper(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

int kstricmp(const char *a, const char *b)
{
    while (*a && ktoupper(*a) == ktoupper(*b)) {
        a++; b++;
    }
    return ktoupper((uchar)*a) - ktoupper((uchar)*b);
}

int kstrnicmp(const char *a, const char *b, long n)
{
    while (n > 0 && *a && ktoupper(*a) == ktoupper(*b)) {
        a++; b++; n--;
    }
    if (n == 0)
        return 0;
    return ktoupper((uchar)*a) - ktoupper((uchar)*b);
}

char *kstrcat(char *d, const char *s)
{
    char *r = d;
    while (*d)
        d++;
    kstrcpy(d, s);
    return r;
}

char *kstrchr(const char *s, int c)
{
    for (; *s; s++)
        if (*s == (char)c)
            return (char *)s;
    return c ? NULL : (char *)s;
}

char *kstrrchr(const char *s, int c)
{
    const char *r = NULL;
    for (; *s; s++)
        if (*s == (char)c)
            r = s;
    return (char *)r;
}

long katol(const char *s)
{
    long v = 0;
    short neg = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-') {
        neg = 1; s++;
    }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        for (;;) {
            char c = *s++;
            if (c >= '0' && c <= '9') v = v * 16 + c - '0';
            else if (c >= 'a' && c <= 'f') v = v * 16 + c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = v * 16 + c - 'A' + 10;
            else break;
        }
    } else {
        while (*s >= '0' && *s <= '9')
            v = v * 10 + (*s++ - '0');
    }
    return neg ? -v : v;
}

char *kstrdup(const char *s)
{
    char *d = kmalloc(kstrlen(s) + 1);
    if (d)
        kstrcpy(d, s);
    return d;
}

/* ---- minimal formatter: %d %u %x %lx %ld %s %c %p ---- */

static char *putnum(char *o, ulong v, short base, short neg, short width,
                    char pad)
{
    char tmp[12];
    short n = 0;

    do {
        short d = (short)(v % base);
        tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v /= base;
    } while (v);
    if (neg)
        tmp[n++] = '-';
    while (width-- > n)
        *o++ = pad;
    while (n)
        *o++ = tmp[--n];
    return o;
}

void kvsprintf(char *o, const char *fmt, __builtin_va_list ap)
{
    while (*fmt) {
        short width = 0, islong = 0;
        char pad = ' ';

        if (*fmt != '%') {
            *o++ = *fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '0') {
            pad = '0'; fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') {
            islong = 1; fmt++;
        }
        (void)islong;   /* int and long are both 32 bit */
        switch (*fmt) {
        case 'd': {
            long v = __builtin_va_arg(ap, long);
            o = putnum(o, v < 0 ? -v : v, 10, v < 0, width, pad);
            break;
        }
        case 'u':
            o = putnum(o, __builtin_va_arg(ap, ulong), 10, 0, width, pad);
            break;
        case 'x':
        case 'p':
            o = putnum(o, __builtin_va_arg(ap, ulong), 16, 0, width, pad);
            break;
        case 'c':
            *o++ = (char)__builtin_va_arg(ap, long);
            break;
        case 's': {
            const char *s = __builtin_va_arg(ap, const char *);
            long l;
            if (!s)
                s = "(null)";
            l = kstrlen(s);
            while (width-- > l)
                *o++ = ' ';
            while (*s)
                *o++ = *s++;
            break;
        }
        case '%':
            *o++ = '%';
            break;
        default:
            *o++ = *fmt;
            break;
        }
        if (*fmt)
            fmt++;
    }
    *o = 0;
}

void ksprintf(char *buf, const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kvsprintf(buf, fmt, ap);
    __builtin_va_end(ap);
}

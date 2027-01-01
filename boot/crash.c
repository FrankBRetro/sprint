/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * crash.c - CRASH.TOS: what the TOS has kept of the last bombs, for a report.
 * It keeps the registers at $380, and a reset leaves them there: so after bombs press
 * reset, let the usual system start, and start this before anything else.  It writes
 * them into CRASH.TXT, with the memory around the place and the stacks.
 */
#include <mint/osbind.h>
typedef unsigned long ulong; typedef unsigned char uchar;
__asm__(" .text\n .globl _start\n_start: move.l 4(%sp),%a0\n lea stk+4096,%sp\n move.l %a0,-(%sp)\n jsr _run\n clr.w -(%sp)\n trap #1\n .lcomm stk,4096\n");
static ulong low[36]; static uchar code[512], here[512], stack[768], ustack[256]; static ulong pc2, pc, ssp, usp; static short ok, tos;
static char line[100]; static short fh;
static void copy(uchar *to, ulong from, long n)
{
    ulong top = *(ulong *)0x42e;
    while (n-- > 0) { *to++ = (from < top || (from >= 0xe00000UL && from < 0xe40000UL) || (from >= 0xfc0000UL && from < 0xff0000UL)) ? *(volatile uchar *)from : 0; from++; }
}
static long grab(void)
{
    short i;
    for (i = 0; i < 36; i++) low[i] = ((volatile ulong *)0x380)[i];
    ok = low[0] == 0x12345678UL;
    tos = (*(short **)0x4f2)[1];
    pc = low[17] & 0xffffffUL; ssp = low[16] & 0xffffffUL; usp = low[18] & 0xffffffUL;     /* d0-7 a0-6 ssp, vector+pc, usp, 16 words */
    pc2 = ((low[21] & 0xff) << 16) | (low[22] >> 16);        /* bus and address error: the real one */
    if ((low[17] >> 24) > 3 || *(short *)0x59e) pc2 = ((low[20] >> 16) | (low[19] << 16)) & 0xffffffUL;
    copy(here, (pc2 & ~1UL) - 256, 512); copy(code, (pc & ~1UL) - 256, 512); copy(stack, ssp & ~1UL, 768); copy(ustack, usp & ~1UL, 256);
    return 0;
}
static char *hex(char *p, ulong v, short n) { while (n-- > 0) *p++ = "0123456789abcdef"[(v >> (4 * n)) & 15]; return p; }
static void out(const char *s, short screen) { long n = 0; while (s[n]) n++; if (fh > 0) Fwrite(fh, n, s); if (screen) Cconws(s); }
static void dump(const char *name, ulong at, uchar *b, short n)
{
    short i, k; char *p;
    out(name, 0); out("\r\n", 0);
    for (i = 0; i < n; i += 16) { p = hex(line, at + i, 8); for (k = 0; k < 16; k++) { if (!(k & 1)) *p++ = ' '; p = hex(p, b[i + k], 2); } *p++ = '\r'; *p++ = '\n'; *p = 0; out(line, 0); }
}
void run(long *bp)
{
    short i; char *p;
    Mshrink((void *)bp, 256 + bp[3] + bp[5] + bp[7]);
    Supexec(grab);
    fh = Fcreate("CRASH.TXT", 0);
    out(ok ? "\r\nBombs are on record:\r\n" : "\r\nNo bombs on record.\r\n", 1);
    out("CRASH.TOS for SpriNT 1.0, TOS ", 1); p = hex(line, tos, 4); *p++ = '\r'; *p++ = '\n'; *p = 0; out(line, 1);
    for (i = 0; i < 36; i += 4) { p = line; p = hex(p, 0x380 + 4 * i, 4); for (long k = 0; k < 4; k++) { *p++ = ' '; p = hex(p, low[i + k], 8); } *p++ = '\r'; *p++ = '\n'; *p = 0; out(line, 1); }
    dump("here", (pc2 & ~1UL) - 256, here, 512); dump("code", (pc & ~1UL) - 256, code, 512); dump("stack", ssp & ~1UL, stack, 768); dump("user stack", usp & ~1UL, ustack, 256);
    if (fh > 0) { Fclose(fh); Cconws("\r\nThis is in CRASH.TXT now. Press a key.\r\n"); } else Cconws("\r\nCRASH.TXT cannot be written here. Press a key.\r\n");
    Cconin();
}

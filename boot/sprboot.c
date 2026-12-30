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
 * sprboot.c - SPRBOOT.PRG, for the AUTO folder: starts SpriNT from the folder
 * that it was installed in, or lets the machine start as it always did.
 * It changes nothing and stays nowhere.
 *
 * \AUTO\SPRBOOT.INF, written by INSTALL.PRG:
 *      D:\SPR10        the folder
 *      ASK 5           ask, and SpriNT after 5 seconds
 *      SPRINT          SpriNT, or the usual system with Shift held down
 *      USUAL           the usual system, or SpriNT with Shift held down
 */
struct bp
{
    char *lowtpa, *hitpa, *tbase;
    long tlen;
    char *dbase;
    long dlen;
    char *bbase;
    long blen;
};


__asm__(
"       .text\n"
"       .globl  _start\n"
"_start:\n"
"       move.l  4(%sp),%a0\n"
"       lea     stack_end,%sp\n"
"       move.l  %a0,-(%sp)\n"
"       jsr     _boot\n"
"       clr.w   -(%sp)\n"
"       trap    #1\n");

#define TRAP(n, push, size, args...) ({ register long r __asm__("d0"); \
    __asm__ volatile (push "trap #" #n "\n\t" "lea " #size "(%%sp),%%sp" : "=r"(r) : args : \
    "d1", "d2", "a0", "a1", "a2", "cc", "memory"); r; })

static void say(const char *s)
{
    TRAP(1, "move.l %1,-(%%sp)\n\tmove.w #9,-(%%sp)\n\t", 6, "g"(s));
}

static long super(long s)
{
    return TRAP(1, "move.l %1,-(%%sp)\n\tmove.w #0x20,-(%%sp)\n\t", 6, "g"(s));
}

static long there(const char *name)
{
    return TRAP(1, "clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x4e,-(%%sp)\n\t", 8, "a"(name));
}

static long load(const char *name, char *buf, long max)
{
    long n = -1;
    short h = (short)TRAP(1, "clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x3d,-(%%sp)\n\t", 8, "a"(name));

    if (h > 0)
    {
        n = TRAP(1, "move.l %1,-(%%sp)\n\tmove.l %2,-(%%sp)\n\tmove.w %3,-(%%sp)\n\tmove.w #0x3f,-(%%sp)\n\t", 12, "r"(buf), "r"(max), "d"(h));
        TRAP(1, "move.w %1,-(%%sp)\n\tmove.w #0x3e,-(%%sp)\n\t", 4, "d"(h));
    }
    return n;
}

static short shift(void)
{
    return TRAP(13, "move.w #-1,-(%%sp)\n\tmove.w #11,-(%%sp)\n\t", 4, "d"(0)) & 3;
}

static short key(void)                  /* 0: none */
{
    if (!TRAP(1, "move.w #11,-(%%sp)\n\t", 2, "d"(0)))
        return 0;
    return TRAP(1, "move.w #8,-(%%sp)\n\t", 2, "d"(0)) & 0xff;
}

static long ticks;
static short other;                     /* a kernel is running already */

/* in supervisor mode: the clock, and the cookies */
static void look(void)
{
    long *c = *(long **)0x5a0;

    ticks = *(volatile long *)0x4ba;
    for (; c && *c; c += 2)
        if (*c == 0x4d694e54L || *c == 0x4d616758L)     /* MiNT, MagX */
            other = 1;
}

static void look_there(void)
{
    long s = super(0);

    look();
    super(s);
}

static char inf[128], path[128], tail[128];
char stack[2048];
__asm__(".globl stack_end\n .set stack_end,_stack+2048\n");

void boot(struct bp *bp)
{
    long n, end;
    char *p, *how;
    short go, i, k, secs = 0, last = -1;
    char num[2];

    TRAP(1, "move.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tclr.w -(%%sp)\n\tmove.w #0x4a,-(%%sp)\n\t", 12,
         "r"(bp), "r"(256 + bp->tlen + bp->dlen + bp->blen));
    look_there();
    if (other)
        return;
    n = load("\\AUTO\\SPRBOOT.INF", inf, sizeof(inf) - 2);
    if (n < 4)
        return;
    for (p = inf; *p > ' '; p++)
        ;
    n = p - inf;
    if (*p)
        *p++ = 0;
    while (*p && *p <= ' ')
        p++;
    how = p;
    while (*p > ' ')
        p++;
    while (*p == ' ')
        p++;
    for (; *p >= '0' && *p <= '9'; p++)
        secs = secs * 10 + *p - '0';
    if (!secs || secs > 9)
        secs = 5;
    if (n < 2 || n > 47 || inf[1] != ':')
        return;

    for (i = 0; i < n; i++)
        path[i] = tail[i + 1] = inf[i];
    tail[0] = (char)n;
    if (path[n - 1] == '\\')
        n--;
    for (p = "\\AUTO\\SPRINT.PRG"; (path[n] = *p) != 0; n++, p++)
        ;

    if (*how == 'A')
    {
        say("\r\n\033p SpriNT 1.0 \033q\r\n\r\n"
            " Return   SpriNT\r\n"
            " Esc      the usual system\r\n\r\n");
        go = 1;
        num[1] = 0;
        end = ticks + secs * 200L;
        for (;;)
        {
            k = key();
            if (k == 27 || k == ' ')
                go = 0;
            if (k == 27 || k == ' ' || k == 13)
                break;
            look_there();
            if (ticks >= end)
                break;
            i = (short)((end - ticks + 199) / 200);
            if (i != last)
            {
                num[0] = (char)('0' + i);
                say("\r SpriNT starts in ");
                say(num);
                say(" s ");
                last = i;
            }
        }
        say("\r\033K");
    }
    else
        go = *how == 'S' ? !shift() : shift() != 0;
    if (!go)
        return;
    if (there(path) < 0)
    {
        say("\r\nSPRBOOT: this is not there:\r\n");
        say(path);
        say("\r\nThe usual system starts.\r\n");
        return;
    }
    TRAP(1, "clr.l -(%%sp)\n\tmove.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tclr.w -(%%sp)\n\tmove.w #0x4b,-(%%sp)\n\t", 16,
         "r"(path), "r"(tail));
    /* SpriNT does not come back */
    say("\r\nSPRBOOT: SpriNT could not be started.\r\n");
}

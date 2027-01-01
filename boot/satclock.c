/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen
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
 * satclock.c - the right date after 1999 on an ST or STE, for plain TOS
 * (SpriNT does the same by itself), and UltraSatan's clock.
 *
 * In the AUTO folder, SATCLOCK.PRG: takes the time from the UltraSatan, or
 * else from the keyboard, and stays: Settime and Gettime of the XBIOS then
 * have the right year, and whoever sets the time sets the UltraSatan too.
 * From the desktop, SATCLOCK.TOS, the same program: shows the clocks and sets
 * them.
 */
#include "../src/usclock.h"

struct bp
{
    char *lowtpa, *hitpa, *tbase;
    long tlen;
    char *dbase;
    long dlen;
    char *bbase;
    long blen;
};

typedef unsigned long ulong;
typedef unsigned short ushort;
typedef unsigned char uchar;

__asm__(
"       .text\n"
"       .globl  _start\n"
"_start:\n"
"       move.l  4(%sp),%a0\n"
"       lea     stack_end,%sp\n"
"       move.l  %a0,-(%sp)\n"
"       jsr     _program\n"
"       clr.w   -(%sp)\n"
"       trap    #1\n"

/* The XBIOS, with Settime and Gettime of ours; GEMDOS's Tsetdate and Tsettime come by here too */
"       .ascii  \"XBRASpCl\"\n"
"old14: .long   0\n"
"new14: lea     6(%sp),%a0\n"
"       tst.w   0x59e.w\n"
"       jeq     1f\n"
"       addq.l  #2,%a0\n"
"1:     btst    #5,(%sp)\n"
"       jne     2f\n"
"       move.l  %usp,%a0\n"
"2:     move.w  (%a0),%d0\n"
"       cmp.w   #22,%d0\n"
"       jeq     3f\n"
"       cmp.w   #23,%d0\n"
"       jeq     4f\n"
"       move.l  old14,-(%sp)\n"
"       rts\n"
"3:     move.l  2(%a0),-(%sp)\n"
"       jsr     _set_all\n"
"       addq.l  #4,%sp\n"
"       rte\n"
"4:     jsr     _keyboard\n"
"       rte\n"


"packet_entry:\n"
"       move.l  %a1,-(%sp)\n"
"       lea     _packet,%a1\n"
"       move.b  1(%a0),1(%a1)\n"
"       move.b  2(%a0),2(%a1)\n"
"       move.b  3(%a0),3(%a1)\n"
"       move.b  4(%a0),4(%a1)\n"
"       move.b  5(%a0),5(%a1)\n"
"       move.b  6(%a0),6(%a1)\n"
"       move.b  (%a0),(%a1)\n"
"       st      7(%a1)\n"
"       move.l  (%sp)+,%a1\n"
"       move.l  _old_packet,-(%sp)\n"
"       rts\n"
);
extern long old14, new14, packet_entry;
__asm__(".globl _old14\n .set _old14,old14\n .globl _new14\n .set _new14,new14\n .globl _packet_entry\n .set _packet_entry,packet_entry\n");

#define TRAP(n, push, size, args...) ({ register long r __asm__("d0"); \
    __asm__ volatile (push "trap #" #n "\n\t" "lea " #size "(%%sp),%%sp" : "=r"(r) : args : \
    "d1", "d2", "a0", "a1", "a2", "cc", "memory"); r; })
#define DOS0(f)         TRAP(1, "move.w %1,-(%%sp)\n\t", 2, "d"((short)(f)))
#define DOSW(f, w)      TRAP(1, "move.w %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t", 4, "d"((short)(f)), "d"((short)(w)))
#define DOSL(f, l)      TRAP(1, "move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t", 6, "d"((short)(f)), "r"((long)(l)))

volatile uchar packet[8] __attribute__((used));
long old_packet __attribute__((used));
static volatile short chip;                      /* a clock chip: nothing to repair */
static volatile short sprint, stays;             /* SpriNT runs; we are in memory already */
static volatile ulong from_satan, from_keyboard;

static long rom_ikbd(short n, const uchar *p)   /* Ikbdws */
{
    return TRAP(14, "move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\tmove.w #25,-(%%sp)\n\t", 8, "d"(n), "r"(p));
}

/* Settime of the XBIOS */
long __attribute__((used)) set_all(ulong dt)
{
    static uchar cmd[7];

    us_to_packet(cmd, dt);
    rom_ikbd(6, cmd);
    us_write(dt);
    return 0;
}

/* Gettime */
ulong __attribute__((used)) keyboard(void)
{
    static const uchar ask = 0x1c;
    long *kv = (long *)TRAP(14, "move.w %1,-(%%sp)\n\t", 2, "d"((short)34));
    ulong until;

    packet[7] = 0;
    old_packet = kv[5];
    kv[5] = (long)&packet_entry;
    rom_ikbd(0, &ask);
    until = HZ200 + 40;
    while (!packet[7] && (long)(until - HZ200) > 0)
        ;
    kv[5] = old_packet;
    return packet[7] ? us_from_packet(packet) : 0;
}


static long in_super(long (*f)(void))
{
    return TRAP(14, "move.l %1,-(%%sp)\n\tmove.w #38,-(%%sp)\n\t", 6, "r"(f));
}

static long look(void)
{
    long *c = *(long **)0x5a0;
    ulong rom, k;

    for (; c && *c; c += 2)
    {
        if (*c == 0x5F4D4348L)          /* _MCH */
        {
            us_ste = (c[1] >> 16) == 1;
            chip = (c[1] >> 16) > 1;
        }
        if (*c == 0x53707254L)          /* SprT */
            sprint = 1;
    }
    for (c = (long *)*(long *)0xb8; !sprint && c[-3] == 0x58425241L; c = (long *)c[-1])
        if (c[-2] == 0x5370436CL)
            stays = 1;
    if (sprint || chip)
        return 0;
    rom = TRAP(14, "move.w %1,-(%%sp)\n\t", 2, "d"((short)23));
    from_keyboard = k = keyboard();
    if (!k || ((rom ^ k) & 0x01ffffc0UL))       /* the same but for the year, or the ROM has it from a chip */
        chip = 1;
    if (us_find())
        from_satan = us_read();
    return 0;
}

static long hook(void)
{
    old14 = *(long *)0xb8;
    *(long *)0xb8 = (long)&new14;
    return 0;
}

static volatile ulong setting;

static long set_it(void)
{
    return set_all(setting);
}


/* ---- what one sees ---- */

static void say(const char *s)
{
    DOSL(9, s);
}

static void num(short n, short digits)
{
    char b[6];
    short i;

    b[digits] = 0;
    for (i = digits - 1; i >= 0; i--)
    {
        b[i] = '0' + n % 10;
        n /= 10;
    }
    say(b);
}

static void say_time(ulong dt)
{
    ushort d = dt >> 16, t = (ushort)dt;

    num(d & 31, 2);
    say("/");
    num(d >> 5 & 15, 2);
    say("/");
    num((d >> 9) + 1980, 4);
    say("  ");
    num(t >> 11, 2);
    say(":");
    num(t >> 5 & 63, 2);
}

/* up to three numbers with anything between them: how many there were */
static short numbers(short *n)
{
    static char line[24];
    short i, k = 0, in = 0;

    line[0] = 20;
    DOSL(10, line);
    say("\r\n");
    for (i = 0; i < line[1]; i++)
    {
        char c = line[2 + i];

        if (c >= '0' && c <= '9')
        {
            if (!in)
            {
                if (k == 3)
                    return -1;
                n[k++] = 0;
                in = 1;
            }
            if (n[k - 1] > 999)
                return -1;
            n[k - 1] = n[k - 1] * 10 + c - '0';
        }
        else
            in = 0;
    }
    return k;
}

static short month_days(short m, short y)
{
    return m == 2 ? 28 + !(y & 3) : 30 + ((m + (m >> 3)) & 1);
}

static ulong gemdos_time(void)
{
    return (ulong)DOS0(0x2a) << 16 | (ushort)DOS0(0x2c);
}

static void ask(void)
{
    ulong dt;
    ushort d, t;
    short n[3], k;

    say("\033E\033eSatClock 1.0\r\n\n  GEMDOS      ");
    say_time(gemdos_time());
    if (!sprint)
    {
        if (!chip)
        {
            say("\r\n  Keyboard    ");
            if (from_keyboard >> 16 & 0x1ff)
                say_time(from_keyboard);
            else
                say("not set");
        }
        say("\r\n  UltraSatan  ");
        if (from_satan)
            say_time(from_satan);
        else
            say(us_id < 0 ? "not found" : "not set");
    }
    say("\r\n\nReturn alone leaves it as it is.\r\n\n");

    do
    {
        say("Date, day/month/year: ");
        k = numbers(n);
        if (k == 3 && n[2] < 100)
            n[2] += n[2] < 80 ? 2000 : 1900;
    }
    while (k && (k != 3 || n[1] < 1 || n[1] > 12 || n[2] < 1980 || n[2] > 2079 || n[0] < 1 || n[0] > month_days(n[1], n[2])));
    d = k ? (n[2] - 1980) << 9 | n[1] << 5 | n[0] : 0;
    do
    {
        say("Time, hours:minutes:  ");
        n[2] = 0;
        k = numbers(n);
    }
    while (k && (k < 2 || n[0] > 23 || n[1] > 59 || n[2] > 59));
    if (!d && !k)
        return;

    dt = gemdos_time();
    if (!d)
        d = dt >> 16;
    t = k ? n[0] << 11 | n[1] << 5 | n[2] >> 1 : (ushort)dt;
    setting = (ulong)d << 16 | t;
    DOSW(0x2b, d);
    DOSW(0x2d, t);
    if (sprint || chip)                 /* SpriNT, or the ROM, knows how */
        TRAP(14, "move.l %1,-(%%sp)\n\tmove.w #22,-(%%sp)\n\t", 6, "r"(setting));
    if (!sprint)
        in_super(set_it);
    from_satan = 0;
    if (!sprint && us_id >= 0)
        in_super(look);
    say("\r\n  GEMDOS      ");
    say_time(gemdos_time());
    if (from_satan)
    {
        say("\r\n  UltraSatan  ");
        say_time(from_satan);
    }
    say("\r\n\nAny key.");
    DOS0(8);
}


char stack[2048] __attribute__((aligned(2)));
__asm__(".globl stack_end\n .set stack_end,_stack+2048\n");

/* the AES: it is there when we come from the desktop */
static short aes(void)
{
    static short contrl[5] = { 10, 0, 1, 0, 0 }, global[15], in[1], out[1];
    static long addr[1];
    static void *pb[6] = { contrl, global, in, out, addr, addr };

    __asm__ volatile ("move.l %0,%%d1\n\tmove.w #200,%%d0\n\ttrap #2" : : "r"(pb) : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
    return global[0];
}

void program(struct bp *bp)
{
    long size = 256 + bp->tlen + bp->dlen + bp->blen;

    TRAP(1, "move.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tclr.w -(%%sp)\n\tmove.w #0x4a,-(%%sp)\n\t", 12, "r"(bp), "r"(size));
    in_super(look);
    if (aes())
    {
        ask();
        return;
    }
    if (sprint || stays)
        return;

    say("\r\nSatClock 1.0: ");
    if (chip)                           /* the ROM does it, and right */
    {
        say("this machine has a clock of its own\r\n");
        return;
    }
    setting = from_satan ? from_satan : from_keyboard;
    if (setting >> 16 & 0x1ff)
    {
        DOSW(0x2b, setting >> 16);
        DOSW(0x2d, setting);
        say_time(setting);
        say(from_satan ? ", from the UltraSatan\r\n" : ", from the keyboard\r\n");
    }
    else
    {
        setting = gemdos_time();        /* the ROM's own, but a day that exists */
        say("the time is not set\r\n");
    }
    in_super(hook);
    if (from_satan)
    {
        /* not back into the UltraSatan, it would lose a second each time */
        short id = us_id;

        us_id = -1;
        in_super(set_it);
        us_id = id;
    }
    else
        in_super(set_it);
    TRAP(1, "clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x31,-(%%sp)\n\t", 8, "r"(size));
}

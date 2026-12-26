/*
 * audtest.c - U:\DEV\AUDIO and the sound calls of the XBIOS
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen
 * GNU GPL, version 2 or (at your option) any later version: see COPYING
 *
 * It plays a chord: three programs could do the same.
 */
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <mint/falcon.h>
#include <stdio.h>
#include <string.h>
#include "../include/spraudio.h"

static int good, bad;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    ok ? good++ : bad++;
}

static short s16[2 * 11025];
static unsigned char u8[8000];
static signed char s8[49170 / 4 * 2];

static long now(void)
{
    return *(volatile long *)0x4baL;
}

/* a triangle: pos in 1/65536 of a period */
static int wave(unsigned pos)
{
    pos &= 65535U;
    return pos < 32768U ? (int)pos - 16384 : 49151 - (int)pos;
}

int main(void)
{
    long h, k, v, t, r, ptr[4], map;
    unsigned p;
    AUDIOINFO info;
    int i, streams;

    printf("Sound of several programs at once\n\n");
    h = Fopen("U:\\DEV\\AUDIO", 1);
    check(h > 0, "U:\\DEV\\AUDIO is there");
    if (h <= 0)
        return 1;
    v = 22050;
    check(Fcntl((short)h, (long)&v, AUDIO_RATE) == 0 && v == 22050, "rate");
    v = -1;
    check(Fcntl((short)h, (long)&v, AUDIO_FORMAT) == 0 && v == AUDIO_S16, "at first it is 16 bits");
    for (i = 0, p = 0; i < 11025; i++, p += 65536L * 440 / 22050)
        s16[i * 2] = s16[i * 2 + 1] = wave(p) / 2;
    k = Fopen("U:\\DEV\\AUDIO", 1 | 0x100);
    check(k > 0, "a second one");
    v = 8000;
    Fcntl((short)k, (long)&v, AUDIO_RATE);
    v = AUDIO_U8;
    Fcntl((short)k, (long)&v, AUDIO_FORMAT);
    v = 1;
    Fcntl((short)k, (long)&v, AUDIO_CHANNELS);
    for (i = 0, p = 0; i < 8000; i++, p += 65536L * 554 / 8000)
        u8[i] = 128 + wave(p) / 512;
    r = Fwrite((short)k, sizeof(u8), u8);
    check(r > 0 && r <= sizeof(u8), "a write that does not wait");

    t = Supexec(now);
    r = Fwrite((short)h, sizeof(s16), s16);
    t = Supexec(now) - t;
    check(r == sizeof(s16), "a write that waits");
    check(t > 5 && t < 120, "... for as long as it should");
    printf("     (%ld ms)\n", t * 5);

    for (memset(&info, 0, sizeof(info)), streams = 0; Fcntl((short)h, (long)&info, AUDIO_LIST) > 0; streams++)
        printf("     %ld: %s, pid %ld, %ld Hz, %d bits, %d\n", info.number, info.name, info.pid, info.rate,
               info.format & 255, info.peak);
    check(streams >= 2, "the list of all");

    /* the Falcon's calls, 8 bits stereo at 49170 Hz */
    check(Locksnd() == 1 && Locksnd() == -129, "Locksnd");
    for (i = 0, p = 0; i < sizeof(s8) / 2; i++, p += 65536L * 660 / 49170)
        s8[i * 2] = s8[i * 2 + 1] = wave(p) / 512;
    Setmode(0);
    Devconnect(0, 8, 0, 1, 1);
    Setbuffer(0, (long)s8, (long)s8 + sizeof(s8));
    Buffoper(3);
    Fselect(100, 0L, 0L, 0L);
    Buffptr((SndBufPtr *)ptr);
    check(ptr[0] > (long)s8 && ptr[0] < (long)s8 + sizeof(s8), "Buffptr moves");
    check(Buffoper(-1) == 3, "Buffoper(-1)");
    Buffoper(1);                        /* once more to the end */
    Fselect(600, 0L, 0L, 0L);
    check(Buffoper(-1) == 0, "it stops at the end");
    check(Unlocksnd() == 0 && Unlocksnd() == -128, "Unlocksnd");

    map = 1L << h;
    check(Fselect(2000, 0L, &map, 0L) == 1, "Fselect says that there is room");
    t = Supexec(now);
    check(Fcntl((short)h, 0L, AUDIO_DRAIN) == 0, "wait for the end");
    v = 0;
    Fcntl((short)h, (long)&v, AUDIO_PLAYED);
    check(v == 11025, "all of it was heard");
    v = 128L << 16 | 64;
    Fcntl((short)h, (long)&v, AUDIO_VOLUME);
    v = -1;
    Fcntl((short)h, (long)&v, AUDIO_VOLUME);
    check(v == (128L << 16 | 64), "volume");
    Fclose((short)k);
    Fclose((short)h);
    printf("\n%d passed, %d failed\n", good, bad);
    return bad != 0;
}

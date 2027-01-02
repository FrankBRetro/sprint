/* FTracker: the sound of an STE, TT or Falcon, and of SpriNTtoMac; and the thread that keeps it going.
 *
 * The thread has nice -20: it comes before everybody else, computes some milliseconds of music, and sleeps again. It is made before the screen is opened,
 * so it belongs to none of the workspaces and goes on whatever is shown. When there is nothing to hear it waits without a time limit: then it costs nothing.
 *
 * Everything the player has is changed only here. The rest of the program sends commands, and the thread tells it with MOMENTs what is heard.
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <cookie.h>
#include <sprthrd.h>
#include <string.h>
#include <tos.h>
#include "TRACK.H"
#include "SPRAUDIO.H"

long sound_rate;
short sound_thread;
volatile long sound_asleep;
volatile long sound_skips, sound_least = 9999;      /* RTPlay: how often it came too late; the least that was left, in ms */

volatile short sound_taken;                     /* RTPlay: another program has the sound chip */

void mix_can_be_fast(void);
static short slow;                              /* a 68000 */
enum { NOTHING, DMA_BYTES, FALCON, DEVICE };    /* where it goes */
static int out;
static long ring_frames;                        /* a power of 2: at least 650 ms, as SpriNT cannot take the processor away from the TOS while
                                                 * that opens the screen of a new workspace */
#define RING ring_frames
static char *ring;
static long ring_bytes;
static long frame;                              /* bytes: 2 or 4 */
static long made, heard_at, ahead;              /* frames until now; heard; how many of them have not been heard yet */
static long at_write, at_read;                  /* places in the ring */
static short running, quiet;
static long device;
static short *device_buffer;

/* ---- what is heard ---- */

enum { MOMENTS = 128 };                         /* more than there are in the ring */
static MOMENT moment[MOMENTS];
static volatile long moments;                   /* so many until now */
static volatile long heard;

int sound_moment(MOMENT *m)
{
    static long last;
    long i, end = moments, now = heard, best = -1;
    uchar struck = 0;
    if (last > end || end - last > MOMENTS - 4)
    {
        last = end - (MOMENTS - 4);
        last = last < 0 ? 0 : last;
    }
    for (i = last; i < end; i++)
    {
        MOMENT *q = &moment[i & MOMENTS - 1];
        if (q->when - now > 0)
        {
            break;
        }
        struck |= q->struck;
        best = i;
    }
    if (best < 0)
    {
        return 0;
    }
    *m = moment[best & MOMENTS - 1];
    m->struck = struck;
    last = best + 1;
    return 1;
}
static int next_tick(void)                      /* how many frames it has */
{
    MOMENT *m = &moment[(int)moments & MOMENTS - 1];
    int n = play_tick(sound_rate);
    play_moment(m);
    m->when = made;
    moments++;
    return n;
}

/* ---- the DMA sound chip, and the Falcon's ---- */

static int ring_new(void)                       /* as big as this rate needs it */
{
    long n = sound_rate < 8000 ? 4096 : sound_rate < 16000 ? 8192 : sound_rate < 32000 ? 16384 : 32768;
    char *p;
    if (n == ring_frames)
    {
        return 1;
    }
    p = Mxalloc(n * frame, 0);                  /* the chip hears only ST memory */
    if ((long)p <= 0)
    {
        return 0;
    }
    if (ring)
    {
        Mfree(ring);
    }
    memset(p, 0, n * frame);
    ring = p;
    ring_frames = n;
    ring_bytes = n * frame;
    return 1;
}

#define CHIP(n) (*(volatile uchar *)(0xffff8901L + (n)))
static long chip_at;

static long chip_start(void)
{
    unsigned long a = (unsigned long)ring, e = a + RING * frame;
    CHIP(0) = 0;
    CHIP(2) = a >> 16;
    CHIP(4) = a >> 8;
    CHIP(6) = a;
    CHIP(14) = e >> 16;
    CHIP(16) = e >> 8;
    CHIP(18) = e;
    CHIP(32) = sound_rate == 6258 ? 0 : sound_rate == 12517 ? 1 : sound_rate == 25033 ? 2 : 3;       /* stereo */
    CHIP(0) = 3;
    return 0;
}
static long chip_stop(void)
{
    CHIP(0) = 0;
    return 0;
}
static long chip_look(void)                     /* -1: it does not play */
{
    uchar high, middle, low;
    if (!(CHIP(0) & 1))
    {
        chip_at = -1;
        return 0;
    }
    do                                          /* it moves while we look: the upper two have to be the same before and after */
    {
        high = CHIP(8);
        middle = CHIP(10);
        low = CHIP(12);
    }
    while (high != CHIP(8) || middle != CHIP(10));
    chip_at = (long)high << 16 | (long)middle << 8 | low;
    return 0;
}
long _xbios_call(short *words, int n);
static long falcon(int n, int op, int w1, int w2, int w3, int w4, int w5)
{
    short w[6];
    w[0] = op;
    w[1] = w1;
    w[2] = w2;
    w[3] = w3;
    w[4] = w4;
    w[5] = w5;
    return _xbios_call(w, n);
}
static int falcon_start(void)
{
    unsigned long a = (unsigned long)ring, e = a + RING * frame;
    static char mine;
    if (!mine)
    {
        if (falcon(1, 128, 0, 0, 0, 0, 0) < 0)          /* another program has it */
        {
            return 0;
        }
        mine = 1;
    }
    falcon(2, 140, 1, 0, 0, 0, 0);
    falcon(3, 130, 4, 2, 0, 0, 0);              /* the sound memory is heard, */
    falcon(2, 132, 1, 0, 0, 0, 0);              /* 16 bits and stereo, */
    falcon(3, 133, 0, 0, 0, 0, 0);
    falcon(2, 134, 0, 0, 0, 0, 0);
    falcon(6, 139, 0, 8, 0, sound_rate == 8195 ? 11 : sound_rate == 12292 ? 7 : sound_rate == 24585 ? 3 : 1, 1);       /* to the loudspeaker */
    falcon(6, 131, 0, (int)(a >> 16), (int)a, (int)(e >> 16), (int)e);
    falcon(2, 136, 3, 0, 0, 0, 0);              /* round and round */
    return 1;
}

/* ---- RTPlay: nobody else may be left without time ---- */

enum { WATCHED = 400, TOO_MUCH = 70 };          /* two seconds, in ticks of 5 ms; per cent */
static long many_rate = 12517;                  /* more than four channels: not above this on a 68000, FAST.C has only four */
static void speed(long rate);
long sound_can(int n);

static long now_200(void)
{
    return TICKS200;
}
static int too_much(long from, long to, int late)       /* the mixer has worked from - to. 1: it takes too much of the machine, or cannot keep up */
{
    static long since, work;
    static short lates, bad;
    if (late < 0 || to - since > 2 * WATCHED)   /* it has only just begun: filling the ring takes more */
    {
        since = to;
        work = lates = bad = 0;
        return 0;
    }
    work += to - from;
    lates += late;
    if (to - since < WATCHED)
    {
        return 0;
    }
    bad = lates || work * 100 / (to - since) > TOO_MUCH ? bad + 1 : 0;
    since = to;
    work = lates = 0;
    if (bad < 2)                                /* a short passage does not matter: it has to be so twice */
    {
        return 0;
    }
    bad = 0;
    return 1;
}
static void slower(void)                        /* the next lower rate, if there is one */
{
    int i;
    for (i = 3; i > 0; i--)
    {
        if (sound_can(i) == sound_rate)
        {
            if (song.channels > 4)
            {
                many_rate = sound_can(i - 1);
            }
            speed(sound_can(i - 1));
            sound_skips = 0;
            sound_least = 9999;
            return;
        }
    }
}

/* ---- a ring in memory that the chip plays over and over ---- */

static void fill(long n)                        /* the next n frames */
{
    while (n)
    {
        long k = RING - at_write < n ? RING - at_write : n;
        play_mix(ring + (frame == 2 ? at_write << 1 : at_write << 2), k);
        at_write = (at_write + k) & RING - 1;
        made += k;
        ahead += k;
        n -= k;
    }
}
static int chip_is_ours(void)
{
    return chip_at >= (long)ring && chip_at - (long)ring <= ring_bytes;
}
static void chip_off(void)                      /* at once: what is in the ring is not heard any more */
{
    if (running)
    {
        out == FALCON ? falcon(2, 136, 0, 0, 0, 0, 0) : Supexec(chip_stop);
        running = 0;
    }
}
static int serve_ring(void)                     /* how many ms there are until it is needed again; -1: no more */
{
    static long fewest;
    static long silent;                         /* since this frame there is nothing to hear */
    long enough = sound_rate >> 3, full = RING - (RING >> 3), k, from;
    int ticks = 0, late = running ? 0 : -1;
    if (!running && !play_busy())
    {
        sound_taken = 0;
        return -1;
    }
    if (running)
    {
        Supexec(chip_look);
        if (chip_at < 0)                        /* somebody has switched it off */
        {
            running = 0;
        }
        else if (!chip_is_ours())
        {
            running = 0;                        /* somebody else's: he may have it. We try again when he has finished */
            sound_taken = 1;
            return 200;
        }
        else
        {
            long now = (chip_at - (long)ring >> (frame == 2 ? 1 : 2)) & RING - 1;
            k = now - at_read & RING - 1;
            at_read = now;
            ahead -= k;
            if (ahead < 0)                      /* too late: go on where the chip is */
            {
                sound_skips++;
                sound_least = 0;
                late = 1;
                at_write = now + 95 & RING - 32;        /* a multiple of 32 for FAST.C */
                ahead = at_write - now & RING - 1;
            }
            else if (sound_least == 9999 ? ahead > full >> 1 : ahead < fewest)       /* once it has been filled */
            {
                fewest = ahead;
                sound_least = (ahead >> 3) * 1000 / (sound_rate >> 3);
            }
        }
    }
    if (!running)
    {
        at_write = at_read = ahead = 0;
    }
    from = Supexec(now_200);
    while (ahead < enough || (ahead < full && ticks < 3))       /* it is filled little by little */
    {
        fill(next_tick());
        ticks++;
    }
    if (too_much(from, Supexec(now_200), late))
    {
        slower();                               /* it begins anew */
        return 20;
    }
    heard = made - ahead;
    if (!running)
    {
        if (out == FALCON)
        {
            running = falcon_start();
            if (!running)
            {
                sound_taken = 1;
                return 200;
            }
        }
        else
        {
            Supexec(chip_look);
            if (chip_at >= 0 && !chip_is_ours())
            {
                sound_taken = 1;
                return 200;
            }
            Supexec(chip_start);
            running = 1;
        }
        sound_taken = 0;
    }
    if (play_busy())
    {
        silent = made;
    }
    else if (heard - silent >= 0)               /* all of it has been heard */
    {
        chip_off();
        heard = made;
        return -1;
    }
    return ahead < full ? 20 : 60;              /* seldom: each time costs a few thousand cycles of the kernel's */
}

/* ---- or SpriNTtoMac's U:\DEV\AUDIO, for several programs at once ---- */

static int serve_device(void)
{
    long n, k = -1;
    if (!play_busy())
    {
        if (!quiet)
        {
            return -1;
        }
        quiet--;
    }
    else
    {
        quiet = 5;
    }
    n = next_tick();
    play_mix(device_buffer, n);
    made += n;
    if (Fwrite((int)device, n * 4, device_buffer) < 0)
    {
        return 100;
    }
    Fcntl((int)device, (long)&k, AUDIO_PLAYED);
    heard = k >= 0 ? k : made;
    return 0;                                   /* the write has waited */
}

/* ---- commands: only the first thread writes them, only the sound thread takes them ---- */

typedef struct
{
    short what, a, b, c;
    long from, length;
} COMMAND;
enum { PLAY, NOTE, STOP, HOLD, SPEED, COMMANDS = 16 };
static COMMAND command[COMMANDS];
static volatile long sent, taken, ending;
static volatile long over;                      /* 1: the thread has ended */

/* RTPlay: another rate, also while it plays */
long sound_can(int n)
{
    static const long ste[] = { 6258, 12517, 25033, 50066 }, other[] = { 8195, 12292, 24585, 49170 };
    return (out == FALCON ? other : ste)[n & 3];
}
static void speed(long rate)
{
    if (slow && song.channels > 4 && rate > many_rate)
    {
        rate = many_rate;
    }
    if (out == DEVICE)
    {
        Fcntl((int)device, (long)&rate, AUDIO_RATE);
    }
    else if (running)
    {
        out == FALCON ? falcon(2, 136, 0, 0, 0, 0, 0) : Supexec(chip_stop);
        running = 0;
    }
    {
        long was = sound_rate;
        sound_rate = rate;
        if (out != DEVICE && !ring_new())
        {
            sound_rate = was;
        }
    }
    mix_start(frame * 4, sound_rate);
    play_speed_changed();
}

long sound_now(void)                            /* the rate; 0: a command is on its way */
{
    return taken == sent ? sound_rate : 0;
}

static int serve(void)
{
    while (taken != sent)
    {
        COMMAND *c = &command[taken % COMMANDS];
        switch (c->what)
        {
        case PLAY:
            chip_off();
            play_from(c->a, c->b, c->c, (int)c->from);
            break;
        case NOTE:
            play_note(c->a, c->b, c->c, c->from, c->length);
            break;
        case SPEED:
            speed(c->from);
            break;
        case STOP:
        case HOLD:
            chip_off();
            play_stop();
            break;
        }
        taken++;
        if (sound_thread)
        {
            spr_wakeup(&taken, 1);
        }
    }
    return out == DEVICE ? serve_device() : serve_ring();
}
static long player(void *p)
{
    while (!ending)
    {
        long seen = sent;
        int ms = serve();
        if (ms)
        {
            sound_asleep = ms < 0;
            spr_wait(&sent, seen, ms < 0 ? THR_FOREVER : ms);
            sound_asleep = 0;
        }
    }
    over = 1;
    return 0;
}
static void send(int what, int a, int b, int c, long from, long length)
{
    COMMAND *q;
    while (sent - taken >= COMMANDS)
    {
        spr_wait(&taken, sent - COMMANDS, 20);
    }
    q = &command[sent % COMMANDS];
    q->what = what;
    q->a = a;
    q->b = b;
    q->c = c;
    q->from = from;
    q->length = length;
    sent++;
    if (sound_thread)
    {
        spr_wakeup(&sent, 1);
    }
    else
    {
        serve();
    }
}
void sound_play(int how, int pos, int pattern, int row)
{
    send(PLAY, how, pos, pattern, row, 0);
}
void sound_note(int channel, int sample, int period, long from, long length)
{
    send(NOTE, channel, sample, period, from, length);
}
void sound_speed(long rate)
{
    send(SPEED, 0, 0, 0, rate, 0);
}
void sound_stop(void)
{
    send(STOP, 0, 0, 0, 0, 0);
}
void sound_hold(void)
{
    send(HOLD, 0, 0, 0, 0, 0);
    while (sound_thread && taken != sent)
    {
        spr_wait(&taken, taken, 20);
    }
}
void sound_pump(void)
{
    if (!sound_thread)
    {
        serve();
    }
}

/* ---- the beginning and the end ---- */

int sound_begin(void)
{
    long machine = 0, snd = 0, cpu = 0, v, tid;
    Getcookie(0x5f4d4348L, &machine);           /* _MCH */
    Getcookie(0x5f534e44L, &snd);               /* _SND */
    Getcookie(0x5f435055L, &cpu);               /* _CPU */
    machine >>= 16;
    if (machine < 1 || machine > 3 || !(snd & 2))
    {
        return 0;
    }
    device = Fopen("U:\\DEV\\AUDIO", 1);
    if (device > 0)
    {
        device_buffer = (short *)Mxalloc(4 * 4096L, 3);
        if ((long)device_buffer <= 0)
        {
            return 0;
        }
        v = sound_rate = 25033;
        Fcntl((int)device, (long)&v, AUDIO_RATE);
        sound_rate = v > 0 ? v : 44100;
        v = 2048;
        Fcntl((int)device, (long)&v, AUDIO_LENGTH);
#ifdef __LITTLE_ENDIAN__                 /* a 64-bit program of SpriNTtoMac */
        v = AUDIO_S16LE;
        Fcntl((int)device, (long)&v, AUDIO_FORMAT);
#endif
        out = DEVICE;
        frame = 4;
    }
    else
    {
        out = machine == 3 && snd & 4 ? FALCON : DMA_BYTES;
        sound_rate = out == FALCON ? 24585 : 25033;
        frame = out == FALCON ? 4 : 2;
        if (!ring_new())
        {
            return 0;
        }
    }
    if (out == DMA_BYTES && cpu < 20)
    {
        slow = 1;
        mix_can_be_fast();
    }
    if (!mix_start(frame * 4, sound_rate))
    {
        return 0;
    }
    play_reset();
    if (thr_there())
    {
        sound_thread = 1;
        tid = spr_thread(player, NULL, NULL, 4096, THREAD_DETACHED);
        if (tid > 0)
        {
            Prenice((int)tid, -20);
        }
        else
        {
            sound_thread = 0;
        }
    }
    return 1;
}
void sound_end(void)
{
    int i;
    if (!out)
    {
        return;
    }
    sound_hold();
    ending = 1;
    if (sound_thread)
    {
        sent++;                                 /* no command: it looks at "ending" first */
        spr_wakeup(&sent, 1);
        for (i = 0; i < 100 && !over; i++)
        {
            spr_wait(&over, 0, 10);
        }
    }
    if (out == DEVICE)
    {
        Fclose((int)device);
    }
    else if (running)
    {
        out == FALCON ? falcon(2, 136, 0, 0, 0, 0, 0) : Supexec(chip_stop);
    }
    if (out == FALCON)
    {
        falcon(1, 129, 0, 0, 0, 0, 0);
    }
    out = NOTHING;
}
const char *sound_name(void)
{
    return out == DEVICE ? "SPRINTTOMAC" : out == FALCON ? "FALCON 16 BIT" : "DMA 8 BIT";
}

/* FTracker: the notes and effects as ProTracker plays them, and the mixture of all channels.
 * Nothing of the system is called here: the sound thread runs this, and so do the tests on another computer.
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <tos.h>
#include <string.h>
#include "TRACK.H"

short periods[16][NOTES];
VOICE voice[CHANNELS];
short playing, play_pos, play_pattern, play_row, play_speed = 6, play_tempo = 125;
volatile uchar muted;

typedef struct
{
    const uchar *cell;
    short period, target, fine, volume, sample, up;
    uchar porta, vibrato, vibrato_at, tremolo, tremolo_at, offset, wave, glide, loop_row, loop_count;
    char spare[6];                              /* 32 bytes: no multiplication for chan[c] */
} CHANNEL;
static CHANNEL chan[CHANNELS];
static const uchar none[4];
static short pos_at, pattern_at;                /* where the next row is */
static short go_to, tick, delay, delay_left, break_row, row_at;
static char break_flag, jump_flag;
static uchar struck;
static short part, rest;                       /* of the length of a tick: what the next one makes up for */
static short low, high;                         /* the limits of the slides */

static const short octave1[12] = { 856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453 };
static const short octave2[12] = { 428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226 };
static const short octave3[12] = { 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113 };
static const uchar sine[32] = { 0, 24, 49, 74, 97, 120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253, 255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97, 74, 49, 24 };

/* ---- periods ---- */

static void tables(void)
{
    static const unsigned short part[8] = { 0, 65065, 64596, 64132, 63670, 63212, 62757, 62305 };         /* 2 ^ (-n / 96) * 65536 */
    int f, n;
    for (n = 0; n < NOTES; n++)
    {
        long p = n < 12 ? octave1[n] * 2L : n < 24 ? octave1[n - 12] : n < 36 ? octave2[n - 24] : n < 48 ? octave3[n - 36] : (octave3[n - 48] + 1) >> 1;
        periods[0][n] = (short)p;
        for (f = 1; f < 8; f++)
        {
            periods[f][n] = (short)((p * part[f] + 32768L) >> 16);
        }
    }
    for (f = 8; f < 16; f++)                    /* -8 is the note below */
    {
        for (n = 0; n < NOTES; n++)
        {
            long p = n ? periods[0][n - 1] : 1814;
            periods[f][n] = (short)(f == 8 ? p : (p * part[f - 8] + 32768L) >> 16);
        }
    }
}
static int search(const short *t, int period)   /* the first one that is not above it */
{
    int n;
    for (n = period <= t[12] ? period <= t[24] ? period <= t[36] ? 36 : 24 : 12 : 0; n < NOTES; n++)
    {
        if (period >= t[n])
        {
            return n;
        }
    }
    return NOTES - 1;
}
int note_of(int period)
{
    int n;
    if (period <= 0)
    {
        return -1;
    }
    if (!periods[0][0])
    {
        tables();
    }
    n = search(periods[0], period);
    return n && periods[0][n - 1] - period < period - periods[0][n] ? n - 1 : n;
}

/* ---- the voices ---- */

long mix_div(long a, int b);

static void set_period(int c, int period)
{
    static long k, of;
    extern long mix_rate;
    if (period < 28)
    {
        period = 28;
    }
    if (of != mix_rate)                         /* 3546895 * 65536 / rate */
    {
        unsigned long whole = 3546895L / mix_rate, rest = 3546895L % mix_rate;
        int i;
        for (i = 0; i < 16; i++)
        {
            rest <<= 1;
            whole <<= 1;
            if (rest >= mix_rate)
            {
                rest -= mix_rate;
                whole++;
            }
        }
        k = (long)whole;
        of = mix_rate;
    }
    if (period != voice[c].period)
    {
        voice[c].period = period;
        voice[c].step = mix_div(k, period);
        voice[c].step5 = voice[c].step << 5;
    }
}
void play_speed_changed(void)                   /* another rate: what sounds now keeps its pitch */
{
    int c;
    for (c = 0; c < CHANNELS; c++)
    {
        int p = voice[c].period;
        if (p)
        {
            voice[c].period = 0;
            set_period(c, p);
        }
    }
}

/* A short loop is a new beginning every few frames, and that takes longer than the frames themselves. So the short ones are here, as often as there is place for them */
enum { ROUND = 512 };
static signed char around[SAMPLES + 1][ROUND];
static short around_long[SAMPLES + 1];

void play_sample_changed(int n)
{
    SAMPLE *s = &song.sample[n];
    int i, k = 0;
    if (s->data && s->loop > 2 && s->loop <= ROUND / 2)
    {
        for (k = 0; k + s->loop <= ROUND; k += (int)s->loop)
        {
            for (i = 0; i < s->loop; i++)
            {
                around[n][k + i] = s->data[s->start + i];
            }
        }
    }
    around_long[n] = k;
}
static void next_loop(int c, SAMPLE *s)
{
    VOICE *v = &voice[c];
    int n = (int)(s - song.sample);
    if (around_long[n])
    {
        v->next_data = around[n];
        v->next_start = 0;
        v->next_end = around_long[n];
        return;
    }
    v->next_data = s->data && s->loop > 2 ? s->data : NULL;
    v->next_start = s->start;
    v->next_end = s->start + s->loop;
}
static void strike(int c, long from)            /* the sample from there on */
{
    CHANNEL *h = &chan[c];
    VOICE *v = &voice[c];
    SAMPLE *s = &song.sample[h->sample];
    long end = s->start && s->loop > 2 ? s->start + s->loop : s->length;
    next_loop(c, s);
    v->on = s->data && s->length > 2;
    v->data = s->data;
    v->end = end;
    v->pos = from;
    v->part = 0;
    if (from >= end)
    {
        if (v->next_data)
        {
            v->data = v->next_data;
            v->pos = v->next_start;
            v->end = v->next_end;
        }
        else
        {
            v->on = 0;
        }
    }
    if (mix_fast && v->on)                      /* there pos is the next byte, and raw the one that is heard */
    {
        v->raw = v->data[v->pos++];
    }
    struck |= 1 << c;
}
static void loudness(int c, int v)
{
    voice[c].volume = v < 0 ? 0 : v > 64 ? 64 : v;
}

/* ---- the effects ---- */

static void slide_volume(int c, int arg)
{
    CHANNEL *h = &chan[c];
    int v = h->volume;
    v += arg >> 4 ? arg >> 4 : -(arg & 15);
    h->volume = v < 0 ? 0 : v > 64 ? 64 : v;
    loudness(c, h->volume);
}
static void slide_period(int c, int by)
{
    CHANNEL *h = &chan[c];
    int p = h->period;
    if (p)
    {
        p += by;
        h->period = p < low ? low : p > high ? high : p;
        set_period(c, h->period);
    }
}
static void aim(CHANNEL *h, int period)
{
    h->target = periods[h->fine & 15][search(periods[0], period)];
    h->up = h->target < h->period;
    if (h->target == h->period)
    {
        h->target = 0;
    }
}
static void glide(int c)
{
    CHANNEL *h = &chan[c];
    if (!h->target || !h->period)
    {
        return;
    }
    if (h->up)
    {
        h->period -= h->porta;
        if (h->period <= h->target)
        {
            h->period = h->target;
            h->target = 0;
        }
    }
    else
    {
        h->period += h->porta;
        if (h->period >= h->target)
        {
            h->period = h->target;
            h->target = 0;
        }
    }
    set_period(c, h->glide ? periods[h->fine & 15][search(periods[h->fine & 15], h->period)] : h->period);
}
static int wave(int kind, int at)               /* -255 to 255 */
{
    int v, i = at & 31;
    switch (kind & 3)
    {
    case 0:
        v = sine[i];
        break;
    case 1:
        v = at & 32 ? 255 - i * 8 : i * 8;
        break;
    default:
        v = 255;
    }
    return at & 32 ? -v : v;
}
static void vibrate(int c)
{
    CHANNEL *h = &chan[c];
    int v = wave(h->wave, h->vibrato_at), d = (v < 0 ? -v : v) * (h->vibrato & 15) >> 7;
    if (h->period)
    {
        set_period(c, h->period + (v < 0 ? -d : d));
    }
    h->vibrato_at = (h->vibrato_at + (h->vibrato >> 4)) & 63;
}
static void extended(int c, int arg)
{
    CHANNEL *h = &chan[c];
    int x = arg & 15;
    switch (arg >> 4)
    {
    case 1:
        if (!tick)
        {
            slide_period(c, -x);
        }
        break;
    case 2:
        if (!tick)
        {
            slide_period(c, x);
        }
        break;
    case 3:
        h->glide = x;
        break;
    case 4:
        h->wave = (h->wave & 0xf0) | x;
        break;
    case 5:
        h->fine = x > 7 ? x - 16 : x;
        break;
    case 6:
        if (tick)
        {
            break;
        }
        if (!x)
        {
            h->loop_row = row_at;
        }
        else if (!h->loop_count || --h->loop_count)
        {
            h->loop_count = h->loop_count ? h->loop_count : x;
            break_row = h->loop_row;
            break_flag = 1;
        }
        break;
    case 7:
        h->wave = (h->wave & 0x0f) | x << 4;
        break;
    case 9:
        if (x && !(tick % x) && (tick || !((h->cell[0] & 15) | h->cell[1])))
        {
            strike(c, 0);
        }
        break;
    case 10:
        if (!tick)
        {
            slide_volume(c, x << 4);
        }
        break;
    case 11:
        if (!tick)
        {
            slide_volume(c, x);
        }
        break;
    case 12:
        if (tick == x)
        {
            h->volume = 0;
            loudness(c, 0);
        }
        break;
    case 13:
        if (tick == x && (h->cell[0] & 15 || h->cell[1]))
        {
            set_period(c, h->period);
            strike(c, 0);
        }
        break;
    case 14:
        if (!tick && !delay_left)
        {
            delay = x + 1;
        }
        break;
    }                                           /* 0, 8: a filter and nothing at all. 15 would change the sample itself, for good: we leave it as it is */
}
static void on_the_row(int c)                   /* what an effect does as the row begins */
{
    CHANNEL *h = &chan[c];
    int e = h->cell[2] & 15, arg = h->cell[3];
    switch (e)
    {
    case 11:
        go_to = arg;
        break_row = 0;
        jump_flag = 1;
        break;
    case 12:
        h->volume = arg > 64 ? 64 : arg;
        loudness(c, h->volume);
        break;
    case 13:
        break_row = (arg >> 4) * 10 + (arg & 15);
        break_row = break_row > 63 ? 0 : break_row;
        jump_flag = 1;
        break;
    case 14:
        extended(c, arg);
        break;
    case 15:
        if (!arg)
        {
            playing = STOPPED;
        }
        else if (arg < 32)
        {
            play_speed = arg;
        }
        else
        {
            play_tempo = arg;
        }
        break;
    }
}
static void between(int c)                      /* and what it does on the other ticks */
{
    CHANNEL *h = &chan[c];
    int e = h->cell[2] & 15, arg = h->cell[3], n;
    switch (e)
    {
    case 0:
        if (arg && h->period)
        {
            const short *t = periods[h->fine & 15];
            int by = tick % 3 == 0 ? 0 : tick % 3 == 1 ? arg >> 4 : arg & 15;
            n = by ? search(t, h->period) + by : 0;
            if (n > 48 && !song.wide)           /* ProTracker is behind its table then (it has a 0 at the end), where the next finetune begins */
            {
                t = periods[(h->fine + 1) & 15];
                n -= 37;
            }
            set_period(c, !by ? h->period : n < NOTES ? t[n] : t[NOTES - 1]);
        }
        break;
    case 1:
        slide_period(c, -arg);
        break;
    case 2:
        slide_period(c, arg);
        break;
    case 3:
        if (arg)
        {
            h->porta = arg;
        }
        glide(c);
        break;
    case 4:
        if (arg & 15)
        {
            h->vibrato = (h->vibrato & 0xf0) | (arg & 15);
        }
        if (arg >> 4)
        {
            h->vibrato = (h->vibrato & 15) | (arg & 0xf0);
        }
        vibrate(c);
        break;
    case 5:
        glide(c);
        slide_volume(c, arg);
        break;
    case 6:
        vibrate(c);
        slide_volume(c, arg);
        break;
    case 7:
        if (arg & 15)
        {
            h->tremolo = (h->tremolo & 0xf0) | (arg & 15);
        }
        if (arg >> 4)
        {
            h->tremolo = (h->tremolo & 15) | (arg & 0xf0);
        }
        n = wave(h->wave >> 4, h->tremolo_at);
        loudness(c, h->volume + (n < 0 ? -(-n * (h->tremolo & 15) >> 6) : n * (h->tremolo & 15) >> 6));
        h->tremolo_at = (h->tremolo_at + (h->tremolo >> 4)) & 63;
        break;
    case 10:
        slide_volume(c, arg);
        break;
    case 14:
        extended(c, arg);
        break;
    }
}
static void note(int c)                         /* a channel in a new row */
{
    CHANNEL *h = &chan[c];
    const uchar *q = h->cell;
    int period = (q[0] & 15) << 8 | q[1], n = (q[0] & 0xf0) | q[2] >> 4, e = q[2] & 15, arg = q[3];
    if (h->period)
    {
        set_period(c, h->period);               /* no vibrato or arpeggio any more */
    }
    if (n && n <= SAMPLES)
    {
        SAMPLE *s = &song.sample[n];
        h->sample = n;
        h->fine = s->fine;
        h->volume = s->volume;
        next_loop(c, s);                        /* heard when the one before has reached its end */
        if (!voice[c].on && voice[c].next_data && h->period && !period)
        {
            strike(c, s->start);
            struck &= ~(1 << c);
        }
    }
    loudness(c, h->volume);
    if (period)
    {
        if (e == 14 && arg >> 4 == 5)
        {
            extended(c, arg);
        }
        if (e == 3 || e == 5)
        {
            if (h->period)
            {
                aim(h, period);
            }
            else
            {
                h->period = periods[h->fine & 15][search(periods[0], period)];
                set_period(c, h->period);
            }
        }
        else
        {
            h->period = periods[h->fine & 15][search(periods[0], period)];
            if (e != 14 || arg >> 4 != 13)
            {
                long from = 0;
                if (e == 9)
                {
                    h->offset = arg ? arg : h->offset;
                    from = (long)h->offset << 8;
                }
                if (!(h->wave & 4))
                {
                    h->vibrato_at = 0;
                }
                if (!(h->wave & 0x40))
                {
                    h->tremolo_at = 0;
                }
                set_period(c, h->period);
                strike(c, from);
            }
        }
    }
    else if (e == 9 && arg)
    {
        h->offset = arg;
    }
    on_the_row(c);
}

/* ---- the song ---- */

static int order(int pos)
{
    return song.order[pos & 127] & 127;
}
static void next_position(void)
{
    row_at = break_row;
    break_row = 0;
    jump_flag = 0;
    if (playing == PATTERN_PLAYS)
    {
        go_to = -1;
        return;
    }
    pos_at = go_to < 0 ? pos_at + 1 : go_to;
    go_to = -1;
    if (pos_at >= song.length)
    {
        pos_at = song.restart < song.length ? song.restart : 0;
    }
    pattern_at = order(pos_at);
}
void play_reset(void)
{
    int c;
    if (!periods[0][0])
    {
        tables();
    }
    for (c = 1; c <= SAMPLES; c++)
    {
        play_sample_changed(c);
    }
    memset(chan, 0, sizeof chan);
    memset(voice, 0, sizeof voice);
    play_speed = 6;
    play_tempo = 125;
    playing = STOPPED;
    struck = 0;
}
void play_from(int how, int pos, int pattern, int row)
{
    int c;
    play_reset();
    for (c = 0; c < CHANNELS; c++)
    {
        chan[c].cell = none;
    }
    low = song.wide ? 57 : 113;
    high = song.wide ? 1712 : 856;
    play_pos = pos_at = pos;
    play_pattern = pattern_at = how == SONG_PLAYS ? order(pos) : pattern;
    row_at = play_row = row;
    go_to = -1;
    tick = play_speed - 1;                      /* the next one is the first of the row */
    delay = delay_left = break_row = 0;
    break_flag = jump_flag = 0;
    part = rest = 0;
    playing = how;
}
void play_stop(void)
{
    playing = STOPPED;
    memset(voice, 0, sizeof voice);
}
void play_note(int c, int sample, int period, long from, long length)
{
    CHANNEL *h = &chan[c];
    SAMPLE *s = &song.sample[sample];
    if (!periods[0][0])
    {
        tables();
    }
    if (!period)
    {
        voice[c].on = 0;
        voice[c].next_data = NULL;
        return;
    }
    h->cell = h->cell ? h->cell : none;
    h->sample = sample;
    h->fine = s->fine;
    h->volume = s->volume;
    h->target = 0;
    h->period = periods[h->fine & 15][search(periods[0], period)];
    loudness(c, h->volume);
    set_period(c, h->period);
    strike(c, from);
    if (length && voice[c].on)
    {
        voice[c].end = from + length;
        voice[c].next_data = NULL;
    }
}
int play_busy(void)
{
    int c;
    for (c = 0; c < CHANNELS; c++)
    {
        if (voice[c].on)
        {
            return 1;
        }
    }
    return playing != STOPPED;
}
int play_tick(long rate)
{
    int c;
    long n, k;
    if (playing)
    {
        if (++tick < play_speed || delay_left)
        {
            if (tick >= play_speed)             /* the same row once more, without its notes */
            {
                tick = 0;
            }
            for (c = 0; c < song.channels; c++)
            {
                if (playing)
                {
                    between(c);
                }
            }
            if (!tick)
            {
                goto forward;
            }
        }
        else
        {
            const uchar *p = song.pattern[pattern_at];
            tick = 0;
            play_pos = pos_at;
            play_pattern = pattern_at;
            play_row = row_at;
            for (c = 0; c < song.channels; c++)
            {
                chan[c].cell = p ? p + (row_at * song.channels + c) * 4L : none;
                note(c);
            }
forward:
            row_at++;
            if (delay)
            {
                delay_left = delay;
                delay = 0;
            }
            if (delay_left && --delay_left)
            {
                row_at--;
            }
            if (break_flag)
            {
                break_flag = 0;
                row_at = break_row;
                break_row = 0;
            }
            if (jump_flag || row_at >= ROWS)
            {
                if (playing)
                {
                    next_position();
                }
            }
        }
    }
    n = rate * 5 + part;                        /* rate * 2.5 / tempo */
    k = mix_div(n, play_tempo * 2);
    part = (short)(n - k * (play_tempo * 2));
    if (mix_fast)                               /* whole blocks: a tick begins up to 32 frames late, and the next one makes up for it */
    {
        k += rest;
        rest = (short)k & 31;
        k -= rest;
    }
    return (int)k;
}
void play_moment(MOMENT *m)                     /* RTPlay shows no more than this */
{
    m->playing = playing;
    m->pos = play_pos;
    m->pattern = play_pattern;
    m->row = play_row;
    m->speed = play_speed;
    m->tempo = play_tempo;
    struck = 0;
}

/* ---- the mixture ---- */

long mix_run(const signed char *from, const signed char *table, void *to, int n, long step, long at, int how);
long mix_fit(long left, long step);
#ifndef __m68k__                             /* MIX.S, for the tests elsewhere */
long mix_run(const signed char *from, const signed char *table, void *to, int n, long step, long at, int how)
{
    int i;
    for (i = 0; i < n; i++, at += step)
    {
        int b = from[at >> 16];
        if (how < 2)
        {
            signed char *o = (signed char *)to + 2 * i;
            *o = (how ? *o : 0) + table[b & 255];
        }
        else
        {
            short *o = (short *)to + 2 * i;
            *o = (how & 1 ? *o : 0) + b * (int)(long)table;
        }
    }
    return at;
}
long mix_div(long a, int b)
{
    return a / b;
}
long mix_fit(long left, long step)
{
    long n = left / (step + 1);
    return n > 65535 ? 65535 : n;
}
#endif

long mix_rate = 12517;
static int mix_bits;
static signed char *loud;                       /* 65 volumes, 256 bytes each, at a multiple of 256 */
short mix_fast;
static short may_be_fast;
void mix_can_be_fast(void)                      /* before mix_start */
{
    may_be_fast = fast_start();
}

int mix_start(int bits, long rate)              /* RTPlay: only the table that the song needs */
{
    static int many;
    int v, b, now = song.channels > 4;
    mix_bits = bits;
    mix_rate = rate;
    mix_fast = may_be_fast && bits == 8 && !now;
    if (bits == 8 && (!loud || many != now))
    {
        if (!loud)
        {
            loud = Mxalloc(66 * 256L, 3);
            if ((long)loud <= 0)
            {
                loud = 0;
                return 0;
            }
            loud = (signed char *)(((long)loud + 255) & ~255L);
        }
        many = now;
        for (b = 0; b < 256; b++)               /* two or four of them on a side */
        {
            signed char *o = loud + b;
            int sum = 63;
            for (v = 65; v; v--)
            {
                *o = (signed char)(sum >> 7 + many);
                sum += (signed char)b;
                o += 256;
            }
        }
    }
    return 1;
}
static void silence(void *to, long n)           /* one side */
{
    int k = (int)n;
    if (mix_bits == 8)
    {
        char *o = to;
        for (; k; k--)
        {
            *o = 0;
            o += 2;
        }
    }
    else
    {
        short *o = to;
        for (; k; k--)
        {
            *o = 0;
            o += 2;
        }
    }
}
static void side(int c, void *to, long n, int *begun)
{
    VOICE *v = &voice[c];
    int many = song.channels > 4, wide = mix_bits / 4, m, how;
    const signed char *table;
    if (!v->on || !v->volume || muted >> c & 1)
    {
        if (!v->on || v->step <= 0)
        {
            return;
        }
        how = -1;                               /* it goes on without being heard */
        table = NULL;
    }
    else
    {
        how = 0;
        table = mix_bits == 8 ? loud + v->volume * 256 : (const signed char *)(long)(many ? v->volume : v->volume * 2);
    }
    while (n)
    {
        long left = v->end - v->pos, at;
        if (left <= 0)
        {
            if (!v->next_data || v->next_end <= v->next_start)
            {
                v->on = 0;
                break;
            }
            v->data = v->next_data;
            v->pos = v->next_start + (left ? -left % (v->next_end - v->next_start) : 0);
            v->end = v->next_end;
            continue;
        }
        m = n > 256 ? 256 : (int)n;
        if (left < 4096 && (short)left <= ((long)(short)(v->step >> 8) * (short)m >> 8) + 2)
        {
            long fit = mix_fit((left << 12) - (v->part >> 4) - 1, v->step >> 4) + 1;
            m = fit < m ? (int)fit : m;
        }
        if (how >= 0)
        {
            at = mix_run(v->data + v->pos, table, to, m, v->step, v->part, (mix_bits == 8 ? 0 : 2) + *begun);
        }
        else
        {
            at = v->part + v->step * m;
        }
        v->pos += at >> 16;
        v->part = at & 0xffff;
        to = (char *)to + m * wide;
        n -= m;
    }
    if (how >= 0)
    {
        if (!*begun && n)
        {
            silence(to, n);
        }
        *begun = 1;
    }
}
void play_mix(void *to, long n)
{
    int k, c;
    if (mix_fast)
    {
        k = (int)(n >> 5);
        if (!fast_pair(0, &voice[0], &voice[3], loud, (muted & 1) | (muted >> 2 & 2), to, k))
        {
            silence(to, n);
        }
        if (!fast_pair(1, &voice[1], &voice[2], loud, muted >> 1 & 3, (char *)to + 1, k))
        {
            silence((char *)to + 1, n);
        }
        return;
    }
    for (k = 0; k < 2; k++)
    {
        char *o = (char *)to + k * mix_bits / 8;
        int begun = 0;
        for (c = 0; c < song.channels; c++)
        {
            if (((c + 1) >> 1 & 1) == k)        /* left, right, right, left */
            {
                side(c, o, n, &begun);
            }
        }
        if (!begun)
        {
            silence(o, n);
        }
    }
}

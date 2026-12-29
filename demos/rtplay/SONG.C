/* RTPlay: a module, played where it lies: the patterns and samples stay in the memory that the file was read into (after FTracker's MOD.C).
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <string.h>
#include <tos.h>
#include "TRACK.H"

SONG song;
static uchar *file;                             /* all of the song's data is in there */

static long two(const uchar *p)
{
    return (long)p[0] << 8 | p[1];
}
static int magic(const uchar *p)                /* how many channels; 0: it is none that we know */
{
    static const char known[] = "M.K.4M!K!4M&K!4N.T.4FLT44EXO44OCTA8OKTA8CD818CD616";
    const char *k;
    for (k = known; *k; k += 5)
    {
        if (!memcmp(p, k, 4))
        {
            return k[4] - '0';
        }
    }
    if (p[0] >= '1' && p[0] <= '8' && !memcmp(p + 1, "CHN", 3))
    {
        return p[0] - '0';
    }
    return !memcmp(p, "TDZ", 3) && p[3] >= '1' && p[3] <= '4' ? p[3] - '0' : 0;
}
static int plausible(const uchar *p, long size)         /* the first trackers wrote no mark: 15 samples, and everything as it has to be */
{
    int i;
    long all = 0;
    if (size < 600 + 1024 || !p[470] || p[470] > 128)
    {
        return 0;
    }
    for (i = 0; i < 15; i++)
    {
        const uchar *s = p + 20 + i * 30;
        if (s[25] > 64 || s[24] || two(s + 22) > 32768)
        {
            return 0;
        }
        all += two(s + 22) * 2;
    }
    for (i = 0; i < 128; i++)
    {
        if (p[472 + i] > 63)
        {
            return 0;
        }
    }
    return all > 0;
}
int song_known(const uchar *p, long size)       /* is it a module? The first 1084 bytes are enough, but for the oldest ones */
{
    return size >= 1084 && (magic(p + 1080) || plausible(p, size));
}

void song_free(void)
{
    if (file)
    {
        Mfree(file);
    }
    file = NULL;
    memset(&song, 0, sizeof song);
    song.channels = 4;
    song.length = 1;
}
int song_take(uchar *p, long size)              /* p came from Mxalloc, and is the song's from now on */
{
    int samples, i, r, n = 0, m = 0;
    long at, one, sum = 0;
    song_free();
    file = p;
    if (!song_known(p, size))
    {
        return 0;
    }
    i = magic(p + 1080);
    samples = i ? 31 : 15;
    song.channels = i ? i : 4;
    memcpy(song.name, p, 20);
    for (i = 1; i <= samples; i++)
    {
        const uchar *h = p + 20 + (i - 1) * 30;
        SAMPLE *q = &song.sample[i];
        q->length = two(h + 22) * 2;
        q->fine = (h[24] & 15) > 7 ? (h[24] & 15) - 16 : h[24] & 15;
        q->volume = h[25] > 64 ? 64 : h[25];
        q->start = samples == 15 ? two(h + 26) & ~1L : two(h + 26) * 2;
        q->loop = two(h + 28) * 2;
        if (q->start + q->loop > q->length && q->start / 2 + q->loop <= q->length)
        {
            q->start = q->start / 2 & ~1L;      /* some old ones say it in bytes */
        }
        if (q->start + q->loop > q->length)
        {
            q->loop = q->length - q->start;
        }
        if (q->loop <= 2 || q->start < 0)
        {
            q->start = 0;
            q->loop = 2;
        }
        sum += q->length;
    }
    for (; i <= SAMPLES; i++)
    {
        song.sample[i].loop = 2;
    }
    p += 20 + samples * 30;
    song.length = p[0] < 1 ? 1 : p[0] > 128 ? 128 : p[0];
    song.restart = p[1] < song.length && samples == 31 ? p[1] : 0;
    for (i = 0; i < 128; i++)
    {
        r = song.order[i] = p[2 + i] & 127;
        n = r > n ? r : n;
        m = i < song.length && r > m ? r : m;
    }
    at = p + 130 + (samples == 31 ? 4 : 0) - file;
    one = ROWS * 4L * song.channels;
    if (at + (n + 1) * one + sum > size && at + (m + 1) * one + sum <= size)
    {
        n = m;                                  /* there is rubbish behind the end of the list */
    }
    for (i = 0; i <= n && at + one <= size; i++, at += one)
    {
        const uchar *q = song.pattern[i] = file + at;
        for (r = 0; r < ROWS * song.channels && !song.wide; r++, q += 4)
        {
            int period = (q[0] & 15) << 8 | q[1];
            song.wide = period && (period < 113 || period > 856);
        }
    }
    for (i = 1; i <= samples; i++)
    {
        SAMPLE *q = &song.sample[i];
        if (q->length > size - at)              /* cut short */
        {
            q->length = size - at < 0 ? 0 : (size - at) & ~1L;
            if (q->start + q->loop > q->length)
            {
                q->start = 0;
                q->loop = 2;
            }
        }
        if (q->length)
        {
            q->data = (signed char *)file + at;
            at += q->length;
        }
    }
    return 1;
}

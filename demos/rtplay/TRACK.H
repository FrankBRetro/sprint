/* RTPlay, from FTracker: what a song is, and the parts of the program. Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#ifndef TRACK_H
#define TRACK_H
#ifdef __LP64__                                 /* SpIDE's library for 64-bit programs has these names for something else */
#define sound_can rt_sound_can
#define sound_play rt_sound_play
#define sound_stop rt_sound_stop
#endif

typedef unsigned char uchar;

enum { CHANNELS = 8, ROWS = 64, SAMPLES = 31, PATTERNS = 128, POSITIONS = 128, NOTES = 60, LONGEST = 131070L };

/* ---- the song, as the Amiga has it: a cell of a pattern is four bytes, with the note as a period ---- */
typedef struct
{
    signed char *data;                          /* length + 4 bytes; NULL: there is none */
    long  length, start, loop;                  /* bytes, always even. It goes round if loop > 2 */
    short volume;                               /* 0 to 64 */
    short fine;                                 /* -8 to 7 */
    char  name[23];
} SAMPLE;

typedef struct
{
    char   name[21];
    short  channels, length, restart;           /* 1 to 8 channels; so many positions */
    short  wide;                                /* 1: notes outside the three octaves of ProTracker */
    uchar  order[POSITIONS];
    uchar *pattern[PATTERNS];                   /* ROWS * channels * 4 bytes; NULL: empty */
    SAMPLE sample[SAMPLES + 1];                 /* 1 to 31 */
} SONG;
extern SONG song;

/* SONG.C */
int  song_known(const uchar *p, long size);
int  song_take(uchar *p, long size);
void song_free(void);
uchar *unpack(const uchar *p, long n, long *full);      /* UNPACK.C: PowerPacker, into memory from Mxalloc. NULL: it is not, damaged, or no memory */
extern int (*unpack_step)(int percent);

/* PLAY.C: the notes and effects, and the mixture */
extern short periods[16][NOTES];                        /* [fine & 15][octave * 12 + note]: 1712 to 57 */
int  note_of(int period);                               /* the number in periods[0], or -1 */

typedef struct                                          /* what a channel plays */
{
    signed char *data, *next_data;                      /* next_: what comes when it has reached the end */
    long  pos, end, next_start, next_end;
    long  step;                                         /* 16.16 bytes for each byte of the output */
    unsigned short part;
    short volume, on, period;
    uchar raw;                                          /* FAST.C: the last byte of it */
    long  step5;                                        /* step * 32 */
    char  spare[22];                                    /* 64 bytes: no multiplication for voice[c] */
} VOICE;
extern VOICE voice[CHANNELS];

typedef struct                                          /* what was so when a tick was played: the screen shows that when it is heard */
{
    long  when;                                         /* the frame it begins with */
    short playing, pos, pattern, row, speed, tempo;
    uchar struck;                                       /* a bit for each channel: a new note */
    uchar volume[CHANNELS];
    uchar sample[CHANNELS];
    long  at[CHANNELS];                                 /* in the sample; -1: silent */
    short period[CHANNELS];
    char  spare[48];                                    /* 128 bytes: no multiplication */
} MOMENT;

enum { STOPPED, SONG_PLAYS, PATTERN_PLAYS };
extern short playing;                                   /* one of them. The rest belongs to the player */
extern short play_pos, play_pattern, play_row, play_speed, play_tempo;
extern volatile uchar muted;                            /* a bit for each channel */
void play_sample_changed(int n);                         /* its data or its loop */
void play_reset(void);                                  /* the effects forget everything */
void play_from(int how, int pos, int pattern, int row);
void play_stop(void);
void play_note(int channel, int sample, int period, long from, long length);       /* from, length: a part of it; 0, 0: as it is */
int  play_tick(long rate);                              /* one tick: how many frames it is long */
void play_mix(void *to, long frames);                   /* left, right */
void play_moment(MOMENT *m);
int  play_busy(void);                                   /* is anything to be heard? */
void play_speed_changed(void);
extern short mix_fast;                                  /* 1: an 8 MHz 68000 with four channels: FAST.C, and ticks of 32 frames each */
int  fast_start(void);
int  fast_pair(int side, VOICE *a, VOICE *b, const signed char *loud, int mute, char *to, int blocks);
int  mix_start(int bits, long rate);                    /* 8 or 16. 0: no memory */

/* SOUND.C: the thread */
int  sound_begin(void);                                 /* before full_open. 0: this machine has no PCM sound */
void sound_end(void);
const char *sound_name(void);
extern long sound_rate;
extern short sound_thread;                              /* 0: no threads, and sound_pump has to be called */
void sound_pump(void);
void sound_play(int how, int pos, int pattern, int row);
void sound_note(int channel, int sample, int period, long from, long length);
void sound_stop(void);
void sound_speed(long rate);
long sound_can(int n);                                  /* the four rates of this machine */
long sound_now(void);                                   /* the rate that is played. 0: a command is on its way */
extern volatile long sound_skips, sound_least;
extern volatile short sound_taken;                      /* 1: another program has the sound chip */
void sound_hold(void);                                  /* silence, and nobody looks at the song until the next of these calls */
int  sound_moment(MOMENT *m);                           /* what is heard now. 0: nothing new since the last time */
extern volatile long sound_asleep;                      /* 1: the thread waits, and takes no time */

#endif

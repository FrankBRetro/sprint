/*
 * spraudio.h - U:\DEV\AUDIO, sound of several programs at once
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen
 * This header may be used in any program, whatever its licence.
 *
 *   long h = Fopen("U:\\DEV\\AUDIO", 1);        < 0: this machine does not have it
 *   long v = 22050;
 *   Fcntl(h, &v, AUDIO_RATE);
 *   Fwrite(h, bytes, samples);                  waits while there is enough
 *   Fcntl(h, NULL, AUDIO_DRAIN);                until all of it has been heard
 *   Fclose(h);                                  what is there is still played
 *
 * At first it is 44100 Hz, 16 bits, stereo.  If the first thing that is written is the head of
 * a WAV file, it says how it is: COPY SONG.WAV to U:\DEV\AUDIO plays it.
 * Fselect() says when there is room for more.  With O_NDELAY (0x100) in the mode of Fopen()
 * a write does not wait, and returns how much it has taken.
 */
#ifndef SPRAUDIO_H
#define SPRAUDIO_H

/* The argument is the address of a long: the new value, or -1 to ask.  It gets what is true now */
#define AUDIO_RATE     0x4101   /* frames a second, 1000 to 192000 */
#define AUDIO_FORMAT   0x4102   /* AUDIO_S8 ... */
#define AUDIO_CHANNELS 0x4103   /* 1 or 2 */
#define AUDIO_VOLUME   0x4104   /* left << 16 | right, each 0 to 256 */
#define AUDIO_PAUSE    0x4105   /* 1: be silent, 0: go on */
#define AUDIO_LENGTH   0x4106   /* so many frames may wait: 256 to 65536, at first 8192 */

#define AUDIO_S8       0x0008   /* 8 bits, 0 is silence */
#define AUDIO_U8       0x0108   /* 8 bits, 128 is silence */
#define AUDIO_S16      0x0010   /* 16 bits, the high byte first */
#define AUDIO_S16LE    0x0110   /* 16 bits, the low byte first */

/* These have no value (NULL) */
#define AUDIO_FLUSH    0x4110   /* forget what waits */
#define AUDIO_DRAIN    0x4111   /* wait until it has been heard */

/* These give a long */
#define AUDIO_WAITING  0x4112   /* frames that have not been heard yet */
#define AUDIO_PLAYED   0x4113   /* frames that have been: the clock for a film */

/* For a program that shows and sets all of them; any handle of U:\DEV\AUDIO will do */
#define AUDIO_MASTER   0x4120   /* long: 0 to 256, or -1 to ask */
#define AUDIO_LIST     0x4121   /* AUDIOINFO: number is 0 at first, then as it was returned; */
                                /* returns 0 after the last one */
#define AUDIO_VOLUME_OF 0x4122  /* long[2]: the number, and the volume or -1 */

typedef struct
{
    long number;                /* for AUDIO_VOLUME_OF */
    long pid;
    long rate;
    short format, channels;
    short left, right;          /* 0 to 256 */
    short peak;                 /* the loudest since the last time, 0 to 32767 */
    short state;                /* 1: paused, 2: from XBIOS calls, 4: closed, the rest is played */
    long played;
    char name[16];
    long reserved;
} AUDIOINFO;

#endif

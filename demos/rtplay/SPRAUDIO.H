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

/* AUDIO_LIST */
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

/*
 * Version 2: for a studio.  The cookie "SprA" has the version, too.
 */
#define AUDIO_VERSION  0x4130   /* gives a long: 2.  An error: it is version 1 */
#define AUDIO_SHARE    0x4131   /* AUDIOSHARE: from now on this handle has rings in shared memory */
#define AUDIO_WAIT     0x4132   /* long: sleep until so many frames have been played; gets how many */
#define AUDIO_DEVICES  0x4133   /* AUDIODEVICE: number is 0 at first, then as it was returned; */
                                /* returns 0 after the last one */
#define AUDIO_CHOOSE   0x4134   /* long: the number of a device of that list, for everybody */

/*
 * The rings.  All of it belongs to the program: from Mxalloc(size, 0x23), so that it is global,
 * the structure at a multiple of 4, and it must stay there until the handle is closed.  Frames are 16 bits, the high byte first;
 * out[] is stereo.  Frame n is at n % frames.  Fill in the first half, set the rest to 0, put
 * what you have into out[], count it in 'written', then call AUDIO_SHARE.
 *
 * From then on 'played' is the clock.  It runs with the sound of the Mac, also when there is
 * nothing to play, until the handle is closed, or stands still with AUDIO_PAUSE.  Frame n is
 * played when 'played' is n: a frame that is not there in time is silence and is counted in
 * 'missed', and it is not played later.  So go on at 'played' if 'written' has fallen behind.
 * Frame n of in[] comes from the same moment: 'recorded' is always as large as 'played'.
 *
 * A sound that is heard at 'played' + out_late was answered by the player there, and
 * is found in in[] another in_late frames later: move a recording back by out_late + in_late.
 */
typedef struct
{
    long rate;                  /* 8000 to 96000 */
    long frames;                /* the length of each ring: a power of two, 256 to 1048576 */
    short *out;                 /* 4 bytes a frame, or NULL: only the clock */
    short *in;                  /* the microphone, or NULL */
    long in_channels;           /* 1 or 2 */
    long reserved[3];
    /* only the program changes this */
    volatile unsigned long written;     /* frames that are in out[] */
    /* only the Mac changes these */
    volatile unsigned long played;
    volatile unsigned long missed;      /* frames, not times */
    volatile unsigned long recorded;    /* frames that are in in[] */
    volatile unsigned long lost;        /* frames of the microphone that did not come in time */
    volatile long out_late;             /* frames from 'played' to the loudspeaker */
    volatile long in_late;              /* frames from the microphone to 'recorded' */
    volatile long in_state;             /* AUDIO_IN_... */
    long more[4];
} AUDIOSHARE;

#define AUDIO_IN_NONE     0     /* there is no 'in' */
#define AUDIO_IN_STARTS   1     /* not yet: perhaps the Mac is asking its user */
#define AUDIO_IN_RUNS     2
#define AUDIO_IN_REFUSED -1     /* the user does not allow it (System Settings, Privacy) */
#define AUDIO_IN_MISSING -2     /* no microphone */

typedef struct
{
    long number;                /* for AUDIO_CHOOSE */
    short input;                /* 1: a microphone, 0: a loudspeaker */
    short chosen;               /* 1: this one is used */
    char name[64];              /* UTF-8; the first of each kind is "", what the Mac's settings say */
} AUDIODEVICE;

/*
 * MIDI with a time.  Any handle of U:\DEV\AUDIO will do; its clock counts, so call AUDIO_SHARE
 * first (with out and in NULL if there is no sound).  Bconout(3), Midiws() and Bconin(3) are
 * as before, and go where the menu Machine > MIDI says.
 */
#define AUDIO_MIDI_PORTS 0x4140 /* AUDIOPORT: number is 0 at first, then as it was returned; */
                                /* returns 0 after the last one */
#define AUDIO_MIDI_OPEN  0x4141 /* long: the number of a port, to hear or to play it */
#define AUDIO_MIDI_CLOSE 0x4142 /* long: the same.  Its notes end */
#define AUDIO_MIDI_SEND  0x4143 /* AUDIOMIDI: when that frame is heard.  At most 4096 may wait */
#define AUDIO_MIDI_READ  0x4144 /* AUDIOMIDI: returns 1, or 0 if nothing has come.  Fselect() for */
                                /* reading says when something has */
#define AUDIO_MIDI_FORGET 0x4145 /* (NULL) what waits is not sent, and all notes end */

typedef struct
{
    long number;                /* the same as long as the machine runs */
    short input;                /* 1: something to play on, 0: something that sounds */
    short there;                /* 0: it is not connected any more */
    char name[64];              /* UTF-8.  Number 1 are the Mac's own instruments */
} AUDIOPORT;

typedef struct
{
    long number;                /* of the port */
    unsigned long frame;        /* SEND: when it shall be heard; one that is over: at once. */
                                /* READ: what was heard when it came */
    long length;                /* SEND: bytes; READ: room for so many, then how many there are */
    unsigned char *bytes;       /* one or more whole messages, each with its first byte */
                                /* (a long system exclusive one may come in pieces) */
} AUDIOMIDI;

#endif

/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * draw.h - pictures with 32 bits a pixel, a little of the VDI, and what the kernel
 * says about processors and programs.  For the meters: procbar.c, pulse.c.
 */
#ifndef ACC_DRAW_H
#define ACC_DRAW_H

#include "gem.h"

#ifdef __SPRINT64__                      /* a native program of SpriNTtoMac: see its native/acc */
typedef unsigned int ULONG;
#define PIXEL(c)    __builtin_bswap32(c)        /* as it is in the machine's memory */
#else
typedef unsigned long ULONG;
#define PIXEL(c)    (c)
#endif

/* ---- pictures: 0x00rrggbb ---- */

typedef struct
{
    ULONG *pix;                         /* PIXEL(0x00rrggbb) */
    WORD w, h;
    WORD line;                          /* pixels from one line to the next: a multiple of 16 */
} PIC;

WORD pic_new(PIC *p, WORD w, WORD h);   /* 0: no memory */
void pic_box(PIC *p, WORD x, WORD y, WORD w, WORD h, ULONG colour);
/* the four edges of a box: raised, or the other way round */
void pic_frame(PIC *p, WORD x, WORD y, WORD w, WORD h, ULONG light, ULONG dark);
/* to the screen, also to one with 16 bits; a part of it */
void pic_show(WORD vdi, PIC *p, const GRECT *part, WORD x, WORD y, WORD planes);

/* ---- the VDI ---- */

void vd_colour(WORD vdi, WORD pen, ULONG colour);       /* this workstation's only */
void vd_clip(WORD vdi, const GRECT *r);                 /* NULL: none */
void vd_box(WORD vdi, WORD x, WORD y, WORD w, WORD h, WORD pen);
WORD vd_font(WORD vdi, WORD height);                    /* returns the height of a line */
void vd_text(WORD vdi, WORD x, WORD y, WORD pen, const char *s);        /* x, y: top left */
WORD vd_width(WORD vdi, const char *s);
/* an outline font of XGDOS or SpeedoGDOS for text of 'points', else the system font: returns
 * the height of a line.  Afterwards it is this one that vd_text() uses */
WORD vd_nicefont(WORD vdi, WORD points);

/* ---- text ---- */

char *num(char *d, long n);                             /* returns the end */
void kbytes(char *d, ULONG bytes);                      /* 812 KB, 4.2 MB, 2.9 GB */

void knows_term(void);          /* tells the AES that we end when it says AP_TERM: for a shutdown */

/* ---- the kernel ---- */

#define MOST_CPUS   32

typedef struct { unsigned long user, sys, idle; } CPUTIME;

typedef struct
{
    WORD pid, tgid, ppid;
    char state, cpu;
    unsigned long user, sys, mem;
    char name[16];
    WORD nice;                          /* -20 to 20 */
    WORD reserved[3];
} PLIST;

#define spr_list(what, buf, max)    ((WORD)gemdos(0x1fe, (int)(what), (void *)(buf), (int)(max)))
#define spr_setting(which, value)   ((WORD)gemdos(0x1f6, (int)(which), (int)(value)))
#define SET_CPUS    5
#define SET_CPU     7                   /* one of them, 2...: n: on, n | CPU_OFF: off; returns a bit for each */
#define CPU_OFF     0x100
#define Pkill(pid, sig)             gemdos(0x111, (int)(pid), (int)(sig))
#define Fattrib(name, set, bits)    gemdos(0x43, (name), (int)(set), (int)(bits))

/*
 * How busy each processor was in the last quarter of a second.  It is measured anew with
 * each call, and always over the last CPU_STEPS calls: this moves fast, and evenly.
 */
#define CPU_STEPS   6
typedef struct { WORD user, sys; } BUSY;        /* thousandths */
WORD cpu_busy(BUSY *b);                         /* returns how many processors there are */

#endif

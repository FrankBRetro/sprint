/* setup.h - what is to be installed, and doing it.  Copyright (C) 2026 Francis C Bullen, GNU GPL v2 or later */
#ifndef SETUP_H
#define SETUP_H

typedef struct
{
    char from[128];             /* the package: where INSTALL.PRG is, no \ at the end */
    char to[64];                /* the folder it goes to, no \ at the end */
    short boot;                 /* the drive with the AUTO folder, 0 is A: */
    short image, megs;          /* a disk for long names, and how big */
    short ramdisk;
    short xgdos;                /* XGDOS and its fonts */
    char autos[1000];           /* programs of the usual AUTO folder, a line for each: "* NVDI.PRG" is wanted, "  X.PRG" not */
    short how;                  /* 0 ask, 1 SpriNT, 2 the usual system */
    char letter;                /* out: of the disk for long names, 0: none */
    char backup[20];            /* out: what the old ASSIGN.SYS is called now */
    short first;                /* put us in front of the others in AUTO */
} SETUP;

/* all of these give NULL, or what is wrong */
const char *setup_check(SETUP *s);
const char *setup_run(SETUP *s);
/* the first program in AUTO that SpriNT has to come before, or NULL */
const char *setup_rival(SETUP *s);

int setup_autos(SETUP *s, char *list, int size);        /* fills the list above; how many */
int setup_assign(SETUP *s);     /* 1: there is an ASSIGN.SYS that is not ours */

long setup_need(SETUP *s);      /* KB */
long setup_free(int drive);     /* KB */
long drive_map(void);           /* bit 0 is A: */
int there(const char *path);    /* 0 no, 1 a file, 2 a folder */

/* the window: what is going on, and how much of 1000.  0: stop */
int show_step(const char *what, long done);
#endif

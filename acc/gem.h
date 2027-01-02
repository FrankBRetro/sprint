/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * gem.h - the AES, VDI, GEMDOS and XBIOS calls the small accessories need.
 * Built with -mshort: int is 16 bits, as in the CPX interface.
 */
#ifndef ACC_GEM_H
#define ACC_GEM_H

typedef short WORD;
typedef unsigned short UWORD;
typedef unsigned char UBYTE;

#ifdef __SPRINT64__                      /* a native program of SpriNTtoMac: see its native/acc */
#include <string.h>
#include <stdlib.h>
#include "acc64.h"
#define OUTS 280                        /* what a call of the VDI can give back: the library there takes all of it */
#define PTSOUTS 32
#undef NULL
typedef int LONG;                       /* 32 bits in files and in messages */
#define TURNED(v)   ((LONG)__builtin_bswap32((unsigned int)(v)))       /* the machine has the highest byte first */
#define TURN(p, n)  acc_turn(p, (n) / 2)        /* so many bytes of words, there and back */
#else
typedef long LONG;
#define TURNED(v)   (v)
#define TURN(p, n)  do { } while (0)
#endif
#define NULL ((void *)0)
#ifndef OUTS
#define OUTS 57
#define PTSOUTS 12
#endif
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

typedef struct { WORD g_x, g_y, g_w, g_h; } GRECT;

typedef struct
{
    char *te_ptext, *te_ptmplt, *te_pvalid;
    WORD te_font, te_fontid, te_just, te_color, te_fontsize, te_thickness;
    WORD te_txtlen, te_tmplen;
} TEDINFO;

typedef struct
{
    WORD *ib_pmask, *ib_pdata;
    char *ib_ptext;
    WORD ib_char, ib_xchar, ib_ychar, ib_xicon, ib_yicon, ib_wicon, ib_hicon;
    WORD ib_xtext, ib_ytext, ib_wtext, ib_htext;
} ICONBLK;

typedef struct { WORD *bi_pdata; WORD bi_wb, bi_hl, bi_x, bi_y, bi_color; } BITBLK;

typedef struct
{
    WORD ob_next, ob_head, ob_tail;
    UWORD ob_type, ob_flags, ob_state;
    union
    {
        long index;
        char *string;
        TEDINFO *ted;
        ICONBLK *icon;
        BITBLK *bit;
        void *ptr;
    } ob_spec;
    WORD ob_x, ob_y, ob_width, ob_height;
} OBJECT;

typedef struct { WORD x, y, buttons, kstate; } MRETS;
typedef struct { WORD m_out, m_x, m_y, m_w, m_h; } MOBLK;

#define G_BOX       20
#define G_TEXT      21
#define G_BOXTEXT   22
#define G_IMAGE     23
#define G_IBOX      25
#define G_BUTTON    26
#define G_BOXCHAR   27
#define G_STRING    28
#define G_FTEXT     29
#define G_FBOXTEXT  30
#define G_ICON      31
#define G_TITLE     32

#define SELECTABLE  0x0001
#define DEFAULT     0x0002
#define EXIT        0x0004
#define EDITABLE    0x0008
#define RBUTTON     0x0010
#define LASTOB      0x0020
#define TOUCHEXIT   0x0040
#define HIDETREE    0x0080
#define FL3DBAK     0x0400

#define SELECTED    0x0001
#define CHECKED     0x0004
#define DISABLED    0x0008
#define SHADOWED    0x0020

#define NAME        0x0001
#define CLOSER      0x0002
#define MOVER       0x0008

#define MU_KEYBD    0x0001
#define MU_BUTTON   0x0002
#define MU_M1       0x0004
#define MU_M2       0x0008
#define MU_MESAG    0x0010
#define MU_TIMER    0x0020

#define WM_REDRAW   20
#define WM_TOPPED   21
#define WM_CLOSED   22
#define WM_MOVED    28
#define AC_OPEN     40
#define AC_CLOSE    41
#define AP_TERM     50

#define WF_NAME         2
#define WF_WORKXYWH     4
#define WF_CURRXYWH     5
#define WF_TOP          10
#define WF_FIRSTXYWH    11
#define WF_NEXTXYWH     12
#define WF_DCOLOR       19

#define END_UPDATE  0
#define BEG_UPDATE  1
#define END_MCTRL   2
#define BEG_MCTRL   3

#define M_OFF       256
#define M_ON        257
#define M_SAVE      258
#define M_RESTORE   259

typedef struct { char system[21], attr; unsigned short time, date; long size; char name[14]; } DTABUF;

extern WORD is_app;             /* 0: started as an accessory */
extern WORD aes_global[15];
#define ap_id   (aes_global[2])

long gemdos(int fn, ...);
long xbios(int fn, ...);

#define Fsetdta(d)          gemdos(0x1a, (void *)(d))
#define Fgetdta()           ((void *)gemdos(0x2f))
#define Dgetdrv()           ((int)gemdos(0x19))
#define Fcreate(n, a)       gemdos(0x3c, (const char *)(n), (int)(a))
#define Fopen(n, m)         gemdos(0x3d, (const char *)(n), (int)(m))
#define Fclose(h)           gemdos(0x3e, (int)(h))
#define Fread(h, n, b)      gemdos(0x3f, (int)(h), (long)(n), (void *)(b))
#define Fwrite(h, n, b)     gemdos(0x40, (int)(h), (long)(n), (const void *)(b))
#define Fseek(o, h, m)      gemdos(0x42, (long)(o), (int)(h), (int)(m))
#define Malloc(n)           ((void *)gemdos(0x48, (long)(n)))
#define Mfree(p)            gemdos(0x49, (void *)(p))
#define Fsfirst(n, a)       ((int)gemdos(0x4e, (const char *)(n), (int)(a)))
#define Fsnext()            ((int)gemdos(0x4f))
#define Finstat(h)          gemdos(0x105, (int)(h))
#define Supexec(f)          xbios(38, (void *)(f))

/* the general form of an AES call: values in aes_in[], results in aes_out[] */
extern WORD aes_in[16], aes_out[16];
extern const void *aes_ain[8];
WORD aes(WORD op, WORD nin, WORD nout, WORD nain);

/* SpriNT's AES: workspaces.  0 with any other */
#define WSO_MOVE    3
#define WSO_FOLLOW  4
WORD ws_mine(WORD *count);          /* our number, and how many there are */
WORD ws_call(WORD op, WORD n);

WORD appl_init(void);
WORD appl_exit(void);
WORD menu_register(WORD id, const char *name);
WORD evnt_mesag(WORD *msg);
WORD evnt_timer(long ms);
WORD evnt_multi(WORD mask, WORD clicks, const MOBLK *m1, const MOBLK *m2, WORD *msg, long ms,
                MRETS *m, WORD *key, WORD *nclicks);
WORD form_alert(WORD def, const char *str);
void root_env(char *path);              /* path stays as it is without one; 48 bytes */
WORD form_keybd(OBJECT *tree, WORD obj, WORD nxt, WORD key, WORD *newobj, WORD *newkey);
WORD form_button(OBJECT *tree, WORD obj, WORD clicks, WORD *newobj);
WORD objc_draw(OBJECT *tree, WORD start, WORD depth, const GRECT *clip);
WORD objc_find(OBJECT *tree, WORD start, WORD depth, WORD x, WORD y);
WORD objc_offset(OBJECT *tree, WORD obj, WORD *x, WORD *y);
WORD objc_edit(OBJECT *tree, WORD obj, WORD ch, WORD *idx, WORD kind);
WORD graf_handle(WORD *cw, WORD *ch, WORD *bw, WORD *bh);
WORD graf_mouse(WORD form, void *mf);
void graf_mkstate(MRETS *m);
WORD evnt_mouse(WORD down, WORD x, WORD y, long ms, MRETS *m);
extern WORD mouse_key;          /* 0: evnt_mouse() also waits for a key, and puts it here */
WORD wind_create(WORD kind, const GRECT *r);
WORD wind_open(WORD w, const GRECT *r);
WORD wind_close(WORD w);
WORD wind_delete(WORD w);
WORD wind_get(WORD w, WORD field, GRECT *r);
WORD wind_set(WORD w, WORD field, WORD a, WORD b, WORD c, WORD d);
WORD wind_name(WORD w, const char *name);
WORD wind_update(WORD how);
WORD wind_calc(WORD type, WORD kind, const GRECT *in, GRECT *out);

/* the VDI: only what a pop-up needs to save the screen under it */
WORD v_open(void);
void v_close(WORD h);
typedef struct { void *addr; WORD w, h, wdwidth, stand, planes, r1, r2, r3; } MFDB;
void vro_cpyfm(WORD h, WORD mode, WORD *pxy, MFDB *src, MFDB *dst);
WORD v_planes(WORD h);
WORD v_colours(WORD from, WORD to);     /* the colours of a workstation for another one */

/* strings and memory */
#ifndef __SPRINT64__
WORD strlen(const char *s);
char *strcpy(char *d, const char *s);
char *strcat(char *d, const char *s);
void *memset(void *d, int c, unsigned long n);
void *memcpy(void *d, const void *s, unsigned long n);
#endif

WORD getcookie(long id, long *value);
WORD rc_intersect(const GRECT *a, GRECT *b);

void gem_main(void);

#endif

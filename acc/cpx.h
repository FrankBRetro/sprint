/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * cpx.h - the interface between a control panel and its extensions (CPX), as
 * far as the binary layout goes.  int is 16 bits, and all arguments are
 * passed on the stack.
 */
#ifndef ACC_CPX_H
#define ACC_CPX_H

#include "gem.h"

typedef void (*UPDATE)(void);

/* what each .CPX file starts with; a normal program file follows */
typedef struct
{
    UWORD magic;                /* 100 */
    UWORD flags;
    long id;
    UWORD version;
    char i_text[14];
    WORD icon[48];              /* 32 x 24 */
    WORD i_color;
    char title[18];
    WORD t_color;
    char buffer[64];            /* kept while the panel runs */
    char reserved[306];
} CPXHEAD;

#define CPX_MAGIC       100
#define CPX_SETONLY     1
#define CPX_BOOTINIT    2
#define CPX_RESIDENT    4

typedef struct { WORD dummy; WORD *image; } IMDOPE;

/* the panel's services */
typedef struct
{
    WORD handle;
    WORD booting;
    WORD reserved;
    WORD skip_fix;
    void *reserve1, *reserve2;
    void (*rsh_fix)(int nobs, int nfrstr, int nfrimg, int ntree, OBJECT *obj, TEDINFO *ted,
                    char **str, ICONBLK *icon, BITBLK *bit, long *frstr, long *frimg,
                    long *trindex, IMDOPE *imdope);
    void (*rsh_obfix)(OBJECT *tree, int obj);
    int (*popup)(char **items, int n, int def, int font, const GRECT *button, const GRECT *world);
    void (*sl_size)(OBJECT *tree, int base, int slider, int n, int visible, int dir, int minsize);
    void (*sl_x)(OBJECT *tree, int base, int slider, int value, int lo, int hi, UPDATE f);
    void (*sl_y)(OBJECT *tree, int base, int slider, int value, int lo, int hi, UPDATE f);
    void (*sl_arrow)(OBJECT *tree, int base, int slider, int obj, int inc, int lo, int hi,
                     WORD *var, int dir, UPDATE f);
    void (*sl_dragx)(OBJECT *tree, int base, int slider, int lo, int hi, WORD *var, UPDATE f);
    void (*sl_dragy)(OBJECT *tree, int base, int slider, int lo, int hi, WORD *var, UPDATE f);
    int (*xform_do)(OBJECT *tree, int field, WORD *msg);
    GRECT *(*first_rect)(GRECT *r);
    GRECT *(*next_rect)(void);
    void (*set_mask)(int mask, MOBLK *m1, MOBLK *m2, long ms);
    int (*alert)(int id);
    int (*save)(void *p, long n);
    void *(*get_buffer)(void);
    int (*getcookie)(long id, long *value);
    WORD country;
    void (*mfsave)(int save, void *mf);
} XCPB;

/* the extension's functions; NULL: none */
typedef struct
{
    int (*call)(GRECT *work);
    void (*draw)(GRECT *clip);
    void (*wmove)(GRECT *work);
    void (*timer)(WORD *quit);
    void (*key)(int kstate, int key, WORD *quit);
    void (*button)(MRETS *m, int clicks, WORD *quit);
    void (*m1)(MRETS *m, WORD *quit);
    void (*m2)(MRETS *m, WORD *quit);
    int (*hook)(int ev, WORD *msg, MRETS *m, WORD *key, WORD *clicks);
    void (*close)(int ok);
} CPXINFO;

#define VERTICAL    0
#define CT_KEY      53

#endif

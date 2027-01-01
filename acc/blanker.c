/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * blanker.c - BLANKER.CPX: a dark screen when nobody is there.
 *
 * BLANKER.PRG (boot/blanker.c) does it, and we have it with us: the tick puts
 * it into the AUTO folder, SpriNT's if that runs, else the one of TOS.  In
 * memory we find its settings by what is in front of its VBL routine.
 */
#include "kit.h"
#include "../boot/blanker.h"

#define Fdelete(p)      gemdos(0x41, (char *)(p))
#define Fattrib(p)      gemdos(0x43, (char *)(p), 0, 0)
#define Dcreate(p)      gemdos(0x39, (char *)(p))

__asm__(
"       .text\n"
"       .even\n"
"       .globl  _prg,_prg_end\n"
"_prg:  .incbin \"../boot/blanker.prg\"\n"
"_prg_end:\n"
"       .even\n");
extern const char prg[], prg_end[];

typedef struct
{
    WORD magic;
    WORD on, minutes;
} SETTINGS;
K_FITS(SETTINGS);
#define MAGIC   0x5342

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;

enum
{
    ROOT,
    ON,
    T_MIN, M_LESS, M_BASE, M_KNOB, M_MORE,
    TRY,
    AUTO, NOTE, STATE,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted;
static char m_text[8], file[80], state[32];
static volatile BLANKER *there; /* in memory */
static WORD had, chip;


static void build(void)
{
    k_text(&ted, m_text);
    k_page(tree);
    k_obj(tree, ON, ROOT, G_BUTTON, SELECTABLE, "Blank the screen", 8, 10, 240, 16);
    k_slider(tree, T_MIN, 36, "After, min", &ted);
    k_obj(tree, TRY, ROOT, G_BUTTON, SELECTABLE | TOUCHEXIT, "Now", 104, 62, 144, 16);
    k_obj(tree, AUTO, ROOT, G_BUTTON, SELECTABLE, "Blanker in AUTO", 8, 90, 240, 16);
    k_obj(tree, NOTE, ROOT, G_STRING, 0, "works from the next start on", 16, 108, 224, 16);
    k_obj(tree, STATE, ROOT, G_STRING, 0, state, 8, 128, 240, 16);
    k_buttons(tree, SAVE);
}


/* in supervisor mode */
static long find(void)
{
    long **q = *(long ***)0x456;
    WORD i, n = *(WORD *)0x454;

    there = NULL;
    for (i = 0; i < n; i++)
        if (q[i] && !((long)q[i] & 1) && (q[i][-3] == 0x58425241L) && (q[i][-2] == 0x53426C6BL))
            there = (volatile BLANKER *)q[i][-1];
    file[0] = 'A' + *(WORD *)0x446;

    return 0;
}

static long put(void)
{
    there->minutes = now.minutes;
    there->on = now.on;

    return 0;
}

static long in_a_second(void)
{
    there->now = *(volatile long *)0x4ba + 300;

    return 0;
}


static void look(void)
{
    long v = 0;

    x->getcookie(0x5F4D4348L, &v);                          /* _MCH */
    chip = (v >> 16) > 1;
    strcpy(file, "C:");
    Supexec(find);
    if (x->getcookie(0x53707254L, &v))                      /* SprT */
        root_env(file);
    strcpy(file + strlen(file), "\\AUTO\\BLANKER.PRG");
    had = Fattrib(file) >= 0;
}


static void read_system(SETTINGS *s)
{
    look();
    s->magic = MAGIC;
    s->on = there ? there->on : (saved.magic == MAGIC) ? saved.on : 1;
    s->minutes = there ? there->minutes : (saved.magic == MAGIC) ? saved.minutes : 5;
}


static void set_system(const SETTINGS *s)
{
    now = *s;
    if (there)
        Supexec(put);
}


static void show(void)
{
    char *e = k_number(m_text, now.minutes);

    *e = '\0';
}


static void to_form(void)
{
    k_put(tree, T_MIN, now.minutes, 1, 60, show);
    k_state(tree, ON, now.on);
    k_state(tree, AUTO, had);
    k_state(tree, TRY, 0);
    tree[TRY].ob_state &= ~DISABLED;
    tree[AUTO].ob_state &= ~DISABLED;
    if (!there)
        tree[TRY].ob_state |= DISABLED;
    if (chip && !had)
        tree[AUTO].ob_state |= DISABLED;
    strcpy(state, chip ? "For the ST and STE only" : there ? "It is in memory" : "It is not in memory");
}


static WORD change_file(WORD on)
{
    long n = prg_end - prg, r;
    WORD h, i;

    if (!on)
        return Fdelete(file) == 0;
    i = strlen(file) - 12;
    file[i] = '\0';
    Dcreate(file);                          /* (it mostly is there) */
    file[i] = '\\';
    h = (WORD)Fcreate(file, 0);
    if (h < 0)
        return 0;
    r = Fwrite(h, n, prg);
    Fclose(h);
    if (r == n)
        return 1;
    Fdelete(file);

    return 0;
}


static void other(WORD o)
{
    if (IS_SLIDER(o, T_MIN))
        k_slide(tree, T_MIN, o, &now.minutes, 1, 60, 5, show);
    else if ((o == TRY) && there)
    {
        k_state(tree, TRY, 0);
        k_redraw(tree, TRY);
        Supexec(in_a_second);
    }
}


static WORD ok(void)
{
    WORD on = (tree[AUTO].ob_state & SELECTED) != 0;

    now.on = (tree[ON].ob_state & SELECTED) != 0;
    if (there)
        Supexec(put);
    before = now;
    if (on != had)
    {
        if (!change_file(on))
        {
            form_alert(1, "[1][The AUTO folder|cannot be written.][ OK ]");
            return 0;
        }
        had = on;
    }

    return 1;
}


static void cancel(void)
{
    set_system(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [ON] = "When nobody is there",
    [M_KNOB] = "Without a key or the mouse",
    [TRY] = "Try it: any key ends it",
    [AUTO] = "BLANKER.PRG does the work",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    k_who();
    read_system(&now);
    before = now;
    to_form();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &now, sizeof(now));
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;

    x = xcpb;
    if (x->booting)
    {
        if (saved.magic == MAGIC)
        {
            look();
            set_system(&saved);
        }
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

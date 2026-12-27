/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * sprint.c - SPRINT.CPX: what can be set in the kernel while it runs
 * (GEMDOS 0x1f6, spr_setting() in src/sched.c).  Save makes the panel set it
 * again when the system starts: it counts more than SPRINT.CNF then.
 */
#include "kit.h"

#define spr_setting(w, v)   gemdos(0x1f6, (int)(w), (int)(v))
#define spr_free()          gemdos(0x1f5)
#define SET_VERSION 0
#define SET_SLICES  1
#define SET_PREEMPT 3
#define SET_DEBUG   4
#define SET_CPUS    5
#define SET_MAXCPUS 6

#define MAGIC   0x5352

typedef struct
{
    WORD magic;
    WORD slices;                /* in 5 ms */
    WORD preempt;
    WORD debug;
    WORD cpus;                  /* SpriNTtoMac: how many are used, 0: all */
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;          /* the start of DATA: see cpxstart.S */
static SETTINGS now, before;

enum
{
    ROOT,
    T_SLICE, S_LESS, S_BASE, S_KNOB, S_MORE,
    H1, H2,
    PREEMPT,
    T_LOG, LOG,
    T_CPUS, C_LESS, C_BASE, C_KNOB, C_MORE,
    INFO,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted[3];
static WORD most;               /* processors */
static char s_text[8], c_text[8], log_text[12], info[36];
static char *logs[4] = { "  Nothing  ", "  Normal   ", "  More     ", "  All calls" };


static void build(void)
{
    k_text(ted, s_text);
    k_text(ted + 1, log_text);
    k_page(tree);
    k_slider(tree, T_SLICE, 8, "Time slice", ted);
    k_obj(tree, H1, ROOT, G_STRING, 0, "Short: quick answers.", 8, 30, 240, 16);
    k_obj(tree, H2, ROOT, G_STRING, 0, "Long: more work gets done.", 8, 46, 240, 16);
    k_obj(tree, PREEMPT, ROOT, G_BUTTON, SELECTABLE, "Interrupt system calls", 8, 72, 240, 16);
    k_obj(tree, T_LOG, ROOT, G_STRING, 0, "Messages", 8, 100, 88, 16);
    k_popbutton(tree, LOG, ted + 1, 104, 100, 140);
    k_text(ted + 2, c_text);
    k_slider(tree, T_CPUS, 50, "Processors", ted + 2);
    k_obj(tree, INFO, ROOT, G_STRING, 0, info, 8, 126, 240, 16);
    k_buttons(tree, SAVE);
}


static WORD there(void)
{
    long v = spr_setting(SET_VERSION, -1);

    return (v > 0) && (v < 0x1000);
}


static void read_system(SETTINGS *s)
{
    s->magic = MAGIC;
    s->slices = spr_setting(SET_SLICES, -1);
    s->preempt = spr_setting(SET_PREEMPT, -1);
    s->debug = spr_setting(SET_DEBUG, -1);
    most = spr_setting(SET_MAXCPUS, -1);        /* an older kernel has an error for us */
    s->cpus = (most > 1) ? spr_setting(SET_CPUS, -1) : 0;
}


static void set_system(const SETTINGS *s)
{
    spr_setting(SET_SLICES, s->slices);
    spr_setting(SET_PREEMPT, s->preempt);
    spr_setting(SET_DEBUG, s->debug);
    if (s->cpus > 0)
        spr_setting(SET_CPUS, s->cpus);
}


static void show_slice(void)
{
    char *p = k_number(s_text, now.slices * 5);

    strcpy(p, " ms");
}


static void show_cpus(void)
{
    k_number(c_text, now.cpus);
}


static void show_info(void)
{
    WORD v = spr_setting(SET_VERSION, -1);
    char *p;

    strcpy(info, "SpriNT ");
    p = k_number(info + 7, v >> 8);
    *p++ = '.';
    p = k_number(p, (v >> 4) & 15);
    strcpy(p, ", ");
    p = k_number(p + 2, (WORD)(spr_free() / 1024));
    strcpy(p, " KB free");
}


static void to_form(void)
{
    WORD i;

    /* where there is only one, two lines of help are in this place */
    for (i = T_CPUS; i <= C_MORE; i++)
    {
        tree[i].ob_flags &= ~HIDETREE;
        if (most <= 1)
            tree[i].ob_flags |= HIDETREE;
    }
    tree[H2].ob_flags &= ~HIDETREE;
    if (most > 1)
    {
        tree[H2].ob_flags |= HIDETREE;
        k_put(tree, T_CPUS, now.cpus, 1, most, show_cpus);
    }
    k_put(tree, T_SLICE, now.slices, 1, 20, show_slice);
    k_state(tree, PREEMPT, now.preempt);
    k_label(log_text, logs[now.debug & 3]);
    show_info();
}


static void other(WORD o)
{
    if (IS_SLIDER(o, T_SLICE))
        k_slide(tree, T_SLICE, o, &now.slices, 1, 20, 2, show_slice);
    else if (IS_SLIDER(o, T_CPUS))
        k_slide(tree, T_CPUS, o, &now.cpus, 1, most, 1, show_cpus);
    else if (o == LOG)
    {
        now.debug = k_popup(tree, o, logs, 4, now.debug);
        k_label(log_text, logs[now.debug & 3]);
        k_redraw(tree, o);
    }
}


static WORD ok(void)
{
    now.preempt = tree[PREEMPT].ob_state & SELECTED;
    set_system(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    set_system(&before);
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [S_BASE] = "Then another program's turn",
    [PREEMPT] = "No program holds up others",
    [LOG] = "What goes into the log file",
    [C_BASE] = "How many programs run at once",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    if (!there())
    {
        form_alert(1, "[1][This is for SpriNT:|another system is running.][ OK ]");
        return 0;
    }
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
        if ((saved.magic == MAGIC) && there())
            set_system(&saved);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

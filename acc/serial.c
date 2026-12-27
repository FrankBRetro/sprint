/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * serial.c - SERIAL.CPX: the serial ports.
 *
 * The flow control cannot be read back, nor the speed before TOS 1.04, so
 * both are remembered in the buffer that the panel keeps for each extension.
 */
#include "kit.h"

#define Rsconf(b, f, u, r, t, s) \
    xbios(15, (int)(b), (int)(f), (int)(u), (int)(r), (int)(t), (int)(s))
#define Bconmap(d)      xbios(44, (int)(d))

#define MAGIC   0x5332
#define PORTS   4

typedef struct
{
    WORD baud, flow, ucr;       /* as in Rsconf() */
} PORT;

typedef struct
{
    WORD magic;
    WORD port;                  /* the one that AUX: is */
    WORD set;                   /* bit n: port n has been set */
    PORT p[PORTS];
} SETTINGS;
K_FITS(SETTINGS);

extern SETTINGS saved;
static SETTINGS now, before;
static WORD nports;             /* 0: no Bconmap() */

enum
{
    ROOT,
    T_PORT, B_PORT, T_BAUD, B_BAUD, T_PARITY, B_PARITY, T_BITS, B_BITS, T_STOP, B_STOP,
    T_FLOW, B_FLOW,
    SAVE, OK, CANCEL,
    NOBJ
};

static OBJECT tree[NOBJ];
static TEDINFO ted[6];
static char text[6][12];

static char *ports[PORTS] = { "  Modem 1  ", "  Modem 2  ", "  Serial 1 ", "  Serial 2 " };
static char *bauds[16] =
{
    "  19200 ", "  9600  ", "  4800  ", "  3600  ", "  2400  ", "  2000  ", "  1800  ", "  1200  ",
    "  600   ", "  300   ", "  200   ", "  150   ", "  134   ", "  110   ", "  75    ", "  50    "
};
static char *parities[3] = { "  None ", "  Odd  ", "  Even " };
static char *bits[4] = { "  8 ", "  7 ", "  6 ", "  5 " };
static char *stops[3] = { "  1   ", "  1.5 ", "  2   " };
static char *flows[4] = { "  None     ", "  Xon/Xoff ", "  RTS/CTS  ", "  Both     " };


/* the UCR register: 1 ss pp bb 0 ... parity: bit 2 on, bit 1 even */
#define UCR(par, bit, stop) \
    (0x80 | ((bit) << 5) | (((stop) + 1) << 3) | ((par) ? 4 : 0) | (((par) == 2) ? 2 : 0))
#define U_PARITY(u)     (((u) & 4) ? (((u) & 2) ? 2 : 1) : 0)
#define U_BITS(u)       (((u) >> 5) & 3)
#define U_STOP(u)       ((((u) >> 3) & 3) ? (((u) >> 3) & 3) - 1 : 0)


static WORD tos_version(void)
{
    static long version;
    extern long read_version(void);

    if (!version)
        version = Supexec(read_version);
    return (WORD)version;
}

long read_version(void)
{
    UBYTE *os = *(UBYTE **)0x4f2;

    return *(UWORD *)(os + 2);
}


static void find_ports(void)
{
    struct { void *table; WORD n; } *map;

    nports = 0;
    if (Bconmap(0) != 0)                    /* not there: the function's own number */
        return;
    map = (void *)Bconmap(-2);
    if (map && ((long)map > 0))
        nports = min(map->n, PORTS);
    if (nports == 3)                        /* no TT's own: Mega STE, Falcon */
        ports[2] = ports[3];
}


/* the port that is AUX: now */
static void read_port(PORT *p, const PORT *kept)
{
    long r;
    WORD b = -1;

    if (tos_version() >= 0x0104)
        b = (WORD)Rsconf(-2, -1, -1, -1, -1, -1);
    p->baud = ((b >= 0) && (b < 16)) ? b : kept ? kept->baud : 1;
    r = Rsconf(-1, -1, -1, -1, -1, -1);
    p->ucr = (WORD)(r >> 24) & 0xfe;
    if (!(p->ucr & 0x18))
        p->ucr = 0x88;
    p->flow = kept ? kept->flow : 0;
}


static void set_port(const PORT *p)
{
    Rsconf(p->baud, p->flow, p->ucr, -1, -1, -1);
}


static void read_system(SETTINGS *s)
{
    const SETTINGS *b = x->get_buffer();
    WORD i, n = max(nports, 1), now_port = 0;

    if (b->magic != MAGIC)
        b = NULL;
    if (nports)
        now_port = (WORD)Bconmap(-1) - 6;
    memset(s, 0, sizeof(SETTINGS));
    s->magic = MAGIC;
    for (i = 0; i < n; i++)
    {
        if (nports)
            Bconmap(6 + i);
        read_port(&s->p[i], (b && (b->set & (1 << i))) ? &b->p[i] : NULL);
    }
    if (nports)
        Bconmap(6 + now_port);
    s->port = ((now_port >= 0) && (now_port < n)) ? now_port : 0;
    s->set = b ? b->set : 0;
}


/* leaves the ports alone that nobody has changed */
static void set_system(const SETTINGS *s)
{
    WORD i, n = max(nports, 1);

    for (i = 0; i < n; i++)
    {
        if (!(s->set & (1 << i)))
            continue;
        if (nports)
            Bconmap(6 + i);
        set_port(&s->p[i]);
    }
    if (nports)
        Bconmap(6 + min(s->port, n - 1));
    memcpy(x->get_buffer(), s, sizeof(SETTINGS));
}


/* ---- the page ----------------------------------------------------------- */

static void build(void)
{
    static char *title[5] = { "Port", "Speed (baud)", "Parity", "Bits/character", "Stop bits" };
    WORD i;

    for (i = 0; i < 6; i++)
        k_text(ted + i, text[i]);
    k_page(tree);
    for (i = 0; i < 5; i++)
    {
        k_obj(tree, T_PORT + 2 * i, ROOT, G_STRING, 0, title[i], 16, 8 + i * 23, 112, 16);
        k_popbutton(tree, B_PORT + 2 * i, ted + i, 144, 8 + i * 23, 96);
    }
    k_obj(tree, T_FLOW, ROOT, G_STRING, 0, "Flow control", 16, 123, 96, 16);
    k_popbutton(tree, B_FLOW, ted + 5, 144, 123, 96);
    k_buttons(tree, SAVE);
    if (nports < 2)
    {
        tree[B_PORT].ob_flags &= ~TOUCHEXIT;
        tree[B_PORT].ob_state |= DISABLED;
    }
}


static void to_form(void)
{
    const PORT *p = &now.p[now.port];

    k_label(text[0], ports[now.port]);
    k_label(text[1], bauds[p->baud]);
    k_label(text[2], parities[U_PARITY(p->ucr)]);
    k_label(text[3], bits[U_BITS(p->ucr)]);
    k_label(text[4], stops[U_STOP(p->ucr)]);
    k_label(text[5], flows[p->flow]);
}


static void other(WORD o)
{
    PORT *p = &now.p[now.port];
    WORD par = U_PARITY(p->ucr), bit = U_BITS(p->ucr), stop = U_STOP(p->ucr);

    if (o == B_PORT)
    {
        now.port = k_popup(tree, o, ports, nports, now.port);
        to_form();
        k_redraw(tree, ROOT);
        return;
    }
    if (o == B_BAUD)
        p->baud = k_popup(tree, o, bauds, 16, p->baud);
    else if (o == B_PARITY)
        par = k_popup(tree, o, parities, 3, par);
    else if (o == B_BITS)
        bit = k_popup(tree, o, bits, 4, bit);
    else if (o == B_STOP)
        stop = k_popup(tree, o, stops, 3, stop);
    else if (o == B_FLOW)
        p->flow = k_popup(tree, o, flows, 4, p->flow);
    p->ucr = UCR(par, bit, stop);
    now.set |= 1 << now.port;
    to_form();
    k_redraw(tree, o);
}


static WORD ok(void)
{
    set_system(&now);
    before = now;

    return 1;
}


static void cancel(void)
{
    /* nothing has been set yet */
}


/* where the panel has a look (kit.h): what the things are for, at most 29 letters */
static const char *const hints[NOBJ] =
{
    [B_PORT] = "The settings are for this one", [B_BAUD] = "Bits in a second",
    [B_FLOW] = "How the other side says: wait",
    [SAVE] = "Also for the next start",
};


static int call(GRECT *work)
{
    k_hints = hints;
    read_system(&now);
    before = now;
    to_form();

    return k_run(tree, work, SAVE, other, ok, cancel, &saved, &now, sizeof(now));
}


CPXINFO *cpx_init(XCPB *xcpb)
{
    static CPXINFO info;

    x = xcpb;
    find_ports();
    if (x->booting)
    {
        if (saved.magic == MAGIC)
            set_system(&saved);
        return (CPXINFO *)1L;
    }
    if (!x->skip_fix)
        build();
    info.call = call;

    return &info;
}

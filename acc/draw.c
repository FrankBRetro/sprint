/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * draw.c - see draw.h
 */
#include "draw.h"

void vdi_trap(void *pb);
WORD vq_gdos(void);                     /* -2: none */

static WORD ctl[12], in[80], out[OUTS], pin[8], pout[PTSOUTS];


static void vdi(WORD op, WORD h, WORD npts, WORD nin, WORD *pts)
{
    void *pb[5];

    pb[0] = ctl;
    pb[1] = in;
    pb[2] = pts;
    pb[3] = out;
    pb[4] = pout;
    ctl[0] = op;
    ctl[1] = npts;
    ctl[3] = nin;
    ctl[5] = 0;
    ctl[6] = h;
    vdi_trap(pb);
}


/* ---- pictures ---- */

WORD pic_new(PIC *p, WORD w, WORD h)
{
    p->w = w;
    p->h = h;
    p->line = (w + 15) & ~15;
    p->pix = Malloc((long)p->line * h * sizeof(ULONG));
    if (!p->pix)
        return 0;
    pic_box(p, 0, 0, w, h, 0);
    return 1;
}


void pic_box(PIC *p, WORD x, WORD y, WORD w, WORD h, ULONG colour)
{
    ULONG *d;
    WORD i;

    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        h += y;
        y = 0;
    }
    w = min(w, p->w - x);
    h = min(h, p->h - y);
    for ( ; h > 0; h--, y++)
    {
        d = p->pix + (long)y * p->line + x;
        for (i = 0; i < w; i++)
            *d++ = PIXEL(colour);
    }
}


void pic_frame(PIC *p, WORD x, WORD y, WORD w, WORD h, ULONG light, ULONG dark)
{
    pic_box(p, x, y, w, 1, light);
    pic_box(p, x, y, 1, h, light);
    pic_box(p, x, y + h - 1, w, 1, dark);
    pic_box(p, x + w - 1, y, 1, h, dark);
}


void pic_show(WORD h, PIC *p, const GRECT *t, WORD x, WORD y, WORD planes)
{
    static UWORD line[1024];
    MFDB src, dst;
    WORD pxy[8], i, k;
    ULONG *s;

    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    src.addr = p->pix;
    src.w = p->line;
    src.h = p->h;
    src.wdwidth = p->line / 16;
    src.planes = planes;
#ifdef __SPRINT64__
    src.r1 = 0x4846;                    /* the highest byte of a dot first, as on an Atari */
#endif
    pxy[0] = t->g_x;
    pxy[1] = t->g_y;
    pxy[2] = t->g_x + t->g_w - 1;
    pxy[3] = t->g_y + t->g_h - 1;
    pxy[4] = x;
    pxy[5] = y;
    pxy[6] = x + t->g_w - 1;
    pxy[7] = y + t->g_h - 1;
    if (planes == 32)
    {
        vro_cpyfm(h, 3, pxy, &src, &dst);
        return;
    }
    if ((planes != 16) || (p->line > 1024))
        return;
    src.addr = line;
    src.h = 1;
    pxy[1] = pxy[3] = 0;
    for (i = 0; i < t->g_h; i++)
    {
        s = p->pix + (long)(t->g_y + i) * p->line;
        for (k = t->g_x; k < t->g_x + t->g_w; k++)
        {
            ULONG c = PIXEL(s[k]);

            line[k] = ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x001f);
#ifdef __SPRINT64__
            line[k] = __builtin_bswap16(line[k]);
#endif
        }
        pxy[5] = pxy[7] = y + i;
        vro_cpyfm(h, 3, pxy, &src, &dst);
    }
}


/* ---- the VDI ---- */

static WORD thousand(ULONG byte)
{
    return (WORD)(((byte & 0xff) * 1000 + 127) / 255);
}


void vd_colour(WORD h, WORD pen, ULONG c)
{
    in[0] = pen;
    in[1] = thousand(c >> 16);
    in[2] = thousand(c >> 8);
    in[3] = thousand(c);
    vdi(14, h, 0, 4, pin);
}


void vd_clip(WORD h, const GRECT *r)
{
    if (r)
    {
        pin[0] = r->g_x;
        pin[1] = r->g_y;
        pin[2] = r->g_x + r->g_w - 1;
        pin[3] = r->g_y + r->g_h - 1;
    }
    in[0] = r != NULL;
    vdi(129, h, 2, 1, pin);
}


void vd_box(WORD vh, WORD x, WORD y, WORD w, WORD h, WORD pen)
{
    if ((w <= 0) || (h <= 0))
        return;
    in[0] = 1;
    vdi(23, vh, 0, 1, pin);             /* vsf_interior: solid */
    in[0] = pen;
    vdi(25, vh, 0, 1, pin);
    pin[0] = x;
    pin[1] = y;
    pin[2] = x + w - 1;
    pin[3] = y + h - 1;
    vdi(114, vh, 2, 0, pin);            /* vr_recfl */
}


WORD vd_font(WORD h, WORD height)
{
    pin[0] = 0;
    pin[1] = height;
    vdi(12, h, 1, 0, pin);
    in[0] = 0;
    in[1] = 5;                          /* top of the cell */
    vdi(39, h, 0, 2, pin);
    in[0] = 2;                          /* transparent */
    vdi(32, h, 0, 1, pin);

    in[0] = 'M';
    vdi(116, h, 0, 1, pin);             /* vqt_extent */
    return pout[5] - pout[1];
}


void vd_text(WORD h, WORD x, WORD y, WORD pen, const char *s)
{
    WORD n;

    in[0] = pen;
    vdi(22, h, 0, 1, pin);
    for (n = 0; s[n] && (n < 80); n++)
        in[n] = (UBYTE)s[n];
    pin[0] = x;
    pin[1] = y;
    vdi(8, h, 1, n, pin);
}


static WORD has(const char *s, const char *word)
{
    WORD i;

    for ( ; *s; s++)
    {
        for (i = 0; word[i] && (s[i] == word[i]); i++)
            ;
        if (!word[i])
            return 1;
    }
    return 0;
}


/*
 * Is there a GDOS (d0 is still -2 without one), and which of its fonts is best for a list:
 * one without serifs, else a book face that is upright and not bold.
 */
static WORD best_font(WORD h)
{
    static WORD best = -1;
    char name[33];
    WORD i, k, n, id, worth, most = 0;

    if (best >= 0)
        return best;
    best = 0;
    if (vq_gdos() == -2)
        return 0;
    in[0] = 0;
    vdi(119, h, 0, 1, pin);             /* vst_load_fonts */
    n = out[0];
    for (i = 2; i <= n + 1; i++)
    {
        in[0] = i;
        vdi(130, h, 0, 1, pin);         /* vqt_name */
        id = out[0];
        for (k = 0; k < 32; k++)
            name[k] = (char)out[k + 1];
        name[32] = '\0';
        if (id <= 1)
            continue;
        worth = has(name, "Swiss") || has(name, "Helvetica") || has(name, "Sans") || has(name, "Humanist") ? 5 : has(name, "Charter") || has(name, "Dutch") ? 3 : 0;
        if (has(name, "Italic") || has(name, "Bold") || has(name, "Black") || has(name, "Mono"))
            worth = 0;
        if (worth > most)
        {
            most = worth;
            best = id;
        }
    }

    return best;
}


WORD vd_nicefont(WORD h, WORD points)
{
    WORD id = best_font(h), height;

    if (!id)
        return vd_font(h, 13);
    in[0] = 0;
    vdi(119, h, 0, 1, pin);             /* each workstation has to ask for them */
    in[0] = id;
    vdi(21, h, 0, 1, pin);
    in[0] = points;
    vdi(107, h, 0, 1, pin);             /* vst_point */
    height = pout[3];
    in[0] = 0;
    in[1] = 5;
    vdi(39, h, 0, 2, pin);
    in[0] = 2;
    vdi(32, h, 0, 1, pin);

    return height;
}


WORD vd_width(WORD h, const char *s)
{
    WORD n;

    for (n = 0; s[n] && (n < 80); n++)
        in[n] = (UBYTE)s[n];
    vdi(116, h, 0, n, pin);

    return pout[2] - pout[0];
}


/* ---- text ---- */

char *num(char *d, long n)
{
    char buf[12];
    WORD i = 0;

    do
        buf[i++] = '0' + (WORD)(n % 10);
    while ((n /= 10) > 0);
    while (i > 0)
        *d++ = buf[--i];
    *d = '\0';

    return d;
}


void kbytes(char *d, ULONG bytes)
{
    ULONG kb = (bytes + 1023) / 1024;

    if (kb < 1000)
    {
        strcpy(num(d, kb), " KB");
        return;
    }
    if (kb < 1000UL * 1024)
    {
        d = num(d, kb / 1024);
        *d++ = '.';
        d = num(d, (kb % 1024) * 10 / 1024);
        strcpy(d, " MB");
        return;
    }
    kb /= 1024;
    d = num(d, kb / 1024);
    *d++ = '.';
    d = num(d, (kb % 1024) * 10 / 1024);
    strcpy(d, " GB");
}


void knows_term(void)
{
    aes_in[0] = 9;                      /* shel_write() */
    aes_in[1] = 1;
    aes_in[2] = 0;
    aes_ain[0] = aes_ain[1] = 0;
    aes(121, 3, 1, 2);
}


/* ---- the kernel ---- */

WORD cpu_busy(BUSY *b)
{
    static CPUTIME seen[CPU_STEPS][MOST_CPUS];
    static WORD now, some;
    CPUTIME *a, *z;
    ULONG user, sys, all;
    WORD n, i;

    n = spr_list(0, seen[now], MOST_CPUS);
    n = min(n, MOST_CPUS);
    if (n <= 0)
        return 0;
    if (!some)
    {
        for (i = 1; i < CPU_STEPS; i++)
            memcpy(seen[i], seen[0], sizeof(seen[0]));
        some = 1;
    }
    z = seen[now];
    now = (now + 1) % CPU_STEPS;
    a = seen[now];
    for (i = 0; i < n; i++)
    {
        user = z[i].user - a[i].user;
        sys = z[i].sys - a[i].sys;
        all = user + sys + (z[i].idle - a[i].idle);
        b[i].user = all ? (WORD)(user * 1000 / all) : 0;
        b[i].sys = all ? (WORD)(sys * 1000 / all) : 0;
    }

    return n;
}

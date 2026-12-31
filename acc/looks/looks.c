/* From SpIDE's library (spasm/lib/looks.c), without its file windows. The control panel draws with it: see ../look.c.
 * The looks of other systems: Haiku, Windows 95, Amiga 1.3 and 3, the classic Macintosh and its Platinum, Mac OS X with Aqua, NeXTSTEP, RISC OS, MagiC. theme.c has them in its list if the project's
 * option "looks" is on; otherwise they are not in the program. All is drawn with a few filled boxes. Copyright (c) 2026 Francis C
 * Bullen. MIT licence. */
#include <formlow.h>

#define V app_vdi
enum { FACE, LIGHT_, DARK_, INK, MARGIN, DESK, A, B, C, D };
#define PEN(n) _look_pen[n]

static void fill(int x, int y, int w, int h, int color)
{
    GRECT r;
    if (w <= 0 || h <= 0)
    {
        return;
    }
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    vsf_color(V, color);
    vr_recfl(V, &r);
}

static void ready(void)
{
    vswr_mode(V, 1);
    vsf_perimeter(V, 0);
    vsf_interior(V, 1);
}

static void frame(int x, int y, int w, int h, int light, int dark)
{
    fill(x, y, w, 1, light);
    fill(x, y, 1, h, light);
    fill(x, y + h - 1, w, 1, dark);
    fill(x + w - 1, y, 1, h, dark);
}

/* half of the points in the one colour, half in white */
static void dots(int x, int y, int w, int h, int color)
{
    vsf_interior(V, 2);
    vsf_style(V, 4);
    fill(x, y, w, h, color);
    vsf_interior(V, 1);
}

/* a box with round corners; big: 4 points, otherwise 2 */
static void rounded(int x, int y, int w, int h, int big, int ink, int paper)
{
    static const char wide[] = { 4, 2, 1, 1 }, narrow[] = { 2, 1 };
    const char *in = big ? wide : narrow;
    int n = big ? 4 : 2, j, k;
    if (h < 2 * n + 1)
    {
        fill(x, y, w, h, paper);
        frame(x, y, w, h, ink, ink);
        return;
    }
    fill(x + in[0], y, w - 2 * in[0], 1, ink);
    fill(x + in[0], y + h - 1, w - 2 * in[0], 1, ink);
    for (j = 1; j < n; j++)
    {
        for (k = 0; k < 2; k++)
        {
            int row = k ? y + h - 1 - j : y + j, l = in[j - 1] - in[j];
            l = l < 1 ? 1 : l;
            fill(x + in[j], row, w - 2 * in[j], 1, paper);
            fill(x + in[j], row, l, 1, ink);
            fill(x + w - in[j] - l, row, l, 1, ink);
        }
    }
    fill(x, y + n, w, h - 2 * n, paper);
    fill(x, y + n, 1, h - 2 * n, ink);
    fill(x + w - 1, y + n, 1, h - 2 * n, ink);
}

static void disc(int x, int y, int w, int h, int color)
{
    vsf_color(V, color);
    v_ellipse(V, x + w / 2, y + h / 2, w / 2, h / 2);
}

/* a square for a tick or a dot, in the middle of the room for it. Letters of 8 lines: the points are twice as high as wide */
static void square(int *x, int *y, int *w, int *h, int most)
{
    int n = *h < most ? *h : most, wide = *h <= 8 ? 2 * n - 3 : n;
    *x += 1;
    *y += (*h - n) / 2;
    *w = wide;
    *h = n;
}

/* a tick: thick strokes, made of columns */
static void tick(int x, int y, int w, int h, int color)
{
    int i, n = w - 6, low = n / 3, unit = h > 8 ? 3 : 2;
    for (i = 0; i < n; i++)
    {
        int up = i < low ? low - i : i - low;
        up = h > 8 ? up : up / 2;
        fill(x + 3 + i, y + h - 3 - unit - up, 1, unit, color);
    }
}

/* a small folder: with a tab, or a drawer as the Amiga has them */
static int folder(int x, int y, int h, int edge, int paper, int drawer)
{
    int n = h > 8 ? 10 : 6, w = 13;
    if (!h)                                     /* only a question: is there one? */
    {
        return 1;
    }
    y += (h - n) / 2;
    fill(x, y + (drawer ? 0 : 2), w, n - (drawer ? 0 : 2), edge);
    if (!drawer)
    {
        fill(x + 1, y, 5, 2, edge);
        fill(x + 2, y + 1, 3, 1, paper);
    }
    fill(x + 1, y + (drawer ? 1 : 3), w - 2, n - (drawer ? 2 : 4), paper);
    if (drawer)
    {
        fill(x + 5, y + n / 2, 3, 1, edge);
        fill(x + 1, y + n / 2 - 2, w - 2, 1, edge);
    }
    return 1;
}

/* ---- Haiku ---- */

static void slope(int x, int y, int w, int h, int down)
{
    int a = h / 3;
    fill(x, y, w, h, PEN(FACE));
    fill(x, y, w, a, PEN(down ? B : A));
    fill(x, y + h - a, w, a, PEN(down ? A : B));
}

/* the knob of a slider and its arrows: square, and nowhere as dark as the track that they lie on */
static void knob(int x, int y, int w, int h, int on)
{
    fill(x, y, w, h, PEN(DARK_));
    fill(x + 1, y + 1, w - 2, h - 2, PEN(on ? B : FACE));
    if (on)
    {
        return;
    }
    if (h > w)
    {
        fill(x + 2, y + 2, (w - 4) / 2, h - 4, PEN(A));
    }
    else
    {
        fill(x + 2, y + 2, w - 4, (h - 4) / 2, PEN(A));
    }
    frame(x + 1, y + 1, w - 2, h - 2, PEN(LIGHT_), PEN(B));
}

static int haiku(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(DARK_), 6, 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                rounded(x - 2, y - 2, w + 4, h + 4, 0, PEN(DARK_), PEN(B));
            }
        case PT_TOOL:
            if (part == PT_TOOL && !on)         /* the bar behind it is there already */
            {
                return 1;
            }
            rounded(x, y, w, h, 0, state & PS_OFF ? PEN(B) : PEN(DARK_), PEN(FACE));
            slope(x + 1, y + 1, w - 2, h - 2, on);
            fill(x + 2, y + 1, w - 4, 1, on ? PEN(DARK_) : PEN(LIGHT_));
            return 1;
        case PT_KNOB:
        case PT_THUMB:
            knob(x, y, w, h, on);
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, PEN(DARK_), PEN(B));
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 13);
            fill(x, y, w, h, 0);
            frame(x, y, w, h, PEN(DARK_), PEN(DARK_));
            if (on)
            {
                int i, thick = h > 8 ? 2 : 1;
                for (i = 0; i < h - 6; i++)     /* its cross is blue */
                {
                    fill(x + 3 + i * (w - 6 - thick) / (h - 7), y + 3 + i, thick + 1, 1, PEN(C));
                    fill(x + w - 4 - thick - i * (w - 6 - thick) / (h - 7), y + 3 + i, thick + 1, 1, PEN(C));
                }
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            disc(x, y, w, h, PEN(DARK_));
            disc(x + 1, y + 1, w - 2, h - 2, 0);
            if (on)
            {
                disc(x + 3, y + 3, w - 6, h - 6, PEN(C));
            }
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(B), PEN(B));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                fill(x, y, w, 1, PEN(DARK_));
                frame(x, y, w, h, PEN(DARK_), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            rounded(x, y, w, h + 3, 0, PEN(DARK_), on ? PEN(FACE) : PEN(B));
            fill(x + 2, y + 1, w - 4, 1, on ? PEN(LIGHT_) : PEN(FACE));
            fill(x + (on ? 1 : 0), y + h, w - (on ? 2 : 0), 3, on ? PEN(FACE) : PEN(FACE));
            if (!on)
            {
                fill(x, y + h, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(B));
            frame(x, y, w, h, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_HEAD:
            slope(x, y, w, h, on);
            fill(x + w - 1, y, 1, h, PEN(DARK_));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            rounded(x, y - 1, w, h + 2, 0, PEN(DARK_), PEN(B));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(C));
            return 3;
        case PT_FOCUS:
            frame(x, y, w, h, PEN(C), PEN(C));
            return 1;
    }
    return 0;
}

/* ---- Windows 95 ---- */

static void raised(int x, int y, int w, int h)
{
    fill(x, y, w, h, PEN(FACE));
    frame(x, y, w, h, PEN(LIGHT_), PEN(INK));
    frame(x + 1, y + 1, w - 2, h - 2, PEN(MARGIN), PEN(DARK_));
}

static void sunken(int x, int y, int w, int h, int paper)
{
    fill(x, y, w, h, paper);
    frame(x, y, w, h, PEN(DARK_), PEN(LIGHT_));
    frame(x + 1, y + 1, w - 2, h - 2, PEN(INK), PEN(MARGIN));
}

static int windows(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(DARK_), 6, 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                frame(x - 1, y - 1, w + 2, h + 2, PEN(INK), PEN(INK));
            }
            if (on)
            {
                fill(x, y, w, h, PEN(FACE));
                frame(x, y, w, h, PEN(DARK_), PEN(DARK_));
                return 1;
            }
        case PT_KNOB:
        case PT_THUMB:
            raised(x, y, w, h);
            return 1;
        case PT_TOOL:
            fill(x, y, w, h, on ? PEN(MARGIN) : PEN(FACE));
            frame(x, y, w, h, PEN(on ? DARK_ : LIGHT_), PEN(on ? LIGHT_ : DARK_));
            return 1;
        case PT_FIELD:
            sunken(x, y, w, h, app_paper);
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 13);
            sunken(x, y, w, h, 0);
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            disc(x, y, w, h, PEN(LIGHT_));
            disc(x, y, w - 1, h - 1, PEN(DARK_));
            disc(x + 1, y + 1, w - 2, h - 2, 0);
            if (on)
            {
                disc(x + 4, y + (h > 8 ? 4 : 2), w - 8, h - (h > 8 ? 8 : 4), PEN(INK));
            }
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(INK));
                frame(x + 1, y + 1, w - 2, h - 2, PEN(FACE), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            fill(x, y + 1, w, h - 1, PEN(FACE));
            fill(x, y + 2, 1, h - 2, PEN(LIGHT_));
            fill(x + 1, y + 1, 1, 1, PEN(LIGHT_));
            fill(x + 2, y, w - 4, 1, PEN(LIGHT_));
            fill(x + w - 1, y + 2, 1, h - 2, PEN(INK));
            fill(x + w - 2, y + 1, 1, h - 1, PEN(DARK_));
            if (!on)
            {
                fill(x, y + h, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_TRACK:
            dots(x, y, w, h, PEN(FACE));
            return 1;
        case PT_HEAD:
            raised(x, y, w, h);
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y, w, 1, PEN(LIGHT_));
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            frame(x, y, w, h, PEN(DARK_), PEN(LIGHT_));
            fill(x + 1, y + 1, w - 2, h - 2, PEN(INK));
            return 1;
        case PT_FILL:                           /* in blocks */
        {
            int i;
            for (i = 0; i + 8 <= w; i += 10)
            {
                fill(x + 1 + i, y + 1, 8, h - 2, PEN(A));
            }
            return 2;
        }
    }
    return 0;
}

/* ---- Amiga ---- */

static int amiga1(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, 1, 0, 1);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                frame(x - 3, y - 3, w + 6, h + 6, PEN(A), PEN(A));
            }
            fill(x, y, w, h, on ? PEN(A) : PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
            fill(x + 1, y, 1, h, PEN(LIGHT_));
            fill(x + w - 2, y, 1, h, PEN(LIGHT_));
            return 1;
        case PT_TOOL:                           /* only the picture, as on the Workbench */
            if (on)
            {
                fill(x, y, w, h, PEN(A));
            }
            return 1;
        case PT_KNOB:
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
            return 1;
        case PT_THUMB:
            fill(x + 3, y + 1, w - 6, h - 2, PEN(LIGHT_));
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, PEN(A), PEN(A));
            return 1;
        case PT_CHECK:
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
            if (on)
            {
                fill(x + 3, y + (h > 8 ? 3 : 2), w - 6, h - (h > 8 ? 6 : 4), PEN(A));
            }
            return 1;
        case PT_FRAME:
            frame(x, y, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
                return 1;
            }
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), on ? PEN(FACE) : PEN(LIGHT_));
            fill(x + w - 1, y, 1, h, PEN(LIGHT_));
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
            return 1;
        case PT_HEAD:
            fill(x, y, w, h, PEN(FACE));
            fill(x + w - 1, y, 1, h, PEN(LIGHT_));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 1, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_GROOVE:
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(LIGHT_));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(A));
            return 1;
        case PT_FOCUS:
            frame(x, y, w, h, PEN(A), PEN(A));
            return 1;
    }
    return 0;
}

/* the edges to the left and right are two points wide */
static void bevel(int x, int y, int w, int h, int in, int paper)
{
    int l = in ? PEN(DARK_) : PEN(LIGHT_), d = in ? PEN(LIGHT_) : PEN(DARK_);
    fill(x, y, w, h, paper);
    fill(x, y, w - 1, 1, l);
    fill(x, y, 1, h, l);
    fill(x + 1, y + 1, 1, h - 2, l);
    fill(x + 1, y + h - 1, w - 1, 1, d);
    fill(x + w - 1, y, 1, h, d);
    fill(x + w - 2, y + 1, 1, h - 2, d);
}

static int amiga3(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(DARK_), PEN(FACE), 1);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                bevel(x - 3, y - 2, w + 6, h + 4, 1, PEN(FACE));
            }
        case PT_KNOB:
        case PT_TOOL:
            bevel(x, y, w, h, on, on ? PEN(A) : PEN(FACE));
            return 1;
        case PT_THUMB:
            bevel(x + 3, y + 1, w - 6, h - 2, 0, PEN(A));
            return 1;
        case PT_FIELD:                          /* a ridge */
            bevel(x, y, w, h, 0, app_paper);
            frame(x + 1, y + 1, w - 2, h - 2, PEN(DARK_), PEN(LIGHT_));
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 13);
            bevel(x, y, w, h, 0, PEN(FACE));
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            disc(x, y, w - 1, h - 1, PEN(on ? DARK_ : LIGHT_));
            disc(x + 1, y + 1, w - 1, h - 1, PEN(on ? LIGHT_ : DARK_));
            disc(x + 1, y + 1, w - 2, h - 2, PEN(on ? A : FACE));
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            fill(x, y + 1, w, h, PEN(on ? FACE : MARGIN));
            fill(x + 1, y, w - 2, 1, PEN(LIGHT_));
            fill(x, y + 1, 1, h, PEN(LIGHT_));
            fill(x + w - 1, y + 1, 1, h, PEN(DARK_));
            if (!on)
            {
                fill(x, y + h, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_TRACK:
            bevel(x, y, w, h, 0, PEN(MARGIN));
            return 1;
        case PT_HEAD:
            bevel(x, y, w, h, on, PEN(FACE));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y, w, 1, PEN(LIGHT_));
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            bevel(x, y - 1, w, h + 2, 1, PEN(MARGIN));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(A));
            return 1;
    }
    return 0;
}

/* ---- the classic Macintosh ---- */

static int mac(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON, big = h > 13;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, 1, 0, 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                int out = big ? 4 : 3;
                rounded(x - out, y - out, w + 2 * out, h + 2 * out, 1, 1, 1);
                rounded(x - 1, y - 1, w + 2, h + 2, big, 0, 0);
            }
            rounded(x, y, w, h, big, 1, on ? 1 : 0);
            return 1;
        case PT_KNOB:
            fill(x, y, w, h, 0);
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_THUMB:
            fill(x, y, w, h, PEN(B));
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_TOOL:
            if (!on)
            {
                return 1;
            }
            fill(x, y, w, h, PEN(A));
            if (PEN(A) == 1)
            {
                dots(x, y, w, h, 1);
            }
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 12);
            fill(x, y, w, h, 0);
            frame(x, y, w, h, 1, 1);
            if (on)
            {
                short p[4];
                vsl_color(V, 1);
                p[0] = x;
                p[1] = y;
                p[2] = x + w - 1;
                p[3] = y + h - 1;
                v_pline(V, 2, p);
                p[1] = y + h - 1;
                p[3] = y;
                v_pline(V, 2, p);
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            disc(x, y, w, h, 1);
            disc(x + 1, y + 1, w - 2, h - 2, 0);
            if (on)
            {
                disc(x + 3, y + (h > 8 ? 3 : 2), w - 6, h - (h > 8 ? 6 : 4), 1);
            }
            return 1;
        case PT_FRAME:
            frame(x, y, w - 1, h - 1, 1, 1);
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, 1, 1);
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            rounded(x, y, w, h + 3, 0, 1, 0);
            fill(x + 1, y + h, w - 2, 3, 0);
            if (!on)
            {
                fill(x, y + h, w, 3, 0);
                fill(x, y + h, w, 1, 1);
            }
            return 1;
        case PT_TRACK:
            if (PEN(A) == 1)
            {
                dots(x, y, w, h, 1);
            }
            else
            {
                fill(x, y, w, h, PEN(A));
            }
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_HEAD:
            fill(x, y, w, h, 0);
            fill(x + w - 1, y, 1, h, 1);
            return 1;
        case PT_BAR:
            fill(x, y, w, h, 0);
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 1, w, 1, 1);
            }
            return 1;
        case PT_GROOVE:
            fill(x, y, w, h, 0);
            frame(x, y, w, h, 1, 1);
            return 1;
        case PT_FILL:
            fill(x, y, w, h, app_colours >= 16 ? 9 : 1);
            return 1;
    }
    return 0;
}

/* ---- Mac OS 8 and 9: Platinum ---- */

/* a grey slab in a black line, with round corners if it is a button */
static void platinum_slab(int x, int y, int w, int h, int round, int in)
{
    if (round)
    {
        rounded(x, y, w, h, 0, PEN(INK), PEN(in ? DARK_ : FACE));
    }
    else
    {
        fill(x, y, w, h, PEN(in ? DARK_ : FACE));
        frame(x, y, w, h, PEN(INK), PEN(INK));
    }
    fill(x + 1 + round, y + 1, w - 2 - 2 * round, 1, PEN(in ? INK : LIGHT_));
    fill(x + 1, y + 1 + round, 1, h - 2 - 2 * round, PEN(in ? INK : LIGHT_));
    fill(x + 1 + round, y + h - 2, w - 2 - 2 * round, 1, PEN(in ? MARGIN : DARK_));
    fill(x + w - 2, y + 1 + round, 1, h - 2 - 2 * round, PEN(in ? MARGIN : DARK_));
}

static int platinum(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(D), PEN(A), 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                rounded(x - 3, y - 3, w + 6, h + 6, h > 13, PEN(INK), PEN(MARGIN));
                fill(x, y - 2, w, 1, PEN(LIGHT_));
                fill(x, y + h + 1, w, 1, PEN(DARK_));
            }
            platinum_slab(x, y, w, h, 1, on);
            return 1;
        case PT_KNOB:
            platinum_slab(x, y, w, h, 0, on);
            return 1;
        case PT_THUMB:                          /* lavender, with a grip */
        {
            int i;
            fill(x, y, w, h, PEN(B));
            frame(x, y, w, h, PEN(INK), PEN(INK));
            frame(x + 1, y + 1, w - 2, h - 2, PEN(A), PEN(D));
            for (i = -4; i < 4 && h > 14; i += 2)
            {
                fill(x + 4, y + h / 2 + i, w - 9, 1, PEN(A));
                fill(x + 5, y + h / 2 + i + 1, w - 9, 1, PEN(D));
            }
            return 1;
        }
        case PT_TOOL:
            fill(x, y, w, h, PEN(on ? MARGIN : FACE));
            frame(x, y, w, h, PEN(on ? DARK_ : LIGHT_), PEN(on ? LIGHT_ : DARK_));
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, PEN(DARK_), PEN(LIGHT_));
            frame(x + 1, y + 1, w - 2, h - 2, PEN(INK), PEN(INK));
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 12);
            platinum_slab(x, y, w, h, 0, 0);
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            disc(x, y, w, h, PEN(INK));
            disc(x + 1, y + 1, w - 2, h - 2, PEN(DARK_));
            disc(x + 1, y + 1, w - 3, h - 3, PEN(on ? MARGIN : FACE));
            if (on)
            {
                disc(x + 4, y + (h > 8 ? 4 : 2), w - 8, h - (h > 8 ? 8 : 4), PEN(INK));
            }
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(INK), PEN(INK));
                frame(x + 1, y + 1, w - 2, h - 2, PEN(LIGHT_), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            rounded(x, y, w, h + 3, 0, PEN(INK), PEN(on ? FACE : MARGIN));
            fill(x + 2, y + 1, w - 4, 1, PEN(LIGHT_));
            fill(x + 1, y + 2, 1, h - 2, PEN(LIGHT_));
            fill(x + w - 2, y + 2, 1, h - 2, PEN(DARK_));
            fill(x, y + h, w, 3, PEN(FACE));
            fill(x, y + h, w, 1, PEN(on ? FACE : INK));
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(MARGIN));
            frame(x, y, w, h, PEN(INK), PEN(INK));
            fill(x + 1, y + 1, 1, h - 2, PEN(DARK_));
            return 1;
        case PT_HEAD:
            fill(x, y, w, h, PEN(on ? MARGIN : FACE));
            frame(x, y, w, h, PEN(LIGHT_), PEN(DARK_));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y, w, 1, PEN(LIGHT_));
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            rounded(x, y - 1, w, h + 2, 0, PEN(INK), PEN(MARGIN));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(D));
            fill(x, y + 1, w, h * 2 / 3, PEN(B));
            fill(x, y + h / 3, w, h / 6 + 1, PEN(A));
            return 2;
        case PT_FOCUS:
            frame(x, y, w, h, PEN(D), PEN(D));
            return 1;
    }
    return 0;
}

/* ---- Mac OS X, as it was at first ---- */

/* a drop: dark at the edge, bright above, lit from below. blue 0: a white one */
static void drop(int x, int y, int w, int h, int blue, int edge)
{
    int r = (h < w ? h : w) / 2, j, first, colour;
    for (j = 0; j < h; j++)
    {
        int d = j < r ? r - j : j >= h - r ? j - (h - 1 - r) : 0, in = 0, last = 0, i;
        for (i = 0; i < 2; i++)                 /* how far the round end is in, in this line and in the one further out */
        {
            int e = d + i, q = 0;
            if (e > 0)
            {
                for (q = r; q > 0 && q * q + e * e > r * r + r / 2; q--)
                {
                }
                q = r - q;
            }
            if (i)
            {
                last = q;
            }
            else
            {
                in = q;
            }
        }
        first = last > in ? last - in : 1;
        if (j == 0 || j == h - 1)
        {
            fill(x + in, y + j, w - 2 * in, 1, edge);
            continue;
        }
        colour = j * 9 < h * 4 ? blue ? C : LIGHT_ : j * 3 < h * 2 ? blue ? B : MARGIN : blue ? C : D;
        fill(x + in, y + j, w - 2 * in, 1, PEN(colour));
        fill(x + in, y + j, first, 1, edge);
        fill(x + w - in - first, y + j, first, 1, edge);
    }
}

static void stripes(int x, int y, int w, int h)
{
    int j;
    fill(x, y, w, h, PEN(FACE));
    for (j = y + (4 - ((y - _panel_y) & 3)) % 4; j < y + h; j += 4)
    {
        fill(x, j, w, j + 1 < y + h ? 2 : 1, PEN(D));
    }
}

static int aqua(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON, blue = on || state & PS_DEFAULT, edge = PEN(blue ? A : DARK_);
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(A), PEN(C), 0);
        case PT_PANEL:
            stripes(x, y, w, h);
            return 1;
        case PT_BUTTON:
            drop(x, y, w, h, blue, state & PS_OFF ? PEN(MARGIN) : edge);
            return 1;
        case PT_KNOB:
            drop(x, y, w, h, 0, edge);
            return 1;
        case PT_TOOL:
            if (!on)
            {
                return 1;
            }
            rounded(x, y, w, h, 0, PEN(DARK_), PEN(MARGIN));
            return 1;
        case PT_THUMB:
            drop(x + 1, y, w - 2, h, 1, PEN(A));
            if (h > w)                          /* it stands: the light comes from the left */
            {
                int r = (w - 2) / 2;
                fill(x + 2, y + r, w - 4, h - 2 * r, PEN(B));
                fill(x + 3, y + r - 1, (w - 4) / 3, h - 2 * r + 2, PEN(C));
                fill(x + w - 4, y + r, 1, h - 2 * r, PEN(C));
            }
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, PEN(DARK_), PEN(MARGIN));
            fill(x, y, 1, h, PEN(MARGIN));
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 13);
            rounded(x, y, w, h, 0, edge, PEN(on ? C : LIGHT_));
            fill(x + 1, y + h / 2, w - 2, h / 3, PEN(on ? B : D));
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 13);
            drop(x, y, w, h, on, edge);
            if (on)
            {
                fill(x + w / 2 - 1, y + h / 2 - (h > 8 ? 1 : 0), 3, h > 8 ? 3 : 1, PEN(INK));
            }
            return 1;
        case PT_FRAME:
            frame(x, y, w, h, PEN(MARGIN), PEN(MARGIN));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(DARK_), PEN(DARK_));
                return 1;
            }
            h -= on ? 0 : 1;
            y += on ? 0 : 1;
            rounded(x, y, w, h + 1, 0, edge, PEN(on ? C : LIGHT_));
            fill(x + 1, y + h / 2, w - 2, h / 2 - (on ? 0 : 1), PEN(on ? B : MARGIN));
            fill(x + 1, y + h - 3, w - 2, on ? 3 : 2, PEN(on ? C : D));
            if (!on)
            {
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(MARGIN));
            fill(x + w / 3, y, w - w / 3 - 1, h, PEN(D));
            fill(x, y, 1, h, PEN(DARK_));
            return 1;
        case PT_HEAD:
            fill(x, y, w, h, PEN(on ? C : LIGHT_));
            fill(x, y + h / 2, w, h - h / 2 - 2, PEN(on ? B : MARGIN));
            fill(x + w - 1, y, 1, h, PEN(DARK_));
            return 1;
        case PT_BAR:
            stripes(x, y, w, h);
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            rounded(x, y - 1, w, h + 2, 0, PEN(DARK_), PEN(MARGIN));
            return 1;
        case PT_FILL:
        {
            int i;
            fill(x, y, w, h, PEN(B));
            fill(x, y + 1, w, h / 3, PEN(C));
            fill(x, y + h - 2, w, 1, PEN(C));
            for (i = 12; i < w; i += 24)        /* waves */
            {
                fill(x + i, y + 1, i + 8 < w ? 8 : w - i, h - 2, PEN(C));
            }
            return 2;
        }
        case PT_FOCUS:
            frame(x, y, w, h, PEN(B), PEN(B));
            return 1;
    }
    return 0;
}

/* ---- NeXTSTEP: four greys ---- */

static void next_raised(int x, int y, int w, int h, int paper)
{
    fill(x, y, w, h, paper);
    frame(x, y, w, h, PEN(LIGHT_), PEN(INK));
    fill(x + 1, y + h - 2, w - 2, 1, PEN(DARK_));
    fill(x + w - 2, y + 1, 1, h - 2, PEN(DARK_));
}

static int next(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(INK), PEN(FACE), 0);
        case PT_BUTTON:
        case PT_TOOL:
        case PT_KNOB:
            if (on)
            {
                fill(x, y, w, h, PEN(LIGHT_));
                frame(x, y, w, h, PEN(INK), PEN(LIGHT_));
                frame(x + 1, y + 1, w - 2, h - 2, PEN(DARK_), PEN(FACE));
            }
            else
            {
                next_raised(x, y, w, h, PEN(FACE));
            }
            if (state & PS_DEFAULT && h > 8)    /* the arrow of the Return key */
            {
                int ax = x + w - 18, ay = y + h / 2, i;
                fill(ax, ay, 11, 1, PEN(INK));
                fill(ax + 11, ay - 3, 1, 4, PEN(INK));
                for (i = 1; i < 4; i++)
                {
                    fill(ax + i, ay - i, 1, 2 * i + 1, PEN(INK));
                }
            }
            return 1;
        case PT_THUMB:
            next_raised(x + 1, y, w - 2, h, PEN(FACE));
            if (h > 12)                         /* its dimple */
            {
                disc(x + w / 2 - 3, y + h / 2 - 3, 6, 6, PEN(DARK_));
                disc(x + w / 2 - 2, y + h / 2 - 2, 5, 5, PEN(LIGHT_));
            }
            return 1;
        case PT_FIELD:
            fill(x, y, w, h, app_paper);
            frame(x, y, w, h, PEN(DARK_), PEN(LIGHT_));
            frame(x + 1, y + 1, w - 2, h - 2, PEN(INK), PEN(FACE));
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 14);
            next_raised(x, y, w, h, PEN(FACE));
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 14);
            disc(x, y, w, h, PEN(LIGHT_));
            disc(x, y, w - 1, h - 1, PEN(DARK_));
            disc(x + 1, y + 1, w - 2, h - 2, PEN(FACE));
            if (on)
            {
                disc(x + 3, y + (h > 8 ? 3 : 2), w - 6, h - (h > 8 ? 6 : 4), PEN(LIGHT_));
            }
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(INK));
                return 1;
            }
            {
                int j, top = on ? 0 : 3, in;
                for (j = top; j < h - 1; j++)   /* the sides lean */
                {
                    in = (h - 1 - j) / 3;
                    fill(x + in, y + j, w - 2 * in, 1, PEN(on ? FACE : MARGIN));
                    fill(x + in, y + j, 1, 1, PEN(LIGHT_));
                    fill(x + w - 1 - in, y + j, 1, 1, PEN(INK));
                }
                in = (h - 1 - top) / 3;
                fill(x + in, y + top, w - 2 * in, 1, PEN(LIGHT_));
                fill(x, y + h - 1, w, 1, PEN(on ? FACE : LIGHT_));
            }
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(MARGIN));
            frame(x, y, w, h, PEN(INK), PEN(INK));
            return 1;
        case PT_HEAD:
            next_raised(x, y, w, h, PEN(on ? FACE : DARK_));
            fill(x + 1, y + 1, w - 3, h - 3, PEN(FACE));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 2, w, 1, PEN(DARK_));
                fill(x, y + h - 1, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_GROOVE:
            fill(x, y - 1, w, h + 2, PEN(MARGIN));
            frame(x, y - 1, w, h + 2, PEN(INK), PEN(LIGHT_));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(DARK_));
            return 3;
    }
    return 0;
}

/* ---- RISC OS ---- */

static void slab(int x, int y, int w, int h, int in, int paper)
{
    int l = PEN(in ? DARK_ : LIGHT_), d = PEN(in ? LIGHT_ : DARK_);
    fill(x, y, w, h, paper);
    frame(x, y, w, h, l, d);
    frame(x + 1, y + 1, w - 2, h - 2, l, d);
}

static void diamond(int x, int y, int w, int h, int color)
{
    int j, m = (h - 1) / 2;
    for (j = 0; j < h; j++)
    {
        int k = j <= m ? j : h - 1 - j, l = (int)((long)(w - 1) * k / (2 * (m ? m : 1)));
        fill(x + (w - 1) / 2 - l, y + j, 2 * l + 1, 1, color);
    }
}

static int riscos(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(INK), 5, 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)             /* it lies in a hollow of cream */
            {
                fill(x - 4, y - 4, w + 8, h + 8, PEN(B));
                frame(x - 4, y - 4, w + 8, h + 8, PEN(DARK_), PEN(LIGHT_));
            }
        case PT_TOOL:
            slab(x, y, w, h, on, PEN(on ? MARGIN : FACE));
            return 1;
        case PT_KNOB:
        case PT_THUMB:
            slab(x, y, w, h, 0, PEN(FACE));
            return 1;
        case PT_FIELD:
            slab(x, y, w, h, 1, app_paper);
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 14);
            slab(x, y, w, h, on, PEN(FACE));
            if (on)
            {
                tick(x, y, w, h, PEN(A));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 15);
            diamond(x, y, w, h, PEN(DARK_));
            diamond(x, y, w, h - 1, PEN(on ? DARK_ : LIGHT_));
            diamond(x + 2, y + (h > 8 ? 2 : 1), w - 4, h - (h > 8 ? 4 : 2), PEN(on ? A : FACE));
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(DARK_));
                frame(x + 1, y + 1, w - 2, h - 2, PEN(LIGHT_), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            fill(x, y, w, h + 1, PEN(on ? FACE : MARGIN));
            fill(x, y, w, 2, PEN(LIGHT_));
            fill(x, y, 2, h, PEN(LIGHT_));
            fill(x + w - 2, y + 1, 2, h, PEN(DARK_));
            if (!on)
            {
                fill(x, y + h, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_TRACK:
            fill(x, y, w, h, PEN(MARGIN));
            frame(x, y, w, h, PEN(DARK_), PEN(LIGHT_));
            return 1;
        case PT_HEAD:
            slab(x, y, w, h, on, PEN(FACE));
            return 1;
        case PT_BAR:
            fill(x, y, w, h, PEN(FACE));
            if (!(state & PS_FLAT))
            {
                fill(x, y + h - 1, w, 1, PEN(DARK_));
            }
            return 1;
        case PT_GROOVE:
            slab(x, y - 1, w, h + 2, 1, PEN(MARGIN));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(A));
            return 1;
    }
    return 0;
}

/* ---- MagiC, with its three-dimensional objects ---- */

static void thin(int x, int y, int w, int h, int in, int paper)
{
    fill(x, y, w, h, paper);
    frame(x, y, w, h, PEN(in ? DARK_ : LIGHT_), PEN(in ? LIGHT_ : DARK_));
}

static int magic(int part, int x, int y, int w, int h, int state)
{
    int on = state & PS_ON;
    ready();
    switch (part)
    {
        case PT_FOLDER:
            return folder(x, y, h, PEN(INK), 6, 0);
        case PT_BUTTON:
            if (state & PS_DEFAULT)
            {
                frame(x - 3, y - 3, w + 6, h + 6, PEN(INK), PEN(INK));
                frame(x - 2, y - 2, w + 4, h + 4, PEN(INK), PEN(INK));
            }
            frame(x - 1, y - 1, w + 2, h + 2, PEN(INK), PEN(INK));
            thin(x, y, w, h, on, PEN(on ? MARGIN : FACE));
            return 1;
        case PT_KNOB:
        case PT_THUMB:
            fill(x, y, w, h, PEN(FACE));
            frame(x, y, w, h, PEN(INK), PEN(INK));
            frame(x + 1, y + 1, w - 2, h - 2, PEN(LIGHT_), PEN(DARK_));
            return 1;
        case PT_TOOL:
            thin(x, y, w, h, on, PEN(on ? MARGIN : FACE));
            return 1;
        case PT_FIELD:
            thin(x, y, w, h, 1, app_paper);
            return 1;
        case PT_CHECK:
            square(&x, &y, &w, &h, 14);
            thin(x, y, w, h, on, PEN(on ? LIGHT_ : FACE));
            if (on)
            {
                tick(x, y, w, h, PEN(INK));
            }
            return 1;
        case PT_RADIO:
            square(&x, &y, &w, &h, 14);
            disc(x, y, w, h, PEN(on ? DARK_ : LIGHT_));
            disc(x + 1, y + 1, w - 1, h - 1, PEN(on ? LIGHT_ : DARK_));
            disc(x + 1, y + 1, w - 2, h - 2, PEN(FACE));
            if (on)
            {
                disc(x + 4, y + (h > 8 ? 4 : 2), w - 8, h - (h > 8 ? 8 : 4), PEN(INK));
            }
            return 1;
        case PT_FRAME:
            frame(x + 1, y + 1, w - 1, h - 1, PEN(LIGHT_), PEN(LIGHT_));
            frame(x, y, w - 1, h - 1, PEN(DARK_), PEN(DARK_));
            return 1;
        case PT_TAB:
            if (state & PS_FLAT)
            {
                frame(x, y, w, h, PEN(LIGHT_), PEN(DARK_));
                return 1;
            }
            y += on ? 0 : 3;
            h -= on ? 0 : 4;
            fill(x, y + 1, w, h, PEN(FACE));
            fill(x + 2, y, w - 4, 1, PEN(LIGHT_));
            fill(x + 1, y + 1, 1, 1, PEN(LIGHT_));
            fill(x, y + 2, 1, h - 1, PEN(LIGHT_));
            fill(x + w - 2, y + 1, 1, 1, PEN(DARK_));
            fill(x + w - 1, y + 2, 1, h - 2, PEN(DARK_));
            if (!on)
            {
                fill(x, y + h, w, 1, PEN(LIGHT_));
            }
            return 1;
        case PT_TRACK:
            dots(x, y, w, h, PEN(DARK_));
            frame(x, y, w, h, PEN(INK), PEN(INK));
            return 1;
        case PT_HEAD:
            thin(x, y, w, h, on, PEN(FACE));
            return 1;
        case PT_BAR:
            thin(x, y, w, h, 0, PEN(FACE));
            return 1;
        case PT_GROOVE:
            thin(x, y - 1, w, h + 2, 1, PEN(MARGIN));
            return 1;
        case PT_FILL:
            fill(x, y, w, h, PEN(A));
            return 3;
    }
    return 0;
}

/* ---- the list ---- pens: where there are fewer than 256 colours */

static const struct LOOK_ haiku_ =
{
    "Haiku", 256,
    { { 216, 216, 216 }, { 255, 255, 255 }, { 136, 136, 136 }, { 0, 0, 0 }, { 192, 192, 192 }, { 51, 102, 152 } },
    { { 240, 240, 240 }, { 190, 190, 190 }, { 20, 90, 200 }, { 190, 190, 190 } },
    { 8, 0, 9, 1, 8, 5 }, { 0, 8, 4, 8 }, -1 - D, 1, 1, 0, haiku
};
static const struct LOOK_ windows_ =
{
    "Windows 95", 16,
    { { 192, 192, 192 }, { 255, 255, 255 }, { 128, 128, 128 }, { 0, 0, 0 }, { 223, 223, 223 }, { 0, 128, 128 } },
    { { 0, 0, 128 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 8, 0, 9, 1, 8, 5 }, { 4, 1, 1, 1 }, -1 - A, 0, 1, 1, windows
};
static const struct LOOK_ amiga1_ =
{
    "Amiga 1.3", 16,
    { { 0, 85, 170 }, { 255, 255, 255 }, { 0, 0, 34 }, { 255, 255, 255 }, { 0, 85, 170 }, { 0, 85, 170 } },
    { { 255, 136, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 4, 0, 1, 0, 4, 4 }, { 6, 1, 1, 1 }, -1 - A, 1, 1, 0, amiga1
};
static const struct LOOK_ amiga3_ =
{
    "Amiga 3", 16,
    { { 170, 170, 170 }, { 255, 255, 255 }, { 0, 0, 0 }, { 0, 0, 0 }, { 149, 149, 149 }, { 149, 149, 149 } },
    { { 102, 136, 187 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 8, 0, 1, 1, 8, 9 }, { 5, 1, 1, 1 }, -1 - A, 0, 0, 0, amiga3
};
static const struct LOOK_ mac_ =
{
    "Macintosh", 2,
    { { 255, 255, 255 }, { 255, 255, 255 }, { 0, 0, 0 }, { 0, 0, 0 }, { 238, 238, 238 }, { 136, 136, 136 } },
    { { 221, 221, 221 }, { 204, 204, 255 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 0, 0, 1, 1, 0, 9 }, { 8, 0, 1, 1 }, 1, 0, 0, 0, mac
};

static const struct LOOK_ platinum_ =
{
    "Platinum", 256,
    { { 221, 221, 221 }, { 255, 255, 255 }, { 153, 153, 153 }, { 0, 0, 0 }, { 187, 187, 187 }, { 99, 99, 156 } },
    { { 221, 221, 255 }, { 170, 170, 238 }, { 204, 204, 255 }, { 99, 99, 173 } },
    { 8, 0, 9, 1, 8, 9 }, { 0, 8, 8, 4 }, -1 - C, 1, 0, 0, platinum
};
static const struct LOOK_ aqua_ =
{
    "Aqua", 256,
    { { 236, 236, 236 }, { 255, 255, 255 }, { 140, 140, 140 }, { 0, 0, 0 }, { 214, 214, 214 }, { 61, 107, 165 } },
    { { 30, 70, 160 }, { 100, 165, 235 }, { 178, 216, 252 }, { 246, 246, 246 } },
    { 8, 0, 9, 1, 8, 5 }, { 4, 5, 13, 0 }, -1 - A, 0, 1, 0, aqua
};

static const struct LOOK_ next_ =
{
    "NeXTSTEP", 16,
    { { 170, 170, 170 }, { 255, 255, 255 }, { 85, 85, 85 }, { 0, 0, 0 }, { 136, 136, 136 }, { 85, 85, 119 } },
    { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 8, 0, 9, 1, 9, 9 }, { 1, 1, 1, 1 }, -1 - FACE, 1, 1, 0, next
};
static const struct LOOK_ riscos_ =
{
    "RISC OS", 16,
    { { 221, 221, 221 }, { 255, 255, 255 }, { 136, 136, 136 }, { 0, 0, 0 }, { 187, 187, 187 }, { 153, 153, 153 } },
    { { 0, 153, 0 }, { 255, 255, 170 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 8, 0, 9, 1, 8, 9 }, { 3, 0, 1, 1 }, 1, 0, 1, 0, riscos
};
static const struct LOOK_ magic_ =
{
    "MagiC", 16,
    { { 192, 192, 192 }, { 255, 255, 255 }, { 128, 128, 128 }, { 0, 0, 0 }, { 176, 176, 176 }, { 0, 128, 0 } },
    { { 0, 0, 170 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { 8, 0, 9, 1, 8, 3 }, { 4, 1, 1, 1 }, 1, 0, 1, 0, magic
};

const struct LOOK_ *const _looks[] = { &haiku_, &windows_, &amiga1_, &amiga3_, &mac_, &platinum_, &aqua_, &next_, &riscos_, &magic_, NULL };

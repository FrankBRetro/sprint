/* ACT.C - what Staple-y does on his own screen. See ACT.H
 *
 * BLIT.H draws him, with the blitter where there is one: he is not kept in shifted versions, the blitter does that.
 * FULL.H gives it the screen: a workspace of its own under SpriNT, so other programs go on meanwhile. Nothing is drawn while nothing
 * changes. Each of the three pages remembers what is on it, and only that is taken away again.
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or (at your option) any later version: see COPYING */
#include <blit.h>
#include <full.h>
#include <gem.h>
#include <port.h>
#include <sound.h>
#include <stdlib.h>
#include <string.h>
#include <tos.h>
#include "ACT.H"
#include "ART.H"

extern const unsigned char font[];
static unsigned char *art;                      /* ART.BIN, only while he is on the stage: his room, a table, and the pictures */

enum { IDLE, JAW1, JAW2, JAW3, SLEEPY, SHUT, LEFT, RIGHT, UP, SQUASHED, FLYING, TURN1, TURN2, WARM, HOT, RED, NOBODY = -1 };
enum { SIZE = 32000, LINES = 4, COLUMNS = 34, TOP = 12, INSIDE = 46, MIDDLE = 159, WIDEST = 284, BUBBLE = 60 };     /* the bubble: INSIDE lines, WIDEST dots */
enum { STANDS = 193 - HIGH, HOME = 80, STRIPS = WIDE / 32, SHADOW = 16, LETTERS = LINES * 48 };

static const short colours[16] = { 0x113, 0x777, 0x000, 0x112, 0x334, 0x556, 0x022, 0x044, 0x056, 0x377, 0x750, 0x710, 0x300, 0x225, 0x421, 0x532 };
static const unsigned char clack[] = { 6, 5, 7, 0xf7, 8, 14, 0xff, 1, 8, 10, 0xff, 1, 8, 6, 0xff, 2, 8, 0, 7, 0xff, 0xff, 0 };
static const unsigned char bang[] = { 6, 31, 7, 0xf7, 8, 16, 11, 0, 12, 70, 13, 0, 0xff, 0 };

static struct { int pose, x, y, talk, letters; } seen[3], want;  /* what is on each page, and what shall be there; talk: which text */
typedef struct { short top, lines; long picture; } STRIP;       /* he is five sprites, 32 dots wide each: ART.BIN has them so */
static struct { short x, y; unsigned char letter; } said[LETTERS];
static int total;                               /* so many letters has this text */
static short *room;                             /* the picture without him */
static int over, hurry;                         /* the user wants the end; or only the next page */
static unsigned blink;
static SOUND *oh_no, *big_bang;                 /* for an STE, if there is memory left; an ST only has the sound chip */

static int chance(int n)
{
    static unsigned long seed = 1965;
    seed = seed * 1103515245UL + 12345;
    return (int)((seed >> 16) % n);
}

/* ---- the letters ----
 * On a screen of our own there is no VDI. So before that XGDOS (or another GDOS with outline fonts) is asked for the picture of each letter,
 * in the size that suits 320 x 200, whatever the desktop has. That is a tenth of a second for each on an ST: so they come a few at a time while
 * nothing else happens (act_letters), and act gets those that its text still needs. Without a GDOS there is EmuTOS's font, 8 x 8. */

enum { TALL = 16 };
typedef struct { short known, left, top, lines, width; short row[TALL]; } LETTER;      /* top: below the top of the line; width: to the next one */
static LETTER letter[95];
static int pitch;                               /* from one line to the next; 0: nobody has asked for letters yet */
static int fine;                                /* the workstation where they come from, or 0 */

static void usual_letters(void)
{
    int c, i;
    memset(letter, 0, sizeof letter);
    for (c = 0; c < 95; c++)
    {
        letter[c].known = 1;
        letter[c].lines = letter[c].width = 8;
        for (i = 0; i < 8; i++)
        {
            letter[c].row[i] = (short)(font[c * 8 + i] << 8);
        }
    }
    pitch = 11;
}
static long points(int dots, int micron)        /* as XGDOS counts: a third larger where a dot is 372 / 1000 mm */
{
    return (long)dots * 72 * micron / 254 * 65536L / 100;
}
static int fetch(int i)                         /* 0: too large, or this GDOS cannot do it */
{
    LETTER *g = &letter[i];
    const short *bits;
    short c = (short)(i + 32), a[12];
    int k;
    memset(a, 0, sizeof a);
    vdi_call(fine, 239, 0, NULL, 0, &c, 1, NULL, 0, a, 12);
    bits = *(const short **)(a + 10);
    if (a[0] > 16 || a[1] > TALL || i && !bits)
    {
        return 0;
    }
    g->known = 1;
    g->lines = bits ? a[1] : 0;
    g->left = a[6];
    g->top = 11 - a[8];                         /* the base line is 11 below the top */
    g->top = g->top < 0 ? 0 : g->top;
    g->width = (short)((*(long *)(a + 2) + 0x8000L) >> 16);
    for (k = 0; k < g->lines; k++)
    {
        g->row[k] = bits[k];
    }
    return 1;
}
static void fine_letters(void)                  /* looks for the font: fine stays 0 if it is not there */
{
    short in[11], out[57], a[2], x, y, z, w, handle;
    char name[40];
    int i, k, n, found = 0;
    long size;
    if (!vq_gdos())
    {
        return;
    }
    for (i = 0; i < 10; i++)
    {
        in[i] = 1;
    }
    in[10] = 2;
    handle = (short)graf_handle(&x, &y, &z, &w);
    v_opnvwk(in, &handle, out);
    if (handle <= 0)
    {
        return;
    }
    n = out[10] + vst_load_fonts(handle, 0);
    for (i = 1; i <= n && !found; i++)
    {
        k = vqt_name(handle, i, name);
        if (!strncmp(name, "Bitstream Charter", 17) && (!name[17] || name[17] == ' ' && name[18] == ' ' || !strncmp(name + 17, " Roman", 6)))
        {
            found = k;
        }
    }
    if (!found)
    {
        v_clsvwk(handle);
        return;
    }
    fine = handle;
    vst_font(fine, found);
    size = points(13, out[4]);
    size = out[4] == 372 ? size / 4 * 3 : size;
    vdi_call(fine, 246, 0, NULL, 0, (short *)&size, 2, NULL, 0, a, 2);
    size = points(14, out[3]);
    size = out[4] == 372 ? size / 4 * 3 : size;
    vdi_call(fine, 252, 0, NULL, 0, (short *)&size, 2, NULL, 0, a, 2);
    pitch = 15;
}
static void letters_for(const char *s)
{
    if (!pitch)
    {
        fine_letters();
    }
    for (; *s && fine; s++)
    {
        if (*s >= ' ' && *s < 127 && !letter[*s - 32].known && !fetch(*s - 32))
        {
            v_clsvwk(fine);
            fine = 0;
        }
    }
    if (!fine)
    {
        usual_letters();
    }
}
int act_letters(void)
{
    static const char often[] = " etaoinshrdlu.,cmfgypwbvkxjqzISTAWMHOYNECDBPRGLFU!?'\"0123456789-:()JKVQXZ&%+/";
    static const char *next = often;
    char now[2];
    if (!*next || pitch && !fine)
    {
        return 0;
    }
    now[0] = *next++;
    now[1] = 0;
    letters_for(now);
    return 1;
}

/* ---- drawing ---- */

static const STRIP *pose_at(int pose)
{
    return (const STRIP *)(art + SIZE) + pose * STRIPS;
}
static int put_him(BLIT *list, int n, short *page, int pose, int x, int y, int away)    /* away: what is behind him instead */
{
    const STRIP *s = pose_at(pose);
    int i;
    for (i = 0; i < STRIPS; i++, s++, x += 32)
    {
        int top = y + s->top, lines = s->lines, skip = top < 0 ? -top : 0;
        lines -= skip;
        top += skip;
        lines = top + lines > 200 ? 200 - top : lines;
        if (lines > 0 && x >= 0 && x <= 320 - 32)
        {
            n = away ? blit_back(list, n, page, room, x, top, 32, lines)
                     : blit_sprite(list, n, page, x, top, (const short *)(art + s->picture) + skip * 10, 32, lines);
        }
    }
    return n;
}
static void draw_letter(short *page, int x, int y, int c)
{
    const LETTER *g = &letter[c - 32];
    unsigned short *d;
    int i, shift;
    x += g->left;
    y += g->top;
    d = (unsigned short *)page + y * 80L + (x >> 4) * 4;
    shift = 16 - (x & 15);
    for (i = 0; i < g->lines; i++, d += 80)     /* white is colour 1, black is colour 2 */
    {
        unsigned long bits = (unsigned long)(unsigned short)g->row[i] << shift;
        unsigned short a = (unsigned short)(bits >> 16), z = (unsigned short)bits;
        d[0] &= ~a;
        d[1] |= a;
        if (z)
        {
            d[4] &= ~z;
            d[5] |= z;
        }
    }
}
static void draw(void)
{
    static int last = -1;                       /* the page that is seen */
    static BLIT list[4 * STRIPS];
    int p = full_page_number(), i, n = 0, moved;
    short *page = full_page();
    if (last >= 0 && !memcmp(&seen[last], &want, sizeof want))
    {
        return;
    }
    moved = seen[p].pose != want.pose || seen[p].y != want.y || seen[p].x != want.x;
    if (moved && seen[p].pose >= 0)
    {
        n = put_him(list, n, page, SHADOW, seen[p].x, STANDS, 1);
        n = put_him(list, n, page, seen[p].pose, seen[p].x, seen[p].y, 1);
    }
    if (moved && (seen[p].y < BUBBLE - 40 || want.y < BUBBLE - 40))
    {
        seen[p].talk = -1;                      /* he was over the text, perhaps */
    }
    blit_run(list, n);
    n = 0;
    if (seen[p].talk != want.talk)
    {
        memcpy(page + TOP * 80L, room + TOP * 80L, (BUBBLE - 2 - TOP) * 160L);
        seen[p].letters = 0;
    }
    for (i = seen[p].letters; i < want.letters; i++)
    {
        draw_letter(page, said[i].x, said[i].y, said[i].letter);
    }
    if (want.pose >= 0 && (moved || seen[p].talk != want.talk))
    {
        n = put_him(list, n, page, SHADOW, want.x, STANDS, 0);
        n = put_him(list, n, page, want.pose, want.x, want.y, 0);
        blit_run(list, n);
    }
    seen[p] = want;
    last = p;
    full_show();
}
static int wait_(void)                          /* for the next picture: how many fiftieths; 0: over */
{
    int n;
    if (over)
    {
        return 0;
    }
    n = full_wait();
    if (!n)
    {
        over = 1;
    }
    if (oh_no || big_bang)
    {
        sound_at();                             /* gives the chip what comes next */
    }
    hurry |= full_hit(KEY_SPACE) | full_hit(KEY_RETURN);
    return n;
}

/* ---- moving ---- */

static void rest(int ticks)
{
    int n;
    draw();
    while (ticks > 0 && (n = wait_()) != 0)
    {
        ticks -= n;
    }
}
/* from there with that speed, in sixteenths of a line, until he stands or is gone; aside: how far a fiftieth takes him to the right */
static void fly(int y, int speed, int aside)
{
    int n, at = y * 16;
    want.pose = FLYING;
    while ((n = wait_()) != 0)
    {
        while (n--)
        {
            speed += 14;
            at += speed;
            want.x += aside;
        }
        want.x = want.x < 0 ? 0 : want.x > 320 - WIDE ? 320 - WIDE : want.x;
        if (speed > 0 && at >= STANDS * 16)
        {
            break;
        }
        want.y = at >> 4;
        if (speed < 0 && want.y < -HIGH)
        {
            want.pose = NOBODY;
            draw();
            return;
        }
        draw();
    }
    want.y = STANDS;
    want.pose = SQUASHED;
    Dosound(clack);
    rest(6);
    want.pose = JAW1;
    rest(5);
    want.pose = IDLE;
}
static void jump(void)
{
    want.pose = SQUASHED;
    rest(6);
    fly(STANDS, -150, 0);
}

static void hop(void)                           /* to one side, to the other, and back */
{
    fly(STANDS, -90, -3);
    fly(STANDS, -100, 5);
    fly(STANDS, -90, -3);
    want.x = HOME;
    want.pose = IDLE;
}

/* ---- talking ---- */

static const char *const moods[] = { "jump", "left", "right", "up", "round", "warm", "hot", "red", "hop" };
static const signed char mood_pose[] = { IDLE, LEFT, RIGHT, UP, IDLE, WARM, HOT, RED, IDLE };
static int mood_of(const char **s)
{
    int i;
    if (**s != '{')
    {
        return 0;
    }
    for (i = 0; i < 9; i++)
    {
        int n = (int)strlen(moods[i]);
        if (!strncmp(*s + 1, moods[i], n) && (*s)[n + 1] == '}')
        {
            *s += n + 2;
            return i + 1;
        }
    }
    return 0;
}
/* lays out the next page, each line in the middle; returns what comes after it, or NULL */
static const char *page_of(const char *s)
{
    int line, lines = 1, n, i, x, step;
    const char *p;
    for (p = s; *p && !(p[0] == '|' && p[1] == '|'); p++)
    {
        lines += *p == '|';
    }
    lines = lines > LINES ? LINES : lines;
    step = lines * pitch > INSIDE ? INSIDE / lines : pitch;
    total = 0;
    for (line = 0; line < lines; line++)
    {
        n = (int)strcspn(s, "|");
        for (i = x = 0; i < n; i++)
        {
            x += s[i] >= ' ' && s[i] < 127 ? letter[s[i] - 32].width : 0;
        }
        x = MIDDLE - (x > WIDEST ? WIDEST : x) / 2;
        for (i = 0; i < n && total < LETTERS; i++)
        {
            int c = s[i];
            if (c < ' ' || c > 126 || x + letter[c - 32].width > MIDDLE + WIDEST / 2 + 4)
            {
                continue;
            }
            if (c > ' ')
            {
                said[total].x = (short)x;
                said[total].y = (short)(TOP + (INSIDE - lines * step) / 2 + line * step);
                said[total++].letter = (unsigned char)c;
            }
            x += letter[c - 32].width;
        }
        s += n + (s[n] == '|' && line < lines - 1);
    }
    return *p ? p + 2 : NULL;
}
static void talk(int pose)
{
    static const signed char mouth[] = { JAW1, JAW2, JAW1, JAW3, JAW2, JAW1, IDLE, JAW2, JAW3, JAW1, JAW2, IDLE };
    int n, t = 0, m = 0;
    hurry = 0;
    while (want.letters < total && (n = wait_()) != 0)
    {
        t += n;
        want.letters = hurry ? total : t / 2 > total ? total : t / 2;
        if (t / 4 != m)                         /* the jaw goes 12 times a second */
        {
            m = t / 4;
            want.pose = pose >= WARM ? (m & 1 ? pose : WARM) : mouth[(m + (m >> 4)) % 12];
        }
        draw();
    }
    want.pose = pose;
    draw();
    hurry = 0;
    for (t = 60 + total + total / 4; t > 0 && !hurry && (n = wait_()) != 0; t -= n)      /* time to read it */
    {
        blink += n;
        m = blink % 210;
        if (pose == IDLE)
        {
            want.pose = m < 3 || m > 8 && m < 11 ? SLEEPY : m < 9 ? SHUT : IDLE;
        }
        draw();
    }
}
static void say(const char **text)
{
    const char *s = *text;
    int mood = mood_of(&s), pose = mood ? mood_pose[mood - 1] : IDLE;
    want.talk++;
    want.letters = 0;
    *text = page_of(s);
    if (mood == 1)
    {
        jump();
    }
    if (mood == 9)
    {
        hop();
    }
    if (mood == 5)
    {
        want.pose = TURN1;
        rest(16);
        want.pose = IDLE;
        rest(4);
        want.pose = TURN2;
        rest(16);
    }
    want.pose = pose;
    rest(mood > 1 ? 20 : 6);
    if (total)
    {
        talk(pose);
    }
}

/* ---- the end of him: his picture in squares of 32 dots, and sparks ---- */

enum { PIECES = 25, SPARKS = 18, ALL = PIECES + SPARKS, WORDS = 320 };
typedef struct { short *picture; short width, lines; short x, y, vx, vy; } BIT;
static void cut(BIT *b, short *room_for)        /* the red one, as sprites */
{
    const STRIP *s = pose_at(RED);
    int i, k;
    memset(room_for, 0, PIECES * WORDS * 2L);
    for (i = 0; i < PIECES; i++)
    {
        k = i % STRIPS;
        b[i].picture = room_for + (long)i * WORDS;
        b[i].width = b[i].lines = 32;
        b[i].x = (short)((want.x + k * 32) * 16);
        b[i].y = (short)((STANDS + i / STRIPS * 32) * 16);
        b[i].vx = (short)((k - 2) * 26 + chance(40) - 20);
        b[i].vy = (short)(-60 - chance(110));
    }
    for (k = 0; k < STRIPS; k++, s++)
    {
        for (i = 0; i < s->lines; i++)
        {
            int at = s->top + i;
            if (at < PIECES / STRIPS * 32)
            {
                memcpy(room_for + (long)(at / 32 * STRIPS + k) * WORDS + at % 32 * 10, art + s->picture + i * 20L, 20);
            }
        }
    }
}
static short spark[2][8 * 5];
static void make_sparks(BIT *b)
{
    static const unsigned char dot[8] = { 0x18, 0x3c, 0x7e, 0xff, 0xff, 0x7e, 0x3c, 0x18 };
    int i, k, p;
    for (k = 0; k < 2; k++)
    {
        for (i = 0; i < 8; i++)
        {
            int bits = (k ? i > 1 && i < 6 ? dot[i] & 0x3c : 0 : dot[i]) << 4;
            spark[k][i * 5] = (short)bits;
            for (p = 0; p < 4; p++)
            {
                spark[k][i * 5 + 1 + p] = (short)(10 + k >> p & 1 ? bits : 0);         /* yellow, orange */
            }
        }
    }
    for (i = 0; i < SPARKS; i++, b++)
    {
        b->picture = spark[i & 1];
        b->width = 16;
        b->lines = 8;
        b->x = 145 * 16;
        b->y = 120 * 16;
        b->vx = (short)(chance(240) - 120);
        b->vy = (short)(-40 - chance(190));
    }
}
static void boom(void)
{
    static BIT bit[ALL];
    static BLIT list[2 * ALL];
    static short was[3][ALL][2], number[3], which[3][ALL];
    short white[16], *pictures = malloc(PIECES * WORDS * 2L);
    int i, n, t = 0, p, k, there = 1;
    if (!pictures)
    {
        return;
    }
    for (i = 0; i < 16; i++)
    {
        white[i] = 0x777;
    }
    cut(bit, pictures);
    make_sparks(bit + PIECES);
    if (!big_bang || !sound_play(big_bang, 0, big_bang->frames, 0))
    {
        Dosound(bang);
    }
    full_colours(white);
    want.pose = NOBODY;
    want.letters = 0;
    want.talk++;
    for (i = 0; i < 3; i++)                     /* all three pages without him */
    {
        want.talk++;
        draw();
        number[i] = 0;
    }
    rest(3);
    full_colours(colours);
    while (there && (n = wait_()) != 0)
    {
        short *page = full_page();
        t += n;
        p = full_page_number();
        for (i = k = 0; i < number[p]; i++)
        {
            BIT *b = &bit[which[p][i]];
            k = blit_back(list, k, page, room, was[p][i][0], was[p][i][1], b->width, b->lines);
        }
        there = number[p] = 0;
        for (i = 0; i < ALL; i++)
        {
            BIT *b = &bit[i];
            int m, x, y;
            for (m = 0; m < n; m++)
            {
                b->vy += 5;
                b->x += b->vx;
                b->y += b->vy;
            }
            x = b->x >> 4;
            y = b->y >> 4;
            if (y > 200)
            {
                b->vy = 0;                      /* it does not come back */
                b->y = 210 * 16;
                continue;
            }
            there = 1;
            if (x >= 0 && x + b->width <= 320 && y >= 0 && y + b->lines <= 200)
            {
                k = blit_sprite(list, k, page, x, y, b->picture, b->width, b->lines);
                was[p][number[p]][0] = (short)x;
                was[p][number[p]][1] = (short)y;
                which[p][number[p]++] = (short)i;
            }
        }
        blit_run(list, k);
        full_show();
    }
    free(pictures);
    for (i = 0; i < 3; i++)
    {
        memcpy(full_page(), room, SIZE);
        seen[full_page_number()] = want;
        full_show();
        wait_();
    }
}

static int art_load(void)
{
    long f = Fopen("ART.BIN", 0), size, got = -1;
    if (f < 0)
    {
        return 0;
    }
    size = Fseek(0, (short)f, 2);
    Fseek(0, (short)f, 0);
    art = (unsigned char *)Mxalloc(size, 0);    /* where the blitter can see it */
    if ((long)art == -32)
    {
        art = (unsigned char *)Malloc(size);
    }
    if ((long)art > 0)
    {
        got = Fread((short)f, size, art);
        if (got != size)
        {
            Mfree(art);
        }
    }
    Fclose((short)f);
    return got == size;
}

int act(const char *text, int last)
{
    int i;
    if (!art_load())
    {
        return -1;
    }
    letters_for(text);
    letters_for("Worth it.");
    if (!full_open(FULL_LOW))
    {
        Mfree(art);
        return -1;
    }
    full_name = "Staple-y";
    if (last && sound_can() && Malloc(-1L) > 200000L)
    {
        oh_no = sound_load("OHNO.WAV");
        big_bang = sound_load("BANG.WAV");
    }
    room = (void *)art;
    over = hurry = 0;
    want.pose = NOBODY;
    want.x = HOME;
    want.y = -HIGH;
    want.letters = total = 0;
    for (i = 0; i < 3; i++)
    {
        memcpy(full_page(), room, SIZE);
        seen[full_page_number()] = want;
        full_show();
        if (!i)
        {
            full_colours(colours);
        }
    }
    fly(-HIGH, 40, 0);
    while (text && *text && !over)
    {
        say(&text);
    }
    if (last && !over)
    {
        if (oh_no)
        {
            sound_play(oh_no, 0, oh_no->frames, 0);
        }
        for (i = 0; i < 14; i++)                /* he shakes */
        {
            want.x = HOME + (i & 1 ? 2 : -2);
            want.pose = i & 1 ? HOT : i > 6 ? RED : WARM;
            want.y = STANDS - (i & 1) * 2;
            rest(5 - i / 5);
        }
        boom();
        rest(50);
        want.talk++;
        want.letters = 0;
        page_of("Worth it.");
        while (want.letters < total && wait_())
        {
            want.letters++;
            draw();
        }
        rest(90);
    }
    else if (!over)
    {
        want.talk++;
        want.letters = 0;
        want.pose = SQUASHED;
        rest(6);
        fly(STANDS, -330, 0);
    }
    if (oh_no || big_bang)
    {
        sound_stop();
        sound_free(oh_no);
        sound_free(big_bang);
        oh_no = big_bang = NULL;
    }
    full_close();
    Mfree(art);
    return !over;
}

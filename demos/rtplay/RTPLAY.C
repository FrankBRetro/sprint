/* RTPlay: a small module player, to hear what SpriNT's real-time threads are good for. Three threads:
 *   the first one has the window and sleeps nearly always;
 *   a worker (nice 5) reads modules and unpacks them, while the last one still plays;
 *   the sound (nice -20, real time) only plays: SOUND.C and PLAY.C, from FTracker.
 * The window is a row of buttons; the song is its title, and what goes on is in its information line, so that there is hardly anything to draw.
 * Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#include <gem.h>
#include <sprthrd.h>
#include <string.h>
#include <tos.h>
#include "TRACK.H"

enum { KIND = NAME | CLOSER | MOVER | INFO, LONG_NAME = 256, NOBODY = -1 };
enum { PLAY = 1, STOP, NEXT, LOAD, DIR, RATE, LAST = RATE };

static OBJECT button[LAST + 1], popup[5];
static char rate_text[4][8] = { "  6", "  12", "  25", "  50" };
static const char rates[2][4][4] = { { "6", "12", "25", "50" }, { "8", "12", "25", "50" } };
static short window = NOBODY, char_w, char_h, on, ready, threads, rate;
static char title[80], line[80];

/* ---- a few words, without printf ---- */

static char *put(char *to, const char *s)
{
    while (*s)
    {
        *to++ = *s++;
    }
    *to = 0;
    return to;
}
static char *put_number(char *to, long n)
{
    char b[12], *p = b + 11;
    *p = 0;
    do
    {
        *--p = '0' + (int)(n % 10);
        n /= 10;
    }
    while (n);
    return put(to, p);
}
static void show(int what, char *kept, const char *s)
{
    if (strcmp(kept, s))
    {
        strcpy(kept, s);
        wind_set(window, what, (short)((long)kept >> 16), (short)(long)kept, 0, 0);
    }
}
static void say(const char *s)
{
    char b[80], *p = put(b, " ");
    strncpy(p, s, sizeof b - 2);
    b[sizeof b - 1] = 0;
    show(WF_INFO, line, b);
}

void long_names(void);                          /* MIX.S */

/* ---- the worker: reads a file and unpacks it ---- */

static char path[LONG_NAME], wanted[LONG_NAME];         /* what is chosen; what the worker reads */
static volatile long asked, answered, leave;    /* numbers of the jobs */
static uchar *volatile fresh;                   /* what he has brought */
static long fresh_size;
static const char *volatile trouble, no_memory[] = "Not enough memory";
static volatile short part;                     /* per cent unpacked */
static volatile long gone;

static int step(int percent)
{
    part = percent;
    return !leave;
}
static void fetch(void)
{
    long h, size, full;
    uchar *p, *q;
    fresh = NULL;
    trouble = "Can't read it";
    part = 0;
    h = Fopen(wanted, 0);
    if (h < 0)
    {
        return;
    }
    size = Fseek(0, (int)h, 2);
    Fseek(0, (int)h, 0);
    p = size > 0 ? Mxalloc(size + 4, 3) : NULL;
    if ((long)p <= 0)
    {
        trouble = size > 0 ? no_memory : trouble;
        Fclose((int)h);
        return;
    }
    full = Fread((int)h, size, p);
    Fclose((int)h);
    if (full == size && size > 16 && !memcmp(p, "PP20", 4))
    {
        trouble = "Can't unpack it";
        q = unpack(p, size, &full);
        Mfree(p);
        p = q;
        size = full;
        if (!p)
        {
            return;
        }
    }
    if (full != size || !song_known(p, size))
    {
        trouble = "Not a module that I know";
        Mfree(p);
        return;
    }
    fresh_size = size;
    fresh = p;
}
static long worker(void *nothing)
{
    long seen = 0;
    while (!leave)
    {
        if (asked == seen)
        {
            spr_wait(&asked, seen, THR_FOREVER);
            continue;
        }
        seen = asked;
        fetch();
        answered = seen;
    }
    gone = 1;
    return 0;
}
static int busy(void)
{
    return asked != answered;
}
static void ask_for(const char *name)           /* only if he is not busy */
{
    if (fresh)                                  /* one that was ready for later */
    {
        Mfree(fresh);
        fresh = NULL;
    }
    strcpy(wanted, name);
    asked++;
    if (threads)
    {
        spr_wakeup(&asked, 1);
    }
    else
    {
        fetch();
        answered = asked;
    }
}

/* ---- a folder: nobody keeps a list of it, only the number of the one that plays ---- */

static short whole;                             /* 1: a folder is played */
static short place, tried;                      /* the next one; how many in turn were none */
static short want_next, ahead;                  /* ahead: the worker has been sent before the end */
static short last;                              /* the position of the song when we looked */
static long seen;                               /* the last answer of the worker that we have dealt with */

static int entry(int n, char *name)             /* the n-th file of the folder. 0: there are not so many */
{
    static char b[LONG_NAME + 4];
    char *file = strrchr(path, '\\') + 1, was[LONG_NAME];
    long h;
    int found = 0;
    strcpy(was, file);
    *file = 0;
    h = Dopendir(path, 0);
    if ((h & 0xff000000) != 0xff000000)
    {
        while (n >= 0 && !Dreaddir(sizeof b, h, b))
        {
            n--;
        }
        Dclosedir(h);
        found = n < 0;
        strcpy(name, b + 4);
    }
    else                                        /* a TOS without it */
    {
        char *d = Fgetdta();
        strcpy(file, "*.*");
        for (h = Fsfirst(path, 1); !h && n; n--)
        {
            h = Fsnext();
        }
        found = !h;
        strcpy(name, d + 30);
    }
    strcpy(file, was);
    return found;
}
static int next_file(void)                      /* sends the worker for the next one. 0: there is none */
{
    static char full[2 * LONG_NAME], name[LONG_NAME];
    int from_start = 0;
    for (;;)
    {
        if (!entry(place, name))
        {
            if (from_start++ || tried >= place)  /* none of them was one */
            {
                return 0;
            }
            place = 0;
            continue;
        }
        place++;
        if (++tried > 999)
        {
            return 0;
        }
        if (name[0] != '.')
        {
            strcpy(full, path);
            strcpy(strrchr(full, '\\') + 1, name);
            if (strlen(full) < LONG_NAME)
            {
                ask_for(full);                  /* he looks whether it is a module */
                return 1;
            }
        }
    }
}

/* ---- playing ---- */

static int waiting(void)                        /* the worker has something to do, or something for us that is to be played now */
{
    return busy() || (answered != seen && !(ahead && !want_next && fresh));
}
static void begin(void)
{
    last = 0;
    if (ready && song.sample[1].loop)           /* there is a song */
    {
        sound_skips = 0;
        sound_least = 9999;
        on = 1;
        sound_play(SONG_PLAYS, 0, 0, 0);
    }
}
static void take(void)                          /* what the worker has brought is the song now */
{
    char b[80], *p = b;
    const char *name = strrchr(wanted, '\\') + 1;
    uchar *q = fresh;
    fresh = NULL;
    sound_hold();
    song_take(q, fresh_size);
    sound_speed(sound_rate);                    /* the table for so many channels */
    tried = 0;
    *p++ = ' ';
    strncpy(p, name, 40);
    p[40] = 0;
    p += strlen(p);
    if (song.name[0] > ' ')
    {
        p = put(p, " - ");
        strncpy(p, song.name, 20);
        p[20] = 0;
        p += strlen(p);
    }
    put(p, " ");
    show(WF_NAME, title, b);
    begin();
}
static void arrived(void)                       /* the worker has finished, and the song may change */
{
    if (fresh)
    {
        take();
        return;
    }
    if (trouble == no_memory && on)
    {
        on = ahead = 0;                         /* two of them do not fit: this one goes first */
        sound_hold();
        song_free();
        ask_for(wanted);
        return;
    }
    if (!whole)
    {
        say(trouble);
    }
    else if (!next_file())
    {
        whole = 0;
        say("No modules there");
    }
}
static void look(void)                          /* now and then */
{
    static MOMENT m;
    char b[80], *p = b;
    if (!threads)
    {
        sound_pump();
    }
    if (!busy() && waiting())
    {
        seen = answered;
        if (fresh)
        {
            ahead = want_next = 0;
        }
        arrived();
    }
    if (on && sound_moment(&m))
    {
        if (whole && m.pos == song.length - 1 && !busy() && !ahead)
        {
            ahead = 1;                          /* the next one is unpacked while the end of this one plays */
            next_file();
        }
        if (whole && m.pos < last)
        {
            want_next = 1;
        }
        last = m.pos;
    }
    if (busy() && !ahead)
    {
        p = put(p, part ? "Unpacking " : "Loading");
        if (part)
        {
            p = put_number(p, part);
            put(p, "%");
        }
        say(b);
    }
    else if (on)
    {
        p = put_number(p, m.pos + 1);
        p = put(p, "/");
        p = put_number(p, song.length);
        p = put(p, "  ");
        p = put_number(p, song.channels);
        p = put(p, " ch  ");
        if (sound_least < 9999)                 /* so much sound was left at the worst moment */
        {
            p = put_number(p, sound_skips);
            p = put(p, sound_skips == 1 ? " skip  " : " skips  ");
            p = put_number(p, sound_least);
            put(p, " ms");
        }
        say(b);
    }
}

/* ---- the window ---- */

static void draw(int from, const GRECT *area)
{
    GRECT r, a;
    wind_rect(window, WF_WORKXYWH, &r);
    button[0].ob_x = r.x;
    button[0].ob_y = r.y;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    for (wind_rect(window, WF_FIRSTXYWH, &r); r.w && r.h; wind_rect(window, WF_NEXTXYWH, &r))
    {
        a = *area;
        if (rc_intersect(&r, &a))
        {
            objc_draw(button, from, 8, &a);
        }
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}
static void push(int n, int down)
{
    GRECT r;
    if (down != (button[n].ob_state & OS_SELECTED))
    {
        button[n].ob_state ^= OS_SELECTED;
        wind_rect(window, WF_WORKXYWH, &r);
        draw(n, &r);
    }
}
static void choose_rate(void)
{
    short at[2], out[1];
    void *tree[1];
    int i;
    objc_offset(button, RATE, &at[0], &at[1]);
    popup[0].ob_x = at[0];
    popup[0].ob_y = at[1];
    for (i = 0; i < 4; i++)
    {
        popup[i + 1].ob_state = i == rate ? OS_CHECKED : 0;
    }
    if (aes_version >= 0x330)
    {
        at[0] = at[1] = 0;                      /* where the tree says */
        tree[0] = popup;
        i = aes_call(135, at, 2, tree, 1, out, 1) - 1;
    }
    else
    {
        i = (rate + 1) & 3;
    }
    if (i >= 0 && i != rate)
    {
        rate = i;
        button[RATE].ob_spec = (long)(rate_text[i] + 2);
        sound_speed(sound_can(i));
        sound_skips = 0;
        sound_least = 9999;
    }
}
static int pick(const char *what)
{
    static char name[LONG_NAME];
    char mask[LONG_NAME];
    short ok = 0;
    char *e;
    strcpy(mask, path);
    e = strrchr(mask, '\\') + 1;
    strcpy(name, whole ? "" : e);
    strcpy(e, "*.*");
    if (!fsel_exinput(mask, name, &ok, what) || !ok)
    {
        return 0;
    }
    e = strrchr(mask, '\\');
    if (!e || e - mask + strlen(name) >= LONG_NAME - 4)
    {
        return 0;
    }
    e[1] = 0;
    strcpy(path, mask);
    strcat(path, name);
    return 1;
}
static void act(int n)
{
    switch (n)
    {
    case PLAY:
        begin();
        break;
    case STOP:
        on = 0;
        sound_stop();
        say("Stopped");
        break;
    case NEXT:
        if (whole && !ahead && !busy())
        {
            next_file();
        }
        want_next = whole;
        break;
    case LOAD:
        if (!busy() && pick("Load a module") && *(strrchr(path, '\\') + 1))
        {
            whole = ahead = want_next = 0;
            ask_for(path);
        }
        break;
    case DIR:
        if (!busy() && pick("Any file of the folder"))
        {
            whole = 1;
            place = tried = ahead = want_next = 0;
            if (!next_file())
            {
                say("Nothing there");
            }
        }
        break;
    case RATE:
        choose_rate();
        break;
    }
}
static void clicked(int x, int y)
{
    short b, k, mx, my;
    int n;
    if (wind_find(x, y) != window || (n = objc_find(button, 0, 8, x, y)) <= 0)
    {
        return;
    }
    wind_update(BEG_MCTRL);
    do
    {
        graf_mkstate(&mx, &my, &b, &k);
        push(n, objc_find(button, 0, 8, mx, my) == n);
        evnt_timer(20);
    }
    while (b & 1);
    wind_update(END_MCTRL);
    if (button[n].ob_state & OS_SELECTED)
    {
        act(n);
        push(n, 0);
    }
}
static void set(OBJECT *o, int type, const char *text, int x, int y, int w, int h)
{
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = OF_SELECTABLE;
    o->ob_spec = (long)text;
    o->ob_x = x;
    o->ob_y = y;
    o->ob_width = w;
    o->ob_height = h;
}
static void trees(void)
{
    static const char *const text[] = { "Play", "Stop", "Next", "Load", "Dir" };
    int i, gap = char_w / 2, w = 5 * char_w, h = char_h + 2;
    set(button, G_BOX, (const char *)0x1070L, 0, 0, gap + LAST * (w + gap), h + gap);
    set(popup, G_BOX, (const char *)0xff1070L, 0, 0, 6 * char_w, 4 * char_h);
    button[0].ob_flags = popup[0].ob_flags = 0;
    button[0].ob_next = popup[0].ob_next = -1;
    for (i = 1; i <= LAST; i++)
    {
        set(&button[i], G_BUTTON, i == RATE ? rate_text[rate] + 2 : text[i - 1], gap + (i - 1) * (w + gap), gap / 2 + 1, w, h - 2);
        button[i].ob_next = i == LAST ? 0 : i + 1;
    }
    for (i = 1; i <= 4; i++)
    {
        set(&popup[i], G_STRING, rate_text[i - 1], 0, (i - 1) * char_h, 6 * char_w, char_h);
        popup[i].ob_next = i == 4 ? 0 : i + 1;
    }
    button[0].ob_head = popup[0].ob_head = 1;
    button[0].ob_tail = LAST;
    popup[0].ob_tail = 4;
    button[LAST].ob_flags |= OF_LASTOB;
    popup[4].ob_flags |= OF_LASTOB;
}
static int open_window(void)
{
    GRECT r, desk;
    r.x = r.y = 0;
    r.w = button[0].ob_width;
    r.h = button[0].ob_height;
    wind_calc(WC_BORDER, KIND, &r, &r);
    wind_rect(0, WF_WORKXYWH, &desk);
    r.x = (desk.x + (desk.w - r.w) / 2) & ~7;
    r.y = desk.y + 2 * char_h;
    window = wind_create(KIND, &r);
    if (window < 0)
    {
        return 0;
    }
    show(WF_NAME, title, " RTPlay ");
    say(ready ? sound_name() : "No PCM sound here");
    wind_open(window, &r);
    return 1;
}
int main(int argc, char **argv)
{
    short msg[8], x, y, b, k, key, n;
    int e, done = 0, i;
    GRECT r;
    long tid;
    if (appl_init() < 0)
    {
        return 1;
    }
    graf_handle(&char_w, &char_h, &x, &y);
    long_names();
    if (aes_version >= 0x400)                   /* the file selector may show and give long names (0x100); we know AP_TERM (1) */
    {
        shel_write(9, 0x101, 0, "", "");
    }
    song_free();
    ready = sound_begin();
    if (thr_there())
    {
        tid = spr_thread(worker, NULL, NULL, 4096, THREAD_DETACHED);
        threads = tid > 0;
        if (threads)
        {
            Prenice((int)tid, 5);
        }
    }
    unpack_step = threads ? step : NULL;
    for (i = 0; ready && i < 4; i++)
    {
        strcpy(rate_text[i] + 2, rates[sound_can(0) > 7000][i]);
        if (sound_can(i) == sound_rate)
        {
            rate = i;
        }
    }
    trees();
    if (!open_window())
    {
        done = 1;
    }
    graf_mouse(ARROW, NULL);
    path[0] = 'A' + Dgetdrv();
    path[1] = ':';
    Dgetpath(path + 2, 0);
    strcat(path, "\\");
    if (argc > 1 && strlen(argv[1]) < LONG_NAME && strrchr(argv[1], '\\'))
    {
        strcpy(path, argv[1]);
        if (path[strlen(path) - 1] == '\\')     /* a folder */
        {
            whole = 1;
            next_file();
        }
        else
        {
            ask_for(path);
        }
    }
    while (!done)
    {
        e = MU_MESAG | MU_BUTTON | (on || waiting() ? MU_TIMER : 0);          /* else nothing wakes us */
        e = evnt_multi(e, 1, 1, 1, 0, NULL, 0, NULL, msg, !threads ? 20 : waiting() || want_next ? 100 : 500, &x, &y, &b, &k, &key, &n);
        if (e & MU_MESAG)
        {
            r.x = msg[4];
            r.y = msg[5];
            r.w = msg[6];
            r.h = msg[7];
            switch (msg[0])
            {
            case WM_REDRAW:
                draw(0, &r);
                break;
            case WM_TOPPED:
                wind_set(window, WF_TOP, window, 0, 0, 0);
                break;
            case WM_MOVED:
                wind_set(window, WF_CURRXYWH, r.x, r.y, r.w, r.h);
                break;
            case WM_CLOSED:
            case AP_TERM:
                done = 1;
                break;
            }
        }
        if (e & MU_BUTTON)
        {
            clicked(x, y);
        }
        look();
    }
    leave = 1;
    if (threads)
    {
        asked++;
        spr_wakeup(&asked, 1);
        for (i = 0; i < 200 && !gone; i++)
        {
            spr_wait(&gone, 0, 10);
        }
    }
    sound_end();
    if (window >= 0)
    {
        wind_close(window);
        wind_delete(window);
    }
    appl_exit();
    return 0;
}

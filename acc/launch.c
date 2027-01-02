/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * launch.c - "Apps": icons on the desktop, one for each group of programs.  Each opens a
 * window with the icons of its programs.  All of them can be moved; a program or a document
 * that is dragged out of its window stays on the desktop.
 *
 * A desktop in each workspace needs some 200 KB.  This is one small program for all of them: it
 * comes along when another workspace is shown.  Where there is a desktop, that shows the
 * icons of the groups, and only the windows are ours.
 *
 * SpriNTtoMac has a version of its own (-DMAC): with the wallpaper, and icons in SVG.
 *
 *   LAUNCH.ACC   an accessory, beside a desktop in the first workspace
 *   LAUNCH.PRG   the same file, instead of the desktop: "shell C:\LAUNCH.PRG" in GEM.CNF
 *   LAUNCH.ICN   the icons (icons/mkicons.py), LAUNCH.INF where the windows were
 *
 * The programs are those of the desktop's "Install application...", in EMUDESK.INF.  At
 * the end of their lines there may be one more text, "group/name/priority".  The desktop
 * keeps it, and is told when it is changed here.  A workspace with the name "*" is a
 * new one each time.
 */
#include "gem.h"

#define MOST        96          /* programs, */
#define GROUPS      12          /* groups */
#ifdef MAC
#define MOST_SPACES 10000       /* the numbers of workspaces are less */
#else
#define MOST_SPACES 1000
#endif
#define SPACE_BIT   (1 << (me & 7))
#define LEN         12          /* of the name of a group, and of a program */
#define CELL_W      78          /* one icon with its name */
#ifdef MAC
#define ICON_H      32
#else
#define ICON_H      24          /* the ST's are as large as those of the desktop's drives: icon_small() */
#endif
#define CELL_H      (ICON_H + 14)
#define EDGE        4
#define PLACES      24          /* icons on the desktop */
#define DOCS        10          /* recent documents */

/* shel_write(): see aesdefs.h of the AES */
#define SHW_WORKSPACE 0x57
#define WSO_OPEN    0
#define WSO_NAME    9
#define WSO_FIND    10
#define WSO_NEXT    11
#define WSO_FINE    12
#define WSO_SMALL   13
#define WSO_LAUNCHER 15
#define WSO_DOCUMENT 16
#define WSO_WALL    21
#define WSO_STAGE   22
#define WSO_VIEW    23
#define WSO_SHOW    1
#define WSO_PUSH    25          /* the mouse gets to the next one at the edge of the screen: 0, 1, or 0xff to read it */
#define WSO_GROUP   26          /* these are parts of one: a bit for each, and the name */
#define MS_PICTURE  0x5760      /* word 5: this workspace has another picture behind it */
#define WSO_BEST    17
#define WSO_SETTING 5           /* (which << 8) | value, or | 0xff to read it: 0x100 | value */
#define  AIS_LAYERS 3
#define  AIS_DESK   16          /* how solid our windows are, as the desktop's */
#define WSO_PICTURE 8
#define WSO_LAYERS  7
#define WSO_SVG     18
#define WSO_PLANES  0x0100
#define WSO_MODE    0x4000
#define WSO_TOS     0x2000
#define WSO_OTHER   0x8000
#define MS_SHOWN    0x575b      /* another workspace is shown now: word 5, 6: it has a desktop */
#define MS_LEAVE    0x575c      /* ours is being closed */
#define MS_RECENT   0x575d      /* there is another document */
#define MS_SHORTCUT 0x575e      /* to a desktop: put this there */
#define MS_WORKSPACE 0x5753
#define MS_INSTALLED 0x5758
#define MS_THEME    0x5448      /* one of the AES's settings has changed */
#define MN_SELECTED 10
#define SHUT_COMPLETED 60
#define RESCH_COMPLETED 61

/* a_how in EMUDESK.INF */
#define SP_DESKTOP  0x01
#define SP_MODE     0x02
#define SP_OTHER    0x04
#define SP_COARSE   0x08
#define SP_WINDOW   0x10
#define SP_HIGH     0x20
#define SP_PLAIN    0x40        /* not its SpIDE version */

/* where it runs */
enum { HERE, LOW, MEDIUM, HIGH, HATARI, SPACE };

typedef struct
{
    char *line;                 /* where it is in inf[] */
    char *path, *data, *args, *space;   /* each ends with '@' there */
    WORD gem, parm, where, mode, how, flags, funkey;
    char group[LEN + 1], name[LEN + 1];
    WORD nice;
} PROGRAM;

static char *inf, inf_name[64];
static char root[48] = "C:";            /* where our own files are: SPRINTDIR, or the drive we were started from */

/* name starts with a \ */
static char *in_root(char *out, const char *name)
{
    strcpy(out, root);
    return strcat(out, name);
}

static PROGRAM *prog;                   /* room for "most" of them, */
static WORD most;
static char group[GROUPS][LEN + 1];
static WORD nprogs, ngroups;
static WORD here;                       /* there are workspaces, */
static WORD me;                         /* and this is ours */
static WORD has_desk = 1;               /* ... here */
static WORD me_menu, over;              /* our menu bar is there */
static WORD cw, ch, bw, bh, planes;
static GRECT desk;

#ifdef MAC
#include "dock.h"
#define CLEARER(solid) (((solid) == 100) ? 100 : (solid) * 3 / 5)      /* one sees through our windows better ... */
#define DOCK_SOLID(solid) (((solid) == 100) ? 100 : (solid) * 2 / 5)   /* ... and through the dock most of all */
#define MS_DOCK     0x575f      /* to a desktop: there is a dock with the groups, or not any more */
#else
#define dock_there() 0
#endif

void aes_trap(void *pb);

/* where another program finds this variable of ours */
#ifdef __SPRINT64__
#define SHARED(v)   acc_shared(&(v), sizeof(v))
#else
#define SHARED(v)   ((long)&(v))
#endif

/* ---- small things ---- */

static OBJECT *obj(OBJECT *t, WORD i, WORD parent, WORD type, WORD flags, long spec, WORD x, WORD y, WORD w, WORD h)
{
    OBJECT *o = &t[i], *p;
    WORD k;

    o->ob_next = parent;
    o->ob_head = o->ob_tail = -1;
    o->ob_type = type;
    o->ob_flags = flags;
    o->ob_state = 0;
    o->ob_spec.index = spec;
    o->ob_x = x;
    o->ob_y = y;
    o->ob_width = w;
    o->ob_height = h;
    if (parent >= 0)
    {
        p = &t[parent];
        k = p->ob_tail;
        if (k < 0)
            p->ob_head = i;
        else
            t[k].ob_next = i;
        p->ob_tail = i;
    }

    return o;
}

static WORD low(WORD c)
{
    return ((c >= 'A') && (c <= 'Z')) ? c + 32 : c;
}

static WORD compare(const char *a, const char *b)
{
    while (*a && (low(*a) == low(*b)))
    {
        a++;
        b++;
    }

    return low(*a) - low(*b);
}

static WORD shel_write(WORD doex, WORD isgr, WORD iscr, const char *cmd, const char *tail)
{
    aes_in[0] = doex;
    aes_in[1] = isgr;
    aes_in[2] = iscr;
    aes_ain[0] = cmd;
    aes_ain[1] = tail;

    return aes(121, 3, 1, 2);
}

#define space_call(op, n, cmd, tail)    shel_write(SHW_WORKSPACE, op, n, cmd, tail)

static void menu_bar(OBJECT *t, WORD show)
{
    aes_in[0] = show;
    aes_ain[0] = t;
    aes(30, 1, 1, 1);
}

/* a text of EMUDESK.INF, which ends with '@' */
static char *copy(char *to, const char *from, WORD most)
{
    while (*from && (*from != '@') && (most-- > 0))
        *to++ = *from++;
    *to = '\0';

    return to;
}

static WORD hex(const char **p)
{
    WORD v = 0, c;

    while (**p == ' ')
        (*p)++;
    for (c = 0; c < 2; c++, (*p)++)
    {
        WORD d = low(**p);

        v = v * 16 + ((d >= 'a') ? d - 'a' + 10 : d - '0');
    }

    return v;
}

static void put_hex(char *to, WORD v)
{
    static const char digit[] = "0123456789ABCDEF";

    to[0] = digit[(v >> 4) & 15];
    to[1] = digit[v & 15];
}

/* ---- EMUDESK.INF ---- */

/* behind the next '@' of this line, or NULL */
static const char *behind(const char *p)
{
    while (*p && (*p != '@') && (*p != '\r') && (*p != '\n'))
        p++;

    return (*p == '@') ? p + 1 : NULL;
}

/* one line; 0: it is something else */
static WORD parse(char *line, PROGRAM *g)
{
    const char *p = line + 2, *q;
    char *d;
    WORD c = line[1], flags, i;

    if ((c != 'G') && (c != 'Y') && (c != 'F') && (c != 'P'))
        return 0;
    memset(g, 0, sizeof(*g));
    g->line = line;
    g->gem = (c == 'G') || (c == 'Y');
    g->parm = (c == 'Y') || (c == 'P');
    hex(&p);
    hex(&p);
    g->path = (char *)p + 1;
    if ((*g->path == '*') || (*g->path == '?') || (*g->path == '@') || !(p = behind(p)))
        return 0;
    g->data = (char *)p + 1;
    p = behind(p);
    if (!p || (*p != ' '))
        return 0;
    c = low(p[1]);
    flags = (c >= 'a') ? c - 'a' + 10 : c - '0';
    g->flags = flags & 3;
    g->where = (flags & 0x0c) == 4 ? LOW : (flags & 0x0c) == 8 ? MEDIUM : (flags & 0x0c) == 0x0c ? HATARI : HERE;
    p += 2;
    g->funkey = hex(&p);
    g->args = (char *)p + 1;
    p = behind(p);
    q = NULL;
    if (p && (*p == ' '))
    {
        g->mode = hex(&p) << 8;
        g->mode |= hex(&p);
        g->how = hex(&p);
        g->space = (char *)p + 1;
        if (*g->space != '@')
            g->where = SPACE;
        if ((g->how & SP_HIGH) && (g->where == LOW))
            g->where = HIGH;
        q = behind(p);
    }
    if (q && (*q == ' '))
    {
        for (q++, i = 0; *q && (*q != '/') && (*q != '@'); q++)
            if (i < LEN)
                g->group[i++] = *q;
        if (*q == '/')
        {
            for (q++, i = 0; *q && (*q != '/') && (*q != '@'); q++)
                if (i < LEN)
                    g->name[i++] = *q;
        }
        if (*q == '/')
        {
            WORD minus = (q[1] == '-');

            for (q += 1 + minus; (*q >= '0') && (*q <= '9'); q++)
                g->nice = g->nice * 10 + *q - '0';
            if (minus)
                g->nice = -g->nice;
        }
    }
    if (!g->group[0])
        strcpy(g->group, "Programs");
    if (!g->name[0])                    /* that of the file */
    {
        for (p = q = g->path; *p && (*p != '@'); p++)
            if (*p == '\\')
                q = p + 1;
        for (d = g->name; *q && (*q != '@') && (*q != '.') && (d < g->name + LEN); q++, d++)
            *d = (d == g->name) ? *q : low(*q);
    }

    return 1;
}

static OBJECT *cell_root;                /* the icons in a window, */
static ICONBLK *cell_block;
static TEDINFO *cell_ted;
static PROGRAM **item;                  /* what they are, in a group; NULL: a document, or a group */

/* only as much memory as the installed programs need: we are always there */
static WORD room_for(WORD n)
{
    char *p;

    n = min(max(n + 2, DOCS + GROUPS), MOST);
    if (n <= most)
        return 1;
    if (prog)
        Mfree(prog);
    most = 0;
    p = Malloc(n * (long)(sizeof(PROGRAM) + 2 * sizeof(OBJECT) + sizeof(ICONBLK) + sizeof(TEDINFO) + sizeof(PROGRAM *)) + sizeof(OBJECT));
    prog = (PROGRAM *)p;
    if (!p)
        return 0;
    memset(p, 0, (WORD)(n * (long)(sizeof(PROGRAM) + 2 * sizeof(OBJECT) + sizeof(ICONBLK) + sizeof(TEDINFO) + sizeof(PROGRAM *)) + sizeof(OBJECT)));
    p += n * (long)sizeof(PROGRAM);
    cell_root = (OBJECT *)p;
    p += (1 + 2 * n) * (long)sizeof(OBJECT);
    cell_block = (ICONBLK *)p;
    p += n * (long)sizeof(ICONBLK);
    cell_ted = (TEDINFO *)p;
    p += n * (long)sizeof(TEDINFO);
    item = (PROGRAM **)p;
    most = n;

    return 1;
}

static WORD pattern[3] = { 0x41, 0x43, 0x43 };     /* as in EMUDESK.INF: for 2, 4 and more colours */

/* what our windows have behind the icons, so that one can tell them from the desktop's: for each
 * resolution and number of colours that the user has chosen something for */
#define FILLED  16
static struct
{
    WORD w, h, planes;
    WORD value;                         /* the fill, 0 to 7, times 16, and the colour */
} filled[FILLED];

/* here; else as in the last one with as many colours, else white */
static WORD fill_get(void)
{
    WORD i, value = 0x70;

    for (i = 0; (i < FILLED) && filled[i].planes; i++)
        if (filled[i].planes == planes)
        {
            value = filled[i].value;
            if ((filled[i].w == desk.g_w) && (filled[i].h == desk.g_h))
                break;
        }

    return value & 0x7f;
}

static void fill_set(WORD value)
{
    WORD i;

    for (i = 0; (i < FILLED) && filled[i].planes; i++)
        if ((filled[i].planes == planes) && (filled[i].w == desk.g_w) && (filled[i].h == desk.g_h))
            break;
    if (i == FILLED)                    /* the oldest goes */
        for (i = 0; i < FILLED - 1; i++)
            filled[i] = filled[i + 1];
    filled[i].w = desk.g_w;
    filled[i].h = desk.g_h;
    filled[i].planes = planes;
    filled[i].value = value;
}

#define DEPTH3  ((planes == 1) ? 0 : (planes == 2) ? 1 : 2)

/* the ob_spec of the box behind the icons in a window.  White is what it always was: glass on SpriNTtoMac */
static long window_spec(void)
{
    WORD f = fill_get();

    return 0x00001100L | (((f & 0x0f) && (f & 0x70)) ? f : 0);
}

static void read_inf(void)
{
    PROGRAM g;
    char *p;
    WORD h, i, k;
    long n = 0;

    nprogs = ngroups = 0;
    if (inf)
        Mfree(inf);
    inf = NULL;
    h = (WORD)Fopen(inf_name, 0);
    if (h >= 0)
    {
        n = Fseek(0L, h, 2);
        Fseek(0L, h, 0);
        inf = Malloc(n + 1);
        if (inf)
            n = Fread(h, n, inf);
        Fclose(h);
    }
    if (inf)
        inf[max(n, 0)] = '\0';
    for (i = 0, p = inf; p && *p; p++)
        if ((p[0] == '#') && ((p[1] == 'G') || (p[1] == 'Y') || (p[1] == 'F') || (p[1] == 'P')))
            i++;
    if (!room_for(i) && inf)
    {
        Mfree(inf);
        inf = NULL;
    }
    if (!inf)
        return;
    for (p = inf; *p; p++)
    {
        if ((p[0] == '#') && (p[1] == 'Q'))
        {
            const char *q = p + 2;

            for (i = 0; i < 3; i++)
            {
                pattern[i] = hex(&q);
                hex(&q);
            }
        }
        if ((*p == '#') && (nprogs < most) && parse(p, &g))
        {
            /* one that is there for several kinds of documents: once */
            for (i = 0; (i < nprogs); i++)
                if (!compare(prog[i].name, g.name) && !compare(prog[i].group, g.group))
                    break;
            if (i == nprogs)
            {
                /* sorted by name */
                for (i = nprogs++; (i > 0) && (compare(prog[i-1].name, g.name) > 0); i--)
                    prog[i] = prog[i-1];
                prog[i] = g;
            }
        }
        while (*p && (*p != '\n'))
            p++;
        if (!*p)
            break;
    }
    ngroups = 0;
    for (i = 0; i < nprogs; i++)
    {
        for (k = 0; (k < ngroups) && compare(group[k], prog[i].group); k++)
            ;
        if (k < ngroups)
            continue;
        if (ngroups == GROUPS)          /* no more room: to the last one */
        {
            strcpy(prog[i].group, group[GROUPS - 1]);
            continue;
        }
        for (k = ngroups++; (k > 0) && (compare(group[k-1], prog[i].group) > 0); k--)
            strcpy(group[k], group[k-1]);
        strcpy(group[k], prog[i].group);
    }
}

/* the desktops have all of it in memory, and would write what they know (deskapp.h) */
typedef struct
{
    WORD i_remove;
    UWORD i_flags;
    WORD i_funkey, i_mode, i_how;
    char i_appl[243], i_olddata[8], i_data[8], i_args[16], i_space[16], i_group[40];
} INSTALLED;

static struct
{
    LONG magic;
    WORD from, all, count;
    INSTALLED app;
} block;

/* "group/name/priority" */
static void group_text(char *to, const PROGRAM *g)
{
    WORD n = g->nice;
    char *p;

    strcpy(to, g->group);
    strcat(to, "/");
    strcat(to, g->name);
    if (!n)
        return;
    p = to + strlen(to);
    *p++ = '/';
    if (n < 0)
    {
        *p++ = '-';
        n = -n;
    }
    if (n >= 10)
        *p++ = '0' + n / 10;
    *p++ = '0' + n % 10;
    *p = '\0';
}

static void tell_desktops(const PROGRAM *g, WORD removed)
{
    static const UWORD where[] = { 0, 0x0100, 0x0200, 0x0300, 0x0400, 0x0800 };
    INSTALLED *a = &block.app;
    WORD msg[8], first = 1, type;
    char name[20], *p;

    memset(&block, 0, sizeof(block));
    block.magic = 0x494e5354L;
    block.from = ap_id;
    block.count = 1;
    a->i_remove = removed;
    a->i_flags = (g->gem ? 0x0001 : 0) | (g->parm ? 0x0008 : 0) | (g->flags << 4) | where[g->where]
                | ((g->how & SP_COARSE) ? 0x1000 : 0) | ((g->how & SP_WINDOW) ? 0x2000 : 0);
    a->i_funkey = g->funkey;
    a->i_mode = g->mode;
    a->i_how = g->how & (7 | SP_PLAIN);
    copy(a->i_appl, g->path, 242);
    copy(a->i_olddata, g->data, 7);
    copy(a->i_data, g->data, 7);
    copy(a->i_args, g->args, 15);
    if (g->space)
        copy(a->i_space, g->space, 15);
    group_text(a->i_group, g);
#ifdef __SPRINT64__
    block.magic = TURNED(0x494e5354L);
    TURN(&block.from, 6);
    TURN(&a->i_remove, 10);
#endif

    for (;;)
    {
        aes_in[0] = first ? 0 : 1;
        aes_ain[0] = name;
        aes_ain[1] = &type;
        /* appl_search(mode, name, &type, &id) returns the last two in aes_out here */
        if (!aes(18, 1, 3, 1))
            break;
        first = 0;
        for (p = name; *p == "EMUDESK"[p - name]; p++)
            if (p - name == 6)
                break;
        if (p - name != 6)
            continue;
        memset(msg, 0, sizeof(msg));
        msg[0] = MS_INSTALLED;
        msg[1] = ap_id;
        msg[3] = (WORD)(SHARED(block) >> 16);
        msg[4] = (WORD)SHARED(block);
        type = aes_out[2];
        aes_in[0] = type;
        aes_in[1] = 16;
        aes_ain[0] = msg;
        aes(12, 2, 1, 1);
    }
}

/* a line instead of the one at 'line' (or before the windows), or none; 0: it cannot be written */
static WORD write_inf(char *line, const char *text)
{
    WORD h, ok;
    char *p = line;
    long n;

    if (!inf)
        return 0;
    if (!p)
        for (p = inf; *p; p++)
        {
            if ((p[0] == '#') && (p[1] == 'W'))
                break;
            while (*p && (*p != '\n'))
                p++;
            if (!*p)
                break;
        }
    h = (WORD)Fcreate(inf_name, 0);
    if (h < 0)
        return 0;
    n = p - inf;
    ok = (n == 0) || (Fwrite(h, n, inf) == n);
    if (text)
        ok = ok && (Fwrite(h, (long)strlen(text), text) == strlen(text));
    if (line)
    {
        while (*p && (*p != '\n'))
            p++;
        if (*p)
            p++;
    }
    n = strlen(p);
    ok = ok && (Fwrite(h, n, p) == n);
    Fclose(h);

    return ok;
}

/* the line of a program with its group and name */
static void make_line(char *to, const PROGRAM *g)
{
    char *p = to;

    strcpy(p, g->gem ? (g->parm ? "#Y" : "#G") : (g->parm ? "#P" : "#F"));
    strcat(p, " 06 07 ");
    p = copy(p + 9, g->path, 242);
    *p++ = '@';
    *p++ = ' ';
    p = copy(p, g->data, 7);
    *p++ = '@';
    *p++ = ' ';
    put_hex(p, g->flags | ((g->where == LOW) || (g->where == HIGH) ? 4 : (g->where == MEDIUM) ? 8 : (g->where == HATARI) ? 12 : 0));
    p[0] = p[1];
    put_hex(p + 1, g->funkey);
    p += 3;
    *p++ = ' ';
    p = copy(p, g->args, 15);
    strcpy(p, "@ 00 00 00 ");
    put_hex(p + 2, g->mode >> 8);
    put_hex(p + 5, g->mode);
    put_hex(p + 8, g->how);
    p += 11;
    if (g->space)
        p = copy(p, g->space, 15);
    strcpy(p, "@ ");
    group_text(p + 2, g);
    strcat(p, "@\r\n");
}

/* ---- dialogs ---- */

static WORD npick;
static WORD whats;
static WORD fill_obj, fill_now;         /* the dialog for the background of our windows: its first box */
static WORD picked(WORD o, const GRECT *clip);
static OBJECT dia[52];
static TEDINFO ted[5];
static WORD ndia, nted, dia_y, dia_step, dia_h;

static void dia_begin(const char *title, WORD w, WORD lines)
{
    ndia = nted = 0;
    npick = whats = fill_obj = 0;
    /* a button with an edge is larger than its object: with small letters it needs the room */
    dia_h = (ch > 8) ? ch + 2 : ch + 1;
    dia_step = (ch > 8) ? ch + 12 : ch + 8;
    obj(dia, ndia++, -1, G_BOX, FL3DBAK, 0x00021100L, 0, 0, w * cw, lines * dia_step + ch);
    if (dia[0].ob_height < desk.g_h - 2 * ch)
        dia[0].ob_height += ch / 2;     /* room below the buttons, if the screen has it */
    dia[0].ob_state = 0x0010;
    dia_y = ch - ch / 4;
    obj(dia, ndia++, 0, G_STRING, 0, (long)title, 2 * cw, dia_y, strlen(title) * cw, ch);
}

/* the next line, with what it is about */
static void dia_line(const char *label)
{
    dia_y += dia_step;
    if (label)
        obj(dia, ndia++, 0, G_STRING, 0, (long)label, 2 * cw, dia_y, strlen(label) * cw, ch);
}

static WORD dia_field(char *text, WORD x, WORD len)
{
    static char mask[41], valid[41];
    TEDINFO *t = &ted[nted++];
    WORD i;

    for (i = 0; i < 40; i++)
    {
        mask[i] = '_';
        valid[i] = 'X';
    }
    t->te_ptext = text;
    t->te_ptmplt = mask + 40 - len;     /* they end in the same place */
    t->te_pvalid = valid + 40 - len;
    t->te_font = 3;
    t->te_just = 0;
    t->te_color = 0x1180;
    t->te_thickness = 0;
    t->te_txtlen = t->te_tmplen = len + 1;
    obj(dia, ndia, 0, G_FTEXT, EDITABLE, (long)t, x * cw, dia_y, len * cw, ch);

    return ndia++;
}

/* a row of buttons of which one is on; returns the box, the buttons are behind it */
static WORD dia_choice(const char *const *label, WORD n, WORD x, WORD on)
{
    WORD box = ndia++, i, at = 0, w;

    obj(dia, box, 0, G_IBOX, 0, 0L, x * cw, dia_y - (dia_h - ch) / 2, 10 * cw, dia_h);
    for (i = 0; i < n; i++)
    {
        w = (strlen(label[i]) + 1) * cw;
        obj(dia, ndia, box, G_BUTTON, SELECTABLE | RBUTTON | FL3DBAK | 0x200, (long)label[i], at, 0, w, dia_h);
        if (i == on)
            dia[ndia].ob_state = SELECTED;
        ndia++;
        at += w + 2 * cw;               /* the raised edge takes some of it */
    }
    dia[box].ob_width = at;

    return box;
}

static WORD chosen(WORD box, WORD n)
{
    WORD i;

    for (i = 0; i < n; i++)
        if (dia[box + 1 + i].ob_state & SELECTED)
            return i;

    return -1;
}

static WORD dia_button(const char *label, WORD x, WORD w, WORD flags)
{
    obj(dia, ndia, 0, G_BUTTON, SELECTABLE | EXIT | FL3DBAK | 0x200 | flags, (long)label, x * cw, dia_y - 2, w * cw, ch + 4);

    return ndia++;
}

/* returns the button */
static WORD dia_do(WORD field)
{
    GRECT r;
    WORD i, o = 0;

    dia[ndia - 1].ob_flags |= LASTOB;
    wind_update(BEG_UPDATE);
    aes_ain[0] = dia;
    aes(54, 0, 5, 1);                   /* form_center */
    r.g_x = aes_out[1];
    r.g_y = aes_out[2];
    r.g_w = aes_out[3];
    r.g_h = aes_out[4];
    for (i = 0; i < 2; i++)
    {
        aes_in[0] = i ? 3 : 0;          /* form_dial */
        aes_in[1] = aes_in[2] = aes_in[3] = aes_in[4] = 0;
        aes_in[5] = r.g_x;
        aes_in[6] = r.g_y;
        aes_in[7] = r.g_w;
        aes_in[8] = r.g_h;
        aes(51, 9, 1, 0);
        if (i)
            break;
        graf_mouse(0, NULL);
        objc_draw(dia, 0, 8, &r);
        do
        {
            aes_in[0] = field;          /* form_do */
            aes_ain[0] = dia;
            o = aes(50, 1, 1, 1) & 0x7fff;
        }
        while (picked(o, &r));
    }
    wind_update(END_UPDATE);

    return o;
}

static WORD parameters(const char *name, char *text)
{
    WORD f, ok;

    dia_begin(name, 38, 4);
    dia_line("Parameters:");
    dia_line(NULL);
    f = dia_field(text, 3, 32);
    dia_line(NULL);
    ok = dia_button("OK", 16, 9, DEFAULT);
    dia_button("Cancel", 27, 9, 0);

    return dia_do(f) == ok;
}

/* what may not be in EMUDESK.INF, and spaces at the end */
static void clean(char *s, WORD slash)
{
    char *p;

    for (p = s; *p; p++)
        if ((*p == '@') || (slash && (*p == '/')))
            *p = '-';
    while ((p > s) && (p[-1] == ' '))
        *--p = '\0';
}

static WORD save(char *line, PROGRAM *g)
{
    static char text[400];

    make_line(text, g);
    if (!write_inf(line, text))
    {
        form_alert(1, "[1][EMUDESK.INF cannot be written.][ OK ]");
        return 0;
    }

    return 1;
}

static WORD st_mode(WORD which);

/* ---- the screen of a workspace ---- */

typedef struct
{
    const char *text;
    WORD mode;                          /* for WSO_OPEN, without the colours */
    WORD depths;                        /* a bit for each number of colours; 0: not with this monitor */
} SCREEN;

#define D_2         0x01
#define D_4         0x02
#define D_16        0x04
#define D_256       0x08
#define D_65536     0x10
#define D_16M       0x20
#define DEPTHS      6
#define SCREENS     15
#define COMPAT      0x80                /* one of the ST's, on a Falcon */

static SCREEN screen[SCREENS];
static WORD nscreens, on_mac;
static WORD the_size, the_depth;        /* what the dialog has, from 0; -1: as here */
static WORD size_obj, depth_obj, layer_obj;
static const char *const depth_name[DEPTHS] =
    { "2 colours", "4 colours", "16 colours", "256 colours", "65,536 colours", "16 million" };

static void screen_add(const char *text, WORD mode, WORD depths)
{
    SCREEN *p = &screen[nscreens++];

    p->text = text;
    p->mode = mode;
    p->depths = depths;
}

/* what this machine and its monitor can do: the first three are the ST's */
static void screens_find(void)
{
    static const char *const mac[] = { "As at start", "640 x 480", "800 x 600", "1024 x 768", "1280 x 800",
        "1440 x 900", "1680 x 1050", "1920 x 1080" };
    long vdo = 0;
    WORD now = (WORD)xbios(4), mono, vga, i;

    nscreens = on_mac = 0;
    getcookie(0x5f56444fL /* _VDO */, &vdo);
    vdo >>= 16;
    if (vdo == 3)
    {
        now = (WORD)xbios(88, -1);
        i = (WORD)xbios(89);
        on_mac = (now & 0x0800) != 0;
        mono = !on_mac && (i == 0);
        vga = (i == 2);
    }
    else
    {
        mono = (now == 2) || (now == 6);
        vga = 0;
    }
    if (vdo < 2)
    {
        screen_add("320 x 200, low", LOW - LOW, mono ? 0 : D_2 | D_4 | D_16);
        screen_add("640 x 200, medium", MEDIUM - LOW, mono ? 0 : D_2 | D_4);
    }
    else
    {
        screen_add("320 x 200, low", st_mode(LOW), mono ? 0 : D_16);
        screen_add("640 x 200, medium", st_mode(MEDIUM), mono ? 0 : D_4);
    }
    screen_add("640 x 400, high", (vdo == 3) ? st_mode(HIGH) : 2, (vdo == 3) || ((vdo == 2) ? !mono : mono) ? D_2 : 0);
    if (vdo == 2)
    {
        screen_add("320 x 480", 7, mono ? 0 : D_256);
        screen_add("640 x 480", 4, mono ? 0 : D_16);
        screen_add("1280 x 960", 6, mono ? D_2 : 0);
    }
    else if (vdo == 3)
    {
        i = mono ? 0 : D_4 | D_16 | D_256 | D_65536;
        now &= on_mac ? 0 : 0x20;       /* 50 or 60 Hz stays */
        if (vga)
        {
            screen_add("320 x 240", now | 0x110, i);
            screen_add("320 x 480", now | 0x010, i);
            i = mono ? 0 : D_2 | D_4 | D_16 | D_256;
            screen_add("640 x 240", now | 0x118, i);
            screen_add("640 x 480", now | 0x018, on_mac ? i | D_65536 | D_16M : i);
        }
        else
        {
            screen_add("320 x 200", now, i);
            screen_add("320 x 400", now | 0x100, i);
            if (i)
                i |= D_2;
            screen_add("640 x 200", now | 0x008, i);
            screen_add("640 x 400", now | 0x108, i);
            if (on_mac)
                screen_add("640 x 480", 0x0810, D_65536 | D_16M);
        }
        if (on_mac)
        {
            for (i = 2; i < 8; i++)
                screen_add(mac[i], 0x0800 + i * 0x10, D_65536 | D_16M);
            screen_add(mac[0], 0x0800, D_65536 | D_16M);
        }
    }
}

/* the number for WSO_OPEN */
static WORD screen_mode(WORD size, WORD depth)
{
    WORD mode = screen[size].mode, all;
    long vdo = 0;

    getcookie(0x5f56444fL /* _VDO */, &vdo);
    if ((vdo >> 16) < 2)
    {
        all = (mode == 0) ? 2 : (mode == 1) ? 1 : 0;    /* its most colours: 4, 2, 1 planes */
        return (depth < all) ? mode + (depth + 1) * WSO_PLANES : mode;
    }
    if (((vdo >> 16) == 2) || (mode & COMPAT))
        return mode;
    if ((depth >= 4) && (size > 2) && on_mac && !(mode & 0x0800) && (screen[size].depths & D_16M))
        mode = 0x0810;                  /* 640 x 480 as the Mac's own */

    return mode | depth;                /* 0: one plane, ... 4: 16 bits; the Mac's 5: 32 */
}

/* the other way round; the_size -1: there is none like it */
static void screen_find(WORD mode)
{
    for (the_size = 0; the_size < nscreens; the_size++)
        for (the_depth = 0; the_depth < DEPTHS; the_depth++)
            if ((screen[the_size].depths & (1 << the_depth)) && (screen_mode(the_size, the_depth) == mode))
                return;
    the_size = the_depth = -1;
}

/* a box with a text and an arrow, that opens a list; its objects are the box and the two */
static WORD pick_box(WORD x, WORD w)
{
    WORD b = ndia;

    ndia += 3;
    npick = 1;
    obj(dia, b, 0, G_BOX, TOUCHEXIT, 0x00ff1100L, x * cw, dia_y - 1, w * cw, ch + 2);
    dia[b].ob_state = SHADOWED;
    obj(dia, b + 1, b, G_STRING, TOUCHEXIT, 0L, cw / 2, 1, (w - 2) * cw, ch);
    obj(dia, b + 2, b, G_STRING, TOUCHEXIT, (long)"\002", (w - 1) * cw - cw / 2, 1, cw, ch);

    return b;
}

static void pick_show(void)
{
    static char short_name[8];
    const char *d;
    WORD i;

    dia[size_obj + 1].ob_spec.string = (char *)((the_size < 0) ? "As here" : screen[the_size].text);
    for (i = 0; (i < DEPTHS - 1) && ((1 << i) < planes); i++)
        ;                               /* what there is here */
    d = depth_name[(the_size < 0) ? i : the_depth];
    if (desk.g_w < 50 * cw)             /* there is only room for the number */
    {
        for (i = 0; d[i] && (d[i] != ' ') && (i < 7); i++)
            short_name[i] = d[i];
        short_name[i] = '\0';
        d = short_name;
    }
    dia[depth_obj + 1].ob_spec.string = (char *)d;
    dia[depth_obj + 1].ob_state = dia[depth_obj + 2].ob_state = (the_size < 0) ? DISABLED : 0;
}

static WORD dia_wide(void)
{
    return (desk.g_w < 50 * cw) ? 39 : 49;
}

/* the line "Screen:" */
static void dia_screen(void)
{
    dia_line("Screen:");
    size_obj = pick_box(10, 19);
    depth_obj = pick_box(30, (desk.g_w < 50 * cw) ? 8 : 17);
    pick_show();
    layer_obj = -1;
}

/* the list below object o; returns what has been chosen, or -1 */
static WORD pick_list(WORD o, const char *const *text, const WORD *off, WORD n, WORD now)
{
    static OBJECT list[SCREENS + 2];
    struct { OBJECT *tree; WORD menu, item, scroll, keys; } in, out;
    MRETS m;
    WORD i, x, y, w = dia[o].ob_width + cw;

    obj(list, 0, -1, G_BOX, 0, 0x00ff1100L, 0, 0, w, n * ch);
    for (i = 0; i < n; i++)
    {
        obj(list, i + 1, 0, G_STRING, SELECTABLE, (long)text[i], 0, i * ch, w, ch);
        list[i + 1].ob_state = off[i] ? DISABLED : (i == now) ? CHECKED : 0;
    }
    list[n].ob_flags |= LASTOB;
    objc_offset(dia, o, &x, &y);
    in.tree = list;
    in.menu = 0;
    in.item = now + 1;
    in.scroll = in.keys = 0;
    /* a click opens it: the button's coming up is not the choice yet */
    for (graf_mkstate(&m); m.buttons & 1; graf_mkstate(&m))
        evnt_timer(20L);
    aes_in[0] = x;
    aes_in[1] = y;                      /* the one that is on now gets there */
    aes_ain[0] = &in;
    aes_ain[1] = &out;
    if (!aes(36, 2, 1, 2) || (out.item < 1) || (out.item > n) || off[out.item - 1])
        return -1;

    return out.item - 1;
}

/* ---- a desktop, or a shell over the whole screen ---- */

#define QUARTERS    4
#define SHELLS      5
enum { W_DESKTOP, W_APPS, SHELL1, W_NONE = SHELL1 + SHELLS };

static const char *const shell_text[W_NONE + 1] = { "  Desktop", "  Apps", "  MSH", "  ASH", "  VSH", "  CP/M", "  DOS", "  None" };
static const char *const shell_tail[SHELLS] = { "-v -e msh", "-v -e ash", "-v -e vsh", "-v -e cpm", "-v -e dos" };
static WORD what_box[QUARTERS], what[QUARTERS];     /* W_DESKTOP..., SHELL1 + which one */
static WORD what_first;             /* SHELL1: only shells are in the list */

static void what_pick(WORD x, WORD w)
{
    what_box[whats] = pick_box(x, w);
    dia[what_box[whats] + 1].ob_spec.string = (char *)shell_text[what[whats]] + 2;
    whats++;
}

static WORD what_picked(WORD o, const GRECT *clip)
{
    static WORD off[W_NONE + 1];
    WORD i, n;

    for (i = 0; i < whats; i++)
        if ((o >= what_box[i]) && (o <= what_box[i] + 2))
        {
            n = pick_list(what_box[i], shell_text + what_first, off + what_first,
                          W_NONE + (i >= 2) - what_first, what[i] - what_first);      /* none: only in the second row */
            if (n >= 0)
            {
                what[i] = n + what_first;
                dia[what_box[i] + 1].ob_spec.string = (char *)shell_text[what[i]] + 2;
            }
            objc_draw(dia, what_box[i], 8, clip);
            return 1;
        }

    return 0;
}

/* ---- the background of our windows ---- */

#define FILLS   8
#define PRESETS 12

/* ready ones: what they are with 2, 4 and more colours, -1: not there.  The high digit is the
 * fill (0 none, 7 solid), the low one the colour */
static const struct
{
    const char *name;
    WORD value[3];
} preset[PRESETS] =
{
    { "  White", { 0x70, 0x70, 0x70 } },
    { "  Silver", { 0x11, 0x11, 0x78 } },
    { "  Pearl", { 0x21, 0x21, 0x48 } },
    { "  Slate", { 0x41, 0x41, 0x79 } },
    { "  Mint", { -1, 0x23, 0x23 } },
    { "  Meadow", { -1, 0x73, 0x7b } },
    { "  Rose", { -1, 0x12, 0x12 } },
    { "  Brick", { -1, 0x72, 0x72 } },
    { "  Sky", { -1, -1, 0x35 } },
    { "  Ocean", { -1, -1, 0x74 } },
    { "  Sand", { -1, -1, 0x26 } },
    { "  Lilac", { -1, -1, 0x27 } }
};
static WORD preset_obj;

static WORD preset_now(void)
{
    WORD i;

    for (i = 0; i < PRESETS; i++)
        if (preset[i].value[DEPTH3] == fill_now)
            return i;

    return -1;
}

static const char *preset_name(void)
{
    WORD i = preset_now();

    return (i < 0) ? "Own" : preset[i].name + 2;
}

/* one of the fill styles or of the colours: the sample behind them shows it */
static WORD fill_picked(WORD o, const GRECT *clip)
{
    WORD n = o - fill_obj, colours = min(1 << min(planes, 4), 16);

    if (!fill_obj)
        return 0;
    if ((o >= preset_obj) && (o <= preset_obj + 2))
    {
        const char *text[PRESETS];
        WORD off[PRESETS], i, k = 0, now = -1, which[PRESETS];

        for (i = 0; i < PRESETS; i++)
            if (preset[i].value[DEPTH3] >= 0)
            {
                if (i == preset_now())
                    now = k;
                off[k] = 0;
                which[k] = i;
                text[k++] = preset[i].name;
            }
        i = pick_list(preset_obj, text, off, k, now);
        if (i >= 0)
            fill_now = preset[which[i]].value[DEPTH3];
    }
    else if ((n < 0) || (n >= FILLS + colours))
        return 0;
    else if (n < FILLS)
    {
        fill_now = (fill_now & 0x0f) | (n << 4);
        if (!(fill_now & 0x0f) && (n < 7))
            fill_now |= 1;              /* white on white: there would be nothing to see */
    }
    else
    {
        fill_now = (fill_now & 0x70) | (n - FILLS);
        if (!(fill_now & 0x70))
            fill_now |= 0x70;
    }
    dia[fill_obj + FILLS + colours].ob_spec.index = 0x00011100L | fill_now;
    objc_draw(dia, fill_obj + FILLS + colours, 8, clip);
    dia[preset_obj + 1].ob_spec.string = (char *)preset_name();
    objc_draw(dia, preset_obj, 8, clip);

    return 1;
}

/* a click on one of the two boxes: the dialog goes on */
static WORD picked(WORD o, const GRECT *clip)
{
    static char line[SCREENS + 1][22];
    static const char *text[SCREENS + 1];
    WORD off[SCREENS + 1], number[SCREENS + 1], i, n = 0, now = 0, which;

    if (what_picked(o, clip) || fill_picked(o, clip))
        return 1;
    if (!npick || (o < size_obj) || (o > depth_obj + 2))
        return 0;
    which = (o >= depth_obj);
    if (!which)
    {
        for (i = -1; i < nscreens; i++, n++)
        {
            number[n] = i;
            off[n] = (i >= 0) && !screen[i].depths;
            strcpy(line[n], "  ");
            strcat(line[n], (i < 0) ? "As here" : screen[i].text);
            if (i == the_size)
                now = n;
        }
    }
    else if (the_size >= 0)
        for (i = 0; i < DEPTHS; i++)
            if (screen[the_size].depths & (1 << i))
            {
                number[n] = i;
                off[n] = 0;
                strcpy(line[n], "  ");
                strcat(line[n], depth_name[i]);
                if (i == the_depth)
                    now = n;
                n++;
            }
    if (!n)
        return 1;
    for (i = 0; i < n; i++)
        text[i] = line[i];
    i = pick_list(which ? depth_obj : size_obj, text, off, n, now);
    if (i >= 0)
    {
        if (which)
            the_depth = number[i];
        else
        {
            the_size = number[i];
            /* the same number of colours if it has that, else its most */
            if ((the_size >= 0) && ((the_depth < 0) || !(screen[the_size].depths & (1 << the_depth))))
                for (the_depth = DEPTHS - 1; !(screen[the_size].depths & (1 << the_depth)); the_depth--)
                    ;
        }
        pick_show();
    }
    objc_draw(dia, size_obj, 8, clip);
    objc_draw(dia, depth_obj, 8, clip);

    return 1;
}

/* "Windows as layers", where it can be chosen; other: not as the setting for all says */
static void dia_layers(WORD other)
{
    static const char *const text[] = { "Windows as layers" };
    WORD on = space_call(WSO_SETTING, (AIS_LAYERS << 8) | 0xff, NULL, NULL);

    if (!on_mac || !on)
        return;
    dia_line(NULL);
    layer_obj = dia_choice(text, 1, 10, ((on & 1) != other) ? 0 : -1);
    dia[layer_obj + 1].ob_flags &= ~RBUTTON;
}

static WORD layers_other(void)
{
    WORD on = space_call(WSO_SETTING, (AIS_LAYERS << 8) | 0xff, NULL, NULL);

    return (layer_obj >= 0) && (((dia[layer_obj + 1].ob_state & SELECTED) != 0) != (on & 1));
}

/* 1: OK, 0: cancelled, 2: take it out of the list */
static WORD properties(PROGRAM *g, WORD new)
{
    static const char *const place[] = { "Here", "New", "Named:" };
    static const char *const prio[] = { "Low", "Normal", "High" };
    static const char *const version[] = { "SpIDE", "Standard" };
    static const char *const tosmode[] = { "Has the machine to itself" };
    static char args[16], space[16];
    WORD f, f2, ok, remove = -1, wbox, pbox, tbox, vbox, b, where, i, odd = 0;

    copy(args, g->args, 15);
    space[0] = '\0';
    where = (g->where == HERE) || (g->where == HATARI) ? 0 : 1;
    screens_find();
    the_size = the_depth = -1;
    if ((g->where >= LOW) && (g->where <= HIGH))
    {
        the_size = g->where - LOW;
        for (the_depth = DEPTHS - 1; (the_depth > 0) && !(screen[the_size].depths & (1 << the_depth)); the_depth--)
            ;
    }
    if (g->where == SPACE)
    {
        copy(space, g->space, 15);
        where = 2;
        if ((space[0] == '*') && !space[1])
        {
            where = 1;
            space[0] = '\0';
        }
        if (g->how & SP_MODE)
        {
            screen_find(g->mode);
            odd = the_size < 0;         /* one of another machine */
        }
    }

    dia_begin(new ? "New program" : "Properties", dia_wide(), on_mac && here ? 12 : 11);
    dia_line("Name:");
    f = dia_field(g->name, 12, LEN);
    dia_line("Group:");
    dia_field(g->group, 12, LEN);
    dia_line("Arguments:");
    dia_field(args, 14, 15);
    dia_line("Workspace:");
    wbox = dia_choice(place, 3, 13, where);
    dia_line(NULL);
    f2 = dia_field(space, 13, 15);
    (void)f2;
    dia_screen();
    dia_layers((g->how & SP_OTHER) != 0);
    dia_line(NULL);
    tbox = dia_choice(tosmode, 1, 10, (g->where >= LOW) && (g->where <= HIGH) ? 0 : -1);
    dia[tbox + 1].ob_flags &= ~RBUTTON;
    dia_line("Priority:");
    pbox = dia_choice(prio, 3, 13, (g->nice > 0) ? 0 : (g->nice < 0) ? 2 : 1);
    dia_line("Version:");
    vbox = dia_choice(version, 2, 13, (g->how & SP_PLAIN) != 0);
    dia_line(NULL);
    if (!new)
        remove = dia_button("Remove...", 2, 10, 0);
    ok = dia_button("OK", dia_wide() - 23, 9, DEFAULT);
    dia_button("Cancel", dia_wide() - 11, 9, 0);
    b = dia_do(f);
    if (b == remove)
        return 2;
    if (b != ok)
        return 0;

    clean(g->name, 1);
    clean(g->group, 1);
    clean(args, 0);
    clean(space, 0);
    if (!g->group[0])
        strcpy(g->group, "Programs");
    if (!g->name[0])
        strcpy(g->name, "?");
    where = chosen(wbox, 3);
    i = the_size;
    if (chosen(tbox, 1) == 0)
    {
        i = ((i < 0) || (i > 2)) ? MEDIUM : LOW + i;      /* only the ST's own */
        g->where = i;
        g->how &= ~(SP_MODE | SP_OTHER | SP_DESKTOP | SP_HIGH);
        if (i == HIGH)
            g->how |= SP_HIGH;
        g->mode = 0;
        space[0] = '\0';
    }
    else if ((where > 0) || (i >= 0) || layers_other())    /* another screen is another workspace */
    {
        if ((where == 1) || !space[0])
            strcpy(space, "*");
        g->where = SPACE;
        g->how &= ~SP_HIGH;
        g->how &= ~SP_OTHER;
        if (layers_other())
            g->how |= SP_OTHER;
        if (i >= 0)
        {
            g->mode = screen_mode(i, the_depth);
            g->how |= SP_MODE;
        }
        else if (!odd)
        {
            g->mode = 0;
            g->how &= ~SP_MODE;
        }
    }
    else if (g->where != HATARI)
    {
        g->where = HERE;
        g->mode = 0;
        g->how &= SP_COARSE | SP_PLAIN;
        space[0] = '\0';
    }
    if (chosen(vbox, 2) == 1)
        g->how |= SP_PLAIN;
    else
        g->how &= ~SP_PLAIN;
    i = chosen(pbox, 3);
    if ((i == 1) || ((i == 0) && (g->nice <= 0)) || ((i == 2) && (g->nice >= 0)))
        g->nice = (i == 0) ? 5 : (i == 2) ? -5 : 0;
    strcat(args, "@");
    strcat(space, "@");
    g->args = args;
    g->space = space;

    return 1;
}

static void changed(void);

static void edit(PROGRAM *which)
{
    static PROGRAM g;
    WORD ret;

    g = *which;
    ret = properties(&g, 0);
    if (ret == 0)
        return;
    if (ret == 2)
    {
        if (form_alert(2, "[2][Take it out of the list?|The program itself stays.][Remove|Cancel]") != 1)
            return;
        if (!write_inf(g.line, NULL))
        {
            form_alert(1, "[1][EMUDESK.INF cannot be written.][ OK ]");
            return;
        }
        tell_desktops(&g, 1);
        changed();
        return;
    }
    if (save(g.line, &g))
    {
        tell_desktops(&g, 0);
        changed();
    }
}

static void add(const char *to)
{
    static char path[128] = "", file[64], full[250];
    PROGRAM g;
    char *p, *e = NULL;
    WORD i;

    if (!path[0])
    {
        in_root(path, "\\*.*");
    }
    file[0] = '\0';
    aes_ain[0] = path;
    aes_ain[1] = file;
    aes_ain[2] = "Which program?";
    if (!aes(91, 0, 2, 3) || !aes_out[1] || !file[0])
        return;
    strcpy(full, path);
    for (p = full + strlen(full); (p > full) && (p[-1] != '\\'); p--)
        ;
    strcpy(p, file);
    memset(&g, 0, sizeof(g));
    for (i = 0; (p[i] != '\0') && (p[i] != '.'); i++)
        if (i < LEN)
            g.name[i] = i ? low(p[i]) : p[i];
    e = p + i;
    if (!*e || !(!compare(e, ".PRG") || !compare(e, ".APP") || !compare(e, ".GTP") || !compare(e, ".TOS") || !compare(e, ".TTP")))
    {
        form_alert(1, "[1][That is not a program.][ OK ]");
        return;
    }
    strcat(full, "@");
    g.path = full;
    g.data = g.args = "@";
    g.flags = 3;                        /* it starts in its own folder, and gets full paths */
    g.gem = compare(e, ".TOS") && compare(e, ".TTP");
    g.parm = !compare(e, ".GTP") || !compare(e, ".TTP");
    strcpy(g.group, to ? to : "Programs");
    if (properties(&g, 1) != 1)
        return;
    if (save(NULL, &g))
    {
        tell_desktops(&g, 0);
        changed();
    }
}

/* ---- to start one ---- */

/* the number of ST low, medium or high for WSO_OPEN */
static WORD st_mode(WORD which)
{
    long vdo = 0;
    WORD now;

    getcookie(0x5f56444fL /* _VDO */, &vdo);
    if ((vdo >> 16) != 3)
    {
        now = (WORD)xbios(4);
        return ((now == 2) || (now == 6)) ? now : (which == MEDIUM);
    }
    now = (WORD)xbios(88, -1);
    if (now & 0x0800)                   /* the screen of SpriNTtoMac */
        now = ((WORD)xbios(89) == 2) ? 0x10 : 0;
    now &= 0x30;
    if (which == HIGH)
        return 0x80 | now | 0x08 | ((now & 0x10) ? 0 : 0x100);

    return 0x80 | now | ((which == MEDIUM) ? 0x09 : 0x02) | ((now & 0x10) ? 0x100 : 0);
}

static void no_room(void)
{
    /* the last word: the lowest number that is free */
    aes_in[0] = MS_WORKSPACE;
    if ((aes(130, 1, 5, 0) == 1) && !aes_out[4])
    {
        form_alert(1, "[1][There can be no more|workspaces than these.][ OK ]");
        return;
    }
    form_alert(1, "[1][There is not enough memory|for another workspace.][ OK ]");
}

/* our environment, with ARGV for a document that has spaces in its name; NULL: not needed */
static char *with_argv(const char *cmd, const char *doc)
{
#ifndef __SPRINT64__
    extern char *base;
#endif
    const char *old, *p;
    char *env, *q;
    long len = 32;

    for (p = doc; *p && (*p != ' '); p++)
        ;
    if (!*p)
        return NULL;
#ifdef __SPRINT64__
    old = acc_environment();
#else
    old = *(char **)(base + 44);
#endif
    for (p = old; p && *p; p += strlen(p) + 1)
        len += strlen(p) + 1;
    env = q = Malloc(len + strlen(cmd) + strlen(doc));
    if (!env)
        return NULL;
    for (p = old; p && *p && !((p[0] == 'A') && (p[1] == 'R') && (p[2] == 'G') && (p[3] == 'V')); p += strlen(p) + 1)
    {
        strcpy(q, p);
        q += strlen(q) + 1;
    }
    strcpy(q, "ARGV=");
    q += 6;
    strcpy(q, cmd);
    q += strlen(q) + 1;
    strcpy(q, doc);
    q += strlen(q) + 1;
    *q = '\0';

    return env;
}

/* with a document, or doc is NULL */
static WORD start(PROGRAM *g, const char *doc)
{
    static char cmd[250], tail[130], name[20];
    long x[5];
    char *env = NULL;
    char *p;
    WORD n, mode;

    copy(cmd, g->path, 249);
    if (here && !(g->how & SP_PLAIN))
        space_call(WSO_BEST, 0, cmd, NULL);
    p = copy(tail + 1, g->args, 15);
    if (doc)
    {
        if ((p != tail + 1) || (strlen(doc) > 124))
            p = tail + 1;               /* no room for both */
        strcpy(p, doc);
        p += strlen(p);
    }
    else if (g->parm)
    {
        if (!parameters(g->name, tail + 1))
            return 0;
        p = tail + 1 + strlen(tail + 1);
    }
    tail[0] = p - tail - 1;
    p[1] = 0x0d;

    /* it starts in its own folder */
    for (p = cmd + strlen(cmd); (p > cmd + 3) && (p[-1] != '\\'); p--)
        ;
    if (cmd[1] == ':')
    {
        WORD c = p[-1];

        gemdos(0x0e, (int)(low(cmd[0]) - 'a'));
        p[-1] = '\0';
        gemdos(0x3b, (p > cmd + 3) ? cmd + 2 : "\\");
        p[-1] = c;
    }
    if ((WORD)gemdos(0x43, cmd, 0, 0) < 0)
    {
        form_alert(1, "[1][This program is not where it|was when it was installed.][ OK ]");
        return 0;
    }

    if (g->where == HATARI)
    {
        /* the one that opens images of floppy disks does it */
        for (n = 0; n < nprogs; n++)
            if ((prog[n].data[0] == '*') && (prog[n].data[2] == 'S') && (prog[n].data[3] == 'T') && (prog[n].data[4] == '@'))
                break;
        if (n == nprogs)
        {
            form_alert(1, "[1][Nothing is installed for|floppy disk images (*.ST),|which would run this in|an Atari of its own.][ OK ]");
            return 0;
        }
        strcpy(tail + 1, cmd);
        tail[0] = strlen(tail + 1);
        tail[tail[0] + 2] = 0x0d;
        copy(cmd, prog[n].path, 249);

        return shel_write(1, 1, 1, cmd, tail) > 0;
    }

    if (here && (g->how & SP_WINDOW))
        space_call(WSO_SMALL, (g->where != HERE) ? 1 : 0, NULL, NULL);
    if (here && (g->where >= LOW) && (g->where <= HIGH))
    {
        n = space_call(WSO_OPEN, WSO_MODE | WSO_TOS | st_mode(g->where), cmd, tail);
        if (n <= 0)
            no_room();
        return n > 0;
    }
    if (here && (g->where == SPACE))
    {
        mode = ((g->how & SP_MODE) ? (WSO_MODE | g->mode) : 0) | ((g->how & SP_OTHER) ? WSO_OTHER : 0);
        copy(name, g->space, 15);
        n = 0;
        if ((name[0] == '*') && !name[1])
            strcpy(name, g->name);      /* a new one, each time */
        else
            n = space_call(WSO_FIND, mode, name, NULL);
        if (n <= 0)
        {
            n = space_call(WSO_OPEN, mode, (g->how & SP_DESKTOP) ? NULL : "", "");
            if ((n <= 0) && (g->how & SP_MODE))
                n = space_call(WSO_OPEN, 0, (g->how & SP_DESKTOP) ? NULL : "", "");
            if (n <= 0)
            {
                no_room();
                return 0;
            }
            space_call(WSO_NAME, n, name, NULL);
        }
        space_call(WSO_NEXT, n, NULL, NULL);
    }
#ifdef MAC
    /* the dock lies over an ST's screen: there */
    if (here && (g->where == HERE) && ((n = space_call(WSO_STAGE, 0, NULL, NULL)) > 0))
        space_call(WSO_NEXT, n, NULL, NULL);
#endif
    if (here && (g->how & SP_COARSE))
        space_call(WSO_FINE, 0, NULL, NULL);
    memset(x, 0, sizeof(x));
    x[0] = (long)cmd;
    x[2] = g->nice;
    if (doc)
    {
        env = with_argv(cmd, doc);
        x[4] = (long)env;
    }
    if (env)
        tail[0] = 127;                  /* ARGV has it, with its spaces */
    if (env || g->nice)
        n = shel_write(1 | (env ? 0x0800 : 0) | (g->nice ? 0x0200 : 0), g->gem, 1, (char *)x, tail);
    else
        n = shel_write(1, g->gem, 1, cmd, tail);
    if (env)
        Mfree(env);
    if (n > 0)
        return 1;
    form_alert(1, "[1][It could not be started. Perhaps|there is not enough memory.][ OK ]");

    return 0;
}

static void desktop(void)
{
    static char cmd[64];

    in_root(cmd, "\\EMUDESK.PRG");
    if (shel_write(1, 1, 1, cmd, "") <= 0)
        form_alert(1, "[1][The desktop could not be started.|Perhaps there is not enough memory.][ OK ]");
}

/* ---- the icons ---- */

typedef struct
{
    char name[14];
    WORD colour;
    WORD mask[64], data[64];
} ICON;

/* those that have been needed so far: the file has more */
typedef struct LOADED
{
    struct LOADED *next;
    ICON icon;
} LOADED;

static LOADED *loaded;
static WORD icon_file = -1;

/* around all calls of find_icon() for ones that may be new */
static void icons_open(void)
{
    char name[64];

    in_root(name, "\\LAUNCH.ICN");
    icon_file = (WORD)Fopen(name, 0);
}

static void icons_close(void)
{
    if (icon_file >= 0)
        Fclose(icon_file);
    icon_file = -1;
}

#ifdef MAC
static WORD svg_named(ICON *icon);
#endif

#ifndef MAC
/*
 * 24 lines of the 32, and 28 dots of the 32, or 24 where these are square.  Of each group the line
 * goes that is most like the one before it, so that no thin line is lost
 */
static WORD differ(const ICON *c, WORD i, WORD down)
{
    WORD k, n = 0;

    for (k = 0; k < 32; k++)
    {
        WORD x = down ? k : i, y = down ? i : k, at = 2 * y + x / 16, was = down ? 2 * (y - 1) + x / 16 : 2 * y + (x - 1) / 16;
        WORD bit = 15 - x % 16, old = down ? bit : 15 - (x - 1) % 16;

        n += ((c->data[at] >> bit) & 1) != ((c->data[was] >> old) & 1);
        n += ((c->mask[at] >> bit) & 1) != ((c->mask[was] >> old) & 1);
    }

    return n;
}

static void icon_small(ICON *c)
{
    static ICON to;
    static WORD line[32], dot[32];
    WORD i, k, best, of, most, x, y, n, low_dots = (desk.g_w >= 600) && (desk.g_h < 300) ? 8 : 4;

    for (i = n = 0; i < 32; i += 4)
    {
        for (k = i ? i : 1, best = k, most = 999; k < i + 4; k++)
            if ((of = differ(c, k, 1)) < most)
            {
                most = of;
                best = k;
            }
        for (k = i; k < i + 4; k++)
            if (k != best)
                line[n++] = k;
    }
    for (i = n = 0; i < 32; i += low_dots)
    {
        for (k = i ? i : 1, best = k, most = 999; k < i + low_dots; k++)
            if ((of = differ(c, k, 0)) < most)
            {
                most = of;
                best = k;
            }
        for (k = i; k < i + low_dots; k++)
            if (k != best)
                dot[n++] = k;
    }
    memset(&to, 0, sizeof(to));
    k = (32 - n) / 2;
    for (y = 0; y < ICON_H; y++)
        for (x = 0; x < n; x++)
        {
            WORD from = 2 * line[y] + dot[x] / 16, bit = 15 - dot[x] % 16, at = 2 * y + (x + k) / 16, b = 15 - (x + k) % 16;

            to.data[at] |= ((c->data[from] >> bit) & 1) << b;
            to.mask[at] |= ((c->mask[from] >> bit) & 1) << b;
        }
    memcpy(c->data, to.data, sizeof(to.data));
    memcpy(c->mask, to.mask, sizeof(to.mask));
}
#endif

/* the one with that name, or NULL */
static ICON *find_icon(const char *name)
{
    LOADED *l;
    char one[16];
    long at;

    for (l = loaded; l; l = l->next)
        if (!compare(l->icon.name, name))
            return &l->icon;
    if (icon_file < 0)
        return NULL;
    for (at = 6; ; at += sizeof(ICON))
    {
        Fseek(at, icon_file, 0);
        if (Fread(icon_file, 14L, one) != 14)
            return NULL;
        if (!compare(one, name))
            break;
    }
    l = Malloc(sizeof(LOADED));
    if (!l)
        return NULL;
    Fseek(at, icon_file, 0);
    Fread(icon_file, sizeof(ICON), &l->icon);
    TURN(&l->icon.colour, 2);           /* (the picture stays as it is) */
#ifdef MAC
    svg_named(&l->icon);
#else
    icon_small(&l->icon);
#endif
    l->next = loaded;
    loaded = l;

    return &l->icon;
}

#ifdef MAC
/*
 * The same icons as SVG, with all pixels of the Mac's display: C:\\ICONS\\NAME.SVG, for groups
 * C:\\ICONS\\GROUPS\\NAME.SVG, or NAME.SVG beside the program.  The AES draws the SVG wherever
 * an ICONBLK has the ib_pdata that belongs to it
 */
#define SVGS    200
static long svg_pair[2 * SVGS];
static WORD svgs;

static WORD svg_load(const char *path, ICON *icon)
{
    long len;
    char *text;
    WORD h;

    if ((svgs == SVGS) || ((h = (WORD)Fopen(path, 0)) < 0))
        return 0;
    len = Fseek(0L, h, 2);
    Fseek(0L, h, 0);
    text = ((len > 0) && (len < 30000L)) ? Malloc(len + 1) : NULL;
    if (text && (Fread(h, len, text) == len))
    {
        text[len] = '\0';
        svg_pair[2 * svgs] = (long)icon->data;
        svg_pair[2 * svgs + 1] = (long)text;
        svgs++;
        space_call(WSO_SVG, svgs, (char *)svg_pair, NULL);
    }
    Fclose(h);

    return text != NULL;
}

static WORD svg_named(ICON *icon)
{
    static char path[] = "C:\\ICONS\\GROUPS\\12345678.SVG";
    const char *p = icon->name;
    char *q;
    WORD i;

    path[0] = inf_name[0];
    strcpy(path + 9, (*p == '=') ? "GROUPS\\" : "");
    q = path + strlen(path);
    if (*p == '=')
        p++;
    if (*p == '*')
        p = (icon->name[0] == '=') ? "GROUP" : "PROGRAM";
    for (i = 0; (i < 8) && *p; i++)
        *q++ = *p++;
    strcpy(q, ".SVG");

    return svg_load(path, icon);
}

/* a program that is not in LAUNCH.ICN: the picture of any, or the one it has brought */
static ICON *svg_program(const PROGRAM *g, const char *name)
{
    char path[140], *p, *slash;
    LOADED *l;
    ICON *any = find_icon("*");

    l = any ? Malloc(sizeof(LOADED)) : NULL;
    if (!l)
        return any;
    l->icon = *any;
    strcpy(l->icon.name, name);
    if (!svg_named(&l->icon))
    {
        copy(path, g->path, 120);
        for (p = slash = path; *p; p++)
            if (*p == '\\')
                slash = p + 1;
        strcpy(slash, name);
        strcat(slash, ".SVG");
        svg_load(path, &l->icon);       /* without: we needn't look again */
    }
    l->next = loaded;
    loaded = l;

    return &l->icon;
}
#endif

static ICON *program_icon(const PROGRAM *g)
{
    char name[14];
    const char *p, *q;
    WORD i;
    ICON *c;

    for (p = q = g->path; *p && (*p != '@'); p++)
        if (*p == '\\')
            q = p + 1;
    for (i = 0; (i < 13) && *q && (*q != '@') && (*q != '.'); i++)
        name[i] = *q++;
    name[i] = '\0';
    c = find_icon(name);
#ifdef MAC
    if (!c)
        return svg_program(g, name);
#endif

    return c ? c : find_icon("*");
}

static ICON *group_icon(const char *group)
{
    char name[LEN + 2];
    ICON *c;

    name[0] = '=';
    strcpy(name + 1, group);
    c = find_icon(name);

    return c ? c : find_icon("=*");
}

/* ---- the desktop, and the windows of the groups ---- */

/* an icon on the desktop: a group, a program or a document */
typedef struct
{
    WORD kind;                  /* 'G', 'P', 'D'; 0: none */
    WORD x, y;                  /* thousandths of the screen: the upper left corner */
    char name[LEN + 1];
    char app[13];               /* D: the program's file, without a folder */
    char path[128];             /* P, D */
} PLACE;

typedef struct
{
    WORD win;                   /* -1: it is not open */
    WORD top, sel;              /* the first line that one sees, and what is selected, or -1 */
    unsigned char open[MOST_SPACES / 8 + 1];    /* a bit for each workspace where it shall be open */
    GRECT last;                 /* in thousandths of the screen: where it was, g_w 0: nowhere yet */
    GRECT work;
    char name[LEN + 1];         /* of the group; empty: not used */
} WINDOW;

static PLACE place[PLACES], recent[DOCS];
static WINDOW wins[GROUPS + 2];
static const char recent_name[] = "Recent", apps_name[] = "Apps";
#define KIND    (NAME | CLOSER | MOVER | 0x0020 | 0x0004 | 0x0040 | 0x0080 | 0x0100)    /* SIZER, FULLER, arrows, VSLIDE */

static OBJECT back_root[1 + 2 * PLACES];
static ICONBLK back_block[PLACES];
static TEDINFO back_ted[PLACES];
static WORD items, back_sel = -1;

static WORD across(const WINDOW *w)
{
    return max((w->work.g_w - 2 * EDGE) / CELL_W, 1);
}

static void add_icon(OBJECT *tree, WORD n, ICONBLK *b, TEDINFO *t, WORD x, WORD y, ICON *c, char *name, WORD selected)
{
    WORD w = strlen(name) * 6 + 2, o = 2 * n + 1;

    b->ib_pmask = c ? c->mask : NULL;
    b->ib_pdata = c ? c->data : NULL;
    b->ib_ptext = "";
    /* the ST's four colours are others */
    b->ib_char = 0x1000 | ((c && (planes >= 4)) ? c->colour << 8 : 0);
    b->ib_wicon = 32;
    b->ib_hicon = ICON_H;
    t->te_ptext = name;
    t->te_ptmplt = t->te_pvalid = "";
    t->te_font = 5;                     /* small */
    t->te_just = 2;
    t->te_color = 0x1180;
    t->te_txtlen = strlen(name) + 1;
    t->te_tmplen = 1;
    if (c)
        obj(tree, o, 0, G_ICON, 0, (long)b, x + (CELL_W - 32) / 2, y + 1, 32, ICON_H);
    else
        obj(tree, o, 0, G_BOX, 0, 0x00ff1100L, x + (CELL_W - 32) / 2, y + 1, 32, ICON_H);
    obj(tree, o + 1, 0, G_TEXT, 0, (long)t, x + (CELL_W - w) / 2, y + ICON_H + 3, w, 9);
    if (selected)
        tree[o].ob_state = tree[o + 1].ob_state = SELECTED;
}

static PROGRAM *by_file(const char *file)
{
    WORD i;

    for (i = 0; i < nprogs; i++)
    {
        const char *p = prog[i].path, *q = p;
        WORD k;

        for ( ; *p && (*p != '@'); p++)
            if (*p == '\\')
                q = p + 1;
        for (k = 0; file[k] && (low(file[k]) == low(q[k])); k++)
            ;
        if (!file[k] && ((q[k] == '@') || (q[k] == '.')))
            return &prog[i];
    }

    return NULL;
}

static PROGRAM *by_path(const char *path)
{
    WORD i, k;

    for (i = 0; i < nprogs; i++)
    {
        for (k = 0; path[k] && (low(path[k]) == low(prog[i].path[k])); k++)
            ;
        if (!path[k] && (prog[i].path[k] == '@'))
            return &prog[i];
    }

    return NULL;
}

static ICON *place_icon(const PLACE *p)
{
    PROGRAM *g;

    if (p->kind == 'G')
        return group_icon(p->name);
    g = (p->kind == 'P') ? by_path(p->path) : by_file(p->app);

    return g ? program_icon(g) : find_icon("*");
}

/* a window: 0: a group, 'D': documents, 'G': the groups themselves */
static WORD kind_of(const WINDOW *w)
{
    return !compare(w->name, apps_name) ? 'G' : !compare(w->name, recent_name) ? 'D' : 0;
}

static char *group_name(WORD n)
{
    return (n < ngroups) ? group[n] : (char *)recent_name;
}

/* the icons of a group's window */
static void build(WINDOW *w)
{
    WORD i, n = 0, cols = across(w), kind = kind_of(w);

    obj(cell_root, 0, -1, G_BOX, 0, window_spec(), w->work.g_x, w->work.g_y, w->work.g_w, w->work.g_h);
    for (i = 0; i < ((kind == 'G') ? ngroups + 1 : kind ? DOCS : nprogs); i++)
    {
        char *name;
        ICON *c;

        if ((kind == 'D') ? !recent[i].kind : !kind ? compare(prog[i].group, w->name) : (i == ngroups) && !recent[0].kind)
            continue;
        if (kind == 'G')
        {
            name = group_name(i);
            c = group_icon(name);
        }
        else
        {
            name = kind ? recent[i].name : prog[i].name;
            c = kind ? place_icon(&recent[i]) : program_icon(&prog[i]);
        }
        item[n] = kind ? NULL : &prog[i];
        add_icon(cell_root, n, &cell_block[n], &cell_ted[n], EDGE + (n % cols) * CELL_W, EDGE + (n / cols - w->top) * CELL_H,
                c, name, w->sel == n);
        n++;
    }
    items = n;
    cell_root[2 * n].ob_flags |= LASTOB;
}

/* all of it, item n (from 0), or this area */
#ifdef MAC
static void rings(WINDOW *w, WORD hit);
#endif

static void draw(WINDOW *w, WORD n, const GRECT *area)
{
    GRECT r, all;

    if (w->win < 0)
        return;
    build(w);
    if (area)
        all = *area;
    else if (n < 0)
        all = w->work;
    else
    {
        all.g_x = w->work.g_x + cell_root[2 * n + 1].ob_x - (CELL_W - 32) / 2;
        all.g_y = w->work.g_y + cell_root[2 * n + 1].ob_y;
        all.g_w = CELL_W;
        all.g_h = CELL_H;
    }
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(w->win, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        if (rc_intersect(&all, &r))
            objc_draw(cell_root, 0, 8, &r);
        wind_get(w->win, WF_NEXTXYWH, &r);
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
#ifdef MAC
    if (n < 0)
        rings(w, -1);
#endif
}

#ifdef MAC
/* what one sees of its icons makes waves on the glass */
static void rings(WINDOW *w, WORD hit)
{
    static GRECT at[DOCK_RINGS];
    GRECT r;
    WORD i, n = 0, x, y, which = -1;

    if ((w->win < 0) || !here)
        return;
    build(w);
    wind_get(w->win, WF_CURRXYWH, &r);
    for (i = 0; (i < items) && (n < DOCK_RINGS); i++)
    {
        x = cell_root[2 * i + 1].ob_x;
        y = cell_root[2 * i + 1].ob_y;
        if ((y < 0) || (y + ICON_H > w->work.g_h))
            continue;
        if (i == hit)
            which = n;
        at[n].g_x = w->work.g_x - r.g_x + x;
        at[n].g_y = w->work.g_y - r.g_y + y;
        at[n].g_w = at[n].g_h = 32;
        n++;
    }
    dock_rings(w->win, at, n, which);
}
#else
#define rings(w, hit)
#endif

static void select_one(WINDOW *w, WORD n)
{
    WORD was = w->sel;

    if (n == was)
        return;
    w->sel = n;
    if (was >= 0)
        draw(w, was, NULL);
    if (n >= 0)
        draw(w, n, NULL);
}

static WORD count_of(const WINDOW *w)
{
    WORD i, n = 0;

    if (kind_of(w) == 'G')
        return ngroups + (recent[0].kind != 0);
    if (kind_of(w))
        for (i = 0; i < DOCS; i++)
            n += recent[i].kind != 0;
    else
        for (i = 0; i < nprogs; i++)
            if (!compare(prog[i].group, w->name))
                n++;

    return n;
}

/* ---- the desktop ---- */

static WORD spot_x[PLACES], spot_y[PLACES];     /* where they are on this screen */

/* it is there, and not in the dock */
static WORD on_back(WORD i)
{
    return place[i].kind && !((place[i].kind == 'G') && dock_there());
}

static WORD spot_free(WORD n, WORD x, WORD y)
{
    WORD i;

    for (i = 0; i < n; i++)
        if (on_back(i) && (spot_x[i] > x - 70) && (spot_x[i] < x + 70) && (spot_y[i] > y - CELL_H + 4) && (spot_y[i] < y + CELL_H - 4))
            return 0;

    return 1;
}

/* on a smaller screen than where they were put, some have to move over: up from the lower edge */
static void spots(void)
{
    WORD i, x, y, step = max(desk.g_w / max(desk.g_w / CELL_W, 1), CELL_W);

    for (i = 0; i < PLACES; i++)
    {
        if (!on_back(i))
            continue;
        spot_x[i] = max(min((WORD)((long)place[i].x * desk.g_w / 1000), desk.g_w - CELL_W), 0);
        spot_y[i] = max(min((WORD)((long)place[i].y * desk.g_h / 1000), desk.g_h - CELL_H), 0);
        if (spot_free(i, spot_x[i], spot_y[i]))
            continue;
        for (y = spot_y[i]; y >= 0; y -= CELL_H)
        {
            for (x = 0; (x <= desk.g_w - CELL_W) && !spot_free(i, x, y); x += step)
                ;
            if (x <= desk.g_w - CELL_W)
            {
                spot_x[i] = x;
                spot_y[i] = y;
                break;
            }
        }
    }
}

static void place_at(const PLACE *p, WORD *x, WORD *y)
{
    *x = spot_x[p - place];
    *y = spot_y[p - place];
}

/* the parts of the background that are to be seen are ours */
static void back_draw(const PLACE *p)
{
    GRECT all = desk, r;
    WORD x, y;

    if (has_desk)
        return;
    if (p)
    {
        place_at(p, &x, &y);
        all.g_x += x;
        all.g_y += y;
        all.g_w = CELL_W;
        all.g_h = CELL_H;
    }
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(0, WF_FIRSTXYWH, &r);
    while (r.g_w && r.g_h)
    {
        if (rc_intersect(&all, &r))
            objc_draw(back_root, 0, 8, &r);
        wind_get(0, WF_NEXTXYWH, &r);
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

#ifdef MAC
/*
 * SpriNTtoMac: the desktop's wallpaper, as host/wall.c gives it to us (see deskwall.c of
 * the desktop).  What the user has chosen is the line #J of EMUDESK.INF
 */
static MFDB wall;                       /* addr NULL: there is none */

long nf_id(const char *name);
long nf_call(long what, ...);
#ifndef __SPRINT64__
__asm__(
    ".text\n"
    "       .globl  _nf_id, _nf_call\n"
    "_nf_id:\n"
    "       .word   0x7300\n"
    "       rts\n"
    "_nf_call:\n"
    "       .word   0x7301\n"
    "       rts\n"
);
#endif

static void wall_free(void)
{
    if (wall.addr)
        Mfree(wall.addr);
    wall.addr = NULL;
}

static void wall_get(void)
{
    static char name[64], other[64];
    const char *p;
    long nf, n = -1, i, count;
    WORD kind = 2, how = 3, own;

    if (!here || (planes < 16))
        return;
    if (wall.addr && (wall.w == desk.g_w) && (wall.h == desk.g_h) && (wall.planes == planes))
        return;
    wall_free();
    if (!getcookie(0x5f5f4e46L /* __NF */, &nf) || !(nf = nf_id("SPRINTTOMAC")) || !space_call(WSO_PICTURE, 0, NULL, NULL))
        return;
    strcpy(name, "Whiteinch");       /* as the desktop, until the user has chosen */
    for (p = inf; p && *p; p++)
        if ((p[0] == '#') && (p[1] == 'J'))
        {
            p += 2;
            kind = hex(&p);
            how = hex(&p);
            hex(&p);
            while (*p == ' ')
                p++;
            copy(name, p, 63);
            break;
        }
    other[0] = '\0';
    own = space_call(WSO_WALL, 0, other, NULL) & 0x3fff;
    if (other[0])                       /* this workspace has one of its own */
    {
        copy(name, other, 63);
        kind = 2;
    }
    else if (own > 1)
        how |= own << 8;                /* the Mac takes another one for each */
    if (!kind)
        return;
    if (kind == 2)                      /* this one */
        for (count = nf_call(nf + 40), i = 0; (i < count) && (n < 0); i++)
            if (nf_call(nf + 41, i, other, 64L) && !compare(other, name))
                n = i;
    wall.w = desk.g_w;
    wall.h = desk.g_h;
    wall.wdwidth = (wall.w + 15) / 16;
    wall.planes = planes;
    wall.addr = Malloc((long)wall.wdwidth * 2 * planes * wall.h);
    if (wall.addr && !nf_call(nf + 42, n, wall.addr, (long)wall.wdwidth * 16, (long)wall.h, (long)planes, (long)how))
        wall_free();
}

#endif

static void back_build(void)
{
    WORD i, x, y, n = 0;

    spots();
    icons_open();
    obj(back_root, 0, -1, G_BOX, 0, 0x00001100L | pattern[(planes == 1) ? 0 : (planes == 2) ? 1 : 2], desk.g_x, desk.g_y, desk.g_w, desk.g_h);
#ifdef MAC
    wall_get();
    if (wall.addr)
    {
        back_root[0].ob_type = 60;      /* G_PICTURE */
        back_root[0].ob_spec.ptr = &wall;
    }
#endif
    for (i = 0; i < PLACES; i++)
    {
        if (!on_back(i))
            continue;
        place_at(&place[i], &x, &y);
        /* (n goes on: the AES walks through the tree) */
        add_icon(back_root, i, &back_block[i], &back_ted[i], x, y, place_icon(&place[i]), place[i].name, back_sel == i);
        n = i;
    }
    back_root[2 * n + (on_back(n) ? 2 : 0)].ob_flags |= LASTOB;
    icons_close();
}

static void back_set(WORD on)
{
    if (on)
        back_build();
#ifdef __SPRINT64__
    aes_in[0] = 0;
    aes_in[1] = 14;
    aes_in[2] = aes_in[3] = aes_in[4] = aes_in[5] = 0;
    aes_ain[0] = on ? back_root : NULL;
    aes(105, 6, 1, on ? 1 : 0);
#else
    wind_set(0, 14 /* WF_NEWDESK */, on ? (WORD)((long)back_root >> 16) : 0, on ? (WORD)(long)back_root : 0, 0, 0);
#endif
#ifdef MAC
    if (!on)
        wall_free();
#endif
}

static void back_select(WORD n)
{
    WORD was = back_sel, k;

    if (n == was)
        return;
    back_sel = n;
    for (k = 0; k < 2; k++, was = n)
        if (was >= 0)
        {
            back_root[2 * was + 1].ob_state = back_root[2 * was + 2].ob_state = (was == n) ? SELECTED : 0;
            back_draw(&place[was]);
        }
}

/* an icon for each group, and none for one that is not there any more */
static void place_groups(void)
{
    WORD i, k, n, cols = max(1000 / 122, 1);

    for (i = 0; i < PLACES; i++)
    {
        if (place[i].kind != 'G')
            continue;
        for (k = 0; (k < ngroups) && compare(group[k], place[i].name); k++)
            ;
        if ((k == ngroups) && (compare(place[i].name, recent_name) || !recent[0].kind))
            place[i].kind = 0;
    }
    for (k = 0; k <= ngroups; k++)
    {
        const char *name = (k < ngroups) ? group[k] : recent_name;

        if ((k == ngroups) && !recent[0].kind)
            break;
        for (i = n = 0; i < PLACES; i++)
            if ((place[i].kind == 'G') && !compare(place[i].name, name))
                break;
        if (i < PLACES)
            continue;
        for (i = 0; (i < PLACES) && place[i].kind; i++)
            ;
        if (i == PLACES)
            break;
        memset(&place[i], 0, sizeof(PLACE));
        place[i].kind = 'G';
        strcpy(place[i].name, name);
        /* along the lower edge at first, eight in a row */
        for (n = 0; ; n++)
        {
            WORD q, x = (n % cols) * 122 + 12, y = 1000 - (n / cols + 1) * 130;

            for (q = 0; q < PLACES; q++)
                if ((q != i) && place[q].kind && (place[q].x > x - 60) && (place[q].x < x + 60) && (place[q].y > y - 60) && (place[q].y < y + 60))
                    break;
            if (q == PLACES)
            {
                place[i].x = x;
                place[i].y = max(y, 0);
                break;
            }
        }
    }
}

/* ---- where everything was: LAUNCH.INF ---- */

#define MAGIC   0x4c493034L     /* LI04 */

#ifdef __SPRINT64__
/* the words of them as they are in the file, or back */
static void state_turn(void)
{
    WORD i;

    for (i = 0; i < GROUPS + 2; i++)
    {
        TURN(&wins[i].win, 6);
        TURN(&wins[i].last, 2 * sizeof(GRECT));
    }
    for (i = 0; i < PLACES; i++)
        TURN(&place[i], 6);
    for (i = 0; i < DOCS; i++)
        TURN(&recent[i], 6);
    TURN(filled, sizeof(filled));
}
#else
#define state_turn()
#endif

static void state_file(WORD writes)
{
    char name[64];
    static void *const part[] = { wins, place, recent, filled };      /* (older files end before the last) */
    static const long size[] = { sizeof(wins), sizeof(place), sizeof(recent), sizeof(filled) };
    LONG magic = TURNED(MAGIC);
    WORD h, i;

    in_root(name, "\\LAUNCH.INF");
    h = (WORD)(writes ? Fcreate(name, 0) : Fopen(name, 0));
    if (h < 0)
        return;
    if (writes)
        Fwrite(h, 4L, &magic);
    else if ((Fread(h, 4L, &magic) != 4) || (magic != TURNED(MAGIC)))
    {
        Fclose(h);
        return;
    }
    state_turn();
    for (i = 0; i < 4; i++)
        if (writes)
            Fwrite(h, size[i], part[i]);
        else
            Fread(h, size[i], part[i]);
    state_turn();
    Fclose(h);
}

/* ---- windows ---- */

static void slider(WINDOW *w)
{
    WORD lines, seen;

    if (w->win < 0)
        return;
    lines = (count_of(w) + across(w) - 1) / across(w);
    seen = max((w->work.g_h - EDGE) / CELL_H, 1);
    w->top = max(min(w->top, lines - seen), 0);
    wind_set(w->win, 16 /* WF_VSLSIZE */, (lines > seen) ? (WORD)(1000L * seen / lines) : 1000, 0, 0, 0);
    wind_set(w->win, 9 /* WF_VSLIDE */, (lines > seen) ? (WORD)(1000L * w->top / (lines - seen)) : 0, 0, 0, 0);
}

static void scroll(WINDOW *w, WORD to)
{
    WORD was = w->top;

    w->top = to;
    slider(w);
    if (w->top != was)
        draw(w, -1, NULL);
}

/* from thousandths of the screen to points, and back */
static void to_screen(const GRECT *from, GRECT *to)
{
    to->g_x = desk.g_x + (WORD)((long)from->g_x * desk.g_w / 1000);
    to->g_y = desk.g_y + (WORD)((long)from->g_y * desk.g_h / 1000);
    /* not a pixel less: that could be one column of icons */
    to->g_w = (WORD)(((long)from->g_w * desk.g_w + 999) / 1000);
    to->g_h = (WORD)(((long)from->g_h * desk.g_h + 999) / 1000);
}

static void remember(WINDOW *w)
{
    GRECT r;

    if (w->win < 0)
        return;
    wind_get(w->win, WF_CURRXYWH, &r);
    w->last.g_x = (WORD)(1000L * (r.g_x - desk.g_x) / desk.g_w);
    w->last.g_y = (WORD)(1000L * (r.g_y - desk.g_y) / desk.g_h);
    w->last.g_w = (WORD)(1000L * r.g_w / desk.g_w);
    w->last.g_h = (WORD)(1000L * r.g_h / desk.g_h);
}

static void close_one(WINDOW *w)
{
    if (w->win < 0)
        return;
    remember(w);
    wind_close(w->win);
    wind_delete(w->win);
    w->win = -1;
}

#ifdef MAC
/* the group's icon in the dock, or the dock's in the menu bar */
static WORD in_dock(const WINDOW *w, GRECT *r)
{
    WORD i;

    for (i = 0; (i < ngroups) && compare(group[i], w->name); i++)
        ;

    return dock_there() && dock_spot(i, r);
}

/* into its icon */
static void put_away(WINDOW *w)
{
    GRECT r;
    WORD i;

    if ((w->win >= 0) && in_dock(w, &r))
    {
        dock_suck(w->win, 0, &r);
        for (i = 0; (i < ngroups) && compare(group[i], w->name); i++)
            ;
        dock_wave(i, 1);
    }
    close_one(w);
}
#else
#define put_away(w) close_one(w)
#endif

static WINDOW *window_of(const char *name)
{
    WINDOW *w, *unused = NULL;

    for (w = wins; w < wins + GROUPS + 2; w++)
    {
        if (w->name[0] && !compare(w->name, name))
            return w;
        if (!w->name[0] && !unused)
            unused = w;
    }
    if (unused)
    {
        memset(unused, 0, sizeof(*unused));
        unused->win = unused->sel = -1;
        strcpy(unused->name, name);
    }

    return unused;
}

/* as solid as the desktop's, on SpriNTtoMac a little less */
static void glass(WINDOW *w)
{
    WORD solid = here ? space_call(WSO_SETTING, (AIS_DESK << 8) | 0xff, NULL, NULL) : 0;

#ifdef MAC
    solid = (solid & 0x100) | CLEARER(solid & 0xff);
#endif
    if (solid & 0x100)
        wind_set(w->win, 0x5753 /* WF_GLASS */, solid & 0xff, 5 /* blurred; what there is most of */, 0, 0);
}

static void show_menu(WORD on);
#ifdef MAC
static WORD quiet;                      /* many at once: they are simply there */
#endif

static void open_group(WINDOW *w)
{
    GRECT r, all;
    WORD n, cols, lines, i;

    if (!w)
        return;
    w->open[me >> 3] |= SPACE_BIT;
    if (w->win >= 0)
    {
        wind_set(w->win, WF_TOP, w->win, 0, 0, 0);
        return;
    }
    n = max(count_of(w), 1);
    cols = max(min(min(max(n, 3), 4), (desk.g_w - 4 * bw) / CELL_W), 1);
    lines = (n + cols - 1) / cols;
    r = desk;
    r.g_w = cols * CELL_W + 2 * EDGE;
    r.g_h = lines * CELL_H + 2 * EDGE;
    wind_calc(0, KIND, &r, &all);
    all.g_h = min(all.g_h, desk.g_h);
    if (w->last.g_w)
        to_screen(&w->last, &all);
    else
    {
        for (i = n = 0; i < GROUPS + 2; i++)       /* not all in the same place */
            if (wins[i].win >= 0)
                n++;
        all.g_x = desk.g_x + min(bw + n * 3 * bw, max(desk.g_w - all.g_w - 4, 0));
        all.g_y = desk.g_y + min(4 + n * bh, max(desk.g_h - all.g_h, 0));
#ifdef MAC
        if ((dock_window() >= 0) && in_dock(w, &r))     /* beside its icon */
        {
            all.g_x = (r.g_x > desk.g_x + desk.g_w / 2) ? r.g_x - 40 - all.g_w - n * 2 * bw : r.g_x + r.g_w + 40 + n * 2 * bw;
            all.g_x = max(min(all.g_x, desk.g_x + desk.g_w - all.g_w), desk.g_x);
            all.g_y = max(min(r.g_y - 2 * bh, desk.g_y + desk.g_h - all.g_h), desk.g_y);
        }
#endif
    }
    w->win = wind_create(KIND, &desk);
    if (w->win < 0)
    {
        form_alert(1, "[1][There are no more windows.][ OK ]");
        return;
    }
#ifdef MAC
    wind_set(w->win, 0x5755 /* WF_TAB */, 16, 0, 0, 0);         /* also over an ST's screen */
#endif
    show_menu(1);
    wind_name(w->win, w->name);
    glass(w);
    w->sel = -1;
    w->top = 0;
    icons_open();
    wind_open(w->win, &all);
#ifdef MAC
    if (!quiet && in_dock(w, &r))
        dock_suck(w->win, 1, &r);
#endif
    wind_get(w->win, WF_WORKXYWH, &w->work);
    build(w);                           /* its icons are in memory now */
    icons_close();
    slider(w);
    rings(w, -2);
}

/* ---- the menu bar, where there is no desktop ---- */

enum { M_ABOUT = 12, M_START = 21, M_ADD, M_PROP, M_DELETE, M_L1, M_NEW, M_DESKTOP, M_L2, M_QUIT, M_WBOX, M_CASCADE, M_TILE, M_CLOSE, M_BACK, M_ALL };

static OBJECT bar[M_ALL];

static void make_bar(void)
{
    static const char *const file[] = { "  Open", "  Add program...", "  Properties...", "  Remove from desktop ", "----------------------",
        "  New workspace...", "  Desktop", "----------------------", "  Shut down" };
    static const char *const window[] = { "  Cascade", "  Tile", "  Close all", "  Background..." };
    WORD i, h = desk.g_y;                       /* the height of the menu bar, and the line */

    obj(bar, 0, -1, G_IBOX, 0, 0L, 0, 0, desk.g_w, desk.g_y + desk.g_h);
    obj(bar, 1, 0, G_BOX, 0, 0x00001100L, 0, 0, desk.g_w, h - 1);
    obj(bar, 2, 1, G_IBOX, 0, 0L, 2 * cw, 0, 20 * cw, h);
    obj(bar, 3, 2, G_TITLE, 0, (long)" Apps ", 0, 0, 6 * cw, h);
    obj(bar, 4, 2, G_TITLE, 0, (long)" File ", 6 * cw, 0, 6 * cw, h);
    obj(bar, 5, 2, G_TITLE, 0, (long)" Window ", 12 * cw, 0, 8 * cw, h);
    obj(bar, 6, 0, G_IBOX, 0, 0L, 0, h, desk.g_w, desk.g_h);
    obj(bar, 11, 6, G_BOX, 0, 0x00ff1100L, 2 * cw, 0, 22 * cw, 8 * ch);
    obj(bar, M_ABOUT, 11, G_STRING, 0, (long)"  About Apps...", 0, 0, 22 * cw, ch);
    obj(bar, 13, 11, G_STRING, 0, (long)"----------------------", 0, ch, 22 * cw, ch);
    bar[13].ob_state = DISABLED;
    for (i = 0; i < 6; i++)
        obj(bar, 14 + i, 11, G_STRING, 0, (long)"  ", 0, (2 + i) * ch, 22 * cw, ch);
    obj(bar, 20, 6, G_BOX, 0, 0x00ff1100L, 8 * cw, 0, 22 * cw, 9 * ch);
    for (i = 0; i < 9; i++)
        obj(bar, M_START + i, 20, G_STRING, 0, (long)file[i], 0, i * ch, 22 * cw, ch);
    bar[M_L1].ob_state = bar[M_L2].ob_state = DISABLED;
    if (!here)
        bar[M_NEW].ob_state = DISABLED;
    if (has_desk)
        bar[M_DELETE].ob_state = bar[M_DESKTOP].ob_state = DISABLED;
    obj(bar, M_WBOX, 6, G_BOX, 0, 0x00ff1100L, 14 * cw, 0, 16 * cw, 4 * ch);
    for (i = 0; i < 4; i++)
        obj(bar, M_CASCADE + i, M_WBOX, G_STRING, 0, (long)window[i], 0, i * ch, 16 * cw, ch);
    bar[M_BACK].ob_flags = LASTOB;
}

static void show_menu(WORD on)
{
    if (on == me_menu)
        return;
    if (on)
        make_bar();
    menu_bar(bar, on);
    me_menu = on;
}

/* ---- from one workspace to another ---- */

static void look_around(void)
{
    WORD vdi;

    graf_handle(&cw, &ch, &bw, &bh);
    wind_get(0, WF_WORKXYWH, &desk);
    vdi = v_open();
    planes = v_planes(vdi);
    v_close(vdi);
}

#ifdef MAC
/* below the groups: all workspaces in a panel, and the two meters, and Dasher */
#define EXTRAS  4
static const char *const extra_name[EXTRAS] = { "Workspaces", "Pulse", "GPU Pulse", "Dasher" };
static const char *const extra_file[EXTRAS] = { "GROUPS\\WORKSPAC", "PULSE", "GPUPULSE", "DASHER" };
static WORD groups_there;               /* in the dock, before these */

static const char *extra_svg(WORD n)
{
    static char *text[EXTRAS];
    char path[40];
    long len;
    WORD h;

    if (text[n])
        return text[n];
    strcpy(path, "C:\\ICONS\\");
    path[0] = inf_name[0];
    strcat(path, extra_file[n]);
    strcat(path, ".SVG");
    h = (WORD)Fopen(path, 0);
    if (h < 0)
        return NULL;
    len = Fseek(0L, h, 2);
    Fseek(0L, h, 0);
    text[n] = ((len > 0) && (len < 30000L)) ? Malloc(len + 1) : NULL;
    if (text[n])
        text[n][Fread(h, len, text[n]) == len ? len : 0] = '\0';
    Fclose(h);

    return text[n];
}

/* a meter is started, or ended if it is there */
static void extra(WORD n, WORD i)
{
    static const char *const app[EXTRAS] = { "", "PULSE   ", "GPUPULSE", "" };
    GRECT r;
    WORD id, msg[8];
    char path[40];

    if (n == 0)
    {
        if (dock_spot(i, &r))
            space_call(WSO_VIEW, 0, (char *)&r, NULL);
        return;
    }
    aes_ain[0] = (void *)app[n];
    id = (n == 3) ? -1 : aes(13, 0, 1, 1);      /* appl_find(); Dasher itself goes to where it is already */
    if (id >= 0)
    {
        memset(msg, 0, sizeof(msg));
        msg[0] = 50;                    /* AP_TERM */
        msg[1] = ap_id;
        msg[5] = 50;
        aes_in[0] = id;
        aes_in[1] = 16;
        aes_ain[0] = msg;
        aes(12, 2, 1, 1);
        return;
    }
    strcpy(path, "C:\\");
    path[0] = inf_name[0];
    if (n == 3)
        strcat(path, "APPS\\DASHER\\");
    strcat(path, extra_file[n]);
    strcat(path, ".APP");
    shel_write(1, 1, 1, path, "");
}

/* the groups in the dock, where windows are layers; a desktop then does without them */
static void dock_groups(void)
{
    static DOCKED list[GROUPS + 1 + EXTRAS];
    WORD i, k, was = dock_there(), solid, msg[8];

    icons_open();
    for (i = 0; i < ngroups + (recent[0].kind != 0); i++)
    {
        const char *name = (i < ngroups) ? group[i] : recent_name;
        const ICON *icon = group_icon(name);

        list[i].name = name;
        list[i].svg = NULL;
        for (k = 0; icon && (k < svgs); k++)
            if (svg_pair[2 * k] == (long)icon->data)
                list[i].svg = (const char *)svg_pair[2 * k + 1];
    }
    icons_close();
    groups_there = i;
    for (k = 0; (k < EXTRAS) && (i < DOCK_MOST); k++)
    {
        list[i].name = extra_name[k];
        list[i].svg = extra_svg(k);
        if (list[i].svg)
            i++;
    }
    solid = space_call(WSO_SETTING, (AIS_DESK << 8) | 0xff, NULL, NULL);
    ws_call(WSO_LAUNCHER, dock_show(list, i, DOCK_SOLID((solid & 0x100) ? solid & 0xff : 70)) ? 5 : 6);
    if (has_desk && (was != dock_there()))
    {
        aes_ain[0] = "EMUDESK ";
        i = aes(13, 0, 1, 1);           /* appl_find() */
        if (i < 0)
            return;
        memset(msg, 0, sizeof(msg));
        msg[0] = MS_DOCK;
        msg[1] = ap_id;
        msg[3] = dock_there();
        aes_in[0] = i;
        aes_in[1] = 16;
        aes_ain[0] = msg;
        aes(12, 2, 1, 1);
    }
}
#endif

/* our windows and menu, as they shall be here */
static void show_all(void)
{
    WORD i;

    look_around();
    read_inf();
    place_groups();
#ifdef MAC
    if (here)
        dock_groups();
    quiet = 1;
    if (has_desk && dock_there())
        for (i = 0; i < GROUPS + 2; i++)
            if (wins[i].name[0] && (wins[i].open[me >> 3] & SPACE_BIT))
                open_group(&wins[i]);
#endif
    if (!has_desk)
    {
        show_menu(1);
        if (here)
            space_call(WSO_LAUNCHER, 2, NULL, NULL);    /* it is there without programs, too */
        back_set(1);
        back_draw(NULL);
        for (i = 0; i < GROUPS + 2; i++)
            if (wins[i].name[0] && (wins[i].open[me >> 3] & SPACE_BIT))
                open_group(&wins[i]);
    }
#ifdef MAC
    quiet = 0;
#endif
}

static void hide_all(void)
{
    WORD i;

    for (i = GROUPS; i >= 0; i--)
        close_one(&wins[i]);
#ifdef MAC
    dock_hide();
#endif
    if (!has_desk)
        back_set(0);
    show_menu(0);
}

/* a window or a menu cannot come along */
static void go_to(WORD n)
{
    if (!here || (n < 1) || (n == me))
        return;
    hide_all();
    if (ws_call(WSO_MOVE, n))
        me = n;
}

/* where there is a desktop we are only there for a window */
static void home(void)
{
    WORD i;

    for (i = 0; i < GROUPS + 2; i++)
        if (wins[i].win >= 0)
            return;
    if (has_desk)
    {
        show_menu(0);
        if (!dock_there())
            go_to(1);
    }
}

/* the list of programs or documents is another one */
static void changed(void)
{
    WORD i;

    read_inf();
    place_groups();
#ifdef MAC
    if (dock_there())
        dock_groups();
#endif
    back_sel = -1;
    icons_open();
    for (i = 0; i < GROUPS + 2; i++)
    {
        WINDOW *w = &wins[i];

        if (!w->name[0])
            continue;
        if (!count_of(w))
        {
            close_one(w);
            w->name[0] = '\0';
            continue;
        }
        w->sel = -1;
        slider(w);
        draw(w, -1, NULL);
    }
    icons_close();
    if (!has_desk)
    {
        back_build();
        back_draw(NULL);
    }
    state_file(1);
}

/* MShell without a frame or a menu bar; mode: as for WSO_OPEN, a new workspace, or -1: here.  Returns its number, or 0 */
static WORD console(WORD mode, WORD which)
{
    static char cmd[80], tail[16];
    PROGRAM *g = by_file("MSHELL.PRG");

    if (!g)                             /* no window has been open yet */
    {
        read_inf();
        g = by_file("MSHELL.PRG");
    }
    if (!g)
    {
        form_alert(1, "[1][MSHELL.PRG is not installed.][ OK ]");
        return -1;
    }
    copy(cmd, g->path, sizeof(cmd) - 1);
    if (which >= SHELL1 + 2)            /* these are in a package of their own */
    {
        static const char *const files[] = { "VSH.TTP", "CPM.TTP", "DOS.TTP" };
        WORD i, has;

        for (i = strlen(cmd); (i > 0) && (cmd[i-1] != '\\'); i--)
            ;
        strcpy(cmd + i, files[which - SHELL1 - 2]);
        i = (WORD)Fopen(cmd, 0);
        has = (i >= 0);
        if (has)
            Fclose(i);
        copy(cmd, g->path, sizeof(cmd) - 1);
        if (!has)
        {
            form_alert(1, "[1][This shell is not installed. It|is in the package MShell.][ OK ]");
            return -1;
        }
    }
    strcpy(tail + 1, shell_tail[which - SHELL1]);
    tail[0] = strlen(tail + 1);
    if (mode < 0)
        return shel_write(1, 1, 100, cmd, tail) > 0 ? me : 0;

    return space_call(WSO_OPEN, mode, cmd, tail);
}

/* Four of them, like one screen that is twice as wide and as high, or a row of two: on an STE it slides
 * from one to the other */
static void four_workspaces(void)
{
#ifndef MAC
    static const char *const mouse[] = { "The mouse goes from one to the next" };
#endif
    static const char *const line[2] = { "Above:", "Below:" };
    static const char *const names[] = { "", "", "Two screens", "Three screens", "Four screens" };
    WORD many = 0;
    WORD i, n, ok, first = 0;
    WORD parts[4] = { 0, 0, 0, 0 };
#ifndef MAC
    static WORD asked;
    WORD box;
#endif

    dia_begin("Several screens", dia_wide(), QUARTERS / 2 + 4);
    what_first = 0;
    for (i = 0; i < QUARTERS; i++)
    {
        if (!(i & 1))
            dia_line(line[i / 2]);
        what_pick(9 + (i & 1) * 15, 13);        /* as they lie: 1 and 2, below them 3 and 4 */
    }
#ifndef MAC
    dia_line(NULL);
    box = dia_choice(mouse, 1, 2, (asked && (space_call(WSO_PUSH, 0xff, NULL, NULL) == 0x100)) ? -1 : 0);
    dia[box + 1].ob_flags &= ~RBUTTON;
#endif
    dia_line(NULL);
    dia_y += dia_step / 2;
    ok = dia_button("OK", dia_wide() - 23, 9, DEFAULT);
    dia_button("Cancel", dia_wide() - 11, 9, 0);
    if (dia_do(0) != ok)
        return;
#ifndef MAC
    space_call(WSO_PUSH, (dia[box + 1].ob_state & SELECTED) != 0, NULL, NULL);
    asked = 1;
#endif
    /* a block of its own on the map: one workspace of two or four screens */
    for (i = 0; i < QUARTERS; i++)
    {
        if (what[i] == W_NONE)
            continue;
        n = (what[i] >= SHELL1) ? console(0, what[i]) : space_call(WSO_OPEN, 0, (what[i] == W_APPS) ? "" : NULL, "");
        if (n <= 0)
        {
            if (!n)
                no_room();
            break;
        }
        parts[many++] = n;
        if (!first)
            first = n;
        if (what[i] == W_APPS)          /* we are there, and it stays */
        {
            go_to(n);
            has_desk = 0;
            show_all();
        }
    }
    if (many > 1)
        space_call(WSO_GROUP, 0, names[many], (char *)parts);    /* one line in the menu, with all their programs */
    if (first)
        space_call(WSO_SHOW, first, NULL, NULL);
}

static void new_workspace(void)
{
    static char name[16];
    static WORD one = W_APPS;           /* what was chosen last time */
    WORD f, i, ok, all, n, with_what, mode;

    if (!here)
        return;
    look_around();
    screens_find();
    the_size = the_depth = -1;
    dia_begin("New workspace", dia_wide(), on_mac ? 7 : 6);
    dia_line("Name:");
    f = dia_field(name, 10, 15);
    dia_screen();
    dia_layers(0);
    dia_line("With:");
    what_first = 0;
    i = what[0];
    what[0] = one;
    what_pick(10, 13);
    dia_line(NULL);
    dia_y += dia_step / 2;
    ok = dia_button("OK", dia_wide() - 23, 9, DEFAULT);
    dia_button("Cancel", dia_wide() - 11, 9, 0);
    all = dia_button("Several...", 2, 12, 0);
    n = dia_do(f);
    with_what = what[0];
    what[0] = i;
    if (n == all)
        four_workspaces();
    if (n != ok)
        return;
    one = with_what;
    clean(name, 0);
    mode = ((the_size < 0) ? 0 : WSO_MODE | screen_mode(the_size, the_depth)) | (layers_other() ? WSO_OTHER : 0);
    n = (with_what >= SHELL1) ? console(mode, with_what) : space_call(WSO_OPEN, mode, (with_what == W_APPS) ? "" : NULL, "");
    if (n <= 0)
    {
        if (!n)
            no_room();
        return;
    }
    if (name[0])                        /* else the AES calls it "Workspace n" */
        space_call(WSO_NAME, n, name, NULL);
    name[0] = '\0';
    if (with_what == W_APPS)
    {
        go_to(n);
        has_desk = 0;
        show_all();
    }
}

/* ---- recent documents: the AES has them, from all programs ---- */

static void leaf_of(const char *path, char *to, WORD most, WORD ext)
{
    const char *p, *q;

    for (p = q = path; *p && (*p != '@'); p++)
        if ((*p == '\\') || (*p == ':'))
            q = p + 1;
    while (*q && (*q != '@') && (most-- > 0) && (ext || (*q != '.')))
        *to++ = *q++;
    *to = '\0';
}

static void read_recent(void)
{
    WORD i;

    for (i = 0; i < DOCS; i++)
    {
        PLACE *p = &recent[i];

        memset(p, 0, sizeof(*p));
        if (space_call(WSO_DOCUMENT, i + 1, p->path, p->app) <= 0)
            break;
        p->kind = 'D';
        leaf_of(p->path, p->name, LEN, 1);
    }
}

/* the machine has just been started: tell it what there was */
static void give_recent(void)
{
    WORD i;

    for (i = DOCS - 1; i >= 0; i--)
        if (recent[i].kind)
            space_call(WSO_DOCUMENT, 0, recent[i].path, recent[i].app);
}

static void open_document(const PLACE *p)
{
    PROGRAM *g = by_file(p->app);
    WORD i;

    if (!g)                             /* then who is installed for such files */
    {
        const char *e = p->path + strlen(p->path);

        while ((e > p->path) && (*e != '.'))
            e--;
        for (i = 0; (i < nprogs) && !g; i++)
        {
            char ext[8];

            copy(ext, prog[i].data, 7);
            if (ext[0] && !compare(ext + 1, e))
                g = &prog[i];
        }
    }
    if (!g)
    {
        form_alert(1, "[1][No program is installed that|could open this document.][ OK ]");
        return;
    }
    if (start(g, p->path))
        space_call(WSO_DOCUMENT, 0, p->path, p->app);
}

/* ---- what happens ---- */

static WINDOW *which(WORD win)
{
    WORD i;

    for (i = 0; i < GROUPS + 2; i++)
        if ((wins[i].win >= 0) && (wins[i].win == win))
            return &wins[i];

    return NULL;
}

static WINDOW *on_top(void)
{
    GRECT r;

    wind_get(0, WF_TOP, &r);

    return which(r.g_x);
}

static WORD wind_find(WORD x, WORD y)
{
    aes_in[0] = x;
    aes_in[1] = y;

    return aes(106, 2, 1, 0);
}

static void open_place(const PLACE *p)
{
    PROGRAM *g;

    if (p->kind == 'G')
        open_group(window_of(p->name));
    else if (p->kind == 'D')
        open_document(p);
    else if ((g = by_path(p->path)) != NULL)
        start(g, NULL);
    else
        form_alert(1, "[1][This program is not installed|any more.][ OK ]");
}

/* in a window: a double click, or Return */
static void open_item(WINDOW *w, WORD n)
{
    if (n < 0)
        return;
    build(w);
    if (n >= items)
        return;
    if (item[n])
        start(item[n], NULL);
    else if (kind_of(w) == 'G')
        open_group(window_of(group_name(n)));
    else
        open_document(&recent[n]);
}

/* an outline that follows the mouse as long as the button is down: 0: it has not moved */
#ifdef MAC
static const char *svg_text(const OBJECT *icon)
{
    WORD k;

    for (k = 0; k < svgs; k++)
        if (svg_pair[2 * k] == (long)icon->ob_spec.icon->ib_pdata)
            return (const char *)svg_pair[2 * k + 1];

    return NULL;
}
#endif

/* x, y: of its cell; icon: in its tree, its name follows it.  With layers one sees the icon itself move */
static WORD drag(WORD x, WORD y, WORD *nx, WORD *ny, const OBJECT *icon)
{
    GRECT all = desk;
    WORD ok;

#ifdef MAC
    const char *svg = svg_text(icon);

    if (here && (space_call(WSO_LAYERS, 2, NULL, NULL) & 1) && svg && dock_ghost(0, x + (CELL_W - 32) / 2, y + 1, 32, 32, svg))
    {
        MRETS m;
        WORD x0, y0;

        dock_ghost(0, x + (CELL_W - icon[1].ob_width) / 2, y + 35, icon[1].ob_width, icon[1].ob_height, NULL);
        wind_update(BEG_UPDATE);
        graf_mkstate(&m);
        x0 = m.x;
        y0 = m.y;
        do
        {
            graf_mkstate(&m);
            *nx = max(min(x + m.x - x0, desk.g_x + desk.g_w - CELL_W), desk.g_x);
            *ny = max(min(y + m.y - y0, desk.g_y + desk.g_h - CELL_H), desk.g_y);
            dock_ghost(1, *nx - x, *ny - y, 0, 0, NULL);
            evnt_timer(10);
        }
        while (m.buttons & 1);
        dock_ghost(2, 0, 0, 0, 0, NULL);
        wind_update(END_UPDATE);

        return (*nx < x - 3) || (*nx > x + 3) || (*ny < y - 3) || (*ny > y + 3);
    }
#endif
    wind_update(BEG_UPDATE);
    aes_in[0] = CELL_W;
    aes_in[1] = CELL_H;
    aes_in[2] = x;
    aes_in[3] = y;
    aes_in[4] = all.g_x;
    aes_in[5] = all.g_y;
    aes_in[6] = all.g_w;
    aes_in[7] = all.g_h;
    ok = aes(71, 8, 3, 0);              /* graf_dragbox */
    *nx = aes_out[1];
    *ny = aes_out[2];
    wind_update(END_UPDATE);

    return ok && ((*nx < x - 3) || (*nx > x + 3) || (*ny < y - 3) || (*ny > y + 3));
}

/* something new on the desktop; if the workspace has a desktop, that gets it */
static void put_down(const PROGRAM *g, const PLACE *doc, WORD x, WORD y)
{
    static PLACE one;
    WORD i;

    memset(&one, 0, sizeof(one));
    if (g)
    {
        one.kind = 'P';
        strcpy(one.name, g->name);
        copy(one.path, g->path, 127);
    }
    else
        one = *doc;
    one.x = (WORD)(1000L * (x - desk.g_x) / desk.g_w);
    one.y = (WORD)(1000L * (y - desk.g_y) / desk.g_h);
    if (has_desk)
    {
        WORD msg[8];

        aes_ain[0] = "EMUDESK ";
        i = aes(13, 0, 1, 1);           /* appl_find() */
        if (i < 0)
            return;
        memset(msg, 0, sizeof(msg));
        msg[0] = MS_SHORTCUT;
        msg[1] = ap_id;
#ifdef __SPRINT64__
        TURN(&one, 6);
#endif
        msg[3] = (WORD)(SHARED(one) >> 16);
        msg[4] = (WORD)SHARED(one);
        msg[5] = x;
        msg[6] = y;
        aes_in[0] = i;
        aes_in[1] = 16;
        aes_ain[0] = msg;
        aes(12, 2, 1, 1);
        return;
    }
    for (i = 0; (i < PLACES) && place[i].kind; i++)
        ;
    if (i == PLACES)
    {
        form_alert(1, "[1][There is no more room|on the desktop.][ OK ]");
        return;
    }
    place[i] = one;
    back_build();
    back_draw(&place[i]);
#ifdef MAC
    if (on_back(i))
    {
        place_at(&place[i], &x, &y);
        dock_ghost(3, desk.g_x + x + (CELL_W - 32) / 2, desk.g_y + y + 1, 32, 32, svg_text(&back_root[2 * i + 1]));
    }
#endif
    state_file(1);
}

static WORD held(void)
{
    MRETS m;

    graf_mkstate(&m);

    return m.buttons & 1;
}

static void clicked(WINDOW *w, WORD x, WORD y, WORD clicks)
{
    static PROGRAM g;
    WINDOW *to;
    MRETS m;
    WORD o, nx, ny;

    build(w);
    nx = x - w->work.g_x - EDGE;
    ny = y - w->work.g_y - EDGE;
    o = nx / CELL_W;
    o = ((nx >= 0) && (ny >= 0) && (o < across(w))) ? o + (ny / CELL_H + w->top) * across(w) : -1;
    if (o >= items)
        o = -1;
    /* only the icon and its name: what is between them is free */
    nx = nx % CELL_W - CELL_W / 2;
    ny %= CELL_H;
    if ((ny < ICON_H) ? ((nx < -20) || (nx > 20)) : ((nx < -31) || (nx > 31) || (ny >= CELL_H - 2)))
        o = -1;
    select_one(w, o);
    if (o < 0)
        return;
    rings(w, o);
    if (clicks > 1)
    {
        open_item(w, o);
        select_one(w, -1);
        return;
    }
    if (!held())
        return;
    build(w);
    if (!drag(w->work.g_x + cell_root[2 * o + 1].ob_x - (CELL_W - 32) / 2, w->work.g_y + cell_root[2 * o + 1].ob_y, &nx, &ny, &cell_root[2 * o + 1]))
        return;
    graf_mkstate(&m);
    o = wind_find(m.x, m.y);
    build(w);
    if ((o == 0) && (kind_of(w) == 'G'))
    {
        static PLACE one;

        one.kind = 'G';
        strcpy(one.name, group_name(w->sel));
        put_down(NULL, &one, nx, ny);
    }
    else if (o == 0)
        put_down(item[w->sel], &recent[w->sel], nx, ny);
    else if (((to = which(o)) != NULL) && (to != w) && item[w->sel] && !kind_of(to))
    {
        g = *item[w->sel];              /* a program goes to another group */
        strcpy(g.group, to->name);
        if (save(g.line, &g))
        {
            tell_desktops(&g, 0);
            changed();
        }
    }
}

static void back_clicked(WORD x, WORD y, WORD clicks)
{
    PLACE *p;
    WORD o, nx, ny, px, py;

    for (o = PLACES - 1; o >= 0; o--)
    {
        place_at(&place[o], &px, &py);
        if (on_back(o) && (x - desk.g_x >= px + 8) && (x - desk.g_x < px + CELL_W - 8) && (y - desk.g_y >= py) && (y - desk.g_y < py + CELL_H))
            break;
    }
    back_select(o);
    if (o < 0)
        return;
    p = &place[o];
    if (clicks > 1)
    {
        open_place(p);
        back_select(-1);
        return;
    }
    place_at(p, &px, &py);
    if (!held() || !drag(desk.g_x + px, desk.g_y + py, &nx, &ny, &back_root[2 * o + 1]))
        return;
    p->x = (WORD)(1000L * (nx - desk.g_x) / desk.g_w);
    p->y = (WORD)(1000L * (ny - desk.g_y) / desk.g_h);
    back_build();
    back_draw(NULL);
#ifdef MAC
    place_at(p, &px, &py);
    dock_ghost(3, desk.g_x + px + (CELL_W - 32) / 2, desk.g_y + py + 1, 32, 32, svg_text(&back_root[2 * o + 1]));
#endif
    state_file(1);
}

static void remove_place(void)
{
    if ((back_sel < 0) || (place[back_sel].kind == 'G'))
        return;
    place[back_sel].kind = 0;
    back_sel = -1;
    back_build();
    back_draw(NULL);
    state_file(1);
}

static void tile(WORD how)
{
    WORD i, n = 0, k = 0, cols, lines;
    GRECT r;

    for (i = 0; i < GROUPS + 2; i++)
        if (wins[i].win >= 0)
            n++;
    if (!n)
        return;
    for (cols = 1; cols * cols < n; cols++)
        ;
    lines = (n + cols - 1) / cols;
    for (i = 0; i < GROUPS + 2; i++)
    {
        WINDOW *w = &wins[i];

        if (w->win < 0)
            continue;
        if (how == M_TILE)
        {
            r.g_w = desk.g_w / cols;
            r.g_h = (desk.g_h - CELL_H) / lines;        /* the lowest icons stay to be seen */
            r.g_x = desk.g_x + (k % cols) * r.g_w;
            r.g_y = desk.g_y + (k / cols) * r.g_h;
        }
        else
        {
            wind_get(w->win, WF_CURRXYWH, &r);
            r.g_x = desk.g_x + bw + k * 3 * bw;
            r.g_y = desk.g_y + 4 + k * bh;
            wind_set(w->win, WF_TOP, w->win, 0, 0, 0);
        }
        k++;
        wind_set(w->win, WF_CURRXYWH, r.g_x, r.g_y, r.g_w, r.g_h);
        wind_get(w->win, WF_WORKXYWH, &w->work);
        slider(w);
        draw(w, -1, NULL);
    }
}

static void background(void)
{
    WORD i, y, ok, colours = min(1 << min(planes, 4), 16);

    dia_begin("Background of the Apps windows", 39, (colours > 8) ? 7 : 6);
    fill_now = fill_get();
    dia_line("Preset:");
    preset_obj = pick_box(11, 16);
    npick = 0;                          /* (those of a screen have npick) */
    dia[preset_obj + 1].ob_spec.string = (char *)preset_name();
    dia_line("Fill:");
    fill_obj = ndia;
    for (i = 0; i < FILLS; i++)
        obj(dia, ndia++, 0, G_BOX, TOUCHEXIT, 0x00011101L | (i << 4), (11 + 3 * i) * cw, dia_y - (dia_h - ch) / 2, 3 * cw - 4, dia_h);
    dia_y += dia_step;                  /* fills, colours and the sample are one after the other: the labels come later */
    y = dia_y;
    for (i = 0; i < colours; i++)
    {
        if (i == 8)
            dia_y += dia_step;
        obj(dia, ndia++, 0, G_BOX, TOUCHEXIT, 0x00011170L | i, (11 + 3 * (i & 7)) * cw, dia_y - (dia_h - ch) / 2, 3 * cw - 4, dia_h);
    }
    dia_y += dia_step;
    obj(dia, ndia++, 0, G_BOX, 0, 0x00011100L | fill_now, 11 * cw, dia_y - (dia_h - ch) / 2, 24 * cw - 4, dia_h);
    obj(dia, ndia++, 0, G_STRING, 0, (long)"Colour:", 2 * cw, y, 7 * cw, ch);
    obj(dia, ndia++, 0, G_STRING, 0, (long)"Sample:", 2 * cw, dia_y, 7 * cw, ch);
    dia_line(NULL);
    dia_y += ch / 2;                    /* the sample is not to touch the buttons */
    dia[0].ob_height += ch / 2;
    ok = dia_button("OK", 16, 9, DEFAULT);
    dia_button("Cancel", 27, 9, 0);
    if (dia_do(0) != ok)
        return;
    fill_set(fill_now);
    state_file(1);
    for (i = 0; i < GROUPS + 2; i++)
        draw(&wins[i], -1, NULL);
}

/* the program that is selected, or NULL */
static PROGRAM *selected(void)
{
    WINDOW *w = on_top();

    if (w && (w->sel >= 0))
    {
        build(w);
        return (w->sel < items) ? item[w->sel] : NULL;
    }
    if ((back_sel >= 0) && (place[back_sel].kind == 'P'))
        return by_path(place[back_sel].path);

    return NULL;
}

static void menu(WORD title, WORD entry)
{
    PROGRAM *g;
    WINDOW *w = on_top();
    WORD i;

    switch (entry)
    {
    case M_ABOUT:
        form_alert(1, "[0][Apps 1.0, for SpriNT|(C) 2026 Francis C Bullen|GNU GPL, version 2 or later][ OK ]");
        break;
    case M_START:
        if (w && (w->sel >= 0))
            open_item(w, w->sel);
        else if (back_sel >= 0)
            open_place(&place[back_sel]);
        break;
    case M_ADD:
        add((w && !kind_of(w)) ? w->name : NULL);
        break;
    case M_PROP:
        g = selected();
        if (g)
            edit(g);
        else
            form_alert(1, "[1][Click on a program first.][ OK ]");
        break;
    case M_DELETE:
        remove_place();
        break;
    case M_NEW:
        new_workspace();
        break;
    case M_DESKTOP:
        desktop();
        break;
    case M_QUIT:
        shel_write(4, 2, 2, NULL, NULL);
        break;
    case M_CASCADE:
    case M_TILE:
        tile(entry);
        break;
    case M_CLOSE:
        for (i = 0; i < GROUPS + 2; i++)
        {
            put_away(&wins[i]);
            wins[i].open[me >> 3] &= ~SPACE_BIT;
        }
        home();
        break;
    case M_BACK:
        background();
        break;
    }
    if (me_menu)
    {
        aes_in[0] = title;              /* menu_tnormal */
        aes_in[1] = 1;
        aes_ain[0] = bar;
        aes(33, 2, 1, 1);
    }
}

static void message(WORD *msg)
{
    GRECT r;
    WINDOW *w = which(msg[3]);
    char name[16];
    WORD seen;

    switch (msg[0])
    {
    case AC_OPEN:                       /* word 6: 1: there is a desktop, word 7: 1: only this group */
        if (here && (msg[5] != me))
            go_to(msg[5]);
        if (!is_app || here)
            has_desk = msg[6];
        name[0] = '\0';
#ifdef MAC
        if (msg[7] == 2)                /* over an ST's screen: only the dock */
        {
            show_all();
            dock_unfold();
            break;
        }
#endif
        if (msg[7])
            space_call(WSO_LAUNCHER, 4, name, NULL);
        show_all();
        if (name[0])
            open_group(window_of(name));
        else
            open_group(window_of(apps_name));
        break;
    case MS_SHOWN:
        if (msg[5] == me)
        {
            if (has_desk != msg[6])
            {
                hide_all();
                has_desk = msg[6];
                show_all();
            }
            break;
        }
#ifdef MAC
        go_to(msg[5]);                  /* the dock is everywhere */
        has_desk = msg[6];
        show_all();
        break;
#endif
        if (msg[6])                     /* it has a desktop: nobody has asked for us */
            break;
        go_to(msg[5]);
        has_desk = 0;
        show_all();
        break;
    case MS_LEAVE:
        if (msg[5] == me)
        {
            go_to(1);
            has_desk = 1;               /* until we know more */
#ifdef MAC
            show_all();                 /* the dock is everywhere */
#endif
        }
        break;
    case MS_RECENT:
        read_recent();
        if (inf)
            changed();
        else
            state_file(1);
        break;
    case 63:                            /* AP_DRAGDROP: no, thank you; else the other one waits */
        {
            char pipe[] = "U:\\PIPE\\DRAGDROP.AA", no = 1;
            long p;

            pipe[17] = msg[7] >> 8;
            pipe[18] = msg[7] & 0xff;
            p = Fopen(pipe, 2);
            if (p >= 0)
            {
                Fwrite((WORD)p, 1L, &no);
                Fclose((WORD)p);
            }
        }
        break;
#ifdef MAC
    case MS_PICTURE:
        if ((msg[5] == me) && !has_desk)
        {
            wall_free();
            back_set(1);
            back_draw(NULL);
        }
        break;
#endif
    case MS_THEME:
        for (seen = 0; seen < GROUPS + 2; seen++)
            if (wins[seen].win >= 0)
            {
                glass(&wins[seen]);
                rings(&wins[seen], -1);
            }
#ifdef MAC
        seen = here ? space_call(WSO_SETTING, (AIS_DESK << 8) | 0xff, NULL, NULL) : 0;
        if (dock_there() && (seen & 0x100))
            dock_glass(DOCK_SOLID(seen & 0xff));
        break;
    case 0x5754:                        /* BAR_CLICK */
        while (held())
            evnt_timer(15);
        dock_fold();
#endif
        break;
    case MS_WORKSPACE:
        if (here && (msg[5] != me))
        {
            go_to(msg[5]);
            has_desk = 1;
        }
        new_workspace();
        break;
    case WM_REDRAW:
        r.g_x = msg[4];
        r.g_y = msg[5];
        r.g_w = msg[6];
        r.g_h = msg[7];
        if (w)
            draw(w, -1, &r);
#ifdef MAC
        else if (msg[3] == dock_window())
            dock_redraw(&r);
#endif
        break;
    case WM_TOPPED:
#ifdef MAC
        if (!w && (msg[3] == dock_window()))
        {
            seen = dock_clicked();
            if (seen < 0)
                break;
            if (seen >= groups_there)
            {
                WORD k, i = seen - groups_there;

                for (k = 0; k < EXTRAS; k++)        /* (one without its picture is not there) */
                    if (extra_svg(k) && (i-- == 0))
                        extra(k, seen);
                break;
            }
            w = window_of((seen < ngroups) ? group[seen] : recent_name);
            if (w && (w->win >= 0) && (on_top() == w))
            {
                put_away(w);
                w->open[me >> 3] &= ~SPACE_BIT;
                home();
            }
            else
            {
                dock_wave(seen, 0);
                open_group(w);
            }
            state_file(1);
            break;
        }
#endif
        if (w)
            wind_set(w->win, WF_TOP, w->win, 0, 0, 0);
        break;
    case WM_CLOSED:
        if (!w)
            break;
        put_away(w);
        w->open[me >> 3] &= ~SPACE_BIT;
        state_file(1);
        home();
        break;
    case 23:                            /* WM_FULLED */
        if (!w)
            break;
        wind_get(w->win, WF_CURRXYWH, &r);
        if ((r.g_w == desk.g_w) && w->last.g_w)
            to_screen(&w->last, &r);
        else
        {
            remember(w);
            r = desk;
        }
        msg[4] = r.g_x;
        msg[5] = r.g_y;
        msg[6] = r.g_w;
        msg[7] = r.g_h;
        /* fall through */
    case 27:                            /* WM_SIZED */
    case WM_MOVED:
        if (!w)
            break;
        wind_set(w->win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
        r = w->work;
        wind_get(w->win, WF_WORKXYWH, &w->work);
        if ((r.g_w != w->work.g_w) || (r.g_h != w->work.g_h))
        {
            slider(w);
            draw(w, -1, NULL);
        }
        else if (window_spec() & 0x7f)  /* a pattern begins at the corner of the screen, not of the window */
            draw(w, -1, NULL);
        break;
    case 24:                            /* WM_ARROWED */
        if (!w)
            break;
        seen = max((w->work.g_h - EDGE) / CELL_H, 1);
        if (msg[4] < 4)
            scroll(w, w->top + ((msg[4] == 0) ? -seen : (msg[4] == 1) ? seen : (msg[4] == 2) ? -1 : 1));
        break;
    case 26:                            /* WM_VSLID */
        if (!w)
            break;
        seen = max((w->work.g_h - EDGE) / CELL_H, 1);
        scroll(w, (WORD)(((long)msg[4] * ((count_of(w) + across(w) - 1) / across(w) - seen) + 500) / 1000));
        break;
    case AC_CLOSE:
        if (!here)                      /* the windows have gone */
        {
            for (seen = 0; seen < GROUPS + 2; seen++)
                wins[seen].win = -1;
        }
        break;
    case AP_TERM:
        over = is_app;
        break;
    case SHUT_COMPLETED:
    case RESCH_COMPLETED:
        over = is_app && msg[3];
        break;
    case MN_SELECTED:
        menu(msg[3], msg[4]);
        break;
    }
}

static void typed(WINDOW *w, WORD key)
{
    WORD scan = (key >> 8) & 0xff, c = low(key & 0xff), n = count_of(w), cols = across(w), to = w->sel, i, seen;

    if (scan == 0x4b)
        to--;
    else if (scan == 0x4d)
        to++;
    else if (scan == 0x48)
        to -= cols;
    else if (scan == 0x50)
        to += cols;
    else if (c == 13)
    {
        open_item(w, w->sel);
        return;
    }
    else if (c == 27)
    {
        put_away(w);
        w->open[me >> 3] &= ~SPACE_BIT;
        home();
        return;
    }
    else if (((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')))
    {
        build(w);
        for (i = 1; i <= n; i++)        /* the next one with that letter */
        {
            to = (w->sel + i) % n;
            if (low(cell_ted[to].te_ptext[0]) == c)
                break;
        }
        if (i > n)
            return;
    }
    else
        return;
    if (!n)
        return;
    to = max(min(to, n - 1), 0);
    seen = max((w->work.g_h - EDGE) / CELL_H, 1);
    if (to / cols < w->top)
        scroll(w, to / cols);
    else if (to / cols >= w->top + seen)
        scroll(w, to / cols - seen + 1);
    select_one(w, to);
}

/* on the desktop */
static void back_typed(WORD key)
{
    WORD scan = (key >> 8) & 0xff, c = key & 0xff, i, k, step = 0;

    if ((scan == 0x4b) || (scan == 0x48))
        step = PLACES - 1;
    else if ((scan == 0x4d) || (scan == 0x50))
        step = 1;
    else if ((c == 13) && (back_sel >= 0))
        open_place(&place[back_sel]);
    else if (scan == 0x53)              /* Delete */
        remove_place();
    for (i = 1, k = max(back_sel, 0); step && (i <= PLACES); i++)
    {
        k = (k + step) % PLACES;
        if (on_back(k))
        {
            back_select(k);
            break;
        }
    }
}

static long boot_drive(void)
{
#ifdef __SPRINT64__
    return acc_low(0x446);
#else
    return *(volatile WORD *)0x446;
#endif
}

void gem_main(void)
{
    WORD msg[8], ev, key, clicks, count, i;
    MRETS m;
    WINDOW *w;

    appl_init();
    me = ws_mine(&count);
    here = me > 0;
    me = max(me, 1);
    root[0] = 'A' + (WORD)Supexec(boot_drive);
    root_env(root);
    in_root(inf_name, "\\EMUDESK.INF");
    state_file(0);
    for (i = 0; i < GROUPS + 2; i++)
    {
        wins[i].win = wins[i].sel = -1;
        {                                   /* only the first workspace is there again */
            WORD k, first = is_app ? wins[i].open[0] & 2 : 0;

            for (k = 0; k < (WORD)sizeof(wins[i].open); k++)
                wins[i].open[k] = 0;
            wins[i].open[0] = first;
        }
    }
#ifdef MAC
    dock_init(inf_name[0]);
#endif
    if (is_app)
    {
        shel_write(9, 1, 0, NULL, NULL);        /* we know AP_TERM */
        graf_mouse(0, NULL);
        has_desk = 0;
    }
    menu_register(ap_id, "  Apps");
    if (here)
    {
        ws_call(WSO_FOLLOW, 1);
        ws_call(WSO_LAUNCHER, 1);
        give_recent();
    }
#ifdef MAC
    show_all();
#else
    if (!has_desk)
        show_all();
#endif

    while (!over)
    {
        for (i = 0; (i <= GROUPS) && (wins[i].win < 0); i++)
            ;
        ev = evnt_multi((me_menu || (i <= GROUPS)) ? MU_MESAG | MU_BUTTON | MU_KEYBD : MU_MESAG, 2, NULL, NULL, msg, 0L, &m, &key, &clicks);
        if (ev & MU_MESAG)
            message(msg);
        w = (ev & (MU_KEYBD | MU_BUTTON)) ? on_top() : NULL;
        if (ev & MU_KEYBD)
        {
            if (w)
                typed(w, key);
            else if (!has_desk)
                back_typed(key);
        }
        if (ev & MU_BUTTON)
        {
            if (!has_desk && (wind_find(m.x, m.y) == 0))
                back_clicked(m.x, m.y, clicks);
            else if (w && (w->win >= 0) && (wind_find(m.x, m.y) == w->win))
                clicked(w, m.x, m.y, clicks);
        }
    }
    hide_all();
    appl_exit();
}

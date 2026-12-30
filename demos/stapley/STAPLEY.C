/* STAPLEY.C - Staple-y shows SpriNT on an ST: his window, and his port for the script
 *
 * TOURST.REX does the tour, with STREX. It uses the AES's own port AES.1 for windows, menus and workspaces, and this one, STAPLEY.1:
 *     SCENE text      he comes on a screen of his own and says it. The answer comes when he is off again. See ACT.H
 *     DETONATE text   the same, but it ends badly
 *     CAPTION text    two lines with a | between them in the window on the desktop
 *     OVER            the tour has ended
 *     LEAVE n         leaves n KB for a program that takes all there is, and holds the rest until it has taken its share
 *     TOUR chapters   starts it, or only these: TOURST.REX has their names
 * All of them say 5 when the user has had enough: Esc, or Stop in the window.
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or (at your option) any later version: see COPYING */
#include <form.h>
#include <gem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strex.h>
#include <tos.h>
#include "FORMS.H"
#include "ACT.H"

static char here[140];                          /* the folder that we are in */
static int touring, enough, bad;
static void start(char *chapters);
static void *asked, *held;

static void show_state(void)
{
    ctl_set_text(&main_go, touring ? "Stop" : "Start");
    if (!touring)
    {
        ctl_set_text(&main_l1, "I am Staple-y. I hold things together.");
        ctl_set_text(&main_l2, "Shall I show you what this machine can do?");
    }
}
static int there(const char *file)
{
    return Fsfirst(file, 0) >= 0;
}
static void run(const char *file, const char *arg)
{
    char tail[128];
    tail[0] = (char)strlen(arg);
    strcpy(tail + 1, arg);
    shel_write(1, 1, 100, file, tail);
}

static void scene(char *text)
{
    int r = act(text, bad);
    if (r < 0)
    {
        app_say("Staple-y needs a colour monitor and 130 KB of memory.");
    }
    enough |= r <= 0;
    strex_answer(asked, enough ? 5 : 0, NULL);
}
static void hold(int leave);
static void idle(FORM *f, CONTROL *c)
{
    if (held)
    {
        if (Malloc(-1L) < 240000L)              /* it has: what comes now may have the rest */
        {
            hold(0);
        }
    }
    else if (!act_letters())
    {
        app_every(0, NULL);
    }
}
static void hold(int leave)
{
    long most;
    if (held)
    {
        Mfree(held);
        held = NULL;
    }
    most = Malloc(-1L) - leave * 1024L;
    if (leave && most > 0)
    {
        held = (void *)Malloc(most);
        app_every(40, idle);
    }
}
static long command(char *cmd, char *arg)
{
    if (!strcmp(cmd, "SCENE") || !strcmp(cmd, "DETONATE"))
    {
        if (enough)
        {
            return 5;
        }
        bad = *cmd == 'D';
        asked = strex_hold();
        if (!asked)
        {
            return strex_fail("He is on the stage already.");
        }
        strex_later(scene, arg);
        return STREX_HELD;
    }
    if (!strcmp(cmd, "CAPTION"))
    {
        char *second = strchr(arg, '|');
        if (second)
        {
            *second++ = 0;
        }
        ctl_set_text(&main_l1, arg);
        ctl_set_text(&main_l2, second ? second : "");
        return enough ? 5 : 0;
    }
    if (!strcmp(cmd, "LEAVE"))
    {
        hold(atoi(arg));
        return 0;
    }
    if (!strcmp(cmd, "OVER"))
    {
        hold(0);
        touring = 0;
        show_state();
        return 0;
    }
    if (!strcmp(cmd, "TOUR"))
    {
        if (touring)
        {
            return strex_fail("It is on already.");
        }
        strex_later(start, arg);
        return 0;
    }
    return STREX_UNKNOWN;
}

/* STREX is in C:\STREX, or in the folder that SpriNT was installed in */
static char *strex(char *name)
{
    static char path[90];
    char *root = getenv("SPRINTDIR");

    sprintf(path, "%.60s\\STREX\\%s", root && *root ? root : "C:", name);
    return path;
}

static void start(char *chapters)
{
    char line[124];
    if (!there(here) || !there(strex("RX.PRG")) || !there(strex("REXXD.PRG")))
    {
        app_say("I would love to, but I need TOURST.REX beside me, and STREX.");
        return;
    }
    touring = 1;
    enough = 0;
    show_state();
    ctl_set_text(&main_l1, "One moment. I am looking for my notes.");
    ctl_set_text(&main_l2, "");
    if (appl_find("REXXD   ") < 0)
    {
        run(strex("REXXD.PRG"), "");
    }
    sprintf(line, "-m 256 -q %.70s %.36s", here, chapters);
    run(strex("RX.PRG"), line);
}

void main_open(FORM *f, CONTROL *c)
{
    here[0] = (char)('A' + Dgetdrv());
    here[1] = ':';
    Dgetpath(here + 2, 0);
    strcat(here, "\\TOURST.REX");
    show_state();
    strex_open("STAPLEY", command);
    app_every(100, idle);
}
void go(FORM *f, CONTROL *c)
{
    if (touring)                                /* the script is told when it asks for something */
    {
        enough = 1;
        ctl_set_text(&main_l1, "As you wish.");
        ctl_set_text(&main_l2, "");
        return;
    }
    start("");
}
void alone(FORM *f, CONTROL *c)                 /* without STREX, too */
{
    act("Hello! I am Staple-y.|I hold things together.||{up}This is my own screen.|320 by 200, 16 colours.||{round}The desktop is still there.|Everything on it goes on|while I talk.", 0);
}

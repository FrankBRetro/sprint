/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/* main.c - INSTALL.PRG: the window.  What it does is in SETUP.C */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <tos.h>
#include <form.h>
#include "FORMS.H"
#include "SETUP.H"

extern int app_ch, app_colours;          /* how high a letter of the system is; how many colours */

static SETUP s;
static short busy, halt;
static short drives[26];                /* the drives that the list has */

static void get(void)
{
    strncpy(s.to, ctl_text(&main_folder), 40);
    s.image = (short)ctl_value(&main_image);
    s.megs = (short)ctl_value(&main_megs);
    s.ramdisk = (short)ctl_value(&main_ramdisk);
    s.xgdos = (short)ctl_value(&main_xgdos);
    s.how = (short)ctl_value(&main_how);
    s.boot = drives[ctl_value(&main_boot) < 0 ? 0 : ctl_value(&main_boot)];
}

static void room(void)
{
    char t[80], c = s.to[0] & ~32;
    long need = setup_need(&s);

    if (c < 'C' || c > 'Z' || s.to[1] != ':' || !(drive_map() & (1L << (c - 'A'))))
        sprintf(t, "It needs %ld KB.", need);
    else
        sprintf(t, "It needs %ld KB. Free on %c: %ld", need, c, setup_free(c - 'A'));
    ctl_set_text(&main_room, t);
}

void folder_change(FORM *f, CONTROL *c)
{
    if (busy)
        return;
    get();
    room();
}

void boot_change(FORM *f, CONTROL *c)
{
    if (busy)
        return;
    get();
    setup_autos(&s, s.autos, sizeof(s.autos));
}

void autos_click(FORM *f, CONTROL *c)
{
    if (!*s.autos)
    {
        app_say("There is no program in that AUTO folder that SpriNT could use.");
        return;
    }
    ctl_set_text(&autos_all, s.autos);
    form_modal(&frm_autos);
}

/* the chosen line gets its star, or loses it */
void all_click(FORM *f, CONTROL *c)
{
    long i = ctl_value(&autos_all), at = i;
    char *p = s.autos;

    if (i < 0)
        return;
    while (i-- && (p = strchr(p, '\n')) != NULL)
        p++;
    if (!p)
        return;
    *p = *p == '*' ? ' ' : '*';
    ctl_set_text(&autos_all, s.autos);
    ctl_set(&autos_all, at);
}

void pick_click(FORM *f, CONTROL *c)
{
    char p[140], *e;

    get();
    sprintf(p, "%.3s*.*", s.to[1] == ':' ? s.to : "C:\\");
    if (!file_pick(p, "Folder for SpriNT", "*.*") || !(e = strrchr(p, '\\')))
        return;
    *e = 0;
    if (strlen(p) < 3)
        strcat(p, "\\SPRINT");
    if (strlen(p) > 40)
    {
        app_say("That path is too long: 40 letters at most.");
        return;
    }
    ctl_set_text(&main_folder, p);
    folder_change(f, c);
}

/* from SETUP.C: about four times a second is enough */
int show_step(const char *what, long part)
{
    static long last = -1;

    if (what)
        ctl_set_text(&main_room, what);
    if (part != last)
        ctl_set(&main_bar, last = part);
    if (!app_poll())
        halt = 1;
    return !halt;
}

void go_click(FORM *f, CONTROL *c)
{
    static CONTROL *const off[] = { &main_folder, &main_pick, &main_image, &main_megs, &main_ramdisk, &main_xgdos, &main_how, &main_boot, &main_autos, &main_go };
    char t[400], p[80];
    const char *e, *r;
    int i, old;

    if (busy)
        return;
    get();
    if ((e = setup_check(&s)) != NULL)
    {
        app_say(e);
        return;
    }
    sprintf(p, "%s\\SPRINT\\SPRINT.CNF", s.to);
    old = there(p);
    if (!old && stricmp(s.to, s.from) && setup_need(&s) > setup_free(s.to[0] - 'A'))
    {
        app_say("There is not enough room on that drive.");
        return;
    }
    if (old && stricmp(s.to, s.from) && !app_yes("SpriNT is in that folder already. Bring it up to date? Its settings stay."))
        return;
    if (s.xgdos && setup_assign(&s) &&
        !app_yes("XGDOS needs its own ASSIGN.SYS. May yours be called ASSIGN.BAK? Your usual GDOS will read the new one then."))
    {
        app_say("Then please take XGDOS out. Your own GDOS can come from AUTO.");
        return;
    }
    s.first = 0;
    if ((r = setup_rival(&s)) != NULL)
    {
        sprintf(t, "SpriNT has to start before %s in your AUTO folder. May its place there be in front of it? The others stay in their order.", r);
        if (!app_yes(t))
        {
            sprintf(t, "Then please put SPRBOOT.PRG in front of %s yourself. Go on?", r);
            if (!app_yes(t))
                return;
        }
        else
            s.first = 1;
    }
    busy = 1;
    halt = 0;
    for (i = 0; i < 10; i++)
        ctl_enable(off[i], 0);
    ctl_set_text(&main_quit, "Stop");
    e = setup_run(&s);
    busy = 0;
    for (i = 0; i < 10; i++)
        ctl_enable(off[i], 1);
    ctl_set_text(&main_quit, "Quit");
    if (e)
    {
        ctl_set_text(&main_room, "Not finished.");
        app_say(e);
        return;
    }
    strcpy(t, "SpriNT is installed. Start the machine again to use it.");
    if (s.letter)
        sprintf(t + strlen(t), " %c: will be the disk for long names.", s.letter);
    if (*s.backup)
        sprintf(t + strlen(t), " Your old ASSIGN.SYS is %s now.", s.backup);
    app_say(t);
    app_say("To take SpriNT away again, delete SPRBOOT.PRG in AUTO, and its folder.");
}

void quit_click(FORM *f, CONTROL *c)
{
    if (busy)
        halt = 1;
    else
        app_quit();
}

void main_close(FORM *f, CONTROL *c)
{
    quit_click(f, c);
}

static long bootdev(void)
{
    return *(short *)0x446;
}

static int screen_width(void)
{
    return (Getrez() == 0) ? 320 : 640;
}

void main_open(FORM *f, CONTROL *c)
{
    char list[110], *p = list;
    long map = drive_map();
    int i, n = 0, d = (int)Supexec(bootdev), at = 0;

    /* the sprinter: dots of the screen's shape */
    if (app_ch < 16)
        ctl_set(&main_sprinter, screen_width() < 640 ? 2 : 1);
    else if (app_colours <= 2)
        ctl_set(&main_sprinter, 3);
    if (d < 2 && (map & 4))
        d = 2;                          /* C: is there: that is where a hard disk starts from */
    for (i = 0; i < 26; i++)
        if ((map & (1L << i)) && i != 1 && i != 20)
        {
            if (i == d)
                at = n;
            drives[n++] = i;
            p += sprintf(p, "%s%c:", n > 1 ? "\n" : "", 'A' + i);
        }
    ctl_set_text(&main_boot, list);
    ctl_set(&main_boot, at);
    s.from[0] = (char)('A' + Dgetdrv());
    s.from[1] = ':';
    Dgetpath(s.from + 2, 0);
    if ((i = strlen(s.from)) > 2 && s.from[i - 1] == '\\')
        s.from[i - 1] = 0;
    ctl_set_text(&main_folder, "C:\\SPRINT");
    ctl_set(&main_megs, 8);
    ctl_set(&main_ramdisk, 1);
    ctl_set(&main_xgdos, 1);
    ctl_set(&main_how, 0);
    boot_change(f, c);
    room();
}

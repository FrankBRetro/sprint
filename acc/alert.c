/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 *
 * alert.c - ALERT.ACC: shows what programs and the kernel have to say to the
 * user with Salert().  The kernel writes AES alert strings to the pipe
 * U:\PIPE\ALERT; this accessory has created it, and looks into it once a
 * second.  It works with SpriNT and with MiNT.
 */
#include "gem.h"

#define MAXALERT    256

static char text[MAXALERT + 24];

/* one message, up to its final 0; TRUE if it can be shown */
static WORD get_message(WORD fd)
{
    char *p = text;
    char c;

    while ((Finstat(fd) > 0) && (Fread(fd, 1L, &c) == 1) && c)
    {
        if ((p < text + MAXALERT) && ((UBYTE)c >= ' '))
            *p++ = c;
    }
    *p = '\0';
    if (p == text)
        return 0;

    if (text[0] != '[')         /* plain text (a program's own Fwrite) */
    {
        char *q;
        WORD n = min(p - text, 30);

        for (q = text + n; q >= text; q--)
            q[4] = ((*q == '[') || (*q == ']') || (*q == '|')) ? '/' : *q;
        memcpy(text, "[1][", 4);
        strcpy(text + 4 + n, "][ OK ]");
    }

    return 1;
}


void gem_main(void)
{
    WORD count;
    WORD msg[8], key, clicks, ev;
    MRETS m;
    long fd;

    appl_init();
    fd = Fcreate("U:\\PIPE\\ALERT", 0);

    while ((fd > 0) || !is_app)
    {
        ev = evnt_multi((fd > 0) ? MU_MESAG | MU_TIMER : MU_MESAG, 0, NULL, NULL, msg, 1000L,
                        &m, &key, &clicks);
        if ((ev & MU_MESAG) && (msg[0] == AP_TERM) && is_app)
            break;
        if (ev & MU_TIMER)
        {
            while ((Finstat((WORD)fd) > 0) && get_message((WORD)fd))
            {
                if (ws_mine(&count) && aes_out[3])
                    ws_call(WSO_MOVE, aes_out[3]);      /* where it is seen */
                form_alert(1, text);
            }
        }
    }

    if (fd > 0)
        Fclose((WORD)fd);
    appl_exit();
}

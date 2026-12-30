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

/*
 * cookie.c - the cookie jar.
 *
 * Installs "MiNT" (the MiNT version applications and XGEM look for),
 * "SprT" (SpriNT's own version) and "_FLK" (file locking available).
 * Creates or enlarges the jar when needed; TOS 1.00-1.04 have none.
 */

#include "sprint.h"

#define JAR (*(ulong **)0x5a0)
#define C_(a,b,c,d) (((ulong)(a)<<24)|((ulong)(b)<<16)|((ulong)(c)<<8)|(ulong)(d))

ushort mint_version = DEFAULT_MINT_VERSION;

long cookie_get(ulong id, ulong *val)
{
    ulong *j = JAR;
    if (!j)
        return 0;
    for (; j[0]; j += 2) {
        if (j[0] == id) {
            if (val)
                *val = j[1];
            return 1;
        }
    }
    return 0;
}

void cookie_set(ulong id, ulong val)
{
    ulong *j = JAR, *k, *nj;
    short used = 0, slots;

    if (j) {
        for (k = j; k[0]; k += 2, used++) {
            if (k[0] == id) {
                k[1] = val;
                return;
            }
        }
        slots = (short)k[1];
        if (used + 1 < slots) {
            k[2] = 0;
            k[3] = k[1];
            k[0] = id;
            k[1] = val;
            return;
        }
    }
    /* no jar, or full: make a bigger one */
    slots = used + 16;
    nj = kcalloc(sizeof(ulong) * 2 * slots);
    if (!nj)
        return;
    if (j)
        kmemcpy(nj, j, used * 2 * sizeof(ulong));
    nj[used * 2] = id;
    nj[used * 2 + 1] = val;
    nj[used * 2 + 2] = 0;
    nj[used * 2 + 3] = slots;
    JAR = nj;
}

void cookie_init(void)
{
    cookie_set(C_('M','i','N','T'), mint_version);
    cookie_set(C_('S','p','r','T'), (SPRINT_MAJOR << 8) | SPRINT_MINOR);
    cookie_set(C_('_','F','L','K'), 0);
}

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
 * lock.c - the big kernel lock.
 *
 * Re-entrancy model ("re-entrant when safe"):
 *
 *  - System calls are marked in the dispatch tables as either SAFE or
 *    LOCKED.  SAFE calls (process queries, signals, memory, pipes,
 *    semaphores, messages, Fselect, I/O on non-ROM devices ...) run
 *    without this lock; the little shared state they touch is updated
 *    inside short spl7() sections.
 *  - LOCKED calls (anything reaching ROM GEMDOS, Pexec, Pterm, Pfork,
 *    the file system, configuration) hold this lock.
 *  - The lock is recursive.  A holder that goes to sleep releases it
 *    completely and takes it back on wakeup (like the old Linux BKL),
 *    so a process blocked on a pipe never stalls the file system.
 *  - Kernel code may be preempted at any point except inside ROM code
 *    and spl7 sections, so several processes can be inside the kernel
 *    at once; only those needing the lock queue up for it.
 */

#include "sprint.h"

static struct proc *lock_owner;
static short lock_depth;
static char lock_chan;          /* wait channel for the lock */

void klock(void)
{
    ushort sr;

    if (!curproc)
        return;
    for (;;) {
        sr = spl7();
        if (lock_owner == NULL || lock_owner == curproc) {
            lock_owner = curproc;
            lock_depth++;
            curproc->lockdepth = lock_depth;
            spl(sr);
            return;
        }
        sleep(&lock_chan, S_IOWAIT);   /* entered at spl7: no lost wakeup */
        spl(sr);
    }
}

void kunlock(void)
{
    ushort sr = spl7();

    if (lock_owner != curproc) {
        spl(sr);
        kdebug(0, "kunlock: pid %d does not hold the lock", curproc->pid);
        return;
    }
    if (--lock_depth == 0) {
        lock_owner = NULL;
        curproc->lockdepth = 0;
        spl(sr);
        wakeup(&lock_chan);
        return;
    }
    curproc->lockdepth = lock_depth;
    spl(sr);
}

short klock_held(void)
{
    return lock_owner == curproc && curproc != NULL;
}

/* Used by sleep(): give the lock up entirely, remembering the depth. */
short klock_release_all(void)
{
    short d;
    ushort sr = spl7();

    if (lock_owner != curproc) {
        spl(sr);
        return 0;
    }
    d = lock_depth;
    lock_depth = 0;
    lock_owner = NULL;
    curproc->lockdepth = 0;
    spl(sr);
    wakeup(&lock_chan);
    return d;
}

void klock_reacquire(short depth)
{
    ushort sr;

    if (depth <= 0)
        return;
    for (;;) {
        sr = spl7();
        if (lock_owner == NULL) {
            lock_owner = curproc;
            lock_depth = depth;
            curproc->lockdepth = depth;
            spl(sr);
            return;
        }
        sleep(&lock_chan, S_IOWAIT);
        spl(sr);
    }
}

/* A process that dies holding the lock (killed by a signal at an
 * awkward moment) must not take the whole system with it. */
void klock_drop_dead(struct proc *p)
{
    ushort sr = spl7();
    if (lock_owner == p) {
        lock_owner = NULL;
        lock_depth = 0;
        spl(sr);
        wakeup(&lock_chan);
        return;
    }
    spl(sr);
}

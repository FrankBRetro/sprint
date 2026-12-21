/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Frank C. Bullen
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
 * mmu.c - 68030 memory protection.
 *
 * PHASE 1: detection only.  Every region already records the
 * protection mode MultiTOS would apply (private / global / super /
 * readable, from prgflags or Mxalloc), so phase 3 can switch the PMMU
 * on without touching the rest of the kernel:
 *   - 8 KB pages (mem_quantum becomes 8192 so regions are page aligned)
 *   - one root table per process; the kernel, ROM, I/O and screen are
 *     mapped supervisor-only or global as TOS expects
 *   - a context switch loads the incoming process's CRP
 *   - a protection fault in user mode becomes SIGBUS
 * MEMPROT=NO in MINT.CNF will keep it off, as with MultiTOS.
 */

#include "sprint.h"

short mmu_present;
short mem_protect;           /* phase 3: protection active */

void mmu_init(void)
{
    ulong mch = 0;

    /* A 68030 always has a PMMU; the EC030 has none but is not used in
     * Atari machines.  TT and Falcon set _MCH to 2 or 3. */
    mmu_present = (cpu_level == 30);
    cookie_get(0x5F4D4348UL /* _MCH */, &mch);
    if (mmu_present)
        kdebug(1, "68030 PMMU found (_MCH %lx); memory protection "
                  "arrives in phase 3", mch);
    mem_protect = 0;
}

void mmu_note_region(struct mregion *r)
{
    (void)r;      /* phase 3: map the pages with r->prot */
}

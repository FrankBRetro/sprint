# SpriNT design notes

Copyright (C) 2026 Frank C. Bullen. GNU GPL v2 or later.

## Boot

`SPRINT.PRG` runs from AUTO in user mode. `start.S` switches to an 8 KB boot
stack in BSS, which becomes process 0's kernel stack. `main()`:

1. enters supervisor mode and shrinks its TPA to text+data+BSS;
2. takes every free block from the ROM's pools — ST RAM via `Malloc`, TT /
   alternate RAM via `Mxalloc` on TOS 2+ — leaving the ROM 16 KB;
3. creates process 0, the console devices and handle table, cookies
   (`MiNT`, `SprT`, `_FLK`), detects CPU/FPU/PMMU;
4. hooks trap #1, #13, #14, Timer C (`$114`) and CPU exceptions 2–8;
5. reads MINT.CNF, starts `INIT=` or `GEM=` (or the ROM desktop) as
   process 1, and sleeps for ever. When nothing is runnable the scheduler
   idles with `STOP #$2000`.

## Kernel entry and exit

Every entry (`entry.S`) pushes d0–d7/a0–a6 on top of the CPU frame, forming
`struct tframe`. The argument pointer is the USP for user callers or just
above the frame for supervisor callers. All paths leave through `kreturn`,
which calls `kernel_exit()` (reschedule, signals, `Super()` commit) then
`rte`s.

Calls go straight to the ROM, untouched, when the kernel is not running yet,
when we are already inside ROM code (`rom_depth`), or when the caller is at
raised IPL (interrupt code calling the BIOS).

## Processes and scheduling

Each process has its own 4 KB system stack, on which the kernel runs, and a
separate 4 KB supervisor stack for trap frames, the VDI and AES trap handlers.
On entry the kernel copies the caller's registers and exception frame to the
system stack and writes them back on the way out, as MiNT does, because the
MultiTOS AES lets several processes share a stack (`ENTER` in `entry.S`);
`switch_to()` saves callee-saved
registers, SR, USP and FPU state and swaps stacks. New processes get a
hand-built stack that "returns" into `fork_trampoline` and then out through
`kreturn` into user mode.

One FIFO ready queue; slice = `SLICES` ticks (5 ms each) adjusted by nice.
A process started in mid-tick is owed the missing part (`p->lost`, read from
Timer C) and gets an extra tick when that adds up to a whole one.
Woken processes with nice ≤ 0 go to the front, which keeps GEM programs
responsive. The Timer C hook first runs the ROM handler (so `_hz_200`,
`etv_timer` and the AES keep working), then accounts time, fires timeouts
and `Talarm`s, checks ^C/^\/^Z, and preempts.

## Re-entrancy model ("re-entrant when safe")

* **Safe** system calls run without any global lock: process queries,
  signals, memory, pipes and named pipes, `Fselect`, `Psemaphore`, `Pmsg`,
  console I/O, and the non-ROM parts of the file calls. Shared state they
  touch is changed inside short `spl7()` sections; pipes add a per-pipe busy
  flag so data copies run with interrupts on.
* **Locked** work holds the recursive big kernel lock: anything that reaches
  ROM GEMDOS, the program loader, `Pfork`/`Pvfork`, configuration. File
  calls take the lock only around their ROM parts.
* Sleeping releases the lock completely and retakes it on wakeup, so a
  process blocked on a pipe, a child or a semaphore never stalls others.
* Kernel code is **preemptible** everywhere except inside ROM code
  (`in_rom`), inside `spl7()` sections, and at raised IPL. Several
  processes can therefore be inside the kernel at once; only those needing
  the lock queue for it. `PREEMPT_KERNEL=NO` restores MultiTOS behaviour
  (preemption only in user mode).
* A program in **supervisor mode** is never switched out unless it blocks or
  yields, not even on the way out of a system call. The MultiTOS AES relies
  on this MiNT behaviour while it runs on its clients' stacks.
  Our own AES asks for it at the end of each call: `0x1f3` gives it the
  address of `need_resched`, and it calls `Syield()` if that is set.
* Whoever is woken goes to the front of the run queue. So that two processes
  waking each other cannot shut out the rest, every 20 ms the one that has
  waited longest runs, if that is 100 ms or more (`rq_longest()`).
* ROM GEMDOS and BIOS are not re-entrant, so nothing is ever preempted
  inside them, and ROM GEMDOS always sees the kernel's basepage as the
  running process: every ROM file handle belongs to the kernel, and each
  process has its own handle table on top.

## A screen for each process

GEMDOS `0x1f4` (`spr_vscreen()`, sched.c) is for the workspaces of our AES.
Each process belongs to a `struct vscreen`, inherited by its children, and has a
`_v_bas_ad` ($44E) of its own. The words of the TOS's variables that depend on
the resolution (the AES knows which: `struct vtable`) are exchanged when a process
of another vscreen is switched in. That is never in the middle of a VDI call,
which is supervisor code. The ROM's VDI and VT52 so draw for each program in
the resolution and into the memory of its workspace.

Interrupts belong to the workspace that is shown. The TOS draws the mouse
pointer in the VBL interrupt: `vbl_entry` loads the words of that workspace
if there is something to draw. `ikbd_entry` does the same for the limits of the
mouse. `Physbase`, `Getrez`, `Setscreen`, `VsetMode` and the calls that set colours
are answered from the vscreen for a program that is not shown (bios.c).

The programs of the workspace that is shown get more of the processor: a longer
turn, and only they go to the front of the queue when they are woken
(`is_hidden()`).

`VS_ROMMEM`: the VDI of the ROM allocates each virtual workstation as the program
that opens it, and chains them. A program that ended without closing its own
left the chain leading through memory that was somebody else's by then. While
the AES has a workstation opened or closed, what the ROM allocates belongs to
process 0; the AES closes those of dead programs (`ws_vwks()`).

## Memory

Arenas of `struct mregion` (address ordered, first fit, coalescing); each
process holds counted references. `Ptermres` marks regions `M_KEEP`.
Every region records the protection mode MultiTOS would apply (prgflags
bits 4–5, `Mxalloc` bits 4–6) for phase 3.

`Pfork` without an MMU: the child gets save buffers for writable regions;
when a process is switched in, regions holding someone else's contents are
swapped. Slow for big programs, as on MultiTOS — `Pvfork` shares memory and
is the fast path. Cross-process data (pipes, `Pmsg`) always passes through
kernel buffers copied by the owning process, so swapping is never confused.

## Files

To the ROM all files are the kernel's, so its own protection of open files does
not work. `file_in_use()` (file.c) refuses to delete, rename or create anew what
another process has open. When a file that somebody writes is open more than
once, all have one ROM handle and a position each (`share_file()`), as on MiNT:
otherwise the ROM would have two ideas of its length and clusters.

Handles −5…31 per process (−1 CON, −2 AUX, −3 PRN, −4/−5 MIDI; 0–2 the
console by default). Descriptors are shared and reference counted
(`Fdup`, `Fforce`, `F_DUPFD`, fork). `FD_CLOEXEC` handles are not passed
to children started with `Pexec` 0/100 or replaced by `Pexec` 200.

Paths are made absolute against the per-process current drive and
directory before the ROM sees them; `/` is accepted as a separator.

U: in phase 1: `U:\` lists drives plus `DEV` and `PIPE`; `U:\X\…` is drive X;
`U:\PIPE\name` are named pipes; `U:\DEV\{CON,TTY,AUX,PRN,MIDI,NULL}` are the
character devices.

## Signals

MiNT numbering (0–31). Delivered on the way out of a system call, or from
the timer for CPU-bound processes in user mode. A handler gets a
`struct sigctx` and the address of `sig_tramp` (which calls `Psigreturn`) on
the stack of the code it interrupts: the supervisor stack, in supervisor
mode, if that is where the call came from (the MultiTOS AES needs this). Exit status of
a process killed by a signal is `sig << 8`; a stopped child is reported by
`Pwait3` as `(sig << 8) | 0x7f`. CPU exceptions in user mode become SIGBUS,
SIGSEGV, SIGILL, SIGFPE or SIGPRIV; in supervisor mode they go to the old
vector (bombs).

## Console capture

`Dcntl(SPR_CONCAP, "U:\DEV\CON", h)` with the write end of a pipe makes all
CON output — GEMDOS, `Cconout`/`Cconws`, BIOS `Bconout(2)` — go into that
pipe; `-1` turns it off, as does closing the reading end. SprWin uses this
for its console window. `Dcntl(SPR_GETINFO, …)` fills a `struct sprinfo`
(versions, process count, CPU, free memory, ticks).

## Known phase 1 limits

* Signals for a process running in supervisor mode after `Super()` are held
  until it returns to user mode (SIGKILL's default action still applies).
* A signal handler that returns after a bus/address error resumes at the
  reported PC; handlers are expected to `longjmp` out.
* `etv_term` is not called on process termination.
* Console input is polled at the tick rate (BIOS has no input interrupt
  hook for us); job control keys are checked at 50 Hz in the keyboard
  buffer and only when a shell has set the console process group.
* Error code numbers for ELOOP/EPIPE/EINTR are in `types.h`; adjust there
  if mintlib on your toolchain expects other values.

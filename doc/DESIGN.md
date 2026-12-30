# SpriNT design notes

Copyright (C) 2026 Francis C Bullen. GNU GPL v2 or later.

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

## Processes and the SpriNTer

The scheduler is called the SpriNTer (`sched.c`).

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
  waited longest runs, if that is 60 ms or more (`rq_longest()`).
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
(`is_hidden()`). `shown_boost` says how much more, 0 for not at all.

`VS_ROMMEM`: the VDI of the ROM allocates each virtual workstation as the program
that opens it, and chains them. A program that ended without closing its own
left the chain leading through memory that was somebody else's by then. While
the AES has a workstation opened or closed, what the ROM allocates belongs to
process 0; the AES closes those of dead programs (`ws_vwks()`).

### TOS mode: one program that has the machine

A program from before multitasking takes interrupt vectors, the MFP, the mouse and
the screen for itself. The AES can open a workspace for it alone (`tos` in
struct vscreen). `tos_show()`, called by VS_FRONT, puts away what it has changed
when another workspace is shown (struct machine: vectors, Kbdvbase, VBL queue, MFP,
PSG, sync, the STE's registers) and brings back that of the system; the program
sleeps meanwhile (`tos_freeze()`). If it ends or is killed, the system's state comes
back (`tos_exit()`), whatever it has left behind.

- etv_timer is the clock of the AES for all workspaces, and such programs switch it
  off: `tos_tick()` calls the system's while one is shown.
- Its own supervisor code is interrupted, unlike that of others (`tos_own()`): it may
  be in supervisor mode all the time.
- Control-Alternate-1 etc. must always work, as there is no other way out. If it has
  its own keyboard handler we stay in front of that (`own_ikbd_entry`), and look
  at the byte that it has read from the ACIA (`tos_keybyte()`).
- `VS_KEY` gives the AES a key that was pressed there and is for it, `VS_VEX` tells
  the kernel where the VDI has its vectors.

Not supported, by decision: programs that read the keyboard's ACIA by polling, with
interrupts off (Deluxe Paint: it loses its place in the bytes when another process
runs for more than 1.28 ms), and those that write to the end of the memory instead of
the screen address (Cyber Paint). NEOchrome and DEGAS Elite work.

### Full screen for GEM programs

`shel_write(0x57, 6, 0x4000 | mode)` gives a program with windows the same for a while,
and `(0x57, 6, 0)` ends it (WSO_FULL in the AES, `VS_TAKE` and `VS_GIVE` here).
GEMDOS 0x1f7, `spr_joystick()`, is for programs in windows: one handler in the kernel,
and only the workspace that is shown sees anything. What a program with the machine tells
the keyboard (mouse or joystick) is remembered in `tos_ikbd()`; for that its BIOS calls
come to the kernel even at IPL 3 (`tos_traps`).
fullscr/fullscr.txt is for those who write such programs, with a header and an example.

### Threads

GEMDOS 0x1f8 to 0x1fd (proc.c) are threads: more than one flow of control in a program,
on the ST as on SpriNTtoMac. include/sprthrd.h describes them for programs, with locks,
conditions and semaphores made of them.

A thread is a `struct proc` of its own, with its own stacks, registers, signal mask and
time slices; what belongs to the program is in `struct task`, which they share: memory,
files, drive and folders, umask, limits. `leader` points to the first thread, whose number
is that of the process; `Pgetpid`, U:\PROC, `Pwait` and process groups only know that one.

- When the first thread ends, or any says `Pterm` or crashes, all end (`threads_stop()`):
  the first one waits for the others and then takes the program down, with the exit code of
  the one that began it.
- With more than one, `Pfork` and `Pexec` 200 are refused (EACCDN): they would exchange the
  memory under the feet of the others.
- `spr_wait(addr, expected, ms)` and `spr_wakeup(addr, n)` are what Linux calls a futex; a
  lock that nobody disputes never comes to the kernel.
- On SpriNTtoMac the threads of a program all run on the first processor: old libraries
  assume that nobody else runs *at the same time*. They are preempted there, too.
- Our AES takes a thread that calls it for a program of its own while the call lasts, so it
  can `appl_write()` to the first one, that waits in `evnt_multi()`.

tests/thrtest.tos and tests/thraes.prg test all that.

### The AES's semaphore

Our AES locks itself for each call, and `Psemaphore` twice for each was a good part of
what a call costs on 8 MHz. GEMDOS 0x1ff, `spr_semwords(id)` (proc.c), says where the
words of a semaphore are: owner, held, waiting. While nobody waits the AES takes and
gives the semaphore itself, with `bset`; as soon as somebody does, it calls the kernel as
before. What a program holds when it ends is given back in both cases. On MiNT the call
does not exist, and the AES uses `Psemaphore`.

### Lost keys

The keyboard chip holds one byte, and the next comes 1.28 ms later. Where interrupts are
off for longer, one is lost, and the ROM then takes the rest of a mouse packet for keys,
or never sees a key go up and repeats it for ever. `kbd_window()` (entry.S) lets a waiting
byte in at the places in the scheduler where that happened. If one is lost all the same,
`kbd_hook()` (con.c) sees it (the overrun bit), throws away what is left of that packet, up
to the next gap, and switches the repeat off until another key comes.

### Crashes

With DEBUG_LEVEL 1 the log has for each crash the address in the program's text, and up
to six return addresses from its stack, to look up in the program's symbols.

### The clock

ST and STE keep the time in the keyboard, with two digits for the year, and the ROM
reads every year from 2000 on as 2028. clock.c reads it itself once at the start, lets
GEMDOS's clock count, and writes the right year when somebody sets the time. Mega ST, TT
and Falcon have a clock chip, and are left to the ROM.

### The clock interrupt

200 times a second, so on an 8 MHz ST every 400 cycles are 1 %. Nearly all ticks only count:
`timerc_entry` does that itself, with two registers and without the change of stacks. It
calls `timer_tick()` ten times a second and whenever that could have something to do: a
timeout, an event for the AES, a key, a signal, the end of a slice while somebody waits. What
`timer_tick()` looks at each time has to be looked at there, too. (Before: 11 % of the
processor; now about 4.)

### Switching while a program is in the ROM

The ROM cannot be interrupted for another program, and a VDI call does not come back through
the kernel. A program that draws all the time is nearly always in there, and the others had
to wait for a tick between two calls: half a second on average, up to 1.7 s. Now
`back_soon()` sets the trace bit in the frame through which the call will return
(`ssp0`: where a trap from user mode puts it), and the processor calls `resched_entry` as
soon as the program is back. Only when somebody waits, so it costs nothing otherwise. The
longest wait is one call: 20 ms for scrolling the screen, 60 ms for a large filled circle.
68000 only, and not while a debugger has the trace vector.

### Real time

There are four classes, after the example of BeOS. Low (nice 20) runs when nobody else
wants to; Normal (0 to 19) takes turns; Display (-19 to -1) is what the user looks at
and goes first (the AES gives it to the program in front); and Real time (-20) runs as
soon as it has something to do.

That holds in the ROM as well. When a real-time thread wakes up while a program is in a VDI
call, reads from a floppy disk, or is in an AES, `rt_hold()` keeps that program (`rt_held`) and
lets the thread run, on its own stacks. Until all of them sleep again only real-time threads
run, so nobody else gets into the ROM, and the ROM goes on where it was. On an 8 MHz STE a
thread that wants to run every 20 ms is 2 to 13 ms late at worst, where it was 70 ms (a large
circle) to 830 ms (`Rwabs` from a floppy).

* What such a thread wants from the ROM has to wait until that is free: `rom_gate()`, at the
  kernel's door and, while somebody is held, at trap #2. So it may call everything, but should
  only wait and compute where the time matters. Kernel calls that need the big lock wait, too.
* `rt_watch()`: after a quarter of a second without a pause, or more than nine tenths of a
  second, it is treated like all others for the rest of that second. It cannot stop the machine.
* A thread that sleeps in a call made from supervisor mode does not interrupt the ROM: the AES
  of MultiTOS works on the stack of such a client.
* It must not use the blitter, the sound chip or the disk controller itself: the ROM may be in
  the middle of using them. The DMA sound registers are free.

`demos/rtplay` plays modules that way: the sound is a real-time thread, reading and unpacking
is another one with nice 5, and the first one has the window. 80 ms of sound in reserve are
enough for no gap at all while windows are moved and drawn.

### Settings

GEMDOS 0x1f6, `spr_setting(which, value)`: the time slice, `shown_boost`,
PREEMPT_KERNEL and DEBUG_LEVEL while the system runs; -1 only reads. SPRINT.CPX and
SCREENS.CPX (acc/) use it.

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

# SpriNT — Sprint is Not TOS

A replacement for the MultiTOS kernel (MiNT 1.08) on the Atari ST, STE,
Mega STE, TT and Falcon, with a kernel that is re-entrant where it is safe
to be. It boots from the AUTO folder like MINT.PRG did and starts your AES
(the MultiTOS AES, for example) with `GEM=` in MINT.CNF. SpriNT itself has no AES or VDI.

Also included: **SprWin**, a TosWin-style GEM program that runs TOS programs
in windows and can capture all console output into a window.

**Dasher** (`dasher/`) shows what the machine is doing, on a workspace of its own in
low resolution: processor, memory, processes, load, who has which memory, and live the time of
every process and its threads.

Copyright (C) 2026 Francis C Bullen. Free software under the GNU General
Public License, version 2 or (at your option) any later version — see
`COPYING`. Every source file carries the GPL notice.

The AES and the desktop that come with it in the packages are from [fAES](https://github.com/FrankBRetro/fAES),
which is based on EmuTOS by the EmuTOS development team. EmuTOS in turn is based on GEM by the original team at
Digital Research, whose sources Caldera and Lineo made free. Thank you all! The kernel is not made from MiNT's sources, but follows what
Eric Smith's MiNT does. These are separate projects, whose people did not make or approve SpriNT: please report
problems at https://github.com/FrankBRetro/sprint/issues and not to them.

The new code was written with an AI model, Anthropic's Claude, directed and tested by Francis C Bullen.

## Status: version 1.0 "Tyndrum"

* Processes, signals, memory with TT RAM, pipes, shared memory, messages, locks,
  job control, U: with `PROC`, `KERN`, `SHM` and `PIPE`, loadable `.XFS`/`.XDD`:
  what MiNT 1.08 has.
* The kernel can be interrupted (`PREEMPT_KERNEL=YES`).  Drives with a driver of
  their own (`EXT2.XFS`, `RAMFS.XFS`) do not make each other wait.
* Threads, waiting for several things at once, and priorities (`src/sprint.h`).
* Real-time threads (nice -20) that run on time even while another program is in the ROM:
  `demos/rtplay` is a small module player that shows it.
* Messages between processes: `demos/passball.c` is two processes with a window each that
  pass a ball to each other.
* **Still to come:** memory protection for the 68030 (`MEMPROT=`); the plan is in
  `doc/MEMORY-PROTECTION.txt`.

Tested on 1 January 2027 on a real STE (4 MB, TOS 1.62, UltraSatan), and in Hatari as an
ST and STE (68000, 4 MB), TT and Falcon (68030), with the AES and desktop from
[fAES](https://github.com/FrankBRetro/fAES).  A real ST, Mega STE, TT and Falcon have not been
tried yet: reports are welcome.

This is the kernel for Atari's machines.  SpriNTtoMac has one of its own, for
several processors, in its folder `kernel/`.

The manual is `doc/manual/SpriNT-ST.pdf`.

## Self test

`SPRTEST.TTP` (built as `tests/sprtest.ttp`) checks the kernel calls a
desktop session does not exercise much: Pfork/Pvfork/Pexec and
Pwaitpid, signals, Talarm, pipes and Fselect, named pipes, Flock,
Psemaphore, Pmsg, memory, CPU sharing, U:\PROC and U:\KERN.  Each test
runs in its own child process with a 20 second watchdog, so a crash or a
hang is reported and the run carries on.

    sprtest > c:\sprtest.log     all automatic tests
    sprtest pipe sel             only tests whose names start so
    sprtest -l                   list the tests
    sprtest -i ctrlc             interactive: press Control-C when asked

The last lines give the totals and name the tests that failed.  The exit
code is the number of failures.  It also runs on MiNT 1.08 /
MultiTOS, which is handy for checking what the real kernel does.

## Loadable file systems and device drivers

At boot, before the commands in the configuration file run, SpriNT loads
every `*.XDD` and then every `*.XFS` from the folder `SPRINT.CNF` (or
`MINT.CNF`) was found in, as MiNT 1.08 does, and calls each with the MiNT
1.08 `struct kerinfo`.  A file system owns every drive its `root()`
accepts; other drives stay with the ROM.  Device drivers add devices to
`U:\DEV` with `Dcntl(DEV_INSTALL, ...)`.  The interface is in
`src/mintfs.h`; MiNT 1.08 drivers use 16 bit `int`, so the kernel calls
them through argument-repacking thunks (`src/xcall.S`).

`RAMFS.XFS` (`xfs/ramfs.c`) is a RAM disk on R: (2 MB, long names,
directories, symbolic links) written to that interface, both as a test and
as an example.  Copy it next to `SPRINT.CNF` and reboot; `sprtest ramfs`
exercises it.

`EXT2.XFS` (`ext2/`) makes drives out of ext2 image files on TOS disks: names
of over 100 characters, repaired by itself after a crash.  `E2TOOL.TTP` makes, fills
and checks such images on plain TOS.  See `ext2/README.md`.

## Building

Needs the MiNT cross toolchain (`m68k-atari-mint-gcc`, with gemlib for SprWin).

```
make                               # src/sprint.prg and sprwin/sprwin.prg
make dist                          # dist/ laid out like a boot drive
make CROSS=m68k-atari-mintelf-     # the ELF flavour of the toolchain
```

The kernel is built for the 68000 and runs on every Atari; the FPU code is
used only when the `_FPU` cookie reports a coprocessor.

## Installing

All names are 8.3.

```
C:\AUTO\SPRINT.PRG        never returns to TOS; runs the AUTO programs after it itself
C:\SPRINT\SPRINT.CNF      configuration (see cnf/SPRINT.CNF)
C:\SPRINT\SPRWIN.PRG      the console window program
```

Remove or disable MINT.PRG from AUTO. An existing `\MULTITOS\MINT.CNF` is
read if there is no `\SPRINT\SPRINT.CNF`, so `GEM=` and `setenv` lines
carry over.

If neither `GEM=` nor `INIT=` is set, SpriNT starts the ROM desktop as
process 1.

## Source of everything in the packages

| Program | What it is | Repository |
|---|---|---|
| SpriNT, Dasher, demos | kernel, SprWin, control panel, installer | [sprint](https://github.com/FrankBRetro/sprint) |
| AES and desktop | based on EmuTOS | [fAES](https://github.com/FrankBRetro/fAES) |
| XGDOS | outline fonts and printing | [xgdos](https://github.com/FrankBRetro/xgdos) |
| LINES | lines: processor and blitter | [BlitBench2](https://github.com/FrankBRetro/BlitBench2) |
| STREX | scripts | [STREX](https://github.com/FrankBRetro/STREX) |
| Backer | backups | [backer](https://github.com/FrankBRetro/backer) |
| Debase | database | [debase](https://github.com/FrankBRetro/debase) |
| EdWord | word processor | [edword](https://github.com/FrankBRetro/edword) |
| FArchive | archives | [farchive](https://github.com/FrankBRetro/farchive) |
| Fbench | benchmark | [fbench](https://github.com/FrankBRetro/fbench) |
| FCal | calendar | [fcal](https://github.com/FrankBRetro/fcal) |
| FCap | pictures of the screen | [fcap](https://github.com/FrankBRetro/fcap) |
| FContact | address book | [fcontact](https://github.com/FrankBRetro/fcontact) |
| FDiff | compares files | [fdiff](https://github.com/FrankBRetro/fdiff) |
| FDraw | drawing | [fdraw](https://github.com/FrankBRetro/fdraw) |
| FFract | fractals | [ffract](https://github.com/FrankBRetro/ffract) |
| FSheet | spreadsheet | [fsheet](https://github.com/FrankBRetro/fsheet) |
| FSound | sound editor | [fsound](https://github.com/FrankBRetro/fsound) |
| FView | viewer and converter | [fview](https://github.com/FrankBRetro/fview) |
| GEORGE | Dragon 32 emulator | [george](https://github.com/FrankBRetro/george) |
| MShell | console, shells, commands | [mshell](https://github.com/FrankBRetro/mshell) |
| SPECS | ZX Spectrum emulator | [SpeX](https://github.com/FrankBRetro/SpeX) |
| SpIDE | programming: C and assembler | [spasm](https://github.com/FrankBRetro/spasm) |
| STopus | file manager | [STopus](https://github.com/FrankBRetro/STopus) |
| TaskMan | task manager | [taskman](https://github.com/FrankBRetro/taskman) |
| TeXT | text editor | [TeXT](https://github.com/FrankBRetro/TeXT) |
| YCopy | copies floppy disks | [ycopy](https://github.com/FrankBRetro/ycopy) |

Only for the Mac: [SpriNTtoMac](https://github.com/FrankBRetro/SpriNTtoMac), and with it [A-UAE](https://github.com/FrankBRetro/a-uae) and
[FMUSE](https://github.com/FrankBRetro/fmuse).

## Does it damage a disk?

`make disktests`, then `tools/disk-tests.py`: several programs at once create, overwrite, rename and delete files on a disk
image in Hatari, some are killed while they write, and one partition is filled. Afterwards the script reads the image itself,
every byte of it. `tools/disk-tests.py self` damages images in 16 ways to see whether that is noticed.

## The clock

An ST or STE without a clock chip keeps the time in the keyboard, and TOS cannot write a year after 1999 there. SpriNT
does it right (`src/clock.c`), and it takes the time from an UltraSatan's clock if there is one and sets that too.
`boot/satclock.prg` does the same for plain TOS: see `boot/satclock.txt`. `acc/clock.c` is its page in the control panel,
SpriNT's or Atari's.

## Screen blanker

`boot/blanker.prg` in the AUTO folder, and its page in the control panel, `acc/blanker.c`: for the ST and STE.

## After bombs

`boot/crash.tos` writes what the TOS has kept of the last bombs into `CRASH.TXT`; a reset leaves it there. It is in the
packages.

## Testing in Hatari

`build/HATARI10.ZIP` (`tools/mkdist.py st`) is a drive C for Hatari with everything on it: `doc/HATARI.txt`.

The installer: `tools/test-installer.sh` makes two drives in `drives/installer`, C as a
machine was before and D with the package from `build/`, and starts Hatari. `fresh` begins
again, `usual FOLDER` takes a copy of a drive of yours as C; `--help` tells the rest.

`tools/installer-tests.py` does that for 16 machines with 4 MB, from an ST with TOS 1.04 to a
TT, and by itself: `auto` runs the installer in each, starts SpriNT and every program, then the
usual system again, and shows the result with pictures. `systest` runs `tests/SYSTEST.REX` there:
workspaces and their colours, all programs, and what they do. That script also runs on the real
machine: `RX SYSTEST.REX`; `SYSTEST.LOG` has the result.

On a Mac, `tools/test-st.sh` and `tools/test-falcon.sh` build SpriNT, install
it on a test drive (`drives/st`, `drives/falcon`: make your own, they are not
in the repository), start Hatari and keep the logs in `logs/`; see
`tools/hatari.sh` for the options.  In MShell there, `. c:/test.sh` runs all the
tests.  `tools/fastload.py` sets the fastload flag
on the programs in a folder.  By hand:

1. Point Hatari's GEMDOS drive at `dist/`, or copy `dist/` onto a hard disk
   image; STE, TOS 1.62 or 2.06, 4 MB.
2. Boot. The banner shows the TOS version, CPU and free memory.
3. First test with `INIT=` pointing at a simple TOS program, then switch to
   `GEM=` with your AES.
4. For trouble, set `DEBUG_LEVEL=2`, and `PREEMPT_KERNEL=NO` to rule out
   kernel preemption.

## MINT.CNF keywords

`INIT=` `GEM=` `setenv` `cd` `echo` `exec`/`run` `ren` `CON=` `PRN=` `SLICES=`
`MAXMEM=` `OLDMEM=` `DEBUG_LEVEL=` `DEBUG_DEVNO=` `MINT_VERSION=` `PREEMPT_KERNEL=`.
`sln`, `alias`, `PSEUDODRIVES`, `BIOSBUF`, `HARDSCROLL`, `MEMPROT` and
`SECURELEVEL` are recognised and reported as arriving in a later phase.

## SprWin

* **File ▸ Run program…** (Alt‑O) — pick a TOS program; it runs in a new
  VT52 window (80×25 to start with) with 200 lines of scrollback.
* **File ▸ Run with arguments…** — the same, asking for a command line.
* **Window ▸ Cycle windows** (Ctrl‑Tab) and a list of the open windows to
  bring to the top.  Run as many programs at once as the AES has windows.
* Windows can be sized and fulled.  The terminal takes the new number of
  rows and columns (the text is kept, and a taller window takes lines back
  from the scrollback); the program is told with `TIOCSWINSZ`, so it gets
  SIGWINCH and `TIOCGWINSZ` reports the new size.
* **Options ▸ Capture console** (Alt‑C) — a window that receives everything
  any process writes to the console: GEMDOS handles, `Cconout`/`Cconws` and
  BIOS `Bconout(2)`. Uses `Dcntl(SPR_CONCAP, "U:\DEV\CON", handle)`.
* Each program runs on its own pseudo terminal (`U:\PIPE\SPRWINn`), which
  is its handles 0–2 and its controlling terminal (-1): ^C, ^\ and ^Z
  raise SIGINT, SIGQUIT and SIGTSTP in its foreground group, ^S/^Q hold
  output, line editing and raw/cbreak modes work.  Arrow keys send VT52
  cursor sequences.  Closing the window sends SIGHUP.
* **Programs launched from the desktop.** SprWin creates `U:\PIPE\TOSRUN`,
  the MultiTOS/TosWin convention.  An AES that finds this pipe when asked
  to run a TOS/TTP program writes `program arguments` (or, as the MultiTOS
  AES does, `folder program arguments`) into it, one command per open or
  per line, and SprWin runs it in a new window.  XaAES does this; for
  XGEM, `shel_write` (and the desktop's launch) needs the same: open
  `U:\PIPE\TOSRUN` for writing, write the full path, a space and the
  command tail, close.  If the pipe isn't there, run the program as before.
* SprWin can also be given a program on its command line, so it can be
  installed as the desktop's application for `.TOS`/`.TTP`, or named by
  the `TOSRUN` environment variable (XaAES then runs
  `SPRWIN.PRG program arguments`).  If a SprWin is already running, the
  new one hands the program to it through the pipe and exits.
* **Options ▸ Background …** — on SpriNTtoMac, where windows are layers, one
  sees through the background of the text; the letters stay solid. This and
  the font are kept in `SPRINT\SPRWIN.CNF`.
* Alt‑W closes the top window; Alt‑Q quits (asking first if programs are
  still running).

A program that reads the keyboard directly with `Bconin(2)` (BIOS, not
GEMDOS) still reads the real keyboard rather than the window.

## Layout

```
src/        kernel (C + 68k assembler)
sprwin/     SprWin
cnf/        sample SPRINT.CNF
doc/        DESIGN.md: architecture and the re-entrancy model; manual/: the manual
acc/        ALERT.ACC, the control panel and its extensions
tests/      SPRTEST, the self test
tools/      scripts for testing in Hatari
xfs/        RAMFS.XFS, the example file system
ext2/       EXT2.XFS and E2TOOL.TTP: long file names in ext2 image files
```

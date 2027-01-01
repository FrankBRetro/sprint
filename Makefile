# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Build with the MiNT cross toolchain:
#     make                      -> src/sprint.prg  sprwin/sprwin.prg  tests/sprtest.ttp
#     make dist                 -> dist/ laid out like the boot drive
#     make CROSS=m68k-atari-mintelf-   for the ELF flavour of the toolchain

CROSS   ?= m68k-atari-mint-
CC      := $(CROSS)gcc
STRIP   := $(CROSS)strip

KCFLAGS := -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
           -fno-strict-aliasing -Wall -Wno-unused-parameter
UCFLAGS := -m68000 -O2 -fomit-frame-pointer -Wall

# start.o must come first: it is the program's entry point
KASM    := start entry switch romtrap xcall
KC      := clock main proc sched lock exec signal mem kmalloc file pipe con \
           dos bios cnf cookie mmu rom util kprintf procfs kernfs xfs shm shutdown
KOBJS   := $(addprefix src/,$(addsuffix .o,$(KASM) fpu)) \
           $(addprefix src/,$(addsuffix .o,$(KC)))

all: src/sprint.prg sprwin/sprwin.prg tests/sprtest.ttp tests/vectest.tos tests/thrtest.tos tests/thraes.prg tests/uptest.prg fullscr/fullscr.prg demos/lines.prg demos/passball.app xfs/ramfs.xfs ext2/e2tool.ttp \
     ext2/ext2.xfs accs

# ALERT.ACC, the control panel and its extensions
accs:
	$(MAKE) -C acc CROSS=$(CROSS)

src/%.o: src/%.S src/asm.h
	$(CC) $(KCFLAGS) -c $< -o $@

src/clock.o: src/usclock.h
src/%.o: src/%.c src/sprint.h src/types.h src/mintfs.h
	$(CC) $(KCFLAGS) -c $< -o $@

src/sprint.prg: $(KOBJS)
	$(CC) -m68000 -nostdlib -nostartfiles -o $@ $(KOBJS) -lgcc
	$(STRIP) $@

demos/passball.app: demos/passball.c
	$(CC) $(UCFLAGS) -s -o $@ demos/passball.c -lgem

demos/lines.prg: demos/lines.c
	$(CC) $(UCFLAGS) -s -o $@ demos/lines.c -lgem

sprwin/sprwin.prg: sprwin/sprwin.c sprwin/vt52.c sprwin/vt52.h
	$(CC) $(UCFLAGS) -o $@ sprwin/sprwin.c sprwin/vt52.c -lgem
	$(STRIP) $@

# MiNT 1.08 drivers use 16 bit int; no libc, the kernel provides services
XFSFLAGS := -mshort -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
            -fno-toplevel-reorder -fno-tree-loop-distribute-patterns -Wall

xfs/ramfs.xfs: xfs/ramfs.c src/mintfs.h
	$(CC) $(XFSFLAGS) -nostdlib -nostartfiles -o $@ xfs/ramfs.c -lgcc
	$(STRIP) $@

fullscr/fullscr.prg: fullscr/fullscr.c fullscr/sprfull.h
	$(CC) $(UCFLAGS) -o $@ fullscr/fullscr.c
	$(STRIP) $@

tests/vectest.tos: tests/vectest.c
	$(CC) $(UCFLAGS) -o $@ tests/vectest.c

THREADS = include/sprthrd.c include/sprthrd.S

tests/thrtest.tos: tests/thrtest.c $(THREADS) include/sprthrd.h
	$(CC) -m68000 -O2 -Wall -s -o $@ tests/thrtest.c $(THREADS)

tests/thraes.prg: tests/thraes.c $(THREADS) include/sprthrd.h
	$(CC) -m68000 -O2 -Wall -s -o $@ tests/thraes.c $(THREADS)

# for tools/installer-tests.py
tests/uptest.prg: tests/uptest.c
	$(CC) $(UCFLAGS) -o $@ tests/uptest.c -lgem
	$(STRIP) $@

tests/sprtest.ttp: tests/sprtest.c
	$(CC) $(UCFLAGS) -o $@ tests/sprtest.c
	$(STRIP) $@

# ext2 images on plain TOS (e2check.c includes e2core.c)
ext2/e2tool.ttp: ext2/e2tool.c ext2/e2img.c ext2/e2img.h ext2/e2check.c \
                 ext2/e2check.h ext2/e2core.c ext2/e2core.h
	$(CC) $(UCFLAGS) -o $@ ext2/e2tool.c ext2/e2img.c ext2/e2check.c
	$(STRIP) $@

ext2/ext2.xfs: ext2/ext2xfs.c ext2/e2check.c ext2/e2check.h ext2/e2core.c \
               ext2/e2core.h src/mintfs.h
	$(CC) $(XFSFLAGS) -nostdlib -nostartfiles -o $@ ext2/ext2xfs.c -lgcc
	$(STRIP) $@

# the ST's installer: SPRBOOT.PRG for AUTO, and INSTALL.PRG (made with SpIDE, ../spasm)
installer:
	$(MAKE) -C boot CC=$(CC)
	$(MAKE) -C install

# Boot drive layout, all names 8.3
dist: all
	mkdir -p dist/AUTO dist/SPRINT
	cp src/sprint.prg dist/AUTO/SPRINT.PRG
	cp sprwin/sprwin.prg dist/SPRINT/SPRWIN.PRG
	cp cnf/SPRINT.CNF dist/SPRINT/SPRINT.CNF
	cp COPYING dist/SPRINT/COPYING
	cp tests/sprtest.ttp dist/SPRINT/SPRTEST.TTP
	cp xfs/ramfs.xfs dist/SPRINT/RAMFS.XFS
	cp ext2/e2tool.ttp dist/SPRINT/E2TOOL.TTP
	cp ext2/ext2.xfs dist/SPRINT/EXT2.XFS
	mkdir -p dist/CPX
	mkdir -p dist/DEMOS
	cp demos/lines.prg dist/DEMOS/LINES.PRG
	cp demos/passball.app dist/DEMOS/PASSBALL.APP
	cp acc/alert.acc dist/ALERT.ACC
	cp acc/sprpanel.acc dist/SPRPANEL.ACC
	cp acc/launch.acc dist/LAUNCH.ACC
	cp acc/launch.icn dist/LAUNCH.ICN
	cp acc/general.cpx dist/CPX/GENERAL.CPX
	cp acc/sound.cpx dist/CPX/SOUND.CPX
	cp acc/serial.cpx dist/CPX/SERIAL.CPX
	cp acc/window.cpx dist/CPX/WINDOW.CPX
	cp acc/sprint.cpx dist/CPX/SPRINT.CPX
	cp acc/screens.cpx dist/CPX/SCREENS.CPX
	cp acc/motion.cpx dist/CPX/MOTION.CPX
	cp acc/programs.cpx dist/CPX/PROGRAMS.CPX
	cp acc/themes.cpx dist/CPX/THEMES.CPX
	cp acc/clock.cpx dist/CPX/CLOCK.CPX
	cp acc/blanker.cpx dist/CPX/BLANKER.CPX

clean:
	$(MAKE) -C acc clean
	$(MAKE) -C boot clean
	$(MAKE) -C install clean
	rm -f src/*.o src/sprint.prg sprwin/*.o sprwin/sprwin.prg tests/sprtest.ttp tests/vectest.tos tests/thrtest.tos tests/thraes.prg tests/uptest.prg fullscr/fullscr.prg demos/lines.prg demos/passball.app xfs/ramfs.xfs ext2/e2tool.ttp ext2/ext2.xfs
	rm -rf dist

# for tools/disk-tests.py: a disk driver that knows only its images, and the program that works on them
disktests: tests/acsidrv.prg tests/disktest.prg src/sprint.prg ext2/ext2.xfs
tests/acsidrv.prg: tests/acsidrv.c src/usclock.h
	$(CC) -m68000 -Os -Wall -Wno-unused-function -fomit-frame-pointer -fno-strict-aliasing -nostdlib -nostartfiles -ffreestanding -s -o $@ tests/acsidrv.c -lgcc
tests/disktest.prg: tests/disktest.c
	$(CC) $(UCFLAGS) -fno-strict-aliasing -s -o $@ tests/disktest.c

.PHONY: disktests all accs dist installer clean

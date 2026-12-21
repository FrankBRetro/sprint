# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Frank C. Bullen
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
KC      := main proc sched lock exec signal mem kmalloc file pipe con \
           dos bios cnf cookie mmu rom util kprintf procfs kernfs xfs shm
KOBJS   := $(addprefix src/,$(addsuffix .o,$(KASM) fpu)) \
           $(addprefix src/,$(addsuffix .o,$(KC)))

all: src/sprint.prg sprwin/sprwin.prg tests/sprtest.ttp xfs/ramfs.xfs

src/%.o: src/%.S src/asm.h
	$(CC) $(KCFLAGS) -c $< -o $@

src/%.o: src/%.c src/sprint.h src/types.h src/mintfs.h
	$(CC) $(KCFLAGS) -c $< -o $@

src/sprint.prg: $(KOBJS)
	$(CC) -m68000 -nostdlib -nostartfiles -o $@ $(KOBJS) -lgcc
	$(STRIP) $@

sprwin/sprwin.prg: sprwin/sprwin.c sprwin/vt52.c sprwin/vt52.h
	$(CC) $(UCFLAGS) -o $@ sprwin/sprwin.c sprwin/vt52.c -lgem
	$(STRIP) $@

# MiNT 1.08 drivers use 16 bit int; no libc, the kernel provides services
XFSFLAGS := -mshort -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
            -fno-toplevel-reorder -fno-tree-loop-distribute-patterns -Wall

xfs/ramfs.xfs: xfs/ramfs.c src/mintfs.h
	$(CC) $(XFSFLAGS) -nostdlib -nostartfiles -o $@ xfs/ramfs.c -lgcc
	$(STRIP) $@

tests/sprtest.ttp: tests/sprtest.c
	$(CC) $(UCFLAGS) -o $@ tests/sprtest.c
	$(STRIP) $@

# Boot drive layout, all names 8.3
dist: all
	mkdir -p dist/AUTO dist/SPRINT
	cp src/sprint.prg dist/AUTO/SPRINT.PRG
	cp sprwin/sprwin.prg dist/SPRINT/SPRWIN.PRG
	cp cnf/SPRINT.CNF dist/SPRINT/SPRINT.CNF
	cp COPYING dist/SPRINT/COPYING
	cp tests/sprtest.ttp dist/SPRINT/SPRTEST.TTP
	cp xfs/ramfs.xfs dist/SPRINT/RAMFS.XFS

clean:
	rm -f src/*.o src/sprint.prg sprwin/*.o sprwin/sprwin.prg tests/sprtest.ttp xfs/ramfs.xfs
	rm -rf dist

.PHONY: all dist clean

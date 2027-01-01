# SPRBOOT.PRG: see sprboot.c; SATCLOCK.PRG: see satclock.c.  Copyright (C) 2026 Francis C Bullen, GNU GPL v2 or later
CC = m68k-atari-mint-gcc
all: sprboot.prg satclock.prg blanker.prg crash.tos
sprboot.prg: sprboot.c
	$(CC) -m68000 -Os -Wall -fomit-frame-pointer -nostdlib -nostartfiles -ffreestanding -s -o $@ sprboot.c -lgcc
satclock.prg: satclock.c ../src/usclock.h
	$(CC) -m68000 -Os -Wall -fomit-frame-pointer -fno-strict-aliasing -nostdlib -nostartfiles -ffreestanding -s -o $@ satclock.c -lgcc
blanker.prg: blanker.c blanker.h
	$(CC) -m68000 -Os -Wall -fomit-frame-pointer -fno-strict-aliasing -nostdlib -nostartfiles -ffreestanding -s -o $@ blanker.c -lgcc
crash.tos: crash.c
	$(CC) -m68000 -Os -Wall -fomit-frame-pointer -fno-strict-aliasing -nostdlib -nostartfiles -ffreestanding -s -o $@ crash.c -lgcc
clean:
	rm -f sprboot.prg satclock.prg blanker.prg crash.tos

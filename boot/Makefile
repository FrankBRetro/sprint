# SPRBOOT.PRG: see sprboot.c.  Copyright (C) 2026 Francis C Bullen, GNU GPL v2 or later
CC = m68k-atari-mint-gcc
sprboot.prg: sprboot.c
	$(CC) -m68000 -Os -Wall -fomit-frame-pointer -nostdlib -nostartfiles -ffreestanding -s -o $@ sprboot.c -lgcc
clean:
	rm -f sprboot.prg

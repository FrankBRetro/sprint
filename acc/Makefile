# The small accessories and the control panel's extensions (no C library)
# Called by the main Makefile, or: make -C acc CROSS=m68k-atari-mint-
CROSS   ?= m68k-atari-mint-
CC      := $(CROSS)gcc
STRIP   := $(CROSS)strip
CFLAGS  := -mshort -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
           -fno-tree-loop-distribute-patterns -fno-strict-aliasing -ffixed-d2 -ffixed-a2 -Wall
LINK     = $(CC) $(CFLAGS) -nostdlib -nostartfiles

all: alert.acc sprpanel.acc general.cpx

alert.acc: start.S traps.S gem.c gem.h alert.c
	$(LINK) -DSTACKSIZE=2048 -o $@ start.S traps.S gem.c alert.c -lgcc
	$(STRIP) $@

sprpanel.acc: start.S traps.S gem.c gem.h panel.c cpx.h
	$(LINK) -DSTACKSIZE=8192 -o $@ start.S traps.S gem.c panel.c -lgcc
	$(STRIP) $@

# SAVESIZE: room for the settings that Save writes into the file
general.cpx: cpxstart.S traps.S gem.c gem.h cpx.h general.c general.txt mkcpx.py
	$(LINK) -DSAVESIZE=14 -o general.prg cpxstart.S traps.S gem.c general.c -lgcc
	$(STRIP) general.prg
	python3 mkcpx.py general.prg $@ SGEN General "General Setup" general.txt
	rm -f general.prg

clean:
	rm -f alert.acc sprpanel.acc general.cpx general.prg

.PHONY: all clean

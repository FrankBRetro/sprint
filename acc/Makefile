# The small accessories and the control panel's extensions (no C library)
# Called by the main Makefile, or: make -C acc CROSS=m68k-atari-mint-
CROSS   ?= m68k-atari-mint-
CC      := $(CROSS)gcc
STRIP   := $(CROSS)strip
CFLAGS  := -mshort -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
           -fno-tree-loop-distribute-patterns -fno-strict-aliasing -ffixed-d2 -ffixed-a2 -Wall
LINK     = $(CC) $(CFLAGS) -nostdlib -nostartfiles

CPX      = general.cpx sound.cpx serial.cpx window.cpx sprint.cpx screens.cpx

all: alert.acc sprpanel.acc $(CPX)

alert.acc: start.S traps.S gem.c gem.h alert.c
	$(LINK) -DSTACKSIZE=2048 -o $@ start.S traps.S gem.c alert.c -lgcc
	$(STRIP) $@

sprpanel.acc: start.S traps.S gem.c gem.h panel.c cpx.h
	$(LINK) -DSTACKSIZE=8192 -o $@ start.S traps.S gem.c panel.c -lgcc
	$(STRIP) $@

# the extensions.  SAVESIZE: room for the settings that Save writes into the file
CPXSRC   = cpxstart.S traps.S gem.c kit.c
CPXDEP   = $(CPXSRC) gem.h cpx.h kit.h mkcpx.py

general.cpx: SAVESIZE = 14
general.cpx: CPXHEAD = SGEN General "General Setup"
sound.cpx: SAVESIZE = 24
sound.cpx: CPXHEAD = SSND Sound "Sound Setup"
serial.cpx: SAVESIZE = 30
serial.cpx: CPXHEAD = SSER Serial "Serial Ports"
window.cpx: SAVESIZE = 78
window.cpx: CPXHEAD = SWIN Window "Window Colours"
sprint.cpx: SAVESIZE = 8
sprint.cpx: CPXHEAD = SSPR SpriNT "SpriNT Setup"
screens.cpx: SAVESIZE = 10
screens.cpx: CPXHEAD = SSCR Screens "Screens"

%.cpx: %.c %.txt $(CPXDEP)
	$(LINK) -DSAVESIZE=$(SAVESIZE) -o $*.prg $(CPXSRC) $*.c -lgcc
	$(STRIP) $*.prg
	python3 mkcpx.py $*.prg $@ $(CPXHEAD) $*.txt
	rm -f $*.prg

clean:
	rm -f alert.acc sprpanel.acc $(CPX) *.prg

.PHONY: all clean

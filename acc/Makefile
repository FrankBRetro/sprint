# The small accessories and the control panel's extensions (no C library)
# Called by the main Makefile, or: make -C acc CROSS=m68k-atari-mint-
CROSS   ?= m68k-atari-mint-
CC      := $(CROSS)gcc
STRIP   := $(CROSS)strip
CFLAGS  := -mshort -m68000 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin \
           -fno-tree-loop-distribute-patterns -fno-strict-aliasing -ffixed-d2 -ffixed-a2 -Wall
LINK     = $(CC) $(CFLAGS) -nostdlib -nostartfiles

CPX      = general.cpx sound.cpx serial.cpx window.cpx sprint.cpx screens.cpx motion.cpx programs.cpx themes.cpx clock.cpx blanker.cpx

all: alert.acc launch.acc maclaunch.acc sprpanel.acc macpanel.acc procbar.acc pulse.app gpupulse.app $(CPX)

alert.acc: start.S traps.S gem.c gem.h alert.c
	$(LINK) -DSTACKSIZE=2048 -o $@ start.S traps.S gem.c alert.c -lgcc
	$(STRIP) $@

# the installed applications in groups; as LAUNCH.PRG it takes the place of the desktop
launch.acc: start.S traps.S gem.c gem.h launch.c
	$(LINK) -Os -DSTACKSIZE=3072 -o $@ start.S traps.S gem.c launch.c -lgcc
	$(STRIP) $@

# SpriNTtoMac's (LAUNCH.ACC there): wallpaper, icons in SVG
MACDOCK = dock.c sprshape.c draw.c
maclaunch.acc: start.S traps.S gem.c gem.h draw.h dock.h sprshape.h launch.c $(MACDOCK)
	$(LINK) -Os -DMAC -DSTACKSIZE=8192 -o $@ start.S traps.S gem.c launch.c $(MACDOCK) -lgcc
	$(STRIP) $@

sprpanel.acc: start.S traps.S gem.c gem.h panel.c cpx.h kit.h look.h
	$(LINK) -DSTACKSIZE=8192 -o $@ start.S traps.S gem.c panel.c -lgcc
	$(STRIP) $@

# the same with SpIDE's looks, for SpriNTtoMac (sprpanel.acc there): look.h
macpanel.acc: start.S traps.S gem.c gem.h panel.c cpx.h kit.h look.c look.h looks/looks.c looks/formlow.h
	$(LINK) -DLOOKS=1 -Ilooks -DSTACKSIZE=8192 -o $@ start.S traps.S gem.c panel.c look.c looks/looks.c -lgcc
	$(STRIP) $@

# the meters, for SpriNTtoMac
DRAW     = start.S traps.S gem.c draw.c
procbar.acc: $(DRAW) gem.h draw.h procbar.c
	$(LINK) -DSTACKSIZE=8192 -o $@ $(DRAW) procbar.c -lgcc
	$(STRIP) $@

pulse.app: $(DRAW) gem.h draw.h pulse.c
	$(LINK) -DSTACKSIZE=8192 -o $@ $(DRAW) pulse.c -lgcc
	$(STRIP) $@

gpupulse.app: $(DRAW) gem.h draw.h pulse.c
	$(LINK) -DGPU -DSTACKSIZE=8192 -o $@ $(DRAW) pulse.c -lgcc
	$(STRIP) $@

# the extensions.  SAVESIZE: room for the settings that Save writes into the file
CPXSRC   = cpxstart.S traps.S gem.c kit.c
CPXDEP   = $(CPXSRC) gem.h cpx.h kit.h look.h mkcpx.py

general.cpx: SAVESIZE = 14
general.cpx: CPXHEAD = SGEN General "General Setup"
sound.cpx: SAVESIZE = 24
sound.cpx: CPXHEAD = SSND Sound "Sound Setup"
serial.cpx: SAVESIZE = 30
serial.cpx: CPXHEAD = SSER Serial "Serial Ports"
window.cpx: SAVESIZE = 78
window.cpx: CPXHEAD = SWIN Window "Window Colours"
sprint.cpx: SAVESIZE = 10
sprint.cpx: CPXHEAD = SSPR SpriNT "SpriNT Setup"
screens.cpx: SAVESIZE = 20
screens.cpx: CPXHEAD = SSCR Screens "Screens"
motion.cpx: SAVESIZE = 14
motion.cpx: CPXHEAD = SMOT Motion "Moving Windows"
programs.cpx: SAVESIZE = 4
programs.cpx: CPXHEAD = SPRO Programs "Programs"
themes.cpx: SAVESIZE = 10
themes.cpx: CPXHEAD = STHM Themes "Themes"
blanker.cpx: SAVESIZE = 6
blanker.cpx: CPXHEAD = SBLK Blanker "Screen Blanker"
blanker.cpx: ../boot/blanker.h ../boot/blanker.prg
../boot/blanker.prg: ../boot/blanker.c ../boot/blanker.h
	$(MAKE) -C ../boot CC=$(CC) blanker.prg
clock.cpx: SAVESIZE = 2
clock.cpx: CPXHEAD = SCLK Clock "Clock"
clock.cpx: ../src/usclock.h ../boot/satclock.prg
../boot/satclock.prg: ../boot/satclock.c ../src/usclock.h
	$(MAKE) -C ../boot CC=$(CC) satclock.prg

%.cpx: %.c %.txt $(CPXDEP)
	$(LINK) -DSAVESIZE=$(SAVESIZE) -o $*.prg $(CPXSRC) $*.c -lgcc
	$(STRIP) $*.prg
	python3 mkcpx.py $*.prg $@ $(CPXHEAD) $*.txt
	rm -f $*.prg

clean:
	rm -f alert.acc launch.acc maclaunch.acc sprpanel.acc macpanel.acc procbar.acc pulse.app gpupulse.app $(CPX) *.prg

.PHONY: all clean

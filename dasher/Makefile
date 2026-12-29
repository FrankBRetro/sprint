# Dasher for the ST: needs gcc for the 68000 and gemlib (GEMLIB=its include folder, GEML=its library's)
GEMLIB ?= /tmp/gl/gemlib
GEML ?= /tmp/gem
DASHER.PRG: dasher.c
	m68k-atari-mint-gcc -m68000 -Os -Wall -s -I$(GEMLIB) dasher.c -o $@ -L$(GEML) -lgem

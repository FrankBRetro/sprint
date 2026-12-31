# the program that mkdist.py puts in front of each package: make LIBCMINI=... GEM=...
CC = m68k-atari-mint-gcc
LIBCMINI ?= /opt/libcmini
GEM ?=
CFLAGS = -m68000 -O2 -fomit-frame-pointer -Wall -I$(LIBCMINI)/include $(if $(GEM),-I$(GEM))
LDFLAGS = -nostdlib -s $(LIBCMINI)/lib/crt0.o
LIBS = $(if $(GEM),-L$(GEM)) -L$(LIBCMINI)/lib -lgem -lcmini -lgcc -lcmini

SFX.PRG: sfx.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIBS)

# Dasher for the ST: needs gcc for the 68000 and gemlib (GEMLIB=its include folder, GEML=its library's), and
# SpIDE's library for the blitter (SPIDELIB=)
GEMLIB ?= /tmp/gl/gemlib
GEML ?= /tmp/gem
SPIDELIB ?= ../../spasm/lib
GCC = m68k-atari-mint-gcc
DASHER.PRG: dasher.c blit_c.o blit_s.o
	$(GCC) -m68000 -Os -Wall -s -I$(GEMLIB) -idirafter $(SPIDELIB) dasher.c blit_c.o blit_s.o -o $@ -L$(GEML) -lgem
blit_c.o: $(SPIDELIB)/blit.c $(SPIDELIB)/blit.h tos.h
	$(GCC) -m68000 -Os -I. -idirafter $(SPIDELIB) -c $< -o $@
# the same source for gcc's assembler: there a local label is known in the whole file,
# and its variables are in dasher.c
blit_s.o: $(SPIDELIB)/blit.s
	sed -E '/^; ---- the processor/,$$ s/(^|[^a-zA-Z0-9_)])\.([a-z])/\1.pp\2/g; /^\tsection/d; /^__blit_.*ds\.l/d; s/xdef\t(__blit_list.*__blit_cache),/xref\t\1\n\txdef\t/' $< > blit.tmp
	m68k-atari-mint-as -m68030 -M blit.tmp -o $@
	rm -f blit.tmp
clean:
	rm -f blit_c.o blit_s.o blit.tmp

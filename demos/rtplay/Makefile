# RTPlay - Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE)
#
#   make            RTPLAY.PRG, for a 68000: STE, TT, Falcon and SpriNTtoMac
#   make clean
#
# It is a SpIDE project, built with spcc and spasm from the spasm project beside this repository (SPASM to change that).

SPASM  ?= ../../../spasm
BIN     = $(abspath $(SPASM))/bin
LIB     = $(abspath $(SPASM))/lib
SRC     = $(wildcard *.C *.H *.S) RTPLAY.PRJ
STACK   = 8192
SPIDE_CPU = 68000
SPIDE     = RTPLAY.PRG

all: $(SPIDE)

# as build-all.sh of package-scripts asks for it
spide: $(SPIDE)

$(SPIDE): $(SRC) $(wildcard $(LIB)/*.c $(LIB)/*.h $(LIB)/*.s)
	@$(MAKE) -s -C $(SPASM) tools library
	$(BIN)/spform "-L$(LIB)" RTPLAY.PRJ
	$(BIN)/spcc -quiet @BUILD.RSP -m$(SPIDE_CPU)
	$(BIN)/spasm -quiet -nosym -DSTACK=$(STACK) -Ftos -tos-flags=7 -o $@ BUILD.S
	@rm -f BUILD.S BUILD.RSP
	@ls -l $@

clean:
	rm -rf RTPLAY.PRG BUILD.S BUILD.RSP build

.PHONY: all spide clean

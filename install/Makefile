# INSTALL.PRG, a SpIDE project.  Copyright (C) 2026 Francis C Bullen, GNU GPL v2 or later
# It needs only the spasm project beside this one (SPASM to change that) and a C compiler.
SPASM  ?= ../../spasm
BIN     = $(abspath $(SPASM))/bin
LIB     = $(abspath $(SPASM))/lib
SRC     = $(wildcard *.C *.H *.FRM *.PRJ *.IMG) $(wildcard ../ext2/e2core.* ../ext2/e2check.* ../ext2/e2img.*)

INSTALL.PRG: $(SRC) $(wildcard $(LIB)/*.c $(LIB)/*.h)
	@$(MAKE) -s -C $(SPASM) tools library
	@mkdir -p build
	@cp $(SRC) build/
	cd build && $(BIN)/spform "-L$(LIB)" INSTALL.PRJ
	cd build && $(BIN)/spcc @BUILD.RSP
	$(BIN)/spasm -quiet -nosym -DSTACK=16384 -Ftos -tos-flags=7 -o $@ build/BUILD.S
	@ls -l $@

clean:
	rm -rf build INSTALL.PRG

# Staple-y on the ST: STAPLEY.PRG, made with SpIDE's compiler (the project spasm beside sprint, SPASM to change that)
SPASM  ?= ../../../spasm
BIN     = $(abspath $(SPASM))/bin
LIB     = $(abspath $(SPASM))/lib
SRC     = $(wildcard *.C *.S *.H *.FRM *.BIN) STAPLEY.PRJ

STAPLEY.PRG: $(SRC)
	@$(MAKE) -s -C $(SPASM) tools library
	@mkdir -p build
	@cp $(SRC) build/
	cd build && $(BIN)/spform "-L$(LIB)" -without=hints,looks,glass,svg,themes STAPLEY.PRJ
	cd build && $(BIN)/spcc -m68000 @BUILD.RSP
	@# tos-flags=1: into ST RAM, where the blitter sees his pictures
	cd build && $(BIN)/spasm -quiet -nosym -DSTACK=24576 -Ftos -tos-flags=1 -o ../$@ BUILD.S
	@ls -l $@

clean:
	rm -rf build STAPLEY.PRG
.PHONY: clean

#!/bin/sh
# mkart.sh: makes ../ART.BIN, ../FONT.BIN and ../ART.H from the Mac version's 3D Staple-y (cc, python3 with Pillow and numpy).
# MAC: where SpriNTtoMac is; AES: the new AES, for EmuTOS's font. Only needed when he shall look different
set -e
cd "$(dirname "$0")"
MAC=${MAC:-../../../../SpriNTtoMac}; AES=${AES:-../../../../new-aes/emutos-standalone-desktop}
W=$(mktemp -d); mkdir -p $W/demos $W/sprgl $W/stapley
cp stub.h $W/sprgl/sprgl.h; cp $MAC/apps/stapley/body.c $MAC/apps/stapley/stapley.h $W/stapley/
printf '#include <math.h>\n#include <stdlib.h>\n#define FPU(n,o) static inline double n(double x) { return log(x); }\n' > $W/demos/fpu.h
cc -O2 -w -I$W -o $W/r gl.c $W/stapley/body.c -lm
A=$(pwd); (cd $W; ./r 250 200 1 < "$A/poses.txt")
python3 mkart.py $W "$AES/bios/fnt_st_8x8.c" $1
python3 mksound.py
rm -rf $W

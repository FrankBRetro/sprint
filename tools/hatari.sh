#!/bin/bash
# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# hatari.sh - build SpriNT, install it on a test drive, run Hatari.
#
# The test drives belong to this project: drives/falcon (falcon, tt) and
# drives/st (st, ste) and drives/emutos (emutos).  They hold other people's software: never commit them.
#
#   tools/hatari.sh [falcon|tt|ste|st|emutos] [options] [-- extra Hatari options]
#
#   falcon    68030, TOS 4.04, 14 MB, RGB monitor (default)
#   tt        68030, 10 MB (EmuTOS unless TT_ROM is set)
#   ste       68000, TOS 2.06, 4 MB: check nothing regressed
#   st        the same as a plain ST
#   emutos    STE, 4 MB, with the multitasking AES of an EmuTOS ROM
#
#   mint      run MultiTOS's MiNT instead of SpriNT, to compare: with emutos, or
#             on a drive with our own AES (GEM/GEMAES.SYS)
#   vga       Falcon with a VGA monitor instead of RGB
#   nommu     68030 MMU emulation off (it is on by default)
#   nobuild   install and run what is already built
#   asis      don't build or install: run the drive as it is
#   notrace   don't log CPU exceptions (faster)
#   debug     SpriNT logs every GEMDOS call (DEBUG_LEVEL=3; slow)
#
# Can be overridden from the environment:
#   DRIVE HATARI ROMS FALCON_ROM TT_ROM STE_ROM EMUTOS_ROM CROSSBIN
#   COUNTRY (emutos: keyboard and language, default uk)

set -u
top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
ROMS=${ROMS:-$HOME/bin/emulator/Atari/ROMS}
FALCON_ROM=${FALCON_ROM:-$ROMS/TOS404.IMG}
TT_ROM=${TT_ROM:-$ROMS/etos512k.img}
STE_ROM=${STE_ROM:-$ROMS/tos206uk.img}
EMUTOS_ROM=${EMUTOS_ROM:-$top/../new-aes/emutos-standalone-desktop/split/aes-only/etos1024k.img}
CROSSBIN=${CROSSBIN:-/opt/cross-mint/bin}

die() { echo "hatari.sh: $*" >&2; exit 1; }

machine=falcon monitor=rgb mmu=on build=1 install=1 trace=1 level=1 kernel=sprint
while [ $# -gt 0 ]; do
    case $1 in
    falcon|tt|ste|st|emutos) machine=$1 ;;
    mint)    kernel=mint; build=0; install=0 ;;
    nommu)   mmu=off ;;
    vga|rgb) monitor=$1 ;;
    nobuild) build=0 ;;
    asis)    build=0; install=0 ;;
    notrace) trace=0 ;;
    debug)   level=3 ;;
    --)      shift; break ;;
    \#*)     set --; break ;;       # zsh passes pasted comments on as arguments
    -h|--help|help) sed -n '/^#   tools/,/^#   DRIVE/p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *)       die "unknown option '$1' (try --help)" ;;
    esac
    shift
done

if [ -z "${HATARI:-}" ]; then
    for h in /Applications/Hatari.app/Contents/MacOS/Hatari \
             /Applications/Hatari.app/Contents/MacOS/hatari; do
        [ -x "$h" ] && HATARI=$h && break
    done
fi
[ -x "${HATARI:-}" ] || die "can't find Hatari; set HATARI=/path/to/hatari"

case $machine in
falcon) rom=$FALCON_ROM
        set -- --machine falcon --cpulevel 3 --addr24 off --mmu $mmu \
               --memsize 14 --monitor $monitor --dsp none --fpu 68882 "$@" ;;
tt)     rom=$TT_ROM
        set -- --machine tt --cpulevel 3 --addr24 off --mmu $mmu \
               --memsize 10 --ttram 0 --monitor vga --fpu 68882 "$@" ;;
ste|st|emutos)
        rom=$STE_ROM; mmu=off; model=$machine
        [ $machine = emutos ] && rom=$EMUTOS_ROM model=ste
        set -- --machine $model --cpulevel 0 --addr24 on --mmu off \
               --memsize 4 --monitor rgb --fpu none "$@" ;;
esac
case $machine in
emutos) DRIVE=${DRIVE:-$top/drives/emutos} ;;
st*) DRIVE=${DRIVE:-$top/drives/st} ;;
*)   DRIVE=${DRIVE:-$top/drives/falcon} ;;
esac
[ -f "$rom" ] || die "no ROM image: $rom"

# a multi-language EmuTOS ROM does not say which keyboard it expects: without
# this Hatari takes a German one, and "-" becomes "/"
if [ $machine = emutos ]; then
    set -- --country "${COUNTRY:-uk}" "$@"
fi
[ -d "$DRIVE/AUTO" ] || die "no AUTO folder on $DRIVE"
if [ $kernel = mint ]; then
    [ $machine = emutos ] || [ -f "$DRIVE/GEM/GEMAES.SYS" ] ||
        die "mint only works with emutos, or with GEM/GEMAES.SYS on the drive"
    # Atari's, so it is only kept on drives/emutos
    mintnp=$DRIVE/MULTITOS/MINTNP.PRG
    [ -f "$mintnp" ] || mintnp=$top/drives/emutos/MULTITOS/MINTNP.PRG
    [ -f "$mintnp" ] || die "no $mintnp"
fi

cd "$top" || exit 1
[ $mmu = on ] && m=mmu || m=nommu
[ $kernel = mint ] && m=mint
log=$top/logs/$(date +%Y%m%d-%H%M%S)-$machine-$m
mkdir -p "$log" || exit 1

if [ $build = 1 ]; then
    echo "Building (log: $log/build.log)"
    PATH=$CROSSBIN:$PATH make dist >"$log/build.log" 2>&1 || {
        tail -30 "$log/build.log"
        die "build failed; nothing installed"
    }
    grep -i warning "$log/build.log"
fi

if [ $install = 1 ]; then
    for f in src/sprint.prg sprwin/sprwin.prg tests/sprtest.ttp xfs/ramfs.xfs; do
        [ -f $f ] || die "$f is not built"
    done
    new=$(find src -name '*.[chS]' -newer src/sprint.prg)
    [ -z "$new" ] || die "src/sprint.prg is older than:" $new "- run without nobuild"
    cp src/sprint.prg "$DRIVE/AUTO/SPRINT.PRG" &&
    cp sprwin/sprwin.prg "$DRIVE/SPRINT/SPRWIN.PRG" &&
    cp tests/sprtest.ttp "$DRIVE/sprtest.ttp" &&
    cp xfs/ramfs.xfs "$DRIVE/SPRINT/ramfs.xfs" || die "install failed"
    [ ! -f ext2/e2tool.ttp ] || cp ext2/e2tool.ttp "$DRIVE/e2tool.ttp" || die "install failed"
    cp tools/test.sh tools/speed.sh "$DRIVE/" || die "install failed"
    [ ! -f ext2/ext2.xfs ] || cp ext2/ext2.xfs "$DRIVE/SPRINT/ext2.xfs" || die "install failed"
    # our own accessories, only on the drive without MultiTOS (and XControl)
    if [ -f "$DRIVE/GEM/GEMAES.SYS" ] && [ -f acc/sprpanel.acc ]; then
        mkdir -p "$DRIVE/CPX" &&
        cp acc/alert.acc "$DRIVE/ALERT.ACC" &&
        cp acc/sprpanel.acc "$DRIVE/SPRPANEL.ACC" || die "install failed"
        # not over the settings that were saved in it
        for c in general:GENERAL sound:SOUND serial:SERIAL window:WINDOW; do
            to="$DRIVE/CPX/${c#*:}.CPX"
            [ ! -f "acc/${c%:*}.cpx" ] || [ "$to" -nt "acc/${c%:*}.cpx" ] ||
                cp "acc/${c%:*}.cpx" "$to" || die "install failed"
        done
    fi
fi

# the kernel in the AUTO folder of drives where it can be chosen: SpriNT or
# MultiTOS's MiNT
if [ $machine = emutos ] || [ -f "$DRIVE/GEM/GEMAES.SYS" ]; then
    if [ $kernel = mint ]; then
        rm -f "$DRIVE/AUTO/SPRINT.PRG"
        cp "$mintnp" "$DRIVE/AUTO/MINTNP.PRG" || die "can't install MiNT"
        if [ $machine != emutos ]; then
            mkdir -p "$DRIVE/MULTITOS" &&
            { tr -d '\r' <"$DRIVE/SPRINT/SPRINT.CNF" | grep '^setenv'
              echo 'GEM=c:\gem\gemaes.sys'
            } | sed "s/\$/$(printf '\r')/" >"$DRIVE/MULTITOS/MINT.CNF" ||
                die "can't write MINT.CNF"
        fi
    else
        rm -f "$DRIVE/AUTO/MINTNP.PRG"
        [ -f "$DRIVE/AUTO/SPRINT.PRG" ] || cp src/sprint.prg "$DRIVE/AUTO/SPRINT.PRG" ||
            die "can't install SpriNT"
    fi
fi

# the desktop that was built together with that ROM
if [ $machine = emutos ] && [ -f "${EMUTOS_ROM%/*}/../EMUDESK.PRG" ]; then
    cp "${EMUTOS_ROM%/*}/../EMUDESK.PRG" "$DRIVE/EMUDESK.PRG" || die "can't install EMUDESK.PRG"
fi

# DEBUG_LEVEL is the one line of SPRINT.CNF this script changes
cnf=$DRIVE/SPRINT/SPRINT.CNF
if [ -f "$cnf" ]; then
    sed "s/^DEBUG_LEVEL=[0-9]*/DEBUG_LEVEL=$level/" "$cnf" >"$log/SPRINT.CNF" &&
    [ -s "$log/SPRINT.CNF" ] && cp "$log/SPRINT.CNF" "$cnf" || die "can't update $cnf"
fi

[ $trace = 1 ] && set -- --trace cpu_exception --trace-file "$log/trace.txt" "$@"
set -- --tos "$rom" --harddrive "$DRIVE" --gemdos-drive C \
       --fast-boot on --conout 2 --log-file "$log/hatari.log" --confirm-quit off "$@"

{
    echo "machine $machine, monitor $monitor (Falcon only), mmu $mmu, rom $rom"
    echo "kernel: $(ls -l "$DRIVE"/AUTO/*.PRG)"
    printf '%q ' "$HATARI" "$@"; echo
} >"$log/run.txt"
cat "$log/run.txt"
echo "Screen text appears below and in $log/console.txt"
touch "$log/.start"
"$HATARI" "$@" 2>&1 | tee "$log/console.txt"
echo "exit status ${PIPESTATUS[0]}" | tee -a "$log/run.txt"

# keep any logs SpriNT, sprtest or the AES tests wrote during this run
find "$DRIVE" -maxdepth 2 \( -iname '*.log' -o -iname 'aes*.txt' \) -newer "$log/.start" -exec cp -p {} "$log/" \;
rm -f "$log/.start"
echo "Logs are in $log"

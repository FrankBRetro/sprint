#!/bin/sh
# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
#
# test-installer.sh - try INSTALL.PRG in Hatari, on two drives of its own:
#   drives/installer/C   somebody's usual system, as it was before
#   drives/installer/D   the packages that unpack themselves: D:\SPR10ST.PRG (or SPR10TT) is the system, the others are
#                        the extras, for afterwards.  Or D:\SPR10ST, all of it, with "folder"
#
#   tools/test-installer.sh [st|ste|falcon|tt] [alt MB] [fresh] [usual FOLDER] [folder] [make] [-- extra Hatari options]
#
#   ste          STE, 4 MB, TOS 2.06, with the ST package (default); st: a plain ST
#   falcon       Falcon, 14 MB, TOS 4.04, with the TT and Falcon package
#   tt           TT, 8 MB of ST RAM and 16 MB of TT RAM, the same package.  With EmuTOS from
#                drives/etos512k.img, unless TT_ROM says something else.  (TOS 3.06 crashes in its own
#                desktop in Hatari; once SpriNT is installed, TT_ROM=...tos36.rom works)
#   alt MB       so much alternative RAM: TT and Falcon.  0: none
#   fresh        begin again: both drives as before the installation
#   usual FOLDER as fresh, with a copy of that drive as C (one with MultiTOS, for example)
#   folder       the package as a folder that is unpacked already, not the one that unpacks itself
#   make         only make the drives, do not start Hatari
#
# The first time the package starts by itself, and then INSTALL.PRG.  Once it has put SPRBOOT.PRG into AUTO, the
# machine starts as a real one would.  The packages come from build/ST and build/TT (tools/mkdist.py st, tt);
# a newer one replaces the one on D, and C stays: that is how to test an update.  For an
# update start D:\SPR10ST.PRG yourself, from the desktop.
#
# Hatari starts what is in AUTO in the order of the alphabet, not of the directory, so
# there a MINT.PRG comes before SPRBOOT.PRG whatever the installer does.  With "usual"
# it gets another name (ZMINT.PRG); a real disk does not need that.
#
# Each kind of machine has its own drives: drives/installer (ST, STE) and drives/instfalc, drives/insttt.
#
# HATARI, ROMS, STE_ROM, FALCON_ROM and TT_ROM: as in hatari.sh
top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
ROMS=${ROMS:-$HOME/bin/emulator/Atari/ROMS}
die() { echo "test-installer.sh: $*" >&2; exit 1; }

machine=ste fresh=0 usual= only=0 alt= sfx=1
while [ $# -gt 0 ]; do
    case $1 in
    st|ste|falcon|tt) machine=$1 ;;
    alt)    shift; alt=$1 ;;
    fresh)  fresh=1 ;;
    usual)  shift; usual=$1; fresh=1; [ -d "$usual" ] || die "no such folder: $usual" ;;
    make)   only=1 ;;
    folder) sfx=0 ;;
    --)     shift; break ;;
    -h|--help|help) sed -n '/^#   tools/,/^# HATARI/p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *)      die "unknown option '$1' (try --help)" ;;
    esac
    shift
done
case $machine in
falcon) pack=SPR10TT; kind=TT; name=instfalc; alt=${alt:-0} ;;
tt)     pack=SPR10TT; kind=TT; name=insttt; alt=${alt:-16} ;;
*)      pack=SPR10ST; kind=ST; name=installer
        [ -z "$alt" ] || die "alt is for the TT and Falcon: Hatari has none for a 68000" ;;
esac
here=$top/drives/$name
[ -f "$top/build/$pack/INSTALL.PRG" ] || die "no build/$pack with INSTALL.PRG: python3 tools/mkdist.py (st or tt)"

if [ $fresh = 1 ] && [ -d "$here" ]; then
    rm -rf "$top/drives/${name:?}" || die "cannot remove the old drives"
fi
if [ ! -d "$here/C" ]; then
    echo "Making drives/$name/C"
    mkdir -p "$here/C" "$here/D" || exit 1
    if [ -n "$usual" ]; then
        cp -R "$usual/." "$here/C/" || die "cannot copy $usual"
        for k in MINT.PRG MINTNP.PRG; do
            [ ! -f "$here/C/AUTO/$k" ] || mv "$here/C/AUTO/$k" "$here/C/AUTO/Z$k"
        done
    else
        mkdir -p "$here/C/AUTO" "$here/C/APPS/MINE"
        printf '; an ASSIGN.SYS that was here before\r\nPATH = C:\\GEMSYS\r\n01p SCREEN.SYS\r\n' >"$here/C/ASSIGN.SYS"
        printf 'This file was here before SpriNT.\r\n' >"$here/C/APPS/MINE/README.TXT"
    fi
fi
# the package, when there is a newer one
if [ $sfx = 1 ]; then
    [ -f "$top/build/$kind/$pack.PRG" ] || die "no build/$kind/$pack.PRG: python3 tools/mkdist.py (st or tt), or use: folder"
    if [ ! -f "$here/D/$pack.PRG" ] || [ "$top/build/$kind/$pack.PRG" -nt "$here/D/$pack.PRG" ]; then
        echo "Copying the packages in build/$kind to drives/$name/D"
        cp "$top/build/$kind"/*.PRG "$here/D/" || die "cannot copy the packages"
    fi
elif [ ! -f "$here/D/$pack/INSTALL.PRG" ] || [ "$top/build/$kind/ALL10$kind.ZIP" -nt "$here/D/.$pack" ]; then
    echo "Copying build/$pack to drives/$name/D"
    [ ! -d "$here/D/$pack" ] || rm -rf "$top/drives/${name:?}/D/$pack"
    cp -R "$top/build/$pack" "$here/D/" && touch "$here/D/.$pack" || die "cannot copy the package"
fi
[ $only = 0 ] || { echo "Ready: $here (harddrive $here, gemdos-drive C)"; exit 0; }

if [ -z "${HATARI:-}" ]; then
    for h in /Applications/Hatari.app/Contents/MacOS/Hatari /Applications/Hatari.app/Contents/MacOS/hatari; do
        [ -x "$h" ] && HATARI=$h && break
    done
fi
[ -x "${HATARI:-}" ] || die "can't find Hatari; set HATARI=/path/to/hatari"
if [ $machine = falcon ]; then
    rom=${FALCON_ROM:-$ROMS/TOS404.IMG}
    set -- --machine falcon --cpulevel 3 --addr24 off --mmu off --memsize 14 --ttram $alt --monitor rgb --dsp none --fpu 68882 "$@"
elif [ $machine = tt ]; then
    rom=$top/drives/etos512k.img        # ours, from emutos-standalone-desktop: make 512 UNIQUE=uk
    [ -f "$rom" ] || rom=$ROMS/etos512k.img
    rom=${TT_ROM:-$rom}
    set -- --machine tt --cpulevel 3 --addr24 off --mmu off --memsize 8 --ttram $alt --monitor vga --fpu 68882 "$@"
    case $rom in *etos*) set -- --country "${COUNTRY:-uk}" "$@" ;; esac
else
    rom=${STE_ROM:-$ROMS/tos206uk.img}
    set -- --machine $machine --cpulevel 0 --addr24 on --mmu off --memsize 4 --monitor rgb --fpu none "$@"
fi
[ -f "$rom" ] || die "no ROM image: $rom"
if [ ! -f "$here/C/AUTO/SPRBOOT.PRG" ]; then
    if [ $sfx = 1 ]; then
        set -- --auto "D:\\$pack.PRG" "$@"
    else
        set -- --auto "D:\\$pack\\INSTALL.PRG" "$@"
    fi
fi
mkdir -p "$top/logs"
exec "$HATARI" --tos "$rom" --harddrive "$here" --gemdos-drive C --fast-boot on \
     --log-file "$top/logs/installer.log" --confirm-quit off "$@"

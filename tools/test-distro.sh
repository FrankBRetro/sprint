#!/bin/sh
# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
#
# Build SpriNT if needed and run it in Hatari as a 4 MB STE with TOS 2.06 and
# the AES loaded from disk (GEM\GEMAES.SYS): the drive has nothing from
# MultiTOS on it.
# Options go to hatari.sh, e.g. debug, nobuild (see hatari.sh --help).
top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
DRIVE=${DRIVE:-$top/drives/distro}
export DRIVE
new=$top/../new-aes/emutos-standalone-desktop/GEMAES.SYS
[ ! "$new" -nt "$DRIVE/GEM/GEMAES.SYS" ] || cp "$new" "$DRIVE/GEM/GEMAES.SYS"
exec "$top/tools/hatari.sh" ste notrace "$@"

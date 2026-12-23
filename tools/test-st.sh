#!/bin/sh
# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
#
# Build SpriNT if needed and run it in Hatari as an ST.
# Options go to hatari.sh, e.g. debug, nobuild (see hatari.sh --help).
exec "$(dirname "$0")/hatari.sh" st notrace "$@"

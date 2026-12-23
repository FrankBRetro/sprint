#!/bin/sh
# SpriNT - Sprint is Not TOS
# Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
#
# Build and run the tests of e2core on Linux.  Needs gcc and e2fsprogs.
#   ext2/test/run.sh          the short run (a minute or so)
#   ext2/test/run.sh long     many more seeds
set -e
cd "$(dirname "$0")"
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
gcc -O2 -w -o "$t/e2test" e2test.c ../e2check.c
if [ "${1:-}" = long ]; then seeds="1 2 3 4 5 6 7 8 9 10"; else seeds="1 2"; fi
"$t/e2test" names
for s in $seeds; do
    for bs in 1024 2048 4096; do
        "$t/e2test" random $s 3000 $bs 20000    # room enough
        "$t/e2test" random $s 3000 $bs 2500     # keeps filling up
    done
    "$t/e2test" crash $s 60 1024 25
    "$t/e2test" selfcheck $s 60 1024 25
    "$t/e2test" fuzz $s 200 1024
done
mkdir -p "$t/d/many"
for i in $(seq 0 700); do echo $i >"$t/d/many/file with a long name $i"; done
mke2fs -q -t ext2 -d "$t/d" "$t/a.img" 20M
mke2fs -q -t ext2 -b 4096 -I 256 -d "$t/d" "$t/b.img" 30M
"$t/e2test" foreign "$t/a.img"
"$t/e2test" foreign "$t/b.img"
gcc -O2 -w -o "$t/e2tool" ../e2tool.c ../e2img.c ../e2check.c
"$t/e2tool" "$t/c.img" test >"$t/out" || { cat "$t/out"; exit 1; }
"$t/e2tool" "$t/c.img" put "$t/d" >/dev/null
mkdir "$t/back"
debugfs -R "rdump /d $t/back" "$t/c.img" 2>/dev/null
diff -r "$t/d" "$t/back/d"
gcc -O1 -w -o "$t/xfstest" xfstest.c
"$t/e2tool" "$t/x.img" new 4 >/dev/null
"$t/xfstest" "$t/x.img" | tail -1
e2fsck -fn "$t/x.img" >/dev/null 2>&1 || { echo "e2fsck is not happy with x.img"; exit 1; }
echo "all passed"

#!/usr/bin/env python3
"""Set the fastload flag (PRGFLAGS bit 0) on every program below a folder.

  fastload.py FOLDER [LIST]   set it; changed files are added to LIST
  fastload.py --undo LIST     clear it again on the files in LIST

Only bit 0 of the flags is changed; dates are kept.  Drivers and overlays
(.SYS, .OVL and so on) are left alone.
"""
import os, sys

EXTS = ('PRG', 'APP', 'TOS', 'TTP', 'GTP', 'ACC')

def change(path, on):
    st = os.stat(path)
    with open(path, 'r+b') as f:
        h = f.read(28)
        if len(h) < 28 or h[:2] != b'\x60\x1a' or bool(h[25] & 1) == on:
            return False
        f.seek(25)
        f.write(bytes([h[25] | 1 if on else h[25] & 0xfe]))
    os.utime(path, ns=(st.st_atime_ns, st.st_mtime_ns))
    return True

if len(sys.argv) == 3 and sys.argv[1] == '--undo':
    base = os.path.dirname(os.path.abspath(sys.argv[2]))
    names = open(sys.argv[2]).read().splitlines()
    print(sum(change(os.path.join(base, n), False) for n in names), 'programs changed back')
elif len(sys.argv) in (2, 3) and not sys.argv[1].startswith('-'):
    done = []
    for d, _, files in os.walk(sys.argv[1]):
        for n in sorted(files):
            p = os.path.join(d, n)
            if n.upper().rsplit('.', 1)[-1] in EXTS and change(p, True):
                done.append(p)
    if len(sys.argv) == 3 and done:
        base = os.path.dirname(os.path.abspath(sys.argv[2]))
        with open(sys.argv[2], 'a') as f:
            f.writelines(os.path.relpath(p, base) + '\n' for p in done)
    print(len(done), 'programs changed')
else:
    sys.exit(__doc__)

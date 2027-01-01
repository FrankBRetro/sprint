#!/usr/bin/env python3
# SpriNT - Sprint is Not TOS.  Copyright (C) 2027 Francis C Bullen, GNU GPL v2 or later
"""A patch for a SpriNT that is installed: a program that replaces some of its files, wherever it is.

    tools/mkupdate.py UPDATE1.PRG "SpriNT, update 1" AUTO/SPRINT.PRG=src/sprint.prg EMUDESK.PRG=... STREX/SYSTEST.REX=tests/SYSTEST.REX

It is install/sfx/SFX.PRG with a zip behind it, like the extras.  Names have to be those of TOS, 8.3."""
import array, os, sys, time, zipfile
TOP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def sums(b):
    l = array.array('I', b + b'\0' * (-len(b) % 4))
    if sys.byteorder == 'little':
        l.byteswap()
    x = y = 0
    for v in l:
        x += v
        y += x
    return (x & 0xffffffff).to_bytes(4, 'little') + (y & 0xffffffff).to_bytes(4, 'little')


out, title, files = sys.argv[1], sys.argv[2], [a.split('=', 1) for a in sys.argv[3:]]
with open(os.path.join(TOP, 'install', 'sfx', 'SFX.PRG'), 'rb') as f:
    core = f.read()
at = core.index(b'@SFX@')
conf = ('@SFX@%s||%s|' % (os.path.basename(out), title)).encode('ascii')
assert len(conf) < 160
with open(out, 'wb') as f:
    f.write(core[:at] + conf.ljust(160, b'\0') + core[at + 160:])
with zipfile.ZipFile(out, 'a', zipfile.ZIP_DEFLATED) as x:
    for name, path in files:
        with open(path, 'rb') as f:
            b = f.read()
        if name.endswith(('.REX', '.TXT', '.INF', '.CNF')):
            b = b.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
        j = zipfile.ZipInfo(name, time.localtime(os.path.getmtime(path))[:6])
        j.create_system, j.external_attr, j.compress_type = 0, 0x20, zipfile.ZIP_DEFLATED
        x.writestr(j, b, compresslevel=9)
        j.extra = b'SP\x08\0' + sums(b)
print(out, os.path.getsize(out), 'bytes')

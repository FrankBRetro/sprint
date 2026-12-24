#!/usr/bin/env python3
"""mkcpx.py in.prg OUT.CPX ID icontext title icon.txt

Put the 512 byte header of a control panel extension in front of a program.
SpriNT, Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later.
"""
import struct
import sys

BOOTINIT = 2


def main():
    src, dst, ident, text, title, icon = sys.argv[1:7]
    prg = bytearray(open(src, 'rb').read())
    magic, tlen, dlen, blen, slen = struct.unpack('>Hllll', prg[:18])
    if magic != 0x601A:
        sys.exit(src + ': not a program')
    code = prg[28:28 + tlen + dlen]
    at = code.find(b'SCPX') - 2
    if at < 0:
        sys.exit(src + ': cpxstart.S is not in it')
    if at:                      # the linker's own header comes first: jump over it
        code[0:4] = struct.pack('>Hh', 0x6000, at - 2)
    rows = [r.rstrip('\n').ljust(32, '.')[:32] for r in open(icon)]
    rows = (rows + ['.' * 32] * 24)[:24]
    bits = b''.join(struct.pack('>L', int(''.join('1' if c == '#' else '0' for c in r), 2))
                    for r in rows)
    head = struct.pack('>HH4sH14s', 100, BOOTINIT, ident.encode(), 0x0100, text.encode())
    head += bits + struct.pack('>H18sH', 0x1000, title.encode(), 0x1180)
    head = head.ljust(512, b'\0')
    out = prg[:28]
    struct.pack_into('>l', out, 14, 0)
    open(dst, 'wb').write(head + bytes(out + code + prg[28 + tlen + dlen + slen:]))


main()

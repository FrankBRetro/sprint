#!/usr/bin/env python3
"""sprinter.py: the sprinter of SpriNTtoMac's icon with 16 of the ST's colours, for INSTALL.PRG:
SPRINTER.IMG, SPRMED.IMG for medium resolution (its dots are twice as high) and SPRLOW.IMG for low, SPRMONO.IMG for black and white.
sprinter.py ../SpriNTtoMac/mac/icon.svg install [picture.png].  Needs rsvg-convert and Pillow.
SpriNT.  Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING"""
import struct, subprocess, sys, io
from PIL import Image
S = 40
V = [0, 15, 1, 2, 4, 6, 3, 5, 7, 8, 9, 10, 12, 14, 11, 13]      # the VDI's colours in GEM's standard format
# the first 16 as a VDI has them, in thousandths
P = [(1000,1000,1000),(0,0,0),(1000,0,0),(0,1000,0),(0,0,1000),(0,1000,1000),(1000,1000,0),(1000,0,1000),(800,800,800),(533,533,533),(600,0,0),(0,600,0),(0,0,600),(0,600,600),(600,600,0),(600,0,600)]
WHITE, BLACK, RED, YELLOW, NAVY = 0, 1, 2, 6, 12
# colours of the drawing: what they are here, for the dots with x + y even and odd
KNOWN = [((255,255,255), WHITE, WHITE), ((28,160,220), 5, 5), ((22,110,205), 5, 4), ((15,79,163), 4, 4), ((228,95,50), RED, RED), ((225,95,50), RED, RED), ((236,72,80), RED, RED),
         ((22,35,70), BLACK, BLACK), ((224,168,120), YELLOW, RED), ((255,215,170), WHITE, YELLOW), ((250,200,60), YELLOW, YELLOW), ((150,45,25), 10, 10)]
svg = open(sys.argv[1]).read().replace('viewBox="0 0 1024 1024"', 'viewBox="96 96 832 832"', 1).replace('flood-opacity=".35"', 'flood-opacity="0"').replace('flood-opacity=".32"', 'flood-opacity="0"')
big = Image.open(io.BytesIO(subprocess.run(['rsvg-convert', '-w', str(S * 4), '-h', str(S * 4)], input=svg.encode(), stdout=subprocess.PIPE, check=True).stdout)).convert('RGBA')
def write(name, im):
    out = b''
    for y in range(im.height):
        for k in range(4):
            r = [0] * (S // 8)
            for x in range(S):
                if V[im.getpixel((x, y))] >> k & 1: r[x >> 3] |= 128 >> (x & 7)
            out += bytes([128, len(r)] + r)
    open(sys.argv[2] + '/' + name, 'wb').write(struct.pack('>8H', 1, 8, 4, 2, 372, 372, S, im.height) + out)
def draw(name, w, h):
    small = big.resize((w, h), Image.BOX); left = (S - w) // 2
    im = Image.new('P', (S, h), 0); im.putpalette([c * 255 // 1000 for p in P for c in p])
    for y in range(h):
        for x in range(w):
            r, g, b, a = small.getpixel((x, y))
            if a < 128: continue
            k = min(KNOWN, key=lambda k: 3 * (k[0][0] - r) ** 2 + 5 * (k[0][1] - g) ** 2 + 2 * (k[0][2] - b) ** 2)
            im.putpixel((left + x, y), k[1 + (x + y & 1)])
    write(name, im)
    return im
def small(name, wide):
    """20 dots high there is no room for all of it: this one is made by hand"""
    im = Image.new('P', (S, len(ART)), 0); left = (S - wide * len(ART[0])) // 2
    for y, l in enumerate(ART):
        for x, c in enumerate(l):
            for k in range(wide): im.putpixel((left + x * wide + k, y), {'.': 0, 'W': WHITE, 'c': 5, 'b': 4, 'r': RED, 'K': BLACK, 'Y': YELLOW}[c])
    write(name, im)
ART = """
..cccccccccKKKKccc..
.cccccccccKKKKKKccc.
cWWWcccrrrrrrrrrcccc
cccccccrccYYYKYYcccc
ccccccccccYYYYYYcccc
WWWcccccccKYYYYccccc
cccccccWWWWWWKccccYY
ccccccYYWWWWWWcccYYc
cWWcccYcWWrrWWYYYYcc
cccccYYcWWrrWWYYcccc
cccccYccWWWWWccccccc
bbbbbbbKWWWWWKbbbbbb
bbbbbbKKKKKKKKKKbbbb
rrrrrrKKKKKrKKKKYrrr
rWWYYYYKKKrrrrrYYrrr
rWWYYYYYrrrrrrrYYrrr
rWrrrrrrrrrrrrrYYWWr
rrrrrrrrrrrrrrrWWWWr
.rrrrrrrrrrrrrrrrrr.
..rrrrrrrrrrrrrrrr..""".split()
im = draw('SPRINTER.IMG', S, S); small('SPRMED.IMG', 2); small('SPRLOW.IMG', 1)
# in black and white: the one of the launcher
import os; sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'acc', 'icons'))
import mkicons
g = [i for name, colour, i in mkicons.icons if name == 'INSTALL'][0].im
out = b''.join(bytes([128, 5]) + (sum(1 << 35 - x for x in range(32) if y >= 4 and y < 36 and not g.getpixel((x, y - 4)))).to_bytes(5, 'big') for y in range(S))
open(sys.argv[2] + '/SPRMONO.IMG', 'wb').write(struct.pack('>8H', 1, 8, 1, 2, 372, 372, S, S) + out)
if len(sys.argv) > 3: im.convert('RGB').resize((S * 8, S * 8), 0).save(sys.argv[3])

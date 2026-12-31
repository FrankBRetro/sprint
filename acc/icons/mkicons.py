#!/usr/bin/env python3
"""mkicons.py out.icn [picture.png]: the icons of LAUNCH.ACC, drawn here, 32 x 32 points

SpriNT.  Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING

LAUNCH.ICN: 'ICN1', how many (a word); for each: its name (14 bytes, in capitals, 0 at the end),
the colour of its body (a word), the mask and the picture (64 words each).
A program's icon has the name of its file, a group's '=' and the name of the group.
"""
import struct, sys
from PIL import Image, ImageDraw

WHITE, RED, GREEN, BLUE, CYAN, YELLOW, MAGENTA, LGREY = 0, 2, 3, 4, 5, 6, 7, 8
icons = []

class Icon:
    def __init__(self, name, colour):
        self.im = Image.new('1', (32, 32), 1); self.d = ImageDraw.Draw(self.im); icons.append((name, colour, self))
    def box(self, x0, y0, x1, y1, fill=1): self.d.rectangle((x0, y0, x1, y1), outline=0, fill=fill); return self
    def solid(self, x0, y0, x1, y1): self.d.rectangle((x0, y0, x1, y1), fill=0); return self
    def clear(self, x0, y0, x1, y1): self.d.rectangle((x0, y0, x1, y1), fill=1); return self
    def line(self, *p, w=1): self.d.line(p, fill=0, width=w); return self
    def white(self, *p, w=1): self.d.line(p, fill=1, width=w); return self
    def oval(self, x0, y0, x1, y1, fill=1): self.d.ellipse((x0, y0, x1, y1), outline=0, fill=fill); return self
    def poly(self, *p, fill=1): self.d.polygon(p, outline=0, fill=fill); return self
    def grey(self, x0, y0, x1, y1):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if (x + y) & 1: self.im.putpixel((x, y), 0)
        return self
    def paper(self, x0=5, y0=1, x1=26, y1=30):
        self.poly(x0, y0, x1 - 6, y0, x1, y0 + 6, x1, y1, x0, y1); return self.line(x1 - 6, y0, x1 - 6, y0 + 6, x1, y0 + 6)
    def window(self, x0, y0, x1, y1):
        self.box(x0, y0, x1, y1); return self.solid(x0, y0, x1, y0 + 3).clear(x0 + 2, y0 + 1, x0 + 3, y0 + 2)
    def screen(self): return self.box(1, 2, 30, 23).box(4, 5, 27, 20).box(11, 24, 20, 26).box(6, 27, 25, 29)
    def mask(self):
        m = self.im.copy().convert('L'); big = Image.new('L', (34, 34), 255); big.paste(m, (1, 1))
        ImageDraw.floodfill(big, (0, 0), 128); return big.crop((1, 1, 33, 33)).point(lambda v: 0 if v == 128 else 255)

def bits(im, on):
    out = b''
    for y in range(32):
        v = 0
        for x in range(32): v = v << 1 | (1 if on(im.getpixel((x, y))) else 0)
        out += struct.pack('>I', v)
    return out

# ---- any program, any group ----
Icon('*', WHITE).window(1, 4, 30, 27).line(5, 12, 20, 12).line(5, 16, 26, 16).line(5, 20, 16, 20)
g = Icon('=*', YELLOW).window(1, 3, 30, 28)
for y in (9, 19):
    for x in (4, 13, 22): g.box(x, y, x + 5, y + 5); g.line(x, y + 7, x + 5, y + 7)
g = Icon('=OFFICE', YELLOW).box(2, 11, 29, 28); g.line(11, 11, 11, 6, 20, 6, 20, 11, w=2).line(2, 18, 29, 18).box(13, 16, 18, 21)
g = Icon('=WRITING', WHITE).paper(3, 1, 22, 30)
for y in range(9, 27, 3): g.line(6, y, 18, y)
g.poly(29, 4, 31, 7, 18, 24, 14, 26, 15, 22)
g = Icon('=PICTURES', CYAN).box(1, 4, 30, 27).box(4, 7, 27, 24).oval(19, 9, 24, 14).poly(4, 24, 11, 13, 17, 20, 21, 16, 27, 24, fill=0)
Icon('=MUSIC', MAGENTA).line(11, 25, 11, 5, 27, 2, 27, 22, w=2).line(11, 9, 27, 6, w=2).oval(3, 21, 12, 28, fill=0).oval(19, 18, 28, 25, fill=0)
g = Icon('=SYSTEM', LGREY).box(1, 8, 30, 23).solid(4, 18, 9, 20)
g.line(13, 11, 27, 11).line(13, 14, 27, 14).line(18, 19, 27, 19).oval(4, 10, 9, 15)
g = Icon('=PROGRAMMING', GREEN).window(1, 3, 30, 28); g.line(11, 11, 5, 17, 11, 23, w=2).line(20, 11, 26, 17, 20, 23, w=2).line(17, 10, 14, 24)
g = Icon('=EMULATORS', RED).screen(); g.poly(12, 8, 12, 17, 20, 12, fill=0)
g = Icon('=DEMOS', YELLOW).poly(15, 1, 16, 1, 20, 11, 30, 12, 22, 19, 25, 29, 16, 23, 15, 23, 6, 29, 9, 19, 1, 12, 11, 11)
g = Icon('=TOOLS', LGREY).poly(3, 5, 6, 2, 11, 7, 11, 10, 27, 26, 28, 30, 24, 29, 8, 13, 5, 12, fill=1).line(20, 11, 27, 4, w=3).line(4, 28, 13, 19, w=5)

g = Icon('=APPS', CYAN)
for x in (2, 17):
    for y in (2, 17): g.box(x, y, x + 12, y + 12)
g.oval(5, 5, 11, 11, fill=0).solid(20, 5, 26, 11).solid(5, 20, 11, 26).poly(23, 20, 27, 26, 19, 26, fill=0)
g = Icon('=RECENT', WHITE).paper(3, 1, 23, 26)
for y in (6, 9, 12): g.line(7, y, 17, y)
g.oval(13, 13, 30, 30).line(21, 17, 21, 22, w=2).line(21, 22, 25, 24, w=2)

# ---- the programs ----
g = Icon('EDWORD', WHITE).paper()
g.line(8, 9, 14, 9, w=2).line(8, 9, 8, 21, w=2).line(8, 15, 13, 15, w=2).line(8, 21, 14, 21, w=2)
for y in (13, 16, 19, 22): g.line(17, y, 23, y)
g.line(8, 25, 23, 25)
g = Icon('TEXT', WHITE).paper()
for i, y in enumerate(range(9, 28, 3)): g.line(8 + (i % 3) * 2, y, 23 - (i * 5) % 7, y)
g = Icon('FSHEET', GREEN).box(1, 3, 30, 28).solid(1, 3, 30, 7).grey(2, 8, 7, 27)
for y in range(12, 28, 4): g.line(1, y, 30, y)
for x in (8, 15, 22): g.line(x, 8, x, 28)
g = Icon('FCAL', RED).box(2, 4, 29, 29).solid(2, 4, 29, 10)
for x in (8, 23): g.box(x - 1, 1, x + 1, 6)
for y in range(14, 27, 5):
    for x in range(5, 26, 5): g.solid(x, y, x + 2, y + 2)
g = Icon('FCONTACT', CYAN).box(4, 1, 28, 30).solid(4, 1, 8, 30).oval(14, 7, 21, 14, fill=0).poly(11, 24, 13, 17, 22, 17, 24, 24, fill=0)
for y in (6, 14, 22): g.box(1, y, 6, y + 2)
g = Icon('DEBASE', YELLOW)
for y in (19, 12, 5): g.box(3, y + 3, 28, y + 8).clear(4, y + 3, 27, y + 8).oval(3, y + 5, 28, y + 11).clear(4, y + 2, 27, y + 7).line(3, y + 2, 3, y + 8).line(28, y + 2, 28, y + 8).oval(3, y - 2, 28, y + 4)
g = Icon('EDCOUNTS', GREEN).oval(1, 1, 30, 30).oval(4, 4, 27, 27).line(19, 10, 17, 8, 14, 9, 13, 12, 13, 22, w=2).line(10, 22, 21, 22, w=2).line(10, 16, 17, 16, w=2)
g = Icon('FPAINT', YELLOW).oval(1, 6, 28, 28).oval(16, 18, 21, 23)
for x, y in ((6, 13), (10, 9), (17, 9), (6, 19)): g.oval(x, y, x + 3, y + 3, fill=0)
g.line(30, 1, 19, 16, w=3)
g = Icon('FDRAW', CYAN).box(1, 1, 30, 30).oval(4, 12, 17, 25).box(13, 5, 26, 15).poly(17, 27, 27, 27, 22, 18)
g = Icon('FFRACT', MAGENTA).box(1, 1, 30, 30)
for y in range(3, 29):
    for x in range(3, 29):
        c = complex(-2.1 + (x - 3) * 2.8 / 25, -1.25 + (y - 3) * 2.5 / 25); z = 0; k = 0
        while abs(z) < 2 and k < 24: z = z * z + c; k += 1
        if k == 24 or k in (4, 6): g.im.putpixel((x, y), 0)
g = Icon('FVIEW', CYAN).paper(2, 1, 22, 28)
for y in range(9, 26, 3): g.line(5, y, 18, y)
g.oval(13, 12, 26, 25).oval(15, 14, 24, 23).line(24, 24, 30, 30, w=3)
g = Icon('FSOUND', MAGENTA).poly(2, 11, 8, 11, 16, 4, 16, 27, 8, 20, 2, 20)
g.d.arc((13, 9, 22, 22), -60, 60, fill=0); g.d.arc((13, 5, 27, 26), -60, 60, fill=0); g.d.arc((13, 1, 31, 30), -60, 60, fill=0); g.solid(5, 14, 11, 17)
g = Icon('FARCHIVE', YELLOW).poly(2, 9, 8, 3, 30, 3, 24, 9).poly(24, 9, 30, 3, 30, 23, 24, 29).box(2, 9, 24, 29).solid(11, 9, 15, 29)
for y in range(10, 29, 2): g.white(12, y, 14, y)
g = Icon('FDIFF', GREEN).paper(1, 1, 17, 22).paper(14, 9, 30, 30)
for y in (8, 11, 14): g.line(4, y, 11, y)
for y in (17, 20, 26): g.line(17, y, 27, y)
g.solid(17, 22, 27, 24)
g = Icon('FBENCH', RED); g.d.pieslice((1, 5, 30, 34), 180, 360, outline=0, fill=1); g.line(1, 20, 30, 20, w=2)
for a, b in ((5, 13), (10, 9), (15, 8), (20, 9), (25, 13)): g.solid(a, b, a + 1, b + 1)
g.line(15, 19, 23, 11, w=2).box(1, 21, 30, 27)
g = Icon('FCAP', LGREY).box(1, 9, 30, 27).box(9, 5, 20, 9).oval(9, 11, 22, 24).oval(12, 14, 19, 21, fill=0).solid(25, 11, 27, 13)
g = Icon('BACKER', BLUE).box(2, 2, 29, 29).box(8, 2, 23, 12).solid(17, 4, 20, 10).box(6, 17, 25, 29)
g.line(9, 21, 22, 21).line(9, 25, 22, 25)
g = Icon('YCOPY', BLUE).box(1, 1, 21, 21).box(5, 1, 17, 8).solid(12, 3, 14, 6).box(10, 10, 30, 30).box(14, 10, 26, 17).solid(21, 12, 23, 15).box(14, 22, 26, 30)
g = Icon('STOPUS', CYAN).box(1, 3, 30, 28).solid(1, 3, 30, 6).line(12, 6, 12, 28).line(19, 6, 19, 28)
for y in range(9, 27, 3): g.line(3, y, 9 - y % 3, y).line(21, y, 28 - y % 4, y)
for y in range(9, 27, 5): g.box(14, y, 17, y + 2)
g = Icon('FDESK', YELLOW).window(1, 3, 30, 28); g.poly(5, 12, 5, 10, 11, 10, 12, 12, 17, 12, 17, 22, 5, 22).paper(20, 10, 27, 22)
g = Icon('MSHELL', LGREY).window(1, 3, 30, 28).solid(3, 9, 28, 26).white(6, 12, 10, 15, 6, 18, w=2).white(12, 19, 18, 19, w=2)
g = Icon('TASKMAN', GREEN).box(1, 2, 30, 29).solid(3, 4, 28, 27)
g.white(4, 20, 8, 20, 11, 9, 14, 24, 17, 14, 19, 18, 22, 18, 24, 12, 27, 20, w=1)
g = Icon('FLOAD', GREEN).box(1, 6, 30, 25)
for i, h in enumerate((4, 7, 5, 10, 13, 9, 12)): g.solid(4 + 4 * i - (i > 3), 23 - h, 5 + 4 * i - (i > 3), 22)
g = Icon('FPULSE', GREEN).box(1, 6, 30, 25)
for y, w in ((9, 20), (17, 11)): g.box(4, y, 27, y + 5).solid(6, y + 2, 6 + w, y + 3)
g = Icon('FPRIO', RED).box(6, 6, 25, 25).solid(11, 11, 20, 20)
for i in range(8, 25, 4): g.line(i, 1, i, 5).line(i, 26, i, 30).line(1, i, 5, i).line(26, i, 30, i)
g = Icon('DASHER', BLUE).box(1, 3, 30, 28).line(1, 15, 30, 15).line(16, 3, 16, 28)
g.line(3, 12, 6, 7, 9, 10, 13, 5).solid(19, 11, 20, 13).solid(22, 8, 23, 13).solid(25, 6, 26, 13).solid(3, 18, 13, 19).solid(3, 21, 9, 22).solid(3, 24, 12, 25).solid(19, 18, 27, 25).clear(21, 20, 25, 23)
g = Icon('XGDOSCFG', WHITE).box(1, 1, 30, 30).poly(4, 25, 11, 6, 14, 6, 21, 25, 17, 25, 15, 20, 9, 20, 8, 25, fill=0).poly(10, 17, 14, 17, 12, 11).oval(20, 15, 27, 25).line(27, 14, 27, 26, w=2)
g = Icon('SPIDE', YELLOW).oval(10, 12, 21, 25, fill=0).oval(12, 6, 19, 13, fill=0)
for s in (1, -1):
    X = lambda x: x if s > 0 else 31 - x
    for p in ((11, 14, 5, 9, 2, 12), (11, 17, 4, 15, 1, 19), (11, 20, 4, 22, 2, 27), (12, 23, 8, 28, 9, 31)): g.line(X(p[0]), p[1], X(p[2]), p[3], X(p[4]), p[5], w=2)
g.line(15, 0, 15, 6).white(14, 8, 14, 9).white(17, 8, 17, 9)
g = Icon('SPECS', LGREY).box(0, 7, 31, 25).solid(2, 9, 21, 11)
for y in (14, 18, 22):
    for x in range(3, 24, 4): g.solid(x, y, x + 2, y + 1)
for i in range(4): g.line(24 + i, 24, 29 + i - 2, 15, w=1)
g = Icon('GEORGE', GREEN).screen(); g.poly(7, 18, 9, 9, 12, 7, 14, 9, 18, 9, 21, 7, 24, 12, 20, 13, 22, 18, fill=0).white(11, 10, 12, 10)
g = Icon('SPRWIN', LGREY).window(1, 3, 30, 28); g.line(4, 11, 7, 13, 4, 15, w=1).line(9, 16, 14, 16)
g = Icon('SPRPANEL', LGREY).box(1, 2, 30, 29)
for x, y in ((7, 18), (15, 8), (23, 13)): g.line(x, 5, x, 26, w=2).box(x - 3, y, x + 4, y + 4)
g = Icon('FULLSCR', WHITE).screen()
g = Icon('STREX', RED).paper(); g.poly(11, 11, 11, 23, 20, 17, fill=0)
g = Icon('LINES', BLUE).box(1, 1, 30, 30)
for i in range(3, 29, 4): g.line(3, i, i, 28)

g = Icon('RTPLAY', YELLOW).oval(2, 2, 29, 29).oval(5, 5, 26, 26).poly(12, 9, 12, 22, 23, 15, 23, 16, fill=0)
g = Icon('PASSBALL', CYAN).oval(1, 1, 30, 30).line(15, 1, 2, 23).line(16, 1, 29, 23).line(4, 24, 27, 24).oval(11, 11, 20, 20, fill=0).white(13, 14, 14, 13)
g = Icon('STAPLEY', LGREY).box(4, 2, 27, 30).clear(5, 11, 26, 31).solid(4, 2, 4, 30).solid(27, 2, 27, 30).box(4, 2, 9, 30).box(22, 2, 27, 30).box(4, 2, 27, 8).clear(10, 9, 21, 31)
g.oval(9, 10, 15, 16).oval(16, 10, 22, 16).solid(12, 12, 13, 14).solid(17, 12, 18, 14)
g = Icon('FCONV', CYAN).paper(1, 1, 14, 17).paper(17, 13, 30, 30).line(17, 4, 25, 4, 25, 10, w=2).line(22, 8, 25, 11, 28, 8, w=2).line(14, 27, 6, 27, 6, 21, w=2).line(3, 23, 6, 20, 9, 23, w=2)
g = Icon('TOUR', YELLOW).poly(9, 3, 16, 1, 22, 4, 29, 2, 29, 15, 22, 17, 16, 14, 9, 16).solid(5, 2, 7, 30)
g = Icon('ONTIME', BLUE).oval(1, 1, 30, 30).oval(4, 4, 27, 27).line(15, 8, 15, 16, 21, 20, w=2)
g = Icon('SORTRACE', RED).box(1, 3, 30, 28)
for i, w in enumerate((5, 10, 15, 20, 24)): g.solid(4, 6 + 4 * i, 4 + w, 8 + 4 * i)
g = Icon('ATARI', LGREY).box(6, 1, 25, 16).box(9, 4, 22, 13).box(1, 19, 30, 29)
for x in range(4, 27, 4): g.solid(x, 21, x + 2, 22)
g.solid(4, 25, 27, 26)

# a sprinter with a band around his head, as on SpriNTtoMac's icon
g = Icon('INSTALL', YELLOW); g.solid(0, 29, 31, 30).line(1, 9, 7, 9).line(0, 13, 5, 13).line(2, 17, 6, 17)
g.oval(19, 1, 26, 9).solid(20, 1, 25, 3).line(17, 4, 26, 4, w=1).line(15, 3, 17, 4).line(14, 6, 17, 5)
g.poly(17, 10, 22, 11, 18, 20, 12, 19).line(21, 13, 25, 16, w=3).line(25, 16, 30, 11, w=3).line(16, 12, 11, 15, w=3).line(11, 15, 9, 20, w=3)
g.poly(12, 19, 18, 20, 22, 19, 25, 21, 24, 24, 17, 24, 14, 26, 10, 24, fill=0).line(23, 23, 25, 28, w=3).line(25, 28, 29, 28, w=3).line(12, 25, 5, 24, w=3).line(5, 24, 3, 21, w=3)

if __name__ == '__main__':
    with open(sys.argv[1], 'wb') as f:
        f.write(b'ICN1' + struct.pack('>H', len(icons)))
        for name, colour, i in icons:
            f.write(name.encode().ljust(14, b'\0')[:13] + b'\0' + struct.pack('>H', colour) + bits(i.mask(), lambda v: v) + bits(i.im, lambda v: not v))
    if len(sys.argv) > 2:
        pal = {0: (255, 255, 255), 2: (255, 90, 90), 3: (110, 220, 110), 4: (110, 140, 255), 5: (120, 230, 230), 6: (255, 235, 90), 7: (240, 130, 230), 8: (200, 200, 200)}
        s = Image.new('RGB', (10 * 80, (len(icons) + 9) // 10 * 100), (90, 130, 130)); d = ImageDraw.Draw(s)
        for k, (name, colour, i) in enumerate(icons):
            m = i.mask(); p = Image.new('RGB', (32, 32), pal[colour]); p.paste((0, 0, 0), mask=i.im.convert('L').point(lambda v: 255 - v))
            s.paste(p.resize((64, 64), 0), (k % 10 * 80 + 8, k // 10 * 100 + 6), m.resize((64, 64), 0)); d.text((k % 10 * 80 + 8, k // 10 * 100 + 76), name, fill=(255, 255, 255))
        s.save(sys.argv[2])

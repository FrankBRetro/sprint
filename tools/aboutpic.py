#!/usr/bin/env python3
"""TYNDRUM.PIC, the picture in the desktop's About box: aboutpic.py Tyndrum.jpeg TYNDRUM.PIC

The photo in black and white for ST low, ST medium, and high and all others.  The light is balanced, and the rails and
the sleepers are drawn over: otherwise nothing is left of them in the gravel at this size."""
import struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageOps

src = Image.open(sys.argv[1]).convert('RGB')
W, H = src.size
S = W / 1100.                                   # the places below are in a picture of 1100 x 618
LEFT = [(190, 618), (300, 556), (400, 498), (500, 441), (580, 396), (630, 368), (643, 360)]
RIGHT = [(425, 618), (470, 562), (520, 508), (572, 450), (612, 404), (637, 372), (646, 360)]
BED = [(70, 618), (250, 540), (380, 475), (500, 420), (600, 380), (640, 360), (650, 360), (655, 390), (664, 440), (675, 520), (680, 618)]
BOX = (.02, .14, .88, 1)

def scaled(q): return [(x * S, y * S) for x, y in q]

def at(line, y):
    for (x0, y0), (x1, y1) in zip(line, line[1:]):
        if y1 <= y <= y0: return x0 + (x1 - x0) * (y0 - y) / (y0 - y1)

def balanced():
    a = np.asarray(src).astype(float) / 255
    g = a[..., 0] * .30 + a[..., 1] * .35 + a[..., 2] * .35
    low = Image.fromarray((g * 255).astype('uint8')).filter(ImageFilter.GaussianBlur(90))
    g = np.clip((g - np.asarray(low).astype(float) / 255 * .55) * 1.25 + .33, 0, 1)
    return Image.fromarray((g * 255).astype('uint8'))

def with_track(im):
    mask = Image.new('L', im.size, 0)
    ImageDraw.Draw(mask).polygon(scaled(BED), fill=150)
    im = Image.composite(Image.new('L', im.size, 225), im, mask.filter(ImageFilter.GaussianBlur(6)))
    d = ImageDraw.Draw(im)
    y, step = 612., 27.
    while y > 372:                              # sleepers
        l, r = at(LEFT, y), at(RIGHT, y); w = r - l; t = max(1.2, (y - 352) * .030)
        d.polygon(scaled([(l - w * .24, y + t), (r + w * .24, y + t), (r + w * .2, y - t), (l - w * .2, y - t)]), fill=60)
        y -= step; step = max(4, (y - 352) * .105)
    for line in (LEFT, RIGHT):                  # rails: light, with a dark side
        for (x0, y0), (x1, y1) in zip(line, line[1:]):
            for i in range(40):
                f, g = i / 40., (i + 1.3) / 40.
                x, y, X, Y = x0 + (x1 - x0) * f, y0 + (y1 - y0) * f, x0 + (x1 - x0) * g, y0 + (y1 - y0) * g
                w = max(1.6, (y - 352) * .046)
                d.polygon(scaled([(x - w, y), (x + w, y), (X + w, Y), (X - w, Y)]), fill=0)
                d.polygon(scaled([(x - w * .55, y), (x + w * .45, y), (X + w * .45, Y), (X - w * .55, Y)]), fill=255)
    return im

def dots(im, w, h, gamma):
    im = im.crop([int(a * b) for a, b in zip(BOX, (W, H, W, H))]).resize((w, h), Image.LANCZOS)
    im = ImageOps.autocontrast(im, cutoff=(4, 4)).filter(ImageFilter.UnsharpMask(1.2, 110, 0))
    x = (np.asarray(im) / 255.) ** gamma
    o = np.zeros((h, w), 'uint8')
    for j in range(h):                          # after Bill Atkinson
        for i in range(w):
            o[j, i] = x[j, i] > .5; e = (x[j, i] - o[j, i]) / 8
            for di, dj in ((1, 0), (2, 0), (-1, 1), (0, 1), (1, 1), (0, 2)):
                if 0 <= i + di < w and j + dj < h: x[j + dj, i + di] += e
    return np.packbits(1 - o, axis=1).tobytes()

im = with_track(balanced())
head, data, where = b'TYN1', b'', 4 + 3 * 8
for w, h, gamma in ((208, 104, .8), (288, 72, .8), (288, 144, .8)):
    head += struct.pack('>HHL', w // 8, h, where + len(data)); data += dots(im, w, h, gamma)
open(sys.argv[2], 'wb').write(head + data)
print(sys.argv[2], len(head + data), 'bytes')

"""mkart.py FRAMES FONT: the poses in 16 colours, the room, the font.  See mkart.sh
ART.BIN: the room (32000 bytes); for each pose five strips, each 32 dots wide, as BLIT.H wants its sprites: first line, how
many lines, and a long for where its picture begins. The last pose is his shadow. Then the pictures: for each line two words
of the mask, two of each plane.
SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or later: see COPYING"""
import sys, os, re, struct, numpy as np
from PIL import Image, ImageDraw
w, h = 250, 200
rgb = '113 777 000 112 334 556 022 044 056 377 750 710 300 225 421 532'.split()
pal = np.array([[int(c) * 255 / 7 for c in x] for x in rgb])
ink = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]                   # what he may have; the others are the room's
frames = [np.frombuffer(open(os.path.join(sys.argv[1], f), 'rb').read(), 'u1').reshape(h, w, 4).astype(float) for f in sorted(os.listdir(sys.argv[1])) if f.endswith('.rgba')]
on = np.any([f[..., 3] > 127 for f in frames], axis=0); ys, xs = np.where(on.any(1))[0], np.where(on.any(0))[0]
y0, y1, x0, x1 = ys[0], ys[-1] + 1, xs[0], xs[-1] + 1
W = 160; H = y1 - y0; x0 = max(0, x0 - (W - (x1 - x0)) // 2)
print('he is', W, 'x', H)
def quant(f):
    f = f[y0:y1, x0:x0 + W]; m = f[..., 3] > 127; c = f[..., :3].copy(); o = np.zeros((H, W), int); wt = np.array([.8, 1.1, .7])
    for y in range(H):
        for x in range(W):
            if not m[y, x]: continue
            v = c[y, x]; d = (((pal[ink] - v) * wt) ** 2).sum(1); i = ink[int(d.argmin())]; o[y, x] = i; e = np.clip(v - pal[i], -40, 40) * .55
            for dx, dy, k in ((1, 0, 7), (-1, 1, 3), (0, 1, 5), (1, 1, 1)):
                if 0 <= x + dx < W and y + dy < H and m[y + dy, x + dx]: c[y + dy, x + dx] += e * k / 16
    # a dark edge, so that he stands out
    return o, m
def planes(o): return [np.packbits((o >> p & 1).astype('u1'), axis=1) for p in range(4)]
def pose(o, m):
    r = []
    for x in range(0, W, 32):
        ys = np.where(m[:, x:x + 32].any(1))[0]
        if not len(ys): r.append((0, 0, b'')); continue
        a, b = ys[0], ys[-1] + 1; M = np.packbits(m[a:b, x:x + 32].astype('u1'), axis=1); P = planes((o * m)[a:b, x:x + 32])
        r.append((a, b - a, b''.join(bytes(q[y]) for y in range(b - a) for q in [M] + P)))
    return r
# the room: a wall that gets lighter, a desk, a window, the bubble
bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16
R = np.zeros((200, 320), int); yy, xx = np.mgrid[0:200, 0:320]; t = bayer[yy % 4, xx % 4]
R[:] = np.where(yy / 150 > t * 1.0 + .10, 13, 0); D = 152
R[D:] = np.where((yy[D:] - D) / 60.0 > t[D:] * .9 + .08, 14, 15); R[D] = 14; R[D - 1] = 2
im = Image.fromarray(R.astype('u1')); d = ImageDraw.Draw(im)
d.rounded_rectangle((10, 9, 311, 61), 9, fill=2); d.rounded_rectangle((8, 7, 309, 59), 9, fill=1, outline=2)
d.polygon([(124, 59), (146, 59), (134, 71)], fill=1); d.line([(124, 59), (134, 71), (146, 59)], fill=2)
R = np.array(im).astype(int)
P = planes(R); room = b''.join(b''.join(bytes(p[y, 2 * i:2 * i + 2]) for p in P) for y in range(200) for i in range(20))
q = [quant(f) for f in frames]; body = [pose(*x) for x in q]
sy, sx = np.mgrid[0:H, 0:W]; sh = ((sx - 86) / 62.0) ** 2 + ((sy - (H - 8)) / 9.0) ** 2; st = bayer[sy % 4, sx % 4]
shade = (np.full((H, W), 2), (sh < 1) & ((st < .5) | (sh < .5)))
body = [pose(*x) for x in q + [shade]]; at = len(room) + len(body) * 5 * 8; head = b''; data = b''
for b in body:
    for top, n, d in b: head += struct.pack('>hhI', top, n, at + len(data)); data += d
open('../ART.BIN', 'wb').write(room + head + data); print(at + len(data), 'bytes,', len(body), 'poses')
t = open(sys.argv[2], encoding='latin-1').read(); t = t[t.index('dat_table'):]; t = t[:t.index('};')]
v = [int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{4})', t)]; b = b''.join(struct.pack('>H', x) for x in v); assert len(b) == 2048
open('../FONT.BIN', 'wb').write(bytes(b[y * 256 + c] for c in range(32, 127) for y in range(8)))       # by letter
open('../ART.H', 'w').write('/* made by art/mkart.py */\nenum { WIDE = %d, HIGH = %d };\n' % (W, H))
# a picture to look at
S = Image.new('RGB', (320 * 4, 200 * 4)); g = [tuple(int(c) for c in x) for x in pal]
for i, (o, m) in enumerate(q):
    r = R.copy(); X = 80; Y = 193 - H; s = r[Y:Y + H, X:X + W]; s[shade[1]] = 2; s[m] = o[m]
    S.paste(Image.fromarray(pal[r].astype('u1')), (i % 4 * 320, i // 4 * 200))
if len(sys.argv) > 3: S.save(sys.argv[3])

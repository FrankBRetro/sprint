"""mksound.py: OHNO.WAV and BANG.WAV, computed: a small voice out of pulses and formants, and noise.  8 bits, 12517 Hz, as the STE plays it.
SpriNT.  Copyright (C) 2026 Francis C Bullen.  GNU GPL, version 2 or later: see COPYING"""
import numpy as np, wave
R = 12517; O = 4; S = R * O; rng = np.random.default_rng(1965)
def curve(points, n): t, v = zip(*points); return np.interp(np.arange(n) / S, t, v)
def save(name, x):
    x = np.convolve(x, np.sinc(np.arange(-32, 33) / O * .92) * np.hanning(65), 'same')[::O]; x = np.tanh(x / np.abs(x).max() * 1.35); x /= np.abs(x).max()
    f = int(R * .012); x[-f:] *= np.linspace(1, 0, f); b = np.clip(np.round(x * 122 + rng.random(len(x)) - .5), -127, 127) + 128
    with wave.open('../' + name, 'wb') as w: w.setnchannels(1); w.setsampwidth(1); w.setframerate(R); w.writeframes(b.astype('u1').tobytes()); print(name, len(b))
def reson(x, f, bw):                    # a resonance that moves
    y = np.zeros(len(x)); a = b = 0.0; r = np.exp(-np.pi * bw / S); c = 2 * r * np.cos(2 * np.pi * f / S); g = 1 - c + r * r
    for i in range(len(x)): v = g[i] * x[i] + c[i] * a - r * r * b; b = a; a = v; y[i] = v
    return y
# "Oh no": o-u, n, o-u; high and falling, and sorry for itself
T = .98; n = int(S * T); K = 1.22               # K: a small head
f0 = curve([(0, 300), (.10, 372), (.30, 330), (.38, 300), (.50, 392), (.70, 300), (.98, 205)], n) * (1 + .018 * np.sin(2 * np.pi * 6.2 * np.arange(n) / S))
ph = np.cumsum(f0 / S) % 1; src = np.where(ph < .6, .5 - .5 * np.cos(np.pi * ph / .42), 0); src = np.where((ph > .42) & (ph < .6), np.cos(np.pi / 2 * (ph - .42) / .18), np.where(ph < .42, src, 0))
src = np.diff(src, prepend=0) * 40 + rng.normal(0, .012, n)
nasal = curve([(0, 0), (.34, 0), (.375, 1), (.455, 1), (.48, 0), (.98, 0)], n)
F1 = curve([(0, 560), (.12, 540), (.33, 390), (.375, 270), (.455, 270), (.49, 540), (.62, 560), (.86, 380), (.98, 340)], n) * K
F2 = curve([(0, 1000), (.12, 940), (.33, 830), (.375, 1350), (.455, 1450), (.50, 1150), (.62, 930), (.86, 800), (.98, 760)], n) * K
v = reson(src, F1, 80) * 1.0 + reson(src, F2, 100) * (.62 - .5 * nasal) + reson(src, np.full(n, 2500 * K), 160) * (.16 - .10 * nasal) + reson(src, np.full(n, 3400 * K), 220) * .07
amp = curve([(0, 0), (.03, .9), (.22, 1), (.33, .62), (.375, .40), (.455, .40), (.50, 1), (.68, .95), (.88, .5), (.97, 0)], n)
save('OHNO.WAV', v * amp)
# a bang: a crack, noise that gets darker, a thump that falls, and bits of metal that come down
T = 1.5; n = int(S * T); t = np.arange(n) / S; w = rng.normal(0, 1, n); cut = 5200 * np.exp(-t * 4.2) + 130; a = 1 - np.exp(-2 * np.pi * cut / S); y = np.zeros(n); p = q = 0.0
for i in range(n): p += a[i] * (w[i] - p); q += a[i] * (p - q); y[i] = q
y = y / np.sqrt(np.maximum(a, .004)) * np.exp(-t * 3.1)
y = y / np.abs(y).max() + .75 * np.sin(2 * np.pi * np.cumsum(38 + 95 * np.exp(-t * 9)) / S) * np.exp(-t * 4) + w * .5 * np.exp(-t * 90)
for at, f in ((.62, 2350), (.74, 3100), (.90, 2650), (1.02, 3550), (1.10, 2900), (1.22, 3300)):
    k = int(at * S); u = np.arange(n - k) / S; y[k:] += .16 * np.exp(-u * 38) * (np.sin(2 * np.pi * f * u) + .6 * np.sin(2 * np.pi * f * 1.52 * u))
save('BANG.WAV', y * np.minimum(1, (T - t) * 6))

# drift.py: blown snow as tiles: r, g, b: the same thin veil at three moments, drawn out by the turbulence it was carried in; a: single grains, streaked by the shutter
import math, numpy as np
from scipy import ndimage as ND
def veils(W=1024, H=512, seed=4):
    """a pattern carried through a turbulent flow: for each point back along its way to where it came from"""
    r = np.random.default_rng(seed); X, Y = np.meshgrid(np.arange(W, dtype=np.float32), np.arange(H, dtype=np.float32)); L = float(W); modes = []
    for k in (1, 2, 3, 4, 6, 8, 11, 15, 21, 29):   # (whole waves: the tile repeats)
        for _ in range(5):
            a = r.uniform(0, 2 * math.pi); kx, ky = round(k * math.cos(a)), round(k * math.sin(a) * H / W)
            if kx or ky: K = math.hypot(kx / W, ky / H) * 2 * math.pi; modes.append((2 * math.pi * kx / W, 2 * math.pi * ky / H, 3.4 * (k ** -.42) / K / math.sqrt(5), r.uniform(0, 6.28), r.normal() * .10 * k ** .6))
    def flow(x, y, t):
        u, v = np.zeros_like(x), np.zeros_like(x)
        for kx, ky, a, p, w in modes: s = np.sin(kx * x + ky * y + p + w * t) * a; u += -s * ky; v += s * kx
        return u, v * .55          # (flatter than wide: it hugs the ground)
    def back(T, n=36, span=36.):
        x, y = X.copy(), Y.copy(); dt = span / n
        for i in range(n): u, v = flow(x, y, T - (i + .5) * dt); x -= u * dt; y -= v * dt
        return x, y
    src = np.zeros((H, W), np.float32)
    for w, a, sx in ((64, 1., 2.2), (30, .75, 2.4), (13, .55, 2.6), (5, .40, 2.6)): n = ND.gaussian_filter(r.standard_normal((H, W)).astype(np.float32), (w / 2.6, w * sx / 2.6), mode='wrap'); src += a * n / n.std()
    src /= src.std(); out = []
    for i in range(3):
        x, y = back(i * 5.0); a = ND.map_coordinates(src, [y % H, x % W], order=1, mode='grid-wrap'); a = ND.gaussian_filter1d(ND.uniform_filter1d(a, 15, axis=1, mode='wrap'), .6, axis=0, mode='wrap'); out.append(a)   # (the shutter)
    m, s = np.mean(out), np.std(out); return [np.clip(.5 + (a - m) / s * .19, 0, 1) for a in out]
def grains(W=1024, H=512, num=5200, seed=9):
    r = np.random.default_rng(seed); a = np.zeros((H, W), np.float32); clump = ND.gaussian_filter(r.standard_normal((H, W)).astype(np.float32), (14, 60), mode='wrap'); clump = np.clip(.35 + clump / clump.std() * .55, .03, 3); p = np.cumsum(clump.ravel()); at = np.searchsorted(p, r.random(num) * p[-1])
    for i in at:
        x, y = i % W + r.random(), i // W + r.random(); l = r.uniform(16, 74); wd = r.uniform(.55, .95) * (1 + 1.2 * r.random() ** 8); b = .10 + .9 * r.random() ** 4; sl = r.normal() * .035; n = int(l) + 5; xs = np.arange(-3, n); u = xs / l; e = np.clip(np.minimum(u, 1 - u) * 5 + .15, 0, 1); yy = y + sl * (xs - l / 2)
        for k in range(-3, 4): iy = np.floor(yy).astype(int) + k; w = np.exp(-.5 * ((iy + .5 - yy) / wd) ** 2) * e * b; np.add.at(a, (iy % H, (int(x) + xs) % W), w.astype(np.float32))
    return np.clip(a, 0, 1)
def tiles(): return np.stack(veils() + [grains()], 2)

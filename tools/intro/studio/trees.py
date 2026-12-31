# trees.py: the shade of two bare trees beside the shot, on the level ground (1: full sun)
import math, numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ND
from geo import SUN_EL, TO_SUN
TO = -TO_SUN[:2] / TO_SUN[2]   # (where a point one up throws its shade)
X0, X1, Y0, Y1 = -2.3, 2.3, -1.15, 1.725
def grow(rng, at, H, r0):
    """a bare tree -> its pieces: from, to, radius there"""
    out = []
    def limb(p, d, length, r, level):
        n = max(3, int(length / (.35 if level == 0 else .16))); step = length / n; kids = []
        for i in range(n):
            u = i / n; d = d + rng.normal(size=3) * (.03 if level == 0 else .13) + np.array([0, 0, .035 * level]); d /= np.linalg.norm(d); q = p + d * step; ra, rb = r * (1 - .80 * u), r * (1 - .80 * (u + 1 / n)); out.append((p, q, ra, rb))
            if level < 3 and (u > .12 if level == 0 else u > .22):
                for _ in range(rng.poisson((1.25, .85, .55)[level])): kids.append((q, d, rb, u))
            p = q
        for q, dd, rr, u in kids:
            side = rng.normal(size=3); side -= dd * (side @ dd); side /= np.linalg.norm(side); a = rng.uniform(.75, 1.15) if level == 0 else rng.uniform(.5, .95); v = dd * math.cos(a) + side * math.sin(a)
            limb(q, v / np.linalg.norm(v), length * (.42, .46, .42)[level] * (1 - .75 * u) * rng.uniform(.55, 1.15), rr * rng.uniform(.34, .55), level + 1)
    limb(np.array(at, float), np.array([.02, .01, 1.]), H, r0, 0); return out
def shade(px, trees, soft=.0042, k=2):
    W, H = int((X1 - X0) * px), int((Y1 - Y0) * px); bins = {}
    for at, h, r0, seed in trees:
        for p, q, ra, rb in grow(np.random.default_rng(seed), at, h, r0):
            z = (p[2] + q[2]) / 2; a, b = p[:2] + TO * p[2], q[:2] + TO * q[2]
            if max(a[0], b[0]) < X0 - .3 or min(a[0], b[0]) > X1 + .3 or max(a[1], b[1]) < Y0 - .3 or min(a[1], b[1]) > Y1 + .3: continue
            bins.setdefault(int(math.log2(max(z, .4) / .4) * 3), []).append((a, b, ra, rb))
    T = np.ones((H, W), np.float32); at = lambda v: ((v[0] - X0) * px * k, (Y1 - v[1]) * px * k)
    for i, segs in sorted(bins.items()):
        im = Image.new('L', (W * k, H * k), 0); d = ImageDraw.Draw(im)
        for a, b, ra, rb in segs:
            t = b - a; n = np.array([-t[1], t[0]]); l = np.linalg.norm(n); n = n / max(l, 1e-6)
            w0, w1 = max(ra, .25 / px / k), max(rb, .25 / px / k); d.polygon([at(a + n * w0), at(b + n * w1), at(b - n * w1), at(a - n * w0)], fill=255)
        c = np.asarray(im, np.float32).reshape(H, k, W, k).mean((1, 3)) / 255; z = .4 * 2 ** ((i + .5) / 3); T *= 1 - ND.gaussian_filter(c, soft * z / math.sin(SUN_EL) * px)
    return T
def beside(x, y, z): return (x - TO[0] * z, y - TO[1] * z, 0)
def picture(px=160):
    """the two of them, one on either side of the frame; thinner over the name"""
    side = lambda off, up: beside(.559 * off, .829 * off, up); T = shade(px, [(side(1.36, 4.6), 13, .17, 5), (side(-1.24, 4.0), 12, .15, 11)])
    u, v = np.meshgrid(np.linspace(X0, X1, T.shape[1]), np.linspace(Y1, Y0, T.shape[0])); return 1 - (1 - T) * (1 - .62 * np.exp(-((u / .74) ** 2 + ((v - .01) / .34) ** 2) ** 2))

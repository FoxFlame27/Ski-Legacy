# The railways' ballast: crushed gneiss, every stone a small faceted solid of its own, seen from above; the tile repeats
# every 2 m. ballast.webp: colour + height (alpha: the snow fills the gaps first); ballast_n.webp: normal xy, roughness, stone id
import sys, numpy as np, numba as nb
from PIL import Image
N, TILE = 1024, 2.0
rng = np.random.default_rng(41)

@nb.njit(cache=True)
def stamp(H, I, cx, cy, z, r, planes, k, N):
    R = int(r * 1.25) + 2
    for j in range(-R, R + 1):
        for i in range(-R, R + 1):
            x, y = int(cx) + i, int(cy) + j
            dx, dy = x + .5 - cx, y + .5 - cy
            h = 1e9
            for p in planes:
                v = (p[3] - p[0] * dx - p[1] * dy) / p[2]
                if v < h: h = v
            if h <= 0: continue
            h += z
            a, b = y % N, x % N
            if h > H[a, b]: H[a, b] = h; I[a, b] = k

H = np.full((N, N), -40.0); I = np.zeros((N, N), np.int32)
px = N / TILE
k = 0
for layer, (n, z0) in enumerate([(5200, -26), (5200, -13), (4300, 0)]):
    # an even scatter: the best of a few candidates
    pts = (np.stack(np.meshgrid(np.arange(int(n ** .5)), np.arange(int(n ** .5))), -1).reshape(-1, 2) + rng.uniform(-.1, 1.1, (int(n ** .5) ** 2, 2))) * N / int(n ** .5)
    for cx, cy in rng.permutation(pts):
        k += 1
        r = rng.uniform(.013, .027) * px * (1.25 if rng.random() < .12 else 1)
        m = rng.integers(7, 11)
        pl = []
        el = rng.uniform(.7, 1.25)
        a0 = rng.uniform(0, 6.283)
        for q in range(m):      # its sides, steep
            a = a0 + (q + rng.uniform(-.3, .3)) * 6.283 / m
            nz = rng.uniform(.25, .75); s = (1 - nz * nz) ** .5
            pl.append((np.cos(a) * s, np.sin(a) * s * el, nz, r * rng.uniform(.62, 1.0)))
        for q in range(2):      # its broken faces on top
            a = rng.uniform(0, 6.283); t = rng.uniform(.05, .5)
            pl.append((np.cos(a) * t, np.sin(a) * t, (1 - t * t) ** .5, r * rng.uniform(.45, .8)))
        stamp(H, I, cx, cy, z0 + rng.uniform(-5, 5), r, np.array(pl), k, N)

def blur(a, s):
    f = np.fft.rfft2(a); y = np.fft.fftfreq(N)[:, None]; x = np.fft.rfftfreq(N)[None]
    return np.fft.irfft2(f * np.exp(-2 * (np.pi * s) ** 2 * (x * x + y * y)), (N, N))
def noise(s, e=1.0):
    a = blur(rng.standard_normal((N, N)), s); a -= a.mean(); return a / a.std() * e
rough = noise(1.1, .5) + noise(3, .5)
Hs = blur(H, .7) + rough * .35
gx = (np.roll(Hs, -1, 1) - np.roll(Hs, 1, 1)) / 2; gy = (np.roll(Hs, -1, 0) - np.roll(Hs, 1, 0)) / 2
n = np.stack([-gx, -gy, np.full_like(gx, 1.0)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)
ao = np.clip(.5 + (Hs - blur(Hs, 14)) / 26, 0, 1) * .55 + np.clip(.5 + (Hs - blur(Hs, 5)) / 12, 0, 1) * .45
ids = k + 1
tone = rng.normal(0, 1, ids); kind = rng.random(ids)
pal = np.array([[.300, .292, .280], [.262, .262, .264], [.345, .322, .292], [.275, .285, .268], [.470, .455, .430]])
c = pal[np.select([kind < .42, kind < .70, kind < .86, kind < .95], [0, 1, 2, 3], 4)] * (1 + .17 * np.clip(tone, -2, 2))[:, None]
C = c[I] * (1 + .10 * noise(.8)[..., None] + .07 * noise(5)[..., None])
C = C * (.30 + .95 * ao[..., None] ** 1.15)
C = np.clip(C, .01, 1)
srgb = np.where(C < .0031308, C * 12.92, 1.055 * C ** (1 / 2.4) - .055)
h = np.clip((Hs - np.percentile(Hs, 1)) / (np.percentile(Hs, 99) - np.percentile(Hs, 1)), 0, 1)
D = sys.argv[1]
Image.fromarray((np.concatenate([srgb, h[..., None]], -1) * 255 + .5).clip(0, 255).astype(np.uint8), 'RGBA').save(D + '/ballast.webp', quality=88, method=6)
ro = np.clip(.80 + .10 * (rng.random(ids)[I] - .5) - .08 * h, 0, 1)
Image.fromarray((np.stack([n[..., 0] * .5 + .5, n[..., 1] * .5 + .5, ro, (I * 37 % 255) / 255], -1) * 255 + .5).clip(0, 255).astype(np.uint8), 'RGBA').save(D + '/ballast_n.webp', quality=92, method=6)

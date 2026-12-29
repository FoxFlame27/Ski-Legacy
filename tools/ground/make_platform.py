# The stations' platforms: platform_pave.webp (concrete paving in half bond, 4 x 4 m: slabs of 1 x 0.5 m) and
# platform_edge.webp (4 m along x 1.31 m from the edge: the edge slabs, the white line, the ribbed guide strip), each
# with its _n (normal xy, height, 1). u runs along the track, v away from it.   python3 make_platform.py <public/textures/ground>
import sys, numpy as np
from PIL import Image
D = sys.argv[1]
rng = np.random.default_rng(77)
PX = 512   # per metre

def blur(a, s):
    f = np.fft.rfft2(a); y = np.fft.fftfreq(a.shape[0])[:, None]; x = np.fft.rfftfreq(a.shape[1])[None]
    return np.fft.irfft2(f * np.exp(-2 * (np.pi * s) ** 2 * (x * x + y * y)), a.shape)
def noise(sh, s):
    a = blur(rng.standard_normal(sh), s); a -= a.mean(); return a / a.std()
def lin(h): c = np.array([int(h[i:i + 2], 16) for i in (1, 3, 5)]) / 255; return np.where(c < .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
def sm(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def out(name, C, H, depth):
    C = np.clip(C, 0, 1); s = np.where(C < .0031308, C * 12.92, 1.055 * C ** (1 / 2.4) - .055)
    Image.fromarray((s * 255 + .5).astype(np.uint8), 'RGB').save(f'{D}/{name}.webp', quality=90, method=6)
    h = H * depth * PX
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2; gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / 2
    n = np.stack([-gx, -gy, np.ones_like(gx)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)
    Image.fromarray((n * 127.5 + 127.5 + .5).clip(0, 255).astype(np.uint8), 'RGB').save(f'{D}/{name}_n.webp', quality=92, method=6)
def concrete(sh, base, tone):
    """cast concrete: fine sand, a few pores, stains"""
    g = noise(sh, .7) * .050 + noise(sh, 2.2) * .035 + noise(sh, 24) * .040 + noise(sh, 90) * .045
    spk = rng.random(sh); peb = blur((spk > .985).astype(float), .9) * 6 - blur((spk < .012).astype(float), .8) * 8
    return base * (tone * (1 + g + .055 * np.clip(peb, -2, 2)))[..., None]
def joint(d, w, r):   # d: metres from the joint's middle -> (1 in the joint, the slab's rounded arris 0..1)
    return 1 - sm(w * .7, w * 1.3, d), sm(w, w + r, d)

# ---- the paving
N = 4 * PX
y, x = (np.mgrid[0:N, 0:N] + .5) / PX
row = np.floor(y / .5).astype(int); xs = x + (row % 2) * .5; col = np.floor(xs).astype(int) % 4
tone = 1 + .085 * rng.standard_normal((8, 4)); warm = .018 * rng.standard_normal((8, 4, 1)) * np.array([1, .2, -1])
d = np.minimum(np.minimum(y % .5, .5 - y % .5), np.minimum(xs % 1, 1 - xs % 1))
d = d + noise((N, N), 3) * .0006
j, a = joint(d, .0045, .006)
C = concrete((N, N), lin('#8b8882') + warm[row, col] * .3, tone[row, col])
dirt = np.exp(-d / .035) * (.5 + .5 * np.clip(noise((N, N), 40), -1, 1))
C *= (1 - .20 * dirt)[..., None]
C = C * (1 - j[..., None]) + (lin('#3b3833') * (1 + .35 * noise((N, N), 1.2)[..., None])) * j[..., None]
H = a * 1.0 + noise((N, N), 1.0) * .035 + noise((N, N), 60) * .10 + rng.uniform(-.12, .12, (8, 4))[row, col]
out('platform_pave', C, H, .006)

# ---- the edge
M = 672; V = 1.31
y, x = (np.mgrid[0:M, 0:N] + .5) / PX * np.array([V / (M / PX), 1])[:, None, None]
k2 = np.floor(x / 2).astype(int); k5 = np.floor(x / .5).astype(int)
e = y < .72
g = (y > .94) & (y < 1.30)
t2 = np.array([1.0, 1.06])[k2]; t5 = (1 + .05 * rng.standard_normal(8))[k5]
C = concrete((M, N), lin('#a9a59c'), t2)
G = concrete((M, N), lin('#cfcbbd'), t5)
B = concrete((M, N), lin('#8b8882'), np.ones((M, N)))
C = np.where(e[..., None], C, np.where(g[..., None], G, B))
sh = noise((M, N), 1.4)   # the white line: road paint, worn where people step over it
wear = sm(.25, 1.5, noise((M, N), 26) * .8 + sh * .55)
on = sm(.744, .750, y) * (1 - sm(.862, .868, y)) * (1 - .75 * wear)
C = C * (1 - on[..., None]) + (lin('#ece9e0') * (1 + .03 * sh[..., None])) * on[..., None]
d = np.where(e, np.minimum(np.minimum(x % 2, 2 - x % 2), .72 - y), np.where(g, np.minimum(np.minimum(x % .5, .5 - x % .5), np.minimum(y - .94, 1.30 - y)), np.minimum(np.abs(y - .72), np.abs(y - .94))))
j, a = joint(np.abs(d), .0045, .007)
j = np.where(y < .01, 0, j)
C *= (1 - .16 * np.exp(-np.abs(d) / .03) * (.6 + .4 * np.clip(noise((M, N), 40), -1, 1)))[..., None]
C = C * (1 - j[..., None]) + lin('#3b3833') * j[..., None]
rib = np.zeros((M, N))
for q in range(6):
    c = .98 + q * .055 + .013
    rib = np.maximum(rib, 1 - sm(.0095, .0165, np.abs(y - c)))
rib *= sm(.012, .02, np.minimum(x % .5, .5 - x % .5))
C *= (1 - .20 * (np.where(g, 1 - rib, 0)))[..., None]
grip = np.where(e & (y < .62) & (y > .10), .10 * np.maximum(0, np.sin(y * 2 * np.pi / .02)), 0)   # (the anti-slip grooves)
C *= (1 - .10 * np.where(e & (y < .62) & (y > .10), np.maximum(0, -np.sin(y * 2 * np.pi / .02)), 0))[..., None]
H = a + rib * .85 * g + grip + noise((M, N), 1.0) * .035 + on * .06
out('platform_edge', C, H, .006)

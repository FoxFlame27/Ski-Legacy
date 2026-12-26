"""The surfaces of a real car's cabin, drawn from what the photographs show (numpy + PIL):
walnut veneer with open pores, perforated leather, a drilled speaker plate, brushed aluminium.
usage: cabin_textures.py <out dir>.  Every map tiles; colours are sRGB."""
import sys, numpy as np
from PIL import Image
from scipy import ndimage as nd
O = sys.argv[1]
rng = np.random.default_rng(7)

def noise(h, w, sy, sx, seed):
    r = np.random.default_rng(seed).standard_normal((h, w))
    n = nd.gaussian_filter(r, (sy, sx), mode='wrap')
    return n / n.std()

def save(a, name): Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype('u1')).save(f'{O}/{name}.png')

def walnut(name, dark, light, seed, W=2048, H=512):
    """W x H for 60 x 15 cm, the grain along x: slow bands of heartwood, wavy year rings, short dark pores"""
    y = np.arange(H)[:, None] / H
    warp = noise(H, W, 40, 260, seed) * .055 + noise(H, W, 14, 90, seed + 1) * .010
    t = (y + warp) * 2 * np.pi
    ring = sum(a * np.sin(k * t + p) for k, a, p in ((3, .5, .3), (7, .55, 1.9), (12, .45, 4.0), (19, .35, 2.2), (31, .25, .7)))
    band = noise(H, W, 26, 420, seed + 2) * .55
    fine = noise(H, W, .8, 60, seed + 3) * .34 + noise(H, W, 2.2, 140, seed + 4) * .34
    v = ring * .42 + band + fine
    v = (v - v.mean()) / v.std()
    k = np.clip(.5 + v * .23, 0, 1)[..., None]
    c = np.array(dark) * (1 - k) + np.array(light) * k
    pores = nd.gaussian_filter((np.random.default_rng(seed + 5).random((H, W)) > .9988).astype(float), (.55, 9), mode='wrap')
    pores = np.clip(pores / .020, 0, 1)[..., None]
    c = c * (1 - .45 * pores)
    c *= 1 + .05 * noise(H, W, 1, 6, seed + 6)[..., None] * .4
    save(c, name)

def perforated(name, base, n=16, px=512):
    """leather with rows of pin holes, every second row shifted: n holes across 5.6 cm"""
    y, x = np.mgrid[0:px, 0:px] / px * n
    row = np.floor(y)
    fx = (x + .5 * (row % 2)) % 1 - .5; fy = y % 1 - .5
    r = np.hypot(fx, fy)
    hole = 1 - np.clip((r - .17) / .07, 0, 1)
    rim = np.exp(-((r - .28) / .06) ** 2)
    g = 1 + .10 * noise(px, px, 1.6, 1.6, 21) * .5 + .05 * noise(px, px, 22, 22, 22)
    c = np.array(base)[None, None] * g[..., None] * (1 + .16 * rim[..., None])
    save(c * (1 - hole[..., None]) + np.array([.012, .012, .013]) * hole[..., None], name)

def grille(name, metal, n=20, px=512):
    """a speaker's plate: aluminium drilled in a hexagonal pattern, n holes across 6 cm"""
    y, x = np.mgrid[0:px, 0:px] / px * n
    m = max(2, round(n / .866 / 2) * 2); y = y / n * m
    row = np.floor(y); fx = (x + .5 * (row % 2)) % 1 - .5; fy = (y % 1 - .5) * (n / m)
    r = np.hypot(fx, fy); hole = 1 - np.clip((r - .30) / .07, 0, 1)
    c = np.array(metal)[None, None] * (1 + .03 * noise(px, px, .7, 24, 5))[..., None]
    save(c * (1 - hole[..., None]) + .02 * hole[..., None], name)

walnut('walnut', (.262, .182, .130), (.520, .382, .280), 11)
walnut('ash', (.330, .235, .160), (.600, .465, .335), 23)
perforated('perforated', (.240, .239, .243))
grille('grille', (.66, .665, .67))

def tartan(name, px=1024):
    """the GTI's seat cloth: a black and grey check with fine white and red lines, 12 cm a repeat, in a twill weave"""
    t = (np.arange(px) + .5) / px * 12.0   # cm
    def bands(v):
        c = np.full((len(v), 3), .060)
        def put(a, b, q):
            m = (v % 12 >= a) & (v % 12 < b); c[m] = q
        put(0.0, 2.6, (.215, .215, .222)); put(6.0, 8.6, (.215, .215, .222))
        put(1.15, 1.45, (.060, .060, .062)); put(7.15, 7.45, (.060, .060, .062))
        put(4.20, 4.34, (.62, .62, .63)); put(10.20, 10.34, (.62, .62, .63)); put(4.70, 4.84, (.62, .62, .63)); put(10.70, 10.84, (.62, .62, .63))
        put(3.30, 3.46, (.62, .035, .045)); put(9.30, 9.46, (.62, .035, .045))
        return c
    X = bands(t)[None, :, :]; Y = bands(t)[:, None, :]
    n = 256   # threads across: two up, two down, one further every row
    i = np.floor((np.arange(px) + .5) / px * n).astype(int)
    up = ((i[None, :] + i[:, None]) % 4 < 2)[..., None]
    f = (np.arange(px) + .5) / px * n % 1
    lit = np.where(up[..., 0], .78 + .22 * np.sin(np.pi * f)[None, :], .78 + .22 * np.sin(np.pi * f)[:, None])[..., None]
    c = np.where(up, X, Y) * lit * (1 + .05 * noise(px, px, 1.2, 1.2, 31)[..., None])
    save(c, name)

def honeycomb(name, base, thread, px=1024):
    """Audi RS seat leather: flat hexagons sewn as padded cells (12 cm a repeat: two across, four rows), pin holes in each, a double seam"""
    y, x = np.mgrid[0:px, 0:px] / px
    best = np.full((px, px), 9.); second = np.full((px, px), 9.)
    W, H = .5, .25   # a cell's pitch across and along (of 12 cm)
    for r in range(-1, 6):
        for c in range(-1, 4):
            cx, cy = (c + .5 * (r % 2)) * W, r * H
            dx, dy = np.abs(x - cx) / W, np.abs(y - cy) / H
            d = np.maximum(dx, dx * .5 + dy * .75) * 2   # (1 on the cell's border)
            m = d < best; second = np.where(m, best, np.minimum(second, d)); best = np.where(m, d, best)
    edge = np.clip((second - best) / 2, 0, 1)         # 0 in the seam .. 1 in the middle
    pad = np.sqrt(np.clip(edge * 2.6, 0, 1))           # the cushion rises quickly out of the seam
    gy = np.gradient(nd.gaussian_filter(pad, 5, mode='wrap'), axis=0) * px / 30
    shade = .62 + .38 * pad + np.clip(-gy, -.5, .5) * .30
    n = 48; q = np.mgrid[0:px, 0:px] / px * n; row = np.floor(q[0]); r = np.hypot((q[1] + .5 * (row % 2)) % 1 - .5, q[0] % 1 - .5)
    hole = (1 - np.clip((r - .15) / .09, 0, 1)) * np.clip((edge - .16) / .05, 0, 1)
    g = 1 + .05 * noise(px, px, 1.5, 1.5, 41) + .04 * noise(px, px, 30, 30, 42)
    c = np.array(base)[None, None] * (shade * g)[..., None]
    c = c * (1 - .85 * hole[..., None])
    seam = np.exp(-((edge - .075) / .016) ** 2); dash = (np.sin((x * 1.0 + y * 1.0) * 2 * np.pi * 46) > -.35)   # (the stitches beside the seam)
    save(c * (1 - (seam * dash)[..., None] * .9) + np.array(thread)[None, None] * (seam * dash)[..., None] * .9, name)

def suede(name, base, px=512):
    """Alcantara: a short nap, lighter where it was brushed the other way"""
    g = 1 + .10 * noise(px, px, .8, .8, 51) + .05 * noise(px, px, 3, 3, 52) + .025 * noise(px, px, 26, 40, 53)
    save(np.array(base)[None, None] * g[..., None], name)

def carbon(name, px=512, n=24):
    """carbon fibre, a 2/2 twill under clear lacquer: n tows across 5 cm"""
    t = (np.arange(px) + .5) / px * n; i = np.floor(t).astype(int); f = t % 1
    up = (i[None, :] + i[:, None]) % 4 < 2
    v = np.where(up, .105 + .055 * np.sin(np.pi * f)[None, :], .042 + .030 * np.sin(np.pi * f)[:, None]) * (1 + .08 * noise(px, px, .6, 5, 61))
    save(np.repeat(v[..., None], 3, 2) * np.array([1, 1.005, 1.02]), name)

tartan('tartan')
honeycomb('honeycomb', (.150, .150, .153), (.50, .055, .060))
suede('alcantara', (.205, .205, .210))
suede('alcantara_grey', (.330, .328, .325))
carbon('carbon')
print('drawn')

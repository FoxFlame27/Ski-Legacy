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

walnut('walnut', (.205, .120, .074), (.520, .345, .225), 11)
perforated('perforated', (.115, .114, .116))
grille('grille', (.66, .665, .67))
print('drawn')

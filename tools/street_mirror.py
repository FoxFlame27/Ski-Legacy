"""What the houses' windows mirror (public/textures/street_mirror.webp, the game's Renderer::setStreetMirror).
street_mirror.py <folder of s<spot>_<d|n><0..5>.png> <out.webp>
Three spots in the village (game/window_view.h STREET_SPOTS), six level photos of the game each by day and by night, 60 degrees
apart (fov 60 upright, 16:9; photo i looks along sin, cos of i * 60 degrees). Out: 4096 x 4092, six rows: spot 0 by day, by
night, spot 1 by day ... each across 360 degrees (the middle: +z; it grows to the left), 30 degrees up to 26 down."""
import sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates
src, out = sys.argv[1], sys.argv[2]
W, H, UP, DOWN = 4096, 682, 30.0, 26.0
az = ((np.arange(W) + .5) / W - .5) * 2 * np.pi
el = np.radians(UP - (np.arange(H) + .5) / H * (UP + DOWN))
A, E = np.meshgrid(az, el)
lin = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 0, 1) ** (1 / 2.4) - .055)
rows = []
for s in range(3):
    for t in 'dn':
        acc, sw = np.zeros(A.shape + (3,)), np.zeros(A.shape)
        for i in range(6):
            m = lin(np.asarray(Image.open(f'{src}/s{s}_{t}{i}.png').convert('RGB'), float) / 255)
            h, w = m.shape[:2]
            m = np.stack([gaussian_filter(m[..., k], h / 1080 * .45) for k in range(3)], -1)
            f = h / 2 / np.tan(np.radians(30))
            d = (A - i * np.pi / 3 + np.pi) % (2 * np.pi) - np.pi
            ok = np.abs(d) < np.radians(42)
            u = np.maximum(np.cos(d), .1)
            y, x = h / 2 - np.tan(E) / u * f, w / 2 - np.tan(np.clip(d, -1.2, 1.2)) * f
            edge = np.clip((np.minimum(x, w - 1 - x) - w * .12) / (w * .05), 1e-4, 1)
            wt = edge * ok
            px = np.stack([map_coordinates(m[..., k], [np.clip(y, 0, h - 1), np.clip(x, 0, w - 1)], order=1) for k in range(3)], -1)
            acc += px * wt[..., None]; sw += wt
        p = acc / np.maximum(sw, 1e-6)[..., None]
        if t == 'd': print('spot', s, 'brightest tenth by day', round(float(np.percentile(p.mean(-1), 90)), 3))
        rows.append(p)
im = (srgb(np.concatenate(rows)) * 255 + .5).clip(0, 255).astype(np.uint8)
Image.fromarray(im).save(out, quality=88, method=5)
print(im.shape)

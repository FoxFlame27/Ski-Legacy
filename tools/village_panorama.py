"""The village all round, out of focus: what the rooms' misted windows show below High (public/textures/window_village.webp).
village_panorama.py <folder of a_d0..5.png and a_n0..5.png> <out.webp>
Six photos of the game a time of day, level, 60 degrees apart, from the village square (fov 60 upright, 16:9); above by day, below at
night, 1024 x 256 each: across 360 degrees (the middle: where a room's windows look), up and down 40 degrees."""
import sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates
src, out = sys.argv[1], sys.argv[2]
W, H, FOV = 1024, 256, 60.0
S = 2
az = ((np.arange(W * S) + .5) / (W * S) - .5) * 2 * np.pi
el = np.radians(40 - (np.arange(H * S) + .5) / (H * S) * 80)
A, E = np.meshgrid(az, el)
lin = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 0, 1) ** (1 / 2.4) - .055)
rows = []
for t in 'dn':
    acc = np.zeros(A.shape + (3,)); sw = np.zeros(A.shape)
    for i in range(6):
        m = lin(np.asarray(Image.open(f'{src}/a_{t}{i}.png').convert('RGB'), float) / 255)
        h, w = m.shape[:2]; f = h / 2 / np.tan(np.radians(FOV / 2))
        d = (A - i * np.pi / 3 + np.pi) % (2 * np.pi) - np.pi       # (each photo looks along sin, cos of i * 60 degrees)
        ok = np.abs(d) < 1.0
        x = w / 2 - np.tan(np.clip(d, -1.2, 1.2)) * f               # (the angle grows to the left: +z ahead, +x to your left)
        y = h / 2 - np.tan(E) / np.cos(np.clip(d, -1.2, 1.2)) * f
        edge = np.clip(np.minimum(x, w - 1 - x) / (w * .10), 0, 1)
        yy = np.clip(y, 0, h - 1)                                    # (beyond the photo's top and foot: its edge goes on)
        wt = edge * ok
        px = np.stack([map_coordinates(m[..., k], [yy, np.clip(x, 0, w - 1)], order=1) for k in range(3)], -1)
        acc += px * wt[..., None]; sw += wt
    p = acc / np.maximum(sw, 1e-6)[..., None]
    b = np.stack([gaussian_filter(p[..., k], (3.0 * S, 2.4 * S), mode=('nearest', 'wrap')) for k in range(3)], -1)
    glow = np.stack([gaussian_filter(p[..., k], (9 * S, 8 * S), mode=('nearest', 'wrap')) for k in range(3)], -1)
    b = b * .8 + glow * .2
    rows.append(b.reshape(H, S, W, S, 3).mean((1, 3)))
o = (srgb(np.concatenate(rows)) * 255 + .5).clip(0, 255).astype('uint8')
Image.fromarray(o).save(out, quality=88, method=6)
print(out, o.shape, [float(r.mean().round(3)) for r in rows])

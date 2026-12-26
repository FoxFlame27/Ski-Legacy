"""The village all round, sharp: what the rooms' windows show below High (public/textures/window_village.webp).
village_panorama.py <folder of a_d0..5.png and a_n0..5.png> <out.webp>
Six photos of the game a time of day, level, 60 degrees apart, from the village square (fov 60 upright, 16:9); above by day, below at
night, 4096 x 912 each: across 360 degrees (the middle: where a room's windows look), up and down 40 degrees."""
import sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates, sobel
src, out = sys.argv[1], sys.argv[2]
W, H, FOV = 4096, 912, 60.0
S = 1
az = ((np.arange(W * S) + .5) / (W * S) - .5) * 2 * np.pi
el = np.radians(40 - (np.arange(H * S) + .5) / (H * S) * 80)
A, E = np.meshgrid(az, el)
lin = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 0, 1) ** (1 / 2.4) - .055)
def spot(d, E, tilt, h, w):
    # where in a photo (its middle looking `tilt` up) the direction d sideways, E up lies
    f = h / 2 / np.tan(np.radians(FOV / 2)); c, s = np.cos(tilt), np.sin(tilt)
    x, y, z = np.sin(d) * np.cos(E), np.sin(E), np.cos(d) * np.cos(E)
    v, u = y * c - z * s, np.maximum(y * s + z * c, .05)
    return h / 2 - v / u * f, w / 2 - x / u * f
# The photos are taken level only as far as the ground is: each one's tilt, from what two neighbours both show
P = [np.asarray(Image.open(f'{src}/a_d{i}.png').convert('L'), float) for i in range(6)]
PB = {b: [gaussian_filter(p, b) for p in P] for b in (6, 2.5, 1)}
TA, TE = np.meshgrid(np.radians(np.linspace(22, 38, 220)), np.radians(np.linspace(18, -16, 300)))
def match(i, a, b, blur):
    p = map_coordinates(PB[blur][i], spot(TA, TE, a, *P[i].shape), order=1, mode='nearest')
    q = map_coordinates(PB[blur][(i + 1) % 6], spot(TA - np.pi / 3, TE, b, *P[i].shape), order=1, mode='nearest')
    return np.corrcoef(sobel(p, 0).ravel(), sobel(q, 0).ravel())[0, 1]
tilt = np.zeros(6)
for blur, reach, step in ((6, 5., .5), (6, 1.5, .25), (2.5, .6, .1), (2.5, .3, .05), (1, .12, .02)):
    for _ in range(4):
        for i in range(6):
            tries = tilt[i] + np.radians(np.arange(-reach, reach + 1e-6, step))
            tilt[i] = max(tries, key=lambda v: match(i, v, tilt[(i + 1) % 6], blur) + match((i - 1) % 6, tilt[(i - 1) % 6], v, blur))
print('tilt', np.degrees(tilt).round(2), 'match', [round(float(match(i, tilt[i], tilt[(i + 1) % 6], 1)), 2) for i in range(6)])
rows = []
for t in 'dn':
    acc = np.zeros(A.shape + (3,)); sw = np.zeros(A.shape)
    for i in range(6):
        m = lin(np.asarray(Image.open(f'{src}/a_{t}{i}.png').convert('RGB'), float) / 255)
        h, w = m.shape[:2]
        d = (A - i * np.pi / 3 + np.pi) % (2 * np.pi) - np.pi       # (each photo looks along sin, cos of i * 60 degrees)
        ok = np.abs(d) < 1.0
        y, x = spot(np.clip(d, -1.2, 1.2), E, tilt[i], h, w)         # (the angle grows to the left: +z ahead, +x to your left)
        edge = np.clip((np.minimum(x, w - 1 - x) - w * .10) / (w * .05), 1e-4, 1)
        yy = np.clip(y, 0, h - 1)                                    # (beyond the photo's top and foot: its edge goes on)
        wt = edge * ok
        px = np.stack([map_coordinates(m[..., k], [yy, np.clip(x, 0, w - 1)], order=1) for k in range(3)], -1)
        acc += px * wt[..., None]; sw += wt
    p = acc / np.maximum(sw, 1e-6)[..., None]
    # (above and below the photos their edge goes on: ever softer sideways there, or it draws streaks)
    lim = np.degrees(np.arctan(np.tan(np.radians(FOV / 2)) * np.cos((A + np.pi / 6) % (np.pi / 3) - np.pi / 6)))
    over = np.abs(np.degrees(E)) - lim
    b = p
    for sig, a, z in ((12, -2.0, 0.5), (45, 0.0, 3.0), (140, 2.0, 8.0)):
        k = np.clip((over - a) / (z - a), 0, 1)[..., None]; k = k * k * (3 - 2 * k)
        b = b * (1 - k) + np.stack([gaussian_filter(p[..., c], (sig * .35, sig), mode=('nearest', 'wrap')) for c in range(3)], -1) * k
    rows.append(b.reshape(H, S, W, S, 3).mean((1, 3)))
o = (srgb(np.concatenate(rows)) * 255 + .5).clip(0, 255).astype('uint8')
Image.fromarray(o).save(out, quality=88, method=6)
print(out, o.shape, [float(r.mean().round(3)) for r in rows])

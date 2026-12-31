# make_far_trees.py <sprites folder> <out.webp>: the far forest's trees as one small picture (Dec 31 2026, before: striped
# cones worked out in the shader, nothing like the trees near by). 6 columns x 4 rows of 128 x 192: the game's five trees,
# four turns each (tree_sprites.py), and clumps of three or four that stand for a whole group from far away.
# Colours as shaders.h's pine shading has them beyond 130 m (needles, snow), stored sRGB; A: the outline.
import sys, numpy as np
from PIL import Image
D, OUT = sys.argv[1].rstrip('/') + '/', sys.argv[2]
CW, CH, PAD = 128, 192, 4
T = ('spruce_a', 'spruce_b', 'fir', 'laden', 'young')
lin = lambda c: np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-6) ** (1 / 2.4) - 0.055)
ss = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
mix = lambda a, b, t: a + (b - a) * t
def shade(t):   # pineNeedle, pineTexSnow
    r, g, b = t[..., 0], t[..., 1], t[..., 2]; hi, lo = t.max(-1), t.min(-1)
    lum = (t * [0.2126, 0.7152, 0.0722]).sum(-1); k = np.clip(lum / 0.08, 0.15, 2.2)[..., None]
    c = mix(t * 1.45, mix(np.array([0.011, 0.021, 0.014]), np.array([0.040, 0.060, 0.032]), ss(0.4, 1.8, k)) * (0.6 + 0.4 * k), 0.3)
    hoar = ss(0.6, 0.85, lo / np.maximum(hi, 1e-4)); c[..., 0] = mix(np.minimum(c[..., 0], c[..., 1] * 0.66), c[..., 0], hoar)
    c = mix((c * [0.2126, 0.7152, 0.0722]).sum(-1)[..., None], c, 0.80); bark = (r > g * 1.08)[..., None]; c = np.where(bark, t * 0.62, c)
    s = ss(0.6, 0.82, lo / np.maximum(hi, 1e-4)) * ss(0.12, 0.3, hi)
    return mix(c, np.array([0.82, 0.845, 0.875]), s[..., None])
def load(t, q):
    a = np.asarray(Image.open(f'{D}sp_{t}_{q}.png').convert('RGBA')).astype(float) / 255
    return np.dstack([shade(lin(a[..., :3])), a[..., 3]])
def resize(p, w, h):   # (premultiplied, linear)
    q = np.dstack([p[..., :3] * p[..., 3:], p[..., 3]]); o = np.dstack([np.asarray(Image.fromarray(q[..., k].astype(np.float32)).resize((w, h), Image.BOX if w < p.shape[1] / 2 else Image.LANCZOS)) for k in range(4)])
    o = np.clip(o, 0, 1); return np.dstack([o[..., :3] / np.maximum(o[..., 3:], 1e-3), o[..., 3]])
def over(base, p, x, y):
    H, W = base.shape[:2]; h, w = p.shape[:2]; x0, y0 = max(x, 0), max(y, 0); x1, y1 = min(x + w, W), min(y + h, H); s = p[y0 - y:y1 - y, x0 - x:x1 - x]; b = base[y0:y1, x0:x1]
    a = s[..., 3:]; oa = a + b[..., 3:] * (1 - a); b[..., :3] = np.where(oa > 1e-4, (s[..., :3] * a + b[..., :3] * b[..., 3:] * (1 - a)) / np.maximum(oa, 1e-4), b[..., :3]); b[..., 3:] = oa
def bleed(c):   # (the colour goes on beyond the outline: no dark rim in the small copies)
    col, a = c[..., :3] * c[..., 3:], c[..., 3:].copy()
    for _ in range(40):
        k = sum(np.roll(np.roll(a, i, 0), j, 1) for i in (-1, 0, 1) for j in (-1, 0, 1)); q = sum(np.roll(np.roll(col, i, 0), j, 1) for i in (-1, 0, 1) for j in (-1, 0, 1)); e = a < 1e-3
        col = np.where(e & (k > 0), q / np.maximum(k, 1e-6), col); a = np.where(e & (k > 0), 1.0, a)
    return np.dstack([col / np.maximum(a, 1e-3), c[..., 3]])
A = np.zeros((CH * 4, CW * 6, 4)); half = []
S = {(t, q): load(t, q) for t in T for q in range(4)}
for i, t in enumerate(T):
    h, w = S[t, 0].shape[:2]; half.append(w / 2 / (h / 1.06))
    for q in range(4):
        cell = np.zeros((CH, CW, 4)); p = resize(S[t, q], CW - 2 * PAD, CH - PAD); cell[PAD:, PAD:CW - PAD] = p; A[q * CH:(q + 1) * CH, i * CW:(i + 1) * CW] = bleed(cell)
CLUMP = 0.52   # (its half width, of its height)
rng = np.random.default_rng(5)
for q in range(4):
    cell = np.zeros((CH, CW, 4)); px = (CW - 2 * PAD) / (2 * CLUMP); py = (CH - PAD) / 1.06; n = 4 if q % 2 else 3
    xs = np.linspace(-0.30, 0.30, n) + rng.uniform(-0.05, 0.05, n); hs = np.clip(rng.uniform(0.66, 0.98, n), 0, 1); hs[rng.integers(n)] = 1.0; order = rng.permutation(n)
    for k, j in enumerate(order):
        t = T[rng.integers(4)]; p = S[t, int(rng.integers(4))]; h, w = p.shape[:2]; hw = w / 2 / (h / 1.06); s = hs[j]; p = resize(p, max(4, int(2 * hw * s * px)), int(1.06 * s * py)); up = int((1 - k / max(1, n - 1)) * 0.035 * py)
        p = p.copy(); p[..., :3] *= 0.82 + 0.18 * k / (n - 1); over(cell, p, int(CW / 2 + xs[j] * px - p.shape[1] / 2), CH - p.shape[0] - up)
    A[q * CH:(q + 1) * CH, 5 * CW:] = bleed(cell)
half.append(CLUMP); print('half widths', [round(h, 3) for h in half])
im = np.dstack([srgb(np.clip(A[..., :3], 0, 1)), A[..., 3]]); Image.fromarray((np.clip(im, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(OUT, quality=92, method=6, exact=True, alpha_quality=100)
print(im.shape)

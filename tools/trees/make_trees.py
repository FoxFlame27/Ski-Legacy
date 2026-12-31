#!/usr/bin/env python3
"""The mountain's spruces and firs (public/models/trees/*.glb), grown by script: whorls of drooping branches, each a
folded, bent card with its hanging twigs, pads of snow lying on them, a snowy leader at the top.
One tree is 1 unit tall, base at the origin. Four levels of detail in one index buffer (the primitive's extras.lods:
the triangle indices of each): all branches with snow pads; fewer, wider branches; closed jagged skirts; a few skirts.
The atlas (2048 px): twig sprays (green / snowy / sparse; photographed from modelled branches, make_sprays.py ->
tools/trees/sprays) with their normal map, a closed needle fill, bark, snow.
  python3 tools/trees/make_trees.py [name ...]"""
import io, json, math, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'public', 'models', 'trees')

# ------------------------------------------------------------------ the atlas
C = 512                   # a cell's pixels
K = int(os.environ.get('SHARP', 2))   # 2: the picture twice as sharp
def fill(rng):
    """closed needles with snow, for the far skirts: u round the tree, v from the trunk (0) to the tips (1): the
    photographed branches, hanging side by side and row over row (Dec 30 2026: it was drawn, its snow in round dots)"""
    W = 2 * C * K; Hh = C * K; D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sprays'); S = [Image.open(os.path.join(D, n + '.webp')).convert('RGBA') for n in ('green', 'snowy', 'sparse')]
    im = Image.new('RGBA', (W, Hh), (13, 19, 13, 255))
    for row in range(8, -1, -1):   # (the upper boughs hang over the lower ones; the loads lie further in, the tips are green)
        v = -.17 + .118 * row; n = 15; q = float(np.interp(row, (0, 1, 2, 3, 4, 5, 6), (.40, .80, .97, .97, .55, .14, 0)))
        for i in range(n):
            s = S[1] if rng.random() < q else S[2 if rng.random() < q else 0]; L = int(Hh * rng.uniform(.34, .46)); t = s.resize((L, int(L * rng.uniform(.85, 1.05))), Image.LANCZOS)
            if rng.random() < .5: t = t.transpose(Image.FLIP_TOP_BOTTOM)
            t = np.asarray(t.rotate(-90 + rng.uniform(-24, 24), expand=True, resample=Image.BICUBIC)).astype(np.float32); t[..., :3] *= .88 + .015 * row; t[..., 3] = np.where(t[..., 3] > 90, 255, t[..., 3]); t = Image.fromarray(t.clip(0, 255).astype(np.uint8))
            x = int((i + rng.uniform(.1, .9) + .5 * (row % 2)) * W / n) - t.width // 2; y = int(v * Hh + rng.uniform(-.03, .03) * Hh)
            for ox in (-W, 0, W):
                if x + ox < W and x + ox + t.width > 0:
                    c = Image.new('RGBA', im.size, (0, 0, 0, 0)); c.paste(t, (x + ox, y)); im = Image.alpha_composite(im, c)
    return im
def bark(rng, n):
    """a spruce's bark: thin grey-brown scales, wider than high here (the stem draws the picture out to nearly four times its
    height), dark cracks between them, paler at their edges, a little lichen; and its relief"""
    from scipy.spatial import cKDTree
    a, b = 46, 118; gy, gx = np.mgrid[0:b, 0:a]; p = np.stack([(gx + .5 * (gy % 2) + rng.uniform(-.38, .38, gx.shape)) / a, (gy + rng.uniform(-.38, .38, gy.shape)) / b], -1).reshape(-1, 2) % 1
    q = np.concatenate([p + (x, y) for x in (-1, 0, 1) for y in (-1, 0, 1)]); sc = np.array([a, b]); Y, X = np.mgrid[0:n, 0:n] / n
    wob = lambda f, r: np.asarray(Image.fromarray(np.random.default_rng(f).normal(128, 60, (n, n)).clip(0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r)), np.float32); wob = (lambda g: lambda f, r: (lambda v: (v - v.mean()) / v.std())(g(f, r)))(wob)
    d, k = cKDTree(q * sc).query(np.stack([X * a + .16 * wob(1, 5), Y * b + .16 * wob(2, 5)], -1).reshape(-1, 2), 2); e = np.clip((d[:, 1] - d[:, 0]).reshape(n, n) * 2.6, 0, 1); t = rng.random(len(p))[k[:, 0].reshape(n, n) % len(p)]
    hgt = e ** .6 * (.6 + .4 * t); g = (.56 + .44 * e ** .7) * (.86 + .22 * t) * (1 + .07 * wob(3, 1.2)); li = np.clip(wob(4, 22) * .5 - .55, 0, 1) * e
    c = np.array([97, 92, 87.]) * (1 - t[..., None] * .5) + np.array([104, 93, 84.]) * t[..., None] * .5; c = c * g[..., None]; c = c * (1 - li[..., None] * .5) + np.array([118, 116, 100.]) * li[..., None] * .5
    dy, dx = np.gradient(hgt * 5); N = np.stack([-dx, dy, np.ones_like(dx)], -1); N /= np.linalg.norm(N, axis=-1, keepdims=True)
    return Image.fromarray(c.clip(0, 255).astype(np.uint8)).convert('RGBA'), Image.fromarray(((N + 1) * 127.5).astype(np.uint8))
def bleed(im):
    """the colour carried out into the clear pixels, so minified edges keep it"""
    a = np.asarray(im).astype(np.float32); al = a[..., 3:] / 255; rgb = a[..., :3] * al; acc, wt = rgb.copy(), al.copy()
    for r in (2, 4, 8, 16, 32, 64):
        def f(x):
            for ax in (0, 1):
                c = np.cumsum(np.pad(x.astype(np.float64), [(r + 1, r) if i == ax else (0, 0) for i in range(3)], mode='edge'), ax); n = x.shape[ax]
                x = (np.take(c, np.arange(n) + 2 * r, ax) - np.take(c, np.arange(n), ax)) / (2 * r)
            return x
        k = 0.02 ** (math.log2(r)); acc = acc + f(rgb) * k; wt = wt + f(al) * k
    out = np.where(al > 0.98, a[..., :3], acc / np.maximum(wt, 1e-14)); return np.concatenate([out, a[..., 3:]], -1).clip(0, 255).astype(np.uint8)
def atlas():
    rng = np.random.default_rng(7); Q = 2 * C * K; H = Q // 2   # (Q: a big cell's pixels; the photographs have as many)
    A = Image.new('RGBA', (2 * Q, 2 * Q), (0, 0, 0, 0)); NM = Image.new('RGB', A.size, (128, 128, 255)); D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sprays')
    A.paste(fill(np.random.default_rng(19)), (Q, Q)); bk = bark(np.random.default_rng(23), H); A.paste(bk[0], (Q, Q + H)); A.paste(Image.new('RGBA', (H, H), (246, 248, 251, 255)), (Q + H, Q + H))
    photo = lambda n, m: (lambda i: i if i.size[0] == Q else i.resize((Q, Q), Image.LANCZOS))(Image.open(os.path.join(D, n + '.webp')).convert(m))
    def sheet(n, at, k):
        """the snow of a photographed branch by itself: the thick of its loads (k 1: further in, the top layer), shaded by its
        thickness, a normal that rounds it off; where it ends, the photograph's own frosted needles stick out, so its rim
        looks like the bough below it and not like cut paper"""
        a = np.asarray(photo(n, 'RGBA')).astype(np.float32); blur = lambda x, r: np.asarray(Image.fromarray(x).filter(ImageFilter.GaussianBlur(r * K)), np.float32)
        w = (((a[..., :3].min(-1) > 150) & (a[..., 3] > 128)) * 255).astype(np.uint8); g = blur(w, 5) / 255; big = blur(w, 17) / 255
        rg = np.random.default_rng(31 + at[0] // K + at[1] // K); no = lambda r: (lambda q: (q - q.mean()) / q.std())(blur(rg.normal(128, 50, size=w.shape).clip(0, 255).astype(np.uint8), r))
        bs = g * (1 - k) + big * k; bs = bs - np.clip((.13 + .05 * k - np.linspace(0, 1, w.shape[1])[None] + .03 * no(9)) * 9, 0, 1)   # (it ends ragged before the trunk: a straight cut stood there like a sheet of paper)
        al = np.clip((bs + (.10 * no(3.2) + .07 * no(1.5)) * np.clip((1 - bs) * 4, 0, 1) - .60) * 5 + .42, 0, 1); al[:, :int(al.shape[1] * .05)] = 0
        gy, gx = np.gradient(big * 60 * K); nn = np.stack([-gx * .55, -gy * .55, np.ones_like(gx)], -1); nn /= np.linalg.norm(nn, axis=-1, keepdims=True)
        lum = 214 + 30 * np.clip((big - .30) * 1.7, 0, 1) + 3.5 * no(4) + 2.5 * no(1.6); rgb = np.stack([lum - 5 * (1 - big), lum, np.minimum(255, lum + 5 + 4 * (1 - big)), al * 255], -1)
        frost = np.clip((a[..., :3].min(-1) - 70) / 60, 0, 1) * a[..., 3] / 255 * np.clip((bs + .04 * no(6) - (.20 + .14 * k)) * 7, 0, 1); frost[:, :int(al.shape[1] * .05)] = 0
        if k > 0: frost *= 0   # (the top layer lies on the one below: needles at its rim ran through the snow like cracks)
        deep = np.clip((bs - .52) * 5, 0, 1)[..., None] if k == 0 else 1.; rgb[..., :3] = (a[..., :3] * .30 + rgb[..., :3] * .70) * (1 - deep) + rgb[..., :3] * deep; rgb[..., 3] = np.maximum(al, frost) * 255
        i, j = Image.fromarray(rgb.clip(0, 255).astype(np.uint8), 'RGBA').resize((H, H), Image.LANCZOS), Image.fromarray(((nn + 1) * 127.5).clip(0, 255).astype(np.uint8)).resize((H, H), Image.LANCZOS)
        A.paste(i, at); NM.paste(j, at)
    sheet('snowy', (0, Q), 0); sheet('snowy', (H, Q), 1); sheet('sparse', (0, Q + H), 0); sheet('sparse', (H, Q + H), .8)
    for n, at in (('green', (0, 0)), ('snowy', (Q, 0))):
        s = photo(n, 'RGBA'); A.paste(s, at)
        v = np.asarray(photo(n + '_n', 'RGB')).astype(np.float32) / 127.5 - 1; al = np.asarray(s)[..., 3:].astype(np.float32) / 255
        v = v * [1, -1, 1]; v[..., 2] = np.abs(v[..., 2]) + .35; v = v * al + np.array([0, 0, 1.]) * (1 - al); v /= np.linalg.norm(v, axis=-1, keepdims=True) + 1e-6      # (green: down the picture, as the engine reads it)
        NM.paste(Image.fromarray(((v + 1) * 127.5).clip(0, 255).astype(np.uint8)), at)
    NM.paste(bk[1], (Q, Q + H))
    if K > 1: NM = NM.resize((4 * C, 4 * C), Image.LANCZOS)   # (the relief is soft: it needs no more)
    b, c = io.BytesIO(), io.BytesIO(); Image.fromarray(bleed(A)).save(b, 'WEBP', quality=88 if K == 1 else 82, method=6, exact=True); NM.save(c, 'WEBP', quality=86, method=6); return (b.getvalue(), c.getvalue()), A
M = 6 / (2 * C)
CELL = {'green': (0, 0), 'snowy': (0.5, 0)}
SNOW = {('snowy', 0): (0, .5), ('snowy', 1): (.25, .5), ('sparse', 0): (0, .75), ('sparse', 1): (.25, .75)}
def cuv(cell, u, v): x, y = CELL[cell]; return x + M + u * (0.5 - 2 * M), y + M + v * (0.5 - 2 * M)
def suv(cell, top, u, v): x, y = SNOW[cell, top]; return x + M + u * (0.25 - 2 * M), y + M + v * (0.25 - 2 * M)
def fuv(u, v): return 0.5 + M + u * (0.5 - 2 * M), 0.5 + M + v * (0.25 - 2 * M)
def buv(u, v): return 0.5 + M + u * (0.25 - 2 * M), 0.75 + M + v * (0.25 - 2 * M)
SUV = (0.875, 0.875)

# ------------------------------------------------------------------ the tree
class Mesh:
    def __init__(s): s.P, s.N, s.U, s.I = [], [], [], []
    def grid(s, P, N, U, flip=False):      # P: rows x cols x 3
        r, c = P.shape[:2]; o = len(s.P); s.P += P.reshape(-1, 3).tolist(); s.N += N.reshape(-1, 3).tolist(); s.U += U.reshape(-1, 2).tolist()
        for i in range(r - 1):
            for j in range(c - 1):
                a, b, d, e = o + i * c + j, o + i * c + j + 1, o + (i + 1) * c + j, o + (i + 1) * c + j + 1
                s.I += [a, d, b, b, d, e] if not flip else [a, b, d, b, e, d]
nrm = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)
UP = np.array([0, 1, 0.])
KINDS = {  # Rmax, crown from, power, whorls, branches a whorl, droop, snow, irregularity
    # (the user's video, Dec 25 2026: open crowns, the trunk seen between hanging boughs, green ones beside loaded ones)
    'spruce_a': dict(R=.200, lo=.130, pw=.78, wh=25, br=(5, 6), droop=.72, snow=.34, irr=.30, seed=1),
    'spruce_b': dict(R=.150, lo=.090, pw=.70, wh=27, br=(4, 6), droop=.90, snow=.50, irr=.28, seed=2),
    'fir':      dict(R=.240, lo=.060, pw=.84, wh=23, br=(5, 7), droop=.55, snow=.26, irr=.32, seed=3),
    'laden':    dict(R=.172, lo=.045, pw=.68, wh=26, br=(5, 7), droop=1.00, snow=.72, irr=.24, seed=4),
    'young':    dict(R=.330, lo=.000, pw=.86, wh=13, br=(5, 8), droop=.42, snow=.42, irr=.30, seed=5)}
def grow(k):
    """the branches: height, direction, length, droop, tilt, snow"""
    rng = np.random.default_rng(k['seed'] * 101); out = []; ph = 0
    for w in range(k['wh']):
        t = (w / (k['wh'] - 0.35)) ** 0.93; y = k['lo'] + (0.965 - k['lo']) * t
        n = int(rng.integers(k['br'][0], k['br'][1] + 1)); n = max(4, int(round(n * (1 - 0.35 * t)))); ph += 2.4
        R = k['R'] * (1 - t) ** k['pw'] * (0.80 + 0.20 * min(1, t * 9)) + 0.026 * (1 - t) + 0.012
        for b in range(n):
            a = ph + (b + rng.uniform(-.28, .28)) * 2 * math.pi / n
            L = R * (1 + rng.normal() * k['irr']) * (1.10 if (w * 5 + b) % 3 else 0.72)
            out.append(dict(y=y + rng.uniform(-.75, .75) / k['wh'], a=a, L=max(0.014, L), rise=0.75 * t - 0.06 - 0.16 * k['droop'] + rng.normal() * .07, droop=k['droop'] * (1 - 0.55 * t) * rng.uniform(.8, 1.2),
                            snow=k['snow'] * rng.uniform(.45, 1.30) * (1 + .75 * math.cos(a - 0.6)) * (.8 + .5 * t), t=t, r=rng.random(4)))   # (the storm side carries most of it)
            if rng.random() < (.10 if t < .8 else .03): out.pop()   # (a bough broken off long ago)
    return out
def path(b, s):
    """a point along the branch: out and slightly up from the trunk, bent down by its load, its tip turning up again"""
    x = b['L'] * s; y = b['y'] + b['L'] * (b['rise'] * s - b['droop'] * (s ** 1.45 - .30 * s ** 4) + 0.10 * s ** 5)
    return np.array([math.cos(b['a']) * x, y, math.sin(b['a']) * x])
def outline(s): return 0.55 + 0.45 * math.sin(min(1, s * 1.5) * math.pi / 2)
def flat(m, at, side, out, hw, S, cell, dr, lift=0.0, uv=None, cols=(-1, 0, 1), mir=1, on=None):
    """a bent card along at(s): its edges hang (dr), its middle lies lift above the branch"""
    P, N, U = [], [], []
    if on is not None:   # (on: the bends of the card it lies on. A sheet with bends of its own let the needles below it through in thin straight lines)
        A = np.array([at(x) for x in on]); O = [outline(x) for x in on]; at = lambda x: np.array([np.interp(x, on, A[:, i]) for i in range(3)])
    for s in S:
        q = at(s); f = hw * (outline(s) if on is None else float(np.interp(s, on, O))); r, nr, ur = [], [], []
        for v in cols:
            h = lift * (1 - v * v) * math.sin(math.pi * min(1, max(0, .06 + .90 * s))) ** .5
            r.append(q + side * f * v * 0.94 - UP * v * v * f * dr + UP * h); nr.append(nrm(UP * 0.85 + out * (0.20 + 0.50 * s) + side * v * (0.55 + 6 * lift / max(hw, 1e-6) * .1))); ur.append((uv or (lambda a, b: cuv(cell, a, b)))(s, 0.5 + 0.5 * v * mir * (f / hw)))
        P.append(r); N.append(nr); U.append(ur)
    m.grid(np.array(P), np.array(N), np.array(U))
def frame(a): return np.array([-math.sin(a), 0, math.cos(a)]), np.array([math.cos(a), 0, math.sin(a)])
def card(m, b, wide, seg, curtain):
    side, out = frame(b['a']); hw = max(b['L'] * 0.50, .016) * wide; S = np.linspace(0.0, 1.0, seg + 1)
    flat(m, lambda s: path(b, s), side, out, hw, S, 'snowy' if b['snow'] > 0.55 else 'green', 0.34 + 0.3 * b['droop'], mir=1 if b['r'][3] < .5 else -1)
    if curtain:   # the twigs hanging under it: half the spray, from the axis down
        P, N, U = [], [], []
        for s in S:
            q = path(b, s * 0.93); h = hw * 0.80 * (0.35 + 0.65 * math.sin(min(1, s * 1.3 + .1) * math.pi / 2)) * (1 - 0.35 * s) * (.10 if s == 0 else .55 if s == 1 else 1)
            P.append([q - UP * 0.001, q - UP * h + side * h * (b['r'][1] - .5) * .7]); nn = nrm(out * 0.8 + side * (b['r'][1] - .5) + UP * 0.05); N.append([nn, nn]); U.append([cuv('green', s * .95, .5), cuv('green', s * .95, .98)])
        m.grid(np.array(P), np.array(N), np.array(U))
def load(m, b, big, layers, seg=4, wide=1.0, on=3):
    """the snow on a branch: the sheet that lies on it in the photograph, raised in the middle, its ragged rim on the needles"""
    side, out = frame(b['a']); hw = max(b['L'] * 0.50, .016) * wide; mir = 1 if b['r'][3] < .5 else -1
    c = 'snowy' if b['snow'] > .55 else 'sparse'; hv = min(.0068, .0016 + b['L'] * .055) * big; S = np.linspace(0.04, 1.0, seg + 1)
    for k in range(layers):
        t = (k + 1) / layers
        flat(m, lambda s: path(b, s) + UP * .0009, side, out, hw, S, None, 0.34 + 0.3 * b['droop'], lift=hv * t, uv=lambda u, v, k=k: suv(c, 1 if layers > 1 and k == layers - 1 else 0, u, v), on=np.linspace(0, 1, on + 1), cols=(-1, -.5, 0, .5, 1), mir=mir)
def twigs(m, b, rng, snowy):
    """the side boughs: smaller sprays leaving it left and right, lower than its own, so the branch has depth and no straight edge"""
    n = 4 if b['L'] > .11 else 3 if b['L'] > .075 else 2; sg = 1 if b['r'][0] < .5 else -1
    for i in range(n):
        s = .16 + .56 * (i + rng.uniform(.1, .7)) / n; sg = -sg; q = path(b, s); a = b['a'] + sg * rng.uniform(.50, .95) * (1 - .35 * s); L = b['L'] * (1 - s * .72) * rng.uniform(.50, .74)
        k = dict(b, a=a, L=L, rise=b['rise'] * .7 - rng.uniform(.05, .28), droop=b['droop'] * rng.uniform(.9, 1.5), r=rng.random(4), snow=b['snow'] * rng.uniform(.6, 1.2))
        o = q - UP * rng.uniform(.0005, .006); base = np.array([0, k['y'], 0]); at = lambda x: path(k, x) - base + o; side, out = frame(a); mir = 1 if k['r'][3] < .5 else -1; hw = L * .52
        flat(m, at, side, out, hw, np.linspace(0, 1, 3), 'snowy' if k['snow'] > .55 else 'green', .4 + .3 * k['droop'], mir=mir)
        if snowy and k['snow'] > .30: flat(m, lambda x: at(x) + UP * .0008, side, out, hw, np.linspace(.05, 1, 4), None, .4 + .3 * k['droop'], on=np.linspace(0, 1, 3), lift=min(.0050, .001 + L * .05), uv=lambda u, v: suv('snowy' if k['snow'] > .55 else 'sparse', 0, u, v), mir=mir, cols=(-1, -.4, .4, 1))
def trunk(m, r, top, sides, seg):
    a = np.linspace(0, 2 * math.pi, sides + 1); y = np.linspace(-0.03, top, seg + 1); R = r * (1 - np.clip(y, 0, 1)) + 0.0012 + r * .5 * np.exp(-np.clip(y + .03, 0, 1) * 45)
    P = np.stack([np.cos(a)[None] * R[:, None], np.repeat(y[:, None], sides + 1, 1), np.sin(a)[None] * R[:, None]], -1); N = np.stack([np.cos(a), a * 0, np.sin(a)], -1)[None].repeat(seg + 1, 0)
    U = np.array([[buv(j / sides, (i / seg * 3) % 1.0001) for j in range(sides + 1)] for i in range(seg + 1)]); m.grid(P, N, U)
def leader(m, k, rng, snow):
    """the shoot at the top: two crossed upright sprays and its cap of snow"""
    for a in (0.4, 1.97):
        s = np.array([math.cos(a), 0, math.sin(a)]); P, N, U = [], [], []
        for t in (0, .5, 1):
            q = UP * (0.895 + 0.105 * t); w = 0.026 * (1 - t * .8); P.append([q - s * w, q + s * w]); N.append([nrm(UP * .6 - s), nrm(UP * .6 + s)]); U.append([cuv('green', .35 + .62 * t, .22 + .1 * t), cuv('green', .35 + .62 * t, .78 - .1 * t)])
        m.grid(np.array(P), np.array(N), np.array(U))
    if snow > .5:
        for a in (.4, 2.5, 4.6): load(m, dict(y=.945, a=a, L=.024, rise=.35, droop=.8, snow=.9, r=np.array([.2, .5, .2, .3])), 1.0, 1, 2)
def core(m, k, tiers, n, rng):
    """the shade inside the crown: closed dark cones round the trunk behind the branches"""
    for t in np.linspace(0, 1, tiers + 1)[:-1]:
        y = k['lo'] + (0.86 - k['lo']) * t; R = k['R'] * (1 - t) ** k['pw'] * .15 * (1 - .4 * t) + .001; H = min((0.86 - k['lo']) / tiers * 1.35, .90 - y); a = rng.random() * 6 + np.linspace(0, 2 * math.pi, n + 1); c, s = np.cos(a), np.sin(a)
        j = rng.uniform(.75, 1.2, n + 1); j[-1] = j[0]; N = nrm(np.stack([c, a * 0 + .35, s], -1))
        P = np.stack([np.stack([c * R * .12, a * 0 + y + H, s * R * .12], -1), np.stack([c * R * j, y - R * .3 * j, s * R * j], -1)]); m.grid(P, np.stack([N, N]), np.array([[fuv(q, .0) for q in np.linspace(0, .9, n + 1)], [fuv(q, .07) for q in np.linspace(0, .9, n + 1)]]))
def skirts(m, k, br, tiers, n, rng):
    """the far tree: closed, jagged cones one over the other, the needle fill on them"""
    ys = np.array([b['y'] for b in br]); lo = k['lo']; T = np.linspace(0, 1, tiers + 1)[:-1]
    for i, t in enumerate(T):
        y = lo + (0.95 - lo) * t; R = (k['R'] * (1 - t) ** k['pw'] + 0.014) * 1.02; H = (0.95 - lo) / tiers * 1.9 + 0.01; ph = rng.random() * 6
        a = ph + np.arange(2 * n + 1) * math.pi / n; j = np.where(np.arange(2 * n + 1) % 2 == 0, 1.0, 0.62); j[:-1] *= rng.uniform(.80, 1.14, 2 * n); j[-1] = j[0]
        c, s = np.cos(a), np.sin(a); top = np.stack([c * R * .10, np.full_like(a, min(.995, y + H)), s * R * .10], -1); rim = np.stack([c * R * j, y - R * k['droop'] * .42 * j + 0.012 * (j < .8), s * R * j], -1); mid = top * .5 + rim * .5 + np.stack([c * R * .05, a * 0 + H * .03, s * R * .05], -1)
        N = nrm(np.stack([c, a * 0 + .75, s], -1)); u = np.linspace(0, 1, 2 * n + 1) * (1 if n > 5 else .7)
        U = lambda v: np.array([fuv(x, v) for x in u]); m.grid(np.stack([top, mid, rim]), np.stack([nrm(N + UP * .3), N, nrm(N - UP * .25)]), np.stack([U(.02), U(.5), U(.98)]))
def tree(name):
    k = KINDS[name]; br = grow(k); L = []
    for lod in range(4):
        m = Mesh(); rng = np.random.default_rng(k['seed'] * 977 + lod)
        if lod == 0:
            trunk(m, .0135 if name != 'young' else .012, .95, 11, 4); core(m, k, 9, 7, rng)
            for i, b in enumerate(br):
                card(m, b, 1.0, 3 if b['L'] > .06 else 2, b['t'] < .93)
                if b['L'] > .045: twigs(m, b, rng, True)
                if b['snow'] > .24: load(m, b, .8 + .5 * k['snow'], 2 if b['L'] > .05 else 1, 4 if b['L'] > .05 else 3, on=3 if b['L'] > .06 else 2)
            leader(m, k, rng, k['snow'])
        elif lod == 1:
            trunk(m, .0135, .9, 4, 1); core(m, k, 5, 5, rng)
            for i, b in enumerate(br):
                if i % 2 == 0 or b['L'] > 1.25 * k['R'] * (1 - b['t']): card(m, b, 1.30, 1 if b['L'] < .05 else 2, i % 4 == 0)
            for i, b in enumerate(br):
                if b['snow'] > .30 and (i % 2 == 0 or b['L'] > 1.25 * k['R'] * (1 - b['t'])) and b['L'] > .03: load(m, b, 1.1 + .5 * k['snow'], 1, 2, 1.30, on=1 if b['L'] < .05 else 2)
            leader(m, k, rng, 0)
        elif lod == 2: trunk(m, .0135, .25, 4, 1); skirts(m, k, br, 11 if name != 'young' else 6, 8, rng)
        else: skirts(m, k, br, 5 if name != 'young' else 3, 5, rng)
        L.append(m)
    return L
def write(name, L, img):
    P, N, U, I, cnt = [], [], [], [], []
    for m in L: o = len(P); P += m.P; N += m.N; U += m.U; I += [i + o for i in m.I]; cnt.append(len(m.I))
    P = np.array(P, '<f4'); P[:, 1] = np.maximum(P[:, 1], -0.03 if name in KINDS else -9); N = np.array(N, '<f4'); U = np.array(U, '<f4'); I = np.array(I, '<u4'); B = b''; V = []
    for a in (P.tobytes(), N.tobytes(), U.tobytes(), I.tobytes(), *img): B += b'\0' * (-len(B) % 4); V.append({'buffer': 0, 'byteOffset': len(B), 'byteLength': len(a)}); B += a
    B += b'\0' * (-len(B) % 4); A = lambda v, n, t, c, **e: dict(bufferView=v, componentType=c, count=n, type=t, **e)
    g = {'asset': {'version': '2.0', 'generator': 'tools/trees/make_trees.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'name': name, 'mesh': 0}], 'extensionsUsed': ['EXT_texture_webp'],
         'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 3, 'material': 0, 'extras': {'lods': cnt}}]}],
         'materials': [{'name': 'needles', 'normalTexture': {'index': 1, 'scale': .8}, 'doubleSided': True, 'alphaMode': 'MASK', 'alphaCutoff': 0.42, 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0, 'roughnessFactor': 0.9}}],
         'images': [{'bufferView': 4 + i, 'mimeType': 'image/webp'} for i in (0, 1)], 'textures': [{'extensions': {'EXT_texture_webp': {'source': i}}, 'sampler': 0} for i in (0, 1)], 'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 33071, 'wrapT': 33071}],
         'accessors': [A(0, len(P), 'VEC3', 5126, min=P.min(0).tolist(), max=P.max(0).tolist()), A(1, len(N), 'VEC3', 5126), A(2, len(U), 'VEC2', 5126), A(3, len(I), 'SCALAR', 5125)], 'bufferViews': V, 'buffers': [{'byteLength': len(B)}]}
    j = json.dumps(g, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4); os.makedirs(OUT, exist_ok=True)
    f = os.path.join(OUT, name + '.glb'); open(f, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(j) + len(B)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(B), b'BIN\0') + B)
    print(name, 'triangles', [c // 3 for c in cnt], os.path.getsize(f) // 1024, 'KB')
def pieces():
    """the broken pieces' own picture: four single shoots (make_sprays.py shoots), one over the other, a strip of bark between"""
    n = 1024; D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sprays'); A = Image.open(os.path.join(D, 'shoots.webp')).convert('RGBA'); al = np.asarray(A)[..., 3:].astype(np.float32) / 255
    v = np.asarray(Image.open(os.path.join(D, 'shoots_n.webp')).convert('RGB')).astype(np.float32) / 127.5 - 1; v = v * [1, -1, 1]; v[..., 2] = np.abs(v[..., 2]) + .35; v = v * al + np.array([0, 0, 1.]) * (1 - al); v /= np.linalg.norm(v, axis=-1, keepdims=True) + 1e-6
    NM = Image.fromarray(((v + 1) * 127.5).clip(0, 255).astype(np.uint8)); bk = bark(np.random.default_rng(23), n)
    for p, q in ((A, bk[0]), (NM, bk[1])): p.paste(q.crop((0, 0, n, 240)).resize((n, 52), Image.LANCZOS), (0, 201))
    b, c = io.BytesIO(), io.BytesIO(); Image.fromarray(bleed(A)).save(b, 'WEBP', quality=88, method=6, exact=True); NM.resize((512, 512), Image.LANCZOS).save(c, 'WEBP', quality=86, method=6); return b.getvalue(), c.getvalue()
def broken(name):
    """what breaks off when somebody skis into a tree: a branch (1 long, along +z, its middle at the origin) and a twig.
    (Dec 31 2026, the user: "they break too weird": it was the whole photographed spray on one card, and flew about like a big
    dark leaf. Now a bent stem of wood and every shoot by itself, air between them)"""
    m = Mesh(); big = name == 'bough'; rng = np.random.default_rng(171 if big else 172); X, Z = np.array([1., 0, 0]), np.array([0, 0, 1.])
    bend = rng.uniform(-.05, .05, 2); stem = lambda z: np.array([bend[0] * math.sin(z * 4.2), .10 * z - .17 * z * z + bend[1] * math.sin(z * 5), z])
    def tube(at, r0, r1, L, n, seg):
        a = np.linspace(0, 2 * math.pi, n + 1); R, N, U = [], [], []
        for i in range(seg + 1):
            t = i / seg; q, d = at(t), nrm(at(min(1, t + .05)) - at(max(0, t - .05))); e = nrm(np.cross(UP + X * .01, d)); g = np.cross(d, e); c = np.cos(a)[:, None] * e + np.sin(a)[:, None] * g
            R.append(q + c * (r0 + (r1 - r0) * t)); N.append(c); U.append([(.02 + .94 * t * min(1, L), .204 + .036 * j / n) for j in range(n + 1)])
        m.grid(np.array(R), np.array(N), np.array(U))
    def shoot(o, d, L, row, droop, planes=1, roll=0.):
        """one shoot from o along d, L long: a bent strip (planes 2: a second one across it, so it is there from every side)"""
        d = nrm(d); e = nrm(np.cross(UP, d) + X * 1e-6); g = np.cross(d, e); S = (0, .5, 1) if L > .12 else (0, 1); vh = .062 if row == 0 else .118   # (the plain shoot is half as wide)
        for k in range(planes):
            r = roll + k * math.pi / 2; w = e * math.cos(r) + g * math.sin(r); nn = nrm(np.cross(d, w)); nn = nn if nn[1] > 0 else -nn; hw = L * vh * 1.42 * (1 if k == 0 else .8); P, U = [], []
            for t in S: c = o + d * L * t - UP * droop * L * t * t; P.append([c - w * hw, c + w * hw]); U.append([(.0125 + .955 * t, .125 + .25 * row + v * vh * (1 if k == 0 else .8)) for v in (-1, 1)])
            m.grid(np.array(P), np.array([[nrm(nn * .8 + UP * .35 + w * v * .4) for v in (-1, 1)] for t in S]), np.array(U))
    def along(at, L, n, first, k, rows, planes=1):
        for i in range(n):
            t = first + (.97 - first) * (i + rng.uniform(0, .5)) / n; hand = 1 if i % 2 else -1; q = at(t); ax = nrm(at(min(1, t + .06)) - at(max(0, t - .06))); e = nrm(np.cross(UP, ax)) * hand; roll = rng.normal() * .5 + .12; g = np.cross(ax, e) * hand
            shoot(q, (e * math.cos(roll) + g * math.sin(roll)) * (1 - .30 * t) + ax * rng.uniform(.62, .95), L * k * (1 - .60 * t) * rng.uniform(.72, 1.15), int(rng.choice(rows)), rng.uniform(.05, .30), planes, rng.normal() * .5)
    if big:
        tube(lambda t: stem(-.02 + .84 * t), .0150, .0045, 1.0, 6, 6); shoot(stem(.74), stem(.9) - stem(.7), .30, 3, .05, 2); along(stem, 1.0, 17, .22, .30, (0, 1, 2))
        for i, z in enumerate((.15, .24, .34, .45, .55, .65)):   # (its side branches, each with shoots of its own)
            hand = 1 if i % 2 else -1; q = stem(z); d = nrm(X * hand * (1 - .25 * z) + Z * rng.uniform(.60, .90) + UP * rng.uniform(-.25, .15)); l = (.56 - .42 * z) * rng.uniform(.88, 1.15)
            at = lambda t, q=q, d=d, l=l: q + d * l * t - UP * .18 * l * t * t; tube(at, .0055, .0022, l, 4, 2); shoot(at(.40), at(1.) - at(.45), l * .72, 1 + i % 3, .06, 2, rng.normal() * .4); along(at, l, 9 if z < .5 else 6, .12, .56, (0, 1, 2))
    else:
        shoot(stem(0), stem(1) - stem(0), 1.0, 3, .10, 2, .3)
        for i, z in enumerate((.10, .20, .33, .47)): shoot(stem(z), X * (1 if i % 2 else -1) + Z * rng.uniform(.7, 1.0) + UP * rng.uniform(-.3, .4), (.58 - .5 * z) * rng.uniform(.9, 1.1), i % 3, .12, 1, rng.normal() * .5)
        tube(lambda t: stem(-.05 + .30 * t), .012, .008, .4, 5, 1)
    for p in m.P: p[2] -= .5
    return [m] * 4
if __name__ == '__main__':
    todo = sys.argv[1:] or [*KINDS, 'bough', 'twig']; img = pc = None
    for n in todo:
        if n in KINDS:
            if img is None:
                img, A = atlas()
                if os.environ.get('ATLAS'): A.save(os.environ['ATLAS'])
            write(n, tree(n), img)
        else: pc = pc or pieces(); write(n, broken(n), pc)

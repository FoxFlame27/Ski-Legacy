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
C = 512; SS = 3           # a cell's pixels, the drawing's oversampling
def lerp(a, b, t): return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))
DARK, MID, TIP = (24, 33, 24), (44, 60, 40), (78, 96, 58)
def spray(rng, snow, dense):
    """a flat branch seen from above: root at the left's middle, tip at the right"""
    W = C * SS; im = Image.new('RGBA', (W, W), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    white = Image.new('RGBA', (W, W), (0, 0, 0, 0)); w = ImageDraw.Draw(white)
    def needles(p, q, r0, light):
        L = math.dist(p, q); n = max(3, int(L / (3.3 * SS))); a = math.atan2(q[1] - p[1], q[0] - p[0])
        for i in range(n):
            t = (i + rng.random()) / n; x, y = p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t
            r = r0 * (1.05 - 0.45 * t) * rng.uniform(0.8, 1.15)
            for s in (-1, 1):
                b = a + s * rng.uniform(0.55, 1.0); k = min(1, max(0, light + t * 0.45 + rng.uniform(-0.25, 0.25)))
                c = lerp(DARK, MID, k * 2) if k < 0.5 else lerp(MID, TIP, k * 2 - 1)
                d.line([x, y, x + math.cos(b) * r, y + math.sin(b) * r], fill=tuple(int(v) for v in c) + (255,), width=int(2.1 * SS))
        k = [int(v) for v in lerp((52, 40, 30), (70, 62, 40), 0.5)]
        d.line([p, q], fill=(*k, 255), width=max(1, int(1.6 * SS)))
    def load(p, q, wd, amt):   # snow lying along a twig, in broken lumps
        L = math.dist(p, q); n = int(L / (5 * SS)); on = rng.random() < amt
        for i in range(n + 1):
            t = i / max(1, n)
            if rng.random() < 0.13: on = rng.random() < amt
            if not on: continue
            x, y = p[0] + (q[0] - p[0]) * t + rng.normal() * 1.2 * SS, p[1] + (q[1] - p[1]) * t + rng.normal() * 1.2 * SS
            r = wd * (1.1 - 0.5 * t) * rng.uniform(0.65, 1.2); g = int(rng.uniform(228, 252))
            w.ellipse([x - r, y - r * 0.85, x + r, y + r * 0.85], fill=(g, g + 1, min(255, g + 3), 255))
    mid = W / 2; axis = [(W * (0.005 + 0.93 * t), mid + math.sin(t * 2.6 + rng.random()) * W * 0.012) for t in np.linspace(0, 1, 9)]
    twigs = []
    n = 13 if dense else 10
    for i in range(n):
        t = 0.05 + 0.90 * i / n
        x = W * (0.005 + 0.93 * t); y = np.interp(t, np.linspace(0, 1, 9), [a[1] for a in axis])
        for s in (-1, 1):
            tt = t + rng.uniform(-0.02, 0.02)
            ln = W * 0.50 * min(1, 0.45 + tt * 2.6) * (1 - tt) ** 0.55 * rng.uniform(0.70, 1.08)
            a = s * (1.02 - 0.42 * tt + rng.uniform(-0.12, 0.12))
            e = (x + math.cos(a) * ln, y + math.sin(a) * ln * 0.98); bend = (x + math.cos(a * 1.12) * ln * 0.5, y + math.sin(a * 1.12) * ln * 0.5)
            twigs.append((x, y, bend, e, ln))
    for x, y, b, e, ln in sorted(twigs, key=lambda q: q[4]):
        for p, q, l0 in (((x, y), b, 0.05), (b, e, 0.3)):
            needles(p, q, 12.5 * SS, l0)
            for s in (-1, 1):       # the side shoots
                for t in (0.3, 0.72):
                    X, Y = p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t
                    a = math.atan2(q[1] - p[1], q[0] - p[0]) + s * rng.uniform(0.6, 0.85); L = ln * rng.uniform(0.16, 0.27)
                    E = (X + math.cos(a) * L, Y + math.sin(a) * L); needles((X, Y), E, 11 * SS, 0.22 + l0)
                    if snow: load((X, Y), E, 6.5 * SS, snow * 0.8)
        if snow: load((x, y), b, 9 * SS, snow); load(b, e, 7 * SS, snow * .8)
    for p, q in zip(axis, axis[1:]): needles(p, q, 14 * SS, 0.15)
    if snow:
        for p, q in zip(axis, axis[1:]): load(p, q, 11 * SS, min(1, snow * 1.2))
        # the lumps' own soft shading: lit above, a cool grey rim below
        a = white.split()[3]; rim = a.filter(ImageFilter.GaussianBlur(4 * SS))
        sh = np.asarray(rim, np.float32) / 255; arr = np.asarray(white).copy().astype(np.float32)
        arr[..., :3] *= (0.80 + 0.20 * np.clip(sh * 1.35, 0, 1))[..., None]
        im.alpha_composite(Image.fromarray(arr.astype(np.uint8)))
    return im.resize((C, C), Image.LANCZOS)
def fill(rng):
    """closed needles with snow, for the far skirts: u round the tree, v from the trunk (0) to the tips (1)"""
    W = C; im = Image.new('RGB', (W, W // 2), (30, 46, 33)); d = ImageDraw.Draw(im)
    for i in range(9000):
        x, y = rng.random() * W, rng.random() * W / 2; k = np.clip(y / (W / 2) * 0.8 + rng.uniform(-0.3, 0.3), 0, 1)
        c = lerp(DARK, MID, k * 2) if k < 0.5 else lerp(MID, TIP, k * 2 - 1); L = rng.uniform(6, 14)
        for ox in (-W, 0, W): d.line([x + ox, y, x + ox + rng.uniform(-7, 7), y + L], fill=tuple(int(v) for v in c), width=2)
    for i in range(74):      # a load on each bough: lumps thinning out towards the tips
        X = (i + rng.random() * .7) * W / 74; top = rng.uniform(.06, .40); end = top + rng.uniform(.20, .55); v = top
        while v < end:
            x = X + rng.normal() * 3.2 + 9 * math.sin(v * 9 + i); y = v * W / 2; r = rng.uniform(2.6, 6.4) * (1.25 - .6 * (v - top) / (end - top)); g = int(rng.uniform(222, 250)); v += rng.uniform(.012, .05)
            for ox in (-W, 0, W): d.ellipse([x + ox - r, y - r * 1.15, x + ox + r, y + r * 1.15], fill=(g, g + 1, min(255, g + 4)))
    return im.filter(ImageFilter.GaussianBlur(0.6)).convert('RGBA')
def bark(rng, w, h):
    im = Image.new('RGB', (w, h), (74, 58, 46)); d = ImageDraw.Draw(im)
    for i in range(900):
        x, y = rng.random() * w, rng.random() * h; g = rng.uniform(0.55, 1.3)
        d.line([x, y, x + rng.uniform(-3, 3), y + rng.uniform(5, 22)], fill=tuple(int(v * g) for v in (76, 60, 48)), width=int(rng.integers(1, 4)))
    return im.convert('RGBA')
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
    rng = np.random.default_rng(7); A = Image.new('RGBA', (2 * C, 2 * C), (0, 0, 0, 0))
    A.paste(spray(rng, 0, True), (0, 0)); A.paste(spray(rng, 0.62, True), (C, 0)); A.paste(spray(rng, 0.28, False), (0, C))
    A.paste(fill(rng), (C, C)); A.paste(bark(rng, C // 2, C // 2), (C, C + C // 2)); A.paste(Image.new('RGBA', (C // 2, C // 2), (246, 248, 251, 255)), (C + C // 2, C + C // 2))
    A = A.resize((4 * C, 4 * C), Image.LANCZOS); NM = Image.new('RGB', A.size, (128, 128, 255)); D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sprays')
    H = C
    def sheet(n, at, erode, mirror):
        """the snow of a photographed branch by itself: white where it lies, a normal that rounds its edges off"""
        s = Image.open(os.path.join(D, n + '.webp')).convert('RGBA'); a = np.asarray(s).astype(np.float32)
        w = ((a[..., :3].min(-1) > 150) & (a[..., 3] > 128)).astype(np.float32); g = np.asarray(Image.fromarray((w * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(5)), np.float32) / 255
        big = np.asarray(Image.fromarray((w * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(17)), np.float32) / 255
        al = np.clip((g - (.42 + erode)) * 6 + .42, 0, 1); al[:, :int(al.shape[1] * .05)] = 0
        gy, gx = np.gradient(big * 60); nn = np.stack([-gx * .55, -gy * .55, np.ones_like(gx)], -1); nn /= np.linalg.norm(nn, axis=-1, keepdims=True)
        lum = 236 + 14 * np.clip((big - .35) * 2, 0, 1); rgb = np.stack([lum - 2, lum, np.minimum(255, lum + 4), al * 255], -1)
        i, j = Image.fromarray(rgb.clip(0, 255).astype(np.uint8), 'RGBA').resize((H, H), Image.LANCZOS), Image.fromarray(((nn + 1) * 127.5).clip(0, 255).astype(np.uint8)).resize((H, H), Image.LANCZOS)
        A.paste(i, at); NM.paste(j, at)
    A.paste(Image.new('RGBA', (2 * C, 2 * C), (0, 0, 0, 0)), (0, 2 * C))
    sheet('snowy', (0, 2 * C), 0, False); sheet('snowy', (H, 2 * C), .20, False); sheet('sparse', (0, 2 * C + H), 0, False); sheet('sparse', (H, 2 * C + H), .16, False)
    for n, at in (('green', (0, 0)), ('snowy', (2 * C, 0))):
        s = Image.open(os.path.join(D, n + '.webp')).convert('RGBA'); A.paste(s, at)
        v = np.asarray(Image.open(os.path.join(D, n + '_n.webp')).convert('RGB')).astype(np.float32) / 127.5 - 1; al = np.asarray(s)[..., 3:].astype(np.float32) / 255
        v = v * [1, -1, 1]; v[..., 2] = np.abs(v[..., 2]) + .35; v = v * al + np.array([0, 0, 1.]) * (1 - al); v /= np.linalg.norm(v, axis=-1, keepdims=True) + 1e-6      # (green: down the picture, as the engine reads it)
        NM.paste(Image.fromarray(((v + 1) * 127.5).clip(0, 255).astype(np.uint8)), at)
    b, c = io.BytesIO(), io.BytesIO(); Image.fromarray(bleed(A)).save(b, 'WEBP', quality=88, method=6, exact=True); NM.save(c, 'WEBP', quality=86, method=6); return (b.getvalue(), c.getvalue()), A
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
def flat(m, at, side, out, hw, S, cell, dr, lift=0.0, uv=None, cols=(-1, 0, 1), mir=1):
    """a bent card along at(s): its edges hang (dr), its middle lies lift above the branch"""
    P, N, U = [], [], []
    for s in S:
        q = at(s); f = hw * outline(s); r, nr, ur = [], [], []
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
            q = path(b, s * 0.93); h = hw * 0.80 * (0.35 + 0.65 * math.sin(min(1, s * 1.3 + .1) * math.pi / 2)) * (1 - 0.35 * s)
            P.append([q - UP * 0.001, q - UP * h + side * h * (b['r'][1] - .5) * .7]); nn = nrm(out * 0.8 + side * (b['r'][1] - .5) + UP * 0.05); N.append([nn, nn]); U.append([cuv('green', s * .95, .5), cuv('green', s * .95, .98)])
        m.grid(np.array(P), np.array(N), np.array(U))
def load(m, b, big, layers, seg=4, wide=1.0):
    """the snow on a branch: the sheet that lies on it in the photograph, raised in the middle, its ragged rim on the needles"""
    side, out = frame(b['a']); hw = max(b['L'] * 0.50, .016) * wide; mir = 1 if b['r'][3] < .5 else -1
    c = 'snowy' if b['snow'] > .55 else 'sparse'; hv = min(.0068, .0016 + b['L'] * .055) * big; S = np.linspace(0.04, 1.0, seg + 1)
    for k in range(layers):
        t = (k + 1) / layers
        flat(m, lambda s: path(b, s) + UP * .0009, side, out, hw, S, None, 0.34 + 0.3 * b['droop'], lift=hv * t, uv=lambda u, v, k=k: suv(c, 1 if layers > 1 and k == layers - 1 else 0, u, v), cols=(-1, -.5, 0, .5, 1), mir=mir)
def twigs(m, b, rng, snowy):
    """the side boughs: smaller sprays leaving it left and right, lower than its own, so the branch has depth and no straight edge"""
    n = 4 if b['L'] > .11 else 3 if b['L'] > .075 else 2; sg = 1 if b['r'][0] < .5 else -1
    for i in range(n):
        s = .16 + .56 * (i + rng.uniform(.1, .7)) / n; sg = -sg; q = path(b, s); a = b['a'] + sg * rng.uniform(.50, .95) * (1 - .35 * s); L = b['L'] * (1 - s * .72) * rng.uniform(.50, .74)
        k = dict(b, a=a, L=L, rise=b['rise'] * .7 - rng.uniform(.05, .28), droop=b['droop'] * rng.uniform(.9, 1.5), r=rng.random(4), snow=b['snow'] * rng.uniform(.6, 1.2))
        o = q - UP * rng.uniform(.0005, .006); base = np.array([0, k['y'], 0]); at = lambda x: path(k, x) - base + o; side, out = frame(a); mir = 1 if k['r'][3] < .5 else -1; hw = L * .52
        flat(m, at, side, out, hw, np.linspace(0, 1, 3), 'snowy' if k['snow'] > .55 else 'green', .4 + .3 * k['droop'], mir=mir)
        if snowy and k['snow'] > .30: flat(m, lambda x: at(x) + UP * .0008, side, out, hw, np.linspace(.05, 1, 4), None, .4 + .3 * k['droop'], lift=min(.0050, .001 + L * .05), uv=lambda u, v: suv('snowy' if k['snow'] > .55 else 'sparse', 0, u, v), mir=mir, cols=(-1, -.4, .4, 1))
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
            trunk(m, .0135 if name != 'young' else .012, .95, 7, 4); core(m, k, 9, 7, rng)
            for i, b in enumerate(br):
                card(m, b, 1.0, 3 if b['L'] > .06 else 2, b['t'] < .93)
                if b['L'] > .045: twigs(m, b, rng, True)
                if b['snow'] > .24: load(m, b, .8 + .5 * k['snow'], 2 if b['L'] > .05 else 1, 4 if b['L'] > .05 else 3)
            leader(m, k, rng, k['snow'])
        elif lod == 1:
            trunk(m, .0135, .9, 4, 1); core(m, k, 5, 5, rng)
            for i, b in enumerate(br):
                if i % 2 == 0 or b['L'] > 1.25 * k['R'] * (1 - b['t']): card(m, b, 1.30, 1 if b['L'] < .05 else 2, i % 4 == 0)
            for i, b in enumerate(br):
                if b['snow'] > .30 and (i % 2 == 0 or b['L'] > 1.25 * k['R'] * (1 - b['t'])) and b['L'] > .03: load(m, b, 1.1 + .5 * k['snow'], 1, 2, 1.30)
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
def broken(name):
    """what breaks off when somebody skis into a tree: a bough (1 long, along +z, its middle at the origin) and a twig"""
    m = Mesh(); rng = np.random.default_rng(71 if name == 'bough' else 72)
    b = dict(y=0, a=math.pi / 2, L=1.0, rise=.10, droop=.22, snow=.4 if name == 'bough' else .1, t=.3, r=np.array([.7, .5, .2, .3]))
    if name == 'bough':
        card(m, b, .80, 4, True)
        for k, (at, da, l) in enumerate(((.18, .75, .52), (.30, -.7, .50), (.52, .6, .38), (.60, -.65, .34))):
            q = path(b, at); n = len(m.P); card(m, dict(b, L=l, a=math.pi / 2 + da, y=0, snow=(.6, .1)[k % 2], r=np.array([.7, .3 + .15 * k, .2, .3])), .9, 2, k % 2 == 0)
            for i in range(n, len(m.P)): m.P[i] = [m.P[i][0] + q[0], m.P[i][1] + q[1], m.P[i][2] + q[2]]
        load(m, dict(b, snow=.9), 4.0, 2)
        # the torn stem
        r = .016; a = np.linspace(0, 2 * math.pi, 6); R = []; N = []; U = []
        for z, k in ((-.10, 1.25), (.35, .8), (.75, .35)):
            q = path(b, max(0, z)); c = np.stack([np.cos(a), np.sin(a), a * 0], -1); R.append(c * r * k + np.array([0, q[1], z])); N.append(c); U.append([buv(j / 5, .5 + z * .4) for j in range(6)])
        m.grid(np.array(R), np.array(N), np.array(U))
    else: card(m, b, .7, 2, True)
    for p in m.P: p[2] -= .5
    return [m] * 4
if __name__ == '__main__':
    img, A = atlas()
    if os.environ.get('ATLAS'): A.save(os.environ['ATLAS'])
    for n in (sys.argv[1:] or [*KINDS, 'bough', 'twig']): write(n, tree(n) if n in KINDS else broken(n), img)

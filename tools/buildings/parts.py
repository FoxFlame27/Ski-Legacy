"""The pieces an alpine house is put together from (kit.py's frames: x right, y up, z out of the wall)."""
import numpy as np
from PIL import Image, ImageDraw
from kit import *
import textures as tx


def woodset(k, name, h, vert=False, rough=.82):
    """materials for one wood colour: boards (lying / standing) and plain timber"""
    mat(name, 'wood', 1.15, wtint(h), rough=rough)
    mat(name + '_b', 'boards', 2.0, wtint(h, (.47, .40, .34)), rough=rough + .04)
    mat(name + '_v', 'boards', 2.0, wtint(h, (.47, .40, .34)), rough=rough + .04, turn=True)


class Atlas:
    """one building's painted boards and signs"""
    def __init__(self, k, size=(1024, 1024)):
        self.k = k; self.im = Image.new('RGBA', size, (0, 0, 0, 0)); self.y = 0; self.x = 0; self.rowh = 0
        k.extra['sign'] = (self.im, None)
        mat('sign', 'sign', 1, rough=.6); mat('fresco', 'sign', 1, rough=.92, mask=True)

    def region(self, w, h):
        W, H = self.im.size
        if self.x + w > W: self.x = 0; self.y += self.rowh + 4; self.rowh = 0
        assert self.y + h <= H, 'atlas full'
        r = (self.x, self.y, self.x + w, self.y + h); self.x += w + 4; self.rowh = max(self.rowh, h); return r

    def uv(self, r, pad=1):
        W, H = self.im.size
        a, b, c, d = (r[0] + pad) / W, (r[1] + pad) / H, (r[2] - pad) / W, (r[3] - pad) / H
        return [(a, d), (c, d), (c, b), (a, b)]

    def text(self, lines, w, h, bg, fg, border=None, kind='serif', px=150, inner=.13):
        """a sign board w x h metres; lines: strings (the first the largest)"""
        W, H = int(w * px), int(h * px)
        f = min(1, 1000 / W); W, H = int(W * f), int(H * f)
        r = self.region(W, H); d = ImageDraw.Draw(self.im)
        d.rectangle((r[0], r[1], r[2], r[3]), fill=bg)
        if border:
            b = max(2, int(H * .05)); d.rectangle((r[0] + b, r[1] + b, r[2] - b, r[3] - b), outline=border, width=max(2, b // 2 + 1))
        n = len(lines); sh = [1.0] + [.5] * (n - 1); tot = sum(sh); av = H * (1 - 2 * inner)
        y = r[1] + H * inner
        for t, s in zip(lines, sh):
            hh = av * s / tot; size = int(hh * 1.12)
            while True:
                fo = tx.font(kind, size); bb = d.textbbox((0, 0), t, font=fo)
                if (bb[2] - bb[0]) <= W * .86 or size < 8: break
                size -= 1
            cx = (r[0] + r[2]) / 2 - (bb[0] + bb[2]) / 2; cy = y + hh / 2 - (bb[1] + bb[3]) / 2
            d.text((cx, cy), t, font=fo, fill=fg); y += hh
        return r


def sign_board(k, at, r, x, y, w, h, z=.0, t=.07, frame='trim'):
    """a framed board on the wall (x the centre, y the bottom)"""
    k.box(frame, x - w / 2 - .07, x + w / 2 + .07, y - .07, y + h + .07, z, z + t, bev=.015, skip='z')
    k.quad('sign', (x - w / 2, y, z + t + .012), (x + w / 2, y, z + t + .012), (x + w / 2, y + h, z + t + .012), (x - w / 2, y + h, z + t + .012), uv=at.uv(r))
    k.loaf(x - w / 2 - .06, x + w / 2 + .06, z, z + t + .02, y + h + .07, .07, lite=True)


def hanging_sign(k, at, r, x, y, w, h, out=1.0, z=0):
    """a wrought-iron arm out of the wall with a two-sided board (its plane square to the wall)"""
    k.beam('iron', (x, y + h + .22, z), (x, y + h + .22, z + out + .12), .035, .035)
    k.beam('iron', (x, y + h + .75, z), (x, y + h + .24, z + out * .75), .025, .025)
    k.box('iron', x - .05, x + .05, y + h - .05, y + h + .85, z, z + .03)
    for s in (0, 1):
        k.box('iron', x - .008, x + .008, y + h, y + h + .22, z + out - .12 - s * (w - .24) - .008 , z + out - .12 - s * (w - .24) + .008)
    z1 = z + out; z0 = z1 - w
    k.box('trim', x - .028, x + .028, y - .03, y + h + .03, z0 - .03, z1 + .03, skip='')
    u = at.uv(r); X = x + .04
    k.quad('sign', (X, y, z1), (X, y, z0), (X, y + h, z0), (X, y + h, z1), uv=u)
    X = x - .04
    k.quad('sign', (X, y, z0), (X, y, z1), (X, y + h, z1), (X, y + h, z0), uv=u)


class Facade:
    """one wall seen from outside: windows and doors note their openings, wall() then cuts them"""
    def __init__(self, k, dz=0.0): self.k = k; self.op = []; self.dz = dz

    def wall(self, m, outline, z=None, rev=None, grain=None):
        k = self.k; z = self.dz if z is None else z
        ys = [p[1] for p in outline]; xs = [p[0] for p in outline]
        X, Y = {min(xs), max(xs)}, {min(ys), max(ys)}
        ops = [o for o in self.op if min(ys) - 1e-6 <= o[2] and o[3] <= max(ys) + 1e-6]
        for o in ops: X |= {o[0], o[1]}; Y |= {o[2], o[3]}
        X, Y = sorted(X), sorted(Y); n = len(outline)
        ar = sum(outline[i][0] * outline[(i + 1) % n][1] - outline[(i + 1) % n][0] * outline[i][1] for i in range(n))
        ol = outline if ar > 0 else outline[::-1]
        for a, b in zip(X[:-1], X[1:]):
            for c, d in zip(Y[:-1], Y[1:]):
                if any(o[0] - 1e-6 <= a and b <= o[1] + 1e-6 and o[2] - 1e-6 <= c and d <= o[3] + 1e-6 for o in ops): continue
                q = [(a, c), (b, c), (b, d), (a, d)]
                for i in range(n):
                    p0, p1 = ol[i], ol[(i + 1) % n]; ex, ey = p1[0] - p0[0], p1[1] - p0[1]
                    q = clip(q, ey, -ex, ey * p0[0] - ex * p0[1])
                    if len(q) < 3: break
                if len(q) >= 3: k.poly(m, [(x, y, z) for x, y in q], grain=grain)
        for x0, x1, y0, y1, arch, dep in ops:
            rm = rev or m
            yt = y1
            if arch:
                r = arch; cy = y1 - r; cx = (x0 + x1) / 2; hw = (x1 - x0) / 2; ns = 8
                # (an arch of rise r over the half width hw)
                A = [(cx - hw * np.cos(PI * i / (2 * ns)), cy + r * np.sin(PI * i / (2 * ns))) for i in range(ns + 1)]
                for i in range(ns):
                    k.poly(m, [(x0, y1, z), (*A[i], z), (*A[i + 1], z)], n=(0, 0, 1), grain=grain)
                    B = [(2 * cx - q[0], q[1]) for q in (A[i], A[i + 1])]
                    k.poly(m, [(x1, y1, z), (*B[1], z), (*B[0], z)], n=(0, 0, 1), grain=grain)
                    k.quad(rm, (*A[i], z), (*A[i], -dep), (*A[i + 1], -dep), (*A[i + 1], z))
                    k.quad(rm, (*B[1], z), (*B[1], -dep), (*B[0], -dep), (*B[0], z))
                yt = cy
            k.poly(rm, [(x0, y0, z), (x0, y0, -dep), (x0, yt, -dep), (x0, yt, z)])
            k.poly(rm, [(x1, y0, -dep), (x1, y0, z), (x1, yt, z), (x1, yt, -dep)])
            k.poly(rm, [(x0, y0, -dep), (x0, y0, z), (x1, y0, z), (x1, y0, -dep)])
            if not arch: k.poly(rm, [(x0, y1, z), (x0, y1, -dep), (x1, y1, -dep), (x1, y1, z)])

    # ---- windows
    def window(self, x, y, w, h, z=0.0, frame='white', case=None, casez=.035, shut=None, muntin=(2, 2), sill='stone', arch=0, dep=.2, lit=None, box=None, curtain=True, door=False, snow=True, hood=False, glass=None):
        """x the centre, y the bottom of the opening; z the wall's face. shut: the shutters' material; box: a flower box"""
        k = self.k; x0, x1, y0, y1 = x - w / 2, x + w / 2, y, y + h; z = z + self.dz
        self.op.append((x0, x1, y0, y1, arch, dep))
        lit = (k.r.uniform() < .66) if lit is None else lit
        zg = -dep + .05; f = .065; zf = zg + .07
        k.quad(glass or ('glass' if lit else 'glassoff'), (x0, y0, zg), (x1, y0, zg), (x1, y1, zg), (x0, y1, zg), uv=[(0, 1), (1, 1), (1, 0), (0, 0)])
        k.box(frame, x0, x0 + f, y0, y1, zg, zf, skip='zx'); k.box(frame, x1 - f, x1, y0, y1, zg, zf, skip='zX')
        k.box(frame, x0 + f, x1 - f, y0, y0 + f * (4 if door else 1), zg, zf, skip='zyxX')
        if not arch: k.box(frame, x0 + f, x1 - f, y1 - f, y1, zg, zf, skip='zYxX')
        else:
            r = arch; cy = y1 - r; ns = 8; hw = w / 2
            for s in (-1, 1):
                for i in range(ns):
                    p = [(x + s * R * np.cos(PI * j / (2 * ns)), cy + (r - (hw - R)) * np.sin(PI * j / (2 * ns))) for R in (hw, hw - f) for j in (i, i + 1)]
                    q = [(*p[0], zf), (*p[1], zf), (*p[3], zf), (*p[2], zf)]
                    k.poly(frame, q if s > 0 else q[::-1])
                    q = [(*p[2], zf), (*p[3], zf), (*p[3], zg), (*p[2], zg)]
                    k.poly(frame, q if s > 0 else q[::-1])
        nx, ny = muntin; zm = zg + .035
        for i in range(1, nx):
            c = x0 + w * i / nx; t = .035 if (nx % 2 == 0 and i == nx // 2) else .016
            k.box(frame, c - t, c + t, y0 + f, y1 - f, zg, zf if t > .03 else zm, skip='zyY')
        for j in range(1, ny):
            c = y0 + h * j / ny
            k.box(frame, x0 + f, x1 - f, c - .015, c + .015, zg, zm, skip='zxX')
        if curtain and not door and lit is not None and w < 2.2:
            zc = zg + .012; top = y1 - (arch * .9 if arch else 0) - .03
            for s in (-1, 1):
                a, b, c = x + s * (w / 2 - .02), x + s * w * .14, x + s * w * .30
                q = [(a, y0 + .05, zc), (c, y0 + .05, zc), (b, top, zc), (a, top, zc)]
                u = [(0, 1), (.4, 1), (.6, 0), (0, 0)]
                if s > 0: q, u = q[::-1], u[::-1]
                k.poly('curtain', q, uv=u)
        if case:
            c = .12; zz = z + casez
            if arch:
                r = arch; cy = y1 - r; ns = 8; hw = w / 2
                for s in (-1, 1):
                    k.box(case, x + s * hw, x + s * (hw + c), y0 - .02, cy, z, zz, skip='zy' + ('x' if s > 0 else 'X') + 'Y')
                    for i in range(ns):
                        g = lambda R, j: (x + s * (hw + R) * np.cos(PI * j / (2 * ns)), cy + (r + R) * np.sin(PI * j / (2 * ns)))
                        a, b, d, e = g(0, i), g(0, i + 1), g(c, i), g(c, i + 1)
                        q = [(*d, zz), (*e, zz), (*b, zz), (*a, zz)]; k.poly(case, q if s > 0 else q[::-1])
                        q = [(*d, z), (*e, z), (*e, zz), (*d, zz)]; k.poly(case, q if s > 0 else q[::-1])
            else:
                k.box(case, x0 - c, x0, y0 - .02, y1, z, zz, skip='zXY'); k.box(case, x1, x1 + c, y0 - .02, y1, z, zz, skip='zxY')
                k.box(case, x0 - c - .03, x1 + c + .03, y1, y1 + c + .03, z, zz + .015, skip='z')
        if hood:
            k.box(case or frame, x0 - .22, x1 + .22, y1 + .16, y1 + .24, z, z + .2, skip='z'); k.loaf(x0 - .2, x1 + .2, z + .01, z + .19, y1 + .24, .07, lite=True)
        if sill and not door:
            k.box(sill, x0 - .12, x1 + .12, y0 - .09, y0, -dep + .06, z + .11, skip='z', bev=0)
            if snow and not box: k.loaf(x0 - .08, x1 + .08, z - .1, z + .1, y0, .055, lite=True, nx=2)
        if box: self.flowerbox(x0 - .1, x1 + .1, y0 - .26, z + .1, m=box)
        if shut and not door:
            sw = min(w / 2, .62)
            for s in (-1, 1):
                a = x + s * (w / 2 + (.13 if case else .03)); self.shutter(a, a + s * sw, y0 + .0, y1 - (0 if not arch else arch * .5), z + .02, shut)
        return (x, y, w, h)

    def shutter(self, a, b, y0, y1, z, m):
        k = self.k; a, b = min(a, b), max(a, b)
        k.box(m, a, b, y0, y1, z, z + .035, grain='y', skip='z')
        r = .075
        for c, d in ((a, a + r), (b - r, b)): k.box(m, c, d, y0, y1, z + .035, z + .058, skip='z')
        for c in (y0, (y0 + y1) / 2 - r / 2, y1 - r): k.box(m, a + r, b - r, c, c + r, z + .035, z + .055, skip='zxX')

    def flowerbox(self, x0, x1, y, z, m='trim', d=.24):
        k = self.k
        k.box(m, x0, x1, y, y + .22, z, z + d, skip='z')
        k.loaf(x0 + .02, x1 - .02, z - .02, z + d + .06, y + .17, .26, m='green', nx=max(2, int((x1 - x0) / .45)), amp=1.6)
        k.loaf(x0 + .06, x1 - .06, z + .03, z + d - .02, y + .37, .075, lite=True)

    # ---- doors
    def door(self, x, y, w, h, z=0.0, leaf='door', case='stone', arch=0, dep=.32, glass=True, steps=0, ground=0.0, lamp=True, double=False, hood=None, casew=.2):
        k = self.k; x0, x1, y1 = x - w / 2, x + w / 2, y + h; z = z + self.dz
        self.op.append((x0, x1, y, y1, arch, dep))
        zg = -dep + .1
        k.quad(leaf + '_v', (x0, y, zg), (x1, y, zg), (x1, y1, zg), (x0, y1, zg))
        n = 2 if double else 1
        for i in range(n):
            a, b = x0 + w * i / n + .03, x0 + w * (i + 1) / n - .03; top = y1 - (arch if arch else .04); r = .13
            for c, d in ((a, a + r), (b - r, b)): k.box(leaf, c, d, y + .02, top, zg, zg + .05, skip='zy')
            for c in (y + .02, y + h * .38, top - r): k.box(leaf, a + r, b - r, c, c + r, zg, zg + .045, skip='zxX')
            if glass:
                c, d = y + h * .38 + r, top - r
                k.quad('glass' if glass is True else glass, (a + r, c, zg + .015), (b - r, c, zg + .015), (b - r, d, zg + .015), (a + r, d, zg + .015), uv=[(0, 1), (1, 1), (1, 0), (0, 0)])
                m = (a + b) / 2; k.box(leaf, m - .015, m + .015, c, d, zg, zg + .035, skip='zyY'); k.box(leaf, a + r, b - r, (c + d) / 2 - .015, (c + d) / 2 + .015, zg, zg + .035, skip='zxX')
            hx = (b - .07) if (double and i == 0) or not double else a + .07
            k.box('gold', hx - .02, hx + .02, y + h * .40, y + h * .52, zg + .05, zg + .09, skip='z')
        c = casew; zz = z + .06
        if case:
            if arch:
                r = arch; cy = y1 - r; ns = 9; hw = w / 2
                for s in (-1, 1):
                    k.box(case, x + s * hw, x + s * (hw + c), y, cy, z, zz, skip='zy' + ('x' if s > 0 else 'X') + 'Y')
                    for i in range(ns):
                        g = lambda R, j: (x + s * (hw + R) * np.cos(PI * j / (2 * ns)), cy + (r + R) * np.sin(PI * j / (2 * ns)))
                        a, b, d, e = g(0, i), g(0, i + 1), g(c, i), g(c, i + 1)
                        q = [(*d, zz), (*e, zz), (*b, zz), (*a, zz)]; k.poly(case, q if s > 0 else q[::-1])
                        q = [(*d, z), (*e, z), (*e, zz), (*d, zz)]; k.poly(case, q if s > 0 else q[::-1])
                        q = [(*a, zz), (*b, zz), (*b, z), (*a, z)]; k.poly(case, q if s > 0 else q[::-1])
            else:
                k.box(case, x0 - c, x0, y, y1, z, zz, skip='zyY', bev=.02); k.box(case, x1, x1 + c, y, y1, z, zz, skip='zyY', bev=.02)
                k.box(case, x0 - c - .05, x1 + c + .05, y1, y1 + c, z, zz + .03, skip='z', bev=.02)
        if steps:
            rise = (y - ground) / steps
            for i in range(steps):
                e = .45 + .32 * (steps - 1 - i); ex = .28 + .14 * (steps - 1 - i)
                k.box('ashlar', x0 - ex, x1 + ex, 0 if i == 0 else y - rise * (steps - i) - .02 , y - rise * (steps - 1 - i) - .01, z, z + e + .28, skip='zy')
        if lamp:
            for s in (-1, 1): lantern(k, x + s * (w / 2 + c + .28), y + h * .80, z)
        if hood: self.hood(x, y1 + .32, w + 1.5, z, hood)

    def hood(self, x, y, w, z, m, d=1.35):
        """a little shingled gable roof on two brackets over a door"""
        k = self.k; r = w / 2; s = .62
        for q in (-1, 1):
            a, b = (x, y + r * s), (x + q * r, y)
            P = [(x, y + r * s, z), (x, y + r * s, z + d), (*b, z + d), (*b, z)]
            k.poly('shingle', P if q > 0 else P[::-1], grain=(0, 0, 1))
            P = [(p[0], p[1] - .07, p[2]) for p in P]; k.poly(m + '_v', P[::-1] if q > 0 else P)
            k.beam(m, (x, y + r * s - .05, z + d), (x + q * (r + .03), y - .07, z + d), .05, .17)
            k.beam(m, (x + q * r, y - .02, z), (x + q * r, y - .02, z + d + .02), .06, .12)
            k.beam(m, (x + q * r * .82, y - .02, z + d * .8), (x + q * r * .82, y - .95, z + .02), .09, .11)
            k.beam(m, (x + q * r * .82, y + .04, z), (x + q * r * .82, y + .04, z + d - .04), .11, .13)
        snowroof(k, x, z + .0, z + d - .02, y + r * s, r, s, th=.2, R=.22, n=(7, 5), ins=.05)

    def awning(self, x0, x1, y, z, mats, out=1.25, drop=.62):
        """a striped cloth awning with a scalloped valance"""
        k = self.k; n = max(4, int(round((x1 - x0) / .32))); w = (x1 - x0) / n
        n_ = np.array((0, out, drop))
        for i in range(n):
            a, b = x0 + w * i, x0 + w * (i + 1); m = mats[i % 2]
            k.quad(m, (a, y - drop, z + out), (b, y - drop, z + out), (b, y, z), (a, y, z))
            k.quad(m, (a, y - .02, z), (b, y - .02, z), (b, y - drop - .02, z + out), (a, y - drop - .02, z + out))
            c = (a + b) / 2; yb = y - drop
            V = [(a, yb), (a, yb - .16), (a + w * .2, yb - .23), (c, yb - .26), (b - w * .2, yb - .23), (b, yb - .16), (b, yb)]
            k.prism(m, V, z + out - .008, z + out + .008)
        for xx in (x0, x1):
            q = [(xx, y - drop, z + out), (xx, y, z), (xx, y - drop, z)]
            k.poly(mats[0], q); k.poly(mats[0], q[::-1])
        L = np.hypot(out, drop); a = np.arctan2(drop, out)
        with k.at(T(0, y, z), RX(a)): k.loaf(x0 + .02, x1 - .02, .02, L * .72, .0, .10, r=.2)


def lantern(k, x, y, z, s=1.0):
    k.box('iron', x - .035 * s, x + .035 * s, y + .0, y + .34 * s, z, z + .025, skip='z')
    k.beam('iron', (x, y + .32 * s, z), (x, y + .32 * s, z + .27 * s), .022, .022)
    c = z + .24 * s; r = .085 * s
    k.box('lamp', x - r, x + r, y + .0, y + .22 * s, c - r, c + r)
    for a in (-1, 1):
        for b in (-1, 1): k.box('iron', x + a * r - .01, x + a * r + .01, y - .01, y + .23 * s, c + b * r - .01, c + b * r + .01, skip='yY')
    k.box('iron', x - r - .02, x + r + .02, y - .025, y, c - r - .02, c + r + .02)
    with k.at(T(x, 0, c)):
        k.pyramid('iron', (r + .035) * 1.414, y + .22 * s, y + .33 * s, seg=4, a0=PI / 4)
        k.loaf(-r, r, -r, r, y + .255 * s, .05, lite=True, nx=1)


BAL = {   # half silhouettes of a cut-out balcony board: (share of the width, share of the height)
    'tyrol': [(.92, 0), (.92, .12), (.5, .22), (.86, .40), (.92, .5), (.86, .60), (.5, .78), (.92, .88), (.92, 1)],
    'board': [(.9, 0), (.9, .46), (.55, .5), (.9, .54), (.9, 1)],
    'plain': [(.42, 0), (.42, 1)],
}


def balcony(k, x0, x1, y, d, z=0.0, m='trim', rail='trim', style='tyrol', h=1.0, flowers=True, ends='LR', step=.185, joists=1.15, posts=None, roofy=None, slat=None):
    """y the floor's top; ends: which sides have a return rail"""
    k.box(m + '_b', x0, x1, y - .05, y, z, z + d, grain='x', skip='zY'); k.poly(m + '_b', [(x0, y, z + d), (x1, y, z + d), (x1, y, z), (x0, y, z)])
    k.box(m, x0 - .02, x1 + .02, y - .25, y - .04, z + d - .02, z + d + .05, skip='', bev=.012)
    n = max(2, int(round((x1 - x0) / joists)))
    for i in range(n + 1):
        c = x0 + .12 + (x1 - x0 - .24) * i / n
        with k.at(T(c, 0, z), RY(-PI / 2)):
            k.prism(m, [(0, y - .05), (0, y - .27), (d + .02, y - .24), (d + .22, y - .17), (d + .26, y - .05)], -.075, .075)
    zr = z + d - .03
    k.box(rail, x0 - .03, x1 + .03, y + h - .09, y + h, zr - .06, zr + .08, bev=.012)
    k.box(rail, x0, x1, y + .09, y + .17, zr - .03, zr + .04, skip='xX')
    prof = BAL[style]; bh = h - .17 - .09
    def boards(a, b):
        n = max(1, int(round((b - a) / step))); w = (b - a) / n
        for i in range(n):
            c = a + w * (i + .5)
            P = [(c - w / 2 * p, y + .17 + bh * q) for p, q in prof] ; P = [(c + w / 2 * p, y + .17 + bh * q) for p, q in prof] + P[::-1]
            I = []
            m_ = len(prof); A = np.array([(px, py, zr + .018) for px, py in P])
            for q in range(m_ - 1): I += [(q, q + 1, 2 * m_ - 2 - q), (q, 2 * m_ - 2 - q, 2 * m_ - 1 - q)]
            off = k.r.uniform(0, 1, 2)
            U = k.uvof(rail, A, (0, 0, 1), (0, 1, 0)) + off
            k.add(rail, A, np.repeat([(0, 0, 1)], len(A), 0), U, I)
            A2 = A - (0, 0, .032); k.add(rail, A2, np.repeat([(0, 0, -1)], len(A), 0), U, [t[::-1] for t in I])
            for q in list(range(m_ - 1)) + list(range(m_, 2 * m_ - 1)):
                p0, p1 = P[q], P[q + 1]
                k.quad(rail, (*p0, zr + .018), (*p0, zr - .014), (*p1, zr - .014), (*p1, zr + .018), off=off)
    boards(x0 + .06, x1 - .06)
    for e, xx, rot in (('L', x0, 1), ('R', x1, -1)):
        if e not in ends: continue
        k.box(rail, xx - .055, xx + .055, y + h - .09, y + h, z, zr - .05, skip='z'); k.box(rail, xx - .03, xx + .03, y + .09, y + .17, z, zr - .03, skip='zZ')
        n = max(1, int(round((d - .1) / step))); w = (d - .1) / n
        for i in range(n):
            c = z + .04 + w * (i + .5); k.box(rail, xx - .016, xx + .016, y + .17, y + h - .09, c - w * .43, c + w * .43, grain='y', skip='yY')
    for p in (posts or []):
        k.box(m, p - .085, p + .085, y - .2, roofy(p) if callable(roofy) else (roofy or y + h + .1), zr - .09, zr + .08, bev=.015)
    if flowers:
        F = Facade(k); L = x1 - x0; n = max(1, int(round(L / 2.3))); g = L / n
        for i in range(n): F.flowerbox(x0 + g * i + .14, x0 + g * (i + 1) - .14, y + h - .30, zr + .09, m=m, d=.22)
    k.loaf(x0, x1, zr - .05, zr + .07, y + h, .055, lite=True, nx=max(3, int((x1 - x0) / 1.2)))
    k.loaf(x0 + .05, x1 - .05, zr - .45, zr - .05, y, .10, lite=True, nx=max(3, int((x1 - x0) / 1.6)))


def snowroof(k, x, z0, z1, yr, a, s, th=.42, R=.45, n=(13, 22), ins=.11, hip=0, bumps=1.0):
    """the snow on a gable roof: ridge along z at x, top y yr, half span a, slope s (m down per m out); one smooth sheet
    over both sides, thick, rounded off to the bare edge of the shingles"""
    ns, nl = n
    def ax(L, R, n):
        e = np.array([0, .05, .2, .5, 1.0]) * min(R, L * .45); return np.concatenate([e, np.linspace(e[-1], L - e[-1], n + 2)[1:-1], L - e[::-1]])
    q = ax(1, .5 / max(a, 1), ns); q = np.concatenate([q[:len(q) // 2 + len(q) % 2], []])
    half = np.concatenate([[0, .06, .16], np.linspace(.3, 1 - R / a, max(2, ns // 2)), 1 - np.array([.5, .2, .06, 0]) * R / a])
    half = np.unique(np.round(np.clip(half, 0, 1), 4)); u = np.concatenate([-half[::-1][:-1], half])
    v = ax(z1 - z0, R, nl) / (z1 - z0)
    U, V = np.meshgrid(v, u)
    ph = k.r.uniform(0, 9, 6)
    zz = z0 + (z1 - z0) * U
    wav = lambda t, p: .5 * np.sin(t * 1.3 + p) + .3 * np.sin(t * 3.1 + p * 2) + .2 * np.sin(t * 6.3 + p * 3)
    ie = ins * (1 + .6 * wav(zz, ph[0]) * bumps)
    X = V * (a - ie)
    ig = ins * (1 + .6 * wav(X + 20, ph[1]) * bumps)
    zc = (z0 + z1) / 2; Z = zc + (zz - zc) * (1 - 2 * ig / (z1 - z0))
    cosT = 1 / np.hypot(1, s)
    de = (a - ie - np.abs(X)) / cosT; dg = np.minimum(Z - (z0 + ig), (z1 - ig) - Z)
    d = np.clip(np.minimum(de, dg) / R, 0, 1)
    h = th * np.sqrt(np.clip(1 - (1 - d) ** 2, 0, 1)) * (1 + bumps * (.10 * np.sin(Z * .9 + ph[2] + X * .5) + .07 * np.sin(Z * 2.1 + X * 1.3 + ph[3])))
    soft = np.sqrt(X * X + (min(.35, .4 * th / s) * d) ** 2)
    Y = yr - s * soft - .012 + h
    k.sheet('snow', x + X, Y, Z)


def gable(k, x, z0, z1, yr, a, s, wall=None, zf=None, zb=None, m='trim', soffit='soffit', barge='trim', th=.42, t=.17, rafters=.95, purlins=(0, 1), icicles=True, ends='FB', R=.45, n=(13, 22), scallop=.05, bargeh=.30, eaves='LR'):
    """a gable roof, ridge along z at height yr, half span a, slope s. wall: the half width of the walls under it;
    zf / zb: the front / back wall's face. ends: which gable ends are open (bargeboards, purlin ends)"""
    ye = yr - a * s; L = np.hypot(a, a * s)
    for q in (-1, 1):
        A, B = (x, yr), (x + q * a, ye)
        P = [(x, yr, z0), (x, yr, z1), (B[0], ye, z1), (B[0], ye, z0)]
        k.poly('shingle', P if q > 0 else P[::-1], grain=(0, 0, 1))
        P = [(p[0], p[1] - t, p[2]) for p in P]; k.poly(soffit + '_b', P[::-1] if q > 0 else P, grain=(0, 0, 1))
        P = [(B[0], ye - t, z1), (B[0], ye - t, z0), (B[0], ye, z0), (B[0], ye, z1)]; k.poly(barge, P if q > 0 else P[::-1], grain=(0, 0, 1))
        for e, zz, sg in (('F', z1, 1), ('B', z0, -1)):   # the slab's raw edge
            P = [(x, yr - t, zz), (B[0], ye - t, zz), (B[0], ye, zz), (x, yr, zz)]; k.poly(barge, P if q * sg > 0 else P[::-1])
        if wall and ('L' if q < 0 else 'R') in eaves:
            nr = max(2, int((z1 - z0 - .5) / rafters)); c = wall - .1
            for i in range(nr + 1):
                zz = z0 + .28 + (z1 - z0 - .56) * i / nr
                k.beam(m, (x + q * c, yr - c * s - t - .075, zz), (x + q * (a - .1), yr - (a - .1) * s - t - .075, zz), .11, .16, skip='xY')
            k.box(barge, x + q * (a + .0), x + q * (a + .035), ye - t - .06, ye + .02, z0 + .02, z1 - .02, grain='z')
        if icicles and ('L' if q < 0 else 'R') in eaves: k.icicles((x + q * (a + .02), ye - t - .05, z0 + .2), (x + q * (a + .02), ye - t - .05, z1 - .2), int((z1 - z0) * 2.6), lmax=.55)
    for e, zz, sg, zw in (('F', z1, 1, zf), ('B', z0, -1, zb)):
        if e not in ends: continue
        for q in (-1, 1):   # bargeboards: a board down the rake, its lower edge cut in shallow scallops
            nn = max(4, int(a / .42)); top = [(x + q * a * i / nn * 1.004, yr + .05 - a * s * i / nn) for i in (0, nn)]
            low = []
            for i in range(nn * 2 + 1):
                f = i / (2 * nn); low.append((x + q * a * f * 1.004, yr + .05 - a * s * f - bargeh * np.hypot(1, s) + (scallop if i % 2 else 0)))
            P = top[::-1] + low if q > 0 else top + low[::-1]
            za, zb_ = (zz, zz + .055) if sg > 0 else (zz - .055, zz)
            k.prism(barge, P, za, zb_, grain=(a * q, -a * s, 0))
        k.box(barge, x - .13, x + .13, yr - bargeh * 1.5, yr + .10, zz + (0 if sg > 0 else -.09), zz + (.09 if sg > 0 else 0), bev=.015)   # the peak's board
        if zw is not None:
            for f in purlins:
                for q in ((-1, 1) if f else (1,)):
                    px = x + q * f * wall * (1 if f < 1 else .985); py = yr - abs(px - x) * s - t - (.17 if f else .30)
                    lo, hi = (zw - .1, zz - .14) if sg > 0 else (zz + .14, zw + .1)
                    L_ = hi - lo; h_ = .30
                    with k.at(T(px, py, lo if sg > 0 else hi), RY(-PI / 2 if sg > 0 else PI / 2)):
                        k.prism(m, [(0, .15), (0, -.15), (L_ - .30, -.15), (L_ - .12, -.05), (L_, .02), (L_, .15)], -.12, .12)
                    if f:   # a brace from the wall
                        k.beam(m, (px, py - .1, zw + sg * min(.95, L_ * .6)), (px, py - 1.05, zw), .13, .14)
    snowroof(k, x, z0, z1, yr, a, s, th=th, R=R, n=n)


def truss(k, x, yr, a, s, z, m='trim', y=None, drop=1.25):
    """an open king-post truss in the gable's overhang"""
    w = drop / s; yb = yr - drop
    k.beam(m, (x - w, yb, z), (x + w, yb, z), .14, .18, bev=.015)
    k.box(m, x - .085, x + .085, yb - .32, yr - .2, z - .08, z + .08, bev=.015)
    for q in (-1, 1): k.beam(m, (x + q * .08, yb + .12, z), (x + q * w * .5, yr - drop * .5 - .12, z), .1, .12)


def chimney(k, x, z, y0, y1, w=.8, d=.6, m='plaster', smoke=True):
    k.box(m, x - w / 2, x + w / 2, y0, y1, z - d / 2, z + d / 2, skip='yY', grain='x')
    k.box('stone', x - w / 2 - .08, x + w / 2 + .08, y1, y1 + .1, z - d / 2 - .08, z + d / 2 + .08)
    for a in (-1, 1):
        for b in (-1, 1): k.box('stone', x + a * (w / 2 - .1) - .07, x + a * (w / 2 - .1) + .07, y1 + .1, y1 + .34, z + b * (d / 2 - .1) - .07, z + b * (d / 2 - .1) + .07, skip='yY')
    k.box('glassoff', x - w / 2 + .1, x + w / 2 - .1, y1 + .1, y1 + .33, z - d / 2 + .1, z + d / 2 - .1, skip='yY')
    k.box('stone', x - w / 2 - .12, x + w / 2 + .12, y1 + .34, y1 + .44, z - d / 2 - .12, z + d / 2 + .12, bev=.02)
    k.loaf(x - w / 2 - .1, x + w / 2 + .1, z - d / 2 - .1, z + d / 2 + .1, y1 + .44, .24, r=.3)


def logends(k, hw, hd, y0, y1, m='logs', step=.34, out=.24):
    """the crossed ends of a log house's walls at its four corners"""
    n = int((y1 - y0) / step)
    for i in range(n):
        y = y0 + step * (i + .5)
        for sx in (-1, 1):
            for sz in (-1, 1):
                if i % 2: k.box(m, sx * (hw - .02), sx * (hw + out), y - .13, y + .13, sz * hd - sz * .20, sz * hd + sz * .02, skip='x' if sx > 0 else 'X', bev=.025)
                else: k.box(m, sx * hw - sx * .20, sx * hw + sx * .02, y - .13, y + .13, sz * (hd - .02), sz * (hd + out), skip='z' if sz > 0 else 'Z', bev=.025)


def cornerposts(k, hw, hd, y0, y1, m='trim', w=.2):
    for sx in (-1, 1):
        for sz in (-1, 1): k.box(m, sx * hw - w / 2, sx * hw + w / 2, y0, y1, sz * hd - w / 2, sz * hd + w / 2, bev=.02)


def quoins(k, hw, hd, y0, y1, m='ashlar', h=.42, out=.035):
    n = int((y1 - y0) / h)
    for i in range(n):
        a, b = (.62, .36) if i % 2 else (.36, .62)
        for sx in (-1, 1):
            for sz in (-1, 1):
                k.box(m, sx * (hw + out), sx * (hw - a), y0 + h * i + .012, y0 + h * (i + 1) - .012, sz * (hd + out), sz * (hd - b), bev=.02)


SIDES = {'F': 0, 'R': PI / 2, 'B': PI, 'L': -PI / 2}


def sides(k, hw, hd):
    """the four walls' frames: name, half width, transform"""
    return [('F', hw, T(0, 0, hd)), ('R', hd, T(hw, 0, 0) @ RY(PI / 2)), ('B', hw, T(0, 0, -hd) @ RY(PI)), ('L', hd, T(-hw, 0, 0) @ RY(-PI / 2))]


def tube(k, m, pts, r, seg=6):
    """a round bar bent through pts"""
    P = np.asarray(pts, float); n = len(P)
    t = np.gradient(P, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True)
    u = np.cross(t[0], (0, 0, 1.) if abs(t[0][2]) < .9 else (1., 0, 0)); u /= np.linalg.norm(u)
    V, N_, I = [], [], []
    for i in range(n):
        u = u - t[i] * u.dot(t[i]); u /= np.linalg.norm(u); v = np.cross(t[i], u)
        for s in range(seg):
            a = 2 * PI * s / seg; d = u * np.cos(a) + v * np.sin(a); V.append(P[i] + d * r); N_.append(d)
            if i:
                a_, b_ = (i - 1) * seg + s, (i - 1) * seg + (s + 1) % seg; I += [(a_, b_, b_ + seg), (a_, b_ + seg, a_ + seg)]
    k.add(m, V, N_, np.asarray(V)[:, :2] / MATS[m]['tile'], I)


def fachwerk(k, xs, ys, z, m='trim', w=.17, t=.05, braces=()):
    """a timber frame let into a plastered wall: posts at xs, rails at ys, braces ((x0, y0, x1, y1), ...)"""
    for y in ys: k.box(m, min(xs) - w / 2, max(xs) + w / 2, y - w / 2, y + w / 2, z - .02, z + t + .012, skip='z')
    for x in xs: k.box(m, x - w / 2, x + w / 2, min(ys) + w / 2, max(ys) - w / 2, z - .02, z + t, skip='zyY')
    for a, b, c, d in braces: k.beam(m, (a, b, z + t / 2 - .015), (c, d, z + t / 2 - .015), t, w * .9)


def dormer(k, x, y, z, w, h, L, wall='plaster', s=.8, over=.3, win=(1.0, 1.1), shut=None, th=.3, trim='trim', case='trim', frame='white'):
    """a gabled dormer facing +z: its front at z, its sill line at y, running back L into the roof"""
    hw = w / 2; yr = y + h + (hw + over) * s
    with k.at(T(x, 0, z)):
        F = Facade(k); F.window(0, y + .22, win[0], win[1], case=case, frame=frame, shut=shut, muntin=(2, 2), sill=trim)
        e = yr - hw * s - .1
        F.wall(wall, [(-hw, y - .5), (hw, y - .5), (hw, e), (0, yr - .1), (-hw, e)])
        for q in (-1, 1):
            P = [(q * hw, y - .5, 0), (q * hw, y - .5, -L), (q * hw, e, -L), (q * hw, e, 0)]; k.poly(wall, P if q > 0 else P[::-1])
        k.box(trim, -hw - .06, hw + .06, y - .62, y - .5, -.1, .1)
    with k.at(T(x, 0, 0)):
        gable(k, 0, z - L, z + .38, yr, hw + over, s, wall=None, m=trim, ends='F', barge=trim, th=th, t=.10, R=.3, n=(7, 6), bargeh=.17, scallop=0, icicles=False)


def shopfront(F, x, y, w, h, m='shop', n=3, z=0.0, base=.55, fascia=.0, lit=True, show=None):
    """a shop window: a panelled stall riser, tall lights with a transom, a cornice"""
    k = F.k
    F.window(x, y + base, w, h - base, z=z, frame=m, case=m, casez=.06, muntin=(n, 1), sill=m, lit=lit, curtain=False, dep=.24, snow=False, glass=show and 'show_' + show)
    z = z + F.dz; x0, x1 = x - w / 2, x + w / 2
    k.box(m, x0 + .02, x1 - .02, y + h - .55, y + h - .49, z - .17, z - .10, skip='z')
    k.box(m, x0 - .12, x1 + .12, y, y + base - .09, z, z + .06, skip='zY')
    g = (w + .1) / n
    for i in range(n): k.box(m, x0 - .05 + g * i + .08, x0 - .05 + g * (i + 1) - .08, y + .1, y + base - .19, z + .06, z + .085, skip='z', bev=.012)


def tubtree(k, x, z, h=1.5, y=0.0):
    """a clipped fir in a wooden tub"""
    k.box('trim', x - .27, x + .27, y, y + .48, z - .27, z + .27, bev=.02, skip='y')
    with k.at(T(x, y + .44, z)):
        for i in range(3):
            r = .40 - .10 * i; a = h * (.02 + .27 * i); k.lathe('green', [(r * .55, a), (r, a + .06), (r * .62, a + h * .24), (r * .2, a + h * .44)], seg=9, a0=i)
        k.lathe('snow', [(.16, h * .80), (.09, h * .93), (0.001, h * 1.0)], seg=8)
        for i in range(2):
            r = .40 - .10 * i; a = h * (.02 + .27 * i); k.lathe('snow', [(r * .90, a + h * .085), (r * .60, a + h * .27)], seg=9, a0=i)

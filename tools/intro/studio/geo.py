# geo.py: the snow of the Icecold Studio ident, as numbers: the lettering, the ground before and after the wind, the crumbs.
# The frame is about 2.1 wide; 1 = half a metre. The surface is scanned snow (public/textures/ground/snow.webp).
import math, os, numpy as np
from scipy import ndimage as ND
from shapely.geometry import box
from shapely.ops import unary_union
from shapely import affinity
from PIL import Image, ImageDraw
REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..')
SCAN = os.path.join(REPO, 'public', 'textures', 'ground', 'snow.webp')
sst = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))

# ---------------------------------------------------------------- the lettering
def letter(ch, w, h, s, t, r):
    """w x h, uprights s wide, bars t high, r the corner's outer radius -> the shape, how far the pen moves"""
    ro, ri = r, max(.012, r - (s + t) / 2)
    ring = lambda x0, y0, x1, y1, rad: box(x0 + rad, y0 + rad, x1 - rad, y1 - rad).buffer(rad, quad_segs=24)
    outer = ring(0, 0, w, h, ro); inner = ring(s, t, w - s, h - t, ri); m = h / 2
    if ch == 'I': return box(0, 0, s, h), s
    if ch == 'L': return unary_union([box(0, 0, s, h), box(0, 0, w * .90, t)]), w * .90
    if ch == 'T': return unary_union([box(0, h - t, w, h), box(w / 2 - s / 2, 0, w / 2 + s / 2, h)]), w
    if ch == 'E': return unary_union([box(0, 0, s, h), box(0, 0, w * .91, t), box(0, h - t, w * .91, h), box(0, m - t * .46 + h * .012, w * .82, m + t * .46 + h * .012)]), w * .91
    if ch == 'O': return outer.difference(inner), w
    if ch == 'D':
        o = unary_union([outer, box(0, 0, w * .5, h)]); i = unary_union([inner, box(s, t, w * .5, h - t)]); return o.difference(i), w
    if ch == 'U': return unary_union([outer.intersection(box(0, 0, w, m)), box(0, m, s, h), box(w - s, m, w, h)]).difference(unary_union([inner.intersection(box(0, 0, w, m)), box(s, m - .01, w - s, h + 1)])), w
    if ch == 'C': g = h * .150; return outer.difference(inner).difference(box(w / 2, m - g, w + 1, m + g)), w
    if ch == 'S':
        c = (h - 3 * t) / 2; ri = min(ri, c * .49); ro = min(ro, (c + 2 * t) * .49); g = c * .40
        up = ring(0, m - t / 2, w, h, ro).difference(ring(s, m + t / 2, w - s, h - t, ri)); lo = ring(0, 0, w, m + t / 2, ro).difference(ring(s, t, w - s, m - t / 2, ri))
        up = up.difference(box(w / 2, 0, w + 1, h - t - g)); lo = lo.difference(box(-1, t + g, w / 2, h))
        return unary_union([up, lo, box(w * .4, m - t / 2, w * .6, m + t / 2)]), w
def line(word, h, s, t, r, gaps, width):
    """the word set to `width` exactly: the letters' own width gives -> a shape per letter"""
    def lay(w):
        x, o = 0, []
        for i, ch in enumerate(word):
            p, a = letter(ch, w, h, s, t, r); o.append(affinity.translate(p, x, 0)); x += a + (gaps[i] if i < len(gaps) else 0)
        return o, x
    lo, hi = s * 2.05, 3.
    for _ in range(50):
        mid = (lo + hi) / 2; x = lay(mid)[1]
        lo, hi = (lo, mid) if x > width else (mid, hi)
    return lay(lo)[0]
def logo():
    """ICECOLD, under it STUDIO in the same narrow letters: small, wide apart, just as wide"""
    WID, h1, h2, gap, g1 = 1.20, .300, .112, .078, .043; top = line('ICECOLD', h1, .058, .053, .060, [g1, g1 - .004, g1 - .004, g1 - .006, g1, g1 - .012], WID)
    low = line('STUDIO', h2, .0370, .0285, .031, [.111, .110, .114, .116, .114], WID); tot = h1 + gap + h2
    return [affinity.translate(p, -WID / 2, tot / 2 - h1) for p in top] + [affinity.translate(p, -WID / 2, -tot / 2) for p in low]

# ---------------------------------------------------------------- rasters: x to the right, y up (row 0 at the bottom)
class Raster:
    def __init__(s, x0, y0, x1, y1, px):
        s.x0, s.y0, s.px = x0, y0, px; s.w, s.h = int(round((x1 - x0) * px)), int(round((y1 - y0) * px))
    def xy(s): return np.meshgrid(s.x0 + (np.arange(s.w) + .5) / s.px, s.y0 + (np.arange(s.h) + .5) / s.px)
    def at(s, a, x, y, out=0., order=1): return ND.map_coordinates(np.float32(a), [(y - s.y0) * s.px - .5, (x - s.x0) * s.px - .5], order=order, mode='constant', cval=out, prefilter=order > 1)
    def fill(s, shape, k=2):
        im = Image.new('L', (s.w * k, s.h * k), 0); d = ImageDraw.Draw(im); q = lambda c: [((x - s.x0) * s.px * k - .5, (y - s.y0) * s.px * k - .5) for x, y in c]
        for p in (shape.geoms if hasattr(shape, 'geoms') else [shape]):
            d.polygon(q(p.exterior.coords), fill=255)
            for i in p.interiors: d.polygon(q(i.coords), fill=0)
        return np.asarray(im) > 127
    def sdf(s, shape):
        m = s.fill(shape); d = (ND.distance_transform_edt(m) - ND.distance_transform_edt(~m)) / (2 * s.px); d = d.reshape(s.h, 2, s.w, 2).mean((1, 3)); return d.astype(np.float32)   # (+ inside)

def noise(shape, wave_px, seed, sx=1., sy=1.):
    """soft noise with bumps about wave_px wide, rms about .45"""
    r = np.random.default_rng(seed); s = wave_px / 2.6; k = max(1, int(min(sx, sy) * s / 2.2)); h, w = (shape[0] + k - 1) // k + 2, (shape[1] + k - 1) // k + 2
    a = ND.gaussian_filter(r.standard_normal((h, w)).astype(np.float32), (s * sy / k, s * sx / k), mode='wrap'); a /= a.std() * 2.2
    return a[:shape[0], :shape[1]] if k == 1 else ND.zoom(a, k, order=1)[:shape[0], :shape[1]]

# ---------------------------------------------------------------- scanned snow (ambientCG, CC0; tools/ground/make_surfaces.py): slopes -> heights
_scan = {}
def scan(which):
    """a 1024 x 1024 tile of real snow, heights in tile widths. 0 settled powder, 1 wind crust"""
    if which not in _scan:
        a = np.asarray(Image.open(SCAN)).astype(np.float64) / 127.5 - 1; gx, gy = (a[..., 0] / 3.2, a[..., 1] / 3.2) if which == 0 else (a[..., 2] / 2, a[..., 3] / 2)
        gx, gy = gx - gx.mean(), gy - gy.mean(); n = gx.shape[0]; k = np.fft.fftfreq(n) * 2 * np.pi * n; kx, ky = np.meshgrid(k, k); q = kx * kx + ky * ky; q[0, 0] = 1
        H = (-1j * kx * np.fft.fft2(gx) - 1j * ky * np.fft.fft2(gy)) / q; H[0, 0] = 0; _scan[which] = np.fft.ifft2(H).real.astype(np.float32)
    return _scan[which]
def ground(which, x, y, tile, turn=0., ox=0., oy=0.):
    """its height at x, y, one tile `tile` wide, turned by `turn`"""
    a = scan(which); n = a.shape[0]; c, s = math.cos(turn), math.sin(turn); u, v = ((x * c + y * s) / tile + ox) * n, ((-x * s + y * c) / tile + oy) * n
    return ND.map_coordinates(a, [v % n, u % n], order=1, mode='grid-wrap') * tile

# ---------------------------------------------------------------- the camera the pictures are taken with (the shader has the same numbers)
TILT, DIST, F, AT = .62, 2.83, 2.4, (0., .012, 0.)
U, V = 1.25, .58     # the picture's half width and half height; the 16:9 frame is .889 x .5 of it
fw = np.array([0, math.sin(TILT), -math.cos(TILT)]); up = np.array([0, math.cos(TILT), math.sin(TILT)]); CAM = np.array(AT) - fw * DIST
SUN_AZ, SUN_EL = math.radians(146.), math.radians(17.); TO_SUN = np.array([math.cos(SUN_AZ) * math.cos(SUN_EL), math.sin(SUN_AZ) * math.cos(SUN_EL), math.sin(SUN_EL)])
def onto(qx, qy, z=0.):
    """the place on the plane z that the picture shows at qx, qy"""
    dy, dz = fw[1] * F + up[1] * qy, fw[2] * F + up[2] * qy; t = (z - CAM[2]) / dz; return qx * t, CAM[1] + dy * t

# ---------------------------------------------------------------- the ground
PRESS = {1: .0445, 3: .0445, 6: .0465}   # the two C's and the D: deep and level enough that the low sun does not reach the floor at their shoulders
CALM = (.540, -.189)   # the middle of STUDIO's last letter: smooth, and nothing lies there (from afar a speck in it makes a Q of the O)
class Snow:
    def __init__(s, D=.040, seed=7):
        R = s.R = Raster(-.82, -.46, .82, .46, 1500); px = R.px; sh = (R.h, R.w); N = lambda w, k, sx=1., sy=1.: noise(sh, w * px, seed * 100 + k, sx, sy); rng = np.random.default_rng(seed)
        X, Y = R.xy(); L = logo(); e = np.full(sh, -9., np.float32); depth = np.zeros(sh, np.float32)
        for i, p in enumerate(L):   # every letter its own block: a hair deeper or shallower, not quite level
            d = R.sdf(p); b = p.bounds; cx, cy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2; big = i < 7; dk = (D if big else D * .80) * (1 + .07 * rng.standard_normal()); ax, ay = rng.normal(0, .022, 2)
            if i in PRESS: dk, ay = PRESS[i], 0.
            near = d > e; e = np.maximum(e, d); depth = np.where(near, dk + ax * (X - cx) + ay * (Y - cy), depth)
        s.small = Y < -.06
        ragged = sst(-.15, .55, N(.13, 1)); fine = np.where(s.small, .62, 1); e = e + fine * ((.0007 + .0021 * ragged) * N(.021, 2) + (.0005 + .0013 * ragged) * N(.0085, 3)) + .00035 * N(.004, 4)
        wall = sst(-.0008, .0042, e) * .93 + .07 * sst(.002, .011, e)
        # loose snow the wind left inside: behind the edges it blew over, less against those it blew at, a little round every foot
        ins = e > .0008; ix = np.arange(R.w)[None, :].repeat(R.h, 0); last = np.maximum.accumulate(np.where(ins, -1, ix), 1); nxt = np.minimum.accumulate(np.where(ins, 1 << 20, ix)[:, ::-1], 1)[:, ::-1]
        dl, dr = [ND.gaussian_filter1d(np.minimum(q / px, .2).astype(np.float32), .0035 * px, axis=0) for q in (ix - last, nxt - ix)]
        al, ar, af = sst(-.35, .75, N(.075, 5, .8, 1.6)), sst(-.05, .85, N(.085, 6, .8, 1.6)), sst(-.3, .8, N(.05, 7))
        left, right, foot = depth * (.10 + .62 * al) * np.exp(-(dl / (.010 + .020 * al)) ** 1.35), depth * (.04 + .46 * ar) * np.exp(-(dr / (.010 + .017 * ar)) ** 1.35), .0065 * af * np.exp(-np.maximum(e, 0) / .0060)
        k = 260.; lie = np.logaddexp(np.logaddexp(left * k, right * k), np.logaddexp(foot * k, 0)) / k - math.log(4) / k
        floor_ = -depth + .0009 * N(.045, 8) + .00035 * N(.012, 9) + np.maximum(lie, 0) * (1 + .10 * N(.012, 10))
        # the edge: a low lip pushed up round it, bits of it broken away
        lip = (.0042 * np.exp(-((e + .0060) / .0060) ** 2) + .0018 * np.exp(-((e + .018) / .014) ** 2)) * np.clip(.55 + .9 * N(.050, 11), 0, 2) - .0085 * sst(.18, .60, N(.030, 12)) * np.exp(-((e + .0022) / .0046) ** 2)
        s.e, s.wall, s.floor, s.lip = [np.float16(a) for a in (e, wall, floor_, lip * (e < .012))]
        r2 = np.random.default_rng(seed + 50); s.sw = [ND.gaussian_filter(r2.standard_normal((260, 340)).astype(np.float32), w * 60 / 2.6) for w in (1.0, .34)]; s.sw = [a / a.std() / 2.2 for a in s.sw]
    def swell(s, x, y):
        c = [(y + 1.7) * 60, (x + 2.8) * 60]; return .0125 * ND.map_coordinates(s.sw[0], c, order=3, mode='nearest') + .0042 * ND.map_coordinates(s.sw[1], c, order=3, mode='nearest')
    def before(s, x, y):   # as it lay: settled powder
        return s.swell(x, y) + .0085 + 1.15 * ground(0, x, y, 1.45, .35, .13, .41)
    def after(s, x, y):    # the ground the wind has swept, the name in it
        rough = .85 * ground(1, x, y, 1.75, .06, .37, .22) + .60 * ground(0, x, y, 1.45, .35, .13, .41) + .45 * ground(0, x, y, .62, 1.9, .7, .2)
        g = s.swell(x, y) + rough * (1 - .70 * np.exp(-(((x - CALM[0]) ** 2 + (y - CALM[1]) ** 2) / .045 ** 2) ** 2))
        w = s.R.at(s.wall, x, y); return g * (1 - w * .85) + s.R.at(s.floor, x, y) * w + s.R.at(s.lip, x, y)

def ico(sub):
    t = (1 + 5 ** .5) / 2; v = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]; v = [np.array(a) / np.linalg.norm(a) for a in v]
    f = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    for _ in range(sub):
        mid, g = {}, []
        def m(a, b):
            k = (min(a, b), max(a, b))
            if k not in mid: p = v[a] + v[b]; v.append(p / np.linalg.norm(p)); mid[k] = len(v) - 1
            return mid[k]
        for a, b, c in f: x, y, z = m(a, b), m(b, c), m(c, a); g += [(a, x, z), (b, y, x), (c, z, y), (x, y, z)]
        f = g
    return np.array(v), np.array(f, np.int64)
def chunk(rng, v):
    """a crumb of snow: a broken bit with flat faces, not a ball"""
    n = rng.normal(size=(int(rng.integers(6, 12)), 3)); n /= np.linalg.norm(n, axis=1, keepdims=True); d = rng.uniform(.38, .95, len(n)); c = np.maximum(v @ n.T, .02); r = 1 / ((1 + ((c / d) ** 12).sum(1)) ** (1 / 12.))
    for _ in range(4): k = rng.normal(size=3) * rng.uniform(2, 6); r = r * (1 + .05 * np.sin(v @ k + rng.uniform(0, 6.28)))
    return v * r[:, None] * np.array([1.12, rng.uniform(.65, 1.05), rng.uniform(.50, .85)])
def crumbs(s, seed=3):
    """the crumbs lying about -> vertices, triangles"""
    rng = np.random.default_rng(seed); R = s.R; e, X = np.float32(s.e), R.xy()[0]; Vs, Fs, base = [], [], 0; forms = {k: [(chunk(rng, ico(k)[0]), ico(k)[1]) for _ in range(20)] for k in (1, 2, 3)}
    clump = np.clip(.12 + 1.5 * noise(e.shape, .085 * R.px, 901), 0, 2) ** 1.5; fine = np.clip(.35 + noise(e.shape, .05 * R.px, 902), 0, 2)
    lee = ND.gaussian_filter1d(np.exp(-np.maximum(0, -e) / .016), .05 * R.px, axis=1)
    def sow(num, where, r0, r1, pw, sink):
        nonlocal base
        p = np.cumsum(where.ravel().astype(np.float64)); i = np.searchsorted(p, rng.random(num) * p[-1]); x = R.x0 + (i % R.w + rng.random(num)) / R.px; y = R.y0 + (i // R.w + rng.random(num)) / R.px; rad = r0 + (r1 - r0) * rng.random(num) ** pw * np.where(s.small.ravel()[i], .38, 1); z = s.after(x, y)
        for a, b, c, r in zip(x, y, z, rad):
            v, f = forms[3 if r > .0065 else 2 if r > .0028 else 1][int(rng.integers(20))]; q = rng.normal(size=4); q /= np.linalg.norm(q); w, i_, j, k = q
            M = np.array([[1 - 2 * (j * j + k * k), 2 * (i_ * j - k * w), 2 * (i_ * k + j * w)], [2 * (i_ * j + k * w), 1 - 2 * (i_ * i_ + k * k), 2 * (j * k - i_ * w)], [2 * (i_ * k - j * w), 2 * (j * k + i_ * w), 1 - 2 * (i_ * i_ + j * j)]])
            if math.hypot(a - CALM[0], b - CALM[1]) > .034: Vs.append((v @ M.T) * r + (a, b, c + r * sink)); Fs.append(f + base); base += len(v)
    out, ins = e < -.0015, e > .0035; dist, di = np.maximum(0, -e), np.maximum(0, e); tight = ND.gaussian_filter(ins.astype(np.float32), .035 * R.px); open_ = np.clip(1.15 - 1.5 * tight, .12, 1) * np.where(s.small, .22, 1)
    sow(780, out * np.exp(-dist / .015) * clump * open_, .0016, .0098, 3.4, .30)                            # broken off the edges
    sow(1900, out * (np.exp(-dist / .018) * (fine + clump) + .03 * lee) * open_, .0010, .0024, 1.8, .10)     # their fine grit
    sow(230, ins * np.exp(-np.maximum(0, di - .004) / .0065) * (.25 + clump) * np.where(s.small, .12, 1), .0016, .0078, 3.0, .35)   # fallen in
    sow(700, ins * (np.exp(-np.maximum(0, di - .004) / .008) * (.3 + fine) + .05) * np.where(s.small, .25, 1), .0010, .0024, 1.8, .15)
    sow(300, out * (.10 + lee) * (.2 + clump) * open_, .0014, .0058, 3.4, .22)                               # and strewn about downwind
    return np.concatenate(Vs).astype(np.float32), np.concatenate(Fs)
def lines(half, fine_to, step, fine_step):
    """grid lines from -half to half, closer together within fine_to"""
    o, q = [], -half
    while q < half: o.append(q); q += fine_step + (step - fine_step) * sst(fine_to[1], fine_to[1] + .10, q) if q > 0 else fine_step + (step - fine_step) * sst(-fine_to[0], -fine_to[0] + .10, -q)
    return np.array(o + [half])
def sheet(height, scale=1.):
    """the ground as a net of triangles, as fine as the picture needs it everywhere"""
    a, b = lines(U * 1.06, (-.60, .60), 1.5 / 960 * scale, .72 / 960 * scale), lines(V * 1.08, (-.185, .185), 1.5 / 960 * scale, .72 / 960 * scale); X, Y = onto(*np.meshgrid(a, b)); Z = height(X, Y); n, m = len(b), len(a)
    i = (np.arange(n - 1)[:, None] * m + np.arange(m - 1)[None, :]).ravel(); return np.stack([X, Y, Z], 2).reshape(-1, 3).astype(np.float32), np.stack([i, i + 1, i + m + 1, i + m], 1)

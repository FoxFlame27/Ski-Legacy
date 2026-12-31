# make_ident.py <out.png> [preview folder]: the snow of the Icecold Studio ident (native/src/game/intro.cpp): a stretch of snow, 2.6 wide, with the
# studio's name pressed into it. 16-bit PNG, red: the pressed snow's height, green: the snow before (and with loose powder over the name), blue: how
# open the pressed snow lies to the sky. Heights: 0 … 1 stands for -0.09 … +0.05
import sys, math, numpy as np
from scipy import ndimage as ND
from shapely.geometry import Polygon, LineString, box
from shapely.ops import unary_union
from shapely import affinity
from PIL import Image, ImageDraw
W, H = 2048, 1152; SPAN = 2.6; PX = W / SPAN; LOW, HIGH = -.09, .05
rng = np.random.default_rng(1908)

# ---- the lettering: one weight, square shoulders with a round corner, everything cut straight; ICECOLD tall and narrow, STUDIO low and wide
def bend(pts, r):
    """a line through pts, its corners rounded with radius r"""
    out = [pts[0]]
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        a, b, c = map(np.array, (a, b, c)); u, v = (a - b) / np.linalg.norm(a - b), (c - b) / np.linalg.norm(c - b); p, q = b + u * r, b + v * r; o = b + (u + v) * r
        a0, a1 = math.atan2(*(p - o)[::-1]), math.atan2(*(q - o)[::-1]); d = (a1 - a0 + math.pi) % (2 * math.pi) - math.pi
        out += [tuple(o + r * np.array([math.cos(a0 + d * t), math.sin(a0 + d * t)])) for t in np.linspace(0, 1, 14)]
    return out + [pts[-1]]
def letter(ch, w, h, s, t, r):
    """w x h, uprights s wide, bars t high, r the corner's outer radius"""
    ro, ri = r, max(.011, r - (s + t) / 2)
    def ring(x0, y0, x1, y1, rad): return box(x0 + rad, y0 + rad, x1 - rad, y1 - rad).buffer(rad, quad_segs=14)
    outer = ring(0, 0, w, h, ro); inner = ring(s, t, w - s, h - t, ri); m = h / 2
    if ch == 'I': return box(0, 0, s, h), s
    if ch == 'L': return unary_union([box(0, 0, s, h), box(0, 0, w * .92, t)]), w * .92
    if ch == 'T': return unary_union([box(0, h - t, w, h), box(w / 2 - s / 2, 0, w / 2 + s / 2, h)]), w
    if ch == 'E': return unary_union([box(0, 0, s, h), box(0, 0, w * .92, t), box(0, h - t, w * .92, h), box(0, m - t / 2, w * .84, m + t / 2)]), w * .92
    if ch == 'O': return outer.difference(inner), w
    if ch == 'D':
        o = unary_union([outer, box(0, 0, w * .5, h)]); i = unary_union([inner, box(s, t, w * .5, h - t)]); return o.difference(i), w
    if ch == 'U': return unary_union([outer.intersection(box(0, 0, w, m)), box(0, m, s, h), box(w - s, m, w, h)]).difference(unary_union([inner.intersection(box(0, 0, w, m)), box(s, m - .01, w - s, h + 1)])), w
    if ch == 'C': g = h * .155; return outer.difference(inner).difference(box(w / 2, m - g, w + 1, m + g)), w
    if ch == 'S':
        up = ring(0, m - t / 2, w, h, ro).difference(ring(s, m + t / 2, w - s, h - t, ri)); lo = ring(0, 0, w, m + t / 2, ro).difference(ring(s, t, w - s, m - t / 2, ri)); g = (h - 3 * t) / 2 * .30
        up = up.difference(box(w / 2, 0, w + 1, h - t - g)).union(box(w * .4, m - t / 2, w * .6, m + t / 2)); lo = lo.difference(box(-1, t + g, w / 2, h)).union(box(w * .4, m - t / 2, w * .6, m + t / 2))
        return unary_union([up, lo]), w
def line(word, w, h, s, t, r, gaps, width):
    """the word set to `width` exactly: the letters' own width gives"""
    def lay(w):
        x, o = 0, []
        for i, ch in enumerate(word):
            p, a = letter(ch, w, h, s, t, r); o.append(affinity.translate(p, x, 0)); x += a + (gaps[i] if i < len(gaps) else 0)
        return o, x
    lo, hi = s * 2.1, 3.
    for _ in range(50):
        mid = (lo + hi) / 2; o, x = lay(mid)
        if x > width: hi = mid
        else: lo = mid
    return unary_union(lay(lo)[0])
WID = 1.36; h1, h2, gap = .345, .138, .056
g1 = .034; top = line('ICECOLD', .2, h1, .068, .060, .070, [g1, g1, g1 - .006, g1 - .004, g1, g1 - .012], WID); g2 = .040
low = line('STUDIO', .2, h2, .046, .0285, .040, [g2 - .006, g2 - .006, g2, g2, g2], WID)
tot = h1 + gap + h2; LOGO = unary_union([affinity.translate(top, -WID / 2, tot / 2 - h1), affinity.translate(low, -WID / 2, -tot / 2)]); LOGO = affinity.scale(LOGO, .88, .88, origin=(0, 0))

def raster(shape, k=4):
    im = Image.new('L', (W * k, H * k), 0); d = ImageDraw.Draw(im); q = lambda c: [((x * PX + W / 2) * k, (H / 2 - y * PX) * k) for x, y in c]
    for p in (shape.geoms if hasattr(shape, 'geoms') else [shape]):
        d.polygon(q(p.exterior.coords), fill=255)
        for i in p.interiors: d.polygon(q(i.coords), fill=0)
    return im
im = raster(LOGO, 2); M = np.asarray(im) > 127
sd = (ND.distance_transform_edt(M) - ND.distance_transform_edt(~M)) / (2 * PX); sd = ND.zoom(ND.uniform_filter(sd, 2)[::2, ::2], 1); sd = sd[:H, :W].astype(np.float32)   # (+ inside)

def noise(wave, seed, sx=1., sy=1.):
    """soft noise with bumps `wave` wide (in the picture's units), about -1 … 1"""
    r = np.random.default_rng(seed); n = r.standard_normal((H, W)).astype(np.float32); s = wave * PX / 2.6; a = ND.gaussian_filter(n, (s * sy, s * sx), mode='wrap'); return a / (a.std() * 2.2)
def crumbs(num, where, r0, r1, seed, squash=.62):
    """`num` lumps of snow, r0 … r1 in size, lying where the chance map is high: their height over the ground"""
    r = np.random.default_rng(seed); o = np.zeros((H, W), np.float32); p = where.ravel().astype(np.float64); p /= p.sum(); at = r.choice(W * H, num, p=p); ys, xs = at // W, at % W
    rad = r0 + (r1 - r0) * r.random(num) ** 3.2; yy, xx = np.mgrid[-26:27, -26:27]
    for x, y, a, i in zip(xs, ys, rad, range(num)):
        R = min(25, int(a * PX) + 2)
        if x < R or y < R or x >= W - R or y >= H - R: continue
        gx, gy = xx[26 - R:27 + R, 26 - R:27 + R] / PX, yy[26 - R:27 + R, 26 - R:27 + R] / PX; th = r.random() * 6.28; e = .72 + .5 * r.random(); u, v = gx * math.cos(th) + gy * math.sin(th), -gx * math.sin(th) + gy * math.cos(th)
        k = 1 - (np.abs(u / (a * e)) ** 2.4 + np.abs(v / a) ** 2.4); z = np.where(k > 0, np.sqrt(np.maximum(k, 0)), 0) * a * squash * (1 + .22 * math.sin(th * 5) * u / a); s = o[y - R:y + R + 1, x - R:x + R + 1]; np.maximum(s, z, out=s)
    return o
# ---- the snow as it fell: soft swells, wind over it, its grain
base = .0100 * noise(.95, 1) + .0034 * noise(.30, 2, 1.5, .8) + .0011 * noise(.085, 3, 1.7, .7) + .00036 * noise(.022, 4) + .00026 * noise(.009, 5)
fresh = base + crumbs(900, np.ones((H, W)), .0014, .0050, 6, .5) * .8
# ---- pressed: the edge crumbles a little, the walls stand steep, the floor is hard and nearly even, a low rim is pushed up round it, lumps lie about
D = .0500; e = sd + .0016 * noise(.020, 11) + .0011 * noise(.0085, 12); sst = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
wall = sst(-.0012, .0062, e) * .90 + .10 * sst(.004, .017, e); floor_ = -D + .0011 * noise(.05, 13) + .00030 * noise(.012, 14) + .10 * base
rim = (.0062 * np.exp(-((e + .0075) / .0085) ** 2) + .0022 * np.exp(-((e + .020) / .018) ** 2)) * (1 + .55 * noise(.045, 15)) * (e < .004)
near = np.exp(-np.maximum(0, -sd) / .020) * (sd < .002) + .030 * np.exp(-np.maximum(0, -sd) / .10) * (sd < 0) + 1e-5
foot = np.exp(-np.maximum(0, sd - .007) / .0045) * (sd > .005) + 1e-6
out_ = np.maximum(crumbs(5200, near, .0014, .0085, 16, .7), crumbs(700, np.ones((H, W)), .0014, .0050, 6, .5) * .7); in_ = crumbs(2600, foot, .0013, .0060, 17, .75)
h1_ = base * (1 - wall) + floor_ * wall + rim + out_ * (1 - sst(-.001, .004, e)) + in_ * sst(.004, .008, e)
h1_ = ND.gaussian_filter(h1_, .55)
# ---- how much sky each spot sees: against the ground round it, near and further
sky = np.ones((H, W), np.float32)
for s, k in ((2.5, .30), (6, .42), (14, .50), (30, .42)): sky *= 1 - k * np.clip((ND.gaussian_filter(h1_, s) - h1_) / (s / PX) * .9, 0, 1)
q = lambda a, lo, hi: (np.clip((a - lo) / (hi - lo), 0, 1) * 65535 + .5).astype(np.uint16)
import zlib, struct
def png16(path, a):
    h, w, c = a.shape; be = a.astype('>u2').tobytes(); row = w * c * 2; b = np.frombuffer(be, np.uint8).reshape(h, row); d = b.copy(); d[1:] = b[1:] - b[:-1]   # (filter 2: up)
    raw = b''.join((b'\x02' if y else b'\x00') + d[y].tobytes() for y in range(h)); ck = lambda t, x: struct.pack('>I', len(x)) + t + x + struct.pack('>I', zlib.crc32(t + x))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ck(b'IHDR', struct.pack('>IIBBBBB', w, h, 16, 2, 0, 0, 0)) + ck(b'IDAT', zlib.compress(raw, 9)) + ck(b'IEND', b''))
A = np.stack([q(h1_, LOW, HIGH), q(fresh, LOW, HIGH), q(sky, 0, 1)], 2); A[..., 2] &= 0xff00; A[..., :2] &= 0xfff0; png16(sys.argv[1], A)
if len(sys.argv) > 2:   # (for a look: the lettering alone, and the raw floats)
    raster(LOGO, 1).save(sys.argv[2] + '/logo.png'); np.stack([h1_, fresh, sky], 2).astype(np.float32).tofile(sys.argv[2] + '/h.f32')
print('range', float(h1_.min()), float(h1_.max()))

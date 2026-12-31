#!/usr/bin/env python3
# The way to a race: from the station's exit past the race office (on the level forecourt, right in front of whoever comes
# out) through a portal and along a trodden, flagged path to the back door of the start hall. Laid over the game's own
# ground so that nobody has to climb more than a snowcat would, clear of the rails, the furniture and the course.
#
#   python3 ways.py <folder with the ground round every start> [show.png]   adds "ways" and "offices" to native/data/races.json
#
# The ground files come from the game itself:  SKI_LEGACY_HRECT="<folder>/<id>_s.f32,<x0>,<z0>,1,521,521;..." ski_legacy --verify-heights
# with x0, z0 = the start's rounded down less 260 (float32: height, metres outside the lane, how dense the wood is).
# Needs numpy and zstandard.
import heapq, json, math, os, sys
import numpy as np, zstandard
from scipy.spatial import cKDTree
HERE = os.path.dirname(os.path.abspath(__file__)); DATA = os.path.join(HERE, '../../data')
rd = lambda f: zstandard.ZstdDecompressor().stream_reader(open(os.path.join(DATA, f), 'rb')).read()
G = sys.argv[1]
play = json.loads(rd('play.json.zst'))['play']; tr = json.loads(rd('transport.json.zst')); R = json.loads(rd('races.json.zst')); TB = rd('transport.bin.zst')
PB = rd('play.bin.zst') if os.path.exists(os.path.join(DATA, 'play.bin.zst')) else open(os.path.join(DATA, 'play.bin'), 'rb').read()
LEADS = json.load(open(os.path.join(HERE, 'leads.json')))
E = tr['net']['express']; arr = lambda q: np.frombuffer(TB, '<f4', q['n'], q['off']).astype(float)
LX, LZ = arr(E['X']), arr(E['Z'])
courses = {c['id']: c for c in play['courses']}
# the three expert races have no station of their own: they are run from the race office of the nearest one
HOST = {'devilsridge': 'eaglepeak', 'wolfgorge': 'icecanyon', 'skyfang': 'floodlight'}

def smooth(y, n):
    k = np.ones(n) / n
    return np.convolve(np.pad(y, n // 2, mode='edge'), k, mode='valid')[:len(y)]

def lay(st):
    c = courses[st['course']]; S = c['start']; O = LEADS[c['id']]['old'] if c['id'] in LEADS else (S['x'], S['z']); x0, z0 = math.floor(O[0]) - 260, math.floor(O[1]) - 260   # (the ground files lie round the web game's starts)
    a = np.fromfile(os.path.join(G, c['id'] + '_s.f32'), np.float32).reshape(521, 521, 3).astype(float)
    H, D, F = a[..., 0], a[..., 1], a[..., 2]
    if c['id'] in LEADS:   # (the lane as it runs now: leads.py)
        q = c['line']; X_, Z_ = [np.frombuffer(PB, '<f4', q[k]['n'], q[k]['off']).astype(float)[2:260] for k in 'XZ']
        j_, i_ = np.mgrid[0:521, 0:521]; D = cKDTree(np.c_[X_, Z_]).query(np.c_[i_.ravel() + x0, j_.ravel() + z0])[0].reshape(521, 521) - 9.0
    def h(x, z):
        fx, fz = np.clip(x - x0, 0, 519.999), np.clip(z - z0, 0, 519.999); i, j = int(fx), int(fz); u, v = fx - i, fz - j
        return (H[j, i] * (1 - u) + H[j, i + 1] * u) * (1 - v) + (H[j + 1, i] * (1 - u) + H[j + 1, i + 1] * u) * v
    gx, gz = np.gradient(H, axis=1), np.gradient(H, axis=0); slope = np.hypot(gx, gz)
    zz, xx = np.mgrid[0:521, 0:521]; xx = xx + x0; zz = zz + z0
    # how close anything solid is
    near = np.full(H.shape, 99.0); solid = []
    for q in tr['colliders']:
        if abs(q['x'] - S['x']) > 262 or abs(q['z'] - S['z']) > 262: continue
        solid.append(q); r = 7 + max(q.get('r') or 0, q.get('hw') or 0, q.get('hd') or 0)
        i0, i1, j0, j1 = [int(np.clip(v, 0, 521)) for v in (q['x'] - r - x0, q['x'] + r - x0 + 1, q['z'] - r - z0, q['z'] + r - z0 + 1)]
        X, Z = xx[j0:j1, i0:i1] - q['x'], zz[j0:j1, i0:i1] - q['z']
        if q.get('hw') is None: d = np.hypot(X, Z) - q['r']
        else:
            ca, sa = math.cos(q.get('rot', 0)), math.sin(q.get('rot', 0)); u, w = X * ca + Z * sa, -X * sa + Z * ca
            d = np.hypot(np.maximum(np.abs(u) - q['hw'], 0), np.maximum(np.abs(w) - q['hd'], 0))
        near[j0:j1, i0:i1] = np.minimum(near[j0:j1, i0:i1], d)
    rail = np.full(H.shape, 99.0)
    for x, z in zip(LX, LZ):
        if abs(x - S['x']) < 262 and abs(z - S['z']) < 262:
            i0, i1, j0, j1 = [int(np.clip(v, 0, 521)) for v in (x - 14 - x0, x + 14 - x0, z - 14 - z0, z + 14 - z0)]
            rail[j0:j1, i0:i1] = np.minimum(rail[j0:j1, i0:i1], np.hypot(xx[j0:j1, i0:i1] - x, zz[j0:j1, i0:i1] - z))
    ex, ez, ey = st['exit']; f = (math.sin(ey), math.cos(ey)); r = (-math.cos(ey), math.sin(ey))
    at = lambda b, s: (ex + f[0] * b + r[0] * s, ez + f[1] * b + r[1] * s)
    cell = lambda x, z: (int(np.clip(round(z - z0), 0, 520)), int(np.clip(round(x - x0), 0, 520)))
    # ---- the hall's back door
    hh = S['heading']; hf = (math.sin(hh), math.cos(hh)); hr = (-math.cos(hh), math.sin(hh)); hall = lambda u, v: (S['x'] + hf[0] * v + hr[0] * u, S['z'] + hf[1] * v + hr[1] * u)
    to = hall(0, -24)
    side = 1 if (to[0] - ex) * r[0] + (to[1] - ez) * r[1] >= 0 else -1
    # ---- the office: across the forecourt, a little to the side the way does not go to, looking at whoever comes out
    best = None
    for b in np.arange(9, 18.1, 0.5):
        for s in np.arange(3.5, 10.1, 0.5):
            for sg in (-side, side):
                x, z = at(b, s * sg); n = (ex + f[0] * 2.5 - x, ez + f[1] * 2.5 - z); l = math.hypot(*n); yaw = math.atan2(n[0], n[1])
                ca, sa = math.cos(yaw), math.sin(yaw)   # (model x across, z = its front: x' = x ca + z sa)
                pts = [(x + u * ca + w * sa, z - u * sa + w * ca) for u in np.arange(-2.6, 6.6, 0.8) for w in (-3.4, -2, -0.6, 0.6, 1.8)]
                hs = [h(*p) for p in pts]; cl = min(near[cell(*p)] for p in pts); rl = min(rail[cell(*p)] for p in pts)
                if cl < 0.9 or rl < 8 or max(hs) - min(hs) > 0.5: continue
                cost = abs(b - 11.5) * 0.5 + abs(s - 5) * 0.6 + (0 if sg == -side else 1.5) + (max(hs) - min(hs)) * 6 + max(0, 2 - cl)
                if best is None or cost < best[0]: best = (cost, x, z, yaw)
    assert best, 'no place for the office at ' + st['name']
    _, ox, oz, oyaw = best
    # ---- the way: the cheapest path over the ground
    block = (near < 1.7) | (rail < 7) | (D < 2.5)
    ca, sa = math.cos(oyaw), math.sin(oyaw); u, w = (xx - ox) * ca - (zz - oz) * sa, (xx - ox) * sa + (zz - oz) * ca
    block |= (u > -4.2) & (u < 8.2) & (w > -5) & (w < 3.4)
    hu, hv = (xx - S['x']) * hr[0] + (zz - S['z']) * hr[1], (xx - S['x']) * hf[0] + (zz - S['z']) * hf[1]
    block |= (np.abs(hu) < 13) & (hv > -23.5) & (hv < 6)
    cost = 1 + 55 * np.maximum(0, slope - 0.09) ** 1.5 + 0.35 * F + 1.6 * np.maximum(0, 3.5 - near)
    a0, b0 = cell(*at(3, 0)), cell(*to); block[a0] = block[b0] = False
    dist = {a0: 0.0}; prev = {}; heap = [(0.0, a0)]
    N8 = [(-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (-1, 1), (1, -1), (1, 1), (2, 1), (1, 2), (-2, 1), (-1, 2), (2, -1), (1, -2), (-2, -1), (-1, -2)]
    while heap:
        q, k = heapq.heappop(heap)
        if k == b0: break
        if q > dist[k] + 1e-9: continue
        for dj, di in N8:
            m = (k[0] + dj, k[1] + di)
            if not (0 <= m[0] < 521 and 0 <= m[1] < 521) or block[m]: continue
            l = math.hypot(dj, di); g = abs(H[m] - H[k]) / l
            e = q + l * ((cost[k] + cost[m]) / 2 + 30 * max(0, g - 0.12) ** 1.3)
            if e < dist.get(m, 1e18): dist[m] = e; prev[m] = k; heapq.heappush(heap, (e + 0, m))
    path = [b0]
    while path[-1] != a0: path.append(prev[path[-1]])
    P = np.array([(i + x0, j + z0) for j, i in path[::-1]], float)
    P[0] = at(3, 0); P[-1] = to; P = np.vstack([P, [hall(0, -17)], [hall(0, -11)]])
    def step(P, d):
        s = np.r_[0, np.cumsum(np.hypot(*np.diff(P, axis=0).T))]; n = max(2, int(round(s[-1] / d)) + 1); t = np.linspace(0, s[-1], n)
        return np.c_[np.interp(t, s, P[:, 0]), np.interp(t, s, P[:, 1])]
    P = step(P, 1.0); a, b = P[0].copy(), P[-1].copy()
    for _ in range(40):   # (no corners)
        Q = P.copy(); Q[1:-1] = (P[:-2] + 2 * P[1:-1] + P[2:]) / 4; Q[:3] = P[:3]; Q[-8:] = P[-8:]
        P = Q
    P = step(P, 2.0); y = np.array([h(*p) for p in P]); y0 = y.copy()
    y = smooth(y, 9); y[0] = y0[0]; y[-6:] = y0[-6:]
    g = 0.19 * 2.0
    for _ in range(60):   # (never steeper than 19 %: cut where it is higher, filled where it is lower)
        for k in range(1, len(y)): y[k] = min(max(y[k], y[k - 1] - g), y[k - 1] + g) if k < len(y) - 6 else y[k]
        for k in range(len(y) - 2, 0, -1): y[k] = min(max(y[k], y[k + 1] - g), y[k + 1] + g)
    L = (len(P) - 1) * 2.0
    print('%-11s way %3.0f m, %+.1f m, steepest %.0f %%, cut/fill %.1f/%.1f m | office (%.1f, %.1f) %.1f m from the door' % (c['id'], L, y[-1] - y[0], 100 * np.abs(np.diff(y)).max() / 2, (y0 - y).max(), (y - y0).max(), ox, oz, math.hypot(ox - ex, oz - ez)))
    return dict(way=[[round(float(p[0]), 2), round(float(p[1]), 2), round(float(q), 2)] for p, q in zip(P, y)], office=[round(ox, 2), round(oz, 2), round(oyaw, 4), round(h(ox, oz), 2)]), (H, D, F, x0, z0, solid, ex, ez)

R['ways'] = {}; pics = []
for st in E['stations']:
    if st.get('course'):
        R['ways'][st['course']], q = lay(st); pics.append((st['course'], q))
R['host'] = HOST
# the lanes from the starts beside the platforms into the old lines: their ground (RaceCourses::layGround)
R['leads'] = {k: [[round(v, 2) for v in p] for p in q['pts']] for k, q in LEADS.items()}
PB = rd('play.bin.zst')
# (and their half width in dm, as the lane's own is there, but no wider than the ground laid for them: World::load marks them groomed)
def leadw(id):
    L = courses[id]['line']; X, Z = (np.frombuffer(PB, '<f4', L[q]['n'], L[q]['off']) for q in 'XZ'); w = R[id]['w']; return [min(100, int(w[int(np.argmin(np.hypot(X - p[0], Z - p[2])))]) + 4) for p in R['leads'][id]]
R['leadw'] = {k: leadw(k) for k in R['leads']}
# where every course starts and ends (the ground there is made level before the play pack is read)
R['places'] = {c['id']: [[round(float(c[k][q]), 4) for q in ('x', 'y', 'z', 'heading')] for k in ('start', 'finish')] for c in play['courses'] + play['busRaces']}
from zstandard import ZstdCompressor, ZstdCompressionParameters
raw = json.dumps(R, separators=(',', ':')).encode()
z = ZstdCompressor(compression_params=ZstdCompressionParameters.from_level(19, window_log=20, write_content_size=True, write_checksum=True)).compress(raw); [open(os.path.join(p, 'races.json.zst'), 'wb').write(z) for p in (HERE, DATA)]
if len(sys.argv) > 2:
    from PIL import Image, ImageDraw
    W = Image.new('RGB', (4 * 600, 2 * 600), 'white')
    for n, (k, (H, D, F, x0, z0, solid, ex, ez)) in enumerate(pics):
        S = courses[k]['start']; cx, cz = (ex + S['x']) / 2, (ez + S['z']) / 2; i, j = int(cx - x0) - 120, int(cz - z0) - 120; i, j = max(0, min(280, i)), max(0, min(280, j))
        h, f, d = H[j:j + 240, i:i + 240], F[j:j + 240, i:i + 240], D[j:j + 240, i:i + 240]
        sh = np.clip(0.75 - 0.6 * np.gradient(h, axis=1) + 0.5 * np.gradient(h, axis=0), 0.15, 1); col = np.stack([sh * 235, sh * 240, sh * 250], -1)
        col[(f > .45) & (d > 1)] *= [.5, .65, .5]; col[d < 0] *= [1, .9, .75]; col[np.floor(h) != np.floor(np.roll(h, 1, 0))] *= .8
        im = Image.fromarray(col.clip(0, 255).astype(np.uint8)).resize((600, 600)); g = ImageDraw.Draw(im); q = lambda x, z: ((x - x0 - i) * 2.5, (z - z0 - j) * 2.5)
        w = R['ways'][k]; g.line([q(p[0], p[1]) for p in w['way']], fill=(230, 60, 20), width=4)
        x, z = q(*w['office'][:2]); g.rectangle([x - 6, z - 6, x + 6, z + 6], fill=(20, 60, 220)); x, z = q(ex, ez); g.ellipse([x - 5, z - 5, x + 5, z + 5], fill=(255, 150, 0)); x, z = q(S['x'], S['z']); g.ellipse([x - 5, z - 5, x + 5, z + 5], fill=(160, 0, 200))
        for c in solid: x, z = q(c['x'], c['z']); g.ellipse([x - 2, z - 2, x + 2, z + 2], outline=(20, 20, 120))
        g.text((5, 5), k, fill='black'); W.paste(im, ((n % 4) * 600, (n // 4) * 600))
    W.save(sys.argv[2])

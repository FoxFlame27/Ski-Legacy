#!/usr/bin/env python3
# Where the races start: right beside the platform of their train station (Dec 30 2026, the user: "make sure the races next to
# train stops are always very nearby"). The courses' old starts lay 95 to 195 m off, up on a knoll. Every course gets a lead-in:
# the start hall beside the forecourt and from there a lane that swings into the old line further down.
#
#   python3 leads.py <folder with the ground round every start (see ways.py)> <out.json> [course ids]
#
# out: {id: {start: [x, y, z, heading], join: metres down the old line, pts: [[x, y, z], ... every 2 m]}}
import json, math, os, sys
import numpy as np, zstandard
HERE = os.path.dirname(os.path.abspath(__file__)); D = os.path.join(HERE, '../../data/')
rd = lambda f: zstandard.ZstdDecompressor().stream_reader(open(D + f, 'rb')).read()
G, OUT = sys.argv[1:3]
P = json.loads(rd('play.json.zst'))['play']; B = rd('play.bin.zst') if os.path.exists(D + 'play.bin.zst') else open(D + 'play.bin', 'rb').read()
T = json.loads(rd('transport.json.zst')); TB = rd('transport.bin.zst'); E = T['net']['express']
arr = lambda q: np.frombuffer(TB, '<f4', q['n'], q['off']).astype(float)
LX, LZ, LY = arr(E['X']), arr(E['Z']), arr(E['Y'])
STATIONS = {s['course']: s for s in E['stations'] if s.get('course')}
HALF = 9.0   # (the lane's half width that must be free)
def smooth(y, n): k = np.hanning(2 * n + 3)[1:-1]; k /= k.sum(); return np.convolve(np.pad(y, n, 'edge'), k, 'valid')

def solve(c, st, seed=1):
    S = c['start']; x0, z0 = math.floor(S['x']) - 260, math.floor(S['z']) - 260
    a = np.fromfile(os.path.join(G, c['id'] + '_s.f32'), np.float32).reshape(521, 521, 3).astype(float); H = a[..., 0]
    def h(x, z):
        fx, fz = np.clip(x - x0, 0, 519.99), np.clip(z - z0, 0, 519.99); i, j = fx.astype(int), fz.astype(int); u, v = fx - i, fz - j
        return (H[j, i] * (1 - u) + H[j, i + 1] * u) * (1 - v) + (H[j + 1, i] * (1 - u) + H[j + 1, i + 1] * u) * v
    zz, xx = np.mgrid[0:521, 0:521]; xx = xx + x0; zz = zz + z0
    # how far everything solid is, and the open track (not where it runs in a tunnel)
    near = np.full(H.shape, 99.0); rail = np.full(H.shape, 99.0)
    def stamp(A, x, z, r, f):
        i0, i1, j0, j1 = [int(np.clip(v, 0, 521)) for v in (x - r - x0, x + r - x0 + 1, z - r - z0, z + r - z0 + 1)]
        if i1 > i0 and j1 > j0: A[j0:j1, i0:i1] = np.minimum(A[j0:j1, i0:i1], f(xx[j0:j1, i0:i1] - x, zz[j0:j1, i0:i1] - z))
    for q in T['colliders']:
        if abs(q['x'] - S['x']) > 290 or abs(q['z'] - S['z']) > 290: continue
        if q.get('hw') is None: stamp(near, q['x'], q['z'], 30 + q['r'], lambda X, Z: np.hypot(X, Z) - q['r'])
        else:
            ca, sa = math.cos(q.get('rot', 0)), math.sin(q.get('rot', 0))
            stamp(near, q['x'], q['z'], 30 + max(q['hw'], q['hd']), lambda X, Z: np.hypot(np.maximum(np.abs(X * ca + Z * sa) - q['hw'], 0), np.maximum(np.abs(-X * sa + Z * ca) - q['hd'], 0)))
    roof = np.full(H.shape, 99.0)   # (over a tunnel: how much ground there is above the tube's top)
    for x, y, z in zip(LX, LY, LZ):
        if abs(x - S['x']) < 262 and abs(z - S['z']) < 262:
            g = float(h(np.array([x]), np.array([z]))[0])
            if g - y < 9.5: stamp(rail, x, z, 40, np.hypot)
            else: stamp(roof, x, z, 9, lambda X, Z: np.where(np.hypot(X, Z) < 9, g - y - 8, 99))
    at = lambda A, x, z: A[np.clip(np.round(z - z0).astype(int), 0, 520), np.clip(np.round(x - x0).astype(int), 0, 520)]
    L = c['line']; g_ = lambda k: np.frombuffer(B, '<f4', L[k]['n'], L[k]['off']).astype(float); X, Y, Z = g_('X')[:400], g_('Y')[:400], g_('Z')[:400]
    ex, ez, ey = st['exit']; fw = np.array([math.sin(ey), math.cos(ey)]); rt = np.array([-math.cos(ey), math.sin(ey)])
    ready = [f for f in c['features'] if f['s0'] < 700]; lim = min([f['s0'] - 45 for f in ready] + [560])
    rng = np.random.RandomState(seed); best = None; t = np.linspace(0, 1, 121)[:, None]
    def cost(p, full=False):
        b, s, hd, sj, k0, k1 = p
        j = int(np.clip(sj, 60, lim) / 2)
        A = np.array([ex, ez]) + fw * b + rt * s; q = np.array([X[j], Z[j]]); d1 = np.array([X[j + 1] - X[j - 1], Z[j + 1] - Z[j - 1]]); d1 /= np.hypot(*d1)
        d0 = np.array([math.sin(hd), math.cos(hd)]); D_ = np.hypot(*(q - A)); 
        if D_ < 40: return 1e9
        # (straight out of the gate for 14 m, then a smooth bend into the old line)
        A1 = A + d0 * 14; p1, p2 = A1 + d0 * D_ * k0, q - d1 * D_ * k1
        C = (1 - t) ** 3 * A1 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t * t * p2 + t ** 3 * q
        C = np.vstack([A, C]); l = np.r_[0, np.cumsum(np.hypot(*np.diff(C, axis=0).T))]; n = int(round(l[-1] / 2)); u = np.linspace(0, l[-1], n + 1)
        x, z = np.interp(u, l, C[:, 0]), np.interp(u, l, C[:, 1]); Ln = l[-1]
        if x.min() < x0 + 14 or x.max() > x0 + 506 or z.min() < z0 + 14 or z.max() > z0 + 506: return 1e9
        dx, dz = np.gradient(x), np.gradient(z); hh = np.unwrap(np.arctan2(dx, dz)); K = np.abs(smooth(np.gradient(hh) / 2, 3)); 
        gr = h(x, z); y0 = float(h(np.array([A[0]]), np.array([A[1]]))[0])
        # its height: as the ground is, but always down: from the platform's level to the old line, never flatter than 6 %, never steeper than 34 %
        y1, m1 = Y[j], (Y[j - 3] - Y[j + 3]) / 12
        yy = smooth(gr, 12); yy[0] = y0; yy[:6] = y0 - np.arange(6) * 2 * .03; yy[-1] = y1
        lo, hi = .06 * 2, .34 * 2
        tot = y0 - y1
        if tot < Ln * .075 or tot > Ln * .30: return 1e6 + abs(tot - Ln * .15)
        for _ in range(3):
            g = np.clip(-np.diff(yy), lo, hi); g[:5] = .03 * 2; g[-4:] = np.clip(m1, .05, .34) * 2
            g[5:-4] = np.clip(g[5:-4] + (tot - g.sum()) / (len(g) - 9), lo, hi); g = np.r_[g[:5], smooth(g, 6)[5:-4], g[-4:]]
            yy = y0 - np.r_[0, np.cumsum(g)]
        miss = abs(yy[-1] - y1)
        # (side room: the hall's pad 24 m back and 13 m to both sides, the lane 9 m)
        px, pz = -dz / 2, dx / 2; side = [(x + px * o, z + pz * o) for o in (-HALF, 0, HALF)]
        nr = np.min([at(near, *q_) for q_ in side], 0); rl = np.min([at(rail, *q_) for q_ in side], 0); rf = np.min([at(roof, *q_) for q_ in side], 0) - np.maximum(0, gr - yy)
        r0 = np.array([-d0[1], d0[0]]); pad = np.array([A + d0 * v + r0 * w for v in np.arange(-24, 5, 4) for w in np.arange(-12, 12.1, 4)]); pn, pr = at(near, pad[:, 0], pad[:, 1]), at(rail, pad[:, 0], pad[:, 1]); ph = h(pad[:, 0], pad[:, 1])
        # (the forecourt before the exit stays free: nobody walks out of the station into the back of the hall)
        ct = np.array([ex, ez]) + fw * 6; v = pad - ct; ahead = np.hypot(v[:, 0], v[:, 1]).min()
        back = A - d0 * 24; walk = math.hypot(back[0] - ex, back[1] - ez)
        bad = 40 * (np.maximum(0, 1.5 - nr)).sum() + 40 * np.maximum(0, 1.2 - pn).sum() + 30 * np.maximum(0, 4 - rl).sum() + 30 * np.maximum(0, 6 - pr).sum() + 60 * np.maximum(0, 1.5 - rf).sum() + 25 * max(0, 9 - ahead) ** 2
        cut = np.abs(np.mean([h(*q_) for q_ in side], 0) - yy); cr = np.ptp([h(*q_) for q_ in side], 0)
        e = bad + 60 * miss ** 2 + 2.2 * np.maximum(0, walk - 16) + 9 * np.ptp(ph) + 3000 * np.maximum(0, K - 1 / 62.).sum() + 1.2 * (cut ** 1.6).mean() * 6 + 1.5 * cr.mean() + 6 * cut.max() + .05 * Ln
        if full: return e, dict(x=x, z=z, y=yy, j=j, walk=walk, cut=cut, bad=bad, K=K, L=Ln, near=nr.min(), rail=rl.min(), pad=np.ptp(ph), grade=(g / 2), hd=hd, miss=miss, y0=y0)
        return e
    # a wide search, then every good one made better
    pop = []
    for _ in range(9000):
        p = [rng.uniform(-10, 60), rng.uniform(-75, 75), rng.uniform(-math.pi, math.pi), rng.uniform(60, lim), rng.uniform(.15, .6), rng.uniform(.15, .6)]; pop.append((cost(p), p))
    pop.sort(key=lambda q: q[0]); pop = pop[:24]
    for i, (e, p) in enumerate(pop):
        s = np.array([12, 12, .5, 40, .1, .1])
        for k in range(700):
            q = list(np.array(p) + rng.randn(6) * s * rng.choice([1, .3, .08])); q[4] = np.clip(q[4], .1, .7); q[5] = np.clip(q[5], .1, .7); q[3] = np.clip(q[3], 60, lim); f = cost(q)
            if f < e: e, p = f, q
        pop[i] = (e, p)
    pop.sort(key=lambda q: q[0]); return cost(pop[0][1], True)

if __name__ == '__main__':
    from concurrent.futures import ProcessPoolExecutor
    ids = sys.argv[3:] or list(STATIONS); C = {c['id']: c for c in P['courses']}; res = {}
    with ProcessPoolExecutor(2) as ex_:
        for id, (e, r) in zip(ids, ex_.map(solve, [C[i] for i in ids], [STATIONS[i] for i in ids])):
            print('%-11s cost %6.0f  hall %3.0f m from the exit | lead-in %3.0f m into the old line at %3.0f m | falls %.0f m, %.0f..%.0f %% | tightest bend %.0f m | cut/fill %.1f m, on average %.1f | free %.1f m, rails %.1f m, pad %.1f m, bad %.0f, miss %.1f'
                  % (id, e, r['walk'], r['L'], r['j'] * 2, r['y0'] - r['y'][-1], 100 * r['grade'].min(), 100 * r['grade'].max(), 1 / max(1e-4, r['K'].max()), r['cut'].max(), r['cut'].mean(), r['near'], r['rail'], r['pad'], r['bad'], r['miss']), flush=True)
            res[id] = dict(old=[C[id]['start']['x'], C[id]['start']['z']], start=[float(r['x'][0]), float(r['y0']), float(r['z'][0]), float(math.atan2(math.sin(r['hd']), math.cos(r['hd'])))], join=r['j'] * 2, pts=[[round(float(v), 3) for v in q] for q in zip(r['x'], r['y'], r['z'])])
    json.dump(res, open(OUT, 'w'))

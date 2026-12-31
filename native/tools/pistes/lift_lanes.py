#!/usr/bin/env python3
# The groomed lanes between the lifts and the runs (Dec 30 2026, the user: "the pistes are kinda far away of the ski lift").
# The runs began 35 to 75 m from the lifts, somewhere on the wide white field round the station. Here every top gets a lane
# from its exit into every run that starts there, every bottom one from the runs' ends to the queue: smooth, clear of
# the station, its queue, the towers and the huts.
#   python3 lift_lanes.py <ground tool> <its folder> <work folder> <out.inc>
import json, math, os, subprocess, sys
import numpy as np, zstandard
HERE = os.path.dirname(os.path.abspath(__file__)); D = os.path.join(HERE, '../../data/')
rd = lambda f: json.loads(zstandard.ZstdDecompressor().stream_reader(open(D + f, 'rb')).read())
TOOL, RUN, TMP, OUT = sys.argv[1:5]
R, W, T = rd('resort.json.zst'), rd('world.json.zst'), rd('transport.json.zst')
RUNS = [dict(name=p['name'], diff=p['diff'], number=p['number'], pts=np.array([q[:2] for q in p['pts']], float)) for p in W['layout']['pistes']]
SEG = [c for c in W['corridors'] if c[5] == 0]; NARROW = [c for c in SEG if not (c[4] > 24 and math.hypot(c[2] - c[0], c[3] - c[1]) < 3)]
def segd(x, z, a):
    ex, ez = a[2] - a[0], a[3] - a[1]; l = ex * ex + ez * ez; t = max(0, min(1, ((x - a[0]) * ex + (z - a[1]) * ez) / l)) if l else 0
    return math.hypot(a[0] + ex * t - x, a[1] + ez * t - z)
def width(x, z): w = [c[4] for c in NARROW if segd(x, z, c) < 1.5]; return min(max(w), 14) if w else 10.
def along(P, s):
    l = np.r_[0, np.cumsum(np.hypot(*np.diff(P, axis=0).T))]; s = min(max(s, 0), l[-1]); return np.array([np.interp(s, l, P[:, 0]), np.interp(s, l, P[:, 1])])
def length(P): return float(np.hypot(*np.diff(P, axis=0).T).sum())
def tangent(P, s): a, b = along(P, s - 6), along(P, s + 6); return (b - a) / np.hypot(*(b - a))
def nearest(P, q):
    L = length(P); s = np.arange(0, L, 2.); A = np.array([along(P, v) for v in s]); d = np.hypot(*(A - q).T); return s[d.argmin()], d.min()
PARK = None
for c in SEG:   # (the snow park's own lane: the only one 17 m to each side that starts by the Park Lift)
    if abs(c[4] - 17) < .01 and math.hypot(c[0] + 265, c[1] - 316) < 12: PARK = c
if PARK:
    P = [PARK[:2]]; cur = PARK
    while cur: P.append(cur[2:4]); cur = next((c for c in SEG if abs(c[4] - 17) < .01 and math.hypot(c[0] - P[-1][0], c[1] - P[-1][1]) < .05), None)
    RUNS.append(dict(name='Legacy Park', diff=1, number=0, pts=np.array(P, float)))
# (never up a hill to a lift: these two runs end at another lift's bottom anyway)
SKIP = {('Adlerblick Chair', False, 'Steinbock'), ('Adlerblick Chair', False, 'Almrausch')}
# (from one lift's top straight to the next lift's queue)
LINKS = [('Legacy Gondola', 'Legacy Peak Gondola')]
def mouth(l):
    c, s, o = math.cos(l['yaw']), math.sin(l['yaw']), l['bottom']; fr = lambda x, z: np.array([o[0] + x * c + z * s, o[2] - x * s + z * c])
    return (fr(-5.2, -21.5), fr(-5.2, -20.5)) if l['type'] == 'gondola' else (fr(-6.8, 26.5), fr(-6.8, 25.5))
jobs = []
for i, l in enumerate(R['lifts']):
    gond = l['type'] == 'gondola'
    for top in (True, False):
        o = l['top'] if top else l['bottom']; yaw = l['yaw'] + (math.pi if top else 0); c, s = math.cos(yaw), math.sin(yaw)
        fr = lambda x, z, o=o, c=c, s=s: np.array([o[0] + x * c + z * s, o[2] - x * s + z * c])
        if not top and math.hypot(o[0], o[2]) < 190: continue   # (in the village: streets, the railway)
        if top: e = l['exitUp']; A = np.array([e['x'], e['z']]); d = np.array([math.sin(e['heading']), math.cos(e['heading'])])
        elif gond: A = fr(-5.2, -21.5); d = fr(-5.2, -20.5) - A
        else: A = fr(-6.8, 26.5); d = fr(-6.8, 25.5) - A
        got = []
        for r in RUNS:
            q = r['pts'][0 if top else -1]; near = math.hypot(q[0] - o[0], q[1] - o[2])
            if near < 90: got.append((near, r, 0. if top else length(r['pts'])))
        if not any(n < 60 for n, _, _ in got):   # (no run of its own: into the nearest one going past)
            for r in RUNS:
                sn, dn = nearest(r['pts'], np.array([o[0], o[2]])); L = length(r['pts'])
                if dn < 125 and not any(g[1] is r for g in got):
                    sj = min(L, sn + max(45, dn * .9)) if top else max(0, sn - max(45, dn * .9))
                    if (top and sn < L - 80) or (not top and sn > 80): got.append((dn, r, sj))
        if top:
            for a, b in LINKS:
                if a == l['name']:
                    m, m1 = mouth(next(q for q in R['lifts'] if q['name'] == b)); got.append((0, dict(name=b, diff=4, number=0, pts=np.array([m - (m1 - m) * 30, m])), 30.))
        got = [g for g in got if (l['name'], top, g[1]['name']) not in SKIP]
        for n, r, sj in got: jobs.append(dict(lift=i, name=l['name'], top=top, gond=gond, o=(o[0], o[2]), fr=(c, s), A=A, d=d, run=r, sj=sj, near=n))
grounds = {}
for j in jobs: grounds.setdefault((j['lift'], j['top']), j['o'])
args = [f"{TMP}/{i}{'t' if t else 'b'}.f32,{math.floor(o[0]) - 160},{math.floor(o[1]) - 160},1,321,321" for (i, t), o in grounds.items()]
missing = [a for a in args if not os.path.exists(a.split(',')[0])]
if missing: subprocess.run([TOOL, *missing], cwd=RUN, check=True, stdout=subprocess.DEVNULL)
def solve(j):
    ox, oz = j['o']; x0, z0 = math.floor(ox) - 160, math.floor(oz) - 160
    H = np.fromfile(f"{TMP}/{j['lift']}{'t' if j['top'] else 'b'}.f32", np.float32).reshape(321, 321, 3)[..., 0].astype(float)
    zz, xx = np.mgrid[0:321, 0:321]; xx = xx + x0; zz = zz + z0; near = np.full(H.shape, 60.)
    def box(cx, cz, hw, hd, rot):
        ca, sa = math.cos(rot), math.sin(rot); X, Z = xx - cx, zz - cz
        np.minimum(near, np.hypot(np.maximum(np.abs(X * ca + Z * sa) - hw, 0), np.maximum(np.abs(-X * sa + Z * ca) - hd, 0)), out=near)
    for q in R['colliders'] + T['colliders']:
        if abs(q['x'] - ox) > 175 or abs(q['z'] - oz) > 175 or math.hypot(q['x'] - ox, q['z'] - oz) < 13: continue
        if q.get('hw') is None: np.minimum(near, np.maximum(0, np.hypot(xx - q['x'], zz - q['z']) - q['r']), out=near)
        else: box(q['x'], q['z'], q['hw'], q['hd'], q.get('rot', 0))
    # (every lift's own station, with the queue at a chairlift's bottom, and its towers)
    for l in R['lifts']:
        for top in (True, False):
            o = l['top'] if top else l['bottom']
            if math.hypot(o[0] - ox, o[2] - oz) > 200: continue
            yaw = l['yaw'] + (math.pi if top else 0); c, s = math.cos(yaw), math.sin(yaw); X, Z = xx - o[0], zz - o[2]; a, b = X * c - Z * s, X * s + Z * c
            r = (-8.6, 8.6, -16, 7) if l['type'] == 'gondola' else ((-4.5, 4.5, -5.5, 9.5) if top else (-10, 5, -5.5, 23.5))
            np.minimum(near, np.hypot(np.maximum.reduce([r[0] - a, a - r[1], 0 * a]), np.maximum.reduce([r[2] - b, b - r[3], 0 * b])), out=near)
        for t in l['towers']:
            if math.hypot(t[0] - ox, t[1] - oz) < 170: np.minimum(near, np.maximum(0, np.hypot(xx - t[0], zz - t[1]) - .9), out=near)
    at = lambda A, x, z: A[np.clip(np.round(z - z0).astype(int), 0, 320), np.clip(np.round(x - x0).astype(int), 0, 320)]
    r = j['run']; w0 = 4.6 if j['top'] else 4.2; A, d = j['A'], j['d']; Lr = length(r['pts'])
    # (where it meets the run: up to 70 m down it, or as far before its end)
    ss = np.clip(j['sj'] + (np.arange(0, 71, 2.) if j['top'] else -np.arange(0, 71, 2.)), 0, Lr)
    meet = [(along(r['pts'], v), tangent(r['pts'], v)) for v in ss]; w1 = min(np.median([width(*q[0]) for q in meet]), 12.)
    rng = np.random.RandomState(7); t = np.linspace(0, 1, 81)[:, None]; dist = np.hypot(*(meet[0][0] - A))
    def curve(p):
        a0, a1, mx, mz, k0, k1, km, hm, m = p   # (two bends that meet in the middle, going the same way there)
        Q, tq = meet[int(round(np.clip(m, 0, 70) / 2))]; P0, D0, P3, D3 = (A, d, Q, tq) if j['top'] else (Q, tq, A, d)
        rot = lambda v, a: np.array([v[0] * math.cos(a) - v[1] * math.sin(a), v[0] * math.sin(a) + v[1] * math.cos(a)])
        M = (P0 + P3) / 2 + np.array([mx, mz]); dm = np.array([math.sin(hm), math.cos(hm)]); da, db = np.hypot(*(M - P0)), np.hypot(*(P3 - M))
        d0, d3 = rot(D0, a0 if j['top'] else 0), rot(D3, 0 if j['top'] else a1)
        B = lambda a, b, c_, e: (1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c_ + t ** 3 * e
        return np.vstack([B(P0, P0 + d0 * da * k0, M - dm * da * km, M), B(M, M + dm * db * km, P3 - d3 * db * k1, P3)[1:]])
    def cost(p, full=False):
        C = curve(p); l = np.r_[0, np.cumsum(np.hypot(*np.diff(C, axis=0).T))]; L = l[-1]; n = max(4, int(round(L / 2))); u = np.linspace(0, L, n + 1)
        x, z = np.interp(u, l, C[:, 0]), np.interp(u, l, C[:, 1]); st = L / n; dx, dz = np.gradient(x), np.gradient(z); hh = np.unwrap(np.arctan2(dx, dz)); K = np.abs(np.gradient(hh)) / st
        hw = np.interp(u / L, [0, .75, 1], [w0, (w0 + w1) / 2 + .6, w1] if j['top'] else [w1, (w0 + w1) / 2, w0]); nr = at(near, x, z); free = nr - hw
        end = u if j['top'] else L - u; free = np.where(end < 9, free + (9 - end) * .9, free)   # (at the exit itself it is as near as it has to be)
        y = at(H, x, z); g = np.gradient(y) / st; up = np.maximum(0, g - .03)
        px, pz = -dz / st, dx / st; tilt = np.abs(at(H, x + px * 4, z + pz * 4) - at(H, x - px * 4, z - pz * 4)) / 8
        e = .25 * p[8] + 60 * (np.maximum(0, 1.2 - free) ** 1.3).sum() / n * 10 + 900 * np.maximum(0, K - 1 / 13.).sum() * st + 60 * (K * K).sum() * st + 1.4 * L + 500 * up.mean() * L / 20 + 30 * np.maximum(0, tilt - .16).mean() * L / 10
        if full: return e, dict(x=x, z=z, hw=hw, L=L, free=free.min(), K=K.max(), g=(g.min(), g.max()), tilt=tilt.max())
        return e
    lo = np.array([-.9, -.9, -45, -45, .1, .1, .1, -math.pi, 0]); hi = np.array([.9, .9, 45, 45, .6, .6, .6, math.pi, 70]); base = math.atan2(*((meet[0][0] - A) * (1 if j['top'] else -1)))
    pop = []
    for k in range(3000):
        p = lo + (hi - lo) * rng.rand(9); p[2:4] *= dist / 70 * rng.rand(); p[7] = base + rng.randn() * .9; p[0] *= rng.rand(); p[1] *= rng.rand(); pop.append((cost(p), p))
    pop.sort(key=lambda q: q[0]); pop = pop[:8]
    for i, (e, p) in enumerate(pop):
        s = np.array([.3, .3, 9, 9, .12, .12, .12, .4, 12])
        for k in range(500):
            q = np.clip(p + rng.randn(9) * s * rng.choice([1, .3, .08]), np.r_[lo[:2], -90, -90, lo[4:7], -9, 0], np.r_[hi[:2], 90, 90, hi[4:7], 9, 70]); f = cost(q)
            if f < e: e, p = f, q
        pop[i] = (e, p)
    pop.sort(key=lambda q: q[0]); return cost(pop[0][1], True)
if __name__ == '__main__':
    from concurrent.futures import ProcessPoolExecutor
    lines = []; shown = []
    with ProcessPoolExecutor(3) as ex: res = list(ex.map(solve, jobs))
    for j, (e, r) in zip(jobs, res):
        print('%-22s %-6s %-20s %3.0f m away | lane %3.0f m, free %4.1f m, tightest bend %4.0f m, slope %+3.0f..%+3.0f %%, tilt %2.0f %%, cost %4.0f' % (j['name'], 'top' if j['top'] else 'bottom', j['run']['name'], j['near'], r['L'], r['free'], 1 / max(1e-3, r['K']), 100 * r['g'][0], 100 * r['g'][1], 100 * r['tilt'], e))
        n = len(r['x']); keep = sorted({*range(0, n, 2), n - 1})
        lines.append('{%d, %d, %d, %d, "%s", {%s}},' % (j['lift'], j['top'], j['run']['diff'], j['run']['number'], j['run']['name'], ', '.join('{%.2f, %.2f, %.2f}' % (r['x'][k], r['z'][k], r['hw'][k]) for k in keep)))
        shown.append(dict(lift=j['lift'], top=j['top'], run=j['run']['name'], pts=[[float(r['x'][k]), float(r['z'][k]), float(r['hw'][k])] for k in range(n)]))
    open(OUT, 'w').write('// made by native/tools/pistes/lift_lanes.py: lift, top?, difficulty (4: a lift), number, run, {x, z, half its width}\n' + '\n'.join(lines) + '\n')
    json.dump(shown, open(os.path.join(TMP, 'lanes.json'), 'w'))

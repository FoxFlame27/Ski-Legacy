# icicles.py [--out DIR] name[:scale] ... : real icicles on the houses and lift stations.
# The old ones (smooth cones) are found by their shape and taken out; along the same eaves grows a fringe as it does in
# winter: an uneven ledge of ice on the outermost lip, thin icicles close together in groups, a few long ones among them.
# They get a material of their own, "ice" (engine: shading 15), whose UVs carry x a number for each icicle, y metres
# below its root. scale: metres to one unit of the model (the village's older houses are 1.9 units wide).
import json, struct, sys, os, math, zlib
import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../public/models/')
CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
PROPS = {
    'village/apartment_lodge': 9.4, 'village/apartment_modern': 11, 'village/bakery': 6.85, 'village/bus_shelter': 2.634, 'village/bus_terminal': 11.6,
    'village/cafe': 7.4, 'village/chalet_modern': 6.85, 'village/garages': 7, 'village/hotel_valais': 9, 'village/lift_hall': 12.1, 'village/restaurant_stube': 8.4,
    'village/shop_pastel': 9.5, 'village/shop_townhouse': 7.8, 'village/town_hall': 9.5, 'village/church': 15.8, 'village/hotel_lodge': 18, 'village/fountain': 2.3}

# (rows of small pointed things that are no icicles: flowers, lamps' tips; by their height)
GAP = {'lift/gs_roof': 9}   # (a few in far apart groups before: one eave all the same)
SKIP = {'village/sports_shop': [6.37], 'village/chalet_small': [.60], 'lift/db_place': [1.29]}


def load(f):
    b = open(f, 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + n]); o = 20 + n
    return j, bytearray(b[o + 8:o + 8 + struct.unpack('<I', b[o:o + 4])[0]])


def save(f, j, B):
    while len(B) % 4: B.append(0)
    j['buffers'][0]['byteLength'] = len(B); s = json.dumps(j, separators=(',', ':')).encode(); s += b' ' * (-len(s) % 4)
    with open(f, 'wb') as o: o.write(b'glTF' + struct.pack('<II', 2, 28 + len(s) + len(B)) + struct.pack('<I', len(s)) + b'JSON' + s + struct.pack('<I', len(B)) + b'BIN\0' + bytes(B))


def acc(j, B, i):
    a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]; t = CT[a['componentType']]; c = NC[a['type']]; o = v.get('byteOffset', 0) + a.get('byteOffset', 0); s = v.get('byteStride', 0); w = np.dtype(t).itemsize * c
    if s and s != w:
        r = np.frombuffer(bytes(B[o:o + s * (a['count'] - 1) + w]), np.uint8)
        return np.lib.stride_tricks.as_strided(r, (a['count'], w), (s, 1)).copy().view(t).reshape(-1, c)
    return np.frombuffer(bytes(B[o:o + w * a['count']]), t).reshape(-1, c)


def cones(P, F, k):
    """the loose parts that hang down to a point: [(x, top y, z, length, triangles)] in metres"""
    q = np.unique(np.round(P * k * 5000).astype(np.int64), axis=0, return_inverse=True)[1].ravel(); T = q[F]; n = q.max() + 1
    g = coo_matrix((np.ones(len(T) * 2), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), (n, n)); K, l = connected_components(g, False)
    lab = l[T[:, 0]]; order = np.argsort(lab, kind='stable'); st = np.searchsorted(lab[order], np.arange(K + 1)); cnt = np.diff(st); out = []
    for c in np.nonzero((cnt >= 6) & (cnt <= 200))[0]:
        t = order[st[c]:st[c + 1]]; p = P[np.unique(F[t])] * k; lo, hi = p.min(0), p.max(0); H = hi[1] - lo[1]
        if not .025 < H < 1.1: continue
        w = max(hi[0] - lo[0], hi[2] - lo[2])
        if w > H * .75 or w > .22: continue
        b = p[p[:, 1] < lo[1] + H * .04]; u = p[p[:, 1] > hi[1] - H * .30]; tb = np.ptp(b[:, [0, 2]], axis=0).max(); tu = np.ptp(u[:, [0, 2]], axis=0).max()
        if tb > max(.007, tu * .30) or tu < .004: continue
        c0 = u[:, [0, 2]].mean(0)
        if np.hypot(*(b[:, [0, 2]].mean(0) - c0)) > H * .35: continue
        out.append((c0[0], hi[1], c0[1], H, t))
    return out


def rows(C, gap=2.3):
    """the eaves they hang on: straight, level lines through the roots"""
    A = np.array([c[:3] for c in C]); left = np.arange(len(A)); out = []
    rng = np.random.default_rng(3)
    while len(left) >= 4:
        best = None
        for _ in range(400):
            a, b = rng.choice(left, 2, replace=False); d = (A[b] - A[a])[[0, 2]]; L = np.hypot(*d)
            if L < .5 or abs(A[a, 1] - A[b, 1]) > .06: continue
            d /= L; r = A[left] - A[a]; off = np.abs(r[:, 0] * d[1] - r[:, 2] * d[0]); m = (off < .10) & (np.abs(r[:, 1]) < .09)
            if best is None or m.sum() > best[0]: best = (m.sum(), left[m], d)
        if best is None or best[0] < 4: break
        I = best[1]; q = A[I][:, [0, 2]]; c = q.mean(0); u = np.linalg.svd(q - c)[2][0]; t = (q - c) @ u; o = np.argsort(t); t = t[o]; J = I[o]
        for part in np.split(np.arange(len(t)), np.nonzero(np.diff(t) > gap)[0] + 1):
            if len(part) >= 4 and t[part[-1]] - t[part[0]] > .7: out.append((c, u, t[part[0]] - .08, t[part[-1]] + .08, float(np.median(A[J[part], 1])), [C[i] for i in J[part]]))
        left = np.setdiff1d(left, I)
    return out


class Noise:
    def __init__(s, rng): s.v = rng.random(4096)
    def __call__(s, x):
        x = np.asarray(x, float); i = np.floor(x).astype(int); f = x - i; f = f * f * (3 - 2 * f); return s.v[i % 4096] * (1 - f) + s.v[(i + 1) % 4096] * f


def edge(T, c, u, n, s, y0):
    """the outermost lip over the points s of a row: how far out from the row, and its underside there"""
    off = np.arange(-.25, .46, .015); E = np.full(len(s), np.nan); Y = np.full(len(s), np.nan)
    near = T[(T[:, :, 1].max(1) > y0 - .30) & (T[:, :, 1].min(1) < y0 + .55)]
    p2 = near[:, :, [0, 2]] - c; a = p2 @ u; b = p2 @ n; y = near[:, :, 1]
    for i, si in enumerate(s):
        m = (a.min(1) <= si) & (a.max(1) >= si) & (b.max(1) > -.3) & (b.min(1) < .5)
        A, Bb, YY = a[m] - si, b[m], y[m]
        det = (A[:, 1] - A[:, 0]) * (Bb[:, 2] - Bb[:, 0]) - (A[:, 2] - A[:, 0]) * (Bb[:, 1] - Bb[:, 0]); g = np.abs(det) > 1e-9
        A, Bb, YY, det = A[g], Bb[g], YY[g], det[g]
        for o in off[::-1]:
            B2 = Bb - o
            w1 = (-A[:, 0] * (B2[:, 2] - B2[:, 0]) + (A[:, 2] - A[:, 0]) * B2[:, 0]) / det; w2 = (-(A[:, 1] - A[:, 0]) * B2[:, 0] + A[:, 0] * (B2[:, 1] - B2[:, 0])) / det
            h = (w1 >= 0) & (w2 >= 0) & (w1 + w2 <= 1)
            if h.any():
                yy = YY[h, 0] + w1[h] * (YY[h, 1] - YY[h, 0]) + w2[h] * (YY[h, 2] - YY[h, 0]); yy = yy[(yy > y0 - .25) & (yy < y0 + .5)]
                if len(yy): E[i] = o; Y[i] = yy.min(); break
    return E, Y


class Mesh:
    def __init__(s): s.p, s.n, s.t, s.f, s.c = [], [], [], [], 0
    def rings(s, P, N, UV, closed_tip=True):
        """P [rings, sides, 3]"""
        r, m = P.shape[:2]; b = s.c; s.p.append(P.reshape(-1, 3)); s.n.append(N.reshape(-1, 3)); s.t.append(UV.reshape(-1, 2)); s.c += r * m
        i = np.arange(m); j = (i + 1) % m
        for k in range(r - 1):
            a, d = b + k * m, b + (k + 1) * m
            s.f.append(np.stack([a + i, a + j, d + i], 1))
            if not (closed_tip and k == r - 2): s.f.append(np.stack([a + j, d + j, d + i], 1))


def icicle(M, root, u3, n3, L, r0, rid, rng, long, far):
    # (far: high above the ground, nobody sees its sides)
    ns = (4 if r0 < .010 else 5) if far else 5 if r0 < .009 else 6 if r0 < .014 else 7; nr = int(np.clip(round(L / (.14 if far else .065 if long else .10)) + 3, 4, 7 if far else 11))
    t = np.linspace(0, 1, nr) ** 1.25; t[1] = min(t[1], .018 / L)
    r = r0 * ((1 - t) ** .62 * .70 + (1 - t) * .30) * (1 + rng.uniform(-.13, .13, nr)) + .0011   # (hardly thinner till near the tip)
    flare = np.exp(-t * L / .016); r[-1] = .0004
    phi = np.arange(ns) * 2 * math.pi / ns + rng.uniform(0, 6.28); cs, sn = np.cos(phi), np.sin(phi)
    # (a little crooked: the wind that blew while it grew, and a kink or two)
    w = rng.normal(0, .018, 2) * L; k = np.cumsum(rng.normal(0, .0016, (nr, 2)) * math.sqrt(L / .3), 0) * t[:, None]
    P = np.zeros((nr, ns, 3)); N = np.zeros((nr, ns, 3))
    ov = rng.uniform(.86, 1.14)
    for i in range(nr):
        a = r[i] * ov * (1 + 1.5 * flare[i]) + .012 * flare[i]; b = r[i] / ov * (1 + .7 * flare[i])
        c = root + u3 * (w[0] * t[i] ** 1.7 + k[i, 0]) + n3 * (w[1] * t[i] ** 1.7 + k[i, 1]) - np.array([0, 1, 0]) * (t[i] * L - .008)
        P[i] = c + np.outer(cs * a, u3) + np.outer(sn * b, n3); nn = np.outer(cs * b, u3) + np.outer(sn * a, n3); nn /= np.linalg.norm(nn, axis=1)[:, None] + 1e-12
        sl = (r[min(i + 1, nr - 1)] - r[max(i - 1, 0)]) / max(1e-4, (t[min(i + 1, nr - 1)] - t[max(i - 1, 0)]) * L); nn = nn + np.array([0, sl, 0]); N[i] = nn / np.linalg.norm(nn, axis=1)[:, None]
    N[-1] = N[-1] * .25 + np.array([0, -1, 0]); N[-1] /= np.linalg.norm(N[-1], axis=1)[:, None]
    UV = np.zeros((nr, ns, 2)); UV[:, :, 0] = rid; UV[:, :, 1] = (t * L)[:, None]
    M.rings(P, N, UV)


def fringe(M, T, row, seed, far=False):
    c, u, s0, s1, y0, old = row; rng = np.random.default_rng(seed); nz = [Noise(rng) for _ in range(5)]
    n = np.array([-u[1], u[0]])
    s = np.arange(s0, s1 + .001, .08)
    # (outwards: the side where nothing stands below the eave)
    def below(sg): return sum(np.sum((np.abs((T[:, :, [0, 2]].mean(1) - (c + u * q + n * sg * .9)) @ u) < .6) & (np.abs((T[:, :, [0, 2]].mean(1) - (c + u * q + n * sg * .9)) @ n) < .6) & (T[:, :, 1].mean(1) < y0 - .1) & (T[:, :, 1].mean(1) > y0 - 2.2)) for q in np.linspace(s0, s1, 5))
    if below(1) > below(-1): n = -n
    E, Y = edge(T, c, u, n, s, y0); ok = np.isfinite(E)
    if ok.mean() < .4: return 0, float(ok.mean())
    e0 = np.median(E[ok]); ok &= np.abs(E - e0) < .16; y1 = np.median(Y[ok]); ok &= np.abs(Y - y1) < .14
    if ok.sum() < 4: return 0, float(ok.mean())
    Es, Ys = np.interp(s, s[ok], E[ok]), np.interp(s, s[ok], Y[ok]); gapd = np.array([np.abs(s[ok] - q).min() for q in s])
    u3, n3 = np.array([u[0], 0, u[1]]), np.array([n[0], 0, n[1]])
    def at(q, o=0., dy=0.):
        e = np.interp(q, s, Es) - .018 + o; p = c + u * q + n * e; return np.array([p[0], np.interp(q, s, Ys) + dy, p[1]])
    span = s1 - s0; lmax = np.clip(np.percentile([o[3] for o in old], 97), .16, .62)
    def group(q): return np.clip(nz[0](q / 1.35) * .75 + nz[1](q / .42) * .5 - .12, 0, 1)   # (how much water ran here)
    # the ledge of ice on the lip, thicker where they hang close
    ql = np.arange(s0, s1 + .001, .16 if far else .10); g = group(ql); m = 4 if far else 5; ph = np.arange(m) * 2 * math.pi / m
    keep = (np.interp(ql, s, gapd) < .09)
    for part in np.split(np.arange(len(ql)), np.nonzero(np.diff(keep.astype(int)) != 0)[0] + 1):
        if len(part) < 3 or not keep[part[0]]: continue
        P = np.zeros((len(part), m, 3)); N = np.zeros_like(P); UV = np.zeros((len(part), m, 2))
        for i, k in enumerate(part):
            q = ql[k]; end = min(1, min(i, len(part) - 1 - i) / 2 + .02); a = (.007 + .016 * g[k] * (.5 + nz[2](q / .11))) * end; b = (.008 + .026 * g[k] * (.4 + nz[3](q / .15))) * end
            P[i] = at(q, 0, -b * .35) + np.outer(np.cos(ph) * a, n3) + np.outer(np.sin(ph) * b, [0, 1, 0]); nn = np.outer(np.cos(ph) * b, n3) + np.outer(np.sin(ph) * a, [0, 1, 0]); N[i] = nn / (np.linalg.norm(nn, axis=1)[:, None] + 1e-9)
        UV[:, :, 0] = .5; UV[:, :, 1] = -.02
        # (wound so that its outside faces outwards)
        f = np.cross(P[1, 0] - P[0, 0], P[0, 1] - P[0, 0]); fl = f @ N[0, 0] < 0
        M.rings(P[:, ::-1] if fl else P, N[:, ::-1] if fl else N, UV, False)
    q = s0 + .02; cnt = 0; lastlong = -9
    while q < s1 - .02:
        g = float(group(q)); step = rng.gamma(3.2, 1) / 3.2 * (.048 + .17 * (1 - g) ** 2) / (.72 if far else 1)
        if np.interp(q, s, gapd) < .06 and g > .10:
            L = lmax * (.10 + .50 * g ** 1.4) * rng.lognormal(0, .42); long = False
            if rng.random() < .055 + .05 * g and q - lastlong > .35: L = lmax * rng.uniform(.75, 1.45); long = True; lastlong = q
            L = float(np.clip(L, .025, lmax * 1.45)); r0 = float(np.clip((.0036 + .0205 * L) * rng.uniform(.78, 1.3), .0038, .026))
            icicle(M, at(q, rng.normal(0, .006), .002), u3, n3, L, r0 * (1.15 if far else 1), rng.random(), rng, long, far); cnt += 1
        q += max(step, .012)
    return cnt, float(ok.mean())


def run(name, k, out):
    f = ROOT + name + '.glb'; j, B = load(f); nodes = j['nodes']; tris = []; found = []; ice = None; col = 0
    for n in nodes:
        if 'mesh' not in n: continue
        if any(q in n for q in ('matrix', 'rotation', 'scale', 'translation')): print('  (a moved part: left alone)', n.get('name')); continue
        for pr in j['meshes'][n['mesh']]['primitives']:
            mt = j['materials'][pr['material']]; P = acc(j, B, pr['attributes']['POSITION']).astype(float); a = j['accessors'][pr['indices']]; F = acc(j, B, pr['indices']).ravel().astype(np.int64).reshape(-1, 3)
            C = cones(P, F, k) if mt.get('name') in ('baked', 'kit_ice') else []
            tris.append([P, F, pr, C])
            if mt.get('name') == 'ice': raise SystemExit(name + ': done already')
    M = Mesh(); drop = {}; info = []; allrows = []
    for t, (P, F, pr, C) in enumerate(tris):
        for r in rows(C, GAP.get(name, 2.3)) if len(C) >= 4 else []: allrows.append((t, r)) if not any(abs(r[4] - y) < .06 for y in SKIP.get(name, [])) else None
    if not allrows: print(name, 'no rows'); return
    for t, r in allrows: drop.setdefault(t, []).extend(np.concatenate([o[4] for o in r[5]]))
    solid = []
    for t, (P, F, pr, C) in enumerate(tris):
        keep = np.ones(len(F), bool); keep[np.array(drop.get(t, []), int)] = False
        if j['materials'][pr['material']].get('name') == 'kit_ice' and t in drop:   # (the strays of the old ones)
            for c in C: keep[c[4]] = False
        tris[t].append(keep)
        solid.append((P * k)[F[keep]])
    T = np.concatenate(solid); floor = T[:, :, 1].min()
    for i, (t, r) in enumerate(allrows):
        n, cov = fringe(M, T, r, zlib.crc32(f'{name}{i}'.encode()), r[4] - floor > 5.2); info.append(f'{r[3] - r[2]:.1f} m at {r[4]:.2f}: {len(r[5])} -> {n} ({cov:.2f})')
    V = np.concatenate(M.p) / k; N = np.concatenate(M.n); U = np.concatenate(M.t); I = np.concatenate(M.f)
    # (outwards facing triangles)
    fn = np.cross(V[I[:, 1]] - V[I[:, 0]], V[I[:, 2]] - V[I[:, 0]]); fl = (fn * (N[I[:, 0]] + N[I[:, 1]] + N[I[:, 2]])).sum(1) < 0; I[fl] = I[fl][:, [0, 2, 1]]
    lo = np.min([p[0].min(0) for p in tris], 0); hi = np.max([p[0].max(0) for p in tris], 0); V = np.clip(V, lo, hi)   # (the model's size stays: it is placed by it)
    def view(d, target):
        while len(B) % 4: B.append(0)
        j['bufferViews'].append({'buffer': 0, 'byteOffset': len(B), 'byteLength': d.nbytes, 'target': target}); B.extend(d.tobytes()); return len(j['bufferViews']) - 1
    def accessor(d, typ, ct, target, mm=False):
        a = {'bufferView': view(d, target), 'componentType': ct, 'count': len(d) if typ != 'SCALAR' else d.size, 'type': typ}
        if mm: a['min'] = [float(x) for x in d.min(0)]; a['max'] = [float(x) for x in d.max(0)]
        j['accessors'].append(a); return len(j['accessors']) - 1
    gone = 0
    for t, (P, F, pr, C, keep) in enumerate(tris):
        if keep.all(): continue
        gone += int((~keep).sum()); a = j['accessors'][pr['indices']]; v = j['bufferViews'][a['bufferView']]; d = F[keep].ravel().astype(CT[a['componentType']]); o = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        B[o:o + d.nbytes] = d.tobytes(); a['count'] = int(d.size); a.pop('min', None); a.pop('max', None)
    for m in j['meshes']: m['primitives'] = [p for p in m['primitives'] if j['accessors'][p['indices']]['count'] > 0]
    dead = [i for i, m in enumerate(j['meshes']) if not m['primitives']]
    for n in nodes:
        if n.get('mesh') in dead: del n['mesh']
    j['materials'].append({'name': 'ice', 'alphaMode': 'BLEND', 'pbrMetallicRoughness': {'baseColorFactor': [.80, .90, .96, .45], 'metallicFactor': 0, 'roughnessFactor': .06}})
    j['meshes'].append({'name': 'icicles', 'primitives': [{'attributes': {'POSITION': accessor(V.astype(np.float32), 'VEC3', 5126, 34962, True), 'NORMAL': accessor(N.astype(np.float32), 'VEC3', 5126, 34962), 'TEXCOORD_0': accessor(U.astype(np.float32), 'VEC2', 5126, 34962)}, 'indices': accessor(I.ravel().astype(np.uint32), 'SCALAR', 5125, 34963), 'material': len(j['materials']) - 1, 'mode': 4}]})
    nodes.append({'name': 'icicles', 'mesh': len(j['meshes']) - 1}); sc = j['scenes'][j.get('scene', 0)]; sc['nodes'].append(len(nodes) - 1)
    # (meshes without any triangle left are kept out of the file)
    if dead:
        j['meshes'] = [m for i, m in enumerate(j['meshes']) if i not in dead]
        for n in nodes:
            if 'mesh' in n: n['mesh'] -= sum(d < n['mesh'] for d in dead)
    o = os.path.join(out, name + '.glb') if out else f; os.makedirs(os.path.dirname(o), exist_ok=True); save(o, j, B)
    print(f'{name}: {gone} old triangles out, {len(I)} new, {len(V)} points;', '; '.join(info), flush=True)


if __name__ == '__main__':
    a = sys.argv[1:]; out = None
    if a and a[0] == '--out': out = a[1]; a = a[2:]
    for q in a:
        n, _, k = q.partition(':'); run(n, float(k) if k else PROPS.get(n, 1.0), out)

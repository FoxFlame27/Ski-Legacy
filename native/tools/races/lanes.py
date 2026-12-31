# lanes.py : how wide every race piste is and where its gates stand -> native/data/races.json(.zst)
#   python native/tools/races/lanes.py          (needs numpy, zstandard; reads native/data/play.json / .bin)
# The courses' lines were drawn for the old game: 34 m wide from the start to the finish, a gate here and there. Here every
# course gets the piste of its discipline (Dec 30 2026, the user: "the pistes are outdated"): lanes through the woods, wider
# where it bends and where it flattens out, and gates all the way down, set for the speed one has there.
import io, json, math, os, sys
import numpy as np, zstandard
HERE = os.path.dirname(os.path.abspath(__file__)); D = os.path.join(HERE, '../../data/')
def rd(f):
    if os.path.exists(D + f + '.zst'): return zstandard.ZstdDecompressor().stream_reader(io.BytesIO(open(D + f + '.zst', 'rb').read())).read()
    return open(D + f, 'rb').read()
J = json.loads(rd('play.json')); P = J['play']; B = rd('play.bin')
CO = np.array([[float(v) for v in c] for c in json.loads(rd('world.json'))['corridors']])
PISTE, RACE = CO[CO[:, 5] == 0], CO[CO[:, 5] == 1]
def piste(x, z):   # (how far it is from here to the nearest edge of the ski run one stands on)
    S = PISTE; ex, ez = S[:, 2] - S[:, 0], S[:, 3] - S[:, 1]; t = np.clip(((x - S[:, 0]) * ex + (z - S[:, 1]) * ez) / np.maximum(ex * ex + ez * ez, 1e-9), 0, 1)
    return float(np.max(S[:, 4] - np.hypot(S[:, 0] + ex * t - x, S[:, 1] + ez * t - z)))
# discipline: seconds from gate to gate, sideways pull (m/s2), gate's width, the lane's usual half width, first colour
STYLE = {
    'SL': dict(t=1.45, a=5.0, gw=5.5, w=9.5),
    'GS': dict(t=1.75, a=5.4, gw=6.5, w=10.5),
    'SG': dict(t=2.15, a=5.0, gw=8.0, w=11.5),
    'DH': dict(t=3.10, a=3.6, gw=9.5, w=11.0),
    'SX': dict(t=2.60, a=3.4, gw=9.0, w=10.0),   # (ski cross: bends, rollers and jumps, few gates)
}
KIND = {'alpine': 'DH', 'icecanyon': 'SG', 'bigair': 'SX', 'meadow': 'GS', 'floodlight': 'SL', 'forestgs': 'GS', 'glaciersg': 'SG', 'eaglepeak': 'DH',
        'devilsridge': 'DH', 'wolfgorge': 'SG', 'skyfang': 'DH', 'bus_panorama': 'GS', 'bus_valley': 'SG', 'bus_hasen': 'SL'}
EASY = {'Easy': (1.25, 0.72), 'Medium': (1.10, 0.86), 'Hard': (1.0, 1.0), 'Expert': (0.95, 1.12), 'Free': (1.3, 0.7)}
def smooth(a, m):
    k = np.hanning(2 * m + 3)[1:-1]; k /= k.sum(); return np.convolve(np.pad(a, m, 'edge'), k, 'valid')
def sm(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def wave(seed, x):   # (a smooth random curve, -1..1)
    r = np.random.RandomState(seed); q = np.zeros_like(x)
    for f, g in ((1 / 420., 1.0), (1 / 210., 0.6), (1 / 95., 0.3)): q += g * np.sin(2 * np.pi * (x * f * (0.85 + 0.3 * r.rand()) + r.rand()))
    return q / 1.9
out = {}; LINES = []
for key in ('courses', 'busRaces'):
    for c in P[key]:
        L = c['line']; g = lambda a: np.frombuffer(B, '<f4', L[a]['n'], L[a]['off']).astype(float)
        X, Y, Z, W, K = g('X'), g('Y'), g('Z'), g('W'), g('K'); n = len(X); s = np.arange(n) * 2.0
        if key == 'busRaces':   # (they run down the resort's own pistes: as wide as those are today)
            q = np.arange(0, n, 5); W = np.clip(smooth(np.interp(np.arange(n), q, [piste(X[i], Z[i]) for i in q]), 4) - 0.5, 6.5, 14)
        id = c['id']; kd = KIND.get(id, 'GS'); S = STYLE[kd]; et, ea = EASY.get(c['diff'], (1.1, 0.9)); s0, s1 = c['start']['s'], c['finish']['s']
        dy = smooth(-np.gradient(Y, 2.0), 12); Ks = smooth(K, 5)
        # the speed one has: gliding down a slope against the air, held by the bends, picked up and lost gradually
        vt = np.sqrt(np.clip(9.81 * (dy - 0.045), 0.35, None) / 0.0036); vt = np.minimum(vt, np.sqrt(9.0 / np.maximum(np.abs(Ks), 1e-4))); vt = np.clip(vt, 9, 40)
        v = np.empty(n); v[0] = 5
        i0 = int(s0 / 2); v[:i0 + 1] = 4
        for i in range(i0 + 1, n): v[i] = min(vt[i] if vt[i] < v[i - 1] else 1e9, math.sqrt(v[i - 1] ** 2 + 2 * 2.0 * max(0.0, 9.81 * (dy[i] - 0.045) - 0.0036 * v[i - 1] ** 2)) if vt[i] > v[i - 1] else max(vt[i], v[i - 1] - 0.35))
        # where no gate stands: jumps with their landings, rollers, tunnels, bridges
        free = np.zeros(n, bool); keep = np.zeros(n, bool)
        for f in c['features']:
            a, b = f['s0'], f['s1']; t = f['type']
            if t in ('kicker', 'tabletop', 'roller'): free |= (s > a - 26) & (s < f.get('land1', b + 46) + 14)
            if t in ('tunnel', 'bridge'): free |= (s > a - 14) & (s < b + 14); keep |= (s > a - 22) & (s < b + 22)
            if t == 'lake': keep |= (s > a - 30) & (s < b + 30)
            if t in ('kicker', 'tabletop'): keep |= (s > a - 12) & (s < b + 4)
        # ---- the gates
        G = []; side = 1 if (sum(map(ord, id)) % 2) else -1; q = s0 + max(52, 2.2 * S['t'] * 14); col = 0
        while q < s1 - 34:
            i = min(n - 1, int(q / 2)); vv = max(9.0, v[i]); T = S['t'] * et; step = float(np.clip(vv * T, 20, 135))
            if free[i]: q += 6; continue
            room = S['a'] * ea; pull = max(0.6, room - 0.55 * vv * vv * abs(Ks[i])); A = pull * T * T / (math.pi ** 2)
            A = min(A, 4.2); inner = A - 0.75; w = S['gw'] * (1.12 if c['diff'] == 'Easy' else 1.0)
            lat = side * (inner + w / 2)
            lim = W[i] - w / 2 - 0.9
            if abs(lat) > lim: lat = side * max(0.4, lim)
            G.append([round(q, 1), round(lat, 2), round(w, 2), 0 if kd == 'DH' else col, side]); col ^= 1; side = -side; q += step
        # ---- the lane
        w = S['w'] * (1 + 0.20 * wave(sum(map(ord, id)) * 7 + 1, s)); r = np.random.RandomState(sum(map(ord, id)))
        a = s0 + 260 + 160 * r.rand()   # (narrow lanes between the trees)
        while a < s1 - 320:
            ln = 130 + 190 * r.rand(); k = sm(a - 45, a + 10, s) * (1 - sm(a + ln - 10, a + ln + 45, s)); w = w * (1 - k) + (6.6 + 1.0 * r.rand()) * k; a += ln + 330 + 420 * r.rand()
        w += 2.4 * sm(1 / 260., 1 / 90., np.abs(Ks)) + 1.2 * sm(24, 34, v)
        for q_, lat, gw, _, _ in G: m = np.abs(s - q_) < 7; w[m] = np.maximum(w[m], abs(lat) + gw / 2 + 1.7)
        w = np.where(keep, W, w); st = 1 - sm(s0 + 26, s0 + 80, s); w = w * (1 - st) + np.minimum(W, 14.5) * st; fi = sm(s1 - 130, s1 - 50, s); w = w * (1 - fi) + np.minimum(W, 17.0) * fi
        w = np.minimum(w, W); 
        for _ in range(2):   # (no steps in its edge: at most 1 m in 7)
            for i in range(1, n): w[i] = min(w[i], w[i - 1] + 0.29)
            for i in range(n - 2, -1, -1): w[i] = min(w[i], w[i + 1] + 0.29)
        w = np.minimum(smooth(w, 6), W)
        for q_, lat, gw, _, _ in G: i = int(q_ / 2); w[i - 2:i + 3] = np.minimum(W[i - 2:i + 3], np.maximum(w[i - 2:i + 3], abs(lat) + gw / 2 + 0.9))
        if key == 'busRaces': w = W.copy()
        out[id] = dict(kind=kd, w=[int(round(x * 10)) for x in w], gates=G)
        LINES.append((X, Z, w, key))
        if len(sys.argv) > 1:
            d = np.diff([x[0] for x in G]); i1 = int(s1 / 2)
            print('%-13s %s  lane %.1f / %.1f / %.1f (was %.0f..%.0f)  gates %d, every %.0f..%.0f m, off the middle %.1f..%.1f  speed %.0f..%.0f km/h' % (id, kd, w[i0:i1].min(), np.median(w[i0:i1]), w[i0:i1].max(), W.min(), W.max(), len(G), d.min(), d.max(), min(abs(x[1]) for x in G), max(abs(x[1]) for x in G), v[i0 + 60:i1].min() * 3.6, v[i0:i1].max() * 3.6))
# the world's race corridors (world.json, in their order): as wide as the lane is there
from scipy.spatial import cKDTree
R = [l for l in LINES if l[3] == 'courses']; T = cKDTree(np.concatenate([np.stack([l[0], l[1]], 1) for l in R])); WW = np.concatenate([l[2] for l in R])
d, i = T.query(np.stack([(RACE[:, 0] + RACE[:, 2]) / 2, (RACE[:, 1] + RACE[:, 3]) / 2], 1))
# (the first metres of the old lines are not raced any more, leads.py: the wood closes over them. A width far below nothing:
# with 0.2 m a groomed strip and its snow banks still followed their middle, across the new start)
gone = d >= 6; print('old pieces given back to the wood:', int(gone.sum()), 'of', len(d)); assert gone.sum() < 200, gone.sum()
out['corridors'] = [int(round(x * 10)) for x in np.where(gone, -60.0, WW[i] + 0.4)]
raw = json.dumps(out, separators=(',', ':')).encode()
z = zstandard.ZstdCompressor(level=19, write_content_size=True, write_checksum=True).compress(raw); [open(os.path.join(p, 'races.json.zst'), 'wb').write(z) for p in (HERE, D)]   # (kept beside this script, copied into native/data by the build)
print('races.json', len(raw), '->', os.path.getsize(D + 'races.json.zst'), 'bytes,', len(out), 'courses')

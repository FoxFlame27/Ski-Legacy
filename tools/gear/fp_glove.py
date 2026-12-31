#!/usr/bin/env python3
"""The first-person hand (public/models/fp_glove.glb) and jacket sleeve (fp_sleeve.glb), sculpted by script: distance
fields blended into a padded ski glove closed round a pole grip, meshed with surface nets and pulled exactly onto the
surface. A left hand; the game mirrors it for the right one. The same hand open and at ease, for walking and running
without poles: public/models/fp_hand.glb.
Frame: the grip's axis +Y (the thumb's side up), +Z ahead over the knuckles, +X the back of the hand, metres.
The sleeve, with the knitted cuff and its strap: +Y from the wrist to the elbow (see JOINT).
The baked occlusion rides in the length of the normals (the game multiplies the colour by it); the textures are grain
(leather, weave, knit) as small tiling normal maps laid on by the face's main direction.   python3 tools/gear/fp_glove.py"""
import json, math, os, struct, sys
import numpy as np
V = lambda *a: np.array(a, float)

# ---- distance fields (p: N x 3)
def cap(p, a, b, ra, rb=None):
    rb = ra if rb is None else rb
    pa, ba = p - a, b - a
    h = np.clip(pa @ ba / (ba @ ba), 0, 1)
    return np.linalg.norm(pa - h[:, None] * ba, axis=1) - (ra + (rb - ra) * h)
def ell(p, c, r):
    q = (p - c) / r; k0 = np.linalg.norm(q, axis=1); k1 = np.linalg.norm(q / r, axis=1)
    return k0 * (k0 - 1) / np.maximum(k1, 1e-9)
def smin(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1); return b * (1 - h) + a * h - k * h * (1 - h)
def smax(a, b, k): return -smin(-a, -b, k)
def frame(d, up):
    d = d / np.linalg.norm(d); x = np.cross(up, d); x /= np.linalg.norm(x); return x, np.cross(d, x), d

WRIST = V(0.020, -0.010, -0.083)
ARM = V(0.06, -0.42, -0.90); ARM /= np.linalg.norm(ARM)      # the way the forearm leaves a straight wrist
YS = [0.0330, 0.0110, -0.0112, -0.0315]; RS = [0.0124, 0.0130, 0.0126, 0.0110]
def around(ang, r, y): a = math.radians(ang); return V(r * math.cos(a), y, r * math.sin(a))
# A closed fist: knuckle, middle joint, end joint, tip. The tips come all the way round into the palm, and they slant and
# crowd towards the ball of the thumb, as fingers do (four level rings look like a stack of balls)
FINGERS = []
for f, (y, r) in enumerate(zip(YS, RS)):
    k = [0.99, 1.04, 1.0, 0.92][f]; sl = [0.000, 0.0025, 0.0055, 0.0085][f]
    FINGERS.append([around([-14, -8, -10, -16][f], 0.0345 * k, y * 1.05), around([54, 58, 57, 52][f], 0.0420 * k, y + sl * 0.25),
                    around([131, 134, 134, 130][f], 0.0325 * k, y * 0.97 + sl * 0.7), around([203, 207, 208, 206][f], 0.0262, y * 0.92 + sl * 1.1)])
# the thumb: bent at both joints, closed down over the first two fingers
THUMB = [V(0.004, 0.024, -0.056), V(-0.0240, 0.0390, -0.0320), V(-0.0425, 0.0330, 0.0010), V(-0.0375, 0.0170, 0.0275)]

OPEN = False
def at_ease():
    """the same hand with nothing in it: the fingers fall into their loose curl, the little one most, the thumb lies along
    the first finger; the forearm straight behind it"""
    global FINGERS, THUMB, ARM, OPEN
    OPEN = True
    ARM = V(0.02, -0.10, -0.99); ARM /= np.linalg.norm(ARM)
    turn = [(12, 43, 62), (18, 53, 74), (23, 62, 84), (28, 70, 93)]; long = [0.95, 1.0, 0.95, 0.80]; tilt = [0.035, 0.0, -0.045, -0.10]
    FINGERS = []
    for f, (y, r) in enumerate(zip(YS, RS)):
        P = [around([-14, -8, -10, -16][f], 0.0345 * [0.99, 1.04, 1.0, 0.92][f], y * 1.05)]
        for a, l in zip(turn[f], (0.0455, 0.0315, 0.0250)):
            a = math.radians(a); P.append(P[-1] + V(-math.sin(a), tilt[f], math.cos(a)) * l * long[f])
        FINGERS.append(P)
    THUMB = [V(0.004, 0.024, -0.056), V(-0.0130, 0.0440, -0.0260), V(-0.0150, 0.0475, 0.0060), V(-0.0170, 0.0430, 0.0310)]

def finger(p, f):
    P, r = FINGERS[f], RS[f]
    d = cap(p, P[0], P[1], r * 1.08, r * 1.05)
    d = smin(d, cap(p, P[1], P[2], r * 1.05, r * 0.98), 0.003)
    d = smin(d, cap(p, P[2], P[3], r * 0.98, r * 0.84), 0.003)
    # the padding: flat rolls between the joints, a crease at each
    for a, b, s, w in ((P[0], P[1], 0.52, 1.25), (P[1], P[2], 0.5, 1.2), (P[2], P[3], 0.45, 1.0)):
        c = a + (b - a) * s; t = (b - a) / np.linalg.norm(b - a); o = np.cross(V(0, 1, 0), t) if OPEN else V(c[0], 0, c[2]); o = o - t * (o @ t); o /= np.linalg.norm(o)
        q = p - (c + o * r * 0.30); u = q @ t; v = q @ o; y = q[:, 1]
        e = np.stack([u, y, v], 1); d = smin(d, ell(e, V(0, 0, 0), V(r * w, r * 0.93, r * 0.86)), 0.005)
    return d
def glove(p):
    d = None
    for f in range(4):
        q = finger(p, f); d = q if d is None else smin(d, q, 0.0028)
    # the hand: from the wrist fanning out to the knuckles, the heel of the hand, the ball of the thumb
    hand = None
    for f in range(4):
        q = cap(p, WRIST + V(0, YS[f] * 0.55, 0.004), FINGERS[f][0], 0.0215, 0.0142); hand = q if hand is None else smin(hand, q, 0.012)
    hand = smin(hand, ell(p, V(-0.004, -0.020, -0.047), V(0.020, 0.025, 0.034)), 0.012)
    hand = smin(hand, ell(p, V(-0.006, 0.018, -0.044), V(0.022, 0.024, 0.031)), 0.012)
    d = smin(d, hand, 0.007)
    t = cap(p, THUMB[0], THUMB[1], 0.0195, 0.0156)
    t = smin(t, cap(p, THUMB[1], THUMB[2], 0.0150, 0.0140), 0.004)
    t = smin(t, cap(p, THUMB[2], THUMB[3], 0.0136, 0.0108), 0.003)
    t = smin(t, ell(p, (THUMB[1] + THUMB[2]) / 2 + V(-0.004, 0.005, -0.001), V(0.0125, 0.0115, 0.0185)), 0.005)
    t = smin(t, ell(p, THUMB[2] * 0.42 + THUMB[3] * 0.58 + V(-0.0015, 0, 0.001), V(0.0108, 0.0130, 0.0165)), 0.004)
    # (into the hand softly, on the fingers with a crease)
    d = smin(d, smax(t, p[:, 2] + 0.030, 0.006), 0.012); d = smin(d, t, 0.0025)
    # the wrist: round, so it can turn inside the cuff (the cuff and strap belong to the sleeve and follow the forearm)
    d = smin(d, cap(p, WRIST + V(0, 0.002, 0.014), WRIST + ARM * 0.010, 0.0318, 0.0330), 0.014)
    if not OPEN:
        # the grip runs through
        d = smax(d, -(np.hypot(p[:, 0], p[:, 2]) - 0.0150), 0.002)
        # (an empty fist is closed: inside the grip, so with a pole you never see it)
        d = np.minimum(d, cap(p, V(0, -0.022, 0), V(0, 0.020, 0), 0.0142))
    # soft leather: broad creases across the hand's back towards the wrist, a fine unevenness
    s = (p - WRIST) @ -ARM
    d += 0.0009 * np.sin(s * 330 + 5 * np.sin(p[:, 1] * 60)) * np.exp(-((s - 0.012) / 0.022) ** 2)
    d += 0.00035 * np.sin(p[:, 0] * 240 + 1.3) * np.sin(p[:, 1] * 210) * np.sin(p[:, 2] * 260 + 0.7)
    return d
def guard(p):
    """the moulded shield over the knuckles and back of the hand"""
    base = glove(p)
    shell = np.abs(base - 0.0012) - 0.0021
    c = V(0.044, 0.001, -0.012)
    q = p - c
    ang = q[:, 2] * 0.98 + q[:, 0] * 0.1
    box = np.maximum(np.abs(q[:, 1]) - (0.037 - 0.10 * np.maximum(0, -ang)), np.abs(ang + 0.004) - 0.030)
    box = smax(box, 0.022 - p[:, 0], 0.004)
    d = smax(shell, box, 0.0045)
    for k in (-1, 0, 1):  # raised ribs between the fingers' lines
        d = smax(d, -(np.hypot(p[:, 1] - k * 0.0228 - 0.001, base - 0.0045) - 0.0021), 0.0015)
    return d
# (in the sleeve's frame: +Y up the forearm, the wrist joint at y = -JOINT, +X the palm's side, +Z the little finger's)
JOINT = 0.05
def cuffco(p): return p[:, 1] + JOINT, np.hypot(p[:, 0], p[:, 2] * 0.97), np.arctan2(-p[:, 2], p[:, 0])
def cuff(p):
    """the knitted gauntlet from the wrist back"""
    s, r, a = cuffco(p)
    R = 0.0365 + 0.09 * np.clip(s - 0.012, 0, 1) + 0.0010 * np.sin(s * 900)
    return smax(r - R, np.abs(s - 0.045) - 0.033, 0.006)
def strap(p):
    s, r, a = cuffco(p)
    d = np.maximum(np.abs(r - 0.0385) - 0.0022, np.abs(s - 0.019) - 0.0115)
    tab = np.maximum(np.maximum(np.abs(r - 0.0415) - 0.0022, np.abs(s - 0.019) - 0.0095), np.abs(a - 0.35) * 0.04 - 0.024)
    return np.minimum(smax(np.abs(r - 0.0385) - 0.0022, np.abs(s - 0.019) - 0.0115, 0.002), tab)

L = 0.50
def sleeve(p):
    y = p[:, 1]; a = np.arctan2(p[:, 2], p[:, 0]); r = np.hypot(p[:, 0], p[:, 2])
    R = 0.0485 + 0.020 * np.clip((y - 0.03) / 0.22, 0, 1) ** 0.8 + 0.008 * np.clip((y - 0.25) / 0.25, 0, 1)
    # the quilting: soft tubes round the arm, sagging a little, and folds that wander
    w = y + 0.006 * np.sin(a * 2 + 0.6) + 0.004 * np.sin(a * 3 + y * 20)
    k = np.clip((y - 0.035) / 0.03, 0, 1)
    ph = (w - 0.035) / 0.062
    tube = (np.sin(math.pi * ph) ** 2 + 0.012) ** 0.3
    R = R + k * (0.0085 * tube - 0.004)
    R += k * 0.0011 * np.sin(a * 9 + 3 * np.sin(y * 45)) * (1 - tube) * 2.2 + k * 0.0016 * np.sin(a * 5 + y * 60 + 1) * tube
    d = (r - R) * 0.8
    d = smax(d, 0.024 - y, 0.003); d = smax(d, y - L, 0.004)
    return d
def hem(p):
    y = p[:, 1]; a = np.arctan2(p[:, 2], p[:, 0]); r = np.hypot(p[:, 0], p[:, 2])
    R = 0.0462 + 0.05 * np.clip(y - 0.012, 0, 1) + 0.0010 * np.sin(np.clip(y / 0.034, 0, 1) * math.pi)
    d = smax(np.abs(r - R + 0.00035 * np.sin(a * 74)) - 0.0026, np.abs(y - 0.016) - 0.0175, 0.005)
    return d

# ---- surface nets, then Newton steps onto the surface; the normal is the field's gradient
def grad(f, P, e=2e-4):
    g = np.stack([f(P + e * np.eye(3)[k]) - f(P - e * np.eye(3)[k]) for k in range(3)], 1) / (2 * e)
    return g
def mesh(f, lo, hi, h):
    n = np.ceil((np.array(hi) - lo) / h).astype(int) + 1
    ax = [lo[k] + h * np.arange(n[k]) for k in range(3)]
    G = np.stack(np.meshgrid(*ax, indexing='ij'), -1).reshape(-1, 3)
    F = np.concatenate([f(c) for c in np.array_split(G, max(1, len(G) // 200000))]).reshape(n)
    S = F < 0
    cs = [S[i:n[0] - 1 + i, j:n[1] - 1 + j, k:n[2] - 1 + k] for i in (0, 1) for j in (0, 1) for k in (0, 1)]
    cnt = sum(c.astype(int) for c in cs); act = (cnt > 0) & (cnt < 8)
    idx = -np.ones(act.shape, int); idx[act] = np.arange(act.sum())
    P = np.argwhere(act).astype(float); acc = np.zeros_like(P); num = np.zeros(len(P)); I = np.argwhere(act)
    for axis in range(3):
        o = [k for k in range(3) if k != axis]
        for u in (0, 1):
            for v in (0, 1):
                a = I.copy(); a[:, o[0]] += u; a[:, o[1]] += v; b = a.copy(); b[:, axis] += 1
                fa, fb = F[tuple(a.T)], F[tuple(b.T)]; x = (fa < 0) != (fb < 0)
                t = np.where(x, fa / np.where(x, fa - fb, 1), 0); q = a.astype(float); q[:, axis] += t
                acc[x] += q[x]; num[x] += 1
    P = lo + h * acc / num[:, None]
    T = []
    for axis in range(3):
        o = [(axis + 1) % 3, (axis + 2) % 3]
        a = S[tuple(slice(0, n[k] - 1) if k == axis else slice(1, n[k] - 1) for k in range(3))]
        b = S[tuple(slice(1, n[k]) if k == axis else slice(1, n[k] - 1) for k in range(3))]
        E = np.argwhere(a != b); E[:, o[0]] += 1; E[:, o[1]] += 1
        def at(u, v):
            q = E.copy(); q[:, o[0]] -= u; q[:, o[1]] -= v; return idx[tuple(q.T)]
        q0, q1, q2, q3 = at(0, 0), at(1, 0), at(1, 1), at(0, 1)
        T += [np.stack([q0, q1, q2], 1), np.stack([q0, q2, q3], 1)]
    T = np.concatenate(T)
    for _ in range(3):
        g = grad(f, P); d = f(P); step = d / np.maximum((g * g).sum(1), 0.05); P -= np.clip(step, -h * 0.5, h * 0.5)[:, None] * g
    N = grad(f, P, 4e-4); N /= np.maximum(np.linalg.norm(N, axis=1), 1e-9)[:, None]
    c = np.einsum('ij,ij->i', np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]), N[T].sum(1)); T[c < 0] = T[c < 0][:, ::-1]
    return P, N, T
def ao(P, N, fs, reach):
    o = np.zeros(len(P))
    for k in range(1, 6):
        s = reach * k / 5; q = P + N * s; d = np.min([f(q) for f in fs], 0); o += np.clip(s - d, 0, s) / s * 0.75 ** k
    return np.clip(1 - 0.62 * o, 0.22, 1)

# ---- stitches: short threads lying on the surface along a line
def stitches(f, line, n, lift=0.0004, ln=0.0026, r=0.00042):
    P, N, T = [], [], []
    line = np.array(line, float); seg = np.linalg.norm(np.diff(line, axis=0), axis=1); cum = np.r_[0, np.cumsum(seg)]
    for i in range(n):
        q = np.array([[np.interp((i + t) / n * cum[-1], cum, line[:, k]) for k in range(3)] for t in (0.18, 0.72)])
        for _ in range(8): q -= np.clip(f(q), -0.002, 0.002)[:, None] * grad(f, q)
        nn = grad(f, q); nn /= np.linalg.norm(nn, axis=1)[:, None]
        a, b = q + nn * lift; d = b - a; l = np.linalg.norm(d)
        if l < 1e-4 or l > 0.008: continue
        d /= l; up = nn.mean(0); up -= d * (up @ d); up /= np.linalg.norm(up); sd = np.cross(d, up); o = len(P)
        for t, k in ((0, 0.25), (0.18, 1), (0.82, 1), (1, 0.25)):
            for j in range(6):
                g = 2 * math.pi * j / 6; v = up * math.cos(g) + sd * math.sin(g); P.append(a + d * l * t + v * r * k); N.append(v)
        for k in range(3):
            for j in range(6):
                u, w = o + k * 6 + j, o + k * 6 + (j + 1) % 6; T += [(u, w, u + 6), (w, w + 6, u + 6)]
    P, N, T = np.array(P), np.array(N), np.array(T)
    c = np.einsum('ij,ij->i', np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]), N[T].sum(1)); T[c < 0] = T[c < 0][:, ::-1]
    return P, N, T
def merge(ms):
    o, P, N, T = 0, [], [], []
    for p, n, t in ms: P.append(p); N.append(n); T.append(t + o); o += len(p)
    return np.concatenate(P), np.concatenate(N), np.concatenate(T)

# ---- the grain: tiling height fields -> normal maps
def png(h, depth):
    import io
    from PIL import Image
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * depth; gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * depth
    n = np.stack([-gx, gy, np.ones_like(h)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)
    b = io.BytesIO(); Image.fromarray(((n * 0.5 + 0.5) * 255).round().astype('u1')).save(b, 'PNG', optimize=True); return b.getvalue()
def leather(S=256, n=420):
    rng = np.random.default_rng(7); c = rng.random((n, 2)) * S; y, x = np.mgrid[0:S, 0:S]
    d1 = np.full((S, S), 1e9); d2 = d1.copy()
    for cx, cy in c:
        dx = (x - cx + S / 2) % S - S / 2; dy = (y - cy + S / 2) % S - S / 2; d = np.hypot(dx, dy); m = d < d1
        d2 = np.where(m, d1, np.minimum(d2, d)); d1 = np.where(m, d, d1)
    return np.clip((d2 - d1) / 5, 0, 1) ** 0.6
def weave(S=128, k=16):
    y, x = np.mgrid[0:S, 0:S] / S * k; a = np.abs(np.sin(math.pi * x)); b = np.abs(np.sin(math.pi * y)); over = (np.floor(x) + np.floor(y)) % 2
    return np.where(over > 0, a ** 0.5 * (0.6 + 0.4 * b), b ** 0.5 * (0.6 + 0.4 * a))
def knit(S=128, k=8):
    y, x = np.mgrid[0:S, 0:S] / S * k; u = x % 1; v = (y + np.abs(u - 0.5) * 0.9) % 1
    return np.sin(math.pi * v) ** 0.6 * np.sin(math.pi * ((u * 2) % 1)) ** 0.4
GRAIN = {'leather': (lambda: png(leather(), 1.5), 0.030), 'weave': (lambda: png(weave(), 0.9), 0.016), 'knit': (lambda: png(knit(), 1.2), 0.022)}

def boxuv(P, N, T, size):
    """a corner per (vertex, main direction of its face)"""
    ax = np.abs(N[T].sum(1)).argmax(1); key = T + len(P) * ax[:, None]
    u, inv = np.unique(key.ravel(), return_inverse=True); v, a = u % len(P), u // len(P)
    q = P[v]; uv = np.where((a == 0)[:, None], q[:, [2, 1]], np.where((a == 1)[:, None], q[:, [0, 2]], q[:, [0, 1]])) / size
    return v, uv, inv.reshape(-1, 3)

def write(name, parts):
    bin_, views, acc, prims, mats, tris = b'', [], [], [], [], 0
    def put(a, target, typ, ct, mm=False):
        nonlocal bin_
        bin_ += b'\0' * (-len(bin_) % 4)
        views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': a.nbytes, 'target': target}); bin_ += a.tobytes()
        d = {'bufferView': len(views) - 1, 'componentType': ct, 'count': len(a) if typ != 'SCALAR' else a.size, 'type': typ}
        if mm: d['min'] = a.min(0).tolist(); d['max'] = a.max(0).tolist()
        acc.append(d); return len(acc) - 1
    images, texs = [], []; seen = {}
    for m, (mn, hexc, rough, (P, N, T), o, gr) in enumerate(parts):
        lin = [((int(hexc[i:i + 2], 16) / 255 + 0.055) / 1.055) ** 2.4 for i in (1, 3, 5)]
        mats.append({'name': mn, 'pbrMetallicRoughness': {'baseColorFactor': lin + [1], 'roughnessFactor': rough, 'metallicFactor': 0}})
        v, uv, T = boxuv(P, N, T, GRAIN[gr][1] if gr else 1); P, N = P[v], N[v] * o[v][:, None]; uv = uv.astype('<f4'); tris += len(T)
        if gr:
            if gr not in seen:
                b = GRAIN[gr][0](); bin_ += b'\0' * (-len(bin_) % 4); views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': len(b)}); bin_ += b
                seen[gr] = len(texs); images.append({'bufferView': len(views) - 1, 'mimeType': 'image/png'}); texs.append({'source': len(images) - 1, 'sampler': 0})
            mats[-1]['normalTexture'] = {'index': seen[gr]}
        prims.append({'attributes': {'POSITION': put(P.astype('<f4'), 34962, 'VEC3', 5126, True), 'NORMAL': put(N.astype('<f4'), 34962, 'VEC3', 5126), 'TEXCOORD_0': put(uv, 34962, 'VEC2', 5126)},
                      'indices': put(T.astype('<u4').ravel(), 34963, 'SCALAR', 5125), 'material': m})
    bin_ += b'\0' * (-len(bin_) % 4)
    g = {'asset': {'version': '2.0', 'generator': 'tools/gear/fp_glove.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'name': name, 'mesh': 0}], 'meshes': [{'primitives': prims}],
         'materials': mats, **({'images': images, 'textures': texs, 'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}]} if images else {}), 'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': len(bin_)}]}
    j = json.dumps(g, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'public', 'models', name + '.glb')
    open(out, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(j) + len(bin_)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(bin_), b'BIN\0') + bin_)
    print(name, tris, 'triangles', os.path.getsize(out) // 1024, 'KB')

def make_hand(name):
    lo, hi = V(-0.065, -0.075, -0.19), V(0.085, 0.085, 0.105 if OPEN else 0.075)
    fs = [glove, guard]
    parts = []
    for mn, col, ro, f, h, gr in (('glove', '#23262b', 0.66, glove, 0.0022, 'leather'), ('guard', '#3a3f47', 0.45, guard, 0.0014, None)):
        M = mesh(f, lo, hi, h); parts.append((mn, col, ro, M, ao(M[0], M[1], fs, 0.014), gr))
    seam = [V(0.010, 0.040, -0.074), V(0.004, 0.056, -0.052), V(-0.004, 0.064, -0.028), V(-0.006, 0.066, 0.000), V(-0.009, 0.060, 0.026)] if OPEN else [V(0.010, 0.040, -0.074), V(0.000, 0.052, -0.056), V(-0.016, 0.059, -0.038), V(-0.032, 0.057, -0.016), V(-0.044, 0.050, 0.002)]
    # the thread: round the guard, along both edges of the strap, down the thumb's seam
    solid = lambda p: np.minimum(glove(p), guard(p))
    edge = [V(0.05, y, z) for y, z in ((-0.0315, 0.012), (0.033, 0.012), (0.0335, -0.018), (0.031, -0.036), (-0.028, -0.036), (-0.0315, -0.018), (-0.0315, 0.012))]
    st = [stitches(solid, edge, 58)]
    st.append(stitches(glove, seam, 22))
    M = merge(st); parts.append(('stitch', '#c9ccd1', 0.8, M, np.full(len(M[0]), 0.9), None))
    write(name, parts)

def make_sleeve():
    lo, hi = V(-0.095, -0.055, -0.095), V(0.095, L + 0.012, 0.095)
    parts = []
    for mn, col, ro, f, h, gr in (('sleeve', '#1f6fd1', 0.7, sleeve, 0.0042, 'weave'), ('hem', '#16181c', 0.9, hem, 0.0017, 'knit'), ('knit', '#1a1c20', 0.95, cuff, 0.0019, 'knit'), ('strap', '#e8641e', 0.6, strap, 0.0015, 'weave')):
        M = mesh(f, lo, V(0.095, 0.05, 0.095) if mn != 'sleeve' else hi, h); parts.append((mn, col, ro, M, ao(M[0], M[1], [sleeve, hem, cuff, strap], 0.02), gr))
    M = merge([stitches(strap, [V(math.cos(a) * 0.041, ds - JOINT, -math.sin(a) * 0.041) for a in np.linspace(-1.9, 2.4, 60)], 46) for ds in (0.0105, 0.0275)])
    parts.append(('stitch', '#c9ccd1', 0.8, M, np.full(len(M[0]), 0.9), None))
    write('fp_sleeve', parts)

if __name__ == '__main__':   # (python3 fp_glove.py [fp_glove] [fp_sleeve] [fp_hand]: all of them without a name)
    want = sys.argv[1:] or ['fp_glove', 'fp_sleeve', 'fp_hand']
    if 'fp_glove' in want: make_hand('fp_glove')
    if 'fp_sleeve' in want: make_sleeve()
    if 'fp_hand' in want: at_ease(); make_hand('fp_hand')

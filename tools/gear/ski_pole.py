#!/usr/bin/env python3
"""The ski pole (public/models/ski_pole.glb), modelled by hand: a slim tapered aluminium shaft, an ergonomic rubber grip
with finger grooves and a flared head, a strap, a flat six-spoke powder basket and a carbide tip. 1.25 m, the tip at
y = 0; both games fit it by its height and hold it 8 cm below the top.   python3 tools/gear/ski_pole.py"""
import json, math, os, struct
import numpy as np

H = 1.25
mats, parts = [], {}
def mat(name, hexc, rough, metal):
    c = [int(hexc[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    lin = [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c]
    mats.append({'name': name, 'pbrMetallicRoughness': {'baseColorFactor': lin + [1], 'roughnessFactor': rough, 'metallicFactor': metal}})
    parts[len(mats) - 1] = ([], [], [])
    return len(mats) - 1
SHAFT = mat('shaft', '#d9dee4', 0.32, 0.45)
DARK = mat('graphite', '#22262b', 0.42, 0.25)
RUBBER = mat('rubber', '#17191c', 0.78, 0.0)
ACC = mat('accent', '#e8641e', 0.45, 0.0)
STEEL = mat('steel', '#9aa1a8', 0.3, 0.9)

def add(m, P, N, I):
    p, n, i = parts[m]; o = sum(len(x) for x in p)
    p.append(np.asarray(P, float)); n.append(np.asarray(N, float)); i.append(np.asarray(I, int) + o)

def lathe(m, prof, seg=20, sx=1.0, sz=1.0, zoff=None):
    """prof: [(y, r)] from the bottom up; sx / sz squash the section; zoff(y): the axis' offset"""
    P, N, I = [], [], []
    prof = list(prof); n = len(prof)
    for k, (y, r) in enumerate(prof):
        y0, r0 = prof[max(0, k - 1)]; y1, r1 = prof[min(n - 1, k + 1)]
        ny, nr = -(r1 - r0), (y1 - y0); L = math.hypot(ny, nr) or 1
        for s in range(seg + 1):
            a = 2 * math.pi * s / seg; c, d = math.cos(a), math.sin(a)
            P.append((c * r * sx, y, d * r * sz + (zoff(y) if zoff else 0)))
            v = np.array((c * nr / L / sx, ny / L, d * nr / L / sz)); N.append(v / np.linalg.norm(v))
    for k in range(n - 1):
        for s in range(seg):
            a = k * (seg + 1) + s; b = a + seg + 1
            I += [a, b, a + 1, a + 1, b, b + 1]
    add(m, P, N, I)

def tube(m, pts, w, t, seg=10, closed=False):
    """a flat band / rod along pts: w across (x), t thick"""
    pts = np.asarray(pts, float); n = len(pts); P, N, I = [], [], []
    for k in range(n):
        a = pts[(k - 1) % n] if closed or k else pts[k]; b = pts[(k + 1) % n] if closed or k < n - 1 else pts[k]
        d = (b - a) / np.linalg.norm(b - a)
        side = np.cross(d, (1, 0, 0)) if abs(d[0]) < 0.9 else np.cross(d, (0, 1, 0)); side /= np.linalg.norm(side)
        wide = np.cross(side, d)
        for s in range(seg):
            q = 2 * math.pi * s / seg; c, e = math.cos(q), math.sin(q)
            P.append(pts[k] + wide * c * w / 2 + side * e * t / 2); v = wide * c / w + side * e / t; N.append(v / np.linalg.norm(v))
    for k in range(n if closed else n - 1):
        for s in range(seg):
            a = k * seg + s; b = ((k + 1) % n) * seg + s; a2 = k * seg + (s + 1) % seg; b2 = ((k + 1) % n) * seg + (s + 1) % seg
            I += [a, a2, b, a2, b2, b]
    add(m, P, N, I)

# the shaft: 9 mm under the grip, 5 mm at the basket; a graphite lower half, two rings
r = lambda y: 0.0052 + (0.0088 - 0.0052) * min(1, max(0, (y - 0.07) / 0.85))
lathe(DARK, [(y, r(y)) for y in (0.035, 0.2, 0.4)])
lathe(ACC, [(0.4, r(0.4)), (0.4001, r(0.4) + 0.0004), (0.414, r(0.414) + 0.0004), (0.4141, r(0.414))])
lathe(SHAFT, [(y, r(y)) for y in (0.4141, 0.7, 0.95, 1.115)])
lathe(DARK, [(0.86, r(0.86)), (0.8601, r(0.86) + 0.0004), (0.93, r(0.93) + 0.0004), (0.9301, r(0.93))])
# the tip
lathe(STEEL, [(0.0, 0.0008), (0.004, 0.0022), (0.02, 0.0035), (0.036, 0.0052)], 12)
# the basket: a hub, a rim 9 cm across, six spokes, dished a little upward
lathe(RUBBER, [(0.055, 0.0055), (0.056, 0.0095), (0.074, 0.0088), (0.088, 0.006)], 16)
R, yb = 0.044, 0.069
tube(RUBBER, [(math.cos(a) * R, yb, math.sin(a) * R) for a in np.linspace(0, 2 * math.pi, 28, endpoint=False)], 0.006, 0.0042, 8, True)
for k in range(6):
    a = k * math.pi / 3
    tube(RUBBER, [(math.cos(a) * q, 0.0625 + (yb - 0.0625) * (q - 0.006) / (R - 0.006), math.sin(a) * q) for q in (0.006, 0.02, 0.034, R)], 0.007, 0.0032, 6)
# the grip: 13 cm of rubber leaning a touch forward, four finger grooves in front, a flared rounded head
def gr(y):
    u = (y - 1.105) / 0.145
    base = 0.0125 + 0.0025 * math.sin(math.pi * min(1, u * 1.3)) - 0.0011 * (0.5 + 0.5 * math.cos((y - 1.123) / 0.0225 * 2 * math.pi)) * (1 if 0.1 < u < 0.72 else 0)
    if u > 0.74: base += 0.0062 * math.sin(min(1, (u - 0.74) / 0.17) * math.pi / 2)
    return base
ys = list(np.linspace(1.105, 1.236, 44))
prof = [(1.1045, 0.0092)] + [(y, gr(y)) for y in ys]
rt = gr(ys[-1]); prof += [(1.236 + 0.014 * math.sin(q), rt * math.cos(q)) for q in np.linspace(0.2, math.pi / 2, 8)]
lean = lambda y: 0.004 * ((y - 1.105) / 0.145) ** 2
lathe(RUBBER, prof, 24, 0.86, 1.08, lean)
lathe(ACC, [(1.099, 0.0091), (1.0991, 0.0118), (1.1045, 0.0122), (1.1052, 0.009)], 20)
yq = 1.2385; rq = rt * math.cos(math.asin(min(1, (yq - 1.236) / 0.014)))
lathe(ACC, [(yq - 0.0022, rq + 0.0002), (yq, rq + 0.0009), (yq + 0.0022, rq - 0.0001)], 24, 0.86, 1.08, lean)
# the strap: a loop off the back of the head
loop = [(0, 1.228, -0.012), (0, 1.226, -0.026), (0, 1.205, -0.037), (0, 1.17, -0.041), (0, 1.135, -0.038), (0, 1.112, -0.029), (0, 1.118, -0.021), (0, 1.15, -0.024), (0, 1.185, -0.025), (0, 1.213, -0.019)]
tube(RUBBER, loop, 0.013, 0.0022, 8)
# (the games centre the pole by its bounds: an unseen speck keeps them symmetrical about the shaft)
add(RUBBER, [(-0.0471, 1.2, 0.0471), (-0.0471, 1.2, 0.0471), (0.0471, 1.2, -0.0471)], [(0, 1, 0)] * 3, [0, 1, 2])

bin_, views, acc, prims = b'', [], [], []
def put(a, target, typ, ct, mm=False):
    global bin_
    while len(bin_) % 4: bin_ += b'\0'
    views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': a.nbytes, 'target': target}); bin_ += a.tobytes()
    d = {'bufferView': len(views) - 1, 'componentType': ct, 'count': len(a) if typ != 'SCALAR' else a.size, 'type': typ}
    if mm: d['min'] = a.min(0).tolist(); d['max'] = a.max(0).tolist()
    acc.append(d); return len(acc) - 1
tris = 0
for m, (p, n, i) in parts.items():
    P = np.concatenate(p).astype('<f4'); N = np.concatenate(n).astype('<f4'); I = np.concatenate(i)
    # every triangle wound to face the way its normals do
    T = I.reshape(-1, 3); f = np.einsum('ij,ij->i', np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]), N[T].sum(1)); T[f < 0] = T[f < 0][:, ::-1]
    tris += len(T)
    prims.append({'attributes': {'POSITION': put(P, 34962, 'VEC3', 5126, True), 'NORMAL': put(N, 34962, 'VEC3', 5126)}, 'indices': put(T.astype('<u2').ravel(), 34963, 'SCALAR', 5123), 'material': m})
while len(bin_) % 4: bin_ += b'\0'
g = {'asset': {'version': '2.0', 'generator': 'tools/gear/ski_pole.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'name': 'ski_pole', 'mesh': 0}], 'meshes': [{'name': 'ski_pole', 'primitives': prims}],
     'materials': mats, 'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': len(bin_)}]}
j = json.dumps(g, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
out = os.path.join(os.path.dirname(__file__), '..', '..', 'public', 'models', 'ski_pole.glb')
open(out, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(j) + len(bin_)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(bin_), b'BIN\0') + bin_)
P = np.concatenate([np.concatenate(p) for p, _, _ in parts.values()])
print('ski_pole.glb', tris, 'triangles', os.path.getsize(out), 'bytes', P.min(0).round(4), P.max(0).round(4))

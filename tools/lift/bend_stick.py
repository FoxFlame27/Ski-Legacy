#!/usr/bin/env python3
"""The button lift's stick (public/models/lift/drag_seat.glb) bent anew.

   python3 tools/lift/bend_stick.py <in.glb> <out.glb> [bend in degrees] [corner to disc, m]

Its lower end was only 0.205 m long and bent by 37 degrees: with the disc behind your legs there was no room for the
rod in between them, so the disc hung down at the knees and went right through both legs. Everything keeps its own
shape: each vertex goes with its place along the middle line of the rod (from the disc's end), only that line changes.
The length down the straight part (STICK, native/src/world/drag_gear.h) stays; the new HOOK is printed."""
import json, struct, sys
import numpy as np

src, dst = sys.argv[1:3]
BEND = np.radians(float(sys.argv[3]) if len(sys.argv) > 3 else 42.0)
END = float(sys.argv[4]) if len(sys.argv) > 4 else 0.33
STICK = 1.2445

b = open(src, 'rb').read()
n = struct.unpack('<I', b[12:16])[0]
j = json.loads(b[20:20 + n])
D = 20 + n + 8
prim = j['meshes'][0]['primitives'][0]


def read(i):
    a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]
    c = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]; t = {5126: '<f4', 5123: '<u2', 5125: '<u4'}[a['componentType']]
    assert not v.get('byteStride') or v['byteStride'] == c * int(t[2])
    return np.frombuffer(b, t, a['count'] * c, D + v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, c).astype(float)


P, N, U = (read(prim['attributes'][k]) for k in ('POSITION', 'NORMAL', 'TEXCOORD_0'))
F = read(prim['indices']).astype(int).reshape(-1, 3)


class Line:
    """The rod's middle line in its y-z plane: down, an arc, straight on to the disc."""
    def __init__(s, corner, end, bend, tangent):
        r = tangent / np.tan(bend / 2)
        s.a = corner - tangent; s.arc = r * bend; s.r = r; s.bend = bend; s.long = s.a + s.arc + end - tangent

    def at(s, u):   # (y, z) and the angle it has turned there
        u = np.asarray(u, float); k = np.clip((u - s.a) / s.arc, 0, 1) * s.bend; o = np.maximum(0, u - s.a - s.arc)
        return -np.minimum(u, s.a) - s.r * np.sin(k) - o * np.cos(k), -s.r * (1 - np.cos(k)) - o * np.sin(k), k

    def of(s, p):   # the place on the line next to each point
        g = np.linspace(-0.05, s.long + 0.08, 5400); y, z, _ = s.at(g); out = np.empty(len(p))
        for i in range(0, len(p), 500):
            q = p[i:i + 500]; out[i:i + 500] = g[((q[:, 1, None] - y) ** 2 + (q[:, 2, None] - z) ** 2).argmin(1)]
        return out


HOOK0, TILT0 = 0.1237, np.arctan2(0.605, 0.796)
corner0 = STICK - HOOK0 / np.tan(TILT0)
old = Line(corner0, HOOK0 / np.sin(TILT0), TILT0, 0.064)
new = Line(STICK - END * np.cos(BEND), END, BEND, 0.090)

# the rod gets rings where it bends now: cut along planes across it
cut = np.arange(0.70, 1.0170, 0.0125)
y = -P[F][:, :, 1]
x = np.where((y.min(1) < cut[0]) & (y.max(1) > cut[-1]) & (np.abs(P[F][:, :, 2]).max(1) < 0.03))[0]
P, N, U, more, made = list(P), list(N), list(U), [], {}


def mid(p, q, c):   # the point of the edge p q on the plane at c, the same one for both triangles beside it
    k = (min(p, q), max(p, q), c)
    if k not in made:
        t = (c + P[k[0]][1]) / (P[k[0]][1] - P[k[1]][1]); m = N[k[0]] * (1 - t) + N[k[1]] * t
        P.append(P[k[0]] * (1 - t) + P[k[1]] * t); N.append(m / np.linalg.norm(m)); U.append(U[k[0]] * (1 - t) + U[k[1]] * t); made[k] = len(P) - 1
    return made[k]


def fan(q): more.extend([q[0], q[i], q[i + 1]] for i in range(1, len(q) - 1))


for f in F[x]:
    # (cut on the triangle's own long edges, so that both sides of an edge get the very same points)
    rows = [[] for _ in range(len(cut) + 1)]; below = lambda i, c: -P[i][1] > c
    for i in range(3):
        p, q = int(f[i]), int(f[(i + 1) % 3]); rows[sum(below(p, c) for c in cut)].append(p)
        hit = [(k, c) for k, c in enumerate(cut) if below(p, c) != below(q, c)]
        for k, c in (hit if below(q, cut[0]) and not below(p, cut[0]) else hit[::-1]):
            m = mid(p, q, c)
            for r in ((k, k + 1) if not below(p, c) else (k + 1, k)): rows[r].append(m)
    for r in rows:
        if len(r) > 2: fan(r)
P, N, U = np.array(P), np.array(N), np.array(U)
keep = np.ones(len(F), bool); keep[x] = False; F = np.vstack([F[keep], np.array(more, int)])

u = old.of(P)
y0, z0, k0 = old.at(u)
tail = old.long - old.a
v = np.where(u > old.a, u - old.long + new.long, np.where(u > 0.3, 0.3 + (u - 0.3) * (new.long - tail - 0.3) / (old.a - 0.3), u))
y1, z1, k1 = new.at(v)
d = k1 - k0   # turned about x: down (-y) goes over to back (-z)
cs, sn = np.cos(d), np.sin(d)
turn = lambda y, z: (y * cs - z * sn, y * sn + z * cs)
oy, oz = turn(P[:, 1] - y0, P[:, 2] - z0)
Q = np.stack([P[:, 0], y1 + oy, z1 + oz], 1)
ny, nz = turn(N[:, 1], N[:, 2])
M = np.stack([N[:, 0], ny, nz], 1); M /= np.linalg.norm(M, axis=1, keepdims=True)

# written back: the pictures as they are
blob, views, acc = bytearray(), [], []
def put(raw, target=None):
    while len(blob) % 4: blob.append(0)
    views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(raw), **({'target': target} if target else {})}); blob.extend(raw); return len(views) - 1
for A, typ in ((Q, 'VEC3'), (M, 'VEC3'), (U, 'VEC2')):
    a = A.astype('<f4'); acc.append({'bufferView': put(a.tobytes(), 34962), 'componentType': 5126, 'count': len(a), 'type': typ, 'min': a.min(0).tolist(), 'max': a.max(0).tolist()})
big = len(Q) > 65535
acc.append({'bufferView': put(F.astype('<u4' if big else '<u2').tobytes(), 34963), 'componentType': 5125 if big else 5123, 'count': int(F.size), 'type': 'SCALAR'})
for im in j.get('images', []):
    w = j['bufferViews'][im['bufferView']]; o = D + w.get('byteOffset', 0); im['bufferView'] = put(b[o:o + w['byteLength']])
prim['attributes'] = {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}; prim['indices'] = 3
while len(blob) % 4: blob.append(0)
j['accessors'], j['bufferViews'], j['buffers'] = acc, views, [{'byteLength': len(blob)}]
t = json.dumps(j, separators=(',', ':')).encode(); t += b' ' * (-len(t) % 4)
open(dst, 'wb').write(b'glTF' + struct.pack('<II', 2, 28 + len(t) + len(blob)) + struct.pack('<I', len(t)) + b'JSON' + t + struct.pack('<I', len(blob)) + b'BIN\0' + bytes(blob))
e = np.array(new.at(new.long)[:2])
print('vertices', len(Q), 'triangles', len(F), 'disc at y %.4f z %.4f' % tuple(e), 'HOOK = %.4f' % -e[1], 'STICK = %.4f' % -e[0], 'lowest', Q.min(0).round(3), 'highest', Q.max(0).round(3))

"""Geometry kit for the hand-modelled village buildings: metres, y up, the front toward +z. Parts collect per material
and are written as one GLB with embedded, tiling textures (glTF 2.0, EXT_texture_webp). Everything is authored in local
frames (Kit.at): a facade is x right, y up, z out of the wall."""
import json
import struct
from contextlib import contextmanager
import numpy as np
import textures as tx

PI = np.pi


def T(x=0, y=0, z=0):
    m = np.eye(4); m[:3, 3] = (x, y, z); return m


def RY(a):
    c, s = np.cos(a), np.sin(a); m = np.eye(4); m[0, 0] = c; m[0, 2] = s; m[2, 0] = -s; m[2, 2] = c; return m


def RX(a):
    c, s = np.cos(a), np.sin(a); m = np.eye(4); m[1, 1] = c; m[1, 2] = -s; m[2, 1] = s; m[2, 2] = c; return m


def RZ(a):
    c, s = np.cos(a), np.sin(a); m = np.eye(4); m[0, 0] = c; m[0, 1] = -s; m[1, 0] = s; m[1, 1] = c; return m


def lin(h):
    """#rrggbb -> linear"""
    v = np.array([int(h[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return tuple(np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4))


# material: texture, metres per tile, tint (linear), roughness, metallic, options
MATS = {}


def mat(name, tex, tile, tint=(1, 1, 1), rough=.85, metal=0.0, nscale=1.0, turn=False, double=False, mask=False, lock=False):
    MATS[name] = dict(lock=lock, mask=mask, tex=tex, tile=tile, tint=tuple(float(min(1, c)) for c in tint), rough=rough, metal=metal, nscale=nscale, turn=turn, double=double)


def wtint(h, tex_mean=(.50, .425, .36)):
    """a wood tint that gives colour h on average over the neutral wood maps"""
    return tuple(min(1, a / b) for a, b in zip(lin(h), tex_mean))


mat('snow', 'snow', 3.2, rough=.82, nscale=.8)
mat('stone', 'stone', 2.3, rough=.9)
mat('ashlar', 'ashlar', 2.4, rough=.88)
mat('shingle', 'shingle', 1.7, wtint('#8a8078', (.33, .30, .27)), rough=.92)
mat('green', 'green', 1.1, rough=.9)
mat('glass', 'pane', 1, (.055, .085, .34), rough=.07)
for _k in ('bread', 'ski', 'gift', 'coat', 'cafe'): mat('show_' + _k, 'show_' + _k, 1, (.30, .32, .40), rough=.10)
mat('glassoff', 'white', 1, (.022, .032, .045), rough=.06)
mat('curtain', 'curtain', 1, (.60, .63, .88), rough=.95)
mat('lamp', 'pane', 1, (1, 1, 1), rough=.3)
mat('iron', 'white', 1, (.018, .018, .02), rough=.5, metal=.6)
mat('gold', 'white', 1, (.80, .52, .13), rough=.38, metal=.45)
mat('copper', 'white', 1, (.16, .36, .28), rough=.55, metal=.25)
mat('ice', 'white', 1, (.66, .80, .92), rough=.12)
mat('white', 'wood', 1.1, wtint('#efece4'), rough=.6)
mat('plaster', 'plaster', 3, lin('#fbf6ea'), rough=.93)


def locked(m):
    """materials whose faces the engine's distance copy must keep whole. Its simplifier (meshopt, 40 %) folds single
    panes, awnings and the walls round a window away: from afar one looked through the houses. An edge used twice in the
    same sense is non-manifold and never moved, so these faces are simply listed twice (the same pixels, a few hundred
    triangles)."""
    d = MATS[m]
    return d['lock'] or d['tex'] in ('pane', 'curtain', 'sign', 'plaster') or d['tex'].startswith('show_') or (d['tex'] == 'white' and d['metal'] == 0 and m != 'ice') or m in ('stone', 'logs') or m.endswith('_v')


class Kit:
    def __init__(self, name, seed=1):
        self.name = name; self.parts = {}; self.M = np.eye(4); self.r = np.random.default_rng(seed); self.extra = {}

    @contextmanager
    def at(self, *ms):
        old = self.M
        for m in ms: self.M = self.M @ m
        yield self
        self.M = old

    # ---- raw
    def add(self, m, P, N, UV, I):
        P = np.asarray(P, float).reshape(-1, 3); N = np.asarray(N, float).reshape(-1, 3)
        R = self.M[:3, :3]
        P = P @ R.T + self.M[:3, 3]; N = N @ R.T
        L = np.linalg.norm(N, axis=1, keepdims=True); N = N / np.maximum(L, 1e-9)
        a = self.parts.setdefault(m, [])
        a.append((P, N, np.asarray(UV, float).reshape(-1, 2), np.asarray(I, int).reshape(-1, 3)))

    def uvof(self, m, P, n, grain=None):
        """metres on the plane of normal n, u along `grain` (default: horizontal), scaled to the material's tile"""
        n = np.asarray(n, float); n = n / np.linalg.norm(n)
        if grain is None: grain = (1, 0, 0) if abs(n[0]) < .9 else (0, 0, 1)
        g = np.asarray(grain, float); g = g - n * g.dot(n)
        if np.linalg.norm(g) < 1e-4: g = np.array((0, 1, 0.)) - n * n[1]
        if np.linalg.norm(g) < 1e-4: g = np.array((0, 0, 1.)) - n * n[2]
        g /= np.linalg.norm(g); v = np.cross(n, g)
        if v[1] > 1e-6 or (abs(v[1]) <= 1e-6 and v.sum() > 0): v = -v   # (v runs down)
        d = MATS[m]
        P = np.asarray(P, float).reshape(-1, 3)
        uv = np.stack([P @ g, P @ v], 1) / d['tile']
        if d['turn']: uv = uv[:, ::-1]
        return uv

    def poly(self, m, pts, n=None, grain=None, uv=None, off=(0, 0)):
        """a convex polygon, counter-clockwise seen from its front"""
        P = np.asarray(pts, float)
        if n is None:
            n = np.zeros(3)
            for i in range(1, len(P) - 1): n = n + np.cross(P[i] - P[0], P[i + 1] - P[0])
        if np.linalg.norm(n) < 1e-10: return
        if uv is None: uv = self.uvof(m, P, n, grain) + np.asarray(off)
        I = [(0, i, i + 1) for i in range(1, len(P) - 1)]
        self.add(m, P, np.repeat([n], len(P), 0), uv, I)

    def quad(self, m, a, b, c, d, **k): self.poly(m, [a, b, c, d], **k)

    def box(self, m, x0, x1, y0, y1, z0, z1, grain=None, skip='', bev=0.0):
        """grain: 'x' 'y' 'z' (the long side by default); skip: faces left out (x X y Y z Z: the low / high side)"""
        if x1 < x0: x0, x1 = x1, x0
        if y1 < y0: y0, y1 = y1, y0
        if z1 < z0: z0, z1 = z1, z0
        dx, dy, dz = x1 - x0, y1 - y0, z1 - z0
        g = grain or 'xyz'[int(np.argmax([dx, dy, dz]))]
        G = {'x': (1, 0, 0), 'y': (0, 1, 0), 'z': (0, 0, 1)}[g]
        off = self.r.uniform(0, 1, 2)
        b = min(bev, dx * .3, dy * .3, dz * .3)
        if b <= 1e-4:
            F = {'Z': [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], 'z': [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)],
                 'X': [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], 'x': [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)],
                 'Y': [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)], 'y': [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)]}
            for f, q in F.items():
                if f not in skip: self.poly(m, q, grain=G, off=off)
            return
        lo, hi = np.array((x0, y0, z0)), np.array((x1, y1, z1))
        # chamfered: six faces, twelve edges, eight corners
        for ax in range(3):
            u, v = (ax + 1) % 3, (ax + 2) % 3
            for s in (0, 1):
                if 'xyzXYZ'[ax + 3 * s] in skip: continue
                q = []
                for (a, c) in ((0, 0), (1, 0), (1, 1), (0, 1)):
                    p = np.zeros(3); p[ax] = (lo, hi)[s][ax]; p[u] = (lo[u] + b, hi[u] - b)[a]; p[v] = (lo[v] + b, hi[v] - b)[c]; q.append(p)
                self.poly(m, q if s else q[::-1], grain=G, off=off)
            for su in (0, 1):
                for sv in (0, 1):
                    n = np.zeros(3); n[u] = 2 * su - 1; n[v] = 2 * sv - 1
                    A, B = np.zeros(3), np.zeros(3)
                    A[u] = (lo, hi)[su][u]; A[v] = (lo[v] + b, hi[v] - b)[sv]; B[v] = (lo, hi)[sv][v]; B[u] = (lo[u] + b, hi[u] - b)[su]
                    q = []
                    for w, base in ((lo[ax] + b, A), (hi[ax] - b, A), (hi[ax] - b, B), (lo[ax] + b, B)):
                        p = base.copy(); p[ax] = w; q.append(p)
                    if np.dot(np.cross(q[1] - q[0], q[2] - q[0]), n) < 0: q = q[::-1]
                    self.poly(m, q, grain=G, off=off)
        for c in range(8):
            s = np.array([(c >> k) & 1 for k in range(3)]); n = 2.0 * s - 1
            C = np.where(s, hi, lo); q = []
            for k in range(3):
                p = C - n * b; p[k] = C[k]; q.append(p)
            if np.dot(np.cross(q[1] - q[0], q[2] - q[0]), n) < 0: q = q[::-1]
            self.poly(m, q, grain=G, off=off)

    def beam(self, m, a, b, w, h, up=(0, 1, 0), bev=0.0, skip=''):
        """a bar from a to b, w wide, h tall (h along `up`)"""
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = b - a; L = np.linalg.norm(d); d /= L
        up = np.asarray(up, float); u = up - d * d.dot(up)
        if np.linalg.norm(u) < 1e-5: u = np.array((0, 0, 1.)) - d * d[2]
        u /= np.linalg.norm(u); s = np.cross(u, d)
        F = np.eye(4); F[:3, 0] = d; F[:3, 1] = u; F[:3, 2] = np.cross(d, u); F[:3, 3] = a
        with self.at(F): self.box(m, 0, L, -h / 2, h / 2, -w / 2, w / 2, grain='x', bev=bev, skip=skip)

    def prism(self, m, pts, z0, z1, side=None, caps='zZ', grain=None):
        """an outline (x, y; counter-clockwise, star-shaped about its mean or convex pieces via ears) between z0 and z1"""
        P = [np.array(p, float) for p in pts]
        area = sum(P[i][0] * P[(i + 1) % len(P)][1] - P[(i + 1) % len(P)][0] * P[i][1] for i in range(len(P)))
        if area < 0: P = P[::-1]
        tri = ears(P); A = np.array(P)
        off = self.r.uniform(0, 1, 2)
        for c, z, n in (('Z', z1, (0, 0, 1)), ('z', z0, (0, 0, -1))):
            if c not in caps: continue
            Q = np.column_stack([A, np.full(len(A), z)])
            I = tri if c == 'Z' else [t[::-1] for t in tri]
            self.add(m, Q, np.repeat([n], len(Q), 0), self.uvof(m, Q, n, grain) + off, I)
        for i in range(len(P)):
            a, b = P[i], P[(i + 1) % len(P)]
            self.quad(side or m, (*a, z1), (*a, z0), (*b, z0), (*b, z1), grain=(0, 0, 1) if grain is None else grain, off=off)

    def lathe(self, m, prof, seg=16, a0=0.0, flat=False):
        """a profile [(radius, y)...] from the bottom up, turned about y"""
        pr = np.asarray(prof, float); tile = MATS[m]['tile']
        for i in range(len(pr) - 1):
            (r0, y0), (r1, y1) = pr[i], pr[i + 1]
            n2 = np.array((y1 - y0, r0 - r1)); L = np.hypot(*n2)
            if L < 1e-9: continue
            n2 /= L
            def nn(j, side):
                if flat: return n2
                k = i + side; o = n2.copy()
                j2 = i - 1 if side == 0 else i + 1
                if 0 <= j2 < len(pr) - 1:
                    (a, b), (c, d) = pr[j2], pr[j2 + 1]; q = np.array((d - b, a - c)); ql = np.hypot(*q)
                    if ql > 1e-9 and (q / ql).dot(n2) > .6: o = o + q / ql
                return o / np.linalg.norm(o)
            na, nb = nn(0, 0), nn(0, 1)
            P, Nn, UV, I = [], [], [], []
            for s in range(seg + 1):
                t = a0 + 2 * PI * s / seg; c, q = np.sin(t), np.cos(t)
                P += [(r0 * c, y0, r0 * q), (r1 * c, y1, r1 * q)]
                if flat:
                    pass
                Nn += [(na[0] * c, na[1], na[0] * q), (nb[0] * c, nb[1], nb[0] * q)]
                UV += [(t * max(r0, r1) / tile, -y0 / tile), (t * max(r0, r1) / tile, -y1 / tile)]
                if s: k = 2 * s; I += [(k - 2, k, k + 1), (k - 2, k + 1, k - 1)]
            self.add(m, P, Nn, UV, I)

    def pyramid(self, m, r, y0, y1, seg=8, a0=0.0, r1=0.0):
        """a faceted spire / cone with flat sides"""
        for s in range(seg):
            a, b = a0 + 2 * PI * s / seg, a0 + 2 * PI * (s + 1) / seg
            p = lambda R, t, y: (R * np.sin(t), y, R * np.cos(t))
            if r1 > 0: self.quad(m, p(r, a, y0), p(r, b, y0), p(r1, b, y1), p(r1, a, y1))
            else: self.poly(m, [p(r, a, y0), p(r, b, y0), (0, y1, 0)])

    # ---- snow
    def sheet(self, m, X, Y, Z):
        """a smooth grid surface (rows, cols); its front is where (d/dcol x d/drow) points up"""
        P = np.stack([X, Y, Z], -1)
        du = np.gradient(P, axis=1); dv = np.gradient(P, axis=0)
        n = np.cross(dv, du); L = np.linalg.norm(n, axis=-1, keepdims=True); n = n / np.maximum(L, 1e-9)
        flip = n[..., 1].mean() < 0
        if flip: n = -n
        r, c = X.shape; I = []
        for i in range(r - 1):
            for j in range(c - 1):
                a, b, d, e = i * c + j, i * c + j + 1, (i + 1) * c + j, (i + 1) * c + j + 1
                I += [(a, b, e), (a, e, d)] if flip else [(a, e, b), (a, d, e)]
        t = MATS[m]['tile']
        arc = np.concatenate([np.zeros((1, c)), np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=-1), 0)], 0)
        aru = np.concatenate([np.zeros((r, 1)), np.cumsum(np.linalg.norm(np.diff(P, axis=1), axis=-1), 1)], 1)
        self.add(m, P.reshape(-1, 3), n.reshape(-1, 3), np.stack([aru, arc], -1).reshape(-1, 2) / t, I)

    def loaf(self, x0, x1, z0, z1, y, h, r=None, nx=None, m='snow', lite=False, amp=1.0):
        """a rounded cushion of snow lying on a ledge"""
        w, d = x1 - x0, z1 - z0
        r = r or min(w, d) * .45
        nx = nx or max(2, min(9, int(w / .7)))
        def ax(L, n):
            e = np.array([0, .3, 1.0] if lite else [0, .12, .42, 1.0]) * min(r, L * .48)
            mid = np.linspace(e[-1], L - e[-1], n + 1)[1:-1] if n > 1 else []
            return np.concatenate([e, mid, L - e[::-1]])
        a, b = ax(w, nx), ax(d, 1)
        A, B = np.meshgrid(a, b)
        E = np.minimum(np.minimum(A, w - A), np.minimum(B, d - B)) / min(r, w * .48, d * .48)
        E = np.clip(E, 0, 1)
        s = self.r.uniform(0, 9)
        H = h * np.sqrt(np.clip(1 - (1 - E) ** 2, 0, 1)) * (1 + amp * (.14 * np.sin(A * 1.7 + s) + .08 * np.sin(A * 4.1 + s * 2)))
        self.sheet(m, x0 + A, y - .008 + H, z0 + B)

    def icicles(self, a, b, n, lmax=.5, rmax=.028):
        a, b = np.asarray(a, float), np.asarray(b, float)
        for _ in range(n):
            t = self.r.uniform(.02, .98); p = a + (b - a) * t
            L = lmax * self.r.uniform(.2, 1) ** 1.6 + .06; r = rmax * (.5 + .5 * L / lmax)
            with self.at(T(*p)): self.lathe('ice', [(0.001, -L), (r * .55, -L * .5), (r, 0)], seg=5)

    # ---- output
    def bounds(self):
        A = np.concatenate([p[0] for v in self.parts.values() for p in v]); return A.min(0), A.max(0)

    def tris(self): return sum(len(p[3]) for v in self.parts.values() for p in v)

    def write(self, path, size):
        """scaled into `size` (x, y, z: the model units the layout expects), centred"""
        lo, hi = self.bounds(); ext = hi - lo
        k = np.asarray(size) / ext
        bin_ = bytearray(); views, acc, prims, mats, texs, imgs = [], [], [], [], [], []
        def view(b, target=None):
            while len(bin_) % 4: bin_.append(0)
            views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': len(b), **({'target': target} if target else {})}); bin_.extend(b); return len(views) - 1
        tcache = {}
        def tex(key, im, q):
            if key not in tcache:
                imgs.append({'mimeType': 'image/webp', 'bufferView': view(tx.webp(im, q))})
                texs.append({'sampler': 0, 'extensions': {'EXT_texture_webp': {'source': len(imgs) - 1}}}); tcache[key] = len(texs) - 1
            return tcache[key]
        for m, L in self.parts.items():
            d = MATS[m]
            P = np.concatenate([p[0] for p in L]); Nn = np.concatenate([p[1] for p in L]); U = np.concatenate([p[2] for p in L])
            o = 0; I = []
            for p in L: I.append(p[3] + o); o += len(p[0])
            I = np.concatenate(I)
            P = (P - (lo + hi) / 2) * k; Nn = Nn / k; Nn /= np.maximum(np.linalg.norm(Nn, axis=1, keepdims=True), 1e-9)
            tri = P[I]; ar = np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1); I = I[ar > 1e-12]
            # (shared vertices joined)
            V = np.concatenate([P, Nn, U], 1).astype('<f4')
            key = np.round(np.concatenate([P * 2e4, Nn * 200, U * 2000], 1)).astype(np.int64)
            _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
            V = V[first]; I = inv.reshape(-1)[I]
            if locked(m): I = np.concatenate([I, I])   # (see locked)
            used, inv2 = np.unique(I, return_inverse=True); V = V[used]; I = inv2.reshape(-1, 3)
            at = {}
            for nm, sl, ty in (('POSITION', slice(0, 3), 'VEC3'), ('NORMAL', slice(3, 6), 'VEC3'), ('TEXCOORD_0', slice(6, 8), 'VEC2')):
                a = np.ascontiguousarray(V[:, sl]); e = {'bufferView': view(a.tobytes(), 34962), 'componentType': 5126, 'count': len(a), 'type': ty}
                if nm == 'POSITION': e['min'] = [float(x) for x in a.min(0)]; e['max'] = [float(x) for x in a.max(0)]
                acc.append(e); at[nm] = len(acc) - 1
            big = len(V) > 65535
            acc.append({'bufferView': view(I.astype('<u4' if big else '<u2').tobytes(), 34963), 'componentType': 5125 if big else 5123, 'count': int(I.size), 'type': 'SCALAR'})
            c, nmap = self.extra[d['tex']] if d['tex'] in self.extra else tx.get(d['tex'])
            pbr = {'baseColorFactor': [*d['tint'], 1.0], 'metallicFactor': d['metal'], 'roughnessFactor': d['rough'], 'baseColorTexture': {'index': tex(d['tex'], c, 90)}}
            g = {'name': 'kit_' + m, 'pbrMetallicRoughness': pbr}
            if nmap is not None: g['normalTexture'] = {'index': tex(d['tex'] + '_n', nmap, 86), 'scale': d['nscale']}
            if d['double']: g['doubleSided'] = True
            if d['mask']: g['alphaMode'] = 'MASK'; g['alphaCutoff'] = .5
            mats.append(g); prims.append({'attributes': at, 'indices': len(acc) - 1, 'material': len(mats) - 1})
        J = {'asset': {'version': '2.0', 'generator': 'ski-legacy tools/buildings'}, 'extensionsUsed': ['EXT_texture_webp'], 'extensionsRequired': ['EXT_texture_webp'],
             'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0, 'name': self.name}], 'meshes': [{'name': self.name, 'primitives': prims}],
             'materials': mats, 'textures': texs, 'images': imgs, 'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
             'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': 0}]}
        while len(bin_) % 4: bin_.append(0)
        J['buffers'][0]['byteLength'] = len(bin_)
        j = json.dumps(J, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 12 + 8 + len(j) + 8 + len(bin_)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(bin_), b'BIN\0') + bytes(bin_))
        return ext, k, 12 + 16 + len(j) + len(bin_)


def ears(P):
    """triangles of a simple counter-clockwise outline"""
    idx = list(range(len(P))); out = []
    cr = lambda a, b, c: (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    guard = 0
    while len(idx) > 3 and guard < 4000:
        guard += 1; done = False
        for q in range(len(idx)):
            i, j, k = idx[q - 1], idx[q], idx[(q + 1) % len(idx)]
            if cr(P[i], P[j], P[k]) <= 1e-12: continue
            if any(cr(P[i], P[j], P[t]) >= -1e-12 and cr(P[j], P[k], P[t]) >= -1e-12 and cr(P[k], P[i], P[t]) >= -1e-12 for t in idx if t not in (i, j, k)): continue
            out.append((i, j, k)); idx.pop(q); done = True; break
        if not done: idx.pop(0)
    out.append(tuple(idx)); return out


def clip(poly, a, b, c):
    """the convex polygon where a x + b y <= c"""
    o = []
    for i in range(len(poly)):
        p, q = poly[i], poly[(i + 1) % len(poly)]
        dp, dq = a * p[0] + b * p[1] - c, a * q[0] + b * q[1] - c
        if dp <= 0: o.append(p)
        if dp * dq < 0: t = dp / (dp - dq); o.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return o

"""The modelled houses' windows at night: the panes of one window found (what lies within a few centimetres in one plane),
and each window given a number of its own in its UVs (u: 0..1, which windows are lit and how warm; v: 0 at the sill, 1 at
the head), which shaders.h (kind 12) reads. python3 tools/props/lit_panes.py public/models/village/<house>.glb ..."""
import json, struct, sys, zlib
import numpy as np

def components(P, T, reach):
    # triangles joined by shared (welded) points, then the pieces nearer than `reach` to each other joined to one window
    key = np.round(P / 0.002).astype(np.int64)
    _, w = np.unique(key, axis=0, return_inverse=True); w = w.reshape(-1)
    par = np.arange(w.max() + 1)
    def find(a):
        while par[a] != a: par[a] = par[par[a]]; a = par[a]
        return a
    for a, b, c in w[T]:
        ra, rb, rc = find(a), find(b), find(c); par[rb] = ra; par[find(rc)] = ra
    root = np.array([find(i) for i in range(len(par))])[w]
    ids, comp = np.unique(root, return_inverse=True); comp = comp.reshape(-1)
    lo = np.array([P[comp == i].min(0) for i in range(len(ids))]); hi = np.array([P[comp == i].max(0) for i in range(len(ids))])
    par = np.arange(len(ids))
    for i in range(len(ids)):
        gap = np.maximum(0, np.maximum(lo - hi[i], lo[i] - hi)).max(1)
        for j in np.nonzero(gap < reach)[0]:
            if j != i: par[find(j)] = find(i)
    root = np.array([find(i) for i in range(len(ids))])
    ids, win = np.unique(root, return_inverse=True)
    return win.reshape(-1)[comp], len(ids)

for f in sys.argv[1:]:
    b = open(f, 'rb').read()
    n = struct.unpack('<I', b[12:16])[0]
    J = json.loads(b[20:20 + n]); B = bytearray(b[20 + n + 8:])
    N = 0
    size = None
    for m in J['meshes']:
        for p in m['primitives']:
            if J['materials'][p['material']]['name'] != 'glass': continue
            def acc(i):
                a = J['accessors'][i]; v = J['bufferViews'][a['bufferView']]
                t = {5126: np.float32, 5125: np.uint32, 5123: np.uint16}[a['componentType']]
                k = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]
                st = v.get('byteStride', k * t().itemsize)
                return np.ndarray((a['count'], k), t, B, v.get('byteOffset', 0) + a.get('byteOffset', 0), (st, t().itemsize))
            P = acc(p['attributes']['POSITION']).astype(float); T = acc(p['indices']).reshape(-1, 3).astype(int); U = np.zeros((len(P), 2), np.float32)
            size = float((J['accessors'][p['attributes']['POSITION']]['max'][1]))
            scale = float(max(np.ptp(P, 0)))
            win, k = components(P, T, 0.0085 * scale)
            for i in range(k):
                s = win == i
                r = (zlib.crc32(f"{f.split('/')[-1]}{np.round(P[s].mean(0) / scale, 3).tolist()}".encode()) % 9973) / 9973
                y = P[s][:, 1]; U[s, 0] = 0.02 + 0.96 * r; U[s, 1] = (y - y.min()) / max(1e-6, np.ptp(y))
            N += k
            # (its own UVs: a new view at the end of the buffer, or over the ones an earlier run wrote)
            old = p['attributes'].get('TEXCOORD_0')
            if old is not None: acc(old)[:] = U
            else:
                while len(B) % 4: B.append(0)
                J['bufferViews'].append({'buffer': 0, 'byteOffset': len(B), 'byteLength': U.nbytes, 'target': 34962}); B += U.tobytes()
                J['accessors'].append({'bufferView': len(J['bufferViews']) - 1, 'componentType': 5126, 'count': len(U), 'type': 'VEC2'})
                p['attributes']['TEXCOORD_0'] = len(J['accessors']) - 1
    while len(B) % 4: B.append(0)
    J['buffers'][0]['byteLength'] = len(B)
    j = json.dumps(J, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
    open(f, 'wb').write(struct.pack('<III', 0x46546C67, 2, 28 + len(j) + len(B)) + struct.pack('<II', len(j), 0x4E4F534A) + j + struct.pack('<II', len(B), 0x004E4942) + bytes(B))
    print(f.split('/')[-1], N, 'windows, glass up to', round(size or 0, 2), 'of extent', round(scale, 2))

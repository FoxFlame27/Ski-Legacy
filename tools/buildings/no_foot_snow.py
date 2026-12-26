"""The low-poly snow strips the kit lays along a house's foot, taken out of the finished models: the game heaps real
drifts against every wall now (native/src/world/snow_drifts.cpp) and the strips stuck out of them like cut paper.
usage: no_foot_snow.py [--write] model.glb ...   (the strips' triangles become empty ones: nothing else in the file moves)"""
import json, struct, sys
import numpy as np

CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
write = '--write' in sys.argv
for path in [a for a in sys.argv[1:] if a != '--write']:
    b = bytearray(open(path, 'rb').read()); n = struct.unpack('<I', b[12:16])[0]; J = json.loads(b[20:20 + n]); base = 20 + n + 8
    if any('meshopt' in e or 'draco' in e for e in J.get('extensionsUsed', [])): print(path, 'packed, skipped'); continue
    def view(i, c):
        a = J['accessors'][i]; v = J['bufferViews'][a['bufferView']]; t = np.dtype(CT[a['componentType']])
        return np.ndarray((a['count'], c), t, b, base + v.get('byteOffset', 0) + a.get('byteOffset', 0), (v.get('byteStride', 0) or t.itemsize * c, t.itemsize)), (np.iinfo(t).max if a.get('normalized') else 1)
    pos = [(M, p) for M in J.get('meshes', []) for p in M['primitives']]
    y = []
    for M, p in pos: V, q = view(p['attributes']['POSITION'], 3); y += [V[:, 1].min() / q, V[:, 1].max() / q]
    lo, hi = min(y), max(y); gone = 0
    for M, p in pos:
        if J['materials'][p['material']].get('name') != 'kit_snow' or 'indices' not in p: continue
        V, q = view(p['attributes']['POSITION'], 3); I, _ = view(p['indices'], 1); T = I[:, 0].reshape(-1, 3)
        _, w = np.unique(np.round(V / q, 4), axis=0, return_inverse=True); w = w.ravel(); par = np.arange(w.max() + 1)
        def root(a):
            while par[a] != a: par[a] = par[par[a]]; a = par[a]
            return a
        for t in w[T]:
            r = [root(a) for a in t]; par[r[1]] = r[0]; par[root(r[2])] = r[0]
        comp = np.array([root(a) for a in w[T[:, 0]]])
        for c in np.unique(comp):
            k = comp == c; Y = (V[T[k].ravel(), 1] / q)
            if Y.min() - lo < .014 * (hi - lo) and Y.max() - lo < .115 * (hi - lo): T[k] = T[k][:, :1]; gone += int(k.sum())
    print(path.split('/')[-1], 'strips', gone, 'triangles')
    if write and gone: open(path, 'wb').write(b)

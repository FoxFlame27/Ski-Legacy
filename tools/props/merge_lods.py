"""Puts a model's levels of detail into one file: merge_lods.py out.glb full.glb lighter.glb lightest.glb ...
Per material one primitive, the levels' triangles one after the other, their index counts in extras.lods (what
native/src/engine/asset_manager.cpp reads)."""
import json, struct, sys
import numpy as np
CT = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}; NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
def load(path):
    b = open(path, 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; J = json.loads(b[20:20 + n]); bin_ = b[28 + n:]
    def acc(i):
        a = J['accessors'][i]; v = J['bufferViews'][a['bufferView']]; o = v.get('byteOffset', 0) + a.get('byteOffset', 0); k = NC[a['type']]; t = CT[a['componentType']]
        assert v.get('byteStride', 0) in (0, k * t().itemsize); return np.frombuffer(bin_, t, a['count'] * k, o).reshape(-1, k)
    out = {}
    for m in J['meshes']:
        for p in m['primitives']:
            q = p['attributes']; out[J['materials'][p['material']]['name']] = [acc(q['POSITION']), acc(q['NORMAL']), acc(q['TEXCOORD_0']) if 'TEXCOORD_0' in q else None, acc(p['indices'])[:, 0].astype(np.uint32)]
    return J, out
J, L0 = load(sys.argv[2]); levels = [L0] + [load(f)[1] for f in sys.argv[3:]]
blob, views, accs, prims = b'', [], [], []
def put(a, kind, target):
    global blob
    blob += b'\0' * (-len(blob) % 4); views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': a.nbytes, 'target': target}); blob += a.tobytes()
    d = {'bufferView': len(views) - 1, 'componentType': 5125 if a.dtype == np.uint32 else 5126, 'count': len(a), 'type': kind}
    if kind == 'VEC3' and len(accs) >= 0: d['min'] = [float(x) for x in a.min(0)]; d['max'] = [float(x) for x in a.max(0)]
    accs.append(d); return len(accs) - 1
for mi, m in enumerate(J['materials']):
    if m['name'] not in L0: continue
    P, N, U, I, cnt, base = [], [], [], [], [], 0
    for L in levels:
        p, n, u, i = L[m['name']]; P.append(p); N.append(n); U.append(u if u is not None else np.zeros((len(p), 2), np.float32)); I.append(i + base); base += len(p); cnt.append(len(i))
    prims.append({'attributes': {'POSITION': put(np.concatenate(P).astype(np.float32), 'VEC3', 34962), 'NORMAL': put(np.concatenate(N).astype(np.float32), 'VEC3', 34962), 'TEXCOORD_0': put(np.concatenate(U).astype(np.float32), 'VEC2', 34962)},
                  'indices': put(np.concatenate(I).astype(np.uint32), 'SCALAR', 34963), 'material': mi, 'extras': {'lods': [int(c) for c in cnt]}})
name = J['meshes'][0].get('name', 'model')
O = {'asset': {'version': '2.0', 'generator': 'tools/props/merge_lods.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0, 'name': name}], 'meshes': [{'name': name, 'primitives': prims}],
     'materials': J['materials'], 'accessors': accs, 'bufferViews': views, 'buffers': [{'byteLength': len(blob)}]}
for k in ('extensionsUsed',):
    if k in J: O[k] = J[k]
j = json.dumps(O, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4); blob += b'\0' * (-len(blob) % 4)
open(sys.argv[1], 'wb').write(struct.pack('<III', 0x46546C67, 2, 28 + len(j) + len(blob)) + struct.pack('<II', len(j), 0x4E4F534A) + j + struct.pack('<II', len(blob), 0x004E4942) + blob)
print([[c // 3 for c in p['extras']['lods']] for p in prims], len(blob) // 1024, 'kB')

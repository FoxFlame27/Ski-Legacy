"""The cabin's emergency-call box hung on the bare glass between two window posts: it goes onto the post beside it.
   python cabin_intercom.py public/models/lift/cabin.glb        (once; a second run finds nothing to move)"""
import json, os, struct, sys
import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
f = sys.argv[1]; b = bytearray(open(f, 'rb').read()); k = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + k]); base = 28 + k
p = j['meshes'][0]['primitives'][0]
def view(i, n, t):
    a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]; assert not v.get('byteStride') or v['byteStride'] == n * 4
    return np.frombuffer(b, t, a['count'] * n, base + v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, n)
P = view(p['attributes']['POSITION'], 3, '<f4'); ia = j['accessors'][p['indices']]; I = view(p['indices'], 1, {5125: '<u4', 5123: '<u2'}[ia['componentType']]).reshape(-1, 3).astype(int)
u, inv = np.unique(np.round(P, 4), axis=0, return_inverse=True); T = inv.ravel()[I]
_, l = connected_components(coo_matrix((np.ones(len(T) * 2), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), shape=(len(u), len(u))), False)
move = np.zeros(len(u), bool)
for c in np.unique(l):
    q = u[l == c]; lo, hi = q.min(0), q.max(0)
    if lo[0] > 0.91 and hi[0] < 1.04 and lo[1] > -2.0 and hi[1] < -1.69 and lo[2] > -0.1 and hi[2] < 0.1: move[l == c] = True
m = move[inv.ravel()]; print('corners moved', m.sum())
if m.any():
    P = P.copy(); P[m, 2] -= 0.31; a = j['accessors'][p['attributes']['POSITION']]; o = base + j['bufferViews'][a['bufferView']].get('byteOffset', 0) + a.get('byteOffset', 0)
    b[o:o + P.nbytes] = P.astype('<f4').tobytes(); open(f + '.new', 'wb').write(b); os.replace(f + '.new', f)

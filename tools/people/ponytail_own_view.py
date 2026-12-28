"""The woman's skier, seen through her own eyes: her long ponytail lies over the right shoulder, right in front of the eye.
ponytail_own_view.py <skier_blue_rigged.glb> <out.glb>
The hair and the jacket are one skin, so nothing lies under the hair. This puts jacket under it (the other shoulder's,
mirrored, a few mm deeper) and moves the ponytail's triangles to the end of the index list; extras.tail says how many
indices they are. The game leaves them out when you look out of this body (player/player_skier); everybody else sees her as before."""
import io, json, struct, sys
from collections import defaultdict
import numpy as np
from PIL import Image

b = open(sys.argv[1], 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; J = json.loads(b[20:20 + n]); B = b[20 + n + 8:]
DT = {5126: np.float32, 5123: np.uint16, 5125: np.uint32, 5121: np.uint8}; NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
def view(i): v = J['bufferViews'][i]; o = v.get('byteOffset', 0); return B[o:o + v['byteLength']]
def acc(i):
    a = J['accessors'][i]; v = J['bufferViews'][a['bufferView']]; t = np.dtype(DT[a['componentType']]); k = NC[a['type']]
    s = v.get('byteStride') or k * t.itemsize; o = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    r = np.frombuffer(B + b'\0' * s, np.uint8, s * a['count'], o).reshape(-1, s)[:, :k * t.itemsize]
    return np.frombuffer(r.tobytes(), t).reshape(-1, k)
pr = J['meshes'][0]['primitives'][0]
if 'tail' in pr.get('extras', {}): sys.exit('done already')
A = {k: acc(v) for k, v in pr['attributes'].items()}; P, U = A['POSITION'], A['TEXCOORD_0']; I = acc(pr['indices']).astype(np.uint32).reshape(-1, 3)
im = np.asarray(Image.open(io.BytesIO(view(J['images'][0]['bufferView']))).convert('RGB')) / 255.; H, W = im.shape[:2]
c = U[I].mean(1) % 1; col = im[(c[:, 1] * H).astype(int) % H, (c[:, 0] * W).astype(int) % W]; r, g, bl = col.T
w = np.unique(np.round(P * 2e4).astype(int), axis=0, return_inverse=True)[1].ravel(); T = w[I]; ct = P[I].mean(1)
E = defaultdict(list)
for i, t in enumerate(T):
    for x, y in ((0, 1), (1, 2), (2, 0)): E[tuple(sorted((t[x], t[y])))].append(i)
nb = [[] for _ in T]
for l in E.values():
    for x in l:
        for y in l:
            if x != y: nb[x].append(y)
# the ponytail: hair-coloured, before the right shoulder; and the strands of another shade among it
box = (ct[:, 0] > -.235) & (ct[:, 0] < -.03) & (ct[:, 1] > 1.18) & (ct[:, 1] < 1.60) & (ct[:, 2] > -.05)
tail = (r > .35) & (r > g * 1.25) & (g > bl * 1.15) & (r - bl > .2) & box
for _ in range(6):
    add = [i for i in np.where(~tail & box)[0] if nb[i] and (sum(tail[j] for j in nb[i]) >= 2 or (r[i] > bl[i] * 1.12 and any(tail[j] for j in nb[i])))]
    if not add: break
    tail[add] = True
tail |= box & (ct[:, 1] < 1.48) & (ct[:, 2] > .05) & (r > bl * .7)   # (jacket triangles with a strand painted on)
# the jacket for the hole: the other side's, mirrored
nr = np.cross(P[I[:, 1]] - P[I[:, 0]], P[I[:, 2]] - P[I[:, 0]]); nr /= np.linalg.norm(nr, axis=1)[:, None] + 1e-12
foot = ct[tail][:, :2]; blue = (bl > r * 1.6)
cand = np.where((ct[:, 0] > .02) & (ct[:, 1] > 1.12) & (ct[:, 1] < 1.52) & (ct[:, 2] > -.06) & blue & (nr[:, 2] > -.25))[0]
near = [i for i in cand if np.min(np.hypot(foot[:, 0] + ct[i, 0], foot[:, 1] - ct[i, 1])) < .04]
used = np.unique(I[near]); idx = {v: len(P) + k for k, v in enumerate(used)}
names = [J['nodes'][j]['name'] for j in J['skins'][0]['joints']]
swap = np.array([names.index(m.replace('Left', '@').replace('Right', 'Left').replace('@', 'Right')) for m in names])
DEEP = .005
new = {k: v[used].copy() for k, v in A.items()}
new['POSITION'] = (P[used] - A['NORMAL'][used] * DEEP) * np.float32([-1, 1, 1]); new['NORMAL'] = A['NORMAL'][used] * np.float32([-1, 1, 1])
if 'TANGENT' in new: new['TANGENT'] = A['TANGENT'][used] * np.float32([-1, 1, 1, -1])
new['JOINTS_0'] = swap[A['JOINTS_0'][used].astype(int)].astype(A['JOINTS_0'].dtype)
patch = np.array([[idx[v] for v in I[i][[0, 2, 1]]] for i in near], np.uint32)
# how well it closes the hole: from its rim to the patch
rim = np.unique([v for e, l in E.items() if any(tail[i] for i in l) and any(not tail[i] and blue[i] for i in l) for v in e]); first = {k: i for i, k in reversed(list(enumerate(w)))}
d = [np.min(np.linalg.norm(new['POSITION'] - P[first[v]], axis=1)) for v in rim]
print('ponytail', tail.sum(), 'triangles; jacket under it', len(near), '; rim to it: middle %.3f, worst %.3f m' % (np.median(d), max(d)))
out = {k: np.concatenate([A[k], new[k].astype(A[k].dtype)]) for k in A}
ind = np.concatenate([I[~tail], patch, I[tail]]).ravel().astype(np.uint32)
# the file again, only the views of this primitive replaced
data = bytearray(); views = []
def put(raw, old=None):
    while len(data) % 4: data.append(0)
    v = {'buffer': 0, 'byteOffset': len(data), 'byteLength': len(raw)}
    if old: v.update({k: x for k, x in old.items() if k in ('byteStride', 'target')})
    data.extend(raw); views.append(v); return len(views) - 1
mine = set(pr['attributes'].values()) | {pr['indices']}
kept = {i: put(view(i), v) for i, v in enumerate(J['bufferViews']) if any(a.get('bufferView') == i for q, a in enumerate(J['accessors']) if q not in mine) or any(m.get('bufferView') == i for m in J.get('images', []))}
for q, a in enumerate(J['accessors']):
    if q not in mine: a['bufferView'] = kept[a['bufferView']]
for m in J.get('images', []): m['bufferView'] = kept[m['bufferView']]
for k, q in pr['attributes'].items():
    a = J['accessors'][q]; a.update(bufferView=put(out[k].tobytes()), byteOffset=0, count=len(out[k])); views[-1]['target'] = 34962
    if k == 'POSITION': a['min'], a['max'] = [[float(x) for x in f(out[k], 0)] for f in (np.min, np.max)]
a = J['accessors'][pr['indices']]; a.update(bufferView=put(ind.tobytes()), byteOffset=0, count=len(ind), componentType=5125); views[-1]['target'] = 34963
for k in ('min', 'max'): a.pop(k, None)
pr['extras'] = {**pr.get('extras', {}), 'tail': int(tail.sum() * 3)}
while len(data) % 4: data.append(0)
J['bufferViews'] = views; J['buffers'] = [{'byteLength': len(data)}]
js = json.dumps(J, separators=(',', ':')).encode(); js += b' ' * (-len(js) % 4)
open(sys.argv[2], 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(data)) + struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(data), 0x004E4942) + bytes(data))

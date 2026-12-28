"""The lifts' boarding places (public/models/lift/cb_*.glb the chairlift's, db_*.glb the button lift's), from Astra's baked parts.

python tools/lift/boarding_place.py cb|db <folder with the parts> <atlas.png> <public/models/lift>

The parts were modelled looking the other way along the line: they are put into the station's own frame (world/chair_station.h,
drag_lifts.cpp: +z up the line; the chairs leave at x = -side, the button lift's way up is at -x). The printed boards (piste
map, lift board, gate screens, flags, how to ride) become one small model of their own, *_signs.glb; the lift's name is
lettered by the game.
"""
import io, json, struct, sys
import numpy as np
from PIL import Image

kind, src, atlas, out = sys.argv[1:5]
CB = kind == 'cb'


def read(f):
    b = open(f, 'rb').read()
    n = struct.unpack('<I', b[12:16])[0]
    return json.loads(b[20:20 + n]), bytearray(b[28 + n:])


def write(f, j, B):
    B = bytes(B) + b'\0' * (-len(B) % 4)
    j['buffers'] = [{'byteLength': len(B)}]
    t = json.dumps(j, separators=(',', ':')).encode()
    t += b' ' * (-len(t) % 4)
    with open(f, 'wb') as o:
        o.write(struct.pack('<4sII', b'glTF', 2, 12 + 8 + len(t) + 8 + len(B)) + struct.pack('<I4s', len(t), b'JSON') + t + struct.pack('<I4s', len(B), b'BIN\0') + B)
    print(f, len(B) // 1024, 'KB')


def no_heaps(P, I):
    """the shovelled snow heaps, cones whiter than the snow round them: taken out"""
    k = np.unique(np.round(P, 3), axis=0, return_inverse=True)[1].ravel()
    par = np.arange(k.max() + 1)

    def find(a):
        while par[a] != a:
            par[a] = par[par[a]]
            a = par[a]
        return a

    for t in k[I.astype(int)].reshape(-1, 3):
        x = find(t[0])
        for q in t[1:]:
            y = find(q)
            if x != y:
                par[y] = x
    r = np.array([find(a) for a in range(len(par))])[k]
    box = [(r == q, P[r == q].min(0), P[r == q].max(0)) for q in np.unique(r)]
    for m, lo, hi in box:
        if min(hi[0] - lo[0], hi[2] - lo[2]) < 1.8 or not .9 < hi[1] < 1.3 or m.sum() < 400:
            continue
        parts = [b for b in box if b[0].sum() > 200 and min((b[2] - b[1])[[0, 2]]) > 1 and b[2][1] < 1.3 and np.all(np.abs((b[1] + b[2]) / 2 - (lo + hi) / 2) < 1.2)]
        lo, hi = np.min([b[1] for b in parts], 0), np.max([b[2] for b in parts], 0)
        old = np.any([b[0] for b in parts], 0)
        I3 = I.reshape(-1, 3)
        I3[old[I3[:, 0]]] = np.flatnonzero(old)[0]
        P[old] = P[old][0]
        print('  heap taken out at', ((lo + hi) / 2).round(1), len(parts), 'pieces')


for n in ('mat', 'entrance', 'cabin', 'furniture', 'approach') if CB else ('gate', 'lane', 'place'):
    j, B = read(f'{src}/{kind}_{n}.glb')
    done = set()

    def view(i, dt, w):
        a = j['accessors'][i]
        v = j['bufferViews'][a['bufferView']]
        assert not v.get('byteStride')
        return np.frombuffer(B, dt, a['count'] * (w if a['type'] != 'SCALAR' else 1), v.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, w)

    for m in j['meshes']:
        for p in m['primitives']:
            for k in ('POSITION', 'NORMAL'):
                i = p['attributes'].get(k)
                if i is None or i in done:
                    continue
                done.add(i)
                v = view(i, np.float32, 3)
                v[:, 2] *= -1   # (the chairlift's mirrored, the button lift's turned round)
                if not CB:
                    v[:, 0] *= -1
                if k == 'POSITION':
                    a = j['accessors'][i]
                    a['min'], a['max'] = v.min(0).tolist(), v.max(0).tolist()
            if not CB:
                continue
            i = p['indices']
            if i not in done:
                done.add(i)
                q = view(i, {5123: np.uint16, 5125: np.uint32}[j['accessors'][i]['componentType']], 3)
                q[:, [1, 2]] = q[:, [2, 1]]
    if n in ('furniture', 'place'):
        for m in j['meshes']:
            for p in m['primitives']:
                if 'TEXCOORD_0' not in p['attributes']:
                    continue   # (glass)
                i = p['indices']
                no_heaps(view(p['attributes']['POSITION'], np.float32, 3),
                         view(i, {5123: np.uint16, 5125: np.uint32}[j['accessors'][i]['componentType']], 1).reshape(-1))
    assert all(not (set(q) & {'rotation', 'scale', 'matrix', 'translation'}) for q in j['nodes'])
    write(f'{out}/{kind}_{n}.glb', j, B)

# the boards: corners bottom right, bottom left, top left, top right as one reads them (x, z, y), and their piece of the atlas
W, H = (2048, 1024) if CB else (1024, 1024)
MAP, STATUS, S2, S1, FLAG = (0, 0, 1660, 1000), (1664, 4, 194, 676), (1664, 684, 240, 142), (1664, 830, 240, 142), (1862, 4, 184, 460)
Q = {
    'sign': [
        ([(-9.265, 23.107, 1.824), (-9.763, 23.429, 1.824), (-9.763, 23.429, 3.318), (-9.265, 23.107, 3.318)], FLAG, True),
        ([(-4.147, 23.144, 1.824), (-4.26, 23.728, 1.824), (-4.26, 23.728, 3.318), (-4.147, 23.144, 3.318)], FLAG, True),
        ([(-10.281, 15.145, .487), (-12.659, 15.145, .487), (-12.659, 15.145, 1.917), (-10.281, 15.145, 1.917)], MAP, False),
        ([(-9.764, 15.153, .488), (-10.173, 15.153, .488), (-10.173, 15.153, 1.916), (-9.764, 15.153, 1.916)], STATUS, False)],
    'screen_sign': [
        ([(-7.19, .458, 1.25), (-7.19, -.114, 1.25), (-7.19, -.114, 1.588), (-7.19, .458, 1.588)], S2, False),
        ([(-7.19, 1.303, 1.25), (-7.19, .731, 1.25), (-7.19, .731, 1.588), (-7.19, 1.303, 1.588)], S1, False)],
}
if not CB:
    MAP, HOW, FLAG = (4, 2, 1016, 612), (4, 620, 285, 400), (300, 620, 160, 400)
    Q = {'sign': [
        ([(1.004, -15.057, 1.367), (1.534, -15.057, 1.367), (1.534, -15.057, 2.693), (1.004, -15.057, 2.693)], FLAG, True),
        ([(-3.934, -15.057, 1.367), (-3.404, -15.057, 1.367), (-3.404, -15.057, 2.693), (-3.934, -15.057, 2.693)], FLAG, True),
        ([(2.65, -6.143, 0.614), (4.55, -6.143, 0.614), (4.55, -6.143, 1.864), (2.65, -6.143, 1.864)], MAP, False),
        ([(-3.097, -0.513, 1.23), (-2.597, -0.513, 1.23), (-2.597, -0.513, 1.93), (-3.097, -0.513, 1.93)], HOW, False)]}
j = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'materials': [], 'accessors': [], 'bufferViews': [],
     'textures': [{'source': 0, 'sampler': 0}], 'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 33071, 'wrapT': 33071}]}
B = bytearray()


def buf(b):
    while len(B) % 4:
        B.append(0)
    j['bufferViews'].append({'buffer': 0, 'byteOffset': len(B), 'byteLength': len(b)})
    B.extend(b)
    return len(j['bufferViews']) - 1


def acc(a, t, c):
    d = {'bufferView': buf(a.tobytes()), 'componentType': c, 'count': len(a), 'type': t}
    if t == 'VEC3':
        d['min'], d['max'] = a.min(0).tolist(), a.max(0).tolist()
    j['accessors'].append(d)
    return len(j['accessors']) - 1


for name, quads in Q.items():
    P, N, U, I = [], [], [], []
    for c, (x, y, w, h), both in quads:
        c = np.array([(a, y_, z) for a, z, y_ in c], np.float32)
        for back in (0, 1) if both else (0,):
            q = c[[1, 0, 3, 2]] if back else c
            br, bl, tl, tr = q
            n = np.cross(br - bl, tl - bl)
            n /= np.linalg.norm(n)
            o = len(P)
            P += [v + n * .012 for v in q]
            N += [n] * 4
            U += [((x + w) / W, (y + h) / H), (x / W, (y + h) / H), (x / W, y / H), ((x + w) / W, y / H)]
            I += [o + 1, o, o + 2, o + 2, o, o + 3]
    j['materials'].append({'name': 'own_' + name, 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0, 'roughnessFactor': .55}})
    j['meshes'].append({'name': name, 'primitives': [{'attributes': {'POSITION': acc(np.array(P, np.float32), 'VEC3', 5126), 'NORMAL': acc(np.array(N, np.float32), 'VEC3', 5126), 'TEXCOORD_0': acc(np.array(U, np.float32), 'VEC2', 5126)},
                                                      'indices': acc(np.array(I, np.uint16), 'SCALAR', 5123), 'material': len(j['materials']) - 1}]})
    j['nodes'].append({'name': name, 'mesh': len(j['meshes']) - 1})
    j['scenes'][0]['nodes'].append(len(j['nodes']) - 1)
o = io.BytesIO()
Image.open(atlas).convert('RGB').save(o, 'JPEG', quality=92, subsampling=0)
j['images'] = [{'bufferView': buf(o.getvalue()), 'mimeType': 'image/jpeg'}]
write(f'{out}/{kind}_signs.glb', j, B)

"""The ski shop's hanging shield, lettered on both sides (it hung there blank).
shop_shield.py <sports_shop.glb> <out.glb>
Two faces of the shield's own outline are laid 2 mm before it, with a painted sign: crossed skis under the peaks."""
import io, json, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
X, CY, CZ, THICK = -7.865, 7.965, 5.231, .103         # (the shield's middle in the file's frame: y up, the front toward +z)
OUT = [(-.475, .475), (.475, .475), (.475, -.092), (.401, -.26), (.223, -.384), (0, -.475), (-.223, -.384), (-.401, -.26), (-.475, -.092)]
b = open(sys.argv[1], 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; J = json.loads(b[20:20 + n]); B = bytearray(b[20 + n + 8:])
if any(m.get('name') == 'shop_shield' for m in J['materials']): sys.exit('done already')
N = 2048; GREEN, CREAM, RED = '#173f33', '#f3e6c4', '#b3261e'
im = Image.new('RGB', (N, N), GREEN); d = ImageDraw.Draw(im)
P = lambda x, y: (N / 2 + x / .475 * N / 2, N / 2 - y / .475 * N / 2)
def ring(k, w, col):
    q = [P(x * k, y * k + (1 - k) * .02) for x, y in OUT]; d.line(q + q[:2], fill=col, width=w, joint='curve')
ring(.90, 34, CREAM); ring(.835, 10, CREAM)
# the peaks
def poly(pts, col): d.polygon([P(*p) for p in pts], fill=col)
poly([(-.27, .02), (-.12, .20), (-.055, .135), (.045, .275), (.12, .165), (.155, .20), (.28, .02)], CREAM)
poly([(-.12, .20), (-.055, .135), (-.075, .10), (-.10, .125), (-.135, .085), (-.10, .04), (-.27, .02), (-.27, .02)], '#cdbf9b')
poly([(.045, .275), (.12, .165), (.155, .20), (.28, .02), (.10, .02), (.075, .10), (.10, .13), (.05, .17), (.065, .215)], '#cdbf9b')
# two crossed skis, their tips bent
def ski(s, col, bind):
    a, c = np.array([s * -.25, -.235]), np.array([s * .25, .085]); t = (c - a) / np.linalg.norm(c - a); m = np.array([-t[1], t[0]]); L = np.linalg.norm(c - a); q = []
    for u in np.linspace(0, 1, 40): q.append((u, .019 + .006 * abs(2 * u - 1) ** 2))
    bend = lambda u: max(0, u - .86) ** 1.5 * .55 * (1 if s > 0 else -1)
    up = [a + t * L * u + m * (w * (1 if u < .97 else .45) + bend(u)) for u, w in q]; dn = [a + t * L * u + m * (-w * (1 if u < .97 else .45) + bend(u)) for u, w in q]
    pts = [P(*p) for p in up + dn[::-1]]; d.polygon(pts, fill=GREEN); d.line(pts + pts[:1], fill=GREEN, width=44, joint='curve'); d.polygon(pts, fill=col)
    mid = a + t * L * .30; k = [mid + t * x + m * y for x, y in ((-.04, -.03), (.04, -.03), (.04, .03), (-.04, .03))]; d.polygon([P(*p) for p in k], fill=bind)
ski(-1, CREAM, RED); ski(1, RED, CREAM)
F = '/usr/share/fonts/truetype/liberation/LiberationSerif-Bold.ttf'
def text(t, y, width, most):
    s = most
    while d.textlength(t, font=ImageFont.truetype(F, s)) > width: s -= 4
    x, yy = P(0, y); d.text((x + 6, yy + 8), t, font=ImageFont.truetype(F, s), fill='#0b211a', anchor='mm'); d.text((x, yy), t, font=ImageFont.truetype(F, s), fill=CREAM, anchor='mm')
text('LEGACY SPORT', .345, 1480, 300); text('SKI', -.315, 420, 250)
r = np.random.default_rng(4); a = np.asarray(im).astype(float)       # (brushed paint, a little weather)
g = np.asarray(Image.fromarray((r.random((N // 4, N // 64)) * 255).astype('uint8')).resize((N, N), Image.BICUBIC)).astype(float) / 255 - .5
a = np.clip(a * (1 + g[..., None] * .10), 0, 255); im = Image.fromarray(a.astype('uint8')).resize((512, 512), Image.LANCZOS); q = io.BytesIO(); im.save(q, 'PNG', optimize=True)
if len(sys.argv) > 3: im.save(sys.argv[3])
pos, nor, uv, ind = [], [], [], []
for s in (1, -1):
    o = len(pos); x = X + s * (THICK / 2 + .002)
    for y, z in OUT:                                                  # (y: along the depth in the model's own frame, here -z)
        pos.append((x, CZ + z * .985, CY - y * .985)); nor.append((s, 0, 0)); uv.append((.5 + s * y / .95, .5 - z / .95))
    for i in range(1, len(OUT) - 1): ind += [o, o + i, o + i + 1] if s > 0 else [o, o + i + 1, o + i]
pos, nor, uv, ind = np.float32(pos), np.float32(nor), np.float32(uv), np.uint32(ind)
tri = pos[ind.reshape(-1, 3)]; f = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]); k = (f[:, 0] * nor[ind.reshape(-1, 3)[:, 0], 0]) < 0
T = ind.reshape(-1, 3); T[k] = T[k][:, ::-1]; ind = T.ravel()
def put(raw, target=None):
    while len(B) % 4: B.append(0)
    v = {'buffer': 0, 'byteOffset': len(B), 'byteLength': len(raw)}
    if target: v['target'] = target
    B.extend(raw); J['bufferViews'].append(v); return len(J['bufferViews']) - 1
def acc(x, typ, ct, target, mm=False):
    a = {'bufferView': put(x.tobytes(), target), 'componentType': ct, 'count': len(x), 'type': typ}
    if mm: a['min'], a['max'] = [[float(v) for v in f(x, 0)] for f in (np.min, np.max)]
    J['accessors'].append(a); return len(J['accessors']) - 1
J['images'].append({'bufferView': put(q.getvalue()), 'mimeType': 'image/png', 'name': 'shop_shield'}); J['textures'].append({'source': len(J['images']) - 1})
J['materials'].append({'name': 'shop_shield', 'pbrMetallicRoughness': {'baseColorTexture': {'index': len(J['textures']) - 1}, 'metallicFactor': 0, 'roughnessFactor': .55}})
J['meshes'].append({'name': 'shop_shield', 'primitives': [{'attributes': {'POSITION': acc(pos, 'VEC3', 5126, 34962, True), 'NORMAL': acc(nor, 'VEC3', 5126, 34962), 'TEXCOORD_0': acc(uv, 'VEC2', 5126, 34962)}, 'indices': acc(ind, 'SCALAR', 5125, 34963), 'material': len(J['materials']) - 1}]})
J['nodes'].append({'name': 'shop_shield', 'mesh': len(J['meshes']) - 1}); J['scenes'][J.get('scene', 0)]['nodes'].append(len(J['nodes']) - 1)
while len(B) % 4: B.append(0)
J['buffers'][0]['byteLength'] = len(B); js = json.dumps(J, separators=(',', ':')).encode(); js += b' ' * (-len(js) % 4)
open(sys.argv[2], 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(js) + len(B)) + struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(B), 0x004E4942) + bytes(B))
print('ok', len(ind) // 3)

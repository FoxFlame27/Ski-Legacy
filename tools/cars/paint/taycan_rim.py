#!/usr/bin/env python3
"""taycan_rim.py <in.glb> <out.glb>: the wheel's picture has its bright-turned faces painted pure white; as metal in the
sun they burn out. Here they become the grey of turned aluminium (the black spokes and the crest stay as they are)."""
import io, json, struct, sys
import numpy as np
from PIL import Image
src, dst = sys.argv[1:3]
b = open(src, 'rb').read()
n = struct.unpack('<I', b[12:16])[0]
j = json.loads(b[20:20 + n]); p = 20 + n
bl = struct.unpack('<I', b[p:p + 4])[0]; buf = bytearray(b[p + 8:p + 8 + bl])
mat = next(m for m in j['materials'] if '_wheel' in m['name'])
t = j['textures'][mat['pbrMetallicRoughness']['baseColorTexture']['index']]
im = j['images'][t.get('extensions', {}).get('EXT_texture_webp', t).get('source')]
v = j['bufferViews'][im['bufferView']]; o = v.get('byteOffset', 0)
pic = Image.open(io.BytesIO(bytes(buf[o:o + v['byteLength']]))); mode = pic.mode
a = np.asarray(pic.convert('RGBA')).astype(np.float32)
c = a[..., :3]; hi = c.max(-1); lo = c.min(-1)
grey = np.clip(1 - (hi - lo) / 40, 0, 1)                      # (colours - the crest - are left alone)
k = np.clip((hi - 60) / 195, 0, 1)                            # 0 at dark, 1 at pure white
want = np.where(hi > 60, 60 + 78 * k ** 0.85, hi)             # white -> 138
f = 1 + (want / np.maximum(hi, 1) - 1) * grey
c2 = np.clip(c * f[..., None], 0, 255)
out = np.dstack([c2, a[..., 3]]).round().astype(np.uint8)
q = Image.fromarray(out, 'RGBA'); q = q if mode == 'RGBA' else q.convert('RGB')
w = io.BytesIO(); q.save(w, 'WEBP', quality=94, method=6); w = w.getvalue()
print('picture', pic.size, mode, 'white pixels', float((hi > 200).mean()), 'bytes', v['byteLength'], '->', len(w))
while len(buf) % 4: buf.append(0)
v['byteOffset'] = len(buf); v['byteLength'] = len(w); buf += w
while len(buf) % 4: buf.append(0)
j['buffers'][0]['byteLength'] = len(buf)
js = json.dumps(j, separators=(',', ':')).encode(); js += b' ' * (-len(js) % 4)
with open(dst, 'wb') as fh:
    fh.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(buf)))
    fh.write(struct.pack('<II', len(js), 0x4E4F534A) + js)
    fh.write(struct.pack('<II', len(buf), 0x004E4942) + bytes(buf))

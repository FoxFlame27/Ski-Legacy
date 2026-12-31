# exr.py: an uncompressed multi-part EXR as Blender writes it -> {pass.channel: float32 array}
import struct, numpy as np
def load(path):
    b = open(path, 'rb').read(); p = 8; parts = []; multi = b[5] & 0x10
    z = lambda p: (b[p:b.index(b'\0', p)].decode(), b.index(b'\0', p) + 1)
    while b[p]:
        ch, box = [], None
        while b[p]:
            name, p = z(p); typ, p = z(p); n, = struct.unpack_from('<i', b, p); p += 4; e = p + n
            if name == 'channels':
                while b[p]: c, p = z(p); t = struct.unpack_from('<i', b, p)[0]; p += 16; ch.append((c, t))
            elif name == 'dataWindow': box = struct.unpack_from('<4i', b, p)
            elif name == 'compression': assert b[p] == 0, 'compressed'
            p = e
        p += 1; parts.append((ch, box))
        if not multi: break
    if multi: p += 1
    o, size = {}, {0: 4, 1: 2, 2: 4}
    for ch, box in parts:
        w, h = box[2] - box[0] + 1, box[3] - box[1] + 1; at = np.frombuffer(b, '<u8', h, p); p += 8 * h; row = sum(size[t] for _, t in ch) * w; skip = 12 if multi else 8
        raw = np.stack([np.frombuffer(b, np.uint8, row, int(a) + skip) for a in at]); q = 0
        for c, t in ch: k = size[t] * w; o[c.replace('ViewLayer.', '')] = np.ascontiguousarray(raw[:, q:q + k]).view({0: '<u4', 1: '<f2', 2: '<f4'}[t]).astype(np.float32); q += k
    return o

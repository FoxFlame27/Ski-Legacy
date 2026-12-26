"""The village streets' granite setts, from a scan of the real thing (CC0, free for any use):
  Poly Haven "Cobblestone Square" by Rob Tuytel (1 m scanned)      https://polyhaven.com/a/cobblestone_square
  python make_setts.py <download dir>   -> public/textures/ground/{setts,setts_n}.webp
What the streets' shader reads (native/src/engine/shaders.h, kind 13; laid at 1.3 m a tile: setts of 9 to 11 cm):
  setts:   RGB the stone (its sand and moss greyed), A height, evened out: half of the ground lies under 0.5
  setts_n: RG the surface's slope (along u, along v), B roughness, A the stone's own number (0: it lies across the edge)"""
import sys, os, urllib.request
import numpy as np
from PIL import Image
from scipy import ndimage as nd
D = sys.argv[1]; os.makedirs(D, exist_ok=True); O = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../public/textures/ground/'); N = 1024
def get(k):
    p = os.path.join(D, k + '.png')
    if not os.path.exists(p): open(p, 'wb').write(urllib.request.urlopen(urllib.request.Request(f'https://dl.polyhaven.org/file/ph-assets/Textures/png/1k/cobblestone_square/cobblestone_square_{k}_1k.png', headers={'User-Agent': 'curl/8'}), timeout=120).read())
    return np.asarray(Image.open(p).convert('RGB')).astype(np.float32) / 255
G = lambda a, s: nd.gaussian_filter(a, s, mode='wrap')
u8 = lambda v: (np.clip(v, 0, 1) * 255).round().astype(np.uint8)
lin = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-6) ** (1 / 2.4) - .055)
disp = get('disp')[..., 0]; disp = disp - G(disp, 60)
# the stones apart: the high ground, less its rims, numbered round the edges of the tile; each point of a joint belongs to the nearest
core = nd.binary_opening(G(disp, 2) > np.percentile(disp, 42), iterations=9, structure=nd.generate_binary_structure(2, 1))
lab, n = nd.label(np.tile(core, (3, 3))); _, (iy, ix) = nd.distance_transform_edt(lab == 0, return_indices=True)
lab = lab[iy, ix]; mid = lab[N:2 * N, N:2 * N]; whole = np.zeros(n + 1, bool); box = nd.find_objects(lab)
for k, b in enumerate(box): whole[k + 1] = b is not None and all(s.start >= N and s.stop <= 2 * N for s in b)
ids = np.unique(mid); num = np.zeros(n + 1, np.uint8); num[ids] = np.where(whole[ids], 1 + (np.arange(len(ids)) * 97) % 255, 0)
print(len(ids), 'stones,', int(whole[ids].sum()), 'of them whole')
# evened out: the share of the ground that lies lower
r = np.argsort(np.argsort(G(disp, .8).ravel())).reshape(N, N) / (N * N - 1.)
c = lin(get('diff')); l = c @ np.array([.2126, .7152, .0722]); c = c / np.maximum(G(l, 90) / l.mean(), .2)[..., None]; l = c @ np.array([.2126, .7152, .0722])
up = np.clip((r - .10) / .22, 0, 1)[..., None]                                   # (0 in the joints)
c = l[..., None] * (1 - .62 * up) + c * .62 * up; c = c * np.array([.985, 1., 1.03])     # granite: hardly any colour of its own
c = c * (.42 + .58 * up); c = c * (.235 / (c @ np.array([.2126, .7152, .0722])).mean())
save = lambda ch, name: Image.fromarray(np.dstack(ch), 'RGBA').save(O + name, lossless=True, quality=80, method=5, exact=True)
save([u8(srgb(c[..., k])) for k in range(3)] + [u8(r)], 'setts.webp')
nm = get('nor_gl') * 2 - 1; z = np.maximum(nm[..., 2], .3)
save([u8(.5 + .5 * nm[..., 0] / z), u8(.5 - .5 * nm[..., 1] / z), u8(get('rough')[..., 0]), num[mid]], 'setts_n.webp')

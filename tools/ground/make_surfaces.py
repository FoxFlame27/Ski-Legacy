"""The game's snow and cliff surfaces, from scans of the real thing (all CC0, free for any use):
  cliffs: Poly Haven "Marble Cliff 05" (20 m scanned)      https://polyhaven.com/a/marble_cliff_05
  snow:   ambientCG Snow014 (settled powder), Snow008A + Snow010A (wind crust, ripples)   https://ambientcg.com
  python make_surfaces.py <download dir>   -> public/textures/ground/{snow,cliff}.webp
Each picture packs what the ground shader (native/src/engine/shaders_terrain.h, SL_SCANS) reads:
  cliff: RG the surface's tilt, B hollows, A brightness (evened out)      snow: RG powder's slope, BA the crust's slope"""
import sys, os, io, zipfile, glob, urllib.request
import numpy as np
from PIL import Image
from scipy import ndimage as nd
D = sys.argv[1]; os.makedirs(D, exist_ok=True); O = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../public/textures/ground/'); os.makedirs(O, exist_ok=True)
def get(url, name):
    p = os.path.join(D, name)
    if not os.path.exists(p): open(p, 'wb').write(urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'curl/8'}), timeout=120).read())
    return p
def slope(img): a = np.asarray(Image.open(img).convert('RGB')).astype(np.float32) / 127.5 - 1; z = np.maximum(a[..., 2], .25); return a[..., 0] / z, a[..., 1] / z
def grey(img): return np.asarray(Image.open(img).convert('L')).astype(np.float32) / 255
u8 = lambda v: (np.clip(v, 0, 1) * 255).round().astype(np.uint8)
def save(ch, name): Image.fromarray(np.dstack([u8(c) for c in ch]), 'RGBA').save(O + name, lossless=True, quality=80, method=5, exact=True)
ph = {k: get(f'https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/marble_cliff_05/marble_cliff_05_{k}_2k.jpg', f'mc5_{k}.jpg') for k in ('diff', 'disp', 'nor_gl')}
x, y = slope(ph['nor_gl']); h = grey(ph['disp']); l = grey(ph['diff'])
l = l / nd.gaussian_filter(l, 180, mode='wrap'); l = (l - l.mean()) / l.std() * .17 + .5; c = h - nd.gaussian_filter(h, 14, mode='wrap'); c = (c - c.mean()) / c.std() * .16 + .5
save([.5 + .55 * x, .5 - .55 * y, c, l], 'cliff.webp')
def snow(n, k):
    z = zipfile.ZipFile(get(f'https://ambientcg.com/get?file={n}_1K-JPG.zip', n + '.zip')); x, y = slope(io.BytesIO(z.read(n + '_1K-JPG_NormalGL.jpg'))); return -x * k, y * k
(a, b), (c, d), (e, f) = snow('Snow014', 3.2), snow('Snow008A', 2.0), snow('Snow010A', 2.0)
save([.5 + .5 * a, .5 + .5 * b, .5 + .5 * (c * .6 + e * .7), .5 + .5 * (d * .6 + f * .7)], 'snow.webp')

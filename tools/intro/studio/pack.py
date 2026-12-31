# pack.py <prefix of the open name's renders> <of the loose snow's> [out dir]: the renders -> the ident's pictures, grey WebPs:
#   sun, sky     the light on the snow with the name lying open (the sun's: its square root)
#   high, dark   how high each place lies, how high the shade reaches there: -.050 .. +.015 over the ground
#   sun0, sky0   the light on the loose snow over it
#   drift0..2    a veil of blown snow at three moments, drift3 its grains (they repeat); trees: the trees' shade
import math, os, pickle, sys
import numba as nb
from geo import *
import drift, trees
A, B = sys.argv[1:3]; O = sys.argv[3] if len(sys.argv) > 3 else os.path.join(REPO, 'public', 'intro', 'studio'); s = pickle.load(open('snow.pkl', 'rb')); total = 0; os.makedirs(O, exist_ok=True)
q8 = lambda v: (np.clip(v, 0, 1) * 255 + .5).astype(np.uint8)
def put(name, a, q):
    global total
    f = os.path.join(O, name + '.webp'); Image.fromarray(q8(a)).save(f, quality=q, method=6); n = os.path.getsize(f); total += n; print('%-8s %4d x %4d  %4d kB' % (name, a.shape[1], a.shape[0], n / 1024))
def fit(a, like): return np.asarray(Image.fromarray(a.astype(np.float32)).resize(like.shape[::-1], Image.BICUBIC))
@nb.njit(fastmath=True)
def shadow(h, px, dx, dy, k, reach):
    """how high the shade of what lies towards the sun reaches at every place"""
    H, W = h.shape; o = np.full((H, W), -1.0, np.float32); n = int(reach * px)
    for y in range(H):
        for x in range(W):
            m = -1.0
            for i in range(2, n):
                u, v = x + dx * i, y + dy * i; a, b = int(math.floor(u)), int(math.floor(v))
                if a < 0 or b < 0 or a >= W - 1 or b >= H - 1: break
                fu, fv = u - a, v - b; z = (h[b, a] * (1 - fu) + h[b, a + 1] * fu) * (1 - fv) + (h[b + 1, a] * (1 - fu) + h[b + 1, a + 1] * fu) * fv - i / px * k
                if z > m: m = z
            o[y, x] = m
    return o
sun, sky = np.load(A + '_sun.npy').astype(np.float32), np.load(A + '_sky.npy').astype(np.float32); x, y, z = np.load(A + '_pos.npy')
R = Raster(-.82, -.46, .82, .46, 750); X, Y = R.xy(); h = s.after(X, Y).astype(np.float32); sh = shadow(h, R.px, math.cos(SUN_AZ), math.sin(SUN_AZ), math.tan(SUN_EL), .26) - s.swell(X, Y); level = s.swell(x, y).astype(np.float32); code = lambda v: (v + .050) / .065
put('sun', np.sqrt(sun / 1.1), 93); put('sky', fit(sky, sun) / 1.3, 82); put('high', ND.gaussian_filter(code(z - level), .55), 92); put('dark', ND.gaussian_filter(code(R.at(sh, x, y, out=-.05)), .8), 84)
sun, sky = np.load(B + '_sun.npy').astype(np.float32), np.load(B + '_sky.npy').astype(np.float32); put('sun0', np.sqrt(sun / 1.1), 90); put('sky0', fit(sky, sun) / 1.3, 75)
t = drift.tiles()
for i, q in enumerate((72, 72, 72, 80)): put('drift%d' % i, t[..., i], q)
put('trees', trees.picture(), 70)
print('%d kB in all' % (total / 1024))

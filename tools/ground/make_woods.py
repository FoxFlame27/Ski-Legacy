# make_woods.py <folder with sprites> <out.webp>: a wooded mountainside seen level from far off, as a tile 256 m wide and high
# (public/textures/ground/woods.webp, drawn on the far slopes by shaders_terrain.h). Made of our own trees
# (public/models/trees, photographed from the side by tree_sprites.py): row behind row up the slope, only their tops show.
#   R: how snowy it is there (0 needles in shade .. 1 snow in the light)   G: how open (light between the crowns)   B: the tree's own number (0..1): thin woods leave out whole trees
import sys, glob, os, numpy as np
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
N, M = 2048, 256.0; px = N / M                      # (painted twice as fine as it is kept)
r = np.random.RandomState(11)
sp = {}
for f in sorted(glob.glob(os.path.join(src, 'sp_*.png'))): sp.setdefault(os.path.basename(f)[3:-6], []).append(Image.open(f).convert('RGBA'))
kinds = ['spruce_a'] * 5 + ['spruce_b'] * 5 + ['fir'] * 4 + ['laden'] * 3 + ['young'] * 1
R = np.full((N, N), 0.62, np.float32); G = np.ones((N, N), np.float32); B = np.ones((N, N), np.float32)
row, y = 3.6, 0.0
rows = int(round(M / row)); row = M / rows
T = []
for i in range(rows):
    g = r.uniform(3.6, 7.0, 49); g *= M / g.sum(); x0 = r.rand() * 6   # (closed round the tile: no lane at its edge)
    for x in x0 + np.cumsum(g): T.append((i * row + r.uniform(-1.2, 1.2), x))
def paint(t):
    up, x, im, num, tone = t; w, h = im.size; a = np.asarray(im, np.float32) / 255; A = a[..., 3]; L = a[..., :3].mean(-1)
    x0 = int(round(x * px - w / 2)); y0 = int(round(N - up * px - h))     # (its top row in the tile)
    ys = np.arange(y0, y0 + h); ok = (ys >= 0) & (ys < N)
    if not ok.any(): return
    ys = ys[ok]; xs = np.arange(x0, x0 + w) % N; ix = np.ix_(ys, xs); A = A[ok]; L = L[ok]
    f = (np.arange(h)[ok] / h)[:, None]             # (0 at the tip .. 1 at the foot)
    light = np.clip(1.08 - 1.05 * f, 0.10, 1.0)     # (the light falls in from above: the lower boughs stand in the others' shade)
    side = 1.0 + 0.16 * np.linspace(-1, 1, w)[None, :]
    snow = np.clip(np.clip((L - 0.10) / 0.62, 0, 1) * tone, 0, 1)
    R[ix] = R[ix] * (1 - A) + snow * light * side * A; G[ix] = G[ix] * (1 - A) + light * side * A; B[ix] = np.where(A > 0.5, num, B[ix])
trees = []
for up, x in T:
    k = kinds[r.randint(len(kinds))]; im = sp[k][r.randint(len(sp[k]))]; H = {'young': 8.5, 'laden': 15.5}.get(k, 17.0) * r.uniform(0.72, 1.2); s = H * px / im.size[1]
    im = im.resize((max(3, int(im.size[0] * s)), max(4, int(im.size[1] * s))), Image.LANCZOS)
    trees.append((up, x, im, r.rand(), r.uniform(0.75, 1.15)))
# (the highest stand farthest off: painted first; whoever stands above the tile's top edge reaches in at its foot)
for u, t in sorted([(t[0] + k * M, t) for t in trees for k in (-1, 0, 1) if -30 < t[0] + k * M < M + 4], key=lambda q: -q[0]): paint((u, *t[1:]))
out_a = np.stack([np.clip(R, 0, 1), np.clip(G, 0, 1), np.clip(B, 0, 1)], -1)
im = Image.fromarray((out_a * 255 + 0.5).astype(np.uint8)).resize((N // 2, N // 2), Image.BOX)
im.save(out, lossless=False, quality=90, method=6)
a = np.asarray(im, np.float32) / 255; print(im.size, os.path.getsize(out), 'mean', a.mean((0, 1)).round(3))

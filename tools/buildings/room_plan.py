# room_plan.py <room.blend> <name> <out dir>: the floor plan of a room one can walk into. What stands between 0.15 and 1.65 m
# over the floor, in squares of 5 cm; free is what a person 56 cm wide can reach from one of the doors.
#   <out>/<name>_plan.npz  walk, solid (rows = y), x0, y0, cell: for the baker (bake_lit_room.py FULL=)
#   <out>/<name>_plan.inc  the same for the game (game/shop_plans.inc is made of these): runs of free squares, doors, lamps
import bpy, sys, numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd
src, nm, out = sys.argv[1:4]
# the doors in the room's frame (Blender: z up, the street front -y): x, y of the door leaf, which way is out
DOORS = {'bakery': [(3.73, -3.36, -1)], 'cafe': [(0, -4.97, -1)], 'shop_pastel': [(-3.61, -2.92, -1), (1.74, -2.92, -1), (3.61, -2.92, -1)], 'shop_townhouse': [(1.93, -3.94, -1)],
         'shop_timber': [(0, -6.01, -1)], 'restaurant_stube': [(0, -4.98, -1)], 'lift_hall': [(0, -7.93, -1), (4.2, 7.93, 1)], 'bus_terminal': [(0, -5.67, -1), (-5.21, 6.01, 1)]}[nm]
bpy.ops.wm.open_mainfile(filepath=src)
C = 0.05; T = []; lamps = []; dg = bpy.context.evaluated_depsgraph_get()
for o in bpy.data.objects:
    if o.type == 'LIGHT': lamps.append([round(v, 2) for v in o.matrix_world.translation] + [round(o.data.energy, 1)] + [round(c, 3) for c in o.data.color])
    if o.type != 'MESH' or o.hide_render: continue
    e = o.evaluated_get(dg); m = e.to_mesh(); m.calc_loop_triangles()
    if not len(m.loop_triangles): continue
    V = np.empty(len(m.vertices) * 3); m.vertices.foreach_get('co', V); V = V.reshape(-1, 3); M = np.array(o.matrix_world); V = V @ M[:3, :3].T + M[:3, 3]
    I = np.empty(len(m.loop_triangles) * 3, int); m.loop_triangles.foreach_get('vertices', I); T.append(V[I.reshape(-1, 3)]); e.to_mesh_clear()
T = np.concatenate(T); lo, hi = T.reshape(-1, 3).min(0), T.reshape(-1, 3).max(0)
x0, y0 = np.floor(lo[:2] / C) * C; W, H = int(np.ceil((hi[0] - x0) / C)) + 1, int(np.ceil((hi[1] - y0) / C)) + 1
K = T[(T[:, :, 2].min(1) < 1.65) & (T[:, :, 2].max(1) > 0.15)]
im = Image.new('1', (W * 2, H * 2)); g = ImageDraw.Draw(im)
def clip(t, z, keep):
    r = []
    for i in range(len(t)):
        a, b = t[i], t[(i + 1) % len(t)]; ia, ib = keep * (a[2] - z) >= 0, keep * (b[2] - z) >= 0
        if ia: r.append(a)
        if ia != ib: f = (z - a[2]) / (b[2] - a[2]); r.append(a + (b - a) * f)
    return r
for t in K:
    p = clip(clip(list(t), 0.15, 1), 1.65, -1)
    if len(p) < 2: continue
    q = [((v[0] - x0) / C * 2, (v[1] - y0) / C * 2) for v in p]
    (g.polygon(q, fill=1, outline=1) if len(q) > 2 else g.line(q, fill=1))
occ = np.array(im).reshape(H, 2, W, 2).any(axis=(1, 3)); free = ~occ
r = int(0.28 / C); yy, xx = np.ogrid[-r:r + 1, -r:r + 1]; disc = xx * xx + yy * yy <= r * r + 1
core = nd.binary_erosion(np.pad(free, r + 2, constant_values=False), disc)[r + 2:-r - 2, r + 2:-r - 2]; lab, n = nd.label(core)
walk = np.zeros_like(core); spots = []
gy, gx = np.mgrid[0:H, 0:W]; cx, cy = x0 + (gx + .5) * C, y0 + (gy + .5) * C
for dx, dy, s in DOORS:
    d = np.hypot(cx - dx, cy - (dy - s * .75)); d[~core] = 9; size = np.bincount(lab.ravel()); d[size[lab] < 2 / C / C * .2] = 9
    j, i = np.unravel_index(np.argmin(d), d.shape); walk |= lab == lab[j, i]; spots.append((round(cx[j, i], 2), round(cy[j, i], 2))); print(nm, 'door', (dx, dy), 'you stand at', spots[-1], '%.2f m from it' % d[j, i], 'open floor %.1f m2' % (size[lab[j, i]] * C * C))
solid = ~(nd.binary_dilation(walk, disc) & free)
np.savez(out + '/%s_plan.npz' % nm, walk=walk, solid=solid, x0=x0, y0=y0, cell=C, lo=lo, hi=hi)
runs = []; v = solid.ravel(); e = np.flatnonzero(np.diff(v.astype(int))) + 1; runs = np.diff(np.concatenate([[0], e, [v.size]])).tolist()   # (starts solid: the corner)
assert solid[0, 0]
with open(out + '/%s_plan.inc' % nm, 'w') as f:
    f.write('{"%s", %.2f, %.2f, %d, %d, %.2f, {%s},\n {%s},\n {%s}},\n' % (nm, x0, y0, W, H, hi[2], ', '.join('{%.2ff, %.2ff, %d, %.2ff, %.2ff}' % (a, b, s, p, q) for (a, b, s), (p, q) in zip(DOORS, spots)),
            ', '.join('{%.2ff, %.2ff, %.2ff, %.0ff, %.2ff, %.2ff, %.2ff}' % tuple(l) for l in lamps), ', '.join(map(str, runs))))
pic = np.full((H, W, 3), 255, np.uint8); pic[solid] = (120, 120, 120); pic[occ] = (40, 40, 40); pic[walk] = (150, 220, 160)
P = Image.fromarray(pic[::-1]).resize((W * 3, H * 3), 0); g = ImageDraw.Draw(P)
for p, q in spots: a, b = (p - x0) / C * 3, (H - (q - y0) / C) * 3; g.ellipse((a - 6, b - 6, a + 6, b + 6), fill=(220, 30, 30))
P.save(out + '/%s_plan.png' % nm)

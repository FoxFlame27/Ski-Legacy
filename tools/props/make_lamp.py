"""The village's street lamp: a cast-iron post with a stepped, fluted foot, a ladder bar, four scrolls and a glazed
lantern with its burner, a little snow on roof, bar and foot. Blender (pip install bpy):  python make_lamp.py out.glb [detail]
(detail 1, 0.4 and 0.12 put into one file by merge_lods.py: full before you, plainer from some twenty metres, plainest from afar)
Made 3.6 m tall about its own middle, then scaled to the height of the model it replaces (1.899 units)."""
import bpy, math, sys, random
from mathutils import Vector
bpy.ops.wm.read_factory_settings(use_empty=True)
Q = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
def seg(n, least): return n if Q >= 1 else max(least, round(n * Q))
def thin(p, least=2):   # (fewer points along a profile or a path, its ends kept)
    if Q >= 1: return p
    k = max(least, round(len(p) * Q)); return [p[round(i * (len(p) - 1) / (k - 1))] for i in range(k)]
random.seed(4)
def mat(name, col, rough, metal=0, emit=None, k=0):
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*col, 1); b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal
    if emit: b.inputs['Emission Color'].default_value = (*emit, 1); b.inputs['Emission Strength'].default_value = k
    return m
IRON = mat('iron', (0.030, 0.036, 0.034), 0.42, 0.55); GOLD = mat('brass', (0.55, 0.36, 0.12), 0.32, 1.0)
PANE = mat('lit_pane', (0.95, 0.80, 0.52), 0.25, 0, (1.0, 0.70, 0.34), 0.30); SNOW = mat('snow', (0.86, 0.89, 0.93), 0.85)
FLAME = mat('lit_flame', (1, 0.9, 0.7), 0.5, 0, (1.0, 0.80, 0.50), 1.0)
objs = []
def mesh(name, v, f, m, smooth=True, angle=35):
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f); me.validate(); me.update()
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o); me.materials.append(m)
    for p in me.polygons: p.use_smooth = smooth
    if smooth: me.set_sharp_from_angle(angle=math.radians(angle))
    objs.append(o); return o
def lathe(prof, m, n=40, flute=None, name='lathe'):
    """prof [(r, z)], flute (z0, z1, count, depth): the shaft's channels"""
    v, f = [], []; n = seg(n, 5); prof = thin(prof, 4)
    if Q < 1: flute = None
    for r, z in prof:
        for i in range(n):
            a = 2 * math.pi * i / n; q = r
            if flute and flute[0] <= z <= flute[1]: q = r * (1 - flute[3] * (0.5 + 0.5 * math.cos(a * flute[2])) ** 2)
            v.append((q * math.cos(a), q * math.sin(a), z))
    for j in range(len(prof) - 1):
        for i in range(n):
            f.append((j * n + i, j * n + (i + 1) % n, (j + 1) * n + (i + 1) % n, (j + 1) * n + i))
    f.append(tuple(range(n - 1, -1, -1))); f.append(tuple((len(prof) - 1) * n + i for i in range(n)))
    return mesh(name, v, f, m)
def ring(z, R, r): return [(R + r * math.sin(t), z + r - r * math.cos(t)) for t in [math.pi * k / 6 for k in range(7)]]
def tube(pts, r, m, n=8, name='tube'):
    v, f = [], []; P = [Vector(p) for p in thin(pts, 3)]; n = seg(n, 3)
    up = Vector((0, 0, 1))
    for k, p in enumerate(P):
        d = (P[min(k + 1, len(P) - 1)] - P[max(k - 1, 0)]).normalized(); s = d.cross(up); s = s.normalized() if s.length > 1e-3 else Vector((1, 0, 0)); u = s.cross(d)
        rr = r(k / (len(P) - 1)) if callable(r) else r
        for i in range(n):
            a = 2 * math.pi * i / n; v.append(tuple(p + s * (rr * math.cos(a)) + u * (rr * math.sin(a))))
    for k in range(len(P) - 1):
        for i in range(n): f.append((k * n + i, k * n + (i + 1) % n, (k + 1) * n + (i + 1) % n, (k + 1) * n + i))
    f.append(tuple(range(n - 1, -1, -1))); f.append(tuple((len(P) - 1) * n + i for i in range(n)))
    return mesh(name, v, f, m, angle=60)
def ball(c, r, m, sz=1, nu=20, nv=12):
    v, f = [], []; nu, nv = seg(nu, 4), seg(nv, 2)
    for j in range(nv + 1):
        t = math.pi * j / nv
        for i in range(nu): a = 2 * math.pi * i / nu; v.append((c[0] + r * math.sin(t) * math.cos(a), c[1] + r * math.sin(t) * math.sin(a), c[2] + r * sz * math.cos(t)))
    for j in range(nv):
        for i in range(nu): f.append((j * nu + i, (j + 1) * nu + i, (j + 1) * nu + (i + 1) % nu, j * nu + (i + 1) % nu))
    return mesh('ball', v, f, m, angle=180)
# ---- foot, shaft (z = 0 .. 2.72)
foot = [(0.200, 0.0), (0.200, 0.05), (0.188, 0.062), (0.188, 0.10)] + ring(0.10, 0.165, 0.016) + [(0.158, 0.14), (0.146, 0.20), (0.128, 0.27), (0.112, 0.33), (0.102, 0.40), (0.098, 0.47)] + ring(0.47, 0.096, 0.014) + [(0.090, 0.51), (0.090, 0.60), (0.084, 0.66), (0.078, 0.76)] + ring(0.76, 0.076, 0.012) + [(0.060, 0.80), (0.054, 0.83)]
o = lathe(foot, IRON, 48, name='foot')
shaft = [(0.054, 0.83), (0.054, 0.86)] + [(0.0535 - 0.0145 * t / 24, 0.875 + 1.50 * t / 24) for t in range(25)] + [(0.039, 2.395)] + ring(2.40, 0.040, 0.013) + [(0.036, 2.43), (0.034, 2.50), (0.036, 2.56)] + ring(2.56, 0.038, 0.010) + [(0.044, 2.60), (0.058, 2.64), (0.070, 2.665), (0.070, 2.685), (0.045, 2.70), (0.030, 2.72)]
lathe(shaft, IRON, 64, flute=(0.875, 2.38, 12, 0.17), name='shaft')
# acanthus leaves round the foot of the shaft
for i in range(8 if Q >= 1 else 0):
    a = 2 * math.pi * i / 8; v, f = [], []; N = 9
    for k in range(N):
        t = k / (N - 1); z = 0.82 + 0.20 * t; r = 0.060 + 0.004 * math.sin(t * 3.1) + 0.022 * max(0, t - 0.72) ** 1.2 * 3; w = 0.021 * math.sin(math.pi * min(1, 0.18 + t * 0.86)) + 0.001
        for s, h in ((-1, 0), (-0.45, 0.004), (0, 0.0015), (0.45, 0.004), (1, 0)):
            rr = r + h; x = rr * math.cos(a) - s * w * math.sin(a); y = rr * math.sin(a) + s * w * math.cos(a); v.append((x, y, z))
    for k in range(N - 1):
        for j in range(4): f.append((k * 5 + j, k * 5 + j + 1, (k + 1) * 5 + j + 1, (k + 1) * 5 + j))
    mesh('leaf', v, f, IRON, angle=50)
# ---- the lamplighter's ladder bar
tube([(-0.30, 0, 2.47), (-0.15, 0, 2.47), (0.15, 0, 2.47), (0.30, 0, 2.47)], 0.0095, IRON, 12); ball((-0.312, 0, 2.47), 0.020, GOLD); ball((0.312, 0, 2.47), 0.020, GOLD)
for s in (-1, 1): lathe_pts = [(s * 0.17, 0, 2.47)]; ball((s * 0.17, 0, 2.47), 0.015, IRON)
# ---- the four scrolls that carry the lantern
for q in range(4):
    a = math.pi / 4 + q * math.pi / 2; pts = []
    for k in range(15):   # from the shaft out and up to the lantern's corner
        t = k / 14; r = 0.036 + 0.118 * math.sin(t * math.pi / 2) ** 1.4; z = 2.44 + 0.335 * t ** 1.5; pts.append((r * math.cos(a), r * math.sin(a), z))
    tube(pts, lambda t: 0.0095 - 0.002 * t, IRON, 10)
    sp = []
    if Q < 0.3: continue
    for k in range(30):   # the volute that curls back under it
        t = k / 29; th = -1.2 + t * 8.2; R = 0.047 * (1 - t) ** 0.85 + 0.005; cr, cz = 0.098, 2.545
        r = cr + R * math.cos(th); z = cz + R * math.sin(th); sp.append((r * math.cos(a), r * math.sin(a), z))
    tube(sp, lambda t: 0.0068 - 0.002 * t, IRON, 8); ball((0.098 * math.cos(a), 0.098 * math.sin(a), 2.545), 0.011, GOLD, nu=12, nv=8)
# ---- the lantern: a glazed frustum, z 2.76 .. 3.20
Z0, Z1, B, T = 2.775, 3.205, 0.112, 0.178   # half sides below / above
def frame_box(z0, z1, h0, h1, m, name='slab', smooth=False):
    v = [(sx * h0, sy * h0, z0) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))] + [(sx * h1, sy * h1, z1) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    o = mesh(name, v, [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], m, smooth)
    
    if Q >= 1: b = o.modifiers.new('b', 'BEVEL'); b.width = 0.004; b.segments = 2; b.limit_method = 'ANGLE'
    return o
frame_box(Z0 - 0.035, Z0 - 0.012, B * 0.78, B + 0.012, IRON); frame_box(Z0 - 0.012, Z0 + 0.012, B + 0.016, B + 0.018, IRON); frame_box(Z1 - 0.010, Z1 + 0.012, T + 0.018, T + 0.022, IRON)
def bar(p, q, w, m=IRON):
    p, q = Vector(p), Vector(q); d = (q - p).normalized(); out = Vector((p.x + q.x, p.y + q.y, 0)); out = out.normalized() if out.length > 1e-4 else Vector((1, 0, 0)); s = d.cross(out).normalized(); u = s.cross(d)
    c = [s * w + u * w, -s * w + u * w, -s * w - u * w, s * w - u * w]; o = mesh('bar', [tuple(p + k) for k in c] + [tuple(q + k) for k in c], [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], m, False)
    if Q >= 1: b = o.modifiers.new('b', 'BEVEL'); b.width = w * 0.3; b.segments = 1
C = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
for sx, sy in C: bar((sx * B, sy * B, Z0), (sx * T, sy * T, Z1), 0.0095)
zq = Z0 + 0.72 * (Z1 - Z0); hq = B + 0.72 * (T - B)
for i in range(4):
    p, q = C[i], C[(i + 1) % 4]; mid = ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2)
    bar((p[0] * hq, p[1] * hq, zq), (q[0] * hq, q[1] * hq, zq), 0.0050); bar((mid[0] * hq, mid[1] * hq, zq), (mid[0] * T, mid[1] * T, Z1), 0.0045)
    i0, i1 = B - 0.004, T - 0.004   # the pane, inside the frame
    mesh('pane', [(p[0] * i0, p[1] * i0, Z0), (q[0] * i0, q[1] * i0, Z0), (q[0] * i1, q[1] * i1, Z1), (p[0] * i1, p[1] * i1, Z1)], [(0, 1, 2, 3)], PANE, False)
lathe([(0.030, Z0 + 0.012), (0.034, Z0 + 0.03), (0.020, Z0 + 0.05), (0.016, Z0 + 0.10), (0.024, Z0 + 0.115), (0.024, Z0 + 0.13)], GOLD, 20); ball((0, 0, Z0 + 0.20), 0.034, FLAME, 1.7)
# ---- the roof, its vent and finial
def hip(z0, z1, h0, h1, sag, m, n=8, name='roof', lift=0.0):
    v, f = [], []; K = seg(10, 1); n = seg(n, 1)
    for k in range(K + 1):
        t = k / K; h = h0 + (h1 - h0) * t; z = z0 + (z1 - z0) * (t + sag * math.sin(math.pi * t))
        for s in range(4):
            p, q = C[s], C[(s + 1) % 4]
            for e in range(n): w = e / n; v.append(((p[0] + (q[0] - p[0]) * w) * h, (p[1] + (q[1] - p[1]) * w) * h, z))
    R = 4 * n
    for k in range(K):
        for i in range(R): f.append((k * R + i, k * R + (i + 1) % R, (k + 1) * R + (i + 1) % R, (k + 1) * R + i))
    f.append(tuple(range(R - 1, -1, -1))); f.append(tuple(K * R + i for i in range(R)))
    return mesh(name, v, f, m, angle=30)
hip(Z1 + 0.012, 3.375, T + 0.040, 0.070, -0.10, IRON); hip(3.372, 3.392, 0.078, 0.082, 0, IRON); hip(3.392, 3.445, 0.058, 0.055, 0, IRON); hip(3.445, 3.500, 0.090, 0.022, -0.08, IRON)
lathe([(0.020, 3.495), (0.013, 3.512)] + ring(3.512, 0.014, 0.007) + [(0.010, 3.532)], IRON, 20); ball((0, 0, 3.553), 0.021, GOLD); lathe([(0.008, 3.570), (0.003, 3.600)], GOLD, 14)
# corner drops under the roof's edge
for sx, sy in C: ball((sx * (T + 0.034), sy * (T + 0.034), Z1 + 0.004), 0.0125, GOLD, 1.3, 12, 8)
# ---- snow: a rounded cushion on the roof (thicker to the lee), a cap on the vent, a line on the bar, a collar at the foot
def cushion(cx, cy, z, hx, hy, th, base, name='snow', n=26):
    """over the square |x|<hx, |y|<hy, standing on base(x, y)"""
    v, f = [], []; n = seg(n, 3)
    for j in range(n + 1):
        for i in range(n + 1):
            u, w = -1 + 2 * i / n, -1 + 2 * j / n; k = (1 - abs(u) ** 5) * (1 - abs(w) ** 5); x, y = cx + u * hx, cy + w * hy
            v.append((x, y, base(x, y) + th * max(0.0, k) ** 0.45 * (1 + 0.22 * math.sin(3.1 * u + 1.3 * w) + 0.16 * u) - 0.004))
    for j in range(n):
        for i in range(n): a = j * (n + 1) + i; f.append((a, a + 1, a + n + 2, a + n + 1))
    return mesh(name, v, f, SNOW, angle=180)
R0, R1 = T + 0.040, 0.070
def roofz(x, y):
    h = max(abs(x), abs(y)); t = min(1, max(0, (R0 - h) / (R0 - R1))); return Z1 + 0.012 + (3.375 - Z1 - 0.012) * (t - 0.10 * math.sin(math.pi * t))
cushion(0, 0, 0, R0 - 0.004, R0 - 0.004, 0.034, roofz)
def ventz(x, y): h = max(abs(x), abs(y)); t = min(1, max(0, (0.090 - h) / 0.068)); return 3.445 + 0.055 * (t - 0.08 * math.sin(math.pi * t))
cushion(0, 0, 0, 0.086, 0.086, 0.026, ventz, n=18)
for s in (-1, 1): cushion(s * 0.232, 0, 0, 0.055, 0.009, 0.014, lambda x, y: 2.477, n=10)
v, f = [], []; N = seg(48, 6); prof = [(0.33, -0.01), (0.31, 0.035), (0.27, 0.075), (0.235, 0.102), (0.205, 0.112), (0.185, 0.110), (0.17, 0.09)]; prof = thin(prof, 3)
for r, z in prof:
    for i in range(N): a = 2 * math.pi * i / N; k = 1 + 0.12 * math.sin(a * 2 + 0.6) + 0.06 * math.sin(a * 5); v.append((r * (1 + (k - 1) * (r - 0.17) / 0.16) * math.cos(a), r * (1 + (k - 1) * (r - 0.17) / 0.16) * math.sin(a), z * (0.9 + 0.25 * math.sin(a + 2.0) ** 2) if z > 0 else z))
for j in range(len(prof) - 1):
    for i in range(N): f.append((j * N + i, j * N + (i + 1) % N, (j + 1) * N + (i + 1) % N, (j + 1) * N + i))
mesh('snow_foot', v, f, SNOW, angle=180)
# ---- one object per material, about the middle, in the old model's units
bpy.context.view_layer.update()
for o in objs:
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    for m in list(o.modifiers): bpy.ops.object.modifier_apply(modifier=m.name)
bpy.ops.object.join(); o = bpy.context.object; o.name = 'lamp_post'
k = 1.899 / 3.6
for p in o.data.vertices: p.co = Vector((p.co.x * k, p.co.y * k, (p.co.z - 1.8) * k))
bpy.ops.mesh.uv_texture_add() if not o.data.uv_layers else None
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.normals_make_consistent(inside=False); bpy.ops.object.mode_set(mode='OBJECT')
print('TRIS', sum(len(p.vertices) - 2 for p in o.data.polygons), 'size', [round(d, 3) for d in o.dimensions])
bpy.ops.export_scene.gltf(filepath=sys.argv[1], export_format='GLB', export_yup=True, export_apply=True)

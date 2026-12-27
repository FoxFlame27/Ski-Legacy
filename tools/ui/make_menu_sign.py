"""The main menu's summit sign: the enamel title board with snow lying on it, and the strip of snow for the arrow boards
under it (Blender: `pip install bpy`). python3 make_menu_sign.py <out dir> <altitude text> ; one unit = 100 px of the menu at
1280 x 720, rendered four times as large."""
import bpy, math, random, sys, os
import numpy as np
from mathutils import Vector, noise
OUT, ALT = sys.argv[1], sys.argv[2]
SS, SPP = int(os.environ.get('SS', 4)), int(os.environ.get('SPP', 72))       # (a quick look: SS=2 SPP=12)
FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../native/data/fonts/')
W, H, POST = 3.66, 2.06, 0.56          # the board; where the post runs behind it, from its left
random.seed(4)

def mat(name, col, rough=0.4, metal=0.0, coat=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*col, 1); b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal
    b.inputs['Coat Weight'].default_value = coat; b.inputs['Coat Roughness'].default_value = 0.08
    return m

def lin(h): return tuple(((c / 255) / 12.92 if c / 255 <= 0.04045 else ((c / 255 + 0.055) / 1.055) ** 2.4) for c in bytes.fromhex(h))

def reset(w, h, ss):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'; sc.cycles.samples = SPP; sc.cycles.use_denoising = True; sc.cycles.device = 'CPU'
    sc.render.film_transparent = True; sc.render.resolution_x = int(w * 100 * ss); sc.render.resolution_y = int(h * 100 * ss)
    sc.view_settings.view_transform = 'Standard'; sc.render.image_settings.color_mode = 'RGBA'
    wd = bpy.data.worlds.new('w'); sc.world = wd; wd.use_nodes = True
    N, K = wd.node_tree.nodes, wd.node_tree.links; bg = N['Background']; bg.inputs[1].default_value = 0.66   # (the snowfield below, the pale horizon, the deep sky)
    co = N.new('ShaderNodeTexCoord'); sp = N.new('ShaderNodeSeparateXYZ'); ma = N.new('ShaderNodeMapRange'); ra = N.new('ShaderNodeValToRGB')
    ma.inputs['From Min'].default_value = -1; K.new(co.outputs['Generated'], sp.inputs['Vector']); K.new(sp.outputs['Z'], ma.inputs['Value']); K.new(ma.outputs['Result'], ra.inputs['Fac']); K.new(ra.outputs['Color'], bg.inputs['Color'])
    e = ra.color_ramp.elements; e[0].position = 0.0; e[0].color = (0.62, 0.68, 0.80, 1); e[1].position = 1.0; e[1].color = (0.10, 0.24, 0.62, 1)
    for p_, c_ in ((0.47, (0.80, 0.84, 0.92, 1)), (0.52, (1.0, 0.92, 0.80, 1)), (0.64, (0.42, 0.60, 0.95, 1))): q = e.new(p_); q.color = c_
    s = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); s.data.energy = 3.0; s.data.angle = 0.03; s.data.color = (1, 0.93, 0.82)
    s.rotation_euler = Vector((0.62, -1.0, -0.95)).to_track_quat('-Z', 'Y').to_euler() if False else Vector((0.55, 0.72, -0.80)).to_track_quat('-Z', 'Y').to_euler()
    sc.collection.objects.link(s)
    c = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); c.data.type = 'ORTHO'; c.data.ortho_scale = max(w, h)
    c.location = (0, -10, 0); c.rotation_euler = (math.pi / 2, 0, 0); sc.collection.objects.link(c); sc.camera = c
    return sc

def add(name, me, m):
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); me.materials.append(m); return o

def box(name, x0, x1, y0, y1, z0, z1, m, bevel=0.0):
    v = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    f = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f); me.update(); o = add(name, me, m)
    if bevel:
        b = o.modifiers.new('b', 'BEVEL'); b.width = bevel; b.segments = 4
        for p in me.polygons: p.use_smooth = True
        o.modifiers.new('n', 'WEIGHTED_NORMAL')
    return o

def text(s, size, x, z, y, m, font, track=1.0):
    cu = bpy.data.curves.new(s, 'FONT'); cu.body = s; cu.font = bpy.data.fonts.load(FONT + font, check_existing=True)
    cu.size = size; cu.extrude = 0.010; cu.bevel_depth = 0.004; cu.bevel_resolution = 2; cu.space_character = track
    o = bpy.data.objects.new(s, cu); o.location = (x, y, z); o.rotation_euler = (math.pi / 2, 0, 0)
    bpy.context.scene.collection.objects.link(o); cu.materials.append(m); bpy.context.view_layer.update()
    return o

def fbm(w, h, cells, seed, oct=5):
    rng = np.random.default_rng(seed); out = np.zeros((h, w)); amp = 1.0; tot = 0
    for o in range(oct):
        cx, cz = int(cells * 2 ** o * w / h) + 2, int(cells * 2 ** o) + 2; g = rng.random((cz + 1, cx + 1))
        x = np.linspace(0, cx - 0.001, w); z = np.linspace(0, cz - 0.001, h); ix, iz = x.astype(int), z.astype(int); fx, fz = x - ix, z - iz
        fx = fx * fx * (3 - 2 * fx); fz = (fz * fz * (3 - 2 * fz))[:, None]
        a = g[iz][:, ix] * (1 - fx) + g[iz][:, ix + 1] * fx; b = g[iz + 1][:, ix] * (1 - fx) + g[iz + 1][:, ix + 1] * fx
        out += amp * (a * (1 - fz) + b * fz); tot += amp; amp *= 0.55
    return out / tot

def weather(o, x0, z0, w, h):
    """twenty winters on the enamel: hoar frost creeping in from the edges, thickest low down and in the corners, a few chips
    rusted through at the rim and under the bolts"""
    PX = 420; W_, H_ = int(w * PX), int(h * PX)
    X_ = np.linspace(0, w, W_)[None, :].repeat(H_, 0); Z_ = np.linspace(0, h, H_)[:, None].repeat(W_, 1)      # (row 0 is the lower edge)
    edge = np.minimum(np.minimum(X_, w - X_), np.minimum(Z_, h - Z_)); low = np.minimum(np.minimum(X_, w - X_), Z_)
    big, fine, grain = fbm(W_, H_, 3, 1), fbm(W_, H_, 26, 2), fbm(W_, H_, 160, 3, 3)
    base = np.array(lin('0f3fc4')) * (0.90 + 0.22 * big)[..., None]
    reach = 0.05 + 0.20 * np.clip(big * 2.2 - 0.80, 0, 1) + 0.09 * np.clip(1 - Z_ / 0.6, 0, 1)
    frost = np.clip(1 - low / reach, 0, 1) ** 1.6 * np.clip(fine * 2.6 - 0.92, 0, 1) * (0.55 + 0.9 * grain)
    frost = np.clip(frost * 1.35, 0, 0.72)[..., None]
    chip = ((edge < 0.050 * np.clip(fbm(W_, H_, 9, 7) * 4 - 2.35, 0, 1)))
    streak = np.zeros_like(X_)
    for bx, bz in ((POST, h - 0.20), (POST, 0.20)):
        d = np.hypot(X_ - bx, Z_ - bz); streak = np.maximum(streak, np.clip(1 - d / 0.17, 0, 1) * 0.55)
        run = np.clip(1 - np.abs(X_ - bx - 0.02 * np.sin(Z_ * 9)) / 0.07, 0, 1) * np.clip((bz - Z_) / 0.02, 0, 1) * np.clip(1 - (bz - Z_) / 0.55, 0, 1); streak = np.maximum(streak, run * 0.42 * (0.4 + fine))
    rust = np.array(lin('6a3216')) * (0.6 + 0.8 * grain)[..., None]
    c = base * (1 - streak[..., None]) + rust * streak[..., None] * 0.9; c = np.where(chip[..., None], rust, c); c = c * (1 - frost) + np.array([0.80, 0.86, 0.94]) * frost
    img = bpy.data.images.new('enamel', W_, H_, float_buffer=True); img.colorspace_settings.name = 'Non-Color'
    rough = 0.22 + 0.5 * frost[..., 0] + 0.4 * chip + 0.3 * streak
    img.pixels.foreach_set(np.concatenate([c, rough[..., None]], 2).astype(np.float32).ravel()); img.update()
    me = o.data; uv = me.uv_layers.new(name='uv')
    for l in me.loops: v = me.vertices[l.vertex_index].co; uv.data[l.index].uv = ((v.x - x0) / w, (v.z - z0) / h)
    m = me.materials[0]; N, K = m.node_tree.nodes, m.node_tree.links; b = N['Principled BSDF']
    t = N.new('ShaderNodeTexImage'); t.image = img; K.new(t.outputs['Color'], b.inputs['Base Color']); K.new(t.outputs['Alpha'], b.inputs['Roughness'])
    n = N.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = 1.1; n.inputs['Detail'].default_value = 1; bp = N.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = 0.35; bp.inputs['Distance'].default_value = 0.06
    co = N.new('ShaderNodeTexCoord'); K.new(co.outputs['Object'], n.inputs['Vector']); K.new(n.outputs['Fac'], bp.inputs['Height']); K.new(bp.outputs['Normal'], b.inputs['Normal']); K.new(bp.outputs['Normal'], b.inputs['Coat Normal'])

def snowmat():
    m = mat('snow', (0.90, 0.93, 0.97), 0.62)
    b = m.node_tree.nodes['Principled BSDF']; b.inputs['Subsurface Weight'].default_value = 0.35; b.inputs['Subsurface Radius'].default_value = (0.05, 0.07, 0.10); b.inputs['Subsurface Scale'].default_value = 0.6
    t = m.node_tree.nodes.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value = 60; t.inputs['Detail'].default_value = 6
    bp = m.node_tree.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = 0.22; bp.inputs['Distance'].default_value = 0.012
    m.node_tree.links.new(t.outputs['Fac'], bp.inputs['Height']); m.node_tree.links.new(bp.outputs['Normal'], b.inputs['Normal'])
    return m

def snowcap(x0, x1, z, depth, high, m, seed, over=0.035, step=0.02):
    """snow as it lies along an upper edge: a rounded ridge of changing height, its front lip hanging a little over the face"""
    n = max(8, int((x1 - x0) / step)); K = 20; v = []; f = []
    for i in range(n + 1):
        x = x0 + (x1 - x0) * i / n; e = min(x - x0, x1 - x) / 0.16; end = math.sqrt(max(0.0, 1 - (1 - min(1, e)) ** 2))
        q = 0.72 + 0.34 * noise.noise(Vector((x * 0.9, seed, 0))) + 0.26 * noise.noise(Vector((x * 2.7, seed + 5, 0))) + 0.07 * noise.noise(Vector((x * 8, seed + 9, 0)))
        h = high * max(0.22, q) * end + 0.002; lip = over * (0.55 + 0.9 * max(0, noise.noise(Vector((x * 2.1, seed + 13, 0))) + 0.35)) * end
        for k in range(K + 1):
            a = math.pi * k / K; c, s = math.cos(a), math.sin(a)          # from the front lip over the top to the back
            y = -depth / 2 * (abs(c) ** 0.72) * (1 if c > 0 else -1) - (0.028 * end if c > 0.5 else 0)
            zz = z + h * (abs(s) ** 0.62) - (lip if k == 0 else lip * 0.62 if k == 1 else lip * 0.15 if k == 2 else 0)
            w = 0.010 * noise.noise(Vector((x * 9, a * 3, seed)))
            v.append((x, y, zz + w * end))
    for i in range(n):
        for k in range(K): a = i * (K + 1) + k; f.append((a, a + K + 1, a + K + 2, a + 1))
        a = i * (K + 1); f.append((a, a + K, a + 2 * K + 1, a + K + 1))
    me = bpy.data.meshes.new('cap'); me.from_pydata(v, [], f); me.update()
    for p in me.polygons: p.use_smooth = True
    o = add('cap', me, m); sm = o.modifiers.new('s', 'SUBSURF'); sm.levels = sm.render_levels = 1
    return o

# ---- the title board (its left edge 20 px, its upper edge 52 px inside the picture)
PW, PH, L, T = 4.12, 2.76, 0.20, 0.52
sc = reset(PW, PH, SS)
X, Z = -PW / 2 + L, PH / 2 - T
enamel = mat('enamel', lin('1546c8'), 0.30, 0.0, 0.32); white = mat('white', (0.86, 0.87, 0.88), 0.34, 0, 0.5); steel = mat('steel', (0.55, 0.58, 0.62), 0.34, 1.0); snow = snowmat()
weather(box('board', X, X + W, -0.03, 0.03, Z - H, Z, enamel, 0.014), X, Z - H, W, H)
b = 0.055                                                               # (the white line round it, as on a street sign)
for x0, x1, z0, z1 in ((X + b, X + W - b, Z - b - 0.024, Z - b), (X + b, X + W - b, Z - H + b, Z - H + b + 0.024), (X + b, X + b + 0.024, Z - H + b + 0.024, Z - b - 0.024), (X + W - b - 0.024, X + W - b, Z - H + b + 0.024, Z - b - 0.024)): box('line', x0, x1, -0.034, -0.02, z0, z1, white, 0.002)
bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=0.13, depth=PH + 1, location=(X + POST, 0.17, -0.5 + 0.17 - 0.0))
p = bpy.context.object; p.data.materials.append(steel); bpy.ops.object.shade_smooth()
p.location.z = Z + 0.27 - (PH + 1) / 2
for z in (Z - 0.20, Z - H + 0.20):                                      # (the bolts through to the post's clamp)
    bpy.ops.mesh.primitive_cylinder_add(vertices=6, radius=0.075, depth=0.05, location=(X + POST, -0.05, z), rotation=(math.pi / 2, 0.3, 0)); o = bpy.context.object; o.data.materials.append(steel)
    o.modifiers.new('b', 'BEVEL').width = 0.008
    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=0.105, depth=0.012, location=(X + POST, -0.036, z), rotation=(math.pi / 2, 0, 0)); bpy.context.object.data.materials.append(steel)
x = X + 0.86
leg = text('LEGACY', 1.0, x, 0, -0.035, white, 'barlow-condensed-800-italic.ttf')
cap = 0.625; fit = cap / 0.532; leg.data.size = fit; bpy.context.view_layer.update()
gap = 0.245
leg.location.z = Z - H + gap
ski = text('SKI', fit, x + cap * 0.0, Z - H + 2 * gap + cap - 0.03, -0.035, white, 'barlow-condensed-800-italic.ttf')
alt = text(ALT, 0.36, 0, 0, -0.035, white, 'barlow-condensed-700-italic.ttf'); alt.location = (x + leg.dimensions.x - alt.dimensions.x - 0.04, -0.035, Z - H + 2 * gap + cap - 0.03)
snowcap(X - 0.015, X + W + 0.02, Z - 0.004, 0.20, 0.155, snow, 3.7)
bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=0.150, location=(X + POST, 0.15, Z + 0.275)); o = bpy.context.object; o.scale = (1, 1, 0.62); o.data.materials.append(snow); bpy.ops.object.shade_smooth()
sc.render.filepath = os.path.join(OUT, 'sign.png'); bpy.ops.render.render(write_still=True)

# ---- the snow on an arrow board: 4 m of it, cut in three by the menu (its ends as they are, its middle as long as need be)
sc = reset(4.0, 0.36, SS); snow = snowmat()
b = box('b', -1.94, 1.94, -0.02, 0.02, -1.0, -0.06, mat('w', (0.8, 0.8, 0.8)), 0.0); b.is_holdout = True
snowcap(-1.95, 1.95, -0.064, 0.15, 0.105, snow, 8.3, 0.028)
sc.render.filepath = os.path.join(OUT, 'strip.png'); bpy.ops.render.render(write_still=True)
print('done')

#!/usr/bin/env python3
"""The glove you see at the wheel: public/models/drive_glove.glb (a left hand; the game mirrors it for the right one).
A real hand (hand/left.glb: the rigged "generic-hand" of the WebXR input profiles, MIT) is closed round the steering
wheel's rim the way a hand closes: every joint bends until its piece of finger touches. Then it is dressed in thin
leather: seams with their stitches, darts on the back, folds at the joints, a strap round the wrist.
Frame: the rim along +Y (the thumb's side up), +X the back of the hand, +Z ahead; metres.
   python tools/gear/drive_glove.py [out.glb]      (needs Blender's bpy, numpy, scipy)"""
import bpy, json, math, os, struct, sys, io
import numpy as np
from scipy.optimize import minimize
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', '..', 'public', 'models', 'drive_glove.glb'))
TMP = os.environ.get('TMPDIR', '/tmp'); PX = 1024
LEATHER = .0011; RIM = .0205 + LEATHER
FN = ('index', 'middle', 'ring', 'pinky'); SEG = ('phalanx-proximal', 'phalanx-intermediate', 'phalanx-distal')
norm = lambda a: a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)
smooth = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
gauss = lambda x, w: np.exp(-(x / w) ** 2)

# ------------------------------------------------------------------------------------------------ the hand as it comes
bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=os.path.join(HERE, 'hand', 'left.glb'))
src = bpy.data.objects['l_handMeshNode']; arm = bpy.data.objects['Armature']; M0 = np.diag([-1., 1., -1.])   # (its fingers along -Z, its palm to +X)
P = np.array([src.matrix_world @ v.co for v in src.data.vertices]) @ M0; F = [tuple(p.vertices) for p in src.data.polygons]
names = [g.name for g in src.vertex_groups]; W = np.zeros((len(P), len(names)))
for v in src.data.vertices:
    for g in v.groups: W[v.index, g.group] = g.weight
W /= W.sum(1, keepdims=True); J = {b.name: np.array(arm.matrix_world @ b.head_local) @ M0 for b in arm.data.bones}; I = {n: i for i, n in enumerate(names)}

# ------------------------------------------------------------------------------------------------ closing it
def rot(a, t):
    a = norm(np.asarray(a, float)); K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]]); return np.eye(3) + np.sin(t) * K + (1 - np.cos(t)) * K @ K
def about(R, c): M = np.eye(4); M[:3, :3] = R; M[:3, 3] = c - R @ c; return M
def quat(R):
    q = np.empty(4); t = np.trace(R)
    if t > 0: s = 2 * np.sqrt(t + 1); q[:] = s / 4, (R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s
    else:
        i = int(np.argmax(np.diag(R))); j, k = (i + 1) % 3, (i + 2) % 3; s = 2 * np.sqrt(1 + R[i, i] - R[j, j] - R[k, k])
        q[0] = (R[k, j] - R[j, k]) / s; q[1 + i] = s / 4; q[1 + j] = (R[j, i] + R[i, j]) / s; q[1 + k] = (R[k, i] + R[i, k]) / s
    return norm(q)
def qm(a, b): return np.r_[a[0] * b[0] - a[1:] @ b[1:], a[0] * b[1:] + b[0] * a[1:] + np.cross(a[1:], b[1:])]
def skin(P, W, Ms):   # (dual quaternions: the joints keep their thickness)
    Q, D = [], []
    for n in names:
        q = quat(Ms[n][:3, :3]); q = -q if Q and q @ Q[0] < 0 else q; Q.append(q); D.append(.5 * qm(np.r_[0, Ms[n][:3, 3]], q))
    q = W @ np.array(Q); e = W @ np.array(D); n = np.linalg.norm(q, axis=1, keepdims=True); q = q / n; e = e / n
    w, v, ew, ev = q[:, :1], q[:, 1:], e[:, :1], e[:, 1:]
    return P + 2 * np.cross(v, np.cross(v, P) + w * P) + 2 * (w * ev - ew * v + np.cross(v, ev))
TILT, LAY, AHEAD, SPREAD = -.18, -.25, .025, dict(index=.075, middle=.02, ring=-.045, pinky=-.11)
base = rot((1, 0, 0), TILT) @ rot((0, 1, 0), LAY); off = lambda X: np.hypot(X[:, 0], X[:, 2])
nail = norm(np.cross(J['thumb-phalanx-distal'] - J['thumb-phalanx-proximal'], (0, 0, 1.)))
def rig(t, fl, th):
    B = np.eye(4); B[:3, :3] = base; B[:3, 3] = t - base @ J['middle-finger-phalanx-proximal']; Ms = {n: B for n in names}
    for f in FN:
        c = B
        for s, seg in enumerate(SEG):
            n = f'{f}-finger-{seg}'; ax = np.cross(J[f'{f}-finger-' + (SEG[s + 1] if s < 2 else 'tip')] - J[n], (-1., 0, 0))
            c = c @ about((rot((1, 0, 0), SPREAD[f]) if s == 0 else np.eye(3)) @ rot(ax, fl[f][s]), J[n]); Ms[n] = c
        Ms[f'{f}-finger-tip'] = c
    m = B @ about(rot((1, 0, 0), th[0]) @ rot((0, 1, 0), th[1]) @ rot((0, 0, 1), th[2]), J['thumb-metacarpal']); Ms['thumb-metacarpal'] = m
    m = m @ about(rot(nail, th[3]), J['thumb-phalanx-proximal']); Ms['thumb-phalanx-proximal'] = m
    m = m @ about(rot(nail, th[4]), J['thumb-phalanx-distal']); Ms['thumb-phalanx-distal'] = Ms['thumb-tip'] = m
    return Ms
fl = {f: [0, 0, 0] for f in FN}; th = [0] * 5; t = np.array([.055, 0, AHEAD])
pm = (W[:, [i for n, i in I.items() if n.endswith('metacarpal') or n == 'wrist']].sum(1) > .6) & (W[:, I['thumb-metacarpal']] < .3)
for _ in range(30): t[0] -= (off(skin(P[pm], W[pm], rig(t, fl, th))).min() - RIM) * .8
for f in FN:
    for s, seg in enumerate(SEG):
        v = W[:, [I[f'{f}-finger-{seg}']] + ([I[f'{f}-finger-tip']] if s == 2 else [])].sum(1) > .75; lo, hi = 0., (1.45, 1.75, 1.1)[s]
        for _ in range(14):
            fl[f][s] = a = (lo + hi) / 2
            if off(skin(P[v], W[v], rig(t, fl, th))).min() > RIM: lo = a
            else: hi = a
    print(f, np.degrees(fl[f]).round())
tv = W[:, [i for n, i in I.items() if n.startswith('thumb')]].sum(1) > .5; tp = W[:, [I['thumb-tip'], I['thumb-phalanx-distal']]].sum(1) > .8
LIM = np.array([[-.75, .5], [-.7, .7], [-.6, .6], [-.05, .75], [-.1, .75]])
def cost(x):   # the thumb's pad on the rim's near side, up along it and a little inwards
    Ms = rig(t, fl, x); pen = np.clip(RIM - off(skin(P[tv], W[tv], Ms)), 0, None); tip = (Ms['thumb-tip'] @ np.r_[J['thumb-tip'], 1])[:3]; x = np.array(x)
    return 4e4 * (pen ** 2).sum() + 1e5 * (off(skin(P[tp], W[tp], Ms)).min() - RIM) ** 2 + 900 * ((tip - (-.022, .062, -.024)) ** 2).sum() + .02 * (x ** 2).sum() + 8 * (np.clip(LIM[:, 0] - x, 0, None) ** 2 + np.clip(x - LIM[:, 1], 0, None) ** 2).sum()
r = min((minimize(cost, s0, method='Nelder-Mead', options=dict(maxiter=700, xatol=1e-3, fatol=1e-6, adaptive=True)) for s0 in ([-.6, -.1, .5, .3, .2], [0, 0, 0, .2, .2], [-.4, .4, 0, .3, .3])), key=lambda q: q.fun)
th = list(r.x); Ms = rig(t, fl, th); print('thumb', np.degrees(th).round(), 'left over %.3f' % r.fun)
at = lambda n, p: (Ms[n] @ np.r_[p, 1])[:3]
wrist = at('wrist', J['wrist']); fore = Ms['wrist'][:3, :3] @ np.array([0, 0, -1.])
print('G_WRIST(%.4f, %.4f, %.4f), G_ARM(%.3f, %.3f, %.3f)' % (*wrist, *fore))

# ------------------------------------------------------------------------------------------------ finer, with its weights
def fine(levels, relax=0):
    me = bpy.data.meshes.new('h'); me.from_pydata(P.tolist(), [], F); at_ = []
    for i in range(len(names)): a = me.attributes.new(f'w{i}', 'FLOAT', 'POINT'); a.data.foreach_set('value', W[:, i].astype(np.float32))
    o = bpy.data.objects.new('h', me); bpy.context.scene.collection.objects.link(o); bpy.context.view_layer.objects.active = o; bpy.ops.object.select_all(action='DESELECT'); o.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.remove_doubles(threshold=1e-6); bpy.ops.mesh.tris_convert_to_quads(face_threshold=.9, shape_threshold=.9); bpy.ops.mesh.normals_make_consistent(inside=False); bpy.ops.object.mode_set(mode='OBJECT')
    m = o.modifiers.new('s', 'SUBSURF'); m.levels = levels; bpy.ops.object.modifier_apply(modifier='s'); me = o.data; n = len(me.vertices)
    X = np.empty(n * 3); me.vertices.foreach_get('co', X); w = np.empty((n, len(names))); b = np.empty(n)
    for i in range(len(names)): me.attributes[f'w{i}'].data.foreach_get('value', b); w[:, i] = b
    return o, X.reshape(-1, 3), w / w.sum(1, keepdims=True)
def place(o, X):
    o.data.vertices.foreach_set('co', X.ravel()); o.data.update(); n = np.empty(len(X) * 3); o.data.vertices.foreach_get('normal', n) if False else o.data.vertex_normals.foreach_get('vector', n); return n.reshape(-1, 3)

# ------------------------------------------------------------------------------------------------ the leather, drawn on the open hand
CUFF = -.100
def rough(p, k, s): return np.sin(p[:, 0] * k + s + 1.7 * np.sin(p[:, 1] * k * .8)) * np.sin(p[:, 1] * k * .9 + 2 * s + 1.3 * np.sin(p[:, 2] * k * .7)) * np.sin(p[:, 2] * k * 1.1 + .5 * s)
def chain(p, pts):   # the nearest place on a broken line: how far along, the way from it, its direction
    best = np.full(len(p), 1e9); s = np.zeros(len(p)); r = np.zeros_like(p); d = np.zeros_like(p); at_ = 0
    for k, (a, b) in enumerate(zip(pts, pts[1:])):
        L = np.linalg.norm(b - a); u = (b - a) / L; h = (p - a) @ u; h = np.clip(h, -.02 if k == 0 else 0, L + (.02 if k == len(pts) - 2 else 0)); q = p - a - h[:, None] * u; e = np.linalg.norm(q, axis=1); m = e < best
        best[m] = e[m]; s[m] = at_ + h[m]; r[m] = q[m]; d[m] = u; at_ += L
    return s, r, d, best
def stretch(X):   # (the wrist drawn out into a short cuff)
    X = X.copy(); z = X[:, 2]; k = z < -.058; X[k, 2] = -.058 + (z[k] + .058) * (CUFF + .058) / (P[:, 2].min() + .058); return X
def leather(X, w):
    """how far the leather stands off the hand there; how light it is (seams dark, thread light)"""
    h = np.full(len(X), LEATHER); c = np.ones(len(X)); thread = np.zeros(len(X)); z = X[:, 2]
    def seam(d, s, on, side=1, deep=.00055, lay=.0016, stitch=True):
        nonlocal h, c, thread
        h = h + on * (-deep * gauss(d, .0006) + .00030 * gauss(np.abs(d) - .0013, .0008)); c = c * (1 - .55 * on * gauss(d, .0007))
        if stitch:
            u = (s / .0034) % 1; t_ = on * smooth(.10, .2, u) * (1 - smooth(.72, .82, u)) * gauss(d - side * lay, .00042); h = h + .00032 * t_; thread = np.maximum(thread, t_)
    for f in FN:
        n = [I[f'{f}-finger-{x}'] for x in (*SEG, 'tip')]; on = smooth(.35, .75, w[:, n].sum(1)); pts = [J[f'{f}-finger-{x}'] for x in (*SEG, 'tip')]
        s, r, d, e = chain(X, pts); bk = norm(np.array([1., 0, 0]) - d * d[:, :1]); sd = np.cross(d, bk); a = np.arctan2((r * sd).sum(1), (r * bk).sum(1)); e = np.maximum(e, .003)
        for q in (-1, 1): seam((a * q - 1.25) * e, s, on * (a * q > 0) * smooth(.004, .010, s), 1)
        for k, x in enumerate(np.cumsum([0] + [np.linalg.norm(b - a_) for a_, b in zip(pts, pts[1:])])[:3]):
            u = s - x; back = smooth(.2, .9, np.cos(a)); palm = smooth(.0, .8, -np.cos(a))
            if k: h += on * (back * (-.00030 * gauss(u - .0025, .0008) - .00036 * gauss(u, .0009) - .00028 * gauss(u + .0028, .0008) + .0004 * gauss(u, .006)) + palm * (-.0007 * gauss(u, .0011) - .0004 * gauss(u - .0042, .0010) + .0005 * gauss(u, .006)))
            else: h += on * back * .0005 * gauss(u, .009)
    # the thumb: sewn in round its root, a seam up either side
    n = [I['thumb-metacarpal'], I['thumb-phalanx-proximal'], I['thumb-phalanx-distal'], I['thumb-tip']]; T = [J[names[i]] for i in n]; on = smooth(.35, .75, w[:, n].sum(1)); s, r, d, e = chain(X, T); bk = norm(nail - d * (d @ nail)[:, None]); bk = -bk
    sd = np.cross(d, bk); a = np.arctan2((r * sd).sum(1), (r * bk).sum(1)); L = np.linalg.norm(T[1] - T[0]); e = np.maximum(e, .004); s0 = L * .62 + .004 * np.cos(a)
    seam(s - s0, a * .016, on * smooth(.05, .3, w[:, n[0]] + w[:, n[1]]), -1)
    for q in (-1, 1): seam((a * q - 1.35) * e, s, on * (a * q > 0) * smooth(s0 + .001, s0 + .004, s), 1)
    for k, x in ((1, L), (2, L + np.linalg.norm(T[2] - T[1]))):
        u = s - x; back = smooth(.2, .9, np.cos(a)); palm = smooth(0, .8, -np.cos(a))
        h += on * (back * (-.00034 * gauss(u - .003, .0009) - .00042 * gauss(u, .0010) - .00034 * gauss(u + .0032, .0009)) + palm * (-.0006 * gauss(u, .0012) - .0004 * gauss(u + .005, .0011)))
    # three darts on the back
    N0 = smooth(.006, .012, X[:, 0] - (-.0315 * 0 + .034))
    for f, g in zip(FN, FN[1:]):
        A = (J[f'{f}-finger-{SEG[0]}'] + J[f'{g}-finger-{SEG[0]}']) / 2; B = A * .45 + (J[f'{f}-finger-metacarpal'] + J[f'{g}-finger-metacarpal']) / 2 * .55; A = A * .9 + B * .1
        u = norm((B - A)[1:]); q = X[:, 1:] - A[1:]; l = q @ u; dd = q @ np.array([-u[1], u[0]]); L_ = np.linalg.norm((B - A)[1:]); up = smooth(.030, .038, X[:, 0]) * smooth(0, .006, l) * (1 - smooth(L_ - .006, L_, l)) * (w[:, [i for n_, i in I.items() if 'phalanx' in n_ or 'tip' in n_]].sum(1) < .6)
        h += up * (.0009 * gauss(dd, .0011) - .0004 * gauss(np.abs(dd) - .0024, .0007)); c *= 1 - .4 * up * gauss(np.abs(dd) - .0024, .0007)
        k_ = (l / .0034) % 1; t_ = up * smooth(.1, .2, k_) * (1 - smooth(.72, .82, k_)) * gauss(np.abs(dd) - .0036, .0004); h += .0003 * t_; thread = np.maximum(thread, t_)
    # the wrist: gathered folds above the strap, the strap with its two rows of stitches and its press stud, the hem
    an = np.arctan2(X[:, 1] + .008, X[:, 0] - .037); wob = .0016 * np.sin(an * 3 + 1) + .0009 * np.sin(an * 7)
    zz = z + wob; h += -.0006 * smooth(-.056, -.047, z) * (1 - smooth(-.036, -.018, z)) * (.5 + .5 * np.sin(zz * 1150 + 1.2 * np.sin(an * 5))) * (.6 + .4 * np.sin(an * 2 + 1))
    st = smooth(-.0750, -.0742, z) * (1 - smooth(-.0578, -.0570, z)); h += .0013 * st; c *= 1 - .5 * (gauss(z + .0752, .0006) + gauss(z + .0568, .0006))
    for z0 in (-.0726, -.0594): u = (an * .030 / .0034) % 1; t_ = smooth(.1, .2, u) * (1 - smooth(.72, .82, u)) * gauss(z - z0, .00042); h += .0003 * t_; thread = np.maximum(thread, t_)
    he = smooth(CUFF + .0068, CUFF + .0060, z) if False else 1 - smooth(CUFF + .0060, CUFF + .0068, z); h += .0007 * he; c *= 1 - .45 * gauss(z - CUFF - .0070, .0006)
    # soft leather is never quite even
    h += .00016 * rough(X, 210, .4) + .00010 * rough(X, 460, 1.9) + .00005 * rough(X, 1150, 3.1); c *= 1 + .07 * rough(X, 120, 2.2) + .05 * rough(X, 340, .7)
    return h, np.clip(c, .25, 1.15), thread

def dressed(levels):
    o, X, w = fine(levels); h, c, thr = leather(X, w); Y = skin(stretch(X), w, Ms)
    N = place(o, Y); Y = Y + N * h[:, None]
    q = off(Y); k = np.clip((RIM - LEATHER * .75) / np.maximum(q, 1e-6), 1, None); Y[:, 0] *= k; Y[:, 2] *= k   # (what the rim presses flat)
    N = place(o, Y); return o, Y, c, thr
low, Yl, _, _ = dressed(2); high, Yh, c, thr = dressed(4); print('fine', len(Yh), 'corners')
dc = low.modifiers.new('d', 'DECIMATE'); dc.ratio = float(os.environ.get('TRIS', '13000')) / sum(len(p.vertices) - 2 for p in low.data.polygons); bpy.context.view_layer.objects.active = low; bpy.ops.object.modifier_apply(modifier='d')
for o in (low, high): o.data.polygons.foreach_set('use_smooth', np.ones(len(o.data.polygons), bool))
# ------------------------------------------------------------------------------------------------ one picture for it
bpy.ops.object.select_all(action='DESELECT'); low.select_set(True); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.smart_project(angle_limit=math.radians(70), island_margin=.006, area_weight=.4); bpy.ops.object.mode_set(mode='OBJECT')
a = high.data.attributes.new('tone', 'FLOAT_COLOR', 'POINT'); col = np.ones((len(Yh), 4), np.float32); col[:, 0] = c * .62; col[:, 1] = thr; a.data.foreach_set('color', col.ravel())
mh = bpy.data.materials.new('high'); mh.use_nodes = True; nt = mh.node_tree; vc = nt.nodes.new('ShaderNodeVertexColor'); vc.layer_name = 'tone'; em = nt.nodes.new('ShaderNodeEmission'); nt.links.new(vc.outputs[0], em.inputs[0]); outn = next(n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL'); pb = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'); high.data.materials.clear(); high.data.materials.append(mh)
ml = bpy.data.materials.new('low'); ml.use_nodes = True; tex = ml.node_tree.nodes.new('ShaderNodeTexImage'); ml.node_tree.nodes.active = tex; low.data.materials.clear(); low.data.materials.append(ml)
bpy.ops.mesh.primitive_torus_add(major_radius=.166, minor_radius=.0200, major_segments=96, minor_segments=32, location=(-.166, 0, 0)); rim = bpy.context.object   # (the wheel: the hand's own shade on the side that holds it; the rim runs along Y here, in the plane of X and Y)
S = bpy.context.scene; S.render.engine = 'CYCLES'; S.cycles.device = 'CPU'; S.render.threads_mode = 'FIXED'; S.render.threads = 3; S.render.bake.use_selected_to_active = True; S.render.bake.cage_extrusion = .0018; S.render.bake.max_ray_distance = .004; S.render.bake.margin = 6
wd = bpy.data.worlds.new('w'); S.world = wd; wd.light_settings.distance = .05
def bake(kind, spp, hi=True):
    im = bpy.data.images.new(kind, PX, PX, float_buffer=True, alpha=False); im.colorspace_settings.name = 'Non-Color'; tex.image = im; S.cycles.samples = spp
    bpy.ops.object.select_all(action='DESELECT'); S.render.bake.use_selected_to_active = hi
    if hi: high.select_set(True)
    low.select_set(True); bpy.context.view_layer.objects.active = low; low.hide_render = False; high.hide_render = not hi; bpy.ops.object.bake(type=kind)
    a = np.empty(PX * PX * 4, np.float32); im.pixels.foreach_get(a); return a.reshape(PX, PX, 4)[..., :3]
nm = bake('NORMAL', 4); nt.links.new(em.outputs[0], outn.inputs[0]); tone = bake('EMIT', 2); shade = bake('AO', 48, False)[..., 0]
# (sRGB; the thread light on the dark leather: the game multiplies the glove's colour over it)
g = tone[..., 0]; g = g * (1 - tone[..., 1]) + tone[..., 1] * 1.0
base_ = np.clip(np.stack([g * (1 + .02 * (1 - tone[..., 1])), g, g * (1 - .03 * (1 - tone[..., 1]))], -1), 0, 1); base_ = np.where(base_ <= .0031308, base_ * 12.92, 1.055 * np.maximum(base_, 1e-9) ** (1 / 2.4) - .055)
def pic(a, fmt, **k): b = io.BytesIO(); Image.fromarray((np.clip(a[::-1], 0, 1) * 255).round().astype('u1')).save(b, fmt, **k); return b.getvalue()
imgs = [pic(nm, 'PNG', optimize=True), pic(base_, 'JPEG', quality=94, subsampling=0)]
# ------------------------------------------------------------------------------------------------ out (the shade rides in the length of the normals, as in fp_glove.py)
me = low.data; me.calc_loop_triangles(); nl = len(me.loops); lv = np.empty(nl, int); me.loops.foreach_get('vertex_index', lv); uv = np.empty(nl * 2); me.uv_layers.active.data.foreach_get('uv', uv); uv = uv.reshape(-1, 2)
V = np.empty(len(me.vertices) * 3); me.vertices.foreach_get('co', V); V = V.reshape(-1, 3); N = np.empty(len(V) * 3); me.vertex_normals.foreach_get('vector', N); N = N.reshape(-1, 3)
tri = np.empty(len(me.loop_triangles) * 3, int); me.loop_triangles.foreach_get('loops', tri); key, ix = np.unique(np.c_[lv, (uv * 65536).round()].astype(np.int64), axis=0, return_inverse=True); ix = ix.ravel(); first = np.zeros(len(key), int); first[ix] = np.arange(nl); v = lv[first]; uv = uv[first]
s = shade[np.clip((uv[:, 1] * PX).astype(int), 0, PX - 1), np.clip((uv[:, 0] * PX).astype(int), 0, PX - 1)]; sv = np.bincount(v, s, len(V)) / np.maximum(np.bincount(v, minlength=len(V)), 1); ao = np.clip(sv[v], .12, 1)
arr = [V[v].astype('<f4'), (norm(N[v]) * ao[:, None]).astype('<f4'), np.c_[uv[:, 0], 1 - uv[:, 1]].astype('<f4'), ix[tri].astype('<u4')]; bin_, views = b'', []
for a, tg in zip(arr, (34962, 34962, 34962, 34963)): bin_ += b'\0' * (-len(bin_) % 4); views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': a.nbytes, 'target': tg}); bin_ += a.tobytes()
for b in imgs: bin_ += b'\0' * (-len(bin_) % 4); views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': len(b)}); bin_ += b
bin_ += b'\0' * (-len(bin_) % 4)
j = {'asset': {'version': '2.0', 'generator': 'tools/gear/drive_glove.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'name': 'drive_glove', 'mesh': 0}], 'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 3, 'material': 0}]}],
     'materials': [{'name': 'glove', 'pbrMetallicRoughness': {'baseColorFactor': [.1, .1, .1, 1], 'baseColorTexture': {'index': 1}, 'roughnessFactor': .62, 'metallicFactor': 0}, 'normalTexture': {'index': 0}}],
     'textures': [{'source': 0, 'sampler': 0}, {'source': 1, 'sampler': 0}], 'samplers': [{'magFilter': 9729, 'minFilter': 9987}], 'images': [{'bufferView': 4, 'mimeType': 'image/png'}, {'bufferView': 5, 'mimeType': 'image/jpeg'}],
     'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': len(v), 'type': 'VEC3', 'min': arr[0].min(0).tolist(), 'max': arr[0].max(0).tolist()}, {'bufferView': 1, 'componentType': 5126, 'count': len(v), 'type': 'VEC3'}, {'bufferView': 2, 'componentType': 5126, 'count': len(v), 'type': 'VEC2'}, {'bufferView': 3, 'componentType': 5125, 'count': len(tri), 'type': 'SCALAR'}], 'bufferViews': views, 'buffers': [{'byteLength': len(bin_)}]}
j = json.dumps(j, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
open(OUT, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(j) + len(bin_)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(bin_), b'BIN\0') + bin_)
print('drive_glove', len(tri) // 3, 'triangles', os.path.getsize(OUT) // 1024, 'KB')

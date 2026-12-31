"""The spruces' branch textures, photographed from real geometry (Blender, `pip install bpy`): a branch with its side
twigs and hanging twiglets, tens of thousands of single needles, and snow lying on it as one settled, lumpy sheet.
Seen from straight above under an even white sky, so the picture is the colour with the light that gets down between the
needles; a second picture has the surface's direction (the normal map).
  python make_sprays.py <outdir> [pixels] [name ...]    green.png snowy.png sparse.png shoots.png + *_n.png  (make_trees.py puts them together)"""
import bpy, sys, math, os
import numpy as np
from scipy import ndimage as nd
out = sys.argv[1]; N = int(sys.argv[2]) if len(sys.argv) > 2 else 1024; os.makedirs(out, exist_ok=True)

def srgb(h): return tuple(((int(h[i:i + 2], 16) / 255 + .055) / 1.055) ** 2.4 if int(h[i:i + 2], 16) > 10 else int(h[i:i + 2], 16) / 255 / 12.92 for i in (1, 3, 5))
def material(name, vcol=None, col=None, rough=.8):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; b = t.nodes['Principled BSDF']; b.inputs['Roughness'].default_value = rough; b.inputs['Specular IOR Level'].default_value = .1
    if vcol: a = t.nodes.new('ShaderNodeAttribute'); a.attribute_name = vcol; t.links.new(a.outputs['Color'], b.inputs['Base Color'])
    else: b.inputs['Base Color'].default_value = (*col, 1)
    return m
def mesh(name, V, F, mat, col=None, smooth=False):
    me = bpy.data.meshes.new(name); V = np.asarray(V, np.float32); F = np.asarray(F, np.int32); k = F.shape[1]
    me.vertices.add(len(V)); me.vertices.foreach_set('co', V.ravel()); me.loops.add(F.size); me.loops.foreach_set('vertex_index', F.ravel())
    me.polygons.add(len(F)); me.polygons.foreach_set('loop_start', np.arange(0, F.size, k, dtype=np.int32)); me.update(calc_edges=True)
    if col is not None: a = me.color_attributes.new('col', 'FLOAT_COLOR', 'POINT'); a.data.foreach_set('color', np.c_[col, np.ones(len(col))].astype(np.float32).ravel())
    if smooth: me.polygons.foreach_set('use_smooth', np.ones(len(F), bool))
    me.materials.append(mat); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); return o

def branch(rng, dense):
    """twigs as polylines (points, thickness, age 0 old .. 1 this year's): the axis along x from 0 to 1, y sideways, z up"""
    T = []
    n = 26; x = np.linspace(0, .985, n); wob = np.cumsum(rng.normal(0, .0035, n)); wob -= np.linspace(0, wob[-1], n)
    axis = np.c_[x, wob, .012 * np.sin(x * 5) - .02 * x ** 2]; T.append((axis, .0105, .35))
    s = .045
    k = 0
    while s < .955:
        side = 1 if k % 2 else -1; k += 1
        p = np.array([np.interp(s, x, axis[:, i]) for i in range(3)])
        # the outline: broad in the inner third, a rounded, uneven tip
        L = (.47 * min(1, s * 5 + .32) * (1 - s) ** .62 + .035) * rng.uniform(.70, 1.12) * (.92 if dense else .86)
        a = side * math.radians(rng.uniform(46, 62) - 14 * s); m = max(4, int(L / .028)); t = np.linspace(0, 1, m); cur = -side * rng.uniform(.10, .42)
        ang = a + cur * t; st = L / (m - 1); q = np.c_[np.cumsum(np.r_[0, np.cos(ang[:-1])]) * st, np.cumsum(np.r_[0, np.sin(ang[:-1])]) * st, -(.10 * t + .22 * t ** 2) * L + rng.normal(0, .012)] + p
        T.append((q, .0052, .45))
        # its own twiglets, both sides, the longer ones near its base; some hang
        u = .10; j = 0
        while u < .97:
            sd = 1 if j % 2 else -1; j += 1; b = np.array([np.interp(u, t, q[:, i]) for i in range(3)]); l = (.17 * (1 - u) ** .7 + .026) * min(1, L / .24) * rng.uniform(.6, 1.2)
            aa = np.interp(u, t, ang) + sd * math.radians(rng.uniform(34, 58)); mm = max(3, int(l / .02)); tt = np.linspace(0, 1, mm); hang = rng.uniform(.05, .5)
            an = aa - sd * rng.uniform(0, .35) * tt; w = np.c_[b[0] + np.cumsum(np.r_[0, np.cos(an[:-1])]) * l / (mm - 1), b[1] + np.cumsum(np.r_[0, np.sin(an[:-1])]) * l / (mm - 1), b[2] - hang * l * tt ** 1.5 - rng.uniform(0, .008)]
            T.append((w, .0030, rng.uniform(.5, 1)))
            u += rng.uniform(.060, .105) * (1 if dense else 1.5) * max(.7, .16 / max(L, .1) * .7)
        s += rng.uniform(.018, .031) * (1 if dense else 1.45)
    # (the whole of it inside the picture, the tip fading out in single shoots)
    m = max(q[:, 0].max() for q, _, _ in T) + .02
    return [(q * np.array([.985 / m, 1, 1]), r, a) for q, r, a in T]

def sticks(T):
    V, F = [], []
    for q, r, _ in T:
        d = np.gradient(q, axis=0); d /= np.linalg.norm(d, axis=1, keepdims=True) + 1e-9; sd = np.cross(d, [0, 0, 1.]); sd /= np.linalg.norm(sd, axis=1, keepdims=True) + 1e-9; up = np.cross(sd, d); o = len(V)
        rr = r * np.linspace(1, .4, len(q))
        for i in range(len(q)):
            for k in range(5): a = k * 2 * math.pi / 5; V.append(q[i] + (sd[i] * math.cos(a) + up[i] * math.sin(a)) * rr[i])
        for i in range(len(q) - 1):
            for k in range(5): a, b = o + i * 5 + k, o + i * 5 + (k + 1) % 5; F.append((a, b, b + 5, a + 5))
    return V, F

OLD, MID, NEW = map(np.array, (srgb('#212d20'), srgb('#35482f'), srgb('#5a6e42')))
def needles(T, rng):
    P, D, S, K = [], [], [], []
    for q, r, age in T:
        seg = np.linalg.norm(np.diff(q, axis=0), axis=1); L = seg.sum(); n = int(L / .00062)
        if n < 6: continue
        c = np.r_[0, np.cumsum(seg)]; t = np.sort(rng.random(n)) * L; p = np.c_[[np.interp(t, c, q[:, i]) for i in range(3)]].T
        g = np.gradient(q, axis=0); g /= np.linalg.norm(g, axis=1, keepdims=True) + 1e-9; d = np.c_[[np.interp(t, c, g[:, i]) for i in range(3)]].T
        a = np.where(rng.random(n) < .82, rng.uniform(-.35, math.pi + .35, n), rng.uniform(0, 2 * math.pi, n)); sd = np.cross(d, [0, 0, 1.]); sd /= np.linalg.norm(sd, axis=1, keepdims=True) + 1e-9; up = np.cross(sd, d)
        lean = np.radians(rng.uniform(34, 62, n)) * np.clip(1.15 - .55 * t / L, .5, 1.1); R = sd * np.cos(a)[:, None] + up * np.sin(a)[:, None]
        P.append(p + R * r * .4); D.append(d * np.cos(lean)[:, None] + R * np.sin(lean)[:, None]); S.append(rng.uniform(.0125, .0195, n) * (1 - .35 * (t / L) ** 3) * (1 if r < .008 else 1.1))
        k = np.clip(age * .55 + .55 * (t / L) ** 2 * age + rng.normal(0, .16, n), 0, 1); K.append(np.where(k[:, None] < .5, OLD + (MID - OLD) * k[:, None] * 2, MID + (NEW - MID) * (k[:, None] * 2 - 1)))
    P, D, S, K = map(np.concatenate, (P, D, S, K)); n = len(P); w = np.cross(D, [0, 0, 1.]); w /= np.linalg.norm(w, axis=1, keepdims=True) + 1e-9; h = np.cross(w, D); W = .00095
    tip = P + D * S[:, None]; mid = P + D * S[:, None] * .45; tip[:, 2] -= S * .06
    V = np.stack([P - w * W * .5, P + w * W * .5, mid - w * W, mid + h * W * .9, mid + w * W, tip], 1).reshape(-1, 3); o = np.arange(n)[:, None] * 6
    F = np.concatenate([o + [0, 3, 2], o + [0, 1, 3], o + [1, 4, 3], o + [2, 3, 5], o + [3, 4, 5]]); print('needles', n); return V, F, np.repeat(K, 6, 0)

def snow(T, rng, amount):
    """where the twigs are close, snow settles and bridges: a height field over their density, broken into loads"""
    G = 900; H = np.zeros((G, G), np.float32); Z = np.full((G, G), -9., np.float32); X0, SZ = -.02, 1.04
    for q, r, _ in T:
        m = max(2, int(np.linalg.norm(np.diff(q, axis=0), axis=1).sum() / .0009)); t = np.linspace(0, len(q) - 1, m); p = np.c_[[np.interp(t, np.arange(len(q)), q[:, i]) for i in range(3)]].T
        i, j = ((p[:, 0] - X0) / SZ * G).astype(int), ((p[:, 1] + .52) / SZ * G).astype(int); ok = (i >= 0) & (i < G) & (j >= 0) & (j < G); np.add.at(H, (i[ok], j[ok]), 1); np.maximum.at(Z, (i[ok], j[ok]), p[ok, 2])
    cover = nd.gaussian_filter(np.minimum(H, 1), 5.5); cover = np.clip(cover / np.percentile(cover[cover > .01], 88), 0, 1.15)
    have = Z > -8; w = nd.gaussian_filter(have.astype(np.float32), 9); z = nd.gaussian_filter(np.where(have, Z, 0), 9) / np.maximum(w, 1e-4)
    f = lambda s: (lambda a: (a - a.mean()) / a.std())(nd.gaussian_filter(rng.normal(size=(G, G)), s))
    load = cover + .30 * f(26) + .20 * f(11) + .06 * f(4) - (1.18 - .98 * amount); x = np.linspace(X0, X0 + SZ, G)[:, None]
    load -= .35 * np.clip((x - .84) / .16, 0, 1) + .3 * np.clip((.07 - x) / .07, 0, 1); load[cover < .10] = -1; load = nd.gaussian_filter(load, 3.4)
    k = nd.binary_closing(load > 0, iterations=7) & ~(load > 0); load[k] = .05; k = nd.binary_opening(load > 0, iterations=6); load[~k] = np.minimum(load[~k], -.05); load = nd.gaussian_filter(load, 2.6)
    load += .055 * f(2.4) * np.exp(-(load / .16) ** 2)   # (its edge breaks up over the needles)
    # (no eyelets: a gap the size of a coin is bridged, only the wide openings stay)
    lab, cnt = nd.label(~(load > 0)); size = np.bincount(lab.ravel()); small = np.isin(lab, np.nonzero(size < 5200)[0]) & (lab > 0); load[small] = .10
    if small.any():   # (and no ring where its rim was)
        rim = nd.binary_dilation(small, iterations=16) & (load > 0); soft = nd.gaussian_filter(np.where(load > 0, np.maximum(load, .30), load), 7); load[rim] = np.maximum(soft[rim], .16)
    lab, cnt = nd.label(load > 0); size = np.bincount(lab.ravel()); crumb = np.isin(lab, np.nonzero(size < 420)[0]) & (lab > 0); load[crumb] = -.05
    d = nd.distance_transform_edt(load > 0) / G; h = .036 * np.sqrt(1 - (1 - np.clip((d - .004) / .055, 0, 1)) ** 2) * (.75 + .35 * np.clip(load, 0, 1)) + .0045 * np.clip(f(5), -1, 1) * np.clip(load * 4, 0, 1) + .0009 * f(1.6) * np.clip(load * 4, 0, 1); keep = load > 0; idx = -np.ones((G, G), int); grow = nd.binary_dilation(keep); idx[grow] = np.arange(grow.sum())
    ii, jj = np.nonzero(grow); V = np.c_[X0 + ii / G * SZ, -.52 + jj / G * SZ, z[ii, jj] + .0045 + np.where(keep[ii, jj], h[ii, jj], -.006)]   # (thin at its rim: the needles stand up through it)
    a, b, c, d = idx[:-1, :-1], idx[1:, :-1], idx[1:, 1:], idx[:-1, 1:]; k = (a >= 0) & (b >= 0) & (c >= 0) & (d >= 0); print('snow', keep.mean()); return V, np.c_[a[k], b[k], c[k], d[k]], load
WHITE = np.array([.86, .885, .925])
def rime(V, K, load, rng, amount):
    """snow on the single needles: thick round a load's rim, thinning out into the green, a few crumbs everywhere (Dec 30
    2026, the user: the trees look horrible from 5 m: the loads ended like cut paper). V, K: six points a needle"""
    G = load.shape[0]; P = V.reshape(-1, 6, 3); n = len(P); f = lambda s: (lambda a: (a - a.mean()) / a.std())(nd.gaussian_filter(rng.normal(size=(G, G)), s))
    near = load + .16 * f(7) + .10 * f(2.2); out = nd.distance_transform_edt(load <= 0) / G; near = np.where(load > 0, near, near * .35 - out / .055 + .05 * f(4))
    at = lambda q: near[((q[:, 0] + .02) / 1.04 * G).astype(int).clip(0, G - 1), ((q[:, 1] + .52) / 1.04 * G).astype(int).clip(0, G - 1)]
    crumbs = np.clip(f(3.2) * .5 + f(1.4) * .35 - (1.45 - .5 * amount), 0, 1); c = crumbs[((P[:, 3, 0] + .02) / 1.04 * G).astype(int).clip(0, G - 1), ((P[:, 3, 1] + .52) / 1.04 * G).astype(int).clip(0, G - 1)]
    lot = rng.random(n); a = lambda q: np.clip((np.maximum(at(q) * 1.15 + .78, c * 1.6) - lot) * 2.4, 0, 1)
    # (it lies on the upper side: the ridge and the tip whiter than the edges)
    m, t = a(P[:, 3]), a(P[:, 5]); k = np.stack([m * .45, m * .45, m * .70, m, m * .70, t], 1).reshape(-1, 1) * .96
    print('frosted', float((m > .5).mean())); return K * (1 - k) + WHITE * k

def single(rng, y, L, twigs, age):
    """one shoot by itself along x (in the branch's own measure: 0.3 is a hand's length), with a few twiglets of its own"""
    x = np.linspace(0, 1, 16); w = np.cumsum(rng.normal(0, .0007, 16)); w -= np.linspace(0, w[-1], 16); ax = np.c_[.004 + x * L, y + w, .004 * np.sin(x * 4)]; T = [(ax, .0030, age)]
    for i in range(twigs):
        t = .14 + .66 * (i + rng.uniform(0, .5)) / twigs; sd = 1 if i % 2 else -1; l = min(.034, L * (.20 * (1 - t) + .05)) * rng.uniform(.75, 1.1); a = sd * math.radians(rng.uniform(38, 52)); q = np.linspace(0, 1, 6)
        b = np.array([np.interp(t, x, ax[:, k]) for k in range(3)]); T.append((np.c_[b[0] + np.cos(a * (1 - .3 * q)) * l * q, b[1] + np.sin(a * (1 - .3 * q)) * l * q, b[2] - .15 * l * q], .0018, min(1, age + .25)))
    return T
def shoots(rng):
    """the picture of what breaks off (make_trees.py broken): four single shoots, one over the other"""
    return sum((single(rng, .1125 - .075 * k, L, n, a) for k, (L, n, a) in enumerate(((.278, 0, .55), (.278, 9, .45), (.270, 7, .60), (.262, 11, .35)))), [])

def shoot(name, seed, dense, amount):
    bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene; rng = np.random.default_rng(seed); one = name == 'shoots'; T = shoots(rng) if one else branch(rng, dense)
    M = [material('bark', col=srgb('#4a3a2c')), material('needle', 'col', rough=.6), material('snow', col=(.93, .94, .955))]
    mesh('bark', *sticks(T), M[0], smooth=True); V, F, K = needles(T, rng)
    if amount > 0: a, b, load = snow(T, rng, amount); mesh('snow', a, b, M[2], smooth=True); K = rime(V, K, load, rng, amount)
    mesh('needles', V, F, M[1], K)
    w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (1, 1, 1, 1); w.node_tree.nodes['Background'].inputs[1].default_value = 1.0
    c = bpy.data.cameras.new('c'); c.type = 'ORTHO'; c.ortho_scale = .3 if one else 1.; o = bpy.data.objects.new('c', c); o.location = (.15 if one else .5, 0, 2); sc.collection.objects.link(o); sc.camera = o
    sc.render.engine = 'CYCLES'; sc.cycles.samples = 56; sc.cycles.use_denoising = False; sc.cycles.filter_width = 1.1; sc.render.film_transparent = True; sc.render.resolution_x = sc.render.resolution_y = N; sc.view_settings.view_transform = 'Standard'
    sc.render.image_settings.file_format = 'PNG'; sc.render.image_settings.color_mode = 'RGBA'; sc.render.filepath = os.path.join(out, name + '.png'); bpy.ops.render.render(write_still=True)
    # the direction of the surface: x right, y up, z towards the eye, 0..1
    for m in M:
        t = m.node_tree; e = t.nodes.new('ShaderNodeEmission'); g = t.nodes.new('ShaderNodeNewGeometry'); v = t.nodes.new('ShaderNodeVectorMath'); v.operation = 'MULTIPLY_ADD'; v.inputs[1].default_value = (.5, .5, .5); v.inputs[2].default_value = (.5, .5, .5)
        t.links.new(g.outputs['Normal'], v.inputs[0]); t.links.new(v.outputs[0], e.inputs[0]); t.links.new(e.outputs[0], t.nodes['Material Output'].inputs['Surface'])
    sc.view_settings.view_transform = 'Raw'; sc.cycles.samples = 24; sc.render.filepath = os.path.join(out, name + '_n.png'); bpy.ops.render.render(write_still=True)
if __name__ == '__main__':
  for a in (('green', 11, True, .10), ('snowy', 12, True, .66), ('sparse', 13, False, .34), ('shoots', 14, True, 0)):
    if len(sys.argv) < 4 or a[0] in sys.argv[3:]: shoot(*a)

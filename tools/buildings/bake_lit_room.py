# bake_lit_room.py in.blend out.glb panes.json [texsize]
# The inside of a house that is only ever seen from outside, through its windows: one mesh, one picture, with the light
# of the room's own lamps in it (Cycles). What no window shows goes; the texture's pixels go where one looks closest.
#   panes.json: [{"axis": "x" | "y", "at": m, "a0", "a1", "z0", "z1"}, ...] the panes in the room's frame (Blender: z up,
#   street front -y); "eye": how high over the room's floor the street's eyes are
#   env: PRE=<python file run on the opened scene> (pictures on the POSTER_ panels, changes), SPP (light, 20), THREADS,
#   DAY=<strength of the daylight that comes in>, EXPO=<brightness of the finished picture, 1>,
#   WB=<how much of the lamps' colour is taken out, 0..1>
#   FULL=<room_plan.py's npz>: a room one walks into. Everything a visitor can see from the open floor stays, the sheet's
#   pixels go by how near one gets. PART=i/k: only the i-th of k shares of the room (each with a sheet of its own, the rest
#   shades it), STATE=<json> keeps the exposure the same for all shares; LM=2: the light at half the sheet's size.
# Objects named LAMP_... stay parts of their own (material own_lamp), the rest becomes "baked".
import bpy, sys, os, math, json, time
import numpy as np
T0 = time.time()
def say(*a): print('[%4d s]' % (time.time() - T0), *a, flush=True)
src, out, pf = sys.argv[1:4]
N = int(sys.argv[4]) if len(sys.argv) > 4 else 4096
P = json.load(open(pf)); panes = P['panes']; EYE = P.get('eye', 1.1)
FULL = os.environ.get('FULL'); PI, PK = map(int, os.environ.get('PART', '0/1').split('/')); LM = int(os.environ.get('LM', '1')); STATE = os.environ.get('STATE')
WB = float(os.environ.get('WB', '0')); SPP = int(os.environ.get('SPP', '20')); THREADS = int(os.environ.get('THREADS', '3'))
bpy.ops.wm.open_mainfile(filepath=src); sc = bpy.context.scene
if os.environ.get('PRE'): exec(compile(open(os.environ['PRE']).read(), os.environ['PRE'], 'exec'))
# ---- everything as plain meshes in the room's frame; the materials' object / generated coordinates survive as attributes
dg = bpy.context.evaluated_depsgraph_get(); room, lamp = [], []
for o in list(sc.objects):
    if o.type not in ('MESH', 'CURVE', 'SURFACE', 'FONT') or o.hide_render: continue
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    if not me.polygons: continue
    n = len(me.vertices); co = np.empty(n * 3, np.float32); me.vertices.foreach_get('co', co); p = co.reshape(-1, 3)
    lo, hi = p.min(0), p.max(0); gen = (p - lo) / np.maximum(hi - lo, 1e-6)
    for name, typ, key, val in (('bk_obj', 'FLOAT_VECTOR', 'vector', co), ('bk_gen', 'FLOAT_VECTOR', 'vector', gen.astype(np.float32).ravel()),
                                ('bk_rnd', 'FLOAT', 'value', np.full(n, (sum(map(ord, o.name)) * 131 % 997) / 997, np.float32))):
        me.attributes.new(name, typ, 'POINT').data.foreach_set(key, val)
    u0 = me.uv_layers.active
    if u0: u0.name = 'pic'
    else: me.uv_layers.new(name='pic')
    q = bpy.data.objects.new('b_' + o.name, me); q.matrix_world = o.matrix_world.copy(); sc.collection.objects.link(q)
    (lamp if o.name.startswith('LAMP_') else room).append(q)
for o in list(sc.objects):
    if o.type != 'LIGHT' and o not in room and o not in lamp: bpy.data.objects.remove(o)
for m in bpy.data.materials:
    if not m.use_nodes: continue
    nt = m.node_tree
    def att(name): b = nt.nodes.new('ShaderNodeAttribute'); b.attribute_name = name; return b
    for nd in list(nt.nodes):
        if nd.type == 'TEX_COORD':
            for sk, at in (('Object', 'bk_obj'), ('Generated', 'bk_gen')):
                if nd.outputs[sk].is_linked:
                    b = att(at)
                    for l in list(nd.outputs[sk].links): nt.links.new(b.outputs['Vector'], l.to_socket)
            if nd.outputs['UV'].is_linked:
                b = nt.nodes.new('ShaderNodeUVMap'); b.uv_map = 'pic'
                for l in list(nd.outputs['UV'].links): nt.links.new(b.outputs['UV'], l.to_socket)
        elif nd.type == 'OBJECT_INFO' and nd.outputs['Random'].is_linked:
            b = att('bk_rnd')
            for l in list(nd.outputs['Random'].links): nt.links.new(b.outputs['Fac'], l.to_socket)
        elif nd.type.startswith('TEX_') and 'Vector' in nd.inputs and not nd.inputs['Vector'].is_linked:
            b = att('bk_gen') if nd.type != 'TEX_IMAGE' else None
            if b is None: b = nt.nodes.new('ShaderNodeUVMap'); b.uv_map = 'pic'; nt.links.new(b.outputs['UV'], nd.inputs['Vector'])
            else: nt.links.new(b.outputs['Vector'], nd.inputs['Vector'])
def join(parts, name):
    bpy.ops.object.select_all(action='DESELECT')
    for q in parts: q.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]; bpy.ops.object.join(); o = bpy.context.object; o.name = name
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True); return o
posters = {q.name for q in room if q.name.startswith('b_POSTER')}
for q in room:   # (how much more the pictures on the walls are worth)
    n = len(q.data.polygons); q.data.attributes.new('bk_which', 'INT', 'FACE').data.foreach_set('value', np.full(n, room.index(q), np.int32)); q.data.attributes.new('bk_worth', 'FLOAT', 'FACE').data.foreach_set('value', np.full(n, 1.7 if q.name in posters else 1.0, np.float32))
ob = join(room, 'room'); lo_ = join(lamp, 'lamps') if lamp else None
for o in (ob, lo_):
    if not o: continue
    bpy.context.view_layer.objects.active = o; bpy.ops.object.select_all(action='DESELECT'); o.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.quads_convert_to_tris(); bpy.ops.object.mode_set(mode='OBJECT')
say('triangles', len(ob.data.polygons), 'lamps', len(lo_.data.polygons) if lo_ else 0)
# ---- what the windows show, and from how near
sys.path[:0] = [p for p in os.environ.get('RAYS', '').split(':') if p]
import trimesh
from trimesh.ray.ray_pyembree import RayMeshIntersector
def geo(o):
    me = o.data; v = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', v); f = np.empty(len(me.polygons) * 3, np.int32); me.polygons.foreach_get('vertices', f); return v.reshape(-1, 3).astype(float), f.reshape(-1, 3)
V, F = geo(ob); A = [(V, F)] + ([geo(lo_)] if lo_ else [])
av = np.concatenate([a for a, _ in A]); af = np.concatenate([f + sum(len(b[0]) for b in A[:i]) for i, (_, f) in enumerate(A)])
R = RayMeshIntersector(trimesh.Trimesh(av, af, process=False)); rng = np.random.default_rng(5)
nr = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); ar = np.linalg.norm(nr, axis=1); nr /= np.maximum(ar, 1e-12)[:, None]; ar *= .5
w = np.array([math.sqrt((p['a1'] - p['a0']) * (p['z1'] - p['z0'])) for p in panes]); w /= w.sum()
near = np.full(len(F), np.inf)
def shoot(ids, k):
    for _ in range(k):
        b = rng.random((len(ids), 2)); b = np.where((b.sum(1) > 1)[:, None], 1 - b, b)
        a, u, v = V[F[ids, 0]], V[F[ids, 1]] - V[F[ids, 0]], V[F[ids, 2]] - V[F[ids, 0]]; p = a + u * (b[:, :1] * .9 + .03) + v * (b[:, 1:] * .9 + .03)
        i = rng.choice(len(panes), len(ids), p=w); t = rng.random((len(ids), 2)); q = np.empty_like(p)
        at = np.array([x['at'] for x in panes])[i]; s0 = np.array([x['a0'] for x in panes])[i]; s1 = np.array([x['a1'] for x in panes])[i]; z0 = np.array([x['z0'] for x in panes])[i]; z1 = np.array([x['z1'] for x in panes])[i]
        ax = np.array([x['axis'] == 'x' for x in panes])[i]; s = s0 + (s1 - s0) * t[:, 0]
        q[:, 0] = np.where(ax, at, s); q[:, 1] = np.where(ax, s, at); q[:, 2] = z0 + (z1 - z0) * t[:, 1]
        d = q - p; L = np.linalg.norm(d, axis=1); d /= np.maximum(L, 1e-9)[:, None]; side = np.sign((d * nr[ids]).sum(1))
        # where along the ray, past the pane, a pair of eyes may be: walking or skiing by (0.75..1.75 m over the street's 0), else high up
        el = d[:, 2]; lo, hi = EYE - .5, EYE + .55
        with np.errstate(divide='ignore', invalid='ignore'):
            ta, tb = (lo - q[:, 2]) / el, (hi - q[:, 2]) / el
        t0 = np.maximum(np.minimum(ta, tb), 1.2); t1 = np.maximum(ta, tb); flat = np.abs(el) < 1e-6
        t0 = np.where(flat, 1.2, t0); ok = np.where(flat, (q[:, 2] > lo) & (q[:, 2] < hi), t1 >= t0); high = ~ok & (el > .05)
        t0 = np.where(high, np.maximum(9.0, (hi - q[:, 2]) / np.maximum(el, 1e-6)), t0); use = (ok | high) & (t0 < 60) & (side != 0)
        j = np.nonzero(use)[0]
        if not len(j): continue
        hit = R.intersects_any(p[j] + nr[ids[j]] * (side[j] * 1e-3)[:, None], d[j]); j = j[~hit]
        np.minimum.at(near, ids[j], L[j] + t0[j])
if FULL:
    # what a visitor sees: eyes 1.45 to 1.85 m over the open floor, and how near they come
    G = np.load(FULL); wy, wx = np.nonzero(G['walk']); cell = float(G['cell'])
    def shoot(ids, k):
        for _ in range(k):
            b = rng.random((len(ids), 2)); b = np.where((b.sum(1) > 1)[:, None], 1 - b, b)
            a, u, v = V[F[ids, 0]], V[F[ids, 1]] - V[F[ids, 0]], V[F[ids, 2]] - V[F[ids, 0]]; p = a + u * (b[:, :1] * .9 + .03) + v * (b[:, 1:] * .9 + .03)
            i = rng.integers(len(wx), size=(len(ids), 6)); qx, qy = G['x0'] + (wx[i] + .5) * cell, G['y0'] + (wy[i] + .5) * cell
            c = np.where(rng.random(len(ids)) < .7, np.argmin(np.hypot(qx - p[:, :1], qy - p[:, 1:2]), 1), 0); j = np.arange(len(ids))   # (mostly from near by)
            q = np.stack([qx[j, c], qy[j, c], rng.uniform(1.0, 1.85, len(ids))], 1)
            d = q - p; L = np.linalg.norm(d, axis=1); d /= np.maximum(L, 1e-9)[:, None]; side = np.sign((d * nr[ids]).sum(1)); o = p + nr[ids] * (side * 1e-3)[:, None]
            tri = R.intersects_first(o, d); hit = np.zeros(len(ids), bool); m = np.nonzero(tri >= 0)[0]
            if len(m): t = av[af[tri[m]]].mean(1); hit[m] = True; far = R.intersects_location(o[m], d[m], multiple_hits=False); hit[m[far[1]]] = np.linalg.norm(far[0] - o[m[far[1]]], axis=1) < L[m[far[1]]]
            g = np.nonzero(~hit & (side != 0))[0]; np.minimum.at(near, ids[g], np.maximum(L[g], .5))
al = np.arange(len(F)); shoot(al, 70); say('seen after the first look', int(np.isfinite(near).sum()))
shoot(np.nonzero(~np.isfinite(near))[0], 420)
seen = np.isfinite(near)
# (a triangle that no ray found but whose every neighbour is seen stays: no pinholes)
vs = np.zeros(len(V), bool); vs[F[seen].ravel()] = True; keep = seen | (vs[F].all(1) & (ar < .002))
near[~seen] = 12; say('kept', int(keep.sum()), 'of', len(F), 'area %.0f of %.0f m2' % (ar[keep].sum(), ar.sum()))
if PK > 1:
    # the shares: whole things, each share worth as many pixels
    wh = np.empty(len(F), np.int32); ob.data.attributes['bk_which'].data.foreach_get('value', wh); cost = np.bincount(wh, np.where(keep, ar * np.clip(1.6 / np.maximum(near, .5), .4, 1.6) ** 2, 0)); load = np.zeros(PK); share = np.zeros(len(cost), int)
    for i in np.argsort(-cost): share[i] = np.argmin(load); load[share[i]] += cost[i]
    mine = share[wh] == PI; keep &= mine; say('share', PI, 'of', PK, 'weights', load.round(1).tolist(), 'triangles', int(keep.sum()))
import bmesh
bm = bmesh.new(); bm.from_mesh(ob.data); bm.faces.ensure_lookup_table(); lay = bm.faces.layers.float.new('bk_near')
for f in bm.faces: f[lay] = float(near[f.index])
# (what goes still shades the room while it is baked: it stays behind as an object of its own)
hid = ob.copy(); hid.data = ob.data.copy(); hid.name = 'hidden'; sc.collection.objects.link(hid)
bmesh.ops.delete(bm, geom=[f for f in bm.faces if not keep[f.index]], context='FACES'); bm.to_mesh(ob.data); bm.free()
b2 = bmesh.new(); b2.from_mesh(hid.data); b2.faces.ensure_lookup_table(); bmesh.ops.delete(b2, geom=[f for f in b2.faces if keep[f.index]], context='FACES'); b2.to_mesh(hid.data); b2.free()
# ---- its own sheet: islands as big as they are looked at closely
me = ob.data; uv = me.uv_layers.new(name='bake'); me.uv_layers.active = uv; uv.active_render = True
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
bpy.ops.uv.smart_project(angle_limit=math.radians(58), island_margin=0.0, area_weight=0.3); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.average_islands_scale(); bpy.ops.object.mode_set(mode='OBJECT')
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
def uvs(): a = np.empty(len(me.loops) * 2, np.float32); me.uv_layers['bake'].data.foreach_get('uv', a); return a.reshape(-1, 2)
u = uvs(); lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', lv); nf = len(me.polygons)
key = np.stack([lv.astype(np.int64), np.round(u[:, 0] * 2 ** 21).astype(np.int64), np.round(u[:, 1] * 2 ** 21).astype(np.int64)], 1); _, nid = np.unique(key, axis=0, return_inverse=True); nid = nid.ravel()
fi = np.repeat(np.arange(nf), 3); _, comp = connected_components(coo_matrix((np.ones(len(fi)), (fi, nf + nid)), shape=(nf + nid.max() + 1,) * 2), directed=False); isl = comp[:nf]; _, isl = np.unique(isl, return_inverse=True); K = isl.max() + 1
nrv = np.empty(nf, np.float32); me.attributes['bk_near'].data.foreach_get('value', nrv); wo = np.empty(nf, np.float32); me.attributes['bk_worth'].data.foreach_get('value', wo); area = np.empty(nf, np.float32); me.polygons.foreach_get('area', area)
W = np.bincount(isl, area, K) + 1e-12; dist = np.exp(np.bincount(isl, area * np.log(np.clip(nrv, 1.7, 12)), K) / W); worth = np.bincount(isl, area * wo, K) / W
s = worth * (np.clip(1.6 / np.exp(np.bincount(isl, area * np.log(np.clip(nrv, .5, 12)), K) / W), .4, 1.6) if FULL else np.clip(3.2 / dist, .3, 1.9) * np.where(W > 6, .8, 1.0)); li = np.repeat(isl, 3)
c = np.stack([np.bincount(li, u[:, k], K) / np.bincount(li, minlength=K) for k in (0, 1)], 1); u2 = (u - c[li]) * s[li][:, None] + c[li]
me.uv_layers['bake'].data.foreach_set('uv', u2.astype(np.float32).ravel()); say('islands', K)
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT')
bpy.ops.uv.pack_islands(margin=3.0 / N, margin_method='FRACTION', rotate=True, shape_method='AABB' if K > 9000 else 'CONVEX', scale=True); bpy.ops.object.mode_set(mode='OBJECT')
u = uvs(); d1, d2 = u[1::3] - u[0::3], u[2::3] - u[0::3]; ua = np.abs(d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]) * .5
say('sheet used %.0f %%, pixels a metre: %s' % (ua.sum() * 100, np.round(np.percentile(np.sqrt(ua / np.maximum(area, 1e-9)) * N, (5, 25, 50, 75, 95))).tolist()))
# ---- the light
sc.render.engine = 'CYCLES'; cy = sc.cycles; cy.device = 'CPU'; sc.render.threads_mode = 'FIXED'; sc.render.threads = THREADS
cy.max_bounces = 6; cy.diffuse_bounces = 4; cy.glossy_bounces = 2; cy.sample_clamp_indirect = 4; cy.use_adaptive_sampling = False; cy.caustics_reflective = False; cy.caustics_refractive = False
b = sc.render.bake; b.margin = 0; b.use_clear = True; b.use_selected_to_active = False
wd = bpy.data.worlds.new('day'); sc.world = wd; wd.use_nodes = True; bg = next(n for n in wd.node_tree.nodes if n.type == 'BACKGROUND'); bg.inputs[0].default_value = (.72, .84, 1, 1); bg.inputs[1].default_value = float(os.environ.get('DAY', '.35'))
fr = [p for p in panes if p['axis'] == 'y' and p['at'] < 0] or panes; cx = sum((p['a0'] + p['a1']) / 2 for p in fr) / len(fr)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); cam.location = (cx, min(p['at'] for p in fr) - 5.0, EYE); cam.rotation_euler = (math.pi / 2, 0, 0); sc.camera = cam
im = bpy.data.images.new('bk', N, N, float_buffer=True, alpha=True); im.colorspace_settings.name = 'Non-Color'; NL = N // LM
for m in {s_.material for s_ in ob.material_slots if s_.material}:
    m.use_nodes = True; t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = im; t.name = 'bk'; m.node_tree.nodes.active = t
    for n in m.node_tree.nodes: n.select = n == t
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
def bake(typ, spp, filt=None, view='ABOVE_SURFACE', low=False, **k):
    k_ = (NL if low else N)
    if im.size[0] != k_: im.scale(k_, k_)
    cy.samples = spp; b.view_from = view; kw = {'type': typ}
    if filt: kw['pass_filter'] = filt
    if typ == 'NORMAL': b.normal_space = 'OBJECT'
    bpy.ops.object.bake(**kw); a = np.empty(k_ * k_ * 4, np.float32); im.pixels.foreach_get(a); a = a.reshape(k_, k_, 4); say(typ, filt or '', spp); return a
alb = bake('DIFFUSE', 2, {'COLOR'}); mask = alb[..., 3] > .5; alb = alb[..., :3].copy()
emi = np.clip(bake('EMIT', 1)[..., :3], 0, 2.5).copy()   # (screens, small glowing things: they carry their own light)
nor = bake('NORMAL', 1, low=True); full_mask, mask = mask, nor[..., 3] > .5; nor = nor[..., :3] * 2 - 1; pos = bake('POSITION', 1, low=True)[..., :3].copy()
irr = bake('DIFFUSE', SPP, {'DIRECT', 'INDIRECT'}, low=True)[..., :3].copy(); glo = bake('GLOSSY', max(6, SPP // 2), {'DIRECT', 'INDIRECT', 'COLOR'}, 'ABOVE_SURFACE' if FULL else 'ACTIVE_CAMERA', low=True)[..., :3].copy()
# (a pixel without a number, from a sliver of a face: filled in from beside it like the empty ones)
ok_ = np.isfinite(irr).all(2) & np.isfinite(glo).all(2) & np.isfinite(nor).all(2) & np.isfinite(pos).all(2); say('pixels without a number', int((mask & ~ok_).sum()), int((~np.isfinite(alb)).sum()), int((~np.isfinite(emi)).sum())); mask &= ok_
irr, glo, nor, pos, alb, emi = (np.nan_to_num(a, nan=0, posinf=0, neginf=0) for a in (irr, glo, nor, pos, alb, emi))
import numba as nb
@nb.njit(parallel=True, fastmath=True)
def atrous(x, nor, pos, mask, step, px, sl):
    H, W_, _ = x.shape; o = np.zeros_like(x); k = (1 / 16, 1 / 4, 3 / 8, 1 / 4, 1 / 16)
    for i in nb.prange(H):
        for j in range(W_):
            if not mask[i, j]: continue
            c0, c1, c2 = x[i, j]; l0 = .3 * c0 + .6 * c1 + .1 * c2; s0 = s1 = s2 = sw = 0.0; lim = px[i, j] * step * 4.5
            for a in range(-2, 3):
                ii = i + a * step
                if ii < 0 or ii >= H: continue
                for e in range(-2, 3):
                    jj = j + e * step
                    if jj < 0 or jj >= W_ or not mask[ii, jj]: continue
                    dp = abs(pos[ii, jj, 0] - pos[i, j, 0]) + abs(pos[ii, jj, 1] - pos[i, j, 1]) + abs(pos[ii, jj, 2] - pos[i, j, 2])
                    if dp > lim: continue
                    dn = nor[ii, jj, 0] * nor[i, j, 0] + nor[ii, jj, 1] * nor[i, j, 1] + nor[ii, jj, 2] * nor[i, j, 2]
                    if dn < .5: continue
                    l = .3 * x[ii, jj, 0] + .6 * x[ii, jj, 1] + .1 * x[ii, jj, 2]; q = (l - l0) / (sl * (.5 * (l + l0) + .02))
                    w = k[a + 2] * k[e + 2] * dn ** 12 * math.exp(-q * q); s0 += w * x[ii, jj, 0]; s1 += w * x[ii, jj, 1]; s2 += w * x[ii, jj, 2]; sw += w
            if sw > 0: o[i, j, 0] = s0 / sw; o[i, j, 1] = s1 / sw; o[i, j, 2] = s2 / sw
            else: o[i, j, 0] = c0; o[i, j, 1] = c1; o[i, j, 2] = c2
    return o
nor = nor / np.maximum(np.linalg.norm(nor, axis=2, keepdims=True), 1e-6)
# (metres to a pixel, from the neighbour's place; the sheet's islands differ)
g = np.abs(np.diff(pos, axis=1, append=pos[:, -1:])).sum(2); g2 = np.abs(np.diff(pos, axis=0, append=pos[-1:])).sum(2); px = np.minimum(np.where(g > 0, g, 9), np.where(g2 > 0, g2, 9)); px = np.clip(px, .0015, .05).astype(np.float32); del g, g2
import scipy.ndimage as nd
px = nd.median_filter(px, 3)
f32 = lambda a: np.ascontiguousarray(a, np.float32)
irr, glo, nor, pos = map(f32, (irr, glo, nor, pos))
ST = json.load(open(STATE)) if STATE and os.path.exists(STATE) else {}
med = ST.get('med') or float(np.median(irr[mask].mean(1))); irr = np.minimum(irr, 40 * med)
if WB: q = np.array(ST['q']) if 'q' in ST else np.median(irr[mask], 0); q = q / q.mean(); ST['q'] = q.tolist(); irr = irr * (q ** -WB).astype(np.float32)   # (the lamps' colour, part of the way to white)
for st, sl in ((1, 3.2), (2, 2.0), (4, 1.2), (8, .8), (1, .6)) if SPP < 12 else ((1, 2.2), (2, 1.3), (4, .8), (1, .6)): irr = atrous(irr, nor, pos, mask, st, px, sl)   # (few rays a pixel: wider)
glo = np.minimum(glo, 30 * med)
for st, sl in ((1, 2.0), (2, .9)): glo = atrous(glo, nor, pos, mask, st, px, sl)
say('smoothed; light median %.3f' % med)
if LM > 1:   # (the light spread over the sheet's own pixels)
    fi_ = nd.distance_transform_edt(~mask, return_distances=False, return_indices=True)
    up = lambda a: np.stack([nd.zoom(a[..., k][fi_[0], fi_[1]], LM, order=1, mode='nearest', grid_mode=True) for k in range(3)], 2)
    irr, glo = up(irr), up(glo); mask = full_mask
irr, glo = np.nan_to_num(irr), np.nan_to_num(glo)
if FULL: glo = np.minimum(glo, 1.2 * med) * .6
c = alb * irr + glo * .85 + emi * med * 1.5; L = c[mask] @ np.array([.2126, .7152, .0722], np.float32); k = ST.get('k') or float(os.environ.get('EXPO', '1')) * .30 / max(1e-6, float(np.percentile(L, 72))); c *= k
if STATE and not os.path.exists(STATE): json.dump({**ST, 'med': med, 'k': k}, open(STATE, 'w'))
l = (c @ np.array([.2126, .7152, .0722], np.float32))[..., None]; t = np.where(l > .55, .55 + .45 * (1 - np.exp(-(l - .55) / .45)), l); c = np.clip(c * t / np.maximum(l, 1e-6), 0, 1); say('brightness: x %.2f, median %.2f, 95 %% %.2f' % (k, np.median(t[mask]), np.percentile(t[mask], 95)))
i = nd.distance_transform_edt(~mask, return_distances=False, return_indices=True); c = c[i[0], i[1]]
srgb = np.where(c <= .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055)
fin = bpy.data.images.new('room', N, N, alpha=False); fin.colorspace_settings.name = 'sRGB'; full = np.ones((N, N, 4), np.float32); full[..., :3] = srgb; fin.pixels.foreach_set(full.ravel()); fin.pack()
# ---- out
def mat(name, emit=None):
    m = bpy.data.materials.new(name); m.use_nodes = True; pb = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); pb.inputs['Roughness'].default_value = .8
    if emit: pb.inputs['Base Color'].default_value = (.9, .88, .84, 1); pb.inputs['Emission Color'].default_value = emit; pb.inputs['Emission Strength'].default_value = 1
    else: t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = fin; m.node_tree.links.new(t.outputs[0], pb.inputs['Base Color'])
    return m
for o, m in ((ob, mat('baked')), (lo_, mat('own_lamp', (1, .80, .55, 1)))):
    if not o: continue
    d = o.data; d.materials.clear(); d.materials.append(m); d.polygons.foreach_set('material_index', np.zeros(len(d.polygons), np.int32))
    for n in list(d.attributes.keys()):
        if n.startswith('bk_'): d.attributes.remove(d.attributes[n])
    for n in [x.name for x in d.uv_layers]:
        if n != 'bake': d.uv_layers.remove(d.uv_layers[n])
    for n in [x.name for x in d.color_attributes]: d.color_attributes.remove(d.color_attributes[n])
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
if lo_ and PI == 0: lo_.select_set(True)
bpy.ops.export_scene.gltf(filepath=out, use_selection=True, export_format='GLB', export_image_format='JPEG', export_jpeg_quality=90, export_yup=True, export_tangents=False)
say('BAKED', len(ob.data.polygons), 'triangles,', os.path.getsize(out) // 1024, 'KB')

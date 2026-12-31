import sys
import bpy
import bmesh
import numpy as np
from mathutils import Vector

# ============================================================================
# WINTER VILLAGE / ROUND 2
# Pattern coordinates are in reference metres. Joint coordinates are in metres.
# No external data, textures, fonts, add-ons or subprocesses.
# ============================================================================

np.random.seed(73419)
P = np.pi
T = 2.0 * P
sin, cos, exp = np.sin, np.cos, np.exp

def V(x):
    return np.asarray(x, dtype=np.float64)

X, Y, Z = V((1, 0, 0)), V((0, 1, 0)), V((0, 0, 1))

def unit(x):
    x = V(x)
    return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1.e-12)

def mag(x):
    return float(np.linalg.norm(x))

def mix(a, b, t):
    return a + (b-a)*t

def sat(x):
    return np.clip(x, 0., 1.)

def smooth(x):
    t = sat(x)
    return t*t*(3.-2.*t)

def bell(x, w):
    return exp(-(x/w)**2)

def wrap(x):
    return (x+P) % T-P

def spow(x, p):
    return np.sign(x)*np.abs(x)**p

def interp(x, data):
    return np.interp(x, [v[0] for v in data], [v[1] for v in data])

def perpendicular(d):
    return unit(np.cross(d, Z if abs(d[2]) < .85 else X))

def style_dict(style):
    if style is None:
        return {}
    return {"color": style} if isinstance(style, str) else dict(style)

def even(n):
    return max(4, int(n)+(int(n) % 2))

def edgekey(a, b):
    return (min(int(a), int(b)), max(int(a), int(b)))

COLORS = {
    "navy":      (.020, .041, .085),
    "navy2":     (.017, .030, .060),
    "charcoal":  (.036, .045, .056),
    "black":     (.011, .014, .018),
    "rubber":    (.014, .017, .020),
    "red":       (.390, .023, .029),
    "burgundy":  (.207, .030, .043),
    "forest":    (.031, .103, .065),
    "ochre":     (.515, .269, .043),
    "camel":     (.421, .243, .117),
    "brown":     (.129, .069, .036),
    "denim":     (.037, .073, .126),
    "darkdenim": (.019, .035, .059),
    "leather":   (.070, .035, .019),
    "offwhite":  (.718, .685, .618),
    "white":     (.770, .770, .742),
    "metal":     (.281, .304, .329),
    "brass":     (.344, .202, .068),
    "stitch":    (.365, .192, .056),
    "skin":      (.518, .278, .185),
    "nail":      (.633, .365, .291),
    "lining":    (.023, .026, .031),
    "fur":       (.334, .238, .157),
    "reflect":   (.559, .603, .641),
    "teal":      (.043, .251, .287),
    "scrub":     (.043, .251, .287),
}

def C(c):
    return V(COLORS[c] if isinstance(c, str) else c)

def tag(kind, color, chart=0):
    return (kind, tuple(float(v) for v in C(color)), chart)

# ============================================================================
# MATERIALS
# ============================================================================

MATERIALS = {}

def material(kind):
    if kind in MATERIALS:
        return MATERIALS[kind]

    m = bpy.data.materials.new("WV2_"+kind)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()

    def node(name, x, y):
        n = nt.nodes.new(name)
        n.location = (x, y)
        return n

    def wire(a, b):
        nt.links.new(a, b)

    def math(op, a, b=None, x=0, y=0):
        q = node("ShaderNodeMath", x, y)
        q.operation = op
        for i, v in enumerate((a, b)):
            if v is None:
                continue
            if isinstance(v, (float, int, np.number)):
                q.inputs[i].default_value = float(v)
            else:
                wire(v, q.inputs[i])
        return q.outputs[0]

    specs = {
        "down":    (.420, .00130, .000105),
        "shell":   (.625, .00135, .000165),
        "denim":   (.850, .00142, .000225),
        "cord":    (.855, .00460, .000425),
        "wool":    (.895, .00155, .000320),
        "knit":    (.870, .00470, .000420),
        "cotton":  (.765, .00148, .000175),
        "fleece":  (.925, .00130, .000360),
        "fur":     (.930, .00100, .000410),
        "leather": (.565, .0011,  .000160),
        "rubber":  (.735, .00105, .000105),
        "plastic": (.395, .00090, .000043),
        "metal":   (.305, .00080, .000018),
        "thread":  (.785, .00075, .000085),
        "skin":    (.535, .00058, .000043),
        "nail":    (.415, .00065, .000018),
        "reflect": (.440, .00100, .000060),
    }
    rough, period, relief = specs.get(kind, specs["cotton"])
    out = node("ShaderNodeOutputMaterial", 1110, 100)
    bs = node("ShaderNodeBsdfPrincipled", 810, 100)
    wire(bs.outputs["BSDF"], out.inputs["Surface"])

    attr = node("ShaderNodeVertexColor", -780, 440)
    attr.layer_name = "Albedo"
    tc = node("ShaderNodeTexCoord", -1330, -20)

    if kind == "metal":
        bs.inputs["Metallic"].default_value = .86
    if "Sheen Weight" in bs.inputs:
        bs.inputs["Sheen Weight"].default_value = {
            "wool": .37, "knit": .30, "fleece": .38, "fur": .40,
            "denim": .12, "cord": .21, "cotton": .10
        }.get(kind, 0.)
    if kind == "skin" and "Subsurface Weight" in bs.inputs:
        bs.inputs["Subsurface Weight"].default_value = .055

    def noise(scale, x, y, detail):
        q = node("ShaderNodeTexNoise", x, y)
        q.noise_dimensions = '3D'
        q.inputs["Scale"].default_value = scale
        q.inputs["Detail"].default_value = detail
        q.inputs["Roughness"].default_value = .68
        wire(tc.outputs["Object"], q.inputs["Vector"])
        return q.outputs["Fac"]

    macro = noise(24., -1000, 280, 3.0)
    grain = noise(1./period, -1000, -190, 2.6)

    def strand(direction, spacing, y):
        dot = node("ShaderNodeVectorMath", -1030, y)
        dot.operation = 'DOT_PRODUCT'
        dot.inputs[1].default_value = tuple(unit(direction))
        wire(tc.outputs["Object"], dot.inputs[0])
        phase = math("MULTIPLY", dot.outputs["Value"], T/spacing,
                     -810, y)
        return math("SINE", phase, None, -630, y)

    if kind in ("leather", "rubber", "skin", "metal", "plastic",
                "nail", "fur", "fleece"):
        height = grain
    else:
        d1, d2 = (1., .39, .16), (-.25, .63, 1.)
        if kind == "denim":
            d1, d2 = (1., .32, .97), (-.39, 1., .25)
        if kind in ("cord", "knit"):
            d1, d2 = (1., .71, .04), (.11, .12, 1.)
        a = strand(d1, period, -475)
        b = strand(d2, period*(.51 if kind in ("cord", "knit") else .91),
                   -670)
        wave = math("ADD", math("MULTIPLY", a, .33, -430, -458),
                    math("MULTIPLY", b, .19, -430, -650), -245, -505)
        height = math("ADD", wave, math("MULTIPLY", grain, .48,
                                         -330, -240), -60, -405)

    dye = math("ADD", .888, math("MULTIPLY", macro, .213, -405, 270),
               -210, 270)
    fine = math("ADD", .962, math("MULTIPLY", height, .087, 10, 250),
                190, 250)
    tint = math("MULTIPLY", dye, fine, 375, 310)
    scale = node("ShaderNodeVectorMath", 570, 380)
    scale.operation = 'SCALE'
    wire(attr.outputs["Color"], scale.inputs[0])
    wire(tint, scale.inputs["Scale"])
    wire(scale.outputs["Vector"], bs.inputs["Base Color"])
    variability = .042 if kind == "down" else .075
    rr = math("ADD", rough-.5*variability,
              math("MULTIPLY", grain, variability, 230, 50), 460, 50)
    wire(rr, bs.inputs["Roughness"])

    bump = node("ShaderNodeBump", 555, -210)
    bump.inputs["Strength"].default_value = .72
    bump.inputs["Distance"].default_value = relief
    wire(height, bump.inputs["Height"])
    wire(bump.outputs["Normal"], bs.inputs["Normal"])

    MATERIALS[kind] = m
    return m

# ============================================================================
# CAGE, CATMULL-CLARK, PARAMETRIC SURFACE LOOKUP AND UV GENERATION
# ============================================================================

class Mesh:
    def __init__(self):
        self.v = []
        self.gain = []
        self.f = []
        self.tags = []
        self.seams = set()
        self.grids = []

    def point(self, p, gain=1.):
        i = len(self.v)
        self.v.append(V(p))
        self.gain.append(float(gain))
        return i

    def ring(self, pts, gain=1.):
        pts = V(pts)
        i = len(self.v)
        self.v.extend(pts)
        self.gain.extend(np.broadcast_to(V(gain), (len(pts),)).tolist())
        return list(range(i, i+len(pts)))

    def face(self, r, tg):
        if len(r) != 4 or len(set(r)) != 4:
            raise ValueError("A cage face must contain four distinct indices")
        self.f.append(tuple(int(i) for i in r))
        self.tags.append(tg)

    def bridge(self, a, b, tg, skip=None, cut=None):
        assert len(a) == len(b)
        n = len(a)
        for i in range(n):
            if skip is not None and skip(i):
                continue
            j = (i+1) % n
            self.face((a[i], a[j], b[j], b[i]),
                      tg(i) if callable(tg) else tg)
        if cut is not None:
            for i in (cut if isinstance(cut, (list, tuple)) else [cut]):
                self.seams.add(edgekey(a[i % n], b[i % n]))

    def seam_ring(self, r):
        for i in range(len(r)):
            self.seams.add(edgekey(r[i], r[(i+1) % len(r)]))

    def cap(self, r, tg, center=None, gain=1.):
        # One pole, all quads. No odd-sided primitive caps.
        assert len(r) >= 4 and not len(r) % 2
        if center is None:
            center = V([self.v[i] for i in r]).mean(0)
        k = self.point(center, gain)
        for i in range(0, len(r), 2):
            self.face((r[i], r[(i+1) % len(r)], r[(i+2) % len(r)], k), tg)
        self.seam_ring(r)
        return k

    def surface(self, rows, ts, sign):
        g = Surface(self, rows, ts, sign)
        self.grids.append(g)
        return g

    def copy_cage(self):
        a = Mesh()
        a.v = list(self.v)
        a.gain = list(self.gain)
        a.f = list(self.f)
        a.tags = list(self.tags)
        a.seams = set(self.seams)
        return a

    def refine(self):
        nv, nf = len(self.v), len(self.f)
        if not nf:
            return
        p = np.column_stack((V(self.v), V(self.gain)))
        f = np.asarray(self.f, dtype=np.int64)
        fp = p[f].mean(axis=1)
        e = np.stack((f, np.roll(f, -1, axis=1)), axis=-1)
        e = np.sort(e.reshape(-1, 2), axis=1)
        edges, inv, count = np.unique(
            e, axis=0, return_inverse=True, return_counts=True)
        inv = inv.reshape(-1)
        ne = len(edges)
        em = p[edges].mean(axis=1)
        ef = np.zeros_like(em)
        np.add.at(ef, inv, np.repeat(fp, 4, axis=0))
        ep = (2*em+ef)*.25
        ep[count == 1] = em[count == 1]

        deg = np.bincount(edges.ravel(), minlength=nv)
        d = np.maximum(deg, 1)[:, None]
        fs, rs = np.zeros_like(p), np.zeros_like(p)
        np.add.at(fs, f.ravel(), np.repeat(fp, 4, axis=0))
        np.add.at(rs, edges.ravel(), np.repeat(em, 2, axis=0))
        vp = (fs/d+2.*rs/d+(d-3.)*p)/d

        border = edges[count == 1]
        if len(border):
            q = np.zeros_like(p)
            np.add.at(q, border[:, 0], p[border[:, 1]])
            np.add.at(q, border[:, 1], p[border[:, 0]])
            bn = np.bincount(border.ravel(), minlength=nv)
            sel = bn == 2
            vp[sel] = .75*p[sel]+.125*q[sel]
            vp[bn > 2] = p[bn > 2]
        vp[deg == 0] = p[deg == 0]

        q = np.vstack((vp, ep, fp))
        ei = inv.reshape(-1, 4)+nv
        fi = np.arange(nf)+nv+ne
        ff = np.stack((f, ei, np.tile(fi[:, None], (1, 4)),
                       np.roll(ei, 1, axis=1)), axis=-1).reshape(-1, 4)
        edge_map = {edgekey(a, b): nv+i
                    for i, (a, b) in enumerate(edges)}
        face_map = {tuple(sorted(row)): nv+ne+i
                    for i, row in enumerate(self.f)}
        for g in self.grids:
            g.refine(edge_map, face_map)
        self.v = list(q[:, :3])
        self.gain = list(q[:, 3])
        self.f = [tuple(row) for row in ff]
        self.tags = [tg for tg in self.tags for _ in range(4)]

    def subdivide(self):
        low = self.copy_cage()
        self.refine()
        self.refine()
        return low

    def project(self, low):
        n = len(low.v)
        low.v = list(V(self.v[:n]))
        low.gain = list(V(self.gain[:n]))

    def append(self, other):
        n = len(self.v)
        self.v.extend(other.v)
        self.gain.extend(other.gain)
        self.f.extend([tuple(n+i for i in f) for f in other.f])
        self.tags.extend(other.tags)
        self.seams.update((a+n, b+n) for a, b in other.seams)

    def emit(self, name, ctx, low=False, collision=False):
        me = bpy.data.meshes.new(name)
        verts = V(self.v)*ctx.scale
        me.from_pydata(verts.tolist(), [], self.f)
        me.update()
        kinds = list(dict.fromkeys(t[0] for t in self.tags))
        for k in kinds:
            me.materials.append(material(k))
        kind_indices = {k: i for i, k in enumerate(kinds)}

        # A representative tag ID survives BMesh normal repair.
        unique_tags = list(dict.fromkeys(self.tags))
        tag_ids = {q: i for i, q in enumerate(unique_tags)}
        ids = np.asarray([tag_ids[t] for t in self.tags], dtype=np.int32)
        idx = me.attributes.new("_Pattern", 'INT', 'FACE')
        idx.data.foreach_set("value", ids)
        shade = me.attributes.new("_Shade", 'FLOAT', 'POINT')
        shade.data.foreach_set("value",
                               np.asarray(self.gain, dtype=np.float32))

        bm = bmesh.new()
        bm.from_mesh(me)
        bm.verts.ensure_lookup_table()
        bm.edges.ensure_lookup_table()
        bm.faces.ensure_lookup_table()
        bm.verts.index_update()
        layer = bm.faces.layers.int.get("_Pattern")
        if low:
            for e in bm.edges:
                a, b = e.verts
                if edgekey(a.index, b.index) in self.seams:
                    e.seam = True
                if len(e.link_faces) == 2:
                    f1, f2 = e.link_faces
                    if unique_tags[f1[layer]][2] != unique_tags[f2[layer]][2]:
                        e.seam = True

        loose = [v for v in bm.verts if not v.link_faces]
        if loose:
            bmesh.ops.delete(bm, geom=loose, context='VERTS')
        if bm.faces:
            bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))

        # Split only the high mesh at actual colour boundaries. Consequently
        # the colour interpolation cannot bleed across a sewn panel.
        if not low and not collision:
            split = []
            for e in bm.edges:
                if len(e.link_faces) == 2:
                    a, b = e.link_faces
                    ta = unique_tags[a[layer]]
                    tb = unique_tags[b[layer]]
                    if ta[:2] != tb[:2]:
                        split.append(e)
            if split:
                bmesh.ops.split_edges(bm, edges=split)

        for f in bm.faces:
            f.smooth = True
            f.material_index = kind_indices[unique_tags[f[layer]][0]]
        bm.to_mesh(me)
        bm.free()
        me.update()

        attr = me.color_attributes.new(name="Albedo", type='FLOAT_COLOR',
                                       domain='POINT')
        ng = len(me.vertices)
        gain = np.empty(ng, dtype=np.float32)
        me.attributes["_Shade"].data.foreach_get("value", gain)
        fi = np.empty(len(me.polygons), dtype=np.int32)
        me.attributes["_Pattern"].data.foreach_get("value", fi)
        cols = np.asarray([q[1] for q in unique_tags], dtype=np.float32)
        vi = np.empty(len(me.loops), dtype=np.int32)
        me.loops.foreach_get("vertex_index", vi)
        values = np.ones((ng, 4), dtype=np.float32)
        if len(fi):
            values[vi, :3] = np.repeat(cols[fi], 4, axis=0)
        values[:, :3] *= gain[:, None]
        values[:, :3] = np.clip(values[:, :3], .0005, .99)
        attr.data.foreach_set("color", values.ravel())
        me.attributes.remove(me.attributes["_Pattern"])
        me.attributes.remove(me.attributes["_Shade"])

        ob = bpy.data.objects.new(name, me)
        ctx.collection.objects.link(ob)
        ob.location = ctx.offset
        ob["representation"] = (
            "collision" if collision else "low" if low else "high")
        ob["reference_scale"] = ctx.scale
        if low:
            unwrap_low(ob)
        if low or collision:
            ob.hide_render = True
            ob.hide_set(True)
        if collision:
            ob.display_type = 'WIRE'

        triangles = sum(len(p.vertices)-2 for p in me.polygons)
        print("%-40s %8d vertices %9d triangles" %
              (name, len(me.vertices), triangles), flush=True)
        ob["triangles"] = triangles
        return ob


class Surface:
    def __init__(self, mesh, rows, ts, sign):
        self.m = mesh
        self.rows = np.asarray(rows, dtype=np.int64)
        self.t = V(ts)
        self.sign = sign
        self.cache = None

    def refine(self, edges, faces):
        a = self.rows
        h, w = a.shape
        b = np.full((2*h-1, 2*w), -1, dtype=np.int64)
        b[::2, ::2] = a
        for i in range(h):
            for j in range(w):
                k = (j+1) % w
                p, r = int(a[i, j]), int(a[i, k])
                b[2*i, 2*j+1] = edges.get(edgekey(p, r), -1)
                if i+1 < h:
                    q, s = int(a[i+1, j]), int(a[i+1, k])
                    b[2*i+1, 2*j] = edges.get(edgekey(p, q), -1)
                    b[2*i+1, 2*j+1] = faces.get(
                        tuple(sorted((p, q, r, s))), -1)
        tt = np.empty(2*h-1)
        tt[::2] = self.t
        tt[1::2] = (self.t[:-1]+self.t[1:])*.5
        self.t = tt
        self.rows = b
        self.cache = None

    def prepare(self):
        if self.cache is not None:
            return self.cache
        a = self.rows
        p = V(self.m.v)[np.maximum(a, 0)]
        if np.any(a < 0):
            for i in range(len(a)):
                good = np.where(a[i] >= 0)[0]
                bad = np.where(a[i] < 0)[0]
                if not len(good):
                    continue
                for k in range(3):
                    p[i, bad, k] = np.interp(
                        bad, good, p[i, good, k], period=a.shape[1])
        du = np.roll(p, -1, axis=1)-np.roll(p, 1, axis=1)
        dt = np.gradient(p, axis=0)
        normals = unit(np.cross(du, dt))*self.sign
        self.cache = p, normals
        return self.cache

    def sculpt(self, field, limit=.0043):
        p, n = self.prepare()
        h, w = self.rows.shape
        u, t = np.meshgrid(np.arange(w)*T/w, self.t)
        d, tint = field(u, t, p)
        d = np.broadcast_to(d, u.shape).copy()
        tint = np.broadcast_to(tint, u.shape)

        # Preserve major wrinkles in the cage and bound the residual detail
        # between its original grid samples.
        if limit is not None and h > 5 and w >= 8:
            coarse = d[::4, ::4]
            tmp = np.empty((len(coarse), w))
            for i, row in enumerate(coarse):
                tmp[i] = np.interp(np.arange(w), 4*np.arange(len(row)),
                                   row, period=w)
            coarse_field = np.empty_like(d)
            for j in range(w):
                coarse_field[:, j] = np.interp(
                    np.arange(h), 4*np.arange(len(coarse)), tmp[:, j])
            d = coarse_field+np.clip(d-coarse_field, -limit, limit)

        valid = self.rows >= 0
        ids = self.rows[valid]
        q = p+n*d[..., None]
        old = V(self.m.gain)[ids]
        for k, pt, gain in zip(ids, q[valid], old*tint[valid]):
            self.m.v[k] = pt
            self.m.gain[k] = float(gain)
        self.cache = None

    def at(self, u, t, lift=0.):
        p, n = self.prepare()
        w = self.rows.shape[1]
        f = float(u) % T*w/T
        j = int(f) % w
        k = (j+1) % w
        a = f-int(f)
        i = int(np.clip(np.searchsorted(self.t, t)-1, 0, len(self.t)-2))
        b = float(sat((t-self.t[i])/max(self.t[i+1]-self.t[i], 1.e-9)))
        pos = mix(mix(p[i, j], p[i, k], a),
                  mix(p[i+1, j], p[i+1, k], a), b)
        normal = unit(mix(mix(n[i, j], n[i, k], a),
                          mix(n[i+1, j], n[i+1, k], a), b))
        return pos+normal*lift

    def normal(self, u, t):
        return unit(self.at(u, t, .001)-self.at(u, t))


def unwrap_low(ob):
    me = ob.data
    me.uv_layers.new(name="UVMap")
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='ANGLE_BASED', margin=.0025)
    bpy.ops.uv.select_all(action='SELECT')
    bpy.ops.uv.average_islands_scale()
    bpy.ops.uv.pack_islands(rotate=True, margin=.003)
    bpy.ops.object.mode_set(mode='OBJECT')
    ob.select_set(False)
    me.uv_layers.active.name = "UVMap"

def finish(m, low, ctx, name):
    return (low.emit(ctx.name(name+"_low"), ctx, low=True),
            m.emit(ctx.name(name+"_high"), ctx))

# ============================================================================
# JOINT SETS AND LOCAL ANATOMICAL FRAMES
# ============================================================================

def reference_joints():
    J = {
        "Hips": Vector((0, 0, .970)),
        "Spine02": Vector((0, 0, 1.070)),
        "Spine01": Vector((0, .005, 1.180)),
        "Spine": Vector((0, .012, 1.300)),
        "neck": Vector((0, .012, 1.485)),
        "Head": Vector((0, -.005, 1.565)),
        "Crown": Vector((0, 0, 1.780)),
    }
    side = {
        "Shoulder": (.025, 0, 1.435),
        "Arm": (.185, .015, 1.425),
        "ForeArm": (.376, .020, 1.213),
        "Hand": (.543, -.031, 1.027),
        "UpLeg": (.092, 0, .925),
        "Leg": (.108, -.008, .505),
        "Foot": (.118, .020, .095),
        "ToeBase": (.130, -.115, .035),
        "ToeEnd": (.137, -.200, .030),
    }
    for s, prefix in ((1, "Left"), (-1, "Right")):
        for k, (x, y, z) in side.items():
            J[prefix+k] = Vector((s*x, y, z))
    return J

def scaled_joints(scale, shoulders=1., hips=1., forward=0.):
    J = {k: p*scale for k, p in reference_joints().items()}
    for prefix in ("Left", "Right"):
        dx = J[prefix+"Arm"].x*(1.-shoulders)
        for key in ("Arm", "ForeArm", "Hand"):
            J[prefix+key].x -= dx
            J[prefix+key].y -= forward*scale
        J[prefix+"Shoulder"].x *= shoulders
        J[prefix+"Shoulder"].y -= forward*scale
        J[prefix+"UpLeg"].x *= hips
    if forward:
        J["neck"].y -= forward*.72*scale
        J["Head"].y -= forward*.92*scale
        J["Spine"].y -= forward*.45*scale
    return J

def female_joints():
    return scaled_joints(.93, .91, 1.05)

def child_joints():
    return scaled_joints(.74, .90, 1.)

def older_joints():
    return scaled_joints(1., .985, 1., .029)

DEFAULT_B = {
    "scale": 1., "chest": 1., "waist": 1., "hips": 1.,
    "shoulders": 1., "belly": 0., "bust": 0., "limb": 1.,
    "hand": 1., "foot": 1., "skin": "skin", "prefix": "",
    "offset": (0., 0., 0.), "shoe_kind": "winter",
}

class Context:
    def __init__(self, J, B):
        self.B = dict(DEFAULT_B)
        self.B.update(B)
        self.scale = float(B.get("scale", J["Hips"].z/.970))
        self.J = {k: V(p)/self.scale for k, p in J.items()}
        self.offset = tuple(self.B["offset"])
        self.collection = B.get("collection", bpy.context.scene.collection)
        self.hip = self.J["Hips"][2]
        self.sh = .5*(self.J["LeftArm"][2]+self.J["RightArm"][2])
        self.neck = self.J["neck"][2]
        self.width = .5*(abs(self.J["LeftArm"][0])+
                         abs(self.J["RightArm"][0]))
        self.limb = self.B["limb"]
        self.forward = .5*(self.J["LeftArm"][1]+self.J["RightArm"][1])-.015
        self.clearance = .006/self.scale

    def j(self, s, name):
        return self.J[("Left" if s == 1 else "Right")+name]

    def name(self, name):
        return self.B["prefix"]+name

    def trunk(self, z, u, ease=0., outer=False):
        b = self.B
        h = self.hip
        w = interp(z, [
            (h-.20, .173*b["hips"]), (h-.06, .175*b["hips"]),
            (h+.03, .172*b["hips"]),
            (self.J["Spine02"][2], .157*b["waist"]),
            (self.J["Spine01"][2], .160*b["waist"]),
            (self.J["Spine"][2], .180*b["chest"]),
            (self.sh-.040, .180*b["chest"]),
            (self.sh+.015, self.width*.975*b["shoulders"]),
            (self.neck, .088)])
        depth = interp(z, [
            (h-.17, .116), (h-.035, .123*b["hips"]),
            (h+.100, .113*b["waist"]),
            (self.J["Spine01"][2], .114),
            (self.J["Spine"][2], .125*b["chest"]),
            (self.sh-.015, .115), (self.neck, .083)])
        cy = interp(z, [(h-.10, .012), (h+.10, .003),
                        (self.sh-.10, .011+self.forward*.65),
                        (self.neck, self.J["neck"][1])])
        if outer:
            w = max(w, .177*b["hips"]+.043*sat((h-z)/.29))
            depth = max(depth, .132)
        exponent = .88 if outer else 1.
        x = (w+ease)*spow(sin(u), exponent)
        front = np.maximum(cos(u), 0.)
        back = np.maximum(-cos(u), 0.)
        belly = b["belly"]*bell(z-h-.115, .125)*front**2
        bust = b["bust"]*bell(z-self.J["Spine"][2]+.005, .080)
        bust *= front*bell(np.abs(sin(u))-.43, .38)
        seat = .011*bell(z-h+.065, .094)*back**2
        y = cy-(depth+ease)*spow(cos(u), exponent)-belly-bust+seat
        return np.stack((x, y, np.zeros_like(u)+z), axis=-1)


class Limb:
    def __init__(self, ctx, s, arm=True):
        self.ctx = ctx
        self.s = s
        keys = ("Arm", "ForeArm", "Hand") if arm else (
            "UpLeg", "Leg", "Foot")
        self.a, self.b, self.c = [ctx.j(s, k) for k in keys]
        self.d0 = unit(self.b-self.a)
        self.d1 = unit(self.c-self.b)
        self.l0 = mag(self.b-self.a)
        self.l1 = mag(self.c-self.b)
        self.L = self.l0+self.l1

    def frame(self, t):
        t = float(t)
        q = smooth((t-self.l0+.055)/.11)
        d = unit(mix(self.d0, self.d1, q))
        y = unit(Y-d*np.dot(Y, d))
        r = unit(np.cross(d, y))*self.s
        c = (self.a+self.d0*t if t <= self.l0 else
             self.b+self.d1*(t-self.l0))
        return c, d, r, y

    def section(self, t, u, rx, ry=None, offset=0., power=1.):
        c, d, r, y = self.frame(t)
        if ry is None:
            ry = rx
        a = np.asarray(rx)*spow(sin(u), power)
        b = -np.asarray(ry)*spow(cos(u), power)+offset
        return c+np.asarray(a)[..., None]*r+np.asarray(b)[..., None]*y

# ============================================================================
# SEWN SECONDARY GEOMETRY
# ============================================================================

def tube(m, path, radius, color, kind="thread", sides=6,
         closed=False, flat=1., guide=None):
    path = V(path)
    if len(path) < 2:
        return
    if closed and mag(path[0]-path[-1]) < 1.e-7:
        path = path[:-1]
    if len(path) < 2:
        return
    sides = even(sides)
    r = np.broadcast_to(V(radius), (len(path),))
    tangent = unit(np.roll(path, -1, axis=0)-np.roll(path, 1, axis=0))
    if not closed:
        tangent[0] = unit(path[1]-path[0])
        tangent[-1] = unit(path[-1]-path[-2])
    a = perpendicular(tangent[0]) if guide is None else unit(guide)
    ang = np.arange(sides)*T/sides
    tg = tag(kind, color)
    rows = []
    for i, (p, d) in enumerate(zip(path, tangent)):
        a = a-d*np.dot(a, d)
        if mag(a) < 1.e-7:
            a = perpendicular(d)
        a = unit(a)
        b = unit(np.cross(d, a))
        pts = p+r[i]*(cos(ang)[:, None]*a+flat*sin(ang)[:, None]*b)
        row = m.ring(pts)
        if rows:
            m.bridge(rows[-1], row, tg)
        rows.append(row)
    if closed:
        m.bridge(rows[-1], rows[0], tg)
    else:
        m.cap(rows[0], tg)
        m.cap(rows[-1], tg)

def ellipsoid(m, p, ax, ay, az, color, kind, n=10, rings=6):
    n = even(n)
    a = np.arange(n)*T/n
    tg = tag(kind, color)
    rows = []
    for v in np.linspace(-1.31, 1.31, rings):
        pts = p+sin(v)*az+cos(v)*(cos(a)[:, None]*ax+sin(a)[:, None]*ay)
        r = m.ring(pts)
        if rows:
            m.bridge(rows[-1], r, tg)
        rows.append(r)
    m.cap(rows[0], tg, p-az)
    m.cap(rows[-1], tg, p+az)

def softbox(m, center, ax, ay, az, color, kind, bevel=.18):
    tg = tag(kind, color)
    coords = [(-1+bevel, -1), (1-bevel, -1), (1, -1+bevel),
              (1, 1-bevel), (1-bevel, 1), (-1+bevel, 1),
              (-1, 1-bevel), (-1, -1+bevel)]
    rows = []
    for z, f in ((-1, .88), (-.71, 1.), (.71, 1.), (1, .88)):
        r = m.ring([center+f*(x*ax+y*ay)+z*az for x, y in coords])
        if rows:
            m.bridge(rows[-1], r, tg)
        rows.append(r)
    m.cap(rows[0], tg)
    m.cap(rows[-1], tg)

def button(m, p, normal, radius, color, kind="plastic", holes=False):
    n = unit(normal)
    a = perpendicular(n)
    b = unit(np.cross(n, a))
    ang = np.arange(12)*T/12
    tg = tag(kind, color)
    rows = []
    for z, r in ((-.0006, .82), (0., 1.), (.0023, 1.), (.0031, .82)):
        pts = p+n*z+radius*r*(cos(ang)[:, None]*a+sin(ang)[:, None]*b)
        row = m.ring(pts)
        if rows:
            m.bridge(rows[-1], row, tg)
        rows.append(row)
    m.cap(rows[0], tg)
    m.cap(rows[-1], tg)
    if holes:
        for x in (-1, 1):
            for y in (-1, 1):
                q = p+n*.0032+radius*.19*(x*a+y*b)
                ellipsoid(m, q, a*.00077, b*.00077, n*.00027,
                          C("black"), "thread", 6, 3)

def stitches(m, path, color, spacing=.0033, radius=.00029):
    p = V(path)
    if len(p) < 2:
        return
    dist = np.r_[0., np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
    ts = np.arange(.00035, dist[-1]-.0022, spacing)
    if not len(ts):
        return
    def sample(t):
        return np.stack([np.interp(t, dist, p[:, j]) for j in range(3)],
                        axis=1)
    aa, bb = sample(ts), sample(ts+.00196)
    d = unit(bb-aa)
    a = np.cross(d, np.broadcast_to(Z, d.shape))
    mask = np.linalg.norm(a, axis=1) < .01
    a[mask] = np.cross(d[mask], X)
    a = unit(a)*radius
    b = unit(np.cross(d, a))*radius
    tg = tag("thread", color)
    for v, w, x, y in zip(aa, bb, a, b):
        r = m.ring((v+x, v+y, v-x, v-y))
        s = m.ring((w+x, w+y, w-x, w-y))
        m.bridge(r, s, tg)
        m.face(r[::-1], tg)
        m.face(s, tg)

def seam(m, g, u0, t0, u1, t1, color, radius=.001,
         sewn=True, count=42, lift=.00075, stitch_color=None):
    path = [g.at(mix(u0, u1, q), mix(t0, t1, q), lift)
            for q in np.linspace(0, 1, count)]
    tube(m, path, radius, color, "thread", 6)
    if sewn:
        stitches(m, [g.at(mix(u0, u1, q), mix(t0, t1, q),
                          lift+radius*.82) for q in np.linspace(0, 1, count)],
                 color*1.33 if stitch_color is None else stitch_color)

def band(m, g, t, width, color, kind, lift=.002,
         u0=0., u1=T, count=56):
    full = abs(u1-u0-T) < 1.e-5
    angles = np.linspace(u0, u1, count, endpoint=not full)
    tg = tag(kind, color)
    rows = []
    for dt, elevation in ((-.5, -.00025), (-.5, .55*lift),
                          (-.41, lift), (.41, lift),
                          (.5, .55*lift), (.5, -.00025)):
        r = m.ring([g.at(u, t+dt*width, elevation) for u in angles])
        if rows:
            m.bridge(rows[-1], r, tg,
                     None if full else lambda i: i == len(r)-1)
        rows.append(r)
    m.bridge(rows[-1], rows[0], tg,
             None if full else lambda i: i == len(rows[0])-1)
    if not full:
        for i in (0, -1):
            m.cap([r[i] for r in rows], tg)

def panel(m, g, u0, u1, t0, t1, color, kind,
          lift=.0028, bulge=.001, slant=0., nu=8, nt=8,
          sewn=True, shape=None):
    tg = tag(kind, color)
    def sample(x, y, back=False):
        a, t = mix(u0, u1, x), mix(t0, t1, y)+slant*(x-.5)
        if shape is not None:
            a, t = shape(x, y, a, t)
        h = -.00030 if back else lift+bulge*sin(P*x)*sin(P*y)
        return g.at(a, t, h)
    grids = []
    for back in (False, True):
        rows = []
        for j in range(nt+1):
            r = m.ring([sample(i/nu, j/nt, back) for i in range(nu+1)])
            if rows:
                for i in range(nu):
                    m.face((rows[-1][i], rows[-1][i+1], r[i+1], r[i]),
                           tg)
            rows.append(r)
        grids.append(rows)
    def border(rows):
        return (rows[0][:-1]+[r[-1] for r in rows[:-1]]+
                rows[-1][:0:-1]+[r[0] for r in rows[:0:-1]])
    m.bridge(border(grids[0]), border(grids[1]), tg)
    if sewn:
        path = ([sample(x, .045) for x in np.linspace(.04, .96, 18)]+
                [sample(.96, y) for y in np.linspace(.045, .955, 18)]+
                [sample(x, .955) for x in np.linspace(.96, .04, 18)]+
                [sample(.04, y) for y in np.linspace(.955, .045, 18)])
        stitches(m, path, color*1.30)

def zipper(m, g, u0, t0, u1, t1, color, waterproof=False,
           teeth=True, lift=.0025, slider=True):
    steps = max(20, int(abs(t1-t0)/.004)+12)
    uv = [(mix(u0, u1, q), mix(t0, t1, q))
          for q in np.linspace(0, 1, steps)]
    p = V([g.at(a, t, lift) for a, t in uv])
    n = V([g.normal(a, t) for a, t in uv])
    d = unit(np.gradient(p, axis=0))
    a = unit(np.cross(n, d))
    for s in (-1, 1):
        tube(m, p+s*.0038*a, .0027, color,
             "rubber" if waterproof else "cotton", 6,
             flat=.38, guide=a[0])
        if not waterproof:
            stitches(m, p+s*.0058*a+n*.001, color*1.45)
    tube(m, p+n*.00025, .00135, C("black"), "rubber", 6)
    if teeth and not waterproof:
        dist = np.r_[0., np.cumsum(np.linalg.norm(np.diff(p, axis=0),
                                                  axis=1))]
        tg = tag("metal", C("metal")*.65)
        for j, t in enumerate(np.arange(.002, dist[-1]-.002, .0031)):
            i = min(len(p)-1, max(1, np.searchsorted(dist, t)))
            f = (t-dist[i-1])/max(.000001, dist[i]-dist[i-1])
            center = mix(p[i-1], p[i], f)+n[i]*.0012
            center += a[i]*(.00053 if j % 2 else -.00053)
            x, y, z = a[i]*.0015, d[i]*.00091, n[i]*.00056
            r = m.ring((center-x-y-z, center+x-y-z,
                        center+x+y-z, center-x+y-z))
            w = m.ring((center-x-y+z, center+x-y+z,
                        center+x+y+z, center-x+y+z))
            m.bridge(r, w, tg)
            m.face(r[::-1], tg)
            m.face(w, tg)
    if slider:
        i = -2
        q = p[i]+n[i]*.002
        softbox(m, q, a[i]*.0047, d[i]*.0055, n[i]*.0017,
                C("metal"), "metal")
        anchor = q+n[i]*.002
        tube(m, [anchor+a[i]*.0026,
                 anchor-d[i]*.013+a[i]*.003,
                 anchor-d[i]*.017,
                 anchor-d[i]*.013-a[i]*.003,
                 anchor-a[i]*.0026], .00095, C("metal"), "metal", 6)

def folded_return(m, row, center, inside_axis, tg, thickness=.0065,
                  depth=.030, cut=0):
    # Only a short facing. There is deliberately NO full inner garment shell.
    p = V([m.v[i] for i in row])
    axis = unit(inside_axis)
    radial = p-V(center)
    radial -= (radial@axis)[:, None]*axis
    radial = unit(radial)
    prev = row
    m.seam_ring(row)
    for amount, step, shade in (
            (.0025, -.0008, .94),
            (thickness, .004, .82),
            (thickness+.002, depth, .73)):
        r = m.ring(p-radial*amount+axis*step, shade)
        m.bridge(prev, r, tg, cut=cut)
        prev = r
    return prev

# ============================================================================
# COLLISION BODY
# ============================================================================

def base_body(J, B):
    ctx = Context(J, B)
    m = Mesh()
    skin = tag("skin", ctx.B["skin"])
    u = np.arange(32)*T/32
    h = ctx.hip
    levels = [h-.140, h-.110, h-.075, h-.030, h+.008,
              ctx.J["Spine02"][2], ctx.J["Spine01"][2],
              ctx.J["Spine"][2]-.046, ctx.J["Spine"][2],
              ctx.sh-.068, ctx.sh-.025, ctx.sh+.009,
              ctx.neck-.026, ctx.neck, ctx.J["Head"][2]-.022]
    rows = []
    for i, z in enumerate(levels):
        p = ctx.trunk(z, u)
        if i == 0:
            p[:, :2] *= .74
        if z >= ctx.neck:
            p = np.stack((.059*sin(u),
                          ctx.J["neck"][1]-.060*cos(u),
                          np.zeros_like(u)+z), axis=1)
        r = m.ring(p)
        if rows:
            m.bridge(rows[-1], r, skin)
        rows.append(r)
    m.cap(rows[0], skin)
    m.cap(rows[-1], skin)

    for s in (1, -1):
        for arm in (True, False):
            limb = Limb(ctx, s, arm)
            k, L = limb.l0, limb.L
            if arm:
                profile = [
                    (-.028, .033, .034), (0., .052, .052),
                    (.030, .058, .057), (.062, .056, .055),
                    (.110, .0525, .0525), (k-.082, .049, .050),
                    (k-.042, .042, .043), (k-.019, .039, .039),
                    (k, .038, .039), (k+.019, .039, .038),
                    (k+.042, .043, .042), (k+.075, .045, .045),
                    (L-.098, .036, .035), (L-.046, .029, .031),
                    (L-.022, .025, .030), (L, .0225, .030),
                    (L+.022, .022, .031)]
            else:
                profile = [
                    (-.043, .071, .077), (-.022, .085, .089),
                    (0., .0875, .0875), (.030, .0875, .088),
                    (.062, .087, .089), (.105, .084, .087),
                    (.175, .075, .078), (k-.105, .062, .066),
                    (k-.048, .052, .058), (k-.023, .050, .054),
                    (k, .049, .055), (k+.023, .048, .052),
                    (k+.051, .050, .053), (k+.105, .059, .063),
                    (k+.155, .060, .061), (L-.140, .045, .048),
                    (L-.085, .036, .039), (L-.042, .032, .035),
                    (L-.019, .033, .035), (L, .034, .035),
                    (L+.022, .032, .034)]
            rows = []
            a = np.arange(20)*T/20
            for t, rx, ry in profile:
                offset = 0. if arm else .006*bell(t-k-.125, .078)
                r = m.ring(limb.section(t, a, rx*ctx.limb,
                                        ry*ctx.limb, offset))
                if rows:
                    m.bridge(rows[-1], r, skin)
                rows.append(r)
            m.cap(rows[0], skin)
            m.cap(rows[-1], skin)
    return m.emit(ctx.name("Body_collision"), ctx, collision=True)

# ============================================================================
# ANALYTIC FOLD SCULPTING
# ============================================================================

def ridge(x, width):
    return bell(x, width)-.54*bell(x-1.37*width, .81*width)

def compression(u, t, center, seed, spread=1., count=6):
    rng = np.random.default_rng(seed)
    d = np.zeros_like(u)
    shifts = np.linspace(-.069, .070, count)
    for i, shift in enumerate(shifts):
        a = wrap(u-rng.uniform(-.35, .35))
        slope = (-1 if i % 2 else 1)*rng.uniform(.019, .039)
        line = (center+shift*spread+rng.uniform(-.005, .005)+
                slope*sin(a*1.11)+.005*sin(a*2.77+rng.uniform(0, T)))
        width = rng.uniform(.009, .016)*spread
        mask = bell(a, rng.uniform(.72, 1.26))
        d += (rng.uniform(.007, .013)*mask*
              ridge(t-line, width))
    return d

def chamber_lines(start, end, seed):
    rng = np.random.default_rng(seed)
    n = max(2, int(round((end-start)/.101)))
    spans = rng.uniform(.090, .111, n)
    spans *= (end-start)/spans.sum()
    return np.r_[start, start+np.cumsum(spans)]

def sag_line(u, z, i, phase):
    return (z+.0041*sin(2*u+phase+i*.71)+
            .0022*sin(4*u+i*1.43+phase)+
            .00105*sin(7*u-i*.87))

def quilting(u, t, lines, seed, phase):
    rng = np.random.default_rng(seed)
    d, tint = np.zeros_like(u), np.ones_like(u)
    for i in range(len(lines)-1):
        lo = sag_line(u, lines[i], i, phase)
        hi = sag_line(u, lines[i+1], i+1, phase)
        f = (t-lo)/np.maximum(hi-lo, .025)
        inside = (f >= 0.) & (f < 1.)
        puff = np.maximum(sin(P*np.clip(f, 0., 1.)), 0.)**.69
        amplitude = rng.uniform(.0145, .0185)
        d += inside*amplitude*puff*(1.+.059*sin(3*u+i*1.31))
        for _ in range(3):
            a = rng.uniform(-P, P)
            q = rng.uniform(.26, .78)
            d -= (rng.uniform(.0013, .0034)*bell(wrap(u-a), .15)*
                  bell(f-q, .19)*inside)
    for i, z in enumerate(lines):
        line = sag_line(u, z, i, phase)
        x = t-line
        seam = bell(x, .0037)
        d -= .0017*seam
        tint -= .225*seam
        # Short, tapered pressure wrinkles independently placed at each seam.
        for _ in range(int(rng.integers(8, 15))):
            a = rng.uniform(-P, P)
            direction = rng.choice([-1., 1.])
            reach = rng.uniform(.011, .032)
            drift = rng.uniform(-.065, .065)
            q = x*direction/reach
            mask = smooth((q+.10)/.25)*smooth((1.1-q)/.65)
            v = wrap(u-a-drift*q)
            d += (rng.uniform(.0015, .0034)*mask*
                  ridge(v, rng.uniform(.023, .057)))
    return d, tint

def sleeve_fold(arm, kind, start, end, lines):
    s = arm.s
    def field(u, t, p):
        a = wrap(u+P/2-.17*s)
        d = compression(a, t, arm.l0, 372+17*s, .90, 6)
        d += .48*compression(wrap(u-.47*s), t, end-.080,
                             618+12*s, .77, 5)
        d += .0047*bell(wrap(u-P/2), 1.3)*ridge(
            t-arm.l0-.039-.035*sin(u+.7*s), .020)
        d += .0042*sin(3*u+.67*s+t*4.2)*bell(t-start-.060, .14)
        tint = 1.+np.clip(d*6.8, -.15, .065)
        if kind == "down":
            q, c = quilting(u, t, lines, 800+21*s, .60+s*.42)
            d = q+.49*d
            tint *= c
        elif kind == "wool":
            d *= .56
        elif kind == "scrubs":
            d = .0021*sin(3*u+.4*s)
        elif kind == "shell":
            d *= 1.05
            d += .004*bell(a, 1.3)*ridge(
                t-arm.l0-.074-.050*sin(a+.51), .015)
        cuff = smooth((t-end+.052)/.032)
        if kind != "scrubs":
            d = d*(1-cuff)+.0017*sin(17*u+.33*sin(5*u))*cuff
        return d*smooth((t-start)/.023)*smooth((end-t)/.011), tint
    return field

# ============================================================================
# CONTINUOUS JACKET PATTERN AND ARMHOLE GUSSETS
# ============================================================================

def build_outer(J, B, style, kind):
    st = style_dict(style)
    ctx = Context(J, B)
    m = Mesh()
    defaults = {
        "down": "navy", "shell": "red", "wool": "camel",
        "parka": "forest", "uniform": "navy", "scrubs": "teal"}
    col = C(st.get("color", defaults[kind]))
    trim = C(st.get("accent", "charcoal"))
    lining = C(st.get("lining", "lining"))
    mat = {
        "down": "down", "shell": "shell", "wool": "wool",
        "parka": "cotton", "uniform": "shell", "scrubs": "cotton"}[kind]
    ease = {"down": .028, "shell": .038, "wool": .037,
            "parka": .042, "uniform": .034, "scrubs": .023}[kind]
    h, sh = ctx.hip, ctx.sh
    bottom = h+{"down": -.077, "shell": -.129, "wool": -.287,
                "parka": -.181, "uniform": -.061, "scrubs": -.085}[kind]
    ab, at = sh-.170, sh+.046
    cb = max(at+.016, ctx.neck+.009)
    ct = cb+{"down": .075, "shell": .084, "wool": .060,
             "parka": .080, "uniform": .058, "scrubs": .010}[kind]
    n = 32
    u = np.arange(n)*T/n
    down_lines = chamber_lines(bottom+.024, at-.004, 452)
    if kind == "down":
        lower = [bottom, bottom+.009, bottom+.024]
        for a, b in zip(down_lines[:-1], down_lines[1:]):
            for z in (a+.018, mix(a, b, .52), b-.018, b):
                if bottom+.028 < z < ab-.012:
                    lower.append(z)
        lower.append(ab)
    else:
        lower = list(np.linspace(bottom, ab, 17))
        lower[1] = bottom+.009
        lower[2] = bottom+.030
    lower = sorted(set(lower))
    ia = len(lower)-1
    levels = lower+list(np.linspace(ab, at, 5)[1:])
    ib = len(levels)-1
    levels += [at+.008, cb]
    if kind != "scrubs":
        levels += [cb+.011, ct-.020, ct-.007, ct]
    else:
        levels += [ct]
    levels = V(levels)
    for i in range(1, len(levels)):
        levels[i] = max(levels[i], levels[i-1]+.002)
    ct = levels[-1]
    cb = levels[ib+2]
    holes = {s: [(n//4 if s == 1 else 3*n//4)+i
                 for i in range(-3, 3)] for s in (1, -1)}

    def torso_points(i, z):
        p = ctx.trunk(z, u, ease, kind in ("wool", "parka"))
        if i <= ia:
            if kind in ("down", "shell", "parka", "uniform"):
                p[:, 0] += .008*bell(z-h-.09, .15)*sin(u)
            if kind == "wool" and st.get("belt", True):
                q = bell(z-h-.100, .10)
                p[:, 0] -= .011*q*sin(u)
                p[:, 1] += .007*q*cos(u)
            if kind != "scrubs":
                p[:, 0] += .006*bell(z-bottom-.051, .055)*sin(u)
        if ia <= i <= ib:
            q = (i-ia)/(ib-ia)
            f = np.abs(sin(u))**5
            target = (ctx.width+ease*.46+.014*sin(P*q))*sin(u)
            p[:, 0] = mix(p[:, 0], target, f)
            p[:, 1] -= .017*cos(u)*f
            p[:, 2] += .004*cos(2*u)*sin(P*q)
        if i == ib+1:
            p[:, 0] = (ctx.width*.77+.013)*sin(u)
            p[:, 1] = .012+ctx.forward-(.112+ease*.40)*cos(u)
        if i >= ib+2:
            f = sat((z-cb)/max(.003, ct-cb))
            if kind == "scrubs":
                p[:, 0] = .089*sin(u)
                p[:, 1] = ctx.J["neck"][1]-.085*cos(u)
                p[:, 2] -= .112*np.maximum(cos(u), 0.)**8
            else:
                p[:, 0] = (.099+.009*f)*sin(u)
                p[:, 1] = ctx.J["neck"][1]-(.094+.011*f)*cos(u)
                p[:, 2] -= (.012+.014*f)*np.maximum(cos(u), 0.)**3
                p[:, 2] += .005*f*np.maximum(-cos(u), 0.)
        return p

    torso = []
    for i, z in enumerate(levels):
        row = m.ring(torso_points(i, z))
        if torso:
            def skip(j):
                return ia <= i-1 < ib and (
                    j in holes[1] or j in holes[-1])
            def body_tag(j):
                color = col
                if kind == "shell":
                    if ((5 <= j < 11 or 21 <= j < 27) and i <= ia):
                        color = trim
                    if ib <= i <= ib+2:
                        color = trim
                if kind == "down" and i == 1:
                    color = col*.79
                chart = ("collar" if i > ib+2 else
                         "back" if 8 <= j < 24 else "front")
                return tag(mat, color, chart)
            m.bridge(torso[-1], row, body_tag, skip, cut=[8, 24])
        torso.append(row)
    m.seam_ring(torso[ib+2])
    body = m.surface(torso, levels, 1)

    folded_return(m, torso[0], V((0, .009, bottom)), Z,
                  tag(mat, col*.72, "hem"), .0065/ctx.scale, .030,
                  [8, 24])
    folded_return(m, torso[-1],
                  V((0., ctx.J["neck"][1], ct)), -Z,
                  tag("fleece" if kind != "scrubs" else mat,
                      lining if kind != "scrubs" else col*.85,
                      "collarFacing"), .0062/ctx.scale, .030, 0)

    def socket(s):
        center = 8 if s == 1 else 24
        left, right = center-3, center+3
        ids = []
        for k in range(left, right):
            ids.append(torso[ib][k % n])
        for j in range(ib, ia, -1):
            ids.append(torso[j][right % n])
        for k in range(right, left, -1):
            ids.append(torso[ia][k % n])
        for j in range(ia, ib):
            ids.append(torso[j][left % n])
        # Exact correspondence: anterior=0, shoulder apex=5,
        # posterior=10, armpit bottom=15.
        return ([ids[(18+j) % 20] for j in range(20)] if s == 1 else
                [ids[(8-j) % 20] for j in range(20)])

    sleeves = []
    for s in (1, -1):
        arm = Limb(ctx, s, True)
        k, L = arm.l0, arm.L
        start = .106
        end = k-.064 if kind == "scrubs" else L+.015
        if kind == "scrubs":
            ts = np.linspace(start, end, 9)
        else:
            ts = V([start, start+.029, start+.058,
                    k-.074, k-.048, k-.024, k, k+.023,
                    k+.047, k+.073, k+.098,
                    mix(k+.098, end-.086, .50), end-.086,
                    end-.063, end-.046, end-.031, end-.019,
                    end-.009, end])
            ts = np.unique(np.round(ts, 7))
        ts = np.sort(ts)
        a = np.arange(20)*T/20
        def sleeve_points(t):
            rx = interp(t, [(start, .059), (k-.08, .053),
                            (k, .044), (k+.074, .048),
                            (L-.080, .037), (L, .031)])*ctx.limb
            rx += {"down": .025, "shell": .034, "wool": .027,
                   "parka": .035, "uniform": .030, "scrubs": .021}[kind]
            if kind != "scrubs":
                q = smooth((t-end+.064)/.044)
                target = (.048 if kind == "down" else .052)*max(
                    1., ctx.limb*.94)
                rx = mix(rx, target, q)
            return arm.section(t, a, rx, rx*1.036)

        opening = socket(s)
        m.seam_ring(opening)
        opening_pts = V([m.v[i] for i in opening])
        shoulder = sleeve_points(start)
        center, d, r, y = arm.frame(.062)
        gusset = mix(opening_pts, shoulder, .52)
        gusset += (.018*np.maximum(sin(a), 0.)**1.6)[:, None]*r
        gusset += (.007*np.maximum(-sin(a), 0.)**2)[:, None]*d
        cap = m.ring(gusset)
        chart = "sleeve"+str(s)
        m.bridge(opening, cap, tag(mat, trim if kind == "shell" else col,
                                   chart), cut=15)
        prev = cap
        sleeve_rows = []
        for i, t in enumerate(ts):
            row = m.ring(sleeve_points(t))
            def sleeve_tag(j):
                color = col
                fabric = mat
                if kind == "shell" and (11 <= j < 19 or i < 2):
                    color = trim
                if kind == "down" and t > end-.041:
                    color = col*.70
                    fabric = "knit"
                return tag(fabric, color, chart)
            m.bridge(prev, row, sleeve_tag, cut=15)
            sleeve_rows.append(row)
            prev = row
        g = m.surface(sleeve_rows, ts, -s)
        c, d, r, y = arm.frame(end)
        folded_return(m, prev, c, -d, tag(mat, col*.68, chart+"Facing"),
                      .0062/ctx.scale, .029, 15)
        lines = chamber_lines(start+.012, end-.043, 650+s)
        sleeves.append((s, arm, g, start, end, lines))

    low = m.subdivide()

    def torso_field(u, z, p):
        front = np.maximum(cos(u), 0.)
        back = np.maximum(-cos(u), 0.)
        d = .0045*sin(5*u+3.8*z+.63)*bell(z-h-.075, .245)
        for s in (-1, 1):
            a = wrap(u-s*1.19)
            line = ab-.071-.128*a*s
            d += .0088*bell(a, .81)*ridge(z-line, .019)
            d -= .0056*bell(a+.13*s, .69)*ridge(
                z-line+.048+.012*sin(4*a), .015)
            d += .0063*bell(wrap(u-s*.49), .56)*ridge(
                z-h-.085-.068*sin(u*1.8+s), .021)
        d += .0056*back*bell(z-h-.088, .210)*sin(4.6*u+z*6.1)
        d += .0041*front*bell(z-h-.021, .110)*sin(8*u+z*7.3)
        d += .0038*bell(z-bottom-.032, .029)*(
            sin(14*u+.71)+.48*sin(23*u-1.37))
        if kind == "shell":
            for i, (a, slope) in enumerate(((.64, .154), (-.57, -.191),
                                             (2.42, -.171), (-2.24, .142))):
                v = wrap(u-a)
                line = sh-.202-.087*i+slope*sin(v+.32*i)
                d += (.0086-.0005*i)*bell(v, 1.02)*ridge(
                    z-line, .024)
            d += .0073*ridge(z-bottom-.078-.021*sin(3*u+.9), .020)
            d -= .0045*ridge(z-bottom-.042-.016*sin(4*u), .014)
        tint = 1.+np.clip(d*7.7, -.16, .068)
        if kind == "down":
            q, c = quilting(u, z, down_lines, 452, .73)
            mask = smooth((z-bottom-.008)/.018)*smooth((at+.017-z)/.025)
            d = .51*d+q*mask
            tint *= c
        if kind == "wool":
            skirt = smooth((h+.077-z)/.290)
            d = .66*d+skirt*(
                .0081*sin(5*u+z*2.47)+.0043*sin(8*u-2.7*z)+
                .0030*sin(3*u+z*1.8))
            d += .005*bell(z-h-.045, .060)*sin(6*u-.41)
        if kind == "scrubs":
            d *= .65
        if kind == "uniform":
            d *= .75
        hole = (smooth((z-ab+.020)/.035)*smooth((at+.022-z)/.036)*
                smooth((np.abs(sin(u))-.70)/.24))
        d *= 1.-hole
        d *= .42+.58*smooth(np.abs(wrap(u))/.18)
        d *= smooth((z-bottom)/.014)*smooth((cb-z)/.026)
        tint *= 1.+.063*bell(z-bottom-.011, .010)
        return d, tint

    body.sculpt(torso_field)
    for s, arm, g, start, end, lines in sleeves:
        g.sculpt(sleeve_fold(arm, kind, start, end, lines))
    m.project(low)

    band(m, body, bottom+.018, .022, col*.85, mat, .0021)
    for s in (-1, 1):
        seam(m, body, s*P/2, bottom+.026, s*P/2, ab-.005,
             col*.61, .00115)
    if kind != "scrubs":
        band(m, body, ct-.010, .012, col*.76, mat, .0020)
        seam(m, body, .11, cb+.005, T-.11, cb+.005,
             col*.64, .00115, True, 84)
    else:
        tube(m, [body.at(a, ct, .001)
                 for a in np.linspace(0, T, 80, endpoint=False)],
             .003, col*.76, "cotton", 8, True)

    if kind == "shell":
        # These angles and heights are the exact cage panel edges.
        for j in (5, 11, 21, 27):
            a = j*T/n
            seam(m, body, a, bottom+.026, a, ab,
                 trim*.72, .0015, True, 54)
        for z in (levels[ib-1], levels[ib+2]):
            for a0, a1 in ((-5*T/n, 5*T/n), (11*T/n, 21*T/n)):
                seam(m, body, a0, z, a1, z, trim*.77,
                     .0014, True, 42)

    for s, arm, g, start, end, lines in sleeves:
        cuff = .028 if kind == "scrubs" else .041
        band(m, g, end-.55*cuff, cuff,
             trim if kind == "shell" else col*.74,
             "knit" if kind == "down" else mat, .0024)
        seam(m, g, 1.5*P, start+.006, 1.5*P, end-.041,
             col*.62, .0011, True, 50)
        if kind == "shell":
            for j in (11, 19):
                a = j*T/20
                seam(m, g, a, g.t[8], a, end-.042,
                     trim*.75, .0014, True, 50)
            seam(m, g, 0., g.t[4], T, g.t[4],
                 trim*.75, .0012, True, 52)
            panel(m, g, .30, 1.92, end-.050, end-.015,
                  trim*.72, "rubber", .0035, .001, nu=11, nt=4)
            zipper(m, g, -1.46, start+.008, -1.31, arm.l0-.025,
                   trim, True, False)
            if s == 1:
                panel(m, g, .16, 1.51, arm.l0+.063, end-.074,
                      col*.93, mat, .0029, .0012)
                zipper(m, g, .21, arm.l0+.068, .24, end-.078,
                       C("black"), True, False, .0043)
        if kind == "down":
            for i, t in enumerate(lines):
                path = [g.at(a, sag_line(a, t, i, .60+s*.42), .00065)
                        for a in np.linspace(0, T, 65)]
                tube(m, path, .00060, col*.55, "thread", 6)
                stitches(m, path, col*.94, .0035, .00024)
        if kind == "uniform":
            band(m, g, arm.l0-.085, .035, C("reflect"),
                 "reflect", .0022)

    if kind == "down":
        for i, z in enumerate(down_lines):
            intervals = ([(0., T)] if z < ab-.010 else
                         [(-.96, .96), (P-.96, P+.96)])
            for a0, a1 in intervals:
                path = [body.at(a, sag_line(a, z, i, .73), .00072)
                        for a in np.linspace(a0, a1, 99)]
                tube(m, path, .00065, col*.57, "thread", 6)
                stitches(m, path, col*.97, .00345, .00024)

    if kind in ("down", "shell", "uniform", "parka"):
        zipper(m, body, 0., bottom+.027, 0., ct-.012,
               trim if kind == "shell" else col*.52,
               kind == "shell", kind != "shell", .0029)
        if kind != "shell":
            panel(m, body, -.125, -.010, bottom+.025, ct-.014,
                  col, mat, .0044, .0008, nu=5, nt=41)
        else:
            for a in (-.079, .079):
                seam(m, body, a, bottom+.028, a, ct-.021,
                     trim, .0011, False)

    if kind in ("down", "shell", "uniform"):
        for s in (-1, 1):
            ua, ub = s*.43, s*.90
            z0, z1 = bottom+.073, bottom+.205
            zipper(m, body, ua, z0, ub, z1, col*.46,
                   kind == "shell", kind == "down", .0032)
            seam(m, body, ua+s*.052, z0, ub+s*.052, z1,
                 col*.78, .00115, True)

    if kind == "shell":
        panel(m, body, .16, .94, sh-.218, sh-.071,
              col*.96, mat, .0021, .0009, nu=11, nt=10)
        zipper(m, body, .206, sh-.210, .216, sh-.080,
               C("black"), True, False, .0042)
        for s in (-1, 1):
            p = body.at(s*.87, bottom+.023, .004)
            tube(m, [p, p+V((s*.009, -.004, -.013)),
                     p+V((s*.004, -.004, -.026)),
                     p+V((-s*.004, -.002, -.012)), p],
                 .00135, C("black"), "rubber", 6)
            softbox(m, p+V((0, -.002, -.007)),
                    X*.0054, Y*.0035, Z*.0047, C("black"), "plastic")

    if kind == "wool":
        panel(m, body, -.36, .15, bottom+.020, cb-.020,
              col*.97, mat, .0035, .0008, nu=8, nt=38)
        collar_style = st.get("collar", "shawl")
        if collar_style in ("lapel", "shawl"):
            for s in (-1, 1):
                def shape(x, y, a, t, s=s):
                    center = (.095+.275*y+.055*sin(P*y))
                    width = (.025+.244*sin(P*y)**.69)
                    if collar_style == "lapel":
                        width *= 1.-.35*bell(y-.73, .058)
                    return s*(center+width*(2*x-1)), t
                panel(m, body, 0., 1., sh-.252, cb+.030,
                      col*.92, "wool", .0042, .0024,
                      nu=9, nt=22, shape=shape)
        for s in (-1, 1):
            for z in np.linspace(h-.002, sh-.105, 4):
                a = s*.301
                button(m, body.at(a, z, .0046), body.normal(a, z),
                       .0101, C("leather")*.55, "plastic", True)
            a, b = sorted((s*.49, s*1.09))
            panel(m, body, a, b, h-.100, h-.053,
                  col*.91, mat, .0038, .0012, -.029*s, 11, 5)
            seam(m, body, s*.51, h-.090, s*1.05, h-.116,
                 col*.72, .0011)
        if st.get("belt", True):
            band(m, body, h+.101, .052, col*.89, mat, .0041)
            q = body.at(-.055, h+.101, .005)
            a, b = X*.023, Z*.019
            tube(m, [q-a-b, q+a-b, q+a+b, q-a+b],
                 .0021, C("brass")*.76, "metal", 8, True)
            panel(m, body, .17, .37, h+.022, h+.123,
                  col*.92, mat, .0046, .0006, -.025, 5, 10)

    if kind == "parka":
        for s in (-1, 1):
            for i, z in enumerate((h-.112, sh-.255)):
                a, b = sorted((s*.20, s*(1.02 if i == 0 else .90)))
                ht = .141 if i == 0 else .125
                panel(m, body, a, b, z, z+ht, col*.90, mat,
                      .0034, .0042, nu=12, nt=11)
                panel(m, body, a-.015, b+.015, z+ht-.034, z+ht+.008,
                      col, mat, .0048, .0014, nu=12, nt=5)
                for q in (.24, .76):
                    a1 = mix(a, b, q)
                    button(m, body.at(a1, z+ht-.017, .0055),
                           body.normal(a1, z+ht-.017), .0052,
                           C("metal")*.58, "metal")

    if kind == "uniform":
        band(m, body, sh-.151, .035, C("reflect"), "reflect", .0022)
        panel(m, body, P-.64, P+.64, sh-.110, sh-.046,
              C("reflect")*.87, "reflect", .0024, .0005, nu=18, nt=6)
        band(m, body, h+.026, .058, C("black"), "leather", .0042)
        for a in (-1.38, -.91, -.51, .58, 1.04, 1.43, 2.56, 3.63):
            panel(m, body, a-.148, a+.148, h-.024, h+.081,
                  C("black")*1.45, "leather", .005, .004, nu=5, nt=7)
            panel(m, body, a-.147, a+.147, h+.051, h+.083,
                  C("black")*1.7, "leather", .007, .001, nu=5, nt=3)
        for s in (-1, 1):
            panel(m, body, min(s*.40, s*.97), max(s*.40, s*.97),
                  sh+.017, sh+.046, col*.75, mat,
                  .004, .0012, nu=9, nt=4)
        panel(m, body, -.69, -.51, h+.111, sh-.023,
              C("black")*1.8, "cotton", .003, .0007, nu=4, nt=18)
        p = body.at(-.59, sh-.186, .009)
        normal = body.normal(-.59, sh-.186)
        side = unit(np.cross(Z, normal))
        softbox(m, p, side*.027, normal*.008, Z*.048,
                C("black"), "plastic")
        for i in range(6):
            q = p+normal*.0083+Z*(.003+i*.004)
            tube(m, [q-side*.020, q+side*.020],
                 .0010, C("charcoal"), "rubber", 6)
        tube(m, [p+Z*.046-side*.017, p+Z*.112-side*.021],
             .0027, C("black"), "rubber", 8)

    if kind == "scrubs":
        for s in (-1, 1):
            a, b = sorted((s*.18, s*.93))
            panel(m, body, a, b, bottom+.027, bottom+.173,
                  col*.95, mat, .0025, .0028, nu=11, nt=10)
        panel(m, body, .21, .78, sh-.224, sh-.116,
              col*.96, mat, .0026, .0018, nu=9, nt=8)

    if kind in ("shell", "parka") or st.get("hood", False):
        build_hood_mesh(m, low, ctx, col, lining, mat, kind == "parka")

    name = {"down": "DownJacket", "shell": "SkiShell",
            "wool": "WoolCoat", "parka": "Parka",
            "uniform": "UniformJacket", "scrubs": "ScrubTunic"}[kind]
    return finish(m, low, ctx, name)


def build_hood_mesh(m, low, ctx, col, lining, mat, fur=False):
    hood = Mesh()
    n = 20
    u = np.arange(n)*T/n
    sh = ctx.sh
    rows = []
    profiles = [
        (-.186, .045, .172, .029),
        (-.164, .101, .184, .042),
        (-.129, .140, .186, .057),
        (-.087, .153, .177, .073),
        (-.043, .155, .164, .084),
        (-.005, .145, .149, .090),
        (.026, .132, .130, .092),
        (.050, .125, .113, .093),
        (.066, .121, .104, .092),
        (.073, .120, .103, .092)]
    for j, (z, rx, cy, ry) in enumerate(profiles):
        q = j/(len(profiles)-1)
        p = np.stack((
            rx*sin(u),
            cy+ctx.forward-ry*cos(u)+.010*sin(3*u+q*4.3)*sin(P*q),
            sh+z-.045*q*np.maximum(-cos(u), 0.)+
            .010*sin(2*u+.72)*sin(P*q)), axis=1)
        r = hood.ring(p)
        if rows:
            hood.bridge(rows[-1], r, tag(mat, col, "hood"), cut=0)
        rows.append(r)
    hood.cap(rows[0], tag(mat, col, "hoodBottom"))
    top = V([hood.v[k] for k in rows[-1]])
    folded_return(hood, rows[-1], top.mean(0), -Z,
                  tag("fleece", lining, "hoodFacing"),
                  .007/ctx.scale, .029, 0)
    g = hood.surface(rows, np.arange(len(rows)), 1)
    cage = hood.subdivide()

    def folds(u, t, p):
        q = t/(len(rows)-1)
        d = (.0086*sin(4*u+q*5.1)+.0043*sin(7*u-q*6.2))*sin(P*q)
        d += .0065*ridge(q-.61-.108*sin(2*u+.43), .072)
        return d*smooth((1.-q)/.18), 1.+d*6.8

    g.sculpt(folds)
    hood.project(cage)
    rim = [g.at(a, len(rows)-1, .001)
           for a in np.linspace(0, T, 96, endpoint=False)]
    tube(hood, rim, .0042, col*.77, mat, 8, True)
    if fur:
        for i, a in enumerate(np.linspace(0, T, 52, endpoint=False)):
            p = g.at(a, len(rows)-1, .002)
            tangent = unit(g.at(a+.036, len(rows)-1)-
                           g.at(a-.036, len(rows)-1))
            normal = g.normal(a, len(rows)-1)
            size = .014+.003*sin(i*2.19)
            ellipsoid(hood, p+Z*.003, tangent*.013,
                      normal*size, Z*(size*.83),
                      C("fur")*(.85+.16*sin(i*2.48)), "fur", 10, 6)
    for s in (-1, 1):
        p = g.at(s*.84, len(rows)-1, .003)
        path = [p, p+V((s*.009, -.010, -.016)),
                p+V((s*.012, -.013, -.043)),
                p+V((s*.007, -.011, -.067))]
        tube(hood, path, .0016, C("black"), "cotton", 6)
        softbox(hood, path[-1], X*.0027, Y*.0027, Z*.005,
                C("charcoal"), "plastic")
    m.append(hood)
    low.append(cage)

def build_down_jacket(J, B, style=None):
    return build_outer(J, B, style, "down")

def build_ski_shell(J, B, style=None):
    return build_outer(J, B, style, "shell")

def build_wool_coat(J, B, style=None):
    return build_outer(J, B, style, "wool")

def build_parka(J, B, style=None):
    return build_outer(J, B, style, "parka")

def build_uniform_jacket(J, B):
    return build_outer(J, B, {}, "uniform")

# ============================================================================
# SHARED FOOT LAST AND SHOE CLEARANCE ENVELOPE
# ============================================================================

class FootFrame:
    def __init__(self, ctx, s):
        self.ctx, self.s = ctx, s
        self.ankle = ctx.j(s, "Foot")
        f = ctx.j(s, "ToeBase")-self.ankle
        f[2] = 0.
        self.forward = unit(f)
        self.side = unit(np.cross(Z, self.forward))*s
        self.size = ctx.B["foot"]
        key = ("Left" if s == 1 else "Right")+"ToeEnd"
        self.front = (np.dot(ctx.J[key]-self.ankle, self.forward)+.023
                      if key in ctx.J else mag(f)*1.61+.023)
        self.back = .068*self.size

    def pos(self, x, f, z):
        return (self.ankle*np.array((1., 1., 0.))+
                np.asarray(x)[..., None]*self.side+
                np.asarray(f)[..., None]*self.forward+
                np.asarray(z)[..., None]*Z)

    def section(self, u, z, front, rear, halfwidth, power=.8, lean=0.):
        q = spow(cos(u), power)
        f = .5*(front-rear)+.5*(front+rear)*q
        x = halfwidth*spow(sin(u), power)
        x *= 1.-.16*smooth((-f-.002)/.061)
        x *= 1.-.11*smooth((f-.164)/.073)
        x += .0032*np.maximum(q, 0.)**2
        return self.pos(x, f+lean, np.zeros_like(u)+z)

    def profile(self, shoe):
        a = self.ankle[2]
        f, b = self.front, self.back
        if shoe == "ski":
            w, top = .066*self.size, a+.249
            data = [
                (.032, f*.966, b*.97, w*.98),
                (.044, f*.965, b*.96, w*.98),
                (.061, f*.931, b*.94, w*.96),
                (.078, f*.787, b*.92, w*.94),
                (a+.003, f*.559, b*.88, w*.94),
                (a+.032, .092, .058, .061),
                (a+.064, .070, .055, .061),
                (a+.095, .061, .056, .063),
                (a+.122, .061, .059, .065),
                (a+.163, .064, .062, .068),
                (a+.202, .067, .065, .071),
                (top-.013, .069, .067, .072),
                (top, .068, .066, .071)]
        elif shoe == "low":
            w, top = .057*self.size, a+.021
            data = [
                (.027, f*.96, b*.95, w*.96),
                (.037, f*.96, b*.94, w*.96),
                (.048, f*.93, b*.93, w*.95),
                (.059, f*.85, b*.91, w*.92),
                (.070, f*.69, b*.88, w*.90),
                (.080, f*.52, b*.85, w*.89),
                (.090, .090, .053, .049),
                (top-.012, .064, .051, .048),
                (top, .057, .050, .048)]
        else:
            w, top = .061*self.size, a+.115
            data = [
                (.032, f*.960, b*.97, w*.97),
                (.043, f*.960, b*.96, w*.97),
                (.056, f*.937, b*.95, w*.95),
                (.069, f*.860, b*.93, w*.93),
                (.081, f*.707, b*.90, w*.91),
                (a+.002, f*.520, b*.87, w*.89),
                (a+.021, .091, .056, .053),
                (a+.044, .069, .054, .053),
                (a+.067, .056, .053, .054),
                (a+.087, .055, .054, .057),
                (top-.010, .057, .055, .059),
                (top, .056, .054, .058)]
        data = sorted(data, key=lambda r: r[0])
        return V(data), top, w

    def clear_trousers(self, points, shoe):
        p = V(points).copy()
        data, top, width = self.profile(shoe)
        z = p[..., 2]
        dz = np.maximum(z-top, 0.)
        active = z < top+.052
        if not np.any(active):
            return p
        fr = np.interp(z, data[:, 0], data[:, 1])
        re = np.interp(z, data[:, 0], data[:, 2])
        w = np.interp(z, data[:, 0], data[:, 3])
        lean = (.142*np.maximum(z-self.ankle[2]-.045, 0.)
                if shoe == "ski" else 0.)
        center = .5*(fr-re)+lean
        allowance = self.ctx.clearance+.0115
        if shoe == "ski":
            allowance += .003
        rx = w+allowance
        ry = .5*(fr+re)+allowance
        q = p-self.ankle
        xx = q@self.side
        yy = q@self.forward-center
        # A slightly squared envelope encloses the laces, shaft, pivot
        # and cuff even between angular samples.
        norm = (np.abs(xx/rx)**2.6+np.abs(yy/ry)**2.6)**(1./2.6)
        factor = np.maximum(1., 1./np.maximum(norm, 1.e-6))
        factor = 1.+(factor-1.)*smooth((.052-dz)/.052)
        factor = np.where(active, factor, 1.)
        p += ((factor-1.)*xx)[..., None]*self.side
        p += ((factor-1.)*yy)[..., None]*self.forward
        return p

# ============================================================================
# JOINED TROUSERS WITH SIX-EDGE CROTCH SADDLE
# ============================================================================

def build_trousers(J, B, kind="jeans"):
    ctx = Context(J, B)
    m = Mesh()
    if kind not in ("jeans", "cords", "ski", "uniform", "scrubs"):
        raise ValueError("Unknown trouser pattern "+kind)
    mat = {"jeans": "denim", "cords": "cord", "ski": "shell",
           "uniform": "cotton", "scrubs": "cotton"}[kind]
    col = C(B.get("trouser_color", {
        "jeans": "denim", "cords": "brown", "ski": "black",
        "uniform": "navy2", "scrubs": "teal"}[kind]))
    shoe = B.get("shoe_kind", "ski" if kind == "ski" else "winter")
    n = 20
    u = np.arange(n)*T/n
    h, crotch = ctx.hip, ctx.hip-.133
    waist = h+.068
    arc = [i % n for i in range(-2, 13)]
    medial = list(range(12, 19))
    saddle = []
    for j in range(7):
        q = j/6.
        y = mix(.105, -.092, q)
        z = crotch+.046*(2*q-1)**2+.007*sin(P*q)
        saddle.append(m.point((0., y, z), .85))
    tops = {}
    legs = []
    for s in (1, -1):
        leg = Limb(ctx, s, False)
        foot = FootFrame(ctx, s)
        k, L = leg.l0, leg.L
        start = max(.035, leg.a[2]-crotch)
        cuff_z = (foot.ankle[2]+.147 if shoe == "ski" else
                  foot.ankle[2]-.001 if shoe == "low" else
                  foot.ankle[2]+.039)
        end = L-(cuff_z-foot.ankle[2])/max(.70, -leg.d1[2])

        top = [None]*n
        for j, i in enumerate(medial):
            top[i] = saddle[j]
        for j, idx in enumerate(arc):
            if top[idx] is not None:
                continue
            q = j/14.
            x = s*(.180*ctx.B["hips"]+.010)*sin(P*q)
            y = .008-.113*cos(P*q)
            z = crotch+.042+.011*cos(T*q)
            top[idx] = m.point((x, y, z))
        tops[s] = top

        # 25 main leg rings, including seven through the knee.
        lower_span = end-(k+.071)
        ts = np.r_[np.linspace(start+.022, k-.091, 7),
                   [k-.069, k-.046, k-.022, k, k+.022, k+.046, k+.069],
                   k+.071+lower_span*np.array(
                       [.08, .20, .32, .44, .56, .67, .76, .84, .91, .96, 1.])]
        ts = np.unique(np.round(ts, 7))
        ts = ts[(ts > start) & (ts <= end+.000001)]
        rows = []
        prev = top
        chart = "leg"+str(s)
        for t in ts:
            rx = interp(t, [
                (start, .087), (start+.073, .083),
                (k-.104, .066), (k-.040, .058), (k, .057),
                (k+.077, .061), (k+.145, .063),
                (L-.105, .049), (L, .047)])*ctx.limb
            rx += {"jeans": .012, "cords": .015, "ski": .027,
                   "uniform": .017, "scrubs": .016}[kind]
            if kind == "ski":
                rx += .013*smooth((t-k-.035)/.160)
            else:
                rx += .010*smooth((t-L+.195)/.116)
            ry = rx*(1.065 if t < k else 1.025)
            pts = leg.section(t, u, rx, ry, .005*bell(t-k-.135, .10),
                              .94 if kind == "ski" else 1.)
            x = s*pts[:, 0]
            pts[:, 0] = s*np.maximum(x, .0025+.002*smooth((t-start)/.18))
            pts = foot.clear_trousers(pts, shoe)
            row = m.ring(pts)
            m.bridge(prev, row, tag(mat, col, chart), cut=15)
            rows.append(row)
            prev = row
        g = m.surface(rows, ts, -s)
        center, d, r, y = leg.frame(end)
        center = V([m.v[i] for i in rows[-1]]).mean(0)
        facing = folded_return(m, rows[-1], center, -d,
                               tag(mat, col*.75, chart+"Facing"),
                               .0062/ctx.scale, .028, 15)
        legs.append((s, leg, foot, g, ts[0], end, facing))

    seat_base = ([tops[1][i] for i in arc][:-1]+
                 [tops[-1][i] for i in arc[::-1]][:-1])
    nseat = len(seat_base)
    a = np.arange(nseat)*T/nseat
    levels = V([crotch+.062, crotch+.081, crotch+.103,
                h-.009, h+.012, waist-.031, waist-.015,
                waist-.006, waist])
    levels = np.sort(levels)
    seat_rows = []
    prev = seat_base
    for z in levels:
        w = interp(z, [(crotch, .188*ctx.B["hips"]),
                       (h-.037, .189*ctx.B["hips"]),
                       (waist, .164*ctx.B["waist"])])
        d = interp(z, [(crotch, .117), (h-.050, .130), (waist, .117)])
        if kind == "ski":
            w += .005
            d += .005
        p = np.stack((w*sin(a),
                      .010-d*cos(a)-ctx.B["belly"]*.45*
                      np.maximum(cos(a), 0.)**2,
                      np.zeros(nseat)+z), axis=1)
        row = m.ring(p)
        m.bridge(prev, row, tag(mat, col, "seat"), cut=[0, nseat//2])
        seat_rows.append(row)
        prev = row
    seat = m.surface(seat_rows, levels, 1)
    folded_return(m, seat_rows[-1], V((0, .009, waist)), -Z,
                  tag(mat, col*.71, "waistFacing"),
                  .0062/ctx.scale, .028, [0, nseat//2])

    low = m.subdivide()
    for s, leg, foot, g, start, end, facing in legs:
        k, L = leg.l0, leg.L

        def leg_fold(u, t, p, s=s, k=k, L=L, start=start, end=end):
            a = wrap(u-P-.19*s)
            d = .89*compression(a, t, k+.003, 2311+19*s, .93, 7)
            d += .42*compression(wrap(u+.20*s), t, k+.017,
                                 983+31*s, .85, 5)
            d += .72*compression(wrap(u-.30*s), t, end-.082,
                                 572+23*s, .76, 6)
            d += .0068*bell(wrap(u-.11*s), 1.02)*ridge(
                t-k-.041-.031*sin(u+.68*s), .018)
            d -= .0049*bell(wrap(u+.25*s), 1.20)*ridge(
                t-k+.064+.025*sin(u-.57*s), .017)
            # Diagonal front whiskers, with different left and right slopes.
            a = wrap(u+.71)
            for j in range(4):
                line = start+.022+j*.031+.055*sin(a+.16*j+.13*s)
                d += (.0071-j*.00072)*bell(a, .87)*ridge(
                    t-line, .011+j*.0016)
            d += .0035*sin(3*u+4.4*t+.72*s)*bell(t-k+.155, .16)
            if kind in ("jeans", "cords", "uniform"):
                d += .0053*bell(t-end+.068, .070)*sin(
                    5*u+24*t+.88*s)
            if kind == "ski":
                d += (.0061*sin(4*u+3.3*t+.63*s)+
                      .0037*sin(7*u-4.1*t))*smooth((t-start)/.10)
                d += .0067*bell(wrap(u), 1.28)*ridge(
                    t-k+.085+.035*sin(1.5*u), .016)
            if kind == "scrubs":
                d *= .73
            d *= smooth((t-start)/.023)*smooth((end-t)/.013)
            tint = 1.+np.clip(d*8.7, -.19, .085)
            if kind == "jeans":
                tint += .19*bell(wrap(u), .86)*bell(t-k, .113)
                tint += .16*bell(wrap(u), .80)*bell(t-k+.205, .154)
                tint += .082*bell(t-end+.013, .012)
                tint -= .118*bell(wrap(u-P/2), .089)
                tint -= .085*bell(wrap(u+P/2), .080)
            return d, tint

        g.sculpt(leg_fold)
        # Final clearance pass is AFTER the fold field and subdivision.
        ids = g.rows[g.rows >= 0]
        points = foot.clear_trousers(V(m.v)[ids], shoe)
        for i, p in zip(ids, points):
            m.v[i] = p
        g.cache = None

    def seat_field(u, z, p):
        d = .0044*sin(6*u+12*z)*bell(z-h+.055, .069)
        d += .0039*bell(wrap(u-P), .95)*ridge(
            z-h+.037+.030*sin(2*u), .016)
        return d*smooth((waist-z)/.021), 1.+d*7.1

    seat.sculpt(seat_field)
    m.project(low)
    band(m, seat, waist-.020, .036, col*.87, mat, .0025)
    ochre = C("stitch")
    for s, leg, foot, g, start, end, facing in legs:
        seam(m, g, P/2, start+.007, P/2, end-.008,
             col*.57, .00145, False, 74)
        seam(m, g, -P/2, start+.009, -P/2, end-.010,
             col*.62, .0010, False, 66)
        band(m, g, end-.015, .019, col*.88, mat, .0019)
        if kind == "jeans":
            for offset in (-.031, .035):
                path = [g.at(P/2+offset, t, .00137)
                        for t in np.linspace(start+.008, end-.008, 94)]
                stitches(m, path, ochre, .00325, .00032)
            stitches(m, [g.at(u, end-.021, .0021)
                         for u in np.linspace(0, T, 81)], ochre)
        if kind == "ski":
            zipper(m, g, 1.43, leg.l0+.082, 1.46, end-.032,
                   C("charcoal")*.75, True, False, .003)
            for dt in (-.071, .068):
                seam(m, g, -.97, leg.l0+dt-.013,
                     .97, leg.l0+dt+.014, C("charcoal"),
                     .00155, True, 28)
            panel(m, g, -2.19, -.91, max(start, end-.169), end-.019,
                  C("charcoal")*.56, "rubber", .0025, .0012,
                  nu=10, nt=12)
            band(m, g, end-.038, .039,
                 C("charcoal")*.64, "shell", .003)
            t0, t1 = start+.041, min(leg.l0-.070, start+.186)
            panel(m, g, .49, 1.52, t0, t1,
                  col*1.14, mat, .0031, .0027, nu=10, nt=10)
            zipper(m, g, .56, t0+.017, 1.43, t0+.026,
                   C("charcoal"), True, False, .004)
        if kind == "uniform":
            t0 = start+.064
            t1 = min(leg.l0-.035, t0+.178)
            panel(m, g, .59, 1.97, t0, t1, col*.93, mat,
                  .0035, .0040, nu=12, nt=12)
            panel(m, g, .57, 1.99, t0-.006, t0+.036,
                  col, mat, .0049, .0018, nu=12, nt=4)
            seam(m, g, 1.28, t0+.030, 1.28, t1-.011,
                 col*.63, .0011)

    if kind in ("jeans", "cords", "uniform"):
        for s in (-1, 1):
            seam(m, seat, s*.23, waist-.030, s*1.15, h-.050,
                 col*.69, .00115, True, 32,
                 stitch_color=ochre if kind == "jeans" else col*1.18)
            a, b = sorted((P+s*.18, P+s*.97))
            panel(m, seat, a, b, h-.058, waist-.044,
                  col*.97, mat, .0024, .0015, nu=10, nt=8)
        for a in np.linspace(.22, T-.22, 8):
            panel(m, seat, a-.043, a+.043, waist-.048, waist-.003,
                  col*1.04, mat, .0037, .00055, nu=3, nt=5, sewn=False)
        seam(m, seat, -.092, waist-.032, -.090, h-.047,
             col*.72, .0011, True, 26,
             stitch_color=ochre if kind == "jeans" else col*1.20)
        seam(m, seat, -.090, h-.047, .050, h-.060,
             col*.72, .0011, True, 15,
             stitch_color=ochre if kind == "jeans" else col*1.20)
        button(m, seat.at(.021, waist-.019, .0033),
               seat.normal(.021, waist-.019), .0062, C("brass"), "metal")

    return finish(m, low, ctx, {
        "jeans": "Jeans", "cords": "CordTrousers",
        "ski": "SkiTrousers", "uniform": "UniformTrousers",
        "scrubs": "ScrubTrousers"}[kind])

# ============================================================================
# BOOTS: CONTINUOUS OUTSOLE, TREAD FIELD, FITTED LACES AND BUCKLES
# ============================================================================

def sole_grid(m, ring, tg):
    # An 18-edge perimeter becomes a 4 x 5 quad underside.
    # The four perimeter corners are chosen away from the toe and heel poles.
    assert len(ring) == 18
    r = ring[-2:]+ring[:-2]
    nx, ny = 4, 5
    grid = np.full((ny+1, nx+1), -1, dtype=int)
    grid[0, :] = r[:5]
    grid[1:, -1] = r[5:10]
    grid[-1, :-1] = r[10:14][::-1]
    grid[1:-1, 0] = r[14:18][::-1]
    for j in range(1, ny):
        for i in range(1, nx):
            x, y = i/nx, j/ny
            l, q = m.v[grid[j, 0]], m.v[grid[j, -1]]
            a, b = m.v[grid[0, i]], m.v[grid[-1, i]]
            c00, c10 = m.v[grid[0, 0]], m.v[grid[0, -1]]
            c01, c11 = m.v[grid[-1, 0]], m.v[grid[-1, -1]]
            blend = mix(mix(c00, c10, x), mix(c01, c11, x), y)
            p = mix(l, q, x)+mix(a, b, y)-blend
            grid[j, i] = m.point(p)
    for j in range(ny):
        for i in range(nx):
            m.face((grid[j, i], grid[j, i+1],
                    grid[j+1, i+1], grid[j+1, i]), tg)
    m.seam_ring(ring)

def build_boots(J, B, ski=False, style=None):
    ctx = Context(J, B)
    st = style_dict(style)
    shoe = "ski" if ski else (
        "low" if st.get("low", False) or B.get("shoe_kind") == "low"
        else "winter")
    m = Mesh()
    col = C(st.get("color", "charcoal" if ski else
                   "white" if shoe == "low" else "leather"))
    accent = C(st.get("accent", "red" if ski else
                      "offwhite" if shoe == "low" else "charcoal"))
    sole = C("rubber") if shoe != "low" else C("offwhite")*.79
    mat = "plastic" if ski else "leather"
    data = []
    for s in (1, -1):
        foot = FootFrame(ctx, s)
        profile, top, width = foot.profile(shoe)
        n = 18
        u = np.arange(n)*T/n
        a = foot.ankle[2]
        chart = "shoe"+str(s)
        base_z = profile[0, 0]
        rows = []
        for z, scale in ((.002, .953), (.006, .995),
                         (base_z-.006, 1.015), (base_z, .974)):
            p = foot.section(u, z, foot.front*scale,
                             foot.back*scale, width*scale, .68)
            if z > .010:
                p[:, 2] += .005*np.maximum(cos(u), 0.)**4
            r = m.ring(p)
            if rows:
                m.bridge(rows[-1], r, tag("rubber", sole, chart+"Welt"),
                         cut=9)
            rows.append(r)
        sole_grid(m, rows[0], tag("rubber", sole, chart+"Sole"))
        m.seam_ring(rows[-1])
        prev = rows[-1]
        upper = []
        ts = []
        # The bottom profile is already represented by the top welt loop.
        for z, fr, re, w in profile[1:]:
            if ts and z <= ts[-1]:
                z = ts[-1]+.0005
            ts.append(z)
            lean = max(0., z-a-.045)*.142 if ski else 0.
            power = .75+.20*smooth((z-.048)/.100)
            p = foot.section(u, z, fr, re, w, power, lean)
            r = m.ring(p)
            color = col
            if ski and z > a+.106:
                color = accent*.86
            if not ski and z > top-.024:
                color = accent
            m.bridge(prev, r, tag(mat, color, chart+"Upper"),
                     cut=[0, 9])
            upper.append(r)
            prev = r
        g = m.surface(upper, ts, s)
        ctr = V([m.v[i] for i in prev]).mean(0)
        folded_return(m, prev, ctr, -Z,
                      tag("fleece", C("lining"), chart+"Lining"),
                      .0064/ctx.scale, .027, 9)
        data.append((s, foot, g, top, a))

    low = m.subdivide()

    # Continuous tread: deform only the underside of the closed outsole.
    # No separate lug primitives, no detached blocks and no negative Z.
    verts = V(m.v)
    for s, foot, g, top, a in data:
        mask = (s*verts[:, 0] > 0.) & (verts[:, 2] < .009)
        ids = np.where(mask)[0]
        p = verts[ids].copy()
        local = p-foot.ankle
        x = local@foot.side
        f = local@foot.forward
        chevron = f+.36*np.abs(x)+.003*sin(x*61.)
        longitudinal = smooth((np.abs(sin(chevron*P/.026))-.19)/.29)
        cross = smooth((np.abs(sin(x*P/.022))-.12)/.25)
        tread = longitudinal*cross
        bottom = .004*(1.-tread)
        blend = smooth((.0085-p[:, 2])/.0048)
        p[:, 2] = np.maximum(0., mix(p[:, 2], bottom, blend))
        if len(p):
            p[np.argmin(p[:, 2]), 2] = 0.
        verts[ids] = p
    m.v = list(verts)

    for s, foot, g, top, a in data:
        g.cache = None
        if not ski:
            def crease(u, z, p, s=s, a=a):
                d = .0023*bell(wrap(u), 1.24)*ridge(
                    z-.079-.006*sin(3*u+.39*s), .0050)
                d -= .0019*bell(wrap(u-P), 1.08)*ridge(
                    z-a-.026-.010*sin(2*u), .0065)
                return d, 1.+d*18.
            g.sculpt(crease)
    m.project(low)

    for s, foot, g, top, ankle in data:
        welt_z = g.t[0]+.001
        tube(m, [g.at(v, welt_z, .00065)
                 for v in np.linspace(0, T, 72, endpoint=False)],
             .0016, sole*1.25, "rubber", 8, True)

        if ski:
            # Overlapping upper cuff is a fitted component on the shell.
            cuff_bottom = ankle+.104
            panel(m, g, -.99, 4.99, cuff_bottom, top-.008,
                  accent*.89, "plastic", .0022, .0008,
                  nu=32, nt=12, sewn=False)
            band(m, g, cuff_bottom+.008, .014,
                 col*.70, "plastic", .0028)
            band(m, g, top-.030, .037, C("black"), "rubber", .0034)
            panel(m, g, -.46, .46, .068, top-.014,
                  col*.84, "plastic", .0022, .0010,
                  nu=10, nt=18, sewn=False)
            for i, z in enumerate((.075, ankle+.031,
                                   ankle+.126, top-.072)):
                band(m, g, z, .017, C("black")*1.65, "plastic",
                     .0025, -.91, 1.14, 28)
                for j in range(6):
                    u1 = -.71+j*.083
                    tube(m, [g.at(u1, z-.0054, .0031),
                             g.at(u1, z+.0054, .0031)],
                         .00078, C("metal")*.76, "metal", 6)
                # The lever is subdivided along the shell curvature.
                panel(m, g, .53, 1.09, z-.0085, z+.0085,
                      C("metal")*.79, "metal", .0033, .0006,
                      nu=8, nt=3, sewn=False)
                panel(m, g, .68, 1.03, z-.0050, z+.0050,
                      accent, "plastic", .0043, .0003,
                      nu=6, nt=3, sewn=False)
                button(m, g.at(.57, z, .0025), g.normal(.57, z),
                       .0035, C("metal"), "metal")
            for side in (-1, 1):
                angle = side*P/2
                z = ankle+.084
                normal = g.normal(angle, z)
                button(m, g.at(angle, z, .0012), normal, .0128,
                       C("black"), "plastic")
                button(m, g.at(angle, z, .0027), normal, .0071,
                       C("metal")*.83, "metal")
        else:
            low_shoe = shoe == "low"
            pad = .015 if low_shoe else .025
            band(m, g, top-.55*pad, pad, accent*.92, "fleece", .0038)
            z0 = max(g.t[0]+.009, .057 if low_shoe else .066)
            panel(m, g, -.52, .52, z0, top-.007,
                  col*.88, "leather", .0024, .0015, nu=12, nt=15)
            for side in (-1, 1):
                aa, bb = sorted((side*.38, side*.76))
                panel(m, g, aa, bb, z0+.003, top-.014,
                      col*.97, "leather", .0030, .0009, nu=5, nt=12)
                seam(m, g, side*1.68, g.t[0]+.006,
                     side*1.89, top-.019, col*.70, .0009, True, 28)
            lace_z = np.linspace(z0+.009, top-.021,
                                 4 if low_shoe else 7)
            eyes = {}
            lace_col = C(st.get("laces", "offwhite" if low_shoe else
                                "ochre"))*(.92 if low_shoe else .55)
            for i, z in enumerate(lace_z):
                for side in (-1, 1):
                    angle = side*(.48+.040*sin(i*.85))
                    p = g.at(angle, z, .0037)
                    normal = g.normal(angle, z)
                    a = unit(np.cross(Z, normal))
                    b = unit(np.cross(normal, a))
                    circle = [p+.00265*(a*cos(q)+b*sin(q))
                              for q in np.linspace(0, T, 12, endpoint=False)]
                    tube(m, circle, .00076, C("brass")*.76,
                         "metal", 6, True)
                    eyes[(i, side)] = p+normal*.00065
            for i in range(len(lace_z)-1):
                for side in (-1, 1):
                    path = [eyes[(i, side)]]
                    for q in np.linspace(.12, .88, 8):
                        angle = mix(side*.48, -side*.48, q)
                        path.append(g.at(angle, mix(lace_z[i], lace_z[i+1], q),
                                         .0041+.00055*sin(P*q)+
                                         .00020*side))
                    path.append(eyes[(i+1, -side)])
                    tube(m, path, .00125, lace_col, "cotton", 6)
            if low_shoe:
                knot = g.at(0., lace_z[-1], .0046)
                for side in (-1, 1):
                    tube(m, [knot, knot+foot.side*side*.014+Z*.005,
                             knot+foot.side*side*.022-Z*.002,
                             knot+foot.side*side*.012-Z*.006, knot],
                         .00125, lace_col, "cotton", 6)

    return finish(m, low, ctx, "SkiBoots" if ski else
                  "LowShoes" if shoe == "low" else "WinterBoots")

def build_winter_boots(J, B, style=None):
    return build_boots(J, B, False, style)

def build_ski_boots(J, B, style=None):
    return build_boots(J, B, True, style)

def build_low_shoes(J, B, style=None):
    st = style_dict(style)
    st["low"] = True
    return build_boots(J, B, False, st)

# ============================================================================
# CONNECTED HAND AND THUMB CAGES
# ============================================================================

def build_one_hand(J, B, s, kind="bare", style=None, bare_arm=False):
    ctx = Context(J, B)
    st = style_dict(style)
    m = Mesh()
    arm = Limb(ctx, s, True)
    wrist, D, R, F = arm.frame(arm.L)
    hs = ctx.B["hand"]
    glove = kind == "glove"
    mitten = kind == "mitten"
    grip = glove and bool(st.get("grip", B.get("grip", False)))
    fac = hs*(1.13 if glove else 1.19 if mitten else 1.)
    col = C(st.get("color", ctx.B["skin"] if kind == "bare" else
                   "charcoal" if glove else "offwhite"))
    palm = C("black")*1.62 if glove else col
    mat = "skin" if kind == "bare" else "leather" if glove else "knit"

    def pos(t, x, y):
        return wrist+D*t*hs+F*x*fac+R*y*fac

    def rail(width, thick, t, cup=0., distal=False):
        result = []
        for j in range(9):
            a = j/4.-1.
            y = thick*(1.-.22*a*a)+cup*(1.-a*a)
            result.append((t, a*width, y))
        result.append((t, width*1.027, 0.))
        for j in range(8, -1, -1):
            a = j/4.-1.
            # Hollow palm and elevated thenar/hypothenar pads.
            y = -thick*(1.-.23*a*a)+cup*(1.-a*a)
            y -= .0028*bell(abs(a)-.67, .28)
            result.append((t, a*width, y))
        result.append((t, -width*1.027, 0.))
        if distal:
            for i, (t0, x, y) in enumerate(result):
                a = x/width
                result[i] = (t0-.007*a*a-.003*a, x, y)
        return result

    # Seven palm rings. The wrist continuation is hidden inside the sleeve.
    levels = [
        (-.019, .0284, .0202, .0005),
        (0., .0297, .0208, .0008),
        (.018, .0324, .0200, .0012),
        (.037, .0368, .0187, .0026),
        (.055, .0404, .0172, .0037),
        (.076, .0420, .0150, .0027),
        (.094, .0410, .0131, .0016)]
    if mitten:
        levels = levels[:-1]+[
            (.095, .0420, .0150, .0017),
            (.119, .0420, .0150, .0014),
            (.143, .0395, .0140, .0012),
            (.161, .0320, .0120, .0006),
            (.173, .0180, .0080, .0002)]
    thumb_a, thumb_b = 2, 4
    rows = []
    for i, (t, w, h, cup) in enumerate(levels):
        points = []
        for tt, x, y in rail(w, h, t, cup,
                             i == len(levels)-1 and not mitten):
            if mitten and tt > .09:
                y -= .016*((tt-.09)/.085)**2
            points.append(pos(tt, x, y))
        row = m.ring(points)
        if rows:
            def skip(j):
                return thumb_a <= i-1 < thumb_b and j in (18, 19)
            def palm_tag(j):
                return tag(mat, palm if 10 <= j < 18 else col,
                           "palm" if 10 <= j < 19 else "dorsum")
            m.bridge(rows[-1], row, palm_tag, skip, cut=[9, 19])
        rows.append(row)

    r0, r1, r2 = rows[thumb_a:thumb_b+1]
    thumb_open = [r0[18], r0[19], r0[0], r1[0],
                  r2[0], r2[19], r2[18], r1[18]]
    m.seam_ring(thumb_open)
    digits = []

    def digit(opening, base, total, width, thick, j, thumb=False):
        if thumb:
            direction = unit(D*.86-F*.47-R*.19)
            side = unit(F-direction*np.dot(F, direction))
        else:
            direction = unit(D+F*((j-1.5)*.066)-R*(.018+.027*j))
            side = unit(F-direction*np.dot(F, direction))
        dorsal = unit(np.cross(direction, side))
        if np.dot(dorsal, R) < 0:
            dorsal = -dorsal
        original = V([m.v[i] for i in opening])
        ctr = original.mean(0)
        a0 = np.arctan2((original-ctr)@dorsal, (original-ctr)@side)
        orient = 1 if np.sum(wrap(np.roll(a0, -1)-a0)) >= 0 else -1
        angles = a0[0]+orient*np.arange(8)*T/8
        # More rings near the tips, with an explicit rounded pole.
        stations = ([.115, .325, .505, .685, .842, .957] if glove else
                    [.105, .270, .416, .555, .715, .855, .958])
        if mitten:
            stations = [.12, .29, .45, .61, .75, .86, .94, .982]
        if bare_arm:
            stations = [.15, .37, .58, .78, .94]
        prev = opening
        ring_list, frames = [], []
        for k, q in enumerate(stations):
            if grip and not thumb:
                # 32 mm pole, with glove compression: finger centreline
                # is one padded finger radius outside the handle.
                radius = .016/ctx.scale+width*.93
                theta = total*q/radius
                c = (base+D*radius*sin(theta)-
                     R*radius*(1.-cos(theta))+F*(j-1.5)*.00065*q)
                tangent = unit(D*cos(theta)-R*sin(theta))
                ax = unit(F-tangent*np.dot(F, tangent))
                ay = unit(np.cross(tangent, ax))
                if np.dot(ay, R*cos(theta)+D*sin(theta)) < 0:
                    ay = -ay
            else:
                if thumb:
                    bend = (.024 if grip else .011)*q*q*fac
                    c = base+direction*total*q-R*bend
                    c += F*(.020 if grip else .006)*q*q*fac
                    tangent = unit(direction-R*(.57 if grip else .24)*q+
                                   F*(.38 if grip else .11)*q)
                else:
                    curl = (.140, .245, .355, .465)[j]
                    c = (base+direction*total*q-
                         R*total*curl*q*q*.58)
                    tangent = unit(direction-R*curl*q)
                ax = unit(side-tangent*np.dot(side, tangent))
                ay = unit(np.cross(tangent, ax))
                if np.dot(ay, dorsal) < 0:
                    ay = -ay
            shape = interp(q, [
                (.0, .94), (.15, 1.), (.28, .93), (.42, 1.035),
                (.56, .91), (.70, .96), (.78, .91),
                (.86, .89), (.94, .71), (.98, .43)])
            points = c+shape*(width*cos(angles)[:, None]*ax+
                              thick*sin(angles)[:, None]*ay)
            r = m.ring(points)
            chart = "thumb" if thumb else "finger"+str(j)
            def finger_tag(i):
                color = palm if glove and sin(angles[i]) < -.24 else col
                return tag(mat, color, chart)
            m.bridge(prev, r, finger_tag, cut=6)
            prev = r
            ring_list.append(r)
            frames.append((c, tangent, ax, ay, width, thick, shape))
        c, tangent, ax, ay, w, d, shape = frames[-1]
        pole = c+tangent*total*(1.-stations[-1]+.020)
        m.cap(prev, tag(mat, col, chart+"Tip"), pole)
        digits.append((ring_list, V(stations), frames, thumb, angles))

    if not mitten:
        last = rows[-1]
        web = {}
        for j in range(5):
            if j == 0:
                web[j] = last[19]
            elif j == 4:
                web[j] = last[9]
            else:
                p = .5*(m.v[last[j*2]]+m.v[last[18-j*2]])-D*.0047
                web[j] = m.point(p)
        lengths = (.074, .083, .077, .0615)
        widths = (.00925, .00955, .00885, .00755)
        for j in range(4):
            k, l = 2*j, 18-2*j
            opening = [last[k], last[k+1], last[k+2],
                       web[j+1], last[l-2], last[l-1], last[l], web[j]]
            m.seam_ring(opening)
            center = V([m.v[i] for i in opening]).mean(0)
            digit(opening, center, lengths[j]*hs,
                  widths[j]*fac, widths[j]*.95*fac, j)
    else:
        p = V([m.v[i] for i in rows[-1]]).mean(0)
        m.cap(rows[-1], tag(mat, col, "mittenTip"), p+D*.008*hs)

    thumb_center = V([m.v[i] for i in thumb_open]).mean(0)
    digit(thumb_open, thumb_center, .0615*hs, .0117*fac,
          .0109*fac, 4, True)

    if bare_arm:
        prev = rows[0]
        start = arm.l0-.111
        for t in np.linspace(arm.L-.044, start, 6):
            w = interp(t, [(start, .052), (arm.l0, .039),
                            (arm.l0+.082, .045), (arm.L-.09, .035),
                            (arm.L, .030)])
            h = interp(t, [(start, .051), (arm.l0, .039),
                            (arm.l0+.082, .043), (arm.L-.09, .032),
                            (arm.L, .023)])
            c, d, r, y = arm.frame(t)
            points = [c+y*x*ctx.limb+r*z*ctx.limb
                      for _, x, z in rail(w, h, 0.)]
            row = m.ring(points)
            m.bridge(prev, row, tag("skin", col, "forearm"), cut=19)
            prev = row
        m.cap(prev, tag("skin", col, "armEnd"))
    elif glove or mitten:
        first = rows[0]
        p = V([m.v[i] for i in first])
        c = p.mean(0)
        prev = first
        for t, scale in ((-.011, 1.17), (-.031, 1.23)):
            r = m.ring(c+D*t+(p-c)*scale)
            m.bridge(prev, r, tag("knit" if mitten else "shell",
                                   col*.84, "handCuff"), cut=19)
            prev = r
        m.cap(prev, tag(mat, palm, "handCuffEnd"))
    else:
        m.cap(rows[0], tag("skin", col, "wristEnd"))

    # Keep a parametric copy of the digit surfaces through subdivision.
    finger_surfaces = []
    for ring_list, stations, frames, thumb, angles in digits:
        v0 = V([m.v[k] for k in ring_list[0]])
        normal = np.cross(v0[1]-v0[0],
                          m.v[ring_list[1][0]]-m.v[ring_list[0][0]])
        sign = 1 if np.dot(normal, v0[0]-v0.mean(0)) > 0 else -1
        g = m.surface(ring_list, stations, sign)
        finger_surfaces.append((g, frames, thumb, angles))
    low = m.subdivide()
    m.project(low)

    for g, frames, thumb, angles in finger_surfaces:
        if kind == "bare":
            # Find the actual dorsal angular coordinate of the refined digit.
            c, tangent, ax, ay, w, d, shape = frames[-2]
            candidates = np.arange(64)*T/64
            dor = max(candidates, key=lambda a: np.dot(g.at(a, .84)-c, ay))
            nail_col = C(B.get("nail_color", "nail"))
            def nail_shape(x, y, a, t):
                a = dor+(2*x-1)*(.64+.075*sin(P*y))
                t = .765+.165*y-.018*(2*x-1)**2
                return a, t
            panel(m, g, dor-.64, dor+.64, .76, .93,
                  nail_col, "nail", .00039, .00016, nu=7, nt=7,
                  sewn=False, shape=nail_shape)
            for q in (.40, .445, .695, .728):
                path = [g.at(dor+a, q+.010*cos(a*2.2), .00007)
                        for a in np.linspace(-.91, .91, 12)]
                tube(m, path, .00022, col*.82, "skin", 4)
        if glove:
            for q in (.41, .70):
                path = [g.at(a, q, .00040)
                        for a in np.linspace(0, T, 25)]
                tube(m, path, .00069, col*.64, "thread", 6)
            path = [g.at(P, q, .00038)
                    for q in np.linspace(g.t[0], g.t[-1], 20)]
            tube(m, path, .00068, col*.57, "thread", 6)

    if kind == "bare":
        for j in range(4):
            x = (j-1.5)*.019
            path = []
            for q in np.linspace(0, 1, 14):
                t = mix(.008, .080, q)
                xx = x*(.48+.52*q)
                w = interp(t, [(.008, .031), (.050, .040), (.080, .042)])
                y = interp(t, [(.008, .021), (.050, .020),
                               (.080, .016)])*(1.-.22*(xx/w)**2)
                path.append(pos(t, xx, y-.00055))
            radii = .00050+.00048*sin(np.linspace(0, P, len(path)))
            tube(m, path, radii, col*1.025, "skin", 6)
        for j in range(3):
            path = []
            for q in np.linspace(0, 1, 14):
                t = .034+j*.014+.006*sin(P*q+.8*j)
                xx = mix(-.024, .026, q)
                y = -.0168+.0010*j-.0017*bell(abs(xx)-.024, .008)
                path.append(pos(t, xx, y))
            tube(m, path, .00022, col*.80, "skin", 4)

    if glove:
        q = pos(-.028, 0, .025)
        softbox(m, q, F*.019, D*.010, R*.002,
                C("black"), "rubber")
        for side in (-1, 1):
            path = [pos(t, side*w, .003)
                    for t, w in ((-.022, .030), (.006, .030),
                                 (.035, .036), (.068, .041), (.084, .041))]
            tube(m, path, .00087, col*.63, "thread", 6)

    if mitten:
        for j in range(14):
            a = j*T/14
            path = [pos(t, .0335*sin(a), .024*cos(a))
                    for t in np.linspace(-.048, -.022, 6)]
            tube(m, path, .00075, col*.84, "knit", 6)

    name = ("Left" if s == 1 else "Right")+{
        "bare": "Hand", "glove": "Glove", "mitten": "Mitten"}[kind]
    return finish(m, low, ctx, name)

def side_number(side):
    if side in (1, "Left", "left", "L"):
        return 1
    if side in (-1, "Right", "right", "R"):
        return -1
    raise ValueError("Invalid hand side")

def build_hand(J, B, side=None, style=None):
    if side is None:
        return [build_one_hand(J, B, s, "bare", style,
                               B.get("bare_arm", False)) for s in (1, -1)]
    return build_one_hand(J, B, side_number(side), "bare", style,
                          B.get("bare_arm", False))

def build_glove(J, B, side=None, style=None, grip=False):
    st = style_dict(style)
    if grip:
        st["grip"] = True
    if side is None:
        return [build_one_hand(J, B, s, "glove", st) for s in (1, -1)]
    return build_one_hand(J, B, side_number(side), "glove", st)

def build_mitten(J, B, side=None, style=None):
    if side is None:
        return [build_one_hand(J, B, s, "mitten", style) for s in (1, -1)]
    return build_one_hand(J, B, side_number(side), "mitten", style)

def build_scrubs(J, B):
    b = dict(B)
    b["bare_arm"] = True
    b["trouser_color"] = B.get("scrub_trouser_color", "teal")
    b["shoe_kind"] = B.get("shoe_kind", "low")
    return {
        "tunic": build_outer(J, b, {"color": B.get("scrub_color", "teal")},
                             "scrubs"),
        "trousers": build_trousers(J, b, "scrubs"),
        "arms_and_hands": build_hand(J, b),
    }

# ============================================================================
# VALIDATION AND DEMONSTRATION
# ============================================================================

def character_collection(name):
    c = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(c)
    return c

def character(prefix, title, x, **measures):
    b = dict(DEFAULT_B)
    b.update(measures)
    b["prefix"] = prefix+"_"
    b["offset"] = (x, 0., 0.)
    b["collection"] = character_collection(prefix+" | "+title)
    return b

def budget_report():
    print("\nLOW-MESH BUDGET REPORT", flush=True)
    total = 0
    for ob in bpy.data.objects:
        if ob.type != 'MESH' or ob.get("representation") != "low":
            continue
        count = int(ob.get("triangles", 0))
        total += count
        name = ob.name
        limit = None
        if any(k in name for k in ("Jacket", "Shell", "Coat", "Parka",
                                    "Tunic")):
            limit = 4500
        elif any(k in name for k in ("Jeans", "Trousers")):
            limit = 3000
        elif "Boots" in name or "Shoes" in name:
            limit = 1600
        elif any(k in name for k in ("Hand", "Glove", "Mitten")):
            limit = 900
        nonquads = sum(len(f.vertices) != 4 for f in ob.data.polygons)
        print("%-40s %5d tris  %s  nonquads:%d  UV:%s" %
              (name, count,
               "OVER" if limit is not None and count > limit else "OK",
               nonquads, "UVMap" in ob.data.uv_layers), flush=True)
    print("Total visible-character low triangles:", total, flush=True)

def demo():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    MATERIALS.clear()
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1.
    scene.unit_settings.length_unit = 'METERS'
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 48
    scene.render.resolution_x = 2048
    scene.render.resolution_y = 1536
    scene.render.resolution_percentage = 100

    Jm = reference_joints()
    Jw = female_joints()
    Jc = child_joints()
    Jo = older_joints()

    # 1. Village man
    man = character("01_Man", "Village man", -3.,
                    trouser_color="denim", belly=.007)
    base_body(Jm, man)
    build_trousers(Jm, man, "jeans")
    build_winter_boots(Jm, man, {
        "color": "leather", "accent": "charcoal", "laces": "ochre"})
    build_down_jacket(Jm, man, {"color": "navy"})
    build_hand(Jm, man)

    # 2. Woman
    woman = character("02_Woman", "Camel wool coat", -1.8,
                      scale=.93, chest=.95, waist=.87, hips=1.065,
                      shoulders=.98, limb=.91, belly=.005, bust=.023,
                      hand=.93, foot=.94, trouser_color="darkdenim")
    base_body(Jw, woman)
    build_trousers(Jw, woman, "jeans")
    build_winter_boots(Jw, woman, {
        "color": "leather", "accent": "offwhite", "laces": "charcoal"})
    build_wool_coat(Jw, woman, {
        "color": "camel", "belt": True, "collar": "shawl"})
    build_mitten(Jw, woman, style={"color": "burgundy"})

    # 3. Child
    child = character("03_Child", "Child in ochre", -.6,
                      scale=.74, shoulders=.98, chest=.97,
                      hips=.98, waist=1.01, limb=1.085, hand=1.02,
                      foot=1.015, trouser_color="navy", shoe_kind="winter")
    base_body(Jc, child)
    build_trousers(Jc, child, "ski")
    build_winter_boots(Jc, child, {
        "color": "navy", "accent": "charcoal", "laces": "ochre"})
    build_down_jacket(Jc, child, {"color": "ochre"})
    build_mitten(Jc, child, style={"color": "navy"})

    # 4. Older villager
    older = character("04_Older", "Forest parka", .6,
                      belly=.050, waist=1.08, chest=1.03,
                      hips=1.02, limb=1.025, trouser_color="brown")
    base_body(Jo, older)
    build_trousers(Jo, older, "cords")
    build_winter_boots(Jo, older, {
        "color": "leather", "accent": "brown", "laces": "brown"})
    build_parka(Jo, older, {"color": "forest"})
    build_glove(Jo, older, style={"color": "leather"})

    # 5. Skier
    skier = character("05_Skier", "Red membrane shell", 1.8,
                      chest=1.025, waist=.98, limb=1.015,
                      trouser_color="black", shoe_kind="ski", grip=True)
    base_body(Jm, skier)
    build_trousers(Jm, skier, "ski")
    build_ski_boots(Jm, skier, {"color": "charcoal", "accent": "red"})
    build_ski_shell(Jm, skier, {"color": "red", "accent": "charcoal"})
    build_glove(Jm, skier, style={"color": "charcoal", "grip": True})

    # 6. Policeman
    police = character("06_Police", "Winter uniform", 3.,
                       chest=1.025, waist=1.015, limb=1.01,
                       trouser_color="navy2")
    base_body(Jm, police)
    build_trousers(Jm, police, "uniform")
    build_winter_boots(Jm, police, {
        "color": "black", "accent": "black", "laces": "black"})
    build_uniform_jacket(Jm, police)
    build_glove(Jm, police, style={"color": "black"})

    # 7. Nurse
    nurse = character("07_Nurse", "Teal scrubs", 4.2,
                      scale=.93, chest=.95, waist=.89, hips=1.045,
                      limb=.92, hand=.94, foot=.94, bust=.019,
                      shoe_kind="low", scrub_color="teal",
                      scrub_trouser_color="teal")
    base_body(Jw, nurse)
    build_scrubs(Jw, nurse)
    build_low_shoes(Jw, nurse, {
        "color": "white", "accent": "offwhite", "laces": "white"})

    bpy.context.view_layer.update()
    scene["generator"] = "Winter Village / Round 2"
    scene["construction"] = "Quad cages; two Catmull-Clark levels; analytic folds"
    scene["texture_attribute"] = "Albedo / POINT / FLOAT_COLOR"
    scene["UV_layer"] = "UVMap"
    scene["reference_pose"] = "A-pose; +Z up; -Y front; +X anatomical left"
    scene["head_geometry"] = "Omitted by design"
    budget_report()
    print("Winter Village construction complete.", flush=True)

if __name__ == "__main__":
    demo()
    bpy.ops.wm.save_as_mainfile(filepath=sys.argv[1])

import bpy
import math
import random
from mathutils import Vector, Matrix, Euler
from math import sin, cos, pi, sqrt, exp, atan2
from contextlib import contextmanager

# ============================================================================
# DECEMBER IN THE ALPS
# Two photographic shop-window sets, sharing an object-space material library.
# Blender 4.x / 5.x
#
# Coordinates in metres. Z up. The street is in the negative Y direction.
# The two collections occupy the same window and are intended to be rendered
# separately. No camera, render, world or output settings are changed.
# ============================================================================

random.seed(518731)
R = random.uniform
P = random.choice
TAU = 2 * pi
D = pi / 180
scene = bpy.context.scene

collections = {}
for key in ("ski", "sport"):
    name = "DISP_" + key
    previous = bpy.data.collections.get(name)
    if previous:
        for ob in list(previous.objects):
            bpy.data.objects.remove(ob, do_unlink=True)
        bpy.data.collections.remove(previous)
    collection = bpy.data.collections.new(name)
    scene.collection.children.link(collection)
    collections[key] = collection

C = collections["ski"]
materials = {}
mesh_cache = {}
triangle_count = 0


# ============================================================================
# MATERIAL LIBRARY
# ============================================================================

def rgb(h):
    h = h.lstrip("#")
    vals = [int(h[i:i+2], 16)/255 for i in (0, 2, 4)]
    return tuple(v/12.92 if v <= .04045 else ((v+.055)/1.055)**2.4
                 for v in vals) + (1.0,)


def inp(node, key, value):
    if key in node.inputs:
        node.inputs[key].default_value = value


def mat(name, a, b=None, kind="plain", rough=.52, scale=20,
        metal=0, sheen=0, transmission=0, emission=0, coat=0):
    m = bpy.data.materials.new("Alpine II | " + name)
    m.use_nodes = True
    materials[name] = m
    nt = m.node_tree
    nt.nodes.clear()
    N, L = nt.nodes, nt.links

    def node(typ, x, y):
        o = N.new("ShaderNode" + typ)
        o.location = (x, y)
        return o

    ca, cb = rgb(a), rgb(b or a)
    m.diffuse_color = tuple((x+y)*.5 for x, y in zip(ca, cb))

    out = node("OutputMaterial", 1020, 100)
    bs = node("BsdfPrincipled", 740, 100)
    L.new(bs.outputs[0], out.inputs["Surface"])
    inp(bs, "Base Color", ca)
    inp(bs, "Roughness", rough)
    inp(bs, "Metallic", metal)
    inp(bs, "Sheen Weight", sheen)
    inp(bs, "Transmission Weight", transmission)
    inp(bs, "IOR", 1.47)
    inp(bs, "Coat Weight", coat)
    inp(bs, "Coat Roughness", .18)

    if emission:
        inp(bs, "Emission Color", ca)
        inp(bs, "Emission Strength", emission)
    if kind == "light":
        return m

    tc = node("TexCoord", -1250, 130)
    mapping = node("Mapping", -1040, 130)
    L.new(tc.outputs["Object"], mapping.inputs["Vector"])

    mapping.inputs["Scale"].default_value = {
        "wood": (.46, 6.2, 7.9),
        "woodV": (7.8, 5.9, .47),
        "bark": (5.2, 5.2, .72),
        "metal": (.6, 14., 19.),
        "weave": (1., 1., 1.65),
        "fleece": (2.1, 2.1, .74),
        "rope": (1., 1., 1.),
        "rubber": (1.3, 1.3, 1.3)
    }.get(kind, (1., 1., 1.))

    noise = node("TexNoise", -810, 260)
    inp(noise, "Scale", scale)
    inp(noise, "Detail", 5)
    inp(noise, "Roughness", .72)
    inp(noise, "Distortion", 1.44 if kind in ("wood", "woodV", "bark") else .23)
    L.new(mapping.outputs[0], noise.inputs["Vector"])

    ramp = node("ValToRGB", -570, 315)
    ramp.color_ramp.elements[0].position = .22
    ramp.color_ramp.elements[1].position = .79
    ramp.color_ramp.elements[0].color = ca
    ramp.color_ramp.elements[1].color = cb
    L.new(noise.outputs["Fac"], ramp.inputs[0])
    color = ramp.outputs[0]

    fine = node("TexNoise", -785, -195)
    inp(fine, "Scale", {
        "weave": 310, "fleece": 270, "rope": 360,
        "metal": 230, "rubber": 215, "stone": 68,
        "wood": 63, "woodV": 65, "bark": 65,
        "plastic": 175
    }.get(kind, 130))
    inp(fine, "Detail", 3.6)
    inp(fine, "Roughness", .75)
    L.new(mapping.outputs[0], fine.inputs["Vector"])
    height = fine.outputs["Fac"]

    if kind in ("weave", "rope"):
        wave = node("TexWave", -565, -480)
        wave.wave_type = 'BANDS'
        wave.bands_direction = 'X'
        inp(wave, "Scale", 155 if kind == "weave" else 220)
        inp(wave, "Distortion", 3.1)
        inp(wave, "Detail", 3.)
        L.new(mapping.outputs[0], wave.inputs["Vector"])
        mul = node("MixRGB", -280, -290)
        mul.blend_type = 'MULTIPLY'
        mul.inputs[0].default_value = .52
        L.new(height, mul.inputs[1])
        L.new(wave.outputs["Fac"], mul.inputs[2])
        height = mul.outputs[0]

    elif kind in ("stone", "bark", "leather"):
        vor = node("TexVoronoi", -585, -460)
        inp(vor, "Scale", 95 if kind == "leather" else 34)
        L.new(mapping.outputs[0], vor.inputs["Vector"])
        add = node("MixRGB", -295, -280)
        add.blend_type = 'MULTIPLY'
        add.inputs[0].default_value = .60
        L.new(height, add.inputs[1])
        L.new(vor.outputs["Distance"], add.inputs[2])
        height = add.outputs[0]

    info = node("ObjectInfo", -235, 100)
    var = node("MapRange", -15, 93)
    var.inputs["To Min"].default_value = .875
    var.inputs["To Max"].default_value = 1.095
    L.new(info.outputs["Random"], var.inputs[0])

    tint = node("MixRGB", 245, 315)
    tint.blend_type = 'MULTIPLY'
    tint.inputs[0].default_value = 1
    L.new(color, tint.inputs[1])
    L.new(var.outputs[0], tint.inputs[2])
    L.new(tint.outputs[0], bs.inputs["Base Color"])

    rr = node("MapRange", 255, -15)
    rr.inputs["To Min"].default_value = max(.02, rough-.095)
    rr.inputs["To Max"].default_value = min(1., rough+.105)
    L.new(noise.outputs["Fac"], rr.inputs["Value"])
    L.new(rr.outputs[0], bs.inputs["Roughness"])

    bump = node("Bump", 475, -205)
    bump.inputs["Strength"].default_value = {
        "stone": .47, "bark": .56, "wood": .36, "woodV": .39,
        "fleece": .58, "weave": .39, "metal": .13,
        "plastic": .105, "glass": .018, "leather": .34,
        "rubber": .33, "rope": .37
    }.get(kind, .21)
    bump.inputs["Distance"].default_value = {
        "stone": .0045, "bark": .005, "wood": .0015,
        "woodV": .0019, "fleece": .0032, "weave": .0012,
        "metal": .00017, "plastic": .00029,
        "glass": .000045, "leather": .001,
        "rubber": .00065, "rope": .0007
    }.get(kind, .0012)
    L.new(height, bump.inputs["Height"])
    L.new(bump.outputs[0], bs.inputs["Normal"])
    return m


# Timber, masonry and architectural finishes
mat("oak", "#694126", "#bd8b54", "wood", .42, 4.6)
mat("dark oak", "#352016", "#785033", "wood", .44, 5)
mat("walnut", "#20140e", "#65442e", "woodV", .39, 4.5)
mat("walnut H", "#251811", "#68442d", "wood", .4, 5)
mat("pine", "#9b7048", "#dfba84", "wood", .55, 5)
mat("pine V", "#93643d", "#d7ac78", "woodV", .54, 5)
mat("ash", "#956937", "#d6ad70", "woodV", .43, 5)
mat("crate", "#65472f", "#b88c5f", "wood", .67, 6)
mat("larch A", "#513b2c", "#947659", "woodV", .7, 4.6)
mat("larch B", "#604b37", "#a88b6b", "woodV", .7, 5.4)
mat("larch C", "#47382c", "#896f57", "woodV", .72, 5.1)
mat("larch D", "#6a5039", "#9c7958", "woodV", .67, 6)
mat("larch groove", "#241c16", "#443427", "woodV", .78, 7)
mat("birch", "#87796a", "#eee3ca", "woodV", .75, 7)
mat("birch mark", "#3d3429", "#706355", "bark", .79, 11)
mat("bark", "#33281e", "#826242", "bark", .82, 8)
mat("heartwood", "#ac7b4d", "#e0b982", "wood", .65, 5)
mat("stone plaster", "#565652", "#99978b", "stone", .86, 4.6)
mat("slate", "#343535", "#74736b", "stone", .7, 7)
mat("stone edge", "#484641", "#848074", "stone", .76, 10)
mat("snow", "#d7d8d0", "#fffdf1", "fleece", .91, 25, sheen=.33)

# Metal, glass, plastic, rubber
mat("black", "#101312", "#222625", "plain", .46, 18)
mat("iron", "#141918", "#383d3a", "metal", .36, 14, metal=.69)
mat("steel", "#747b7c", "#c5c9c5", "metal", .25, 13, metal=.91)
mat("chrome", "#868b8b", "#e3e4db", "metal", .17, 13, metal=.95)
mat("brass", "#785028", "#e0b66b", "metal", .26, 12, metal=.91)
mat("copper", "#72371e", "#ce8552", "metal", .29, 13, metal=.88)
mat("matte alloy", "#626a69", "#a3aaa7", "metal", .42, 17, metal=.78)
mat("graphite", "#191e21", "#343b3c", "plastic", .31, 25, coat=.15)
mat("black shell", "#121719", "#292f30", "plastic", .26, 24, coat=.22)
mat("ivory shell", "#b3b2a5", "#eee9d6", "plastic", .29, 21, coat=.24)
mat("red shell", "#712421", "#af3f31", "plastic", .27, 22, coat=.23)
mat("blue shell", "#193b47", "#36707b", "plastic", .27, 23, coat=.24)
mat("orange shell", "#a0401d", "#d97634", "plastic", .28, 23, coat=.22)
mat("black rubber", "#0e1212", "#272b29", "rubber", .76, 35)
mat("grey rubber", "#3b403e", "#666963", "rubber", .72, 32)
mat("amber lens", "#673018", "#c88b3d", "glass", .14, 14,
    metal=.47, coat=.42)
mat("ice lens", "#264854", "#72949a", "glass", .13, 14,
    metal=.51, coat=.44)
mat("glass", "#e4efeb", "#ffffff", "glass", .037, 7, transmission=1)
mat("cream enamel", "#ccc3a9", "#f4ecd7", "plain", .22, 15, coat=.24)
mat("green enamel", "#28423b", "#4e7160", "plain", .25, 14, coat=.27)
mat("red enamel", "#70261f", "#a94a35", "plain", .24, 14, coat=.25)
mat("paper", "#bcaf96", "#eee4ca", "plain", .77, 19)
mat("map green", "#779079", "#acc1a2", "plain", .75, 17)
mat("map blue", "#56818c", "#89afb6", "plain", .71, 17)
mat("bulb", "#ffbd68", kind="light", emission=6.3)
mat("opal", "#ffe0b2", kind="light", emission=2.8)
mat("fir", "#142d22", "#34573c", "plain", .76, 20)
mat("fir dark", "#10221c", "#283d2f", "plain", .77, 21)
mat("fir light", "#304e34", "#687b50", "plain", .74, 21)
mat("straw", "#856439", "#d1ae72", "rope", .69, 21)
mat("edelweiss", "#b6aa8a", "#efe6ca", "fleece", .83, 40, sheen=.4)
mat("flower core", "#9f793b", "#d2b066", "fleece", .78, 35)

# Woven cloths, knits, webbing and leather
for name, a, b, sh in [
    ("linen", "#b7a487", "#e4d6b8", .31),
    ("ivory", "#c4bba8", "#f1ebd9", .34),
    ("red", "#681d24", "#a13536", .27),
    ("red dark", "#3e161c", "#6f272b", .25),
    ("red light", "#9b3c37", "#c65c47", .25),
    ("wine", "#461b23", "#77333c", .36),
    ("petrol", "#123840", "#2e6470", .26),
    ("petrol dark", "#10272e", "#24505a", .24),
    ("petrol light", "#376b72", "#60909a", .25),
    ("navy", "#172334", "#33465a", .28),
    ("navy dark", "#111a25", "#243244", .25),
    ("moss", "#38462e", "#68734a", .26),
    ("moss dark", "#263425", "#445239", .24),
    ("rust", "#74351f", "#b75d34", .25),
    ("rust dark", "#4b261b", "#833d28", .24),
    ("camel", "#805a38", "#bb8a55", .34),
    ("grey", "#676866", "#a2a199", .37),
    ("charcoal", "#272c2e", "#464e50", .27),
    ("trouser", "#171e22", "#343c41", .26),
    ("trouser grey", "#343a3e", "#565f63", .26),
    ("webbing", "#161c1c", "#353c38", .2),
    ("webbing grey", "#3b4340", "#69706b", .22),
    ("ochre", "#a26c2d", "#d9ad61", .29),
    ("sage", "#56634e", "#859378", .34),
    ("softshell", "#414b40", "#6c7961", .25),
    ("softshell dark", "#26312b", "#485347", .24),
    ("sleep mat", "#344841", "#5c7463", .18),
    ("sock red", "#65303a", "#9d4c51", .45),
    ("sock grey", "#76746c", "#b7b2a1", .48),
]:
    mat(name, a, b, "weave", .64, 36, sheen=sh)

mat("fleece", "#242827", "#48504c", "fleece", .82, 48, sheen=.49)
mat("cream fleece", "#b1a48b", "#e4d7b5", "fleece", .85, 49, sheen=.52)
mat("felt", "#494d40", "#7c8068", "weave", .84, 46, sheen=.31)
mat("felt brown", "#574435", "#866d54", "weave", .83, 45, sheen=.31)
mat("leather", "#3d2217", "#865737", "leather", .4, 31)
mat("dark leather", "#211712", "#563422", "leather", .4, 35)
mat("boot leather", "#57361f", "#a37145", "leather", .47, 29)
mat("suede", "#674a32", "#9b7651", "fleece", .71, 43, sheen=.22)
mat("skin plush", "#705432", "#b79660", "fleece", .77, 58, sheen=.34)
mat("rope gold", "#a46520", "#d9a343", "rope", .65, 45)
mat("rope blue", "#244555", "#54849a", "rope", .66, 45)
mat("rope cream", "#a99c7f", "#e0d2ac", "rope", .68, 44)

# Glossy ski top-sheet finishes. Each colour still has fine-scale variation.
for name, a, b in [
    ("ski charcoal", "#182122", "#303a39"),
    ("ski cream", "#b9b8a7", "#eae5ce"),
    ("ski red", "#812821", "#bf4635"),
    ("ski rust", "#9a3c20", "#d06b32"),
    ("ski gold", "#bd8534", "#e5bc69"),
    ("ski blue", "#183c51", "#315e75"),
    ("ski petrol", "#164b51", "#347a7a"),
    ("ski ice", "#7c9fa1", "#bbd2c8"),
    ("ski moss", "#39482c", "#6c7949"),
    ("ski sage", "#70816a", "#a0ae86")
]:
    mat(name, a, b, "plastic", .26, 19, coat=.34)


# ============================================================================
# BATCHED MESH CONSTRUCTION
# Each complete product is a single mesh, with linked datablocks for repeats.
# Hard surfaces use explicit bevelled topology; organic parts use smooth lofts.
# ============================================================================

V, F, FM, FS = [], [], [], []
M = Matrix.Identity(4)


def transform(p=(0, 0, 0), r=(0, 0, 0), s=1):
    if isinstance(s, (int, float)):
        s = (s, s, s)
    return (Matrix.Translation(Vector(p)) @
            Euler(r, 'XYZ').to_matrix().to_4x4() @
            Matrix.Diagonal((*s, 1.)))


@contextmanager
def pose(p=(0, 0, 0), r=(0, 0, 0), s=1):
    global M
    old = M
    M = old @ transform(p, r, s)
    try:
        yield
    finally:
        M = old


def vert(p):
    V.append(tuple(M @ Vector(p)))
    return len(V)-1


def face(ids, ma, smooth=False):
    F.append(tuple(ids))
    FM.append(ma)
    FS.append(smooth)


def bridge(a, b, ma, smooth=True, closed=True):
    n = len(a)
    for i in range(n if closed else n-1):
        k = (i+1) % n
        face((a[i], a[k], b[k], b[i]), ma, smooth)


def compile_mesh(name, fn, args):
    global V, F, FM, FS, M
    V, F, FM, FS = [], [], [], []
    M = Matrix.Identity(4)
    fn(*args)
    mesh = bpy.data.meshes.new("Alpine II | " + name)
    mesh.from_pydata(V, [], F)
    keys = list(dict.fromkeys(FM))
    lookup = {k: i for i, k in enumerate(keys)}
    for k in keys:
        mesh.materials.append(materials[k])
    mesh.polygons.foreach_set("material_index", [lookup[k] for k in FM])
    mesh.polygons.foreach_set("use_smooth", FS)
    mesh.update()
    mesh["expanded_triangles"] = sum(len(f)-2 for f in F)
    V, F, FM, FS = [], [], [], []
    return mesh


def put(fn, p=(0, 0, 0), r=(0, 0, 0), s=1, args=(), name=None, unique=False):
    global triangle_count
    key = (fn.__name__, args)
    if unique or key not in mesh_cache:
        mesh = compile_mesh(name or fn.__name__.replace("_", " "), fn, args)
        if not unique:
            mesh_cache[key] = mesh
    else:
        mesh = mesh_cache[key]
    ob = bpy.data.objects.new(name or fn.__name__.replace("_", " ").title(), mesh)
    C.objects.link(ob)
    ob.matrix_world = transform(p, r, s)
    triangle_count += mesh["expanded_triangles"]
    return ob


def box(p, size, ma, b=.003, r=None):
    if r is not None:
        with pose(p, r):
            box((0, 0, 0), size, ma, b)
        return
    x, y, z = p
    a, d, h = (u*.5 for u in size)
    b = min(b, a*.6, d*.6, h*.6)
    if b < .00012:
        q = [vert((x+u*a, y+v*d, z+w*h))
             for w in (-1, 1) for u, v in
             [(-1, -1), (1, -1), (1, 1), (-1, 1)]]
        face(q[:4][::-1], ma)
        face(q[4:], ma)
        bridge(q[:4], q[4:], ma, False)
        return
    rings = []
    for zz, off, k in [(-h, b, .18), (-h+b, 0, 1),
                       (h-b, 0, 1), (h, b, .18)]:
        aa, dd, q = a-off, d-off, b*k
        pts = [(-aa+q, -dd), (aa-q, -dd), (aa, -dd+q),
               (aa, dd-q), (aa-q, dd), (-aa+q, dd),
               (-aa, dd-q), (-aa, -dd+q)]
        rings.append([vert((x+u, y+v, z+zz)) for u, v in pts])
    face(rings[0][::-1], ma)
    face(rings[-1], ma)
    for a1, b1 in zip(rings, rings[1:]):
        bridge(a1, b1, ma, False)


def signed_power(x, e):
    return math.copysign(abs(x)**e, x)


def loft(profile, ma, n=20, power=1., folds=0, caps=True, phase=0):
    # Rows: z, half width, half depth, optional centre Y, optional centre X.
    # A superelliptical section gives fabric and shells a rounded rectangular cut.
    rings = []
    for j, row in enumerate(profile):
        z, a, b = row[:3]
        cy = row[3] if len(row) > 3 else 0
        cx = row[4] if len(row) > 4 else 0
        ring = []
        for i in range(n):
            t = TAU*i/n
            dr = folds*(.56*sin(7*t+phase+z*6) +
                        .34*cos(11*t-z*4+phase) +
                        .26*sin(17*t+z*9))
            x = cx+(a+dr)*signed_power(cos(t), power)
            y = cy+(b+dr)*signed_power(sin(t), power)
            ring.append(vert((x, y, z)))
        if rings:
            mm = ma[min(j-1, len(ma)-1)] if isinstance(ma, list) else ma
            bridge(rings[-1], ring, mm)
        rings.append(ring)
    if caps:
        face(rings[0][::-1], ma[0] if isinstance(ma, list) else ma)
        face(rings[-1], ma[-1] if isinstance(ma, list) else ma)
    return rings


def lathe(p, profile, ma, n=18, sy=1., caps=True, irregular=0):
    x, y, z = p
    rings = []
    for j, (zz, rad) in enumerate(profile):
        ring = []
        for i in range(n):
            t = TAU*i/n
            q = rad*(1+irregular*(sin(3*t+j*.31)+.44*sin(7*t-j*.5)))
            ring.append(vert((x+q*cos(t), y+q*sy*sin(t), z+zz)))
        if rings:
            mm = ma[min(j-1, len(ma)-1)] if isinstance(ma, list) else ma
            bridge(rings[-1], ring, mm)
        rings.append(ring)
    if caps:
        face(rings[0][::-1], ma[0] if isinstance(ma, list) else ma)
        face(rings[-1], ma[-1] if isinstance(ma, list) else ma)
    return rings


def cyl(p, rad, h, ma, n=16, b=.0015, sy=1.):
    b = min(b, rad*.36, h*.3)
    prof = ([(-h/2, rad-b), (-h/2+b, rad), (h/2-b, rad), (h/2, rad-b)]
            if b > .0001 else [(-h/2, rad), (h/2, rad)])
    lathe(p, prof, ma, n, sy)


def ell(p, radii, ma, n=12, k=7, irregular=0):
    if isinstance(radii, (int, float)):
        radii = (radii, radii, radii)
    x, y, z = p
    a, b, c = radii
    last = None
    bottom = vert((x, y, z-c))
    for j in range(1, k):
        u = -pi/2+pi*j/k
        ring = []
        for i in range(n):
            t = TAU*i/n
            q = 1+irregular*(sin(3*t+j*.8)+.5*sin(7*t-j))
            ring.append(vert((x+a*cos(u)*cos(t)*q, y+b*cos(u)*sin(t)*q,
                              z+c*sin(u)*q)))
        if last is None:
            for i in range(n):
                face((bottom, ring[(i+1)%n], ring[i]), ma, True)
        else:
            bridge(last, ring, ma)
        last = ring
    top = vert((x, y, z+c))
    for i in range(n):
        face((last[i], last[(i+1)%n], top), ma, True)


def tube(points, radius, ma, n=7, closed=False, caps=True):
    pp = [Vector(p) for p in points]
    if len(pp) < 2:
        return
    last_u = None
    rings = []
    for i, p in enumerate(pp):
        if closed:
            tangent = pp[(i+1) % len(pp)]-pp[i-1]
        elif i == 0:
            tangent = pp[1]-p
        elif i == len(pp)-1:
            tangent = p-pp[i-1]
        else:
            tangent = pp[i+1]-pp[i-1]
        if tangent.length < .000001:
            tangent = Vector((0, 0, 1))
        tangent.normalize()
        if last_u is None:
            axis = Vector((0, 0, 1)) if abs(tangent.z) < .9 else Vector((1, 0, 0))
            u = tangent.cross(axis).normalized()
        else:
            u = last_u-tangent*last_u.dot(tangent)
            if u.length < .00001:
                u = tangent.orthogonal()
            u.normalize()
        v = tangent.cross(u).normalized()
        last_u = u
        rad = radius[i] if isinstance(radius, list) else radius
        ru, rv = rad if isinstance(rad, tuple) else (rad, rad)
        rings.append([vert(p+u*(ru*cos(TAU*j/n))+v*(rv*sin(TAU*j/n)))
                      for j in range(n)])
    for a, b in zip(rings, rings[1:]):
        bridge(a, b, ma)
    if closed:
        bridge(rings[-1], rings[0], ma)
    elif caps:
        face(rings[0][::-1], ma)
        face(rings[-1], ma)


def spline(points, radius, ma, n=7, steps=3, closed=False):
    a = [Vector(p) for p in points]
    q, rr = [], []
    count = len(a)
    for i in range(count if closed else count-1):
        p0 = a[(i-1) % count] if closed or i else a[0]
        p1 = a[i]
        p2 = a[(i+1) % count]
        p3 = a[(i+2) % count] if closed else a[min(i+2, count-1)]
        for j in range(steps):
            t = j/steps
            q.append(.5*((2*p1)+(-p0+p2)*t+
                         (2*p0-5*p1+4*p2-p3)*t*t+
                         (-p0+3*p1-3*p2+p3)*t*t*t))
            if isinstance(radius, list):
                rr.append(radius[i]*(1-t)+radius[(i+1)%count]*t)
    if not closed:
        q.append(a[-1])
        if isinstance(radius, list):
            rr.append(radius[-1])
    tube(q, rr if rr else radius, ma, n, closed)


def rod(a, b, radius, ma, n=7):
    tube([a, b], radius, ma, n)


def hoop(p, radius, section, ma, n=24, k=6, sy=1.):
    x, y, z = p
    tube([(x+radius*cos(TAU*i/n), y+radius*sy*sin(TAU*i/n), z)
          for i in range(n)], section, ma, k, True)


def oval_xz(p, rx, rz, section, ma, n=20, k=6):
    x, y, z = p
    tube([(x+rx*cos(TAU*i/n), y, z+rz*sin(TAU*i/n))
          for i in range(n)], section, ma, k, True)


def ribbon(points, width, ma, axis=(1, 0, 0), thickness=.002):
    """Flat, solid webbing swept along a path."""
    pp = [Vector(p) for p in points]
    rings = []
    ref = Vector(axis)
    for i, p in enumerate(pp):
        tangent = pp[min(i+1, len(pp)-1)]-pp[max(i-1, 0)]
        if tangent.length < .00001:
            tangent = Vector((0, 0, 1))
        tangent.normalize()
        u = ref-tangent*ref.dot(tangent)
        if u.length < .00001:
            u = tangent.orthogonal()
        u.normalize()
        ref = u
        w = width[i] if isinstance(width, list) else width
        u *= w*.5
        v = tangent.cross(u).normalized()*thickness*.5
        ring = [vert(p-u-v), vert(p+u-v), vert(p+u+v), vert(p-u+v)]
        if rings:
            bridge(rings[-1], ring, ma, False)
        rings.append(ring)
    face(rings[0][::-1], ma)
    face(rings[-1], ma)


def rounded_pad(p, size, ma, power=.55, n=18):
    x, y, z = p
    a, b, h = [q*.5 for q in size]
    with pose(p):
        loft([(-h, a*.77, b*.77), (-h*.81, a*.94, b*.94),
              (-h*.47, a, b), (h*.46, a, b),
              (h*.81, a*.94, b*.94), (h, a*.77, b*.77)],
             ma, n, power, .0009)


def poly_xz(pts, depth, ma):
    a = [vert((x, -depth*.5, z)) for x, z in pts]
    b = [vert((x, depth*.5, z)) for x, z in pts]
    face(a, ma)
    face(b[::-1], ma)
    bridge(a, b, ma, False)


def seam_xz(p, w, h, ma, radius=.0025, power=.42, n=18):
    x, y, z = p
    pts = []
    for i in range(n):
        a = TAU*i/n
        pts.append((x+w*.5*signed_power(cos(a), power), y,
                    z+h*.5*signed_power(sin(a), power)))
    tube(pts, radius, ma, 5, True)


def buckle(p, w=.034, h=.035, ma="black shell", metal="matte alloy"):
    x, y, z = p
    seam_xz(p, w, h, ma, max(.0022, w*.09), .40, 12)
    box((x, y-.001, z), (w*.87, .007, h*.19), ma, .001)
    box((x, y-.004, z+.002), (w*.23, .005, h*.52), metal, .001)


def snap(p, radius=.006, ma="brass"):
    with pose(p, (pi/2, 0, 0)):
        cyl((0, 0, 0), radius, .004, ma, 9, .0006)


def point_on_circle(a, rx, ry, z):
    return (rx*cos(a), ry*sin(a), z)


# ============================================================================
# ARCHITECTURE, LIGHTING AND COMMON WINDOW DRESSING
# ============================================================================

def light(name, typ, loc, target, energy, color, size, angle=55):
    data = bpy.data.lights.new(name, typ)
    data.energy = energy
    data.color = color
    ob = bpy.data.objects.new(name, data)
    C.objects.link(ob)
    ob.location = loc
    if typ == 'SPOT':
        data.spot_size = angle*D
        data.spot_blend = .73
        data.shadow_soft_size = size
    elif typ == 'AREA':
        data.shape = 'DISK'
        data.size = size
    else:
        data.shadow_soft_size = size
    if target is not None:
        ob.rotation_euler = (Vector(target)-Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    return ob


def spot_fixture():
    cyl((0, 0, .028), .040, .081, "iron", 14)
    cyl((0, 0, -.013), .043, .014, "brass", 14)
    cyl((0, 0, -.022), .034, .006, "opal", 12, 0)
    rod((0, 0, .055), (0, 0, .127), .009, "iron")


def lighting(sport=False):
    xs = [-1.285, -.775, -.247, .276, .798, 1.282]
    for i, x in enumerate(xs):
        loc = (x, .183, 2.317)
        target = (x*.945+.053*sin(i*3.8),
                  [.56, .72, .55, .82, .57, .64][i],
                  [.99, 1.15, .74, 1.33, .83, 1.12][i])
        power = [37, 38, 35, 39, 37, 39][i]
        light("Warm 3000K display spot %02d" % (i+1), 'SPOT',
              loc, target, power, (1., .69, .425), .096, 62)
        rot = (Vector(target)-Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
        put(spot_fixture, loc, tuple(rot), name="Adjustable brass track spotlight")
    light("Cool street bounce", 'AREA', (0, -3, 1.8),
          (0, .64, 1.05), 74 if not sport else 78, (.67, .80, 1.), 3.25)


def architecture(style):
    ski = style == "ski"
    wall = "larch groove" if ski else "stone plaster"
    box((0, .664, .111), (3.274, 1.215, .222), "walnut H", .008)

    # Recessed joinery on the stage front.
    for i in range(9):
        x = -1.44+.36*i
        box((x, .074, .117), (.350, .031, .189), "dark oak", .005)
        box((x, .055, .114), (.302, .009, .135), "walnut H", .002)
    for z, w in [(.022, .029), (.208, .035), (.244, .022)]:
        box((0, .087, z), (3.28, .065, w), "oak", .004)
    box((0, .069, .231), (3.25, .014, .007), "brass", .001)

    for j in range(7):
        box((0, .147+j*.17, .254), (3.26, .168, .045), "oak", .003)

    # Back, ceiling, side walls and projecting timber pelmet.
    box((0, 1.266, 1.48), (3.34, .055, 3.20), wall, .002)
    for side in (-1, 1):
        box((side*1.652, .667, 1.45), (.065, 1.23, 3.10), wall, .001)
        box((side*1.59, .11, 1.30), (.06, .088, 2.60), "walnut", .005)
        box((side*1.598, .068, 1.31), (.032, .025, 2.62), "oak", .003)
        box((side*1.593, .65, .331), (.045, 1.16, .12), "dark oak", .004)
        if ski:
            for j in range(7):
                box((side*1.607, .19+j*.16, 1.38), (.024, .154, 2.28),
                    P(["larch A", "larch B", "larch C"]), .003)
    box((0, .667, 2.696), (3.34, 1.23, .071), "walnut H", .004)
    box((0, .15, 2.456), (3.28, .16, .175), "walnut H", .007)
    box((0, .083, 2.378), (3.28, .056, .037), "oak", .004)
    box((0, .14, 2.35), (3.25, .04, .014), "brass", .002)
    box((0, .227, 2.424), (3.19, .051, .052), "iron", .004)

    if ski:
        for i in range(21):
            x = (i-10)*.154
            y = 1.217+R(-.005, .005)
            ma = P(["larch A", "larch B", "larch C", "larch D"])
            box((x, y, 1.391), (.15, .037, 2.315), ma, .003)
            box((x-.069, y-.019, 1.39), (.005, .004, 2.29),
                "larch groove", .001)
            for j in range(2):
                z = R(.42, 2.39)
                xx = x+R(-.048, .048)
                # Knots and narrow longitudinal wood checks.
                with pose((xx, y-.020, z), (0, R(-.09, .09), 0)):
                    oval_xz((0, 0, 0), R(.006, .014), R(.012, .027),
                            .0018, "larch groove", 10, 4)
                    ell((0, -.0007, 0), (.005, .001, .011),
                        "larch groove", 7, 4)
                    spline([(0, 0, .016), (.002, 0, .046),
                            (-.001, 0, .081)], [.0014, .0008, .0002],
                           "larch groove", 4, 2)
            for z in (.401, 2.255):
                snap((x+.034, y-.021, z), .0033, "iron")
        for z in (.35, 2.312):
            box((0, 1.168, z), (3.22, .066, .056), "dark oak", .004)
    else:
        # One massive dark beam carries the climbing tools.
        box((0, 1.169, 2.137), (3.25, .138, .174), "walnut H", .009)
        box((0, 1.094, 2.072), (3.22, .018, .025), "dark oak", .003)
        for x in (-1.39, -.86, -.32, .28, .86, 1.39):
            snap((x, 1.095, 2.135), .011, "iron")
        box((0, 1.199, .343), (3.23, .071, .126), "dark oak", .006)


def fairy_wire(width, droop, depth, lamps, phase):
    paths = []
    for k in range(2):
        path = []
        for i in range(65):
            t = i/64
            z = -droop*sin(pi*t)**2+.012*sin(13*t+phase)
            path.append(((t-.5)*width,
                         depth+.009*cos(t*TAU*5+phase)+k*.003,
                         z+.003*sin(38*t+k*pi)))
        tube(path, .00135, "iron", 4)
        paths.append(path)
    for i in range(lamps):
        t = (i+.5)/lamps
        x = (t-.5)*width
        z = -droop*sin(pi*t)**2+.012*sin(13*t+phase)
        y = depth+.009*cos(t*TAU*5+phase)
        length = .009+R(.001, .015)
        rod((x, y, z), (x, y, z-length), .0021, "iron", 5)
        cyl((x, y, z-length), .0041, .008, "brass", 6, 0)
        ell((x, y, z-length-.007), (.0056, .0056, .009),
            "bulb", 7, 4)
    for side in (-1, 1):
        rod((side*width*.5, depth, 0), (side*width*.5, depth, .088),
            .0025, "iron", 5)


def fir_spray(length=.22, snowy=False):
    spline([(0, 0, 0), (length*.4, -.004, .012),
            (length, 0, .026)], [.0037, .0027, .0012], "bark", 5, 3)
    for i in range(11):
        t = (i+.3)/11
        for sign in (-1, 1):
            w = length*(.28*(1-t)+.075)*R(.8, 1.2)
            base = Vector((length*t, 0, .025*t))
            tip = base+Vector((w*.8, sign*w, R(-.008, .027)))
            rod(base, tip, .0015, "fir dark", 4)
            for j in range(7):
                q = base.lerp(tip, (j+.15)/7)
                dl = Vector((R(.012, .023), sign*R(.008, .017),
                             R(-.004, .014)))
                v = Vector((-.0019, sign*.0022, .001))
                face((vert(q-v), vert(q+v), vert(q+dl)),
                     P(["fir", "fir", "fir light", "fir dark"]))
                if j % 2 == 0:
                    v2 = Vector((.001, .0005, .002))
                    face((vert(q-v2), vert(q+v2),
                          vert(q+Vector((.012, sign*.014, .015)))),
                         "fir light")
            if snowy and (i+sign) % 3 == 0:
                q = base.lerp(tip, .56)
                ell(q+Vector((0, 0, .007)),
                    (.022, .01, .006), "snow", 6, 4, .14)


def snow_patch():
    for i in range(46):
        x = R(-1.51, 1.51)
        y = R(.14, 1.08)
        ell((x, y, .285+R(-.005, .011)),
            (R(.074, .208), R(.056, .151), R(.013, .032)),
            "snow", 9, 5, .16)
    for i in range(16):
        x = -1.48+i*.195+R(-.02, .02)
        ell((x, .141+R(-.009, .022), .286),
            (R(.081, .133), .065, R(.018, .034)),
            "snow", 9, 5, .15)


def log_riser(h, radius, birch=True):
    outer = "birch" if birch else "bark"
    r = radius
    n = 32
    rings = []
    for j in range(7):
        t = j/6
        ring = []
        for i in range(n):
            a = TAU*i/n
            q = r*(1+.023*sin(a*5+.2*t)+.017*cos(a*9-.4*t)+
                   .013*sin(a*13+t*.9))
            ring.append(vert((q*cos(a), q*.87*sin(a), h*t)))
        if rings:
            bridge(rings[-1], ring, outer, True)
        rings.append(ring)
    face(rings[0][::-1], outer)
    face(rings[-1], outer)
    cyl((0, 0, h+.003), r*.963, .009, "heartwood", 32, .002, .87)
    for j in range(6):
        hoop((.005, 0, h+.008), r*(.16+.135*j), .001,
             "oak", 27, 4, .87)
    for j in range(3):
        a = R(0, TAU)
        spline([(.93*r*cos(a), .82*r*sin(a), h+.0085),
                (.72*r*cos(a+.035), .62*r*sin(a+.035), h+.0086),
                (.52*r*cos(a-.04), .45*r*sin(a-.04), h+.0086)],
               [.002, .0011, .0003], "bark", 4, 2)
    for j in range(20 if birch else 16):
        a = TAU*j/(20 if birch else 16)+R(-.09, .09)
        z = R(.015, max(.017, h-.016))
        rr = r*(1+.022*sin(5*a)+.017*cos(9*a)+.013*sin(13*a))
        if birch:
            with pose((rr*cos(a), rr*.87*sin(a), z),
                      (0, R(-.08, .08), a+pi/2)):
                ell((0, 0, 0), (R(.009, .032), .0034, R(.0018, .005)),
                    "birch mark", 7, 4)
        else:
            points = []
            for k in range(6):
                ang = a+.02*sin(3*k+j)
                q = rr+.003*sin(k*4+j)
                points.append((q*cos(ang), .87*q*sin(ang), .012+(h-.024)*k/5))
            tube(points, R(.003, .008), P(["bark", "birch mark"]), 5)


def slate_slab(w, d, h):
    n = 26
    outline = []
    for i in range(n):
        a = TAU*i/n
        q = 1+.022*sin(7*a)+R(-.014, .014)
        outline.append((w*.5*signed_power(cos(a), .38)*q,
                        d*.5*signed_power(sin(a), .38)*q))
    last = None
    for j, (z, offset) in enumerate([(0, .95), (.009, 1), (h*.48, .994),
                                      (h-.009, 1.01), (h, .976)]):
        row = [vert((x*offset, y*offset, z+(.0018*sin(7*i+j) if j in (1, 2, 3) else 0)))
               for i, (x, y) in enumerate(outline)]
        if last:
            bridge(last, row, "stone edge" if j % 2 else "slate", False)
        else:
            face(row[::-1], "slate")
        last = row
    face(last, "slate")


# ============================================================================
# TAILOR'S FORMS AND TECHNICAL OUTERWEAR
# ============================================================================

def dummy_base():
    lathe((0, 0, 0), [(0, .185), (.012, .196), (.025, .193),
                       (.04, .164), (.049, .12), (.061, .084),
                       (.081, .051), (.11, .034), (.134, .026),
                       (.157, .034), (.178, .027), (.63, .022)],
          "walnut", 18)
    hoop((0, 0, .145), .031, .004, "brass", 16, 5)
    # Linen visible at the neck; the brass finial replaces a head.
    loft([(.62, .151, .108), (.73, .177, .115),
          (.895, .156, .105), (1.02, .179, .126),
          (1.16, .214, .136), (1.25, .211, .122),
          (1.304, .134, .089), (1.35, .07, .068),
          (1.47, .069, .065)], "linen", 22, .91, .0012)
    cyl((0, 0, 1.477), .075, .023, "walnut", 18)
    lathe((0, 0, 1.484), [(0, .036), (.017, .042), (.033, .026),
                           (.051, .019), (.066, .032), (.084, .025),
                           (.095, .008)], "brass", 16)
    ell((0, 0, 1.579), .013, "brass", 8, 5)


def ski_trousers(color):
    for s in (-1, 1):
        x = s*.106
        prof = [
            (.102, .092, .097, -.012, s*.116),
            (.118, .099, .102, -.012, s*.116),
            (.156, .096, .099, -.011, s*.115),
            (.184, .09, .093, -.008, s*.113),
            (.225, .092, .092, -.006, s*.111),
            (.333, .082, .096, -.006, x),
            (.367, .087, .103, -.018, x),
            (.393, .085, .10, -.021, x),
            (.427, .091, .109, -.019, x),
            (.466, .09, .104, -.014, x),
            (.56, .096, .109, .001, s*.104),
            (.647, .10, .119, .005, s*.093),
            (.742, .105, .12, .004, s*.084),
            (.801, .103, .112, .004, s*.079)
        ]
        loft(prof, color, 20, .78, .0039, phase=s*.7)
        with pose((s*.116, -.012, 0)):
            hoop((0, 0, .124), .099, .0036, "black rubber", 18, 5, 1.03)
            hoop((0, 0, .166), .093, .002, "charcoal", 18, 4, 1.02)
        spline([(s*.201, -.014, .12), (s*.199, -.017, .242),
                (s*.187, -.034, .381), (s*.196, -.015, .545),
                (s*.191, -.009, .712)], .0027, "webbing", 5, 3)
        # Articulated knee panels and ankle-grade reinforcement.
        spline([(x-.064, -.081, .469), (x, -.125, .482),
                (x+.064, -.081, .469)], .0026, "webbing", 5, 3)
        spline([(x-.062, -.079, .352), (x, -.115, .338),
                (x+.062, -.079, .352)], .0026, "webbing", 5, 3)
        with pose((s*.164, -.074, .208), (0, s*.06, s*.11)):
            rounded_pad((0, 0, 0), (.056, .015, .149), "charcoal", .55, 12)
        for j in range(8):
            z = .139+j*.015
            box((s*.176, -.084, z), (.006, .004, .0033), "matte alloy", 0)
    loft([(.647, .168, .122), (.692, .185, .13),
          (.744, .187, .128), (.799, .179, .12)],
         color, 22, .82, .003)
    hoop((0, 0, .786), .184, .01, "webbing", 22, 6, .69)


def technical_jacket(color, dark, accent, style):
    quilt = style != 2
    base = [
        (.678, .201, .147), (.71, .213, .15),
        (.797, .213, .151), (.889, .203, .147),
        (.978, .205, .148), (1.066, .223, .159),
        (1.15, .241, .16), (1.231, .249, .145),
        (1.288, .217, .126), (1.328, .132, .093)
    ]

    prof = []
    for i in range(len(base)-1):
        z, a, b = base[i]
        zz, aa, bb = base[i+1]
        steps = 4 if quilt else 2
        for j in range(steps):
            t = j/steps
            puff = (.0105 if quilt else .002)*sin(t*pi)**.82
            prof.append((z+(zz-z)*t, a+(aa-a)*t+puff, b+(bb-b)*t+puff))
    prof.append(base[-1])
    loft(prof, color, 32, .88, .0028, phase=style)

    def dims(z):
        for a, b in zip(base, base[1:]):
            if a[0] <= z <= b[0]:
                t = (z-a[0])/(b[0]-a[0])
                q = (.0105 if quilt else .002)*sin(pi*t)**.82
                return a[1]*(1-t)+b[1]*t+q, a[2]*(1-t)+b[2]*t+q
        return base[-1][1], base[-1][2]

    if quilt:
        for z, a, b in base[1:-1]:
            # Channel seams break around a central waterproof zip.
            for s in (-1, 1):
                pts = []
                for j in range(13):
                    t = j/12
                    ang = -.5*pi+.08+1.56*t
                    zz = z+.014*sin(t*pi)*(-1 if style == 1 else 1)
                    pts.append((s*(a+.002)*signed_power(cos(ang), .88),
                                (b+.002)*signed_power(sin(ang), .88), zz))
                tube(pts, .0022, dark, 5)
    else:
        for side in (-1, 1):
            spline([(side*.059, -.112, 1.302),
                    (side*.116, -.144, 1.222),
                    (side*.159, -.128, 1.09),
                    (side*.156, -.107, .925),
                    (side*.168, -.107, .702)], .0035, dark, 5, 4)

    # Shoulder yokes, shaped raglan seams and articulated insulated sleeves.
    for side in (-1, 1):
        spline([(side*.089, -.101, 1.308),
                (side*.141, -.125, 1.264),
                (side*.194, -.103, 1.211),
                (side*.229, -.055, 1.115)],
               .005, dark, 6, 3)

        path = [
            (side*.190, .004, 1.241),
            (side*.245, .001, 1.201),
            (side*.277, -.007, 1.105),
            (side*.299, -.025, 1.001),
            (side*.312, -.042, .917),
            (side*.315, -.057, .824),
            (side*.312, -.075, .73),
            (side*.304, -.084, .662)
        ]
        widths = [.08, .087, .083, .077, .076, .071, .065, .061]
        pp, rr = [], []
        for j in range(len(path)-1):
            a, b = Vector(path[j]), Vector(path[j+1])
            for k in range(4):
                t = k/4
                pp.append(a.lerp(b, t))
                rr.append(widths[j]*(1-t)+widths[j+1]*t+
                          (.007 if quilt else .0025)*sin(t*pi))
        pp.append(Vector(path[-1]))
        rr.append(widths[-1])
        tube(pp, rr, color, 13)

        if quilt:
            for j in range(2, 7):
                with pose(path[j], (0, side*.12, 0)):
                    hoop((0, 0, 0), widths[j]+.0015, .0021, dark, 15, 4)

        spline([(side*.255, -.061, 1.206),
                (side*.289, -.082, 1.119),
                (side*.322, -.098, .999),
                (side*.344, -.117, .852),
                (side*.339, -.124, .688)],
               .003, dark, 5, 3)

        with pose((side*.304, -.084, .662), (0, side*.067, 0)):
            cyl((0, 0, 0), .064, .066, dark, 16, .004)
            hoop((0, 0, -.025), .064, .004, "webbing", 16, 5)
            box((0, -.064, .003), (.075, .011, .029), "webbing", .004)
            snap((side*.022, -.071, .002), .004, "matte alloy")
            for j in range(11):
                t = TAU*j/11
                rod((.059*cos(t), .059*sin(t), -.045),
                    (.059*cos(t), .059*sin(t), -.025), .0019, "fleece", 4)

        # Curved waterproof hand pockets.
        pocket = [(side*.077, -.162, .764),
                  (side*.112, -.143, .813),
                  (side*.151, -.123, .871),
                  (side*.179, -.099, .919)]
        spline(pocket, .0062, dark, 6, 3)
        spline([(x, y-.004, z+.002) for x, y, z in pocket],
               .0018, accent, 5, 3)
        with pose(pocket[-1], (0, side*.39, 0)):
            box((0, -.008, -.011), (.012, .009, .03), "graphite", .002)
            rod((0, -.013, -.02), (0, -.016, -.042), .0028, accent, 5)

        # Underarm contrast insert.
        spline([(side*.22, .026, 1.155),
                (side*.208, .039, 1.017),
                (side*.197, .029, .829),
                (side*.208, .017, .706)], .012, dark, 6, 3)

    # High padded collar with a dark fleece lining.
    loft([(1.287, .139, .101), (1.302, .149, .11),
          (1.351, .143, .11), (1.397, .132, .105),
          (1.411, .127, .099), (1.413, .108, .083),
          (1.395, .104, .08), (1.337, .108, .083)],
         [color, color, color, color, dark, "fleece", "fleece"],
         27, .91, .0029, False)
    hoop((0, 0, 1.408), .123, .005, dark, 27, 6, .79)
    hoop((0, 0, .691), .21, .006, dark, 26, 6, .71)

    # Front zipper, twin tape strips and alternating teeth.
    for side in (-1, 1):
        pts = []
        for i in range(33):
            z = .689+.611*i/32
            a, b = dims(z)
            pts.append((side*.008, -b-.007, z))
        pts.extend([(side*.008, -.116, 1.345), (side*.008, -.109, 1.406)])
        tube(pts, .0068, dark, 6)
    for j in range(48):
        z = .702+j*.01465
        if z < 1.30:
            y = -dims(z)[1]-.014
        else:
            y = -.118+(z-1.30)*.057
        box((.0022*(-1)**j, y, z), (.010, .004, .004), "graphite", 0)
    box((0, -.124, 1.354), (.017, .012, .035), "steel", .003)
    oval_xz((0, -.132, 1.325), .008, .017, .0027, accent, 10, 4)

    # Diagonal chest pocket and lift-pass pocket.
    side = -1 if style != 1 else 1
    spline([(side*.081, -.158, 1.029), (side*.093, -.161, 1.097),
            (side*.111, -.148, 1.178)], .005, dark, 6, 3)
    box((side*.111, -.154, 1.171), (.012, .008, .026), accent, .002)
    with pose((-side*.302, -.101, 1.044), (0, -side*.12, 0)):
        rounded_pad((0, 0, 0), (.073, .022, .117), dark, .53, 12)
        seam_xz((0, -.012, 0), .063, .104, color, .0018, .46, 12)
        rod((-.024, -.014, .033), (.024, -.014, .033), .0028, accent, 5)

    # Hem drawcords.
    for side in (-1, 1):
        spline([(side*.159, -.097, .689), (side*.17, -.116, .652),
                (side*.185, -.113, .676)], .002, "webbing", 5, 3)
        ell((side*.17, -.116, .652), (.006, .005, .009), "graphite", 6, 4)


def wool_scarf():
    for j in range(3):
        pts = []
        for i in range(25):
            t = TAU*i/25
            pts.append((.145*cos(t), .12*sin(t)-.018,
                        1.32+j*.033+.022*cos(t+.3*j)))
        tube(pts, (.031, .038), "camel", 8, True)
    for side in (-1, 1):
        rows = []
        length = .344 if side == -1 else .254
        for j in range(17):
            t = j/16
            z = 1.364-length*t
            x0 = side*(.037+.04*t)+.018*sin(t*5)
            y0 = -.156-.048*sin(t*pi*.74)
            row = []
            for i in range(10):
                u = i/9-.5
                row.append(vert((x0+u*.085, y0+.009*cos(u*16+t*5),
                                 z+.007*sin(u*7+t*5))))
            if rows:
                bridge(rows[-1], row, "wine" if j in (13, 15) else "camel",
                       True, False)
            rows.append(row)
        # Fringe geometry is generated in the same local coordinate system.
        for i in range(10):
            u = i/9-.5
            p = (x0+u*.085, y0+.009*cos(u*16+5), z+.007*sin(u*7+5))
            rod(p, (p[0]+R(-.005, .005), p[1]-.003, p[2]-R(.02, .036)),
                .0019, "camel", 4)


def glove(color, trim):
    rounded_pad((0, .002, .082), (.097, .052, .117), color, .66, 14)
    with pose((0, 0, .021)):
        loft([(-.022, .05, .029), (-.01, .056, .032),
              (.019, .054, .031), (.034, .047, .026)], trim, 14, .68)
    for i, h in enumerate((.069, .087, .094, .08)):
        x = -.034+i*.022
        spline([(x, 0, .117), (x*1.03, -.004, .149),
                (x*1.15, -.014, .117+h)],
               [.0134, .0124, .0092], color, 8, 3)
        ell((x*1.15, -.014, .117+h), (.009, .01, .011), color, 7, 4)
        rod((x, -.013, .131), (x*1.12, -.022, .103+h), .0015, trim, 4)
    spline([(.033, 0, .064), (.053, -.009, .085),
            (.072, -.023, .131)], [.019, .016, .011], color, 7, 3)
    for i in range(3):
        x = -.022+i*.022
        rod((x, -.025, .061), (x, -.025, .113), .0018, trim, 4)
    box((0, -.032, .032), (.09, .012, .021), "webbing", .003)
    buckle((.024, -.041, .032), .023, .023)


# ============================================================================
# DISP_ski | CARVING SKIS, BINDINGS AND POLES
# ============================================================================

SKI_PALETTES = [
    ("ski cream", "ski red", "ski charcoal", "ski gold"),
    ("ski blue", "ski ice", "ski petrol", "ski cream"),
    ("ski charcoal", "ski rust", "ski gold", "ski cream"),
    ("ski moss", "ski sage", "ski cream", "ski charcoal"),
    ("ski red", "ski cream", "ski charcoal", "ski rust")
]


def ski_surface(t):
    # Genuine hourglass sidecut and longitudinal shovel rocker.
    waist = .0425
    end = .059
    tip = .073
    if t < .47:
        w = waist+(end-waist)*((.47-t)/.47)**1.8
    else:
        w = waist+(tip-waist)*((t-.47)/.455)**1.72
    if t > .918:
        u = (t-.918)/.082
        w *= sqrt(max(.002, 1-u**2.65))
    if t < .026:
        w *= .82+.18*sin(t/.026*pi/2)
    y = -.008*sin(pi*t)
    y -= .125*max(0, (t-.846)/.154)**2.15
    y -= .023*max(0, (.071-t)/.071)**2
    thick = .010+.008*exp(-((t-.477)/.214)**2)
    return w, y, thick


def ski_graphic_band(lo, hi, fa, fb, ma, offset, steps=28):
    last = None
    for j in range(steps+1):
        t = lo+(hi-lo)*j/steps
        u = j/steps
        w, y, thick = ski_surface(t)
        left = max(-.936, min(.936, fa(t, u)))
        right = max(-.936, min(.936, fb(t, u)))
        if right < left:
            left, right = right, left
        row = [vert((w*left, y-thick*.5-offset, 1.871*t)),
               vert((w*right, y-thick*.5-offset, 1.871*t))]
        if last:
            bridge(last, row, ma, False, False)
        last = row


def ski_binding():
    # Binding rail, sliding adjustment plate and moulded toe housing.
    box((0, -.020, .877), (.070, .023, .475), "graphite", .005)
    for side in (-1, 1):
        box((side*.026, -.035, .879), (.009, .011, .437), "steel", .002)
    for j in range(12):
        box((0, -.034, .702+j*.032), (.042, .008, .005),
            "black rubber", .001)

    # Front toe cup with independently shaped retaining wings.
    with pose((0, -.043, 1.044)):
        loft([(-.066, .031, .018), (-.055, .042, .027),
              (-.026, .044, .034), (.017, .039, .033),
              (.048, .035, .029), (.061, .026, .022)],
             "black shell", 15, .55)
        rounded_pad((0, -.03, .021), (.054, .031, .061), "graphite", .48, 12)
        for s in (-1, 1):
            with pose((s*.033, -.023, -.038), (0, s*.17, 0)):
                rounded_pad((0, 0, 0), (.026, .047, .074),
                            "black shell", .55, 12)
                box((0, -.022, -.012), (.014, .008, .032), "steel", .002)
                snap((0, -.026, .018), .0052, "matte alloy")
        box((0, -.048, .013), (.022, .006, .029), "matte alloy", .002)
        for z in (-.003, .006, .015):
            box((0, -.052, z), (.016, .003, .002), "black", 0)

    # Heel housing and release lever.
    with pose((0, -.044, .735)):
        loft([(-.064, .029, .019), (-.05, .039, .028),
              (-.015, .041, .042), (.028, .04, .04),
              (.056, .037, .037), (.074, .03, .03)],
             "black shell", 15, .52)
        rounded_pad((0, -.041, .012), (.066, .032, .087), "graphite", .55, 12)
        box((0, -.051, -.046), (.053, .032, .031),
            "black rubber", .005, (.24, 0, 0))
        for j in range(4):
            box((0, -.067, -.05+j*.007), (.047, .004, .003), "grey rubber", 0)
        for s in (-1, 1):
            snap((s*.022, -.057, .026), .005, "steel")
        box((0, -.063, .023), (.023, .004, .015), "steel", .001)
        box((0, -.066, .023), (.016, .003, .007), "black", 0)

    # Hinged metal brakes with black plastic paddles.
    for s in (-1, 1):
        spline([(s*.023, -.039, .817), (s*.047, -.044, .799),
                (s*.058, -.019, .767), (s*.061, .012, .716),
                (s*.064, .03, .673)], .0034, "steel", 6, 3)
        with pose((s*.064, .031, .666), (.23, s*.12, 0)):
            box((0, 0, 0), (.015, .017, .055), "black rubber", .004)
        rod((s*.025, -.029, .83), (s*.038, -.041, .812),
            .0045, "matte alloy", 6)
    box((0, -.041, .83), (.064, .029, .049), "black rubber", .004)


def carving_ski(design, mirror):
    base, col1, col2, col3 = SKI_PALETTES[design]
    # Densely sampled shovel keeps the turned-up tip smooth.
    ts = sorted(set([i/44 for i in range(45)] +
                    [.852+i*.148/14 for i in range(15)]))
    rows = []
    for t in ts:
        w, y, th = ski_surface(t)
        z = t*1.871
        row = [
            vert((-w+.002, y-th*.5, z)),
            vert(( w-.002, y-th*.5, z)),
            vert(( w, y-th*.5+.002, z)),
            vert(( w, y+th*.5-.002, z)),
            vert(( w-.002, y+th*.5, z)),
            vert((-w+.002, y+th*.5, z)),
            vert((-w, y+th*.5-.002, z)),
            vert((-w, y-th*.5+.002, z))
        ]
        if rows:
            old = rows[-1]
            for k, mm in enumerate([base, "steel", "graphite", "steel",
                                    "black rubber", "steel", "graphite", "steel"]):
                a = (k+1) % 8
                face((old[k], old[a], row[a], row[k]), mm, k in (0, 4))
        rows.append(row)
    face(rows[0][::-1], "black rubber")
    face(rows[-1], "steel")

    # Flowing top-sheet graphics are actual fitted surfaces on the ski, not
    # rectangular decals. The two skis of a pair have mirrored compositions.
    def wave(t, u):
        return mirror*(.61*sin(t*6.8+design*.84)+.17*sin(t*13.8+design))

    def edge(t, u):
        return mirror*.945

    def stripe(t, u):
        return .46*sin(t*7.7+design*.64)+.15*cos(t*14+design)

    if design == 0:
        ski_graphic_band(.022, .987,
                         lambda t,u: wave(t,u)-.28,
                         lambda t,u: wave(t,u)+.40, col1, .00055, 46)
        ski_graphic_band(.245, .988,
                         lambda t,u: wave(t,u)+.18,
                         edge, col2, .00095, 37)
        ski_graphic_band(.105, .979,
                         lambda t,u: wave(t,u)-.34,
                         lambda t,u: wave(t,u)-.275, col3, .00125, 40)
    elif design == 1:
        ski_graphic_band(.04, .981, wave, edge, col1, .00055, 46)
        ski_graphic_band(.015, .975,
                         lambda t,u: -.90+.87*sin(t*4.8),
                         lambda t,u: -.52+.87*sin(t*4.8), col2, .00095, 45)
        for shift in (-.54, -.36, .64):
            ski_graphic_band(.54, .973,
                             lambda t,u,k=shift: mirror*(k+.19*sin(t*10)),
                             lambda t,u,k=shift: mirror*(k+.19*sin(t*10)+.046),
                             col3, .00131, 23)
    elif design == 2:
        ski_graphic_band(.009, .993,
                         lambda t,u: mirror*(-.9+1.75*u),
                         lambda t,u: mirror*(-.92+1.75*u+.69*sin(u*pi)),
                         col1, .00055, 46)
        ski_graphic_band(.585, .975,
                         lambda t,u: mirror*(-.93+1.38*u),
                         lambda t,u: mirror*(.05+1.38*u),
                         col2, .00098, 25)
        for j in range(4):
            lo = .18+j*.045
            ski_graphic_band(lo, lo+.056,
                             lambda t,u: -.92+1.7*u,
                             lambda t,u: -.72+1.7*u,
                             col3, .00126, 5)
    elif design == 3:
        ski_graphic_band(.013, .99,
                         lambda t,u: stripe(t,u)-.47,
                         lambda t,u: stripe(t,u)+.47, col1, .00055, 45)
        ski_graphic_band(.08, .983,
                         lambda t,u: mirror*(.04+.24*sin(t*11)),
                         lambda t,u: mirror*(.26+.24*sin(t*11)),
                         col2, .00098, 42)
        ski_graphic_band(.031, .981,
                         lambda t,u: mirror*(.63+.13*cos(t*8)),
                         lambda t,u: mirror*(.76+.13*cos(t*8)),
                         col3, .00129, 42)
    else:
        ski_graphic_band(.015, .99, wave, edge, col2, .00055, 46)
        ski_graphic_band(.125, .985,
                         lambda t,u: wave(t,u)-.57,
                         lambda t,u: wave(t,u)-.13, col1, .00098, 43)
        for j in range(3):
            k = j*.14
            ski_graphic_band(.62, .99,
                             lambda t,u,k=k: -.9+k+.61*u,
                             lambda t,u,k=k: -.84+k+.61*u, col3,
                             .0013, 22)

    # Narrow edge inlays.
    for side in (-1, 1):
        ski_graphic_band(.035, .962,
                         lambda t,u,s=side: s*.912,
                         lambda t,u,s=side: s*.946, "steel", .0015, 32)
    ski_binding()


def ski_rack():
    for z in (.438, 1.497):
        box((0, 1.117, z), (2.79, .093, .063), "dark oak", .005)
        box((0, 1.059, z), (2.81, .034, .028), "black rubber", .004)
        for x in (-1.279, -.69, -.035, .682, 1.282):
            box((x, 1.154, z-.046), (.04, .128, .116), "iron", .005)
            snap((x, 1.045, z), .005, "steel")
    box((0, 1.024, .302), (2.82, .268, .048), "dark oak", .005)
    box((0, .919, .334), (2.83, .039, .05), "oak", .004)
    for x in (-.923, -.47, 0, .46, .913):
        box((x, 1.009, .329), (.326, .122, .013), "black rubber", .002)


def ski_pole(accent):
    # Local Z is the pole shaft; the small plunge tip rests on the rack.
    rod((0, 0, .015), (0, 0, 1.20), .0067, "matte alloy", 8)
    rod((0, 0, .025), (0, 0, .494), .0058, "steel", 7)
    for z, h, radius, ma in [
        (.15, .029, .008, "graphite"), (.49, .115, .0075, accent),
        (.561, .012, .008, "graphite"), (1.065, .04, .009, accent)
    ]:
        cyl((0, 0, z), radius, h, ma, 8, .0008)
    lathe((0, 0, 1.096), [(0, .013), (.013, .019), (.035, .017),
                           (.066, .02), (.093, .018), (.121, .02),
                           (.153, .019), (.174, .024), (.187, .021)],
          "black rubber", 12)
    for j in range(5):
        hoop((0, 0, 1.13+j*.022), .019, .002, "graphite", 10, 4)
    cyl((0, 0, 1.283), .022, .012, accent, 10)
    spline([(.009, 0, 1.268), (.034, -.009, 1.259),
            (.073, -.012, 1.194), (.083, -.012, 1.099),
            (.06, -.015, 1.061), (.029, -.018, 1.11),
            (.007, -.01, 1.213)], .0054, "webbing", 6, 3)
    buckle((.035, -.018, 1.126), .021, .022)
    hoop((0, 0, .085), .047, .004, "black rubber", 16, 5)
    for j in range(6):
        a = TAU*j/6
        rod((0, 0, .085), (.047*cos(a), .047*sin(a), .085),
            .0025, "graphite", 4)
    lathe((0, 0, 0), [(0, .001), (.039, .006), (.064, .007)], "steel", 8)


# ============================================================================
# SKI BOOTS, HELMETS, GOGGLES AND CLIMBING SKINS
# ============================================================================

def ski_boot(shell, trim, side):
    # The foot points toward negative Y. Separate continuous surfaces overlap
    # at the instep and pivot on a real riveted cuff.
    sole_prof = [
        (.009, .069, .148, -.045),
        (.015, .076, .154, -.045),
        (.031, .077, .155, -.045),
        (.042, .073, .15, -.045)
    ]
    loft(sole_prof, "black rubber", 22, .59)
    # Replaceable heel and toe interface blocks and ground-contact tread.
    for y, size in [(-.156, (.133, .087, .027)), (.065, (.131, .079, .027))]:
        with pose((0, y, .026)):
            rounded_pad((0, 0, 0), size, "grey rubber", .43, 14)
    for j in range(7):
        y = -.173+j*.043
        for s in (-1, 1):
            box((s*.039, y, .008), (.048, .024, .015),
                "black rubber", .002, (0, 0, s*.18))
    for s in (-1, 1):
        box((s*.072, -.045, .029), (.01, .136, .017), "graphite", .003)

    # Lower, injection-moulded continuously curved shell.
    loft([
        (.033, .067, .135, -.042),
        (.041, .074, .148, -.045),
        (.054, .076, .148, -.046),
        (.072, .078, .143, -.044),
        (.088, .078, .133, -.039),
        (.101, .076, .119, -.030),
        (.116, .074, .099, -.014),
        (.137, .072, .085, -.002),
        (.159, .071, .073, .007),
        (.18, .07, .067, .011),
        (.205, .067, .066, .015)
    ], shell, 26, .77)

    # Overlapping forefoot flaps.
    for s in (-1, 1):
        rows = []
        for j in range(9):
            t = j/8
            y = -.173+.16*t
            z = .080+.085*t**1.7
            row = []
            for i in range(8):
                u = i/7
                x = s*(.064-.069*u)
                zz = z+.016*sin(u*pi*.75)-.018*(1-u)**2
                row.append(vert((x, y+.009*sin(u*pi), zz+.004*(s*side > 0))))
            if rows:
                bridge(rows[-1], row, shell, True, False)
            rows.append(row)
        spline([(s*.058, -.172, .065), (s*.068, -.145, .082),
                (s*.07, -.096, .105), (s*.065, -.042, .149),
                (s*.058, -.01, .185)], .004, trim, 5, 3)

    # Hinged outer cuff, slightly raked toward the shin.
    loft([
        (.144, .068, .069, .011),
        (.157, .079, .079, .012),
        (.178, .083, .081, .013),
        (.205, .082, .079, .011),
        (.238, .081, .078, .006),
        (.265, .083, .078, .002),
        (.295, .085, .08, -.003),
        (.318, .086, .082, -.007),
        (.331, .082, .078, -.011),
        (.334, .073, .069, -.011)
    ], shell, 24, .79)
    # Soft inner boot, padded tongue and hollow top opening.
    loft([
        (.295, .069, .069, -.009),
        (.325, .077, .073, -.012),
        (.349, .076, .071, -.016),
        (.365, .072, .067, -.017),
        (.369, .057, .051, -.017),
        (.358, .052, .049, -.017),
        (.32, .049, .046, -.012)
    ], ["fleece", "fleece", "fleece", "fleece", "black", "black"],
       22, .83)
    cyl((0, -.017, .345), .051, .003, "black", 18, 0, .91)
    with pose((0, -.067, .27), (.14, 0, 0)):
        rounded_pad((0, 0, 0), (.084, .043, .169), trim, .62, 16)
    spline([(-.043, -.091, .218), (-.048, -.09, .269),
            (-.046, -.092, .321), (-.035, -.082, .35)],
           .004, "black rubber", 5, 3)

    # Spine reinforcement and cuff adjustment tabs.
    for s in (-1, 1):
        spline([(s*.05, .059, .116), (s*.061, .071, .185),
                (s*.068, .063, .247), (s*.068, .048, .317)],
               .007, trim, 6, 3)
        with pose((s*.082, .004, .175), (0, pi/2, 0)):
            cyl((0, 0, 0), .022, .008, "graphite", 12)
            cyl((0, 0, .004*s), .012, .01, "steel", 10)
            cyl((0, 0, .01*s), .005, .004, "iron", 8, 0)

    # Four discrete buckle mechanisms: two across the instep, two on the cuff.
    for j, (y, z, pitch) in enumerate([
        (-.147, .098, .31), (-.095, .124, .52),
        (-.08, .211, 1.31), (-.087, .267, 1.39)
    ]):
        with pose((0, y, z), (pitch, 0, 0)):
            # Local cross-shin ladder, catch and overcentre lever.
            spline([(-.062, 0, -.013), (-.038, -.002, .002),
                    (0, 0, .008), (.037, 0, .003), (.062, 0, -.012)],
                   .0058, "graphite", 6, 2)
            box((-side*.038, -.001, .009), (.049, .018, .008),
                "steel", .002)
            for k in range(4):
                box((-side*(.019+k*.009), -.002, .015),
                    (.003, .02, .006), "matte alloy", .001)
            with pose((side*.028, 0, .017), (0, side*.13, 0)):
                box((0, 0, 0), (.055, .023, .011), "steel", .003)
                box((side*.007, 0, .006), (.031, .012, .004), trim, .001)
            for x in (-.051, .051):
                cyl((x, 0, .011), .005, .007, "graphite", 7, 0)
            rod((-side*.02, -.01, .019), (side*.016, -.01, .022),
                .0028, "chrome", 5)

    # Wide power strap wrapped around the top of the shin.
    loft([(.294, .087, .082, -.004), (.298, .09, .085, -.006),
          (.326, .088, .084, -.009), (.33, .083, .078, -.01)],
         trim, 22, .81)
    with pose((side*.031, -.09, .31)):
        box((0, 0, 0), (.086, .011, .027), "webbing", .003)
        buckle((side*.023, -.009, 0), .025, .029)
    # Toe and heel binding lips.
    box((0, -.194, .043), (.114, .018, .018), shell, .004)
    box((0, .102, .044), (.116, .019, .02), shell, .004)


def helmet_stand(height):
    lathe((0, 0, 0), [(0, .105), (.011, .117), (.023, .112),
                       (.035, .075), (.052, .048), (.072, .031),
                       (.10, .022), (height*.55, .018),
                       (height-.044, .02), (height-.027, .039),
                       (height-.012, .076), (height, .081)],
          "walnut", 18)
    hoop((0, 0, .056), .043, .004, "brass", 16, 5)
    hoop((0, 0, height-.018), .066, .004, "brass", 16, 5)


def helmet(shell, lens, band):
    # Two-layer sculpted shell, low at the back and cut away at the brow.
    rings = []
    for j in range(12):
        u = j/11
        phi = -.24+u*(pi/2+.24)
        row = []
        for i in range(28):
            t = TAU*i/28
            front = max(0, -sin(t))
            x = .149*cos(phi)*cos(t)
            y = .166*cos(phi)*sin(t)
            z = .101+.155*sin(phi)+.043*front**2*(1-u)**2
            row.append(vert((x, y, z)))
        if rings:
            bridge(rings[-1], row, shell)
        else:
            face(row[::-1], "black rubber")
        rings.append(row)
    face(rings[-1], shell)
    pts = []
    for i in range(28):
        t = TAU*i/28
        pts.append((.146*cos(t), .163*sin(t),
                    .065+.043*max(0, -sin(t))**2))
    tube(pts, .0068, "black rubber", 7, True)

    for s in (-1, 1):
        with pose((s*.133, -.002, .063), (0, s*.115, 0)):
            ell((0, 0, 0), (.029, .079, .074), "fleece", 12, 7)
            ell((s*.017, 0, .001), (.015, .059, .058), band, 11, 6)
        # Crown vents.
        for k in range(3):
            x = s*(.032+.032*k)
            y = .015+.015*k
            z = .101+.155*sqrt(max(.01, 1-(x/.149)**2-(y/.166)**2))
            with pose((x, y, z+.001), (0, s*.27, 0)):
                ell((0, 0, 0), (.008, .04-.004*k, .004),
                    "black rubber", 9, 5)
        spline([(s*.128, -.009, .049), (s*.123, -.042, .004),
                (s*.086, -.078, -.02), (s*.013, -.088, -.019)],
               .006, "webbing", 5, 3)

    # Elastic strap follows the outer helmet.
    strap = []
    for i in range(25):
        t = -.26+3.66*i/24
        strap.append((.152*cos(t), .17*sin(t), .12+.009*cos(2*t)))
    ribbon(strap, .039, band, (0, 0, 1), .004)
    for dz in (-.014, .014):
        tube([(x*1.008, y*1.008, z+dz) for x, y, z in strap],
             .002, "ivory", 4)

    # Curved one-piece goggle lens with a nose notch.
    rows = []
    for j in range(7):
        v = j/6
        row = []
        for i in range(23):
            u = (i/22-.5)*2
            x = .137*u
            y = -.175+.054*u*u-.012*sin(v*pi)
            low = .058+.029*exp(-(u/.20)**2)+.012*u*u
            high = .154-.018*u*u
            z = low+(high-low)*v
            row.append(vert((x, y, z)))
        if rows:
            bridge(rows[-1], row, lens, True, False)
        rows.append(row)
    perimeter = []
    for i in range(23):
        u = i/11-1
        perimeter.append((.137*u, -.175+.054*u*u,
                          .058+.029*exp(-(u/.20)**2)+.012*u*u))
    for i in range(22, -1, -1):
        u = i/11-1
        perimeter.append((.137*u, -.175+.054*u*u, .154-.018*u*u))
    tube(perimeter, .0083, "black rubber", 7, True)
    for s in (-1, 1):
        with pose((s*.136, -.124, .11), (0, 0, s*.36)):
            box((0, 0, 0), (.025, .028, .066), band, .008)


def climbing_skins():
    # A roll of mohair climbing skins, the fabric backing and the pile expressed
    # as two continuous ribbons in a spiral.
    for j in range(2):
        with pose((0, j*.023, .098), (pi/2, 0, j*.12)):
            pts = []
            for i in range(106):
                t = i/105
                a = t*TAU*6.1
                rad = .023+.071*t
                pts.append((rad*cos(a), rad*sin(a), 0))
            ribbon(pts, .068, "skin plush", (0, 0, 1), .006)
            tube([(x, y, -.034) for x, y, z in pts], .0022,
                 "dark leather", 4)
    ribbon([(.083, -.03, .103), (.098, -.034, .06),
            (.087, -.043, .019), (.056, -.066, .009),
            (-.035, -.084, .009)], .057, "skin plush", (1, 0, 0), .006)
    oval_xz((-.05, -.088, .013), .034, .014, .0035, "steel", 12, 5)
    ribbon([(-.104, -.028, .101), (-.073, -.055, .168),
            (0, -.057, .194), (.077, -.053, .164),
            (.105, -.026, .098)], .016, "webbing", (0, 1, 0), .003)


# ============================================================================
# BUILD THE SKI SHOP
# ============================================================================

C = collections["ski"]

put(architecture, args=("ski",),
    name="Ski | recessed oak stage and weathered larch boarding")
put(ski_rack, name="Solid oak ski rack with rubber rests")
put(snow_patch, name="Cotton snow drift across the stage")

# Five linked pairs with unique surface designs and complementary graphics.
ski_layout = [
    (-.899, -.078, .981, 0),
    (-.456, -.039, 1.024, 1),
    (0, .003, 1.045, 2),
    (.454, .041, 1.016, 3),
    (.897, .076, .99, 4)
]

for x, fan, scale, design in ski_layout:
    for side in (-1, 1):
        xx = x+side*.079
        ang = fan+side*.008
        put(carving_ski, (xx, 1.018+side*.012, .339),
            (-.012, ang, side*.022), (1., 1., scale),
            (design, side),
            name="Carving ski | matched pair %02d | %s" %
                 (design+1, "left" if side < 0 else "right"))

# Pole tips sit in the same rack. Pairs are grouped between the skis.
for i, (x, fan, color) in enumerate([
    (-1.105, -.079, "red shell"), (-.683, -.051, "blue shell"),
    (-.231, -.012, "orange shell"), (.224, .023, "ivory shell"),
    (.673, .047, "red shell"), (1.113, .085, "graphite")
]):
    for side in (-1, 1):
        put(ski_pole, (x+side*.022, .901+side*.014, .341),
            (-.035, fan+side*.024, side*.17),
            (1, 1, R(.988, 1.075)), (color,),
            name="Alpine pole pair %02d | grip, strap and snow basket" % (i+1))

# Two fully dressed, headless tailoring forms bookend the ski fan.
for x, y, rot, scale, cloth, dark, accent, trousers, style in [
    (-1.236, .685, -.151, 1.12, "red", "red dark",
     "red light", "trouser", 0),
    (1.232, .684, .143, 1.145, "petrol", "petrol dark",
     "petrol light", "trouser grey", 1)
]:
    loc = (x, y, .282)
    rr = (0, 0, rot)
    put(dummy_base, loc, rr, scale, name="Headless linen form on turned walnut base")
    put(ski_trousers, loc, rr, scale, (trousers,),
        name="Articulated ski trousers with reinforced cuffs")
    put(technical_jacket, loc, rr, scale, (cloth, dark, accent, style),
        name="Insulated ski jacket | " + cloth + " | collar, seams and zippers")

# Three staggered natural birch display plinths.
boot_displays = [
    (-.763, .395, .119, .235, "ivory shell", "graphite", -.085),
    (.003, .463, .246, .258, "red shell", "black shell", .046),
    (.763, .397, .147, .239, "blue shell", "ivory shell", .092)
]
for i, (x, y, h, radius, shell, trim, angle) in enumerate(boot_displays):
    put(log_riser, (x, y, .28), (0, 0, R(-.12, .12)), 1,
        (h, radius, True), name="Birch ski boot pedestal %02d" % (i+1))
    for side in (-1, 1):
        put(ski_boot, (x+side*.09, y+.009+side*.018, .288+h),
            (0, 0, angle+side*.137), R(.955, 1.016),
            (shell, trim, side),
            name="Four-buckle alpine boot | pair %02d | %s" %
                 (i+1, "left" if side < 0 else "right"))

# Turned display stands lift the goggles clear of the foreground.
for i, (x, y, h, sh, lens, band, rot) in enumerate([
    (-1.324, .29, .261, "black shell", "amber lens", "red", -.13),
    (1.329, .295, .294, "ivory shell", "ice lens", "petrol", .17)
]):
    put(helmet_stand, (x, y, .28), args=(h,),
        name="Turned walnut helmet stand")
    put(helmet, (x, y, .28+h-.027), (0, 0, rot),
        .93, (sh, lens, band), name="Ski helmet with curved mirrored goggles")

put(climbing_skins, (-.378, .251, .297), (0, 0, -.18), .95,
    name="Coiled mohair touring skins with steel tip loops")

for i in range(2):
    put(glove, (.317+i*.106, .189, .327+i*.013),
        (-1.31, .1, -.29+i*.21), .95,
        ("charcoal", "petrol"), name="Insulated ski glove")

for i, (x, y, z, ang, length) in enumerate([
    (-1.52, .182, .302, .17, .259),
    (-1.08, .22, .298, 2.79, .249),
    (-.56, .162, .3, -.18, .202),
    (.12, .187, .306, .23, .225),
    (.994, .177, .3, 2.92, .238),
    (1.512, .174, .297, 2.86, .238),
    (-1.44, .964, .306, -.35, .283),
    (1.25, .878, .304, .15, .244)
]):
    put(fir_spray, (x, y, z), (R(-.28, .28), R(-.12, .12), ang),
        args=(length, True), name="Snow-dusted silver fir spray")

for i in range(2):
    put(fairy_wire, (0, .315+i*.123, 2.351-i*.005),
        args=(3.093, .071+i*.056, 0, 34-i*7, i*1.7),
        name="Fine suspended copper wire with warm pin lights")

lighting(False)


# ============================================================================
# DISP_sport | BACKPACKS, LADDER AND DISPLAY FURNITURE
# ============================================================================

def wooden_ladder():
    # A slightly splayed hand-made ash ladder.
    for s in (-1, 1):
        spline([(s*.266, 0, 0), (s*.257, 0, .441),
                (s*.247, 0, 1.013), (s*.236, 0, 1.56),
                (s*.229, 0, 1.937)],
               [.031, .031, .029, .028, .027], "ash", 10, 3)
        with pose((s*.265, 0, .03), (0, -s*.02, 0)):
            cyl((0, 0, 0), .033, .062, "iron", 10)
    for j in range(8):
        z = .167+j*.234
        w = .264-.035*z/1.94
        rod((-w-.013, 0, z), (w+.013, 0, z), .022, "pine", 10)
        for s in (-1, 1):
            snap((s*w, -.027, z), .006, "iron")
    for s in (-1, 1):
        rod((s*.229, 0, 1.872), (s*.229, .088, 1.872), .009, "iron")


def backpack(color, dark, accent, variant):
    # Technical alpine pack assembled as a number of overlapping padded shells.
    # Local bottom z=0, front at negative Y.
    loft([
        (.014, .122, .086, .01),
        (.027, .151, .112, .006),
        (.055, .175, .126, .002),
        (.112, .181, .128, .004),
        (.199, .178, .128, .003),
        (.283, .17, .124, .002),
        (.37, .182, .126, .003),
        (.457, .186, .122, .008),
        (.518, .174, .112, .012),
        (.567, .155, .099, .015),
        (.593, .124, .089, .019)
    ], color, 26, .65, .0044, phase=variant)
    rounded_pad((0, .095, .294), (.309, .076, .529), "fleece", .49, 19)
    rounded_pad((0, -.001, .052), (.354, .253, .097), dark, .53, 19)

    # Expandable top cinch and padded storm lid, with overhanging front edge.
    loft([(.528, .145, .106), (.571, .158, .108),
          (.597, .143, .098), (.62, .105, .08)],
         dark, 20, .71, .005)
    with pose((0, -.015, .578), (-.091, .02*(variant-1), 0)):
        rounded_pad((0, 0, 0), (.403, .286, .13), color, .49, 24)
        rounded_pad((0, -.109, -.024), (.351, .077, .09), dark, .56, 18)
        seam_xz((0, -.148, -.021), .33, .064, accent, .0029, .42, 20)
        spline([(-.137, -.092, .046), (-.063, -.119, .058),
                (.043, -.125, .06), (.141, -.091, .045)],
               .0042, dark, 6, 3)
        box((.128, -.111, .048), (.021, .01, .012), "matte alloy", .002)
        rod((.135, -.115, .047), (.157, -.117, .034), .0025, accent, 5)

    # Large, convex front shovel pocket and twin zipper seam.
    with pose((0, -.106, .269), (-.039, 0, 0)):
        rounded_pad((0, 0, 0), (.276, .115, .358), color, .57, 22)
        rounded_pad((0, -.035, -.086), (.252, .056, .159), dark, .58, 17)
        seam_xz((0, -.058, 0), .253, .332, dark, .004, .54, 24)
        seam_xz((0, -.061, 0), .239, .319, accent, .0015, .54, 24)

    for s in (-1, 1):
        # Padded shoulder harness, visible beyond the sides.
        spline([(s*.077, .068, .574), (s*.14, .122, .521),
                (s*.196, .119, .423), (s*.199, .103, .301),
                (s*.184, .069, .203), (s*.143, .062, .102)],
               [.029, .039, .042, .038, .031, .024], dark, 10, 4)
        spline([(s*.081, .085, .569), (s*.139, .145, .51),
                (s*.195, .15, .419), (s*.195, .134, .307)],
               .0043, accent, 5, 3)

        # Contoured side pouch with elasticated rim.
        with pose((s*.173, -.009, .201), (0, s*.084, 0)):
            loft([(-.13, .036, .075), (-.117, .054, .091),
                  (-.07, .059, .096), (.047, .055, .09),
                  (.096, .05, .087), (.111, .054, .09),
                  (.122, .047, .08)], dark, 16, .72, .0029)
            hoop((0, 0, .112), .052, .005, accent, 16, 5, 1.73)
            for j in range(5):
                z = -.082+j*.037
                spline([(s*.035, -.079, z), (s*.054, 0, z+.015),
                        (s*.033, .076, z)], .0019, color, 4, 2)

        # Main vertical compression webbing and quick release catches.
        x = s*.112
        ribbon([(x*.93, -.074, .611), (x, -.145, .577),
                (x, -.164, .502), (x*.95, -.158, .448),
                (x*.93, -.164, .389)], .027, "webbing", (1, 0, 0), .004)
        buckle((x, -.169, .451), .035, .045)
        ribbon([(x, -.17, .439), (x+.006*s, -.177, .393),
                (x-.002*s, -.176, .351)], .022, "webbing", (1, 0, 0), .003)
        box((x-.002*s, -.176, .353), (.024, .006, .014), "graphite", .001)

        # Side compression straps wrap over the pocket to the back panel.
        for j, z in enumerate((.157, .357)):
            ribbon([(s*.122, -.105, z-.018), (s*.169, -.104, z),
                    (s*.213, -.072, z+.009), (s*.225, .006, z+.01),
                    (s*.19, .079, z+.019)], .021, "webbing",
                   (0, 0, 1), .003)
            with pose((s*.181, -.1, z+.002), (0, 0, s*.46)):
                buckle((0, 0, 0), .027, .032)

        # Waist belt wings, soft lumbar pads and loose tails.
        spline([(s*.1, .055, .111), (s*.173, .038, .099),
                (s*.224, .013, .084), (s*.255, -.023, .071)],
               [.032, .038, .034, .023], dark, 10, 3)
        ribbon([(s*.232, -.018, .079), (s*.254, -.049, .059),
                (s*.244, -.075, .031)], .029, "webbing", (0, 0, 1), .004)
        buckle((s*.251, -.056, .051), .033, .031)

        # Lower tool loops.
        spline([(s*.093, -.118, .108), (s*.114, -.148, .064),
                (s*.093, -.144, .034), (s*.068, -.129, .081)],
               .0054, "webbing", 6, 3)

    # Elastic shock-cord lattice on front.
    for j in range(4):
        z = .168+j*.049
        for s in (-1, 1):
            ell((s*.09, -.169, z), (.006, .005, .008), "graphite", 6, 4)
        if j < 3:
            rod((-.089, -.174, z), (.089, -.174, z+.049),
                .0021, accent, 5)
            rod((.089, -.175, z), (-.089, -.175, z+.049),
                .0021, accent, 5)

    # Top grab loop, carry handle and stitched central tab.
    spline([(-.057, .031, .612), (-.063, .028, .665),
            (-.034, .025, .684), (.036, .025, .684),
            (.063, .028, .664), (.057, .031, .612)],
           .011, "webbing", 7, 3)
    box((0, -.164, .366), (.045, .013, .055), dark, .004)
    rod((-.012, -.172, .349), (.012, -.172, .382), .0018, accent, 4)
    rod((-.012, -.173, .382), (.012, -.173, .349), .0018, accent, 4)


def pack_hook():
    spline([(0, .119, .058), (0, .016, .058),
            (0, -.035, .034), (0, -.025, -.006),
            (0, .002, -.013)], .007, "iron", 7, 3)


def wooden_crate():
    for side in (-1, 1):
        for j in range(3):
            z = .043+j*.08
            box((0, side*.162, z), (.566, .024, .069), "crate", .0035)
            box((side*.271, 0, z), (.026, .304, .069), "crate", .0035)
        for x in (-.244, .244):
            box((x, side*.141, .121), (.037, .036, .243), "pine V", .003)
            for z in (.043, .198):
                ell((x, side*.177, z), (.004, .0025, .004), "iron", 6, 3)
    for j in range(4):
        box((0, -.111+j*.074, .014), (.536, .072, .023), "pine", .002)
    for side in (-1, 1):
        box((0, side*.163, .243), (.579, .032, .029), "pine", .004)
        box((side*.271, 0, .243), (.032, .309, .029), "pine", .004)


# ============================================================================
# CLIMBING ROPES, ICE AXES, CRAMPONS AND SNOWSHOES
# ============================================================================

def climbing_rope(color, binding, variant):
    # An actual continuous rope running around a succession of slightly
    # different loops. A narrow waist is cinched by a separate lashing.
    turns = 15
    steps = 34
    path = []
    for i in range(turns*steps+1):
        t = i/steps
        a = TAU*t
        j = t/turns
        rx = .166+.018*sin(t*1.28+variant)+.018*(j-.5)
        rz = .256+.021*cos(t*1.59)+.012*sin(t*.48+variant)
        waist = .39+.61*abs(sin(a))**.87
        x = rx*cos(a)*waist+.004*sin(3*a+t*.13)
        y = .058*(j-.5)+.015*sin(a+t*1.7)+.012*sin(t*.47)
        z = rz*sin(a)+.009*sin(t*.51+variant)
        path.append((x, y, z))
    tube(path, .00615, color, 6)
    # Occasional contrasting woven flecks are modelled on the outer turns.
    for i in range(22):
        a = TAU*(i+.25)/22
        t = 4+(i % 7)
        idx = int((t+a/TAU)*steps)
        if idx+1 < len(path):
            a0 = Vector(path[idx])
            a1 = Vector(path[idx+1])
            q = a0.lerp(a1, .28)
            q2 = a0.lerp(a1, .52)
            q.y -= .0059
            q2.y -= .0059
            rod(q, q2, .0014, binding, 4)

    # Seven tight waist turns around the bundle.
    for j in range(7):
        z = -.031+j*.0105
        pts = []
        for i in range(20):
            a = TAU*i/20
            pts.append((.085*cos(a), .061*sin(a), z+.003*cos(a)))
        tube(pts, .0055, binding, 6, True)
    spline([(.071, -.041, .02), (.073, -.067, -.005),
            (.043, -.079, -.042), (.039, -.063, -.116),
            (.067, -.063, -.166)], .006, binding, 6, 4)
    spline([(-.069, -.033, .025), (-.045, -.066, .006),
            (-.018, -.068, -.015), (.032, -.068, -.016)],
           .006, binding, 6, 3)
    # Small hanging sling behind the top of the coil.
    spline([(-.048, .018, .223), (-.033, .022, .269),
            (0, .025, .294), (.033, .024, .269),
            (.048, .018, .223)], .0065, "webbing", 6, 3)


def ice_axe(handle):
    # Slightly bowed forged shaft, pick, serrations and adze.
    spline([(0, 0, -.338), (.008, 0, -.223),
            (.015, 0, -.066), (.017, 0, .091),
            (.015, 0, .214), (0, 0, .294)],
           [.011, .013, .014, .014, .014, .012], handle, 10, 4)
    for j in range(9):
        z = -.307+j*.016
        hoop((.004+.005*j/9, 0, z), .014, .0027,
             "black rubber", 10, 4, .92)
    lathe((0, 0, -.385), [(0, .001), (.047, .012), (.065, .014)],
          "steel", 9)
    rounded_pad((0, 0, .294), (.075, .039, .065), "graphite", .49, 12)
    pts = [(-.018, .31), (-.057, .326), (-.114, .33), (-.168, .316),
           (-.221, .284), (-.244, .265), (-.202, .274), (-.16, .288),
           (-.12, .294), (-.076, .289), (-.032, .279)]
    poly_xz(pts, .016, "steel")
    for j in range(6):
        x = -.073-j*.024
        z = .286-.001*j-.0012*j*j
        poly_xz([(x, z+.008), (x-.019, z+.006), (x-.015, z-.008)],
                .017, "steel")
    with pose((.024, 0, .303), (0, 0, 0)):
        poly_xz([(0, -.014), (.057, -.022), (.12, -.015),
                 (.137, .003), (.083, .025), (.026, .019)],
                .039, "matte alloy")
    box((.147, 0, .302), (.035, .082, .012), "steel", .003, (0, -.23, 0))
    snap((0, -.025, .3), .011, "steel")
    oval_xz((.014, -.003, .167), .034, .063, .0055, "webbing", 14, 5)
    spline([(.006, 0, .226), (.045, .021, .179),
            (.064, .031, .067), (.058, .034, -.031)],
           .0042, "webbing", 5, 3)


def crampon():
    # Articulated front and heel platforms with true projecting teeth.
    for j, (z, w, h) in enumerate([(-.087, .106, .109), (.076, .131, .14)]):
        seam_xz((0, 0, z), w, h, "steel", .0075, .43, 14)
        for side in (-1, 1):
            rod((side*w*.36, 0, z-h*.39),
                (side*w*.36, 0, z+h*.39), .005, "matte alloy", 5)
            for k in (-1, 1):
                x = side*w*.5
                zz = z+k*h*.33
                with pose((x, 0, zz), (0, 0, 0)):
                    a = vert((0, -.008, -.015))
                    b = vert((0, -.008, .015))
                    c = vert((side*.022, -.042, -.009))
                    d = vert((0, .006, -.015))
                    e = vert((0, .006, .015))
                    face((a, b, c), "steel")
                    face((d, c, e), "matte alloy")
                    face((a, c, d), "steel")
                    face((b, e, c), "steel")
        rod((-w*.48, 0, z), (w*.48, 0, z), .005, "steel", 6)
    box((0, 0, -.006), (.031, .013, .158), "matte alloy", .002)
    for i in range(6):
        snap((0, -.008, -.06+.021*i), .0035, "iron")
    for s in (-1, 1):
        poly_xz([(s*.022, .134), (s*.053, .135),
                 (s*.062, .199), (s*.048, .177)],
                .014, "steel")
        spline([(s*.057, 0, .047), (s*.065, -.058, .038),
                (s*.047, -.087, .133), (s*.02, -.077, .137)],
               .005, "orange shell", 6, 3)
    ribbon([(-.049, -.014, -.117), (-.06, -.03, -.071),
            (0, -.069, -.035), (.06, -.028, -.071),
            (.049, -.015, -.117)], .019, "webbing", (0, 0, 1), .003)
    buckle((.021, -.071, -.044), .024, .03)


def snowshoe(frame, web):
    # Traditional elongated aluminium frame with a tapered tail.
    outline = [
        (0, 0, -.39), (-.067, 0, -.349), (-.108, 0, -.24),
        (-.124, 0, -.099), (-.128, 0, .083), (-.124, -.009, .224),
        (-.101, -.035, .337), (-.053, -.064, .389),
        (0, -.069, .404), (.053, -.064, .389),
        (.101, -.035, .337), (.124, -.009, .224),
        (.128, 0, .083), (.124, 0, -.099), (.108, 0, -.24),
        (.067, 0, -.349)
    ]
    spline(outline, .0115, frame, 8, 3, True)

    def width(z):
        if z < -.24:
            return .107*sqrt(max(.06, (z+.39)/.15))
        if z < .225:
            return .119-.012*max(0, (-z-.09)/.15)
        return .116*sqrt(max(.04, 1-((z-.221)/.18)**2))

    def depth(z):
        return -.065*max(0, (z-.18)/.224)**2

    for j in range(17):
        z = -.321+j*.04
        w = width(z)
        y = depth(z)
        rod((-w, y, z), (w, y, z), .0037, web, 5)
        for s in (-1, 1):
            with pose((s*w, y, z)):
                box((0, 0, 0), (.019, .019, .014), web, .003)
    for j in range(10):
        t = -1+2*j/9
        pts = []
        for k in range(18):
            z = -.329+k*.039
            w = width(z)
            pts.append((t*w, depth(z)+.002*sin(k*pi*.5+j), z))
        tube(pts, .0028, web, 5)

    for z in (-.19, .116):
        rod((-.121, 0, z), (.121, 0, z), .008, "graphite", 7)

    # Hinged footplate, crampon rails and ratchet straps.
    rounded_pad((0, -.014, -.018), (.152, .041, .284), "graphite", .44, 16)
    for s in (-1, 1):
        box((s*.058, -.039, -.024), (.016, .013, .231), "matte alloy", .003)
        for j in range(5):
            z = -.11+j*.043
            box((s*.065, -.049, z), (.014, .017, .017), "steel", .002)
    for z in (-.077, .04, .103):
        ribbon([(-.074, -.024, z), (-.081, -.049, z),
                (-.055, -.076, z), (0, -.086, z),
                (.055, -.076, z), (.081, -.049, z), (.074, -.024, z)],
               .026, "webbing", (0, 0, 1), .004)
        buckle((.044, -.079, z), .031, .03)
    spline([(-.061, -.038, -.108), (-.079, -.068, -.169),
            (0, -.078, -.198), (.079, -.068, -.169),
            (.061, -.038, -.108)], .008, "black rubber", 6, 3)


def traditional_sledge():
    # Upright sledge, runners continuing through their steam-bent horns.
    for s in (-1, 1):
        x = s*.187
        spline([(x, 0, 0), (x, 0, .683), (x, -.012, .894),
                (x, -.051, 1.019), (x, -.137, 1.086),
                (x, -.226, 1.067), (x, -.251, .997)],
               .022, "ash", 9, 4)
        spline([(x, .014, 0), (x, .014, .691),
                (x, .004, .893), (x, -.038, 1.011),
                (x, -.111, 1.071)], .006, "steel", 6, 3)
        for z in (.14, .456, .793):
            rod((x, 0, z), (x, -.121, z), .017, "oak", 7)
            snap((x, -.138, z), .0065, "steel")
        spline([(x, -.012, .183), (x, -.061, .27),
                (x, -.12, .324)], .008, "iron", 6, 3)
    for j in range(5):
        box((-.148+j*.074, -.132, .476), (.065, .033, .854), "pine V", .009)
        for z in (.133, .445, .812):
            snap((-.148+j*.074, -.15, z), .004, "iron")
    for z in (.127, .45, .796):
        box((0, -.102, z), (.413, .037, .043), "oak", .005)
    spline([(-.187, -.247, 1.008), (-.274, -.281, .829),
            (-.19, -.288, .676), (.022, -.279, .646),
            (.178, -.265, .793), (.187, -.247, 1.008)],
           .0065, "rope cream", 6, 4)


def walking_stick():
    spline([(0, 0, .028), (.004, .002, .272), (-.003, 0, .584),
            (.008, 0, .928), (.009, 0, 1.231)],
           [.008, .011, .012, .013, .015], "ash", 9, 4)
    lathe((0, 0, 0), [(0, .002), (.019, .009), (.072, .011)],
          "steel", 9)
    for z in (.087, .932, 1.085):
        cyl((.005, 0, z), .015, .017, "brass", 10)
    lathe((.009, 0, 1.087), [(0, .018), (.02, .023),
                              (.084, .025), (.14, .027),
                              (.167, .035), (.181, .026)],
          "leather", 12)
    ell((.009, 0, 1.275), (.04, .034, .031), "walnut", 11, 6)
    spline([(.011, -.012, 1.239), (.068, -.024, 1.193),
            (.088, -.025, 1.113), (.063, -.029, 1.037),
            (.031, -.024, 1.054), (.013, -.014, 1.17)],
           .006, "leather", 6, 3)
    buckle((.047, -.032, 1.069), .023, .027, "brass", "leather")


# ============================================================================
# HIKING FOOTWEAR AND SMALL EQUIPMENT
# ============================================================================

def hiking_boot(color, trim, side):
    # Layered outsole with isolated tread blocks, contrasting welt and rand.
    loft([(.009, .067, .137, -.046), (.015, .075, .146, -.046),
          (.032, .076, .146, -.046), (.043, .074, .143, -.045),
          (.053, .071, .14, -.043)],
         ["black rubber", "black rubber", "grey rubber", "black rubber"],
         22, .66)
    for j in range(8):
        y = -.166+j*.035
        for s in (-1, 1):
            box((s*.039, y, .008), (.051, .024, .016), "black rubber",
                .0025, (0, 0, s*.27*(-1)**j))
        if j % 2 == 0:
            box((0, y+.012, .009), (.023, .026, .018), "grey rubber", .002)
    loft([(.045, .069, .137, -.042),
          (.06, .074, .141, -.042),
          (.078, .074, .132, -.036),
          (.092, .072, .119, -.025),
          (.108, .069, .1, -.013),
          (.132, .067, .082, -.001),
          (.159, .066, .073, .008),
          (.19, .068, .071, .012),
          (.218, .07, .071, .014),
          (.24, .069, .07, .016),
          (.253, .064, .066, .017)],
         color, 24, .76, .0014)

    # Padded collar and visible dark liner opening.
    loft([(.214, .068, .07, .014), (.228, .075, .076, .015),
          (.248, .075, .077, .017), (.261, .07, .072, .018),
          (.265, .055, .057, .018), (.256, .05, .053, .018),
          (.231, .048, .051, .018)],
         ["fleece", "fleece", "fleece", "fleece", "black", "black"],
         20, .79)
    cyl((0, .018, .241), .05, .003, "black", 16, 0)
    with pose((0, -.062, .174), (.27, 0, 0)):
        rounded_pad((0, 0, 0), (.085, .034, .15), trim, .61, 16)

    # Toe cap wraps around the front rather than covering the whole shoe.
    rows = []
    for j in range(6):
        t = j/5
        row = []
        for i in range(15):
            u = i/14
            a = pi+pi*u
            x = (.074-.007*t)*cos(a)
            y = (-.082+.007*t)+(.1-.019*t)*sin(a)
            z = .047+.046*t-.012*abs(cos(a))*t
            row.append(vert((x, y, z)))
        if rows:
            bridge(rows[-1], row, "dark leather", True, False)
        rows.append(row)
    spline([(-.066, -.087, .081), (-.046, -.142, .094),
            (0, -.163, .097), (.046, -.142, .094),
            (.066, -.087, .081)], .0025, "camel", 5, 3)

    for s in (-1, 1):
        spline([(s*.061, -.139, .073), (s*.07, -.075, .09),
                (s*.069, -.008, .117), (s*.062, .056, .17),
                (s*.054, .066, .221)], .0056, trim, 6, 3)
        spline([(s*.061, -.139, .073), (s*.07, -.074, .095),
                (s*.067, -.008, .122), (s*.059, .056, .174)],
               .0017, "camel", 4, 3)
        # Raised ankle protection.
        with pose((s*.063, .014, .169), (0, s*.09, 0)):
            ell((0, 0, 0), (.013, .044, .044), trim, 10, 6)
        spline([(s*.045, -.108, .096), (s*.043, -.081, .137),
                (s*.038, -.062, .193), (s*.039, -.053, .237)],
               .0045, "dark leather", 5, 3)

    # Six pairs of brass eyelets, upper hooks, crossed round laces.
    rows = []
    for j in range(6):
        t = j/5
        z = .106+.122*t
        y = -.119+.068*t**.66
        x = .038-.006*t
        rows.append((x, y, z))
        for s in (-1, 1):
            if j < 4:
                oval_xz((s*x, y-.004, z), .0055, .0055, .0022,
                        "brass", 8, 4)
            else:
                spline([(s*x, y, z-.007), (s*(x+.008), y-.005, z),
                        (s*x, y-.01, z+.006)], .0027, "brass", 5, 2)
    for j in range(5):
        x, y, z = rows[j]
        xx, yy, zz = rows[j+1]
        for s in (-1, 1):
            spline([(s*x, y-.009, z), (0, (y+yy)*.5-.017, (z+zz)*.5),
                    (-s*xx, yy-.009, zz)], .0029, "rope cream", 5, 2)

    for s in (-1, 1):
        spline([(0, -.071, .226), (s*.026, -.088, .233),
                (s*.054, -.091, .216), (s*.032, -.091, .205),
                (0, -.072, .226)], .003, "rope cream", 5, 3)
        spline([(0, -.072, .226), (s*.018, -.093, .198),
                (s*.025, -.107, .163)], .0028, "rope cream", 5, 3)
    spline([(-.016, .077, .228), (-.018, .089, .274),
            (.015, .089, .274), (.016, .077, .228)], .006,
           "webbing", 6, 3)


def rolled_mat():
    # Local X axis is the roll axis.
    with pose((0, 0, .126), (0, pi/2, 0)):
        cyl((0, 0, 0), .121, .464, "sleep mat", 26, .004)
        for side in (-1, 1):
            z = side*.233
            pts = []
            for j in range(105):
                t = j/104
                a = TAU*t*6.15
                q = .018+.1*t
                pts.append((q*cos(a), q*sin(a), z))
            tube(pts, .0052, "sage", 5)
            cyl((0, 0, z), .016, .005, "webbing", 12, 0)
        for z in (-.15, .15):
            lathe((0, 0, z), [(-.017, .122), (-.014, .125),
                               (.014, .125), (.017, .122)],
                  "webbing", 20)
        for j in range(18):
            a = TAU*j/18
            rod((.122*cos(a), .122*sin(a), -.221),
                (.122*cos(a), .122*sin(a), .221), .0014, "sage", 4)
    for x in (-.15, .15):
        buckle((x, -.126, .126), .036, .04)
    spline([(-.151, 0, .239), (-.114, -.004, .277),
            (.11, -.004, .277), (.15, 0, .239)], .009, "webbing", 6, 3)


def stove():
    # Compact screw-on canister stove with legs, valve, pot supports and burner.
    lathe((0, 0, 0), [(0, .082), (.008, .093), (.019, .096),
                       (.075, .096), (.091, .087), (.107, .058),
                       (.113, .032), (.12, .029)], "red enamel", 20)
    hoop((0, 0, .012), .095, .0034, "steel", 20, 5)
    hoop((0, 0, .081), .094, .0022, "steel", 20, 5)
    cyl((0, 0, .125), .032, .026, "steel", 16)
    cyl((0, 0, .155), .018, .044, "brass", 12)
    lathe((0, 0, .164), [(0, .019), (.01, .041),
                          (.025, .048), (.034, .046)], "iron", 16)
    rod((.013, 0, .143), (.063, 0, .143), .005, "brass", 6)
    with pose((.066, 0, .143), (0, pi/2, 0)):
        cyl((0, 0, 0), .019, .013, "black rubber", 10)
    for j in range(4):
        a = TAU*j/4+pi/4
        with pose((0, 0, 0), (0, 0, a)):
            spline([(.02, 0, .152), (.052, 0, .169),
                    (.089, 0, .194), (.097, 0, .207)],
                   .005, "steel", 6, 3)
            box((.076, 0, .208), (.067, .011, .01), "iron", .002)
    for j in range(12):
        a = TAU*j/12
        ell((.036*cos(a), .036*sin(a), .197), .003, "black", 5, 3)


def kettle():
    lathe((0, 0, 0), [(0, .08), (.009, .103), (.03, .119),
                       (.073, .128), (.111, .123), (.141, .109),
                       (.157, .085), (.162, .074)], "cream enamel", 26)
    hoop((0, 0, .014), .108, .004, "iron", 22)
    lathe((0, 0, .158), [(0, .077), (.006, .087), (.012, .084),
                          (.021, .069), (.029, .037)], "green enamel", 20)
    cyl((0, 0, .194), .015, .021, "iron", 10)
    ell((0, 0, .206), (.025, .025, .012), "walnut", 9, 5)
    # Tapered curved spout and rolled lip.
    spline([(-.095, 0, .06), (-.126, 0, .073), (-.155, 0, .107),
            (-.174, 0, .146), (-.199, 0, .165)],
           [.042, .039, .03, .022, .021], "cream enamel", 12, 4)
    with pose((-.2, 0, .165), (0, -.94, 0)):
        hoop((0, 0, 0), .022, .003, "iron", 12, 5)
        cyl((0, 0, .001), .018, .002, "black", 12, 0)
    for s in (-1, 1):
        snap((s*.105, -.039, .134), .011, "steel")
    spline([(-.107, -.026, .132), (-.135, -.021, .219),
            (-.09, -.013, .293), (0, -.01, .316),
            (.09, -.013, .293), (.135, -.021, .219),
            (.107, -.026, .132)], .0068, "iron", 7, 4)
    spline([(-.08, -.012, .299), (-.04, -.01, .313),
            (0, -.01, .318), (.04, -.01, .313), (.08, -.012, .299)],
           .014, "walnut H", 9, 3)


def thermos(color):
    lathe((0, 0, 0), [(0, .042), (.007, .048), (.021, .049),
                       (.227, .049), (.244, .045), (.254, .038),
                       (.261, .037)], color, 18)
    cyl((0, 0, .018), .05, .031, "steel", 18, .002)
    hoop((0, 0, .233), .047, .003, "steel", 18, 5)
    cyl((0, 0, .263), .039, .031, "black rubber", 16)
    lathe((0, 0, .265), [(0, .042), (.007, .046), (.061, .046),
                          (.07, .041)], "matte alloy", 18)
    hoop((0, 0, .272), .046, .0025, "chrome", 18, 5)
    for j in range(3):
        hoop((0, 0, .185+j*.009), .0495, .0013, "graphite", 16, 4)


def compass():
    # A propped-open polished compass with engraved index strokes, no letters.
    cyl((0, 0, .014), .071, .028, "brass", 26, .004)
    cyl((0, 0, .03), .059, .007, "paper", 24, .001)
    hoop((0, 0, .034), .062, .004, "brass", 28, 5)
    for j in range(24):
        a = TAU*j/24
        r = .041 if j % 3 == 0 else .047
        rod((r*cos(a), r*sin(a), .035),
            (.055*cos(a), .055*sin(a), .035), .0013, "iron", 4)
    with pose((0, 0, .037), (0, 0, -.46)):
        a = vert((0, .046, 0))
        b = vert((-.008, 0, .001))
        c = vert((.008, 0, .001))
        d = vert((0, -.046, 0))
        face((a, b, c), "red enamel")
        face((b, d, c), "graphite")
    cyl((0, 0, .041), .006, .009, "brass", 9)
    cyl((0, 0, .044), .057, .002, "glass", 22, 0)
    with pose((0, .063, .022), (-.26, 0, 0)):
        rod((-.028, 0, 0), (.028, 0, 0), .006, "brass", 6)
    with pose((0, .065, .022), (1.09, 0, 0)):
        cyl((0, .064, 0), .067, .009, "brass", 22)
        cyl((0, .064, -.005), .053, .003, "steel", 20, 0)
        hoop((0, .064, -.007), .055, .003, "brass", 20, 5)
    with pose((0, -.076, .014)):
        hoop((0, 0, 0), .019, .003, "brass", 12, 5)


def map_sheet():
    # Slightly raised accordion folds and topographic linework, without text.
    w, h = .332, .213
    for j in range(5):
        t = j/5
        x = -w*.5+(j+.5)*w/5
        angle = .095*(-1)**j
        with pose((x, 0, .007), (0, angle, 0)):
            box((0, 0, 0), (w/5+.001, h, .002), "paper", .0003)
            for k in range(3):
                yy = -.069+.063*k+.009*sin(j+k)
                pts = []
                for i in range(7):
                    u = i/6
                    pts.append((-.032+.064*u,
                                yy+.011*sin(u*6+j*.9+k), .0014))
                tube(pts, .00073, "map green", 4)
            for k in range(2):
                with pose((R(-.013, .013), R(-.07, .07), .0015)):
                    ell((0, 0, 0), (R(.009, .019), R(.015, .029), .0004),
                        "map green", 8, 3, .16)
            rod((-.031, -.058+.021*j, .002),
                (.031, -.037+.021*j, .002), .00125, "map blue", 4)


def wool_sock(color, accent):
    # Relaxed boot sock folded over itself.
    spline([(-.039, 0, .029), (-.024, 0, .038), (.009, 0, .039),
            (.056, 0, .045), (.071, 0, .067), (.055, 0, .084),
            (.012, 0, .106), (-.036, 0, .131), (-.052, 0, .17)],
           [.023, .034, .036, .038, .037, .037, .037, .038, .041],
           color, 12, 3)
    ell((-.047, 0, .03), (.036, .038, .025), accent, 10, 6)
    ell((.065, 0, .063), (.03, .038, .029), accent, 10, 6)
    with pose((-.052, 0, .168), (0, -.29, 0)):
        cyl((0, 0, .013), .044, .048, accent, 14)
        for j in range(12):
            t = TAU*j/12
            rod((.044*cos(t), .044*sin(t), -.008),
                (.044*cos(t), .044*sin(t), .035), .0024, color, 4)
        for z in (-.012, .007, .024):
            hoop((0, 0, z), .044, .0021, "ivory", 14, 4)


def felt_hat(color):
    lathe((0, 0, 0), [(0, .173), (.008, .19), (.014, .195),
                       (.021, .184), (.03, .128), (.043, .121),
                       (.106, .115), (.133, .102), (.141, .079),
                       (.127, .055), (.121, .023)], color, 28, .855)
    lathe((0, 0, .038), [(0, .126), (.008, .126),
                          (.03, .12), (.037, .119)], "leather", 22, .87)
    with pose((.077, -.084, .057), (0, 0, -.58)):
        buckle((0, 0, 0), .047, .027, "brass", "dark leather")
    spline([(.104, -.055, .072), (.125, -.029, .125),
            (.146, -.023, .175)], [.0044, .007, .001],
           "fir light", 6, 3)


def edelweiss_spray():
    for j in range(5):
        ang = -.65+j*.327
        height = R(.185, .296)
        x, y = .091*sin(ang*1.7), R(-.033, .033)
        spline([(0, 0, 0), (x*.36, y*.61, height*.52),
                (x, y, height)], [.0022, .0017, .001], "straw", 5, 3)
        for k in range(3):
            t = .27+k*.16
            base = Vector((x*t, y*t, height*t))
            tip = base+Vector(((-1)**k*.035, -.008, .044))
            mid = base.lerp(tip, .55)
            a = vert(base)
            b = vert(mid+Vector((.005, .002, 0)))
            c = vert(tip)
            d = vert(mid-Vector((.005, .002, 0)))
            face((a, b, c, d), "sage")
        with pose((x, y, height), (R(-.18, .22), R(-.35, .35), 0)):
            for k in range(8):
                a = TAU*k/8+.11*sin(j)
                w = .006
                dl = R(.021, .034)
                base = Vector((0, 0, 0))
                tip = Vector((dl*cos(a), -.004, dl*sin(a)))
                mid = tip*.58
                side = Vector((-w*sin(a), 0, w*cos(a)))
                q0 = vert(base)
                q1 = vert(mid+side)
                q2 = vert(tip)
                q3 = vert(mid-side)
                q4 = vert(mid+Vector((0, -.0035, 0)))
                for ids in ((q0, q1, q4), (q1, q2, q4),
                            (q2, q3, q4), (q3, q0, q4)):
                    face(ids, "edelweiss", True)
            for k in range(5):
                a = TAU*k/5
                ell((.006*cos(a), -.006, .006*sin(a)), .004,
                    "flower core", 6, 4)
    for j in range(3):
        hoop((0, 0, .028+j*.006), .012, .0021, "straw", 10, 4)


def wall_hook(length):
    box((0, .01, 0), (.037, .022, .077), "iron", .004)
    for z in (-.024, .024):
        snap((0, -.003, z), .004, "steel")
    spline([(0, 0, -.009), (0, -length*.52, -.019),
            (0, -length, -.014), (0, -length-.009, .018)],
           .007, "iron", 7, 3)


def hanging_cord(length, width, color):
    spline([(-width*.5, 0, 0), (-width*.46, 0, length*.55),
            (0, 0, length), (width*.46, 0, length*.55),
            (width*.5, 0, 0)], .0045, color, 5, 3)


def trunk_tie():
    ribbon([(-.194, .008, 0), (-.163, -.104, 0),
            (-.092, -.159, 0), (0, -.175, 0),
            (.092, -.159, 0), (.163, -.104, 0), (.194, .008, 0)],
           .024, "leather", (0, 0, 1), .004)
    buckle((0, -.18, 0), .04, .032, "brass", "leather")


# ============================================================================
# BUILD THE MOUNTAIN SPORTS OUTFITTER
# ============================================================================

C = collections["sport"]

put(architecture, args=("sport",),
    name="Outfitter | rough grey plaster, pegged beam and oak stage")

# The ladder is inclined into the back wall, with its feet on the stage.
put(wooden_ladder, (-1.224, .914, .28), (-.118, -.031, -.024),
    1.0, name="Hand-made ash ladder with iron feet")

# The first pack hangs on the upper ladder rung.
put(pack_hook, (-1.267, .931, 2.038), name="Ladder-mounted pack hook")
put(backpack, (-1.245, .792, 1.357), (.028, -.052, -.074),
    .998, ("rust", "rust dark", "ochre", 0),
    name="Rust alpine backpack | harness, compression straps and lid")

# Two staggered trunk stands carry the other packs.
for i, (x, y, h, rad, rot) in enumerate([
    (-.678, .81, .483, .236, -.088),
    (-.159, .842, .714, .242, .091)
]):
    put(log_riser, (x, y, .279), (0, 0, rot), 1,
        (h, rad, False), name="Bark-covered tree trunk pack stand %02d" % (i+1))
    put(trunk_tie, (x, y, .279+h*.58), (0, 0, rot), rad/.197,
        name="Leather cinch on tree trunk stand")

put(backpack, (-.697, .762, .771), (0, -.036, -.108), .969,
    ("moss", "moss dark", "camel", 1),
    name="Moss mountain backpack with expandable side pockets")
put(backpack, (-.148, .804, 1.001), (0, .025, .121), .997,
    ("navy", "navy dark", "rust", 2),
    name="Dark blue summit pack with padded waist belt")

# Rope coils visibly suspended from the ladder and the pack stand.
put(wall_hook, (-1.218, .944, 1.183), args=(.18,),
    name="Lower ladder climbing rope peg")
put(climbing_rope, (-1.22, .669, .897), (.066, -.08, -.055), .986,
    ("rope gold", "rope cream", 0),
    name="Golden braided climbing rope | fifteen continuous coils")
put(wall_hook, (-.314, .756, .961), args=(.162,),
    name="Trunk-mounted rope peg")
put(climbing_rope, (-.311, .534, .698), (.034, .122, .061), .91,
    ("rope blue", "rope cream", 1),
    name="Blue braided climbing rope with seven-turn lashing")

# Two crossed ice axes mounted on the dark beam, with a small central sling.
for i, (x, angle, ma) in enumerate([
    (-.683, -.416, "orange shell"),
    (-.487, .43, "matte alloy")
]):
    z = 1.846
    top_x = x+sin(angle)*.291
    top_z = z+cos(angle)*.291
    put(wall_hook, (top_x, 1.101, top_z+.024), args=(.067+i*.028,),
        name="Forged ice-axe hook")
    put(ice_axe, (x, 1.006-i*.043, z), (0, angle, .015), .966,
        (ma,), name="Forged mountaineering ice axe %02d" % (i+1))

# A matched pair of twelve-point-style mountaineering crampons.
for side in (-1, 1):
    x = .032+side*.103
    put(wall_hook, (x, 1.102, 2.127), args=(.121,),
        name="Crampon display peg")
    put(hanging_cord, (x, .968, 2.024), (0, 0, 0), 1,
        (.104, .09, "leather"), name="Crampon leather hanging loop")
    put(crampon, (x, .962, 1.902), (0, side*.095, side*.055), .90,
        name="Steel crampon with front points and harness")

# The sledge rests against the wall behind the snowshoes.
put(traditional_sledge, (.578, 1.139, .282), (-.043, -.128, .011),
    1.53, name="Traditional steam-bent wooden mountain sledge")

# Snowshoe tails rest on the stage and the heads lean against the sledge.
for i, (x, ang, frm, web) in enumerate([
    (.327, -.113, "matte alloy", "rope cream"),
    (.608, .106, "orange shell", "webbing grey")
]):
    put(snowshoe, (x, .685+i*.036, .766), (-.202, ang, .017*i),
        1.19, (frm, web), name="Tubular snowshoe with woven deck and ratchets")

# Softshell mannequin, on the right, with a contrasting scarf.
sport_dummy = (1.168, .754, .281)
sport_rot = (0, 0, .125)
put(dummy_base, sport_dummy, sport_rot, 1.15,
    name="Outfitter tailor form with brass finial")
put(ski_trousers, sport_dummy, sport_rot, 1.15, ("trouser",),
    name="Mountain trekking trousers with articulated knees")
put(technical_jacket, sport_dummy, sport_rot, 1.15,
    ("softshell", "softshell dark", "sage", 2),
    name="Moss technical softshell with waterproof seams and pockets")
put(wool_scarf, sport_dummy, sport_rot, 1.15,
    name="Looped camel merino scarf with fringed ends")

# Chestnut walking sticks, standing beside the right reveal.
for i, (x, y, lean, rot) in enumerate([
    (1.438, .45, .029, -.23),
    (1.522, .532, -.052, .26)
]):
    put(walking_stick, (x, y, .279), (-.119, lean, rot),
        1.16+i*.035, name="Ash walking stick with leather wrist loop")

# Front left: a wooden crate dressed with felt hats and folded wool socks.
put(wooden_crate, (-1.249, .334, .28), (0, 0, -.037),
    1., name="Old wooden crate of alpine woollens")
for i, (x, y, z, col, acc, rot) in enumerate([
    (-1.46, .232, .371, "sock red", "ivory", -.21),
    (-1.343, .222, .388, "sock grey", "wine", .09),
    (-1.221, .207, .395, "sock red", "grey", -.08),
    (-1.088, .227, .376, "sock grey", "forest" if "forest" in materials else "moss", .16),
    (-1.419, .423, .395, "sock grey", "wine", .12)
]):
    put(wool_sock, (x, y, z), (.071, R(-.24, .21), rot), .91,
        (col, acc), name="Folded ribbed wool hiking sock")

# A small inner shelf supports the crowns above the opening of the crate.
def crate_hat_rest():
    box((0, 0, .195), (.487, .213, .024), "pine", .003)
    for x in (-.201, .201):
        box((x, 0, .107), (.033, .051, .173), "crate", .003)

put(crate_hat_rest, (-1.249, .368, .28), (0, 0, -.037),
    name="Recessed woollens shelf inside crate")
put(felt_hat, (-1.301, .411, .49), (.023, -.072, -.168), .91,
    ("felt brown",), name="Chestnut felt hiking hat")
put(felt_hat, (-1.099, .361, .56), (.044, .105, .134), .84,
    ("felt",), name="Olive felt hat with leather band and feather")

# Foreground hiking boots on irregular slate.
put(slate_slab, (-.695, .314, .28), (0, 0, -.038), 1,
    (.544, .409, .074), name="Split slate hiking boot display slab")
put(slate_slab, (-.698, .328, .354), (0, 0, .018), 1,
    (.497, .371, .037), name="Upper slate boot plinth")
for side in (-1, 1):
    put(hiking_boot, (-.702+side*.108, .338+side*.023, .391),
        (0, 0, -.065+side*.144), 1.06,
        ("boot leather", "suede", side),
        name="Lugged brown hiking boot with crossed laces")

# Map, compass and flasks form a compact navigation vignette.
put(slate_slab, (-.117, .278, .28), (0, 0, .055), 1,
    (.54, .325, .046), name="Slate navigation display")
put(map_sheet, (-.128, .253, .33), (0, 0, -.116), .93,
    name="Folded mountain topographic map without lettering")
put(map_sheet, (-.135, .24, .345), (0, 0, .126), .81,
    name="Second folded contour map")
put(compass, (-.174, .198, .359), (0, 0, -.3), .88,
    name="Open brass pocket compass with enamel needle")
for i, (x, y, z, col, sc) in enumerate([
    (.032, .363, .327, "green enamel", .98),
    (.139, .386, .282, "matte alloy", .84),
    (.913, .441, .282, "red enamel", .82)
]):
    put(thermos, (x, y, z), (0, 0, R(-.2, .2)), sc, (col,),
        name="Vacuum flask with stainless cup")

# Rolled foam mat resting in front of the snowshoes.
put(rolled_mat, (.489, .271, .281), (0, 0, -.082), .96,
    name="Rolled expedition sleeping mat with buckle straps")

# Enamel kettle, neatly centred on the four folding supports of the gas stove.
put(slate_slab, (1.133, .281, .28), (0, 0, -.039), 1,
    (.45, .351, .052), name="Stone slab beneath camping stove")
put(stove, (1.136, .293, .332), (0, 0, .097), 1.,
    name="Compact gas stove with burner, valve and pot supports")
put(kettle, (1.136, .293, .546), (0, 0, -.116), .97,
    name="Cream enamel camping kettle with curved spout")

# Small tied dried flower arrangements, tucked into the trunk and crate.
for i, (x, y, z, scale, rot) in enumerate([
    (-1.482, .423, .434, .89, -.23),
    (-.913, .608, .598, 1.04, -.22),
    (.065, .656, .837, .92, .23),
    (.819, .469, .289, .81, .12)
]):
    put(edelweiss_spray, (x, y, z), (R(-.08, .08), rot, R(-.1, .1)),
        scale, name="Tied bunch of dried alpine edelweiss")

# Fir cuttings and a few patches of winter snow dress the bottom edge.
for i, (x, y, z, ang, length, snowy) in enumerate([
    (-1.553, .153, .286, .18, .221, True),
    (-1.003, .173, .286, 2.93, .209, False),
    (-.941, .49, .284, .43, .247, False),
    (-.414, .162, .287, -.11, .193, True),
    (.105, .147, .287, .24, .18, False),
    (.745, .155, .287, 2.94, .189, False),
    (1.495, .177, .288, 2.92, .245, True),
    (1.524, .685, .283, 2.88, .266, False)
]):
    put(fir_spray, (x, y, z), (R(-.19, .24), R(-.12, .1), ang),
        args=(length, snowy), name="Fir twig among the mountain equipment")

for i in range(2):
    put(fairy_wire, (0, .296+i*.15, 2.346-i*.008),
        args=(3.093, .091+i*.041, 0, 33-i*6, .7+i*1.57),
        name="Warm fairy lights on fine twisted wire")

lighting(True)

# ============================================================================
# COLLECTION METADATA AND NON-RENDERING GEOMETRY REPORT
# ============================================================================

for name, collection in collections.items():
    collection["display_type"] = "Alpine December shop window"
    collection["opening_width_m"] = 3.2
    collection["opening_height_m"] = 2.4
    collection["window_plane_y_m"] = 0.
    collection["triangles_expanded"] = sum(
        ob.data.get("expanded_triangles", 0)
        for ob in collection.objects if ob.type == 'MESH'
    )
    collection["mesh_objects"] = sum(
        1 for ob in collection.objects if ob.type == 'MESH'
    )

print("Alpine shop displays built.")
for name, collection in collections.items():
    print(collection.name,
          "| objects:", len(collection.objects),
          "| expanded triangles:", collection["triangles_expanded"])
print("Combined expanded triangle count:", triangle_count)
print("Shared asset mesh datablocks:", len(mesh_cache))

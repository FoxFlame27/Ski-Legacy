import bpy
import math
import random
from mathutils import Vector, Matrix, Euler
from math import sin, cos, pi, sqrt, exp, atan2
from contextlib import contextmanager

# Alpine shop windows
# Blender 4.x / 5.x. All dimensions in metres.
# The four collections deliberately occupy the same space.

random.seed(41729)
R = random.uniform
P = random.choice
TAU = 2 * pi
D = pi / 180

# ---------------------------------------------------------------------------
# Collections and materials
# ---------------------------------------------------------------------------

scene = bpy.context.scene
collections = {}

for key in ("bread", "cafe", "gift", "coat"):
    name = "DISP_" + key
    old = bpy.data.collections.get(name)
    if old:
        for ob in list(old.objects):
            bpy.data.objects.remove(ob, do_unlink=True)
        bpy.data.collections.remove(old)
    c = bpy.data.collections.new(name)
    scene.collection.children.link(c)
    collections[key] = c

C = collections["bread"]
materials = {}
mesh_cache = {}
triangle_count = 0


def rgb(h):
    h = h.lstrip("#")
    a = [int(h[i:i+2], 16) / 255 for i in (0, 2, 4)]
    return tuple(v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
                 for v in a) + (1,)


def mixcol(a, b, t):
    return tuple(x * (1 - t) + y * t for x, y in zip(a, b))


def setinput(node, name, value):
    if name in node.inputs:
        node.inputs[name].default_value = value


def mat(name, a, b=None, kind="plain", rough=.56, scale=20,
        metallic=0, sheen=0, sss=0, transmission=0, emission=0):
    m = bpy.data.materials.new("AW | " + name)
    m.use_nodes = True
    materials[name] = m
    nt = m.node_tree
    nt.nodes.clear()
    N, L = nt.nodes, nt.links
    out = N.new("ShaderNodeOutputMaterial")
    out.location = (1050, 100)
    bs = N.new("ShaderNodeBsdfPrincipled")
    bs.location = (770, 100)
    L.new(bs.outputs[0], out.inputs["Surface"])
    ca, cb = rgb(a), rgb(b or a)
    m.diffuse_color = mixcol(ca, cb, .5)
    setinput(bs, "Base Color", ca)
    setinput(bs, "Roughness", rough)
    setinput(bs, "Metallic", metallic)
    setinput(bs, "IOR", 1.47 if transmission else 1.46)
    setinput(bs, "Transmission Weight", transmission)
    setinput(bs, "Sheen Weight", sheen)
    setinput(bs, "Subsurface Weight", sss)
    setinput(bs, "Subsurface Scale", .012)
    setinput(bs, "Subsurface Radius", (1., .48, .23))
    if emission:
        setinput(bs, "Emission Color", ca)
        setinput(bs, "Emission Strength", emission)
    if kind == "light":
        return m

    def node(typ, x, y):
        o = N.new("ShaderNode" + typ)
        o.location = (x, y)
        return o

    tex = node("TexCoord", -1180, 100)
    mapping = node("Mapping", -975, 100)
    L.new(tex.outputs["Object"], mapping.inputs["Vector"])
    if kind == "wood":
        mapping.inputs["Scale"].default_value = (.48, 5.8, 7.5)
    elif kind == "woodV":
        mapping.inputs["Scale"].default_value = (7., 5., .48)
    elif kind == "metal":
        mapping.inputs["Scale"].default_value = (.6, 13., 19.)
    elif kind == "weave":
        mapping.inputs["Scale"].default_value = (1., 1., 1.65)
    elif kind == "fur":
        mapping.inputs["Scale"].default_value = (2.5, 2.5, .65)

    noise = node("TexNoise", -745, 250)
    noise.noise_dimensions = '3D'
    setinput(noise, "Scale", scale)
    setinput(noise, "Detail", 4.5)
    setinput(noise, "Roughness", .72)
    setinput(noise, "Distortion", .24 if kind not in ("wood", "woodV") else 1.25)
    L.new(mapping.outputs[0], noise.inputs["Vector"])

    ramp = node("ValToRGB", -465, 300)
    ramp.color_ramp.elements[0].position = .22
    ramp.color_ramp.elements[1].position = .78
    ramp.color_ramp.elements[0].color = ca
    ramp.color_ramp.elements[1].color = cb
    L.new(noise.outputs["Fac"], ramp.inputs[0])
    color = ramp.outputs[0]

    fine = node("TexNoise", -720, -210)
    setinput(fine, "Scale", 240 if kind in ("weave", "fur", "metal") else 115)
    setinput(fine, "Detail", 3.)
    setinput(fine, "Roughness", .74)
    L.new(mapping.outputs[0], fine.inputs["Vector"])
    height = fine.outputs["Fac"]

    if kind in ("bread", "sugar"):
        pores = node("TexVoronoi", -710, -475)
        setinput(pores, "Scale", 185)
        L.new(mapping.outputs[0], pores.inputs["Vector"])
        add = node("MixRGB", -445, -215)
        add.blend_type = 'MULTIPLY'
        add.inputs[0].default_value = .66
        L.new(fine.outputs["Fac"], add.inputs[1])
        L.new(pores.outputs["Distance"], add.inputs[2])
        height = add.outputs[0]
        dust = node("TexNoise", -710, 550)
        setinput(dust, "Scale", 21 if kind == "bread" else 35)
        setinput(dust, "Detail", 11. if kind == "bread" else 6.)
        L.new(mapping.outputs[0], dust.inputs["Vector"])
        dr = node("ValToRGB", -465, 550)
        dr.color_ramp.elements[0].position = .43 if kind == "bread" else .26
        dr.color_ramp.elements[1].position = .88 if kind == "bread" else .51
        dr.color_ramp.elements[0].color = (0, 0, 0, 1)
        dr.color_ramp.elements[1].color = (.62, .62, .62, 1) if kind == "bread" else (.83, .83, .83, 1)
        L.new(dust.outputs["Fac"], dr.inputs[0])
        flour = node("MixRGB", -180, 420)
        L.new(dr.outputs[0], flour.inputs[0])
        L.new(color, flour.inputs[1])
        flour.inputs[2].default_value = rgb("#f4dfb8" if kind == "bread" else "#fff5df")
        color = flour.outputs[0]

    if kind == "weave":
        wave = node("TexWave", -475, -480)
        wave.wave_type = 'BANDS'
        wave.bands_direction = 'X'
        setinput(wave, "Scale", 145)
        setinput(wave, "Distortion", 2.4)
        setinput(wave, "Detail", 3.)
        L.new(mapping.outputs[0], wave.inputs["Vector"])
        mul = node("MixRGB", -210, -250)
        mul.blend_type = 'MULTIPLY'
        mul.inputs[0].default_value = .48
        L.new(height, mul.inputs[1])
        L.new(wave.outputs["Fac"], mul.inputs[2])
        height = mul.outputs[0]

    info = node("ObjectInfo", -170, 50)
    variation = node("MapRange", 35, 30)
    variation.inputs["To Min"].default_value = .87
    variation.inputs["To Max"].default_value = 1.10
    L.new(info.outputs["Random"], variation.inputs["Value"])
    tint = node("MixRGB", 290, 310)
    tint.blend_type = 'MULTIPLY'
    tint.inputs[0].default_value = 1
    L.new(color, tint.inputs[1])
    L.new(variation.outputs[0], tint.inputs[2])
    L.new(tint.outputs[0], bs.inputs["Base Color"])

    rr = node("MapRange", 290, -15)
    rr.inputs["To Min"].default_value = max(.015, rough - .11)
    rr.inputs["To Max"].default_value = min(1., rough + .11)
    L.new(noise.outputs["Fac"], rr.inputs[0])
    L.new(rr.outputs[0], bs.inputs["Roughness"])

    bump = node("Bump", 490, -210)
    bump.inputs["Strength"].default_value = {
        "bread": .53, "sugar": .55, "weave": .39,
        "fur": .55, "metal": .13, "stone": .48,
        "glass": .025, "wood": .36, "woodV": .36
    }.get(kind, .22)
    bump.inputs["Distance"].default_value = {
        "metal": .00018, "glass": .00008, "bread": .0026,
        "sugar": .002, "fur": .003, "stone": .004,
        "weave": .0015
    }.get(kind, .0012)
    L.new(height, bump.inputs["Height"])
    L.new(bump.outputs[0], bs.inputs["Normal"])
    return m


# Architectural finishes
mat("oak", "#694126", "#bd8b54", "wood", .42, 4.6)
mat("oak dark", "#352016", "#785033", "wood", .44, 5)
mat("walnut", "#211610", "#60402c", "woodV", .38, 4)
mat("walnut H", "#221610", "#67452d", "wood", .4, 5)
mat("pine", "#9c724a", "#deb680", "wood", .56, 5)
mat("pine V", "#966b45", "#dcb985", "woodV", .52, 5)
mat("crate", "#67452d", "#b98e62", "wood", .68, 6)
mat("birch", "#817266", "#f0e1c5", "woodV", .74, 7)
mat("bark", "#31251b", "#866344", "woodV", .79, 9)
mat("green wall", "#142b25", "#344b3b", "woodV", .53, 5)
mat("green trim", "#12221e", "#263c32", "wood", .4, 5)
mat("plaster", "#a78567", "#d8bd98", "stone", .85, 4)
mat("grey plaster", "#646360", "#aca69a", "stone", .84, 5)
mat("stone", "#433f39", "#807a70", "stone", .8, 8)
mat("tile", "#244239", "#497266", "plain", .22, 7)
mat("floor", "#39251a", "#785134", "wood", .49, 5)
mat("black", "#121413", "#242824", "plain", .47, 14)
mat("iron", "#171b1a", "#383937", "metal", .32, 15, .72)
mat("brass", "#785028", "#e0b66b", "metal", .26, 12, .91)
mat("copper", "#7d351c", "#db8954", "metal", .27, 12, .88)
mat("chrome", "#777875", "#d6d6cc", "metal", .18, 14, .94)
mat("glass", "#eff8f5", "#ffffff", "glass", .035, 6, transmission=1.)
mat("bottle", "#183329", "#507249", "glass", .16, 8, transmission=.55)
mat("amber", "#713415", "#bb7029", "glass", .15, 7, transmission=.45)
mat("porcelain", "#d6c9ac", "#fff4dc", "plain", .19, 14)
mat("enamel", "#9daba2", "#e1e8d8", "plain", .22, 12)
mat("paper", "#b9ac91", "#f0e5c9", "plain", .79, 18)
mat("coffee", "#1d0e08", "#60341a", "plain", .19, 15)
mat("wax", "#d8b47b", "#ffedbc", "plain", .46, 18, sss=.12)
mat("bulb", "#ffbc66", kind="light", emission=5.5)
mat("flame", "#ffb349", kind="light", emission=9.)
mat("opal", "#ffdfad", kind="light", emission=2.7)
mat("fir", "#122b21", "#31543a", "plain", .76, 18)
mat("fir light", "#274730", "#61734a", "plain", .69, 22)
mat("fir dark", "#10231c", "#23382a", "plain", .78, 15)
mat("berry", "#721c1d", "#ae3d30", "plain", .32, 18)
mat("snow", "#d5d4c9", "#fffbee", "fur", .88, 20, sheen=.32)

# Food
mat("crust", "#743014", "#d38b3b", "bread", .65, 12, sss=.055)
mat("rye", "#4e2414", "#a65b2d", "bread", .72, 14, sss=.05)
mat("gold crust", "#a44b16", "#e7a34c", "bread", .54, 13, sss=.06)
mat("crumb", "#c18a47", "#f3d699", "bread", .8, 22, sss=.1)
mat("cut", "#7c3718", "#ae5d24", "plain", .66, 25)
mat("pretzel", "#6a2910", "#b95719", "plain", .34, 26, sss=.04)
mat("pastry", "#873415", "#e99b3e", "plain", .39, 23, sss=.065)
mat("pastry light", "#b66020", "#f3c46b", "plain", .47, 26, sss=.06)
mat("icing", "#d8d1bb", "#fff8e4", "sugar", .67, 20)
mat("stollen", "#a46b35", "#e9c68f", "sugar", .77, 22, sss=.08)
mat("ginger", "#743118", "#ab582b", "bread", .61, 19)
mat("jam", "#45121a", "#932634", "glass", .23, 16, transmission=.19)
mat("honey", "#8e4918", "#d59634", "glass", .29, 15, transmission=.2)
mat("rush", "#966235", "#dbb875", "wood", .68, 12)
mat("rush dark", "#644021", "#af8048", "wood", .7, 15)
mat("cake", "#5a2919", "#a05a36", "bread", .6, 24, sss=.06)
mat("cream", "#e0c9a3", "#fff0d0", "plain", .48, 29, sss=.1)

# Textiles, leather, ribbons
for name, a, b in [
    ("linen", "#bba98a", "#eee1c2"),
    ("ivory", "#d0c3aa", "#f6efda"),
    ("red", "#6a2026", "#a23b3d"),
    ("wine", "#461a25", "#793441"),
    ("forest", "#18342c", "#37594a"),
    ("sage", "#5e6955", "#9b9f82"),
    ("navy", "#192638", "#39485c"),
    ("blue", "#3e5764", "#748a93"),
    ("camel", "#88603e", "#c29260"),
    ("charcoal", "#292c2e", "#56595a"),
    ("grey", "#6b6965", "#a49f94"),
    ("ochre", "#a16c29", "#d8af5b"),
    ("loden", "#344231", "#5a6a4b"),
    ("parka", "#67322b", "#a45340"),
    ("gilet", "#3b3b32", "#666654"),
    ("silk", "#9d6a2d", "#e8c383")
]:
    mat(name, a, b, "weave", .68 if name != "silk" else .33, 36,
        sheen=.33 if name != "silk" else .52)

mat("fur", "#8d7963", "#e0ccb0", "fur", .81, 49, sheen=.5)
mat("sheep", "#baae96", "#f5ead0", "fur", .9, 55, sheen=.6)
mat("leather", "#3b2117", "#845334", "plain", .38, 36)
mat("dark leather", "#211811", "#543624", "plain", .37, 40)
mat("horn", "#302419", "#81664a", "plain", .29, 34)
mat("felt", "#4d4d43", "#777563", "weave", .83, 45, sheen=.26)
mat("paint red", "#6c1e21", "#a93b33", "plain", .35, 17)
mat("paint green", "#173c32", "#3e6850", "plain", .36, 17)
mat("paint gold", "#a46e28", "#e2bc67", "metal", .31, 10, .55)
mat("bauble", "#701a20", "#be3a35", "metal", .17, 9, .48)
mat("skin wood", "#ae7951", "#e3b787", "woodV", .55, 13)

# ---------------------------------------------------------------------------
# Lightweight mesh construction. Parts of each asset are batched into one mesh.
# Repeated assets share the same mesh datablock.
# ---------------------------------------------------------------------------

V, F, FM, FS = [], [], [], []
M = Matrix.Identity(4)


def transform(p=(0, 0, 0), r=(0, 0, 0), s=(1, 1, 1)):
    if isinstance(s, (float, int)):
        s = (s, s, s)
    return (Matrix.Translation(Vector(p)) @
            Euler(r, 'XYZ').to_matrix().to_4x4() @
            Matrix.Diagonal((*s, 1.)))


@contextmanager
def pose(p=(0, 0, 0), r=(0, 0, 0), s=(1, 1, 1)):
    global M
    old = M
    M = old @ transform(p, r, s)
    try:
        yield
    finally:
        M = old


def vertex(p):
    V.append(tuple(M @ Vector(p)))
    return len(V) - 1


def face(indices, material, smooth=False):
    F.append(tuple(indices))
    FM.append(material)
    FS.append(smooth)


def bridge(a, b, material, smooth=True, closed=True):
    n = len(a)
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        face((a[i], a[j], b[j], b[i]), material, smooth)


def compile_mesh(name, fn, args):
    global V, F, FM, FS, M
    V, F, FM, FS = [], [], [], []
    M = Matrix.Identity(4)
    fn(*args)
    mesh = bpy.data.meshes.new("AW | " + name)
    mesh.from_pydata(V, [], F)
    keys = list(dict.fromkeys(FM))
    lookup = {k: i for i, k in enumerate(keys)}
    for k in keys:
        mesh.materials.append(materials[k])
    mesh.polygons.foreach_set("material_index", [lookup[k] for k in FM])
    mesh.polygons.foreach_set("use_smooth", FS)
    mesh.update()
    mesh["estimated_triangles"] = sum(len(f) - 2 for f in F)
    V, F, FM, FS = [], [], [], []
    return mesh


def put(fn, p=(0, 0, 0), r=(0, 0, 0), s=1, args=(), name=None,
        unique=False):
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
    triangle_count += mesh["estimated_triangles"]
    return ob


def box(p, size, material, b=.003, r=None):
    if r is not None:
        with pose(p, r):
            box((0, 0, 0), size, material, b)
        return
    x, y, z = p
    a, d, h = [v * .5 for v in size]
    b = min(b, a * .65, d * .65, h * .65)
    if b < .00012:
        vv = [vertex((x + u*a, y + v*d, z + w*h))
              for w in (-1, 1) for u, v in
              [(-1, -1), (1, -1), (1, 1), (-1, 1)]]
        face(vv[:4][::-1], material)
        face(vv[4:], material)
        bridge(vv[:4], vv[4:], material, False)
        return

    rings = []
    for zz, off, k in [(-h, b, .22), (-h+b, 0, 1),
                       (h-b, 0, 1), (h, b, .22)]:
        aa, dd, q = a-off, d-off, b*k
        pts = [(-aa+q, -dd), (aa-q, -dd), (aa, -dd+q),
               (aa, dd-q), (aa-q, dd), (-aa+q, dd),
               (-aa, dd-q), (-aa, -dd+q)]
        rings.append([vertex((x+u, y+v, z+zz)) for u, v in pts])
    face(rings[0][::-1], material)
    face(rings[-1], material)
    for lo, hi in zip(rings, rings[1:]):
        bridge(lo, hi, material, False)


def lathe(p, profile, material, n=20, sy=1., caps=True, irregular=0):
    x, y, z = p
    rings = []
    for j, (zz, rad) in enumerate(profile):
        ring = []
        for i in range(n):
            t = TAU*i/n
            rr = rad * (1 + irregular*(sin(3*t+.7*j) +
                                      .45*sin(7*t+.2*j)))
            ring.append(vertex((x+rr*cos(t), y+rr*sy*sin(t), z+zz)))
        rings.append(ring)
    for j in range(len(rings)-1):
        ma = material[min(j, len(material)-1)] if isinstance(material, list) else material
        bridge(rings[j], rings[j+1], ma)
    if caps:
        face(rings[0][::-1], material[0] if isinstance(material, list) else material)
        face(rings[-1], material[-1] if isinstance(material, list) else material)
    return rings


def cyl(p, rad, h, material, n=16, b=.0015, sy=1.):
    b = min(b, rad*.35, h*.3)
    if b < .0001:
        profile = [(-h/2, rad), (h/2, rad)]
    else:
        profile = [(-h/2, rad-b), (-h/2+b, rad),
                   (h/2-b, rad), (h/2, rad-b)]
    lathe(p, profile, material, n, sy)


def ell(p, radii, material, n=12, k=7, irregular=0):
    if isinstance(radii, (float, int)):
        radii = (radii, radii, radii)
    x, y, z = p
    a, b, c = radii
    last = None
    bottom = vertex((x, y, z-c))
    for j in range(1, k):
        u = -pi/2 + pi*j/k
        ring = []
        for i in range(n):
            t = TAU*i/n
            q = 1 + irregular*(sin(3*t+j*.8)+.5*sin(7*t-j))
            ring.append(vertex((x+a*cos(u)*cos(t)*q,
                                y+b*cos(u)*sin(t)*q,
                                z+c*sin(u)*q)))
        if last is None:
            for i in range(n):
                face((bottom, ring[(i+1)%n], ring[i]), material, True)
        else:
            bridge(last, ring, material)
        last = ring
    top = vertex((x, y, z+c))
    for i in range(n):
        face((last[i], last[(i+1)%n], top), material, True)


def tube(points, radius, material, n=7, closed=False, caps=True):
    pp = [Vector(p) for p in points]
    if len(pp) < 2:
        return
    previous = None
    rings = []
    for i, p in enumerate(pp):
        if closed:
            tangent = pp[(i+1) % len(pp)] - pp[i-1]
        elif i == 0:
            tangent = pp[1]-p
        elif i == len(pp)-1:
            tangent = p-pp[i-1]
        else:
            tangent = pp[i+1]-pp[i-1]
        if tangent.length < 1e-8:
            tangent = Vector((0, 0, 1))
        tangent.normalize()
        if previous is None:
            axis = Vector((0, 0, 1)) if abs(tangent.z) < .9 else Vector((1, 0, 0))
            u = tangent.cross(axis).normalized()
        else:
            u = previous-tangent*previous.dot(tangent)
            if u.length < .00001:
                u = tangent.orthogonal()
            u.normalize()
        v = tangent.cross(u).normalized()
        previous = u
        rad = radius[i] if isinstance(radius, list) else radius
        if isinstance(rad, tuple):
            ru, rv = rad
        else:
            ru = rv = rad
        rings.append([vertex(p + u*(ru*cos(TAU*j/n)) +
                             v*(rv*sin(TAU*j/n))) for j in range(n)])
    for i in range(len(rings)-1):
        bridge(rings[i], rings[i+1], material)
    if closed:
        bridge(rings[-1], rings[0], material)
    elif caps:
        face(rings[0][::-1], material)
        face(rings[-1], material)


def spline(points, radius, material, n=7, steps=3, closed=False):
    a = [Vector(p) for p in points]
    q = []
    rr = []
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
    tube(q, rr if rr else radius, material, n, closed)


def rod(a, b, radius, material, n=8):
    tube([a, b], radius, material, n)


def hoop(p, rad, section, material, n=24, k=6, sy=1.):
    x, y, z = p
    tube([(x+rad*cos(TAU*i/n), y+rad*sy*sin(TAU*i/n), z)
          for i in range(n)], section, material, k, True)


def oval_xz(p, rx, rz, section, material, n=20, k=6):
    x, y, z = p
    tube([(x+rx*cos(TAU*i/n), y, z+rz*sin(TAU*i/n))
          for i in range(n)], section, material, k, True)


def polygon_xz(points, depth, material):
    front = [vertex((x, -depth/2, z)) for x, z in points]
    back = [vertex((x, depth/2, z)) for x, z in points]
    face(front, material)
    face(back[::-1], material)
    bridge(front, back, material, False)


def star_pts(rad, count=5, inner=.47):
    return [(rad*(1 if j % 2 == 0 else inner)*cos(pi/2+pi*j/count),
             rad*(1 if j % 2 == 0 else inner)*sin(pi/2+pi*j/count))
            for j in range(2*count)]


def plank(p, dims, material, b=.004):
    box(p, dims, material, b)


def light(name, typ, loc, target, power, color, size, angle=55):
    data = bpy.data.lights.new(name, typ)
    data.energy = power
    data.color = color
    ob = bpy.data.objects.new(name, data)
    C.objects.link(ob)
    ob.location = loc
    if typ == 'SPOT':
        data.spot_size = angle*D
        data.spot_blend = .72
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
    cyl((0, 0, .025), .041, .08, "iron", 14)
    cyl((0, 0, -.014), .043, .013, "brass", 14)
    cyl((0, 0, -.022), .034, .006, "opal", 12, 0)
    rod((0, 0, .06), (0, 0, .125), .009, "iron")


def lighting(cafe=False):
    xs = [-1.25, -.62, -.02, .62, 1.24]
    for i, x in enumerate(xs):
        loc = (x, .19 if not cafe else .32, 2.316)
        target = (x*.93 + .08*sin(i*4), .61 if not cafe else 1.43,
                  [.86, 1.16, .77, 1.14, .88][i])
        light("Warm 3000K display spot %02d" % i, 'SPOT', loc, target,
              39 if not cafe else 59, (1., .69, .425), .095, 62)
        direction = Vector(target)-Vector(loc)
        rot = direction.to_track_quat('-Z', 'Y').to_euler()
        put(spot_fixture, loc, tuple(rot), name="Adjustable brass spotlight")
    light("Street bounce | cool softbox", 'AREA', (0, -3, 1.8),
          (0, .6, 1.04), 72 if not cafe else 92, (.67, .80, 1.), 3.25)


# ---------------------------------------------------------------------------
# Shared architectural and Christmas dressing
# ---------------------------------------------------------------------------

def stage(style):
    cafe = style == "cafe"
    depth = 4.93 if cafe else 1.23
    wall_y = 4.94 if cafe else 1.265
    trim = "green trim" if style == "bread" else "walnut H"
    bg = {"bread": "green wall", "gift": "green wall",
          "coat": "grey plaster", "cafe": "plaster"}[style]
    box((0, .665 if not cafe else .32, .105),
        (3.27, 1.215 if not cafe else .53, .21), trim, .008)
    for i in range(9):
        x = -1.44 + i*.36
        box((x, .072, .115), (.349, .033, .185), "oak dark", .005)
        box((x, .052, .112), (.303, .009, .135), trim, .002)
    for z, w in [(.022, .029), (.208, .035), (.244, .022)]:
        box((0, .087, z), (3.28, .065, w), "oak", .004)
    if cafe:
        box((0, .304, .256), (3.28, .50, .045), "oak", .007)
    else:
        for j in range(7):
            box((0, .147+j*.17, .254), (3.26, .168, .045), "oak", .003)
    box((0, wall_y, 1.5), (3.34, .052, 3.30), bg, .001)
    for side in (-1, 1):
        box((side*1.652, .05+depth/2, 1.45),
            (.065, depth, 3.15), bg, .001)
        box((side*1.592, .11, 1.30), (.06, .088, 2.60), trim, .005)
        box((side*1.601, .068, 1.31), (.032, .025, 2.62), "oak", .003)
    box((0, .665 if not cafe else 2.48, 2.685),
        (3.34, depth, .07), "walnut H", .003)
    box((0, .15, 2.455), (3.28, .16, .175), trim, .008)
    box((0, .083, 2.378), (3.28, .056, .037), "oak", .004)
    box((0, .14, 2.35), (3.25, .04, .014), "brass", .002)
    if not cafe:
        for side in (-1, 1):
            for j in range(7):
                box((side*1.613, .18+j*.16, 1.35),
                    (.012, .012, 2.2), trim, .001)
        if style in ("bread", "gift"):
            for i in range(19):
                x = (i-9)*.177
                box((x, 1.225, 1.395), (.169, .023, 2.30), bg, .003)
                box((x-.077, 1.21, 1.395), (.008, .009, 2.29),
                    "green trim", .001)
            for z in (.38, 1.09, 2.19):
                box((0, 1.19, z), (3.22, .06, .045), "oak dark", .004)


def fir_spray(length=.20, density=10):
    # A woody twig with paired, tapering sprays of individual needles.
    rod((0, 0, 0), (length, 0, .015), .0028, "bark", 5)
    for i in range(density):
        t = (i+.42)/density
        x = length*t
        for sign in (-1, 1):
            length2 = length*(.13+.19*(1-t))*R(.8, 1.2)
            base = Vector((x, 0, .015*t))
            tip = base+Vector((length2*.65, sign*length2, R(-.009, .022)))
            rod(base, tip, .00115, "fir", 4)
            for j in range(5):
                q = base.lerp(tip, (j+.2)/5)
                direction = Vector((.014, sign*.012, R(-.005, .011)))
                w = Vector((-.0022, .002*sign, .001))
                a = vertex(q-w)
                b = vertex(q+w)
                c = vertex(q+direction*R(.7, 1.35))
                face((a, b, c), P(["fir", "fir", "fir light", "fir dark"]))


def garland(width, droop, depth, bulbs, berries=True):
    path = []
    for i in range(41):
        t = i/40
        path.append(((t-.5)*width, depth+.013*sin(19*t),
                     -droop*sin(pi*t)**2+.013*cos(13*t)))
    tube(path, .005, "fir dark", 5)
    count = int(width/.115)
    for i in range(count):
        t = (i+.3)/count
        x = (t-.5)*width
        z = -droop*sin(pi*t)**2
        with pose((x, depth, z), (R(-.7, .7), R(-.40, .4),
                                    R(-.45, .45)+(pi if i % 2 else 0))):
            fir_spray(R(.15, .235), 7)
        if berries and i % 3 == 1:
            for j in range(3):
                ell((x+R(-.015, .015), depth-.025+R(-.012, .012),
                     z+R(-.022, .018)), .008, "berry", 6, 4)
    for i in range(bulbs):
        t = (i+.5)/bulbs
        x = (t-.5)*width
        z = -droop*sin(pi*t)**2 + .017*sin(t*61)
        ell((x, depth-.036, z), (.006, .006, .009), "bulb", 7, 4)


def lantern():
    for z, rad, h in [(.015, .095, .03), (.039, .082, .019),
                      (.240, .084, .018), (.258, .096, .019)]:
        box((0, 0, z), (rad*2, rad*2, h), "brass", .005)
    for x in (-.072, .072):
        for y in (-.072, .072):
            rod((x, y, .04), (x, y, .244), .0055, "brass")
    # Thin clear panes, open at the top.
    for s in (-1, 1):
        box((s*.073, 0, .14), (.0015, .135, .18), "glass", 0)
        box((0, s*.073, .14), (.135, .0015, .18), "glass", 0)
    lathe((0, 0, .268), [(0, .119), (.016, .102), (.059, .037),
                          (.068, .036)], "brass", 4)
    cyl((0, 0, .343), .027, .024, "iron", 12)
    oval_xz((0, 0, .385), .035, .043, .004, "brass", 14, 5)
    cyl((0, 0, .103), .037, .116, "wax", 16, .003)
    rod((0, 0, .16), (0, 0, .175), .0018, "black", 5)
    lathe((0, 0, .173), [(0, .003), (.008, .009), (.02, .005),
                         (.035, .0008)], "flame", 9)


def tree(height, lit=True):
    h = height
    cyl((0, 0, .055*h), .12*h, .11*h, "oak dark", 12)
    rod((0, 0, .06*h), (0, 0, h), .019*h, "bark", 7)
    for tier in range(8):
        t = tier/8
        z = h*(.18+.10*tier)
        rad = h*(.31*(1-t)+.035)
        count = 9 if tier < 5 else 6
        for j in range(count):
            ang = TAU*j/count+tier*2.27+R(-.12, .12)
            with pose((0, 0, z), (0, R(.12, .43), ang)):
                end = rad*R(.82, 1.1)
                rod((0, 0, 0), (end, 0, .01*h), .0035*h, "fir dark", 4)
                for k in range(6):
                    u = (k+.2)/6
                    w = end*(.31*(1-u)+.045)
                    center = Vector((end*u, 0, .011*h*u))
                    for side in (-1, 1):
                        tip = center+Vector((end*.24, side*w, .035*h))
                        a = vertex(center+Vector((-.01*h, 0, -.012*h)))
                        b = vertex(center+Vector((.11*end, side*w*.35, .022*h)))
                        c = vertex(tip)
                        face((a, b, c), P(["fir", "fir dark", "fir light"]))
                        for m in range(3):
                            v = center.lerp(tip, m/3)
                            a = vertex(v+Vector((0, -.004*h, 0)))
                            b = vertex(v+Vector((.012*h, .004*h, .004*h)))
                            c = vertex(v+Vector((.055*h, side*.023*h,
                                                 R(.006, .051)*h)))
                            face((a, b, c), P(["fir", "fir light", "fir dark"]))
    if lit:
        points = []
        for i in range(76):
            t = i/75
            ang = 4.5*TAU*t
            rad = h*(.315*(1-t)+.026)
            points.append((rad*cos(ang), rad*sin(ang), h*(.16+.79*t)))
        tube(points, .0016, "fir dark", 4)
        for p in points[::3]:
            ell(p, .007, "bulb", 6, 4)


# ---------------------------------------------------------------------------
# 1. Bakery
# ---------------------------------------------------------------------------

def bakery_shelves():
    for j, z in enumerate((.755, 1.245, 1.735)):
        left, right = (-1.53, 1.53)
        front = .435 + j*.085
        depth = 1.19-front
        for k in range(4):
            box((0, front+depth*(k+.5)/4, z-.027),
                (3.08, depth/4-.002, .054), "oak", .004)
        box((0, front+.015, z-.047), (3.11, .045, .078), "oak dark", .006)
        box((0, front-.005, z-.020), (3.12, .022, .022), "oak", .004)
        box((0, front-.011, z-.056), (3.08, .009, .006), "brass", .001)
        for x in (-1.40, -.49, .49, 1.4):
            box((x, 1.123, z-.142), (.048, .078, .26), "walnut", .005)
            spline([(x, .61+j*.065, z-.064), (x, .80, z-.083),
                    (x, 1.04, z-.24), (x, 1.11, z-.257)],
                   .017, "iron", 7, 3)
    for x in (-1.52, 1.52):
        box((x, 1.128, 1.27), (.062, .095, 1.98), "walnut", .006)
    rod((-1.5, 1.072, 2.19), (1.5, 1.072, 2.19), .014, "brass", 10)
    for x in (-1.45, -.72, 0, .72, 1.45):
        rod((x, 1.08, 2.19), (x, 1.2, 2.19), .012, "brass", 8)


def loaf(kind, cuts, variant):
    # A sculpted superellipsoid with split and lifted crust along the scores.
    n, k = 44, 23
    rx, ry, rz = .153, .123, .125
    if cuts == 4:
        rx, ry, rz = .183, .102, .11
    last = None
    for j in range(k+1):
        u = j/k
        phi = -.42 + u*(pi/2+.42)
        ring = []
        for i in range(n):
            a = TAU*i/n
            xx = cos(phi)*cos(a)
            yy = cos(phi)*sin(a)
            zz = sin(phi)
            wav = (.016*sin(5*a+1.4*phi+variant)+
                   .012*sin(9*a-6*phi)+.009*cos(14*a+3*phi))
            x = rx*xx*(1+wav)
            y = ry*yy*(1+wav)
            z = rz*(zz+.42)+.002*sin(11*a+phi*15)*cos(phi)
            if j == 0:
                z = 0
            dist = 10.
            if zz > .14:
                if cuts == 2:
                    dist = min(abs(xx+.26*yy), abs(yy-.24*xx))
                elif cuts == 1:
                    dist = abs(xx+.32*yy+.08*sin(yy*4))
                else:
                    dist = min(abs(xx-(-.59+q*1.18/(cuts-1))+.24*yy)
                               for q in range(cuts))
                weight = min(1., (zz-.14)*3)
                z += (-.016*exp(-(dist/.065)**2)+
                      .0055*exp(-((dist-.11)/.05)**2))*weight
            ring.append(vertex((x, y, z)))
        if last:
            for i in range(n):
                a = TAU*(i+.5)/n
                pp = phi-(pi/2+.42)/k*.5
                xx, yy = cos(pp)*cos(a), cos(pp)*sin(a)
                if cuts == 2:
                    dist = min(abs(xx+.26*yy), abs(yy-.24*xx))
                elif cuts == 1:
                    dist = abs(xx+.32*yy+.08*sin(yy*4))
                else:
                    dist = min(abs(xx-(-.59+q*1.18/(cuts-1))+.24*yy)
                               for q in range(cuts))
                ma = kind
                if sin(pp) > .25 and dist < .069:
                    ma = "crumb" if dist < .048 else "cut"
                face((last[i], last[(i+1)%n], ring[(i+1)%n], ring[i]),
                     ma, True)
        else:
            face(ring[::-1], kind)
        last = ring
    face(last, kind)
    for j in range(17):
        a = R(0, TAU)
        u = R(.19, 1.08)
        ell((rx*cos(a)*cos(u), ry*sin(a)*cos(u),
             rz*(sin(u)+.42)), (R(.002, .005), .003, .002),
            P([kind, "cut", kind]), 5, 3)


def baguette(variant):
    # Length axis is local Z.
    n, k = 18, 35
    last = None
    for j in range(k+1):
        t = j/k
        w = (.041+.002*sin(t*29+variant))*max(.035, sin(pi*t))**.37
        ring = []
        for i in range(n):
            a = TAU*i/n
            x = w*cos(a)
            y = w*.87*sin(a)
            dd = min(abs(t-(.18+.158*q)-x*1.6) for q in range(5))
            if sin(a) < -.23:
                y += .008*exp(-(dd/.022)**2)
            ring.append(vertex((x+.008*sin(t*4+variant),
                                y+.006*sin(t*5), .68*t)))
        if last:
            for i in range(n):
                a = TAU*(i+.5)/n
                d = min(abs(t-.014-(.18+.158*q)-w*cos(a)*1.6)
                        for q in range(5))
                ma = "crumb" if d < .017 and sin(a) < -.35 else "gold crust"
                face((last[i], last[(i+1)%n], ring[(i+1)%n], ring[i]),
                     ma, True)
        else:
            face(ring[::-1], "gold crust")
        last = ring
    face(last, "gold crust")


def basket(tall):
    h = .32 if tall else .153
    rx = .184 if tall else .275
    sy = .86 if tall else .68
    n = 28
    lathe((0, 0, 0), [(0, rx*.79), (.014, rx*.82),
                       (h*.88, rx), (h, rx*.985),
                       (h-.009, rx*.935), (.025, rx*.756)],
          "rush dark", n, sy)
    rows = 18 if tall else 10
    for j in range(rows):
        t = (j+.55)/rows
        rr = rx*(.816+.192*t)
        points = []
        for i in range(48):
            a = TAU*i/48
            q = rr+.0032*cos(12*a+j*pi)
            points.append((q*cos(a), q*sy*sin(a), h*t))
        tube(points, .0055 if tall else .005, "rush", 5, True)
    for i in range(24):
        a = TAU*i/24
        rod((rx*.81*cos(a), rx*.81*sy*sin(a), .008),
            (rx*cos(a), rx*sy*sin(a), h), .004, "rush dark", 5)
    for j in (-1, 1):
        hoop((0, 0, h+j*.004), rx, .007, "rush", 32, 6, sy)
    if not tall:
        for s in (-1, 1):
            spline([(s*.215, -.091, .12), (s*.29, -.065, .20),
                    (s*.303, .013, .218), (s*.264, .098, .133)],
                   .008, "rush", 6, 4)


def basket_linen(color):
    rows = []
    for j in range(9):
        t = j/8
        z = .067+.109*sin(t*pi*.79)
        rr = .14+.16*t
        if t > .73:
            z -= (t-.73)*.25
        row = []
        for i in range(32):
            a = TAU*i/32
            q = rr+.009*sin(a*7+.6*j)
            row.append(vertex((q*cos(a), .68*q*sin(a),
                               z+.013*cos(6*a+j*.3)+.006*sin(11*a))))
        if rows:
            bridge(rows[-1], row, color)
        rows.append(row)
    face(rows[0][::-1], color)
    tube([tuple(Vector(V[i])) for i in rows[-1]], .002, color, 4, True)


def pretzel():
    # Twisted crossing with different depths at the two crossovers.
    p = [(-.086, -.005, .009), (-.066, -.017, -.027),
         (-.025, -.017, -.033), (.025, .009, .016),
         (.068, .008, .054), (.105, 0, .048),
         (.121, 0, .013), (.105, 0, -.036),
         (.065, 0, -.063), (0, 0, -.073),
         (-.065, 0, -.063), (-.105, 0, -.036),
         (-.121, 0, .013), (-.105, 0, .048),
         (-.068, 0, .054), (-.025, -.010, .018),
         (.025, -.020, -.033), (.066, -.014, -.027),
         (.086, -.005, .009)]
    widths = [.010, .011, .011, .012, .013, .014, .015, .016,
              .017, .019, .017, .016, .015, .014, .013, .012,
              .011, .011, .010]
    spline(p, widths, "pretzel", 9, 3)
    for i in range(33):
        j = random.randrange(len(p)-1)
        a = Vector(p[j]).lerp(Vector(p[j+1]), R(.1, .9))
        a.y -= widths[j]*.93
        a.z += R(-.006, .006)
        box(a, (R(.0015, .004), .0026, R(.002, .0045)),
            "icing", 0, (R(0, 1), R(0, 1), R(0, 1)))


def braid():
    for j in range(3):
        pts = []
        rr = []
        for i in range(23):
            t = i/22
            a = t*TAU*2.35+j*TAU/3
            q = max(.15, sin(pi*t))**.45
            pts.append(((t-.5)*.235, .030*cos(a)*q,
                        .038+.016*sin(a)*q))
            rr.append(.023*q)
        tube(pts, rr, "gold crust" if j != 1 else "pastry", 8)


def croissant():
    pts = []
    radii = []
    for i in range(39):
        t = i/38
        a = (t-.5)*2.52
        q = sin(pi*t)**.64
        rad = (.008+.039*q)*(1+.09*cos(t*TAU*8))
        pts.append((.116*sin(a), .092*(1-cos(a)), .014+.030*q))
        radii.append((rad, rad*.85))
    tube(pts, radii, "pastry", 12)
    for j in range(1, 9):
        t = j/9
        a = (t-.5)*2.52
        q = sin(pi*t)**.64
        rad = .008+.039*q
        center = Vector((.116*sin(a), .092*(1-cos(a)), .014+.030*q))
        u = Vector((-.092*sin(a), .116*cos(a), 0)).normalized()
        ring = []
        for k in range(12):
            ang = TAU*k/12
            ring.append(center+u*(rad*.96*cos(ang))+
                        Vector((.003*sin(ang), 0, rad*.87*sin(ang))))
        tube(ring, .0026, "pastry light", 4, True)


def stollen():
    for i in range(2):
        with pose((0, (-.031 if i == 0 else .036), .059),
                  (0, .025, 0)):
            ell((0, 0, 0), (.228, .078 if not i else .060,
                              .063 if not i else .055),
                "stollen", 24, 11, .045)
    for i in range(28):
        x = R(-.202, .202)
        y = R(-.066, .066)
        z = .058+.064*sqrt(max(.1, 1-(x/.235)**2-(y/.12)**2))
        ell((x, y, z), (R(.005, .021), R(.004, .012), .003),
            "icing", 6, 3)


def jamjar(color, fabric):
    lathe((0, 0, 0), [(0, .041), (.006, .047), (.082, .047),
                       (.097, .039), (.105, .039)], color, 14)
    cyl((0, 0, .105), .044, .015, "brass", 14)
    last = None
    for j in range(4):
        rr = [.008, .045, .048, .061][j]
        z = [.119, .117, .099, .078][j]
        ring = []
        for i in range(20):
            a = TAU*i/20
            r = rr+.004*(j/3)*sin(8*a)
            ring.append(vertex((r*cos(a), r*sin(a),
                                z+.006*(j/3)*cos(7*a))))
        if last:
            bridge(last, ring, fabric)
        else:
            face(ring, fabric)
        last = ring
    hoop((0, 0, .096), .049, .0025, "rush", 20, 5)
    box((0, -.047, .05), (.052, .002, .035), "paper", .001)


def ginger_cookie(shape):
    if shape == "heart":
        pts = []
        for i in range(32):
            t = TAU*i/32
            pts.append((.005*16*sin(t)**3,
                        .005*(13*cos(t)-5*cos(2*t)-2*cos(3*t)-cos(4*t))))
        pts.reverse()
    else:
        pts = star_pts(.086, 6, .54)
    polygon_xz(pts, .021, "ginger")
    tube([(x*.83, -.012, z*.83) for x, z in pts],
         .0032, "icing", 5, True)
    for i in range(6):
        a = i*TAU/6
        ell((.021*cos(a), -.013, .021*sin(a)), .004, "icing", 6, 3)
    ell((0, -.014, 0), .007, "berry", 7, 4)


def copper_pan():
    lathe((0, 0, 0), [(-.038, .093), (-.034, .121),
                       (-.012, .145), (.022, .151),
                       (.03, .144), (.024, .138),
                       (-.008, .132), (-.026, .106)], "copper", 26)
    hoop((0, 0, .027), .146, .006, "brass", 26)
    box((0, .215, .008), (.031, .172, .017), "brass", .004)
    hoop((0, .31, .009), .021, .005, "brass", 12)


def bread_board():
    box((0, 0, .015), (.55, .286, .03), "oak", .012)
    box((.305, 0, .015), (.105, .088, .026), "oak", .01)
    hoop((.34, 0, .029), .014, .0025, "walnut H", 12, 4)


def pastry_tray():
    box((0, 0, .012), (.69, .39, .022), "iron", .009)
    box((0, 0, .025), (.66, .36, .007), "paper", .003)
    for s in (-1, 1):
        box((0, s*.19, .032), (.69, .012, .036), "iron", .003)
        box((s*.34, 0, .032), (.012, .37, .036), "iron", .003)


def ribbon_drop(length, color):
    box((0, 0, length/2), (.012, .003, length), color, .001)
    for s in (-1, 1):
        spline([(0, 0, .013), (s*.024, -.003, .035),
                (s*.042, 0, .02), (s*.021, .004, .006),
                (0, 0, .013)], .0035, color, 5, 2)


C = collections["bread"]
put(stage, args=("bread",), name="Bakery | oak plinth and green panelling")
put(bakery_shelves, name="Three deep oak shelves and forged brackets")
put(garland, (0, .33, 2.36), args=(3.05, .055, 0, 27, True),
    name="Bakery | evergreen pelmet")

# Stage
for x, y, ang in [(-1.19, .42, -.10), (-.61, .50, .12)]:
    put(basket, (x, y, .278), (0, 0, ang), args=(False,), name="Rush bread basket")
    put(basket_linen, (x, y, .281), (0, 0, ang),
        args=("linen",), name="Draped basket linen")
    for j in range(3):
        put(loaf, (x+(j-1)*.117, y+R(-.044, .044), .381+j*.018),
            (R(.12, .36), (j-1)*-.49, R(-.24, .24)), R(.92, 1.06),
            (P(["crust", "rye"]), P([1, 2]), j), name="Leaning sourdough boule")

put(pastry_tray, (.08, .382, .28), (0, 0, -.055), name="Black pastry tray")
for row in range(2):
    for j in range(3):
        put(croissant, (-.14+j*.222+R(-.01, .01), .24+row*.157, .31),
            (0, 0, R(-.17, .17)), R(.87, .99), name="Rolled butter croissant")

put(bread_board, (.746, .40, .28), (0, 0, .08), name="Stollen serving board")
put(stollen, (.73, .398, .31), (0, 0, .075), name="Christmas stollen")
for i in range(3):
    put(jamjar, (.61+.119*i, .205+R(-.012, .012), .28),
        (0, 0, R(-.25, .25)), R(.88, 1.05),
        (P(["jam", "honey"]), P(["red", "linen", "forest"])),
        name="Preserve jar with cloth cover")

put(basket, (1.302, .47, .28), args=(True,), name="Tall woven baguette hamper")
for j in range(9):
    a = TAU*j/9
    put(baguette, (1.30+.102*cos(a), .46+.083*sin(a), .353),
        (R(-.16, .12)+.11*sin(a), .18*cos(a), R(-.38, .38)),
        R(.88, 1.12), (j % 3,), name="Scored French baguette")

# First shelf
for i in range(4):
    x = -1.31+i*.305
    for back in range(2):
        put(loaf, (x+R(-.02, .02), .65+back*.235, .758+back*.026),
            (R(.06, .24), R(-.09, .09), R(-.32, .32)),
            R(.91, 1.08), (P(["rye", "crust"]), P([1, 2]), i % 3),
            name="Flour-dusted country loaf")
for i in range(4):
    put(braid, (.02+i*.265, .62+R(-.025, .025), .763),
        (0, 0, R(-.14, .14)), R(.94, 1.06), name="Plaited milk bread")
for j in range(3):
    put(loaf, (.19+.32*j, .901, .758), (.19, .05, R(-.25, .25)),
        1.03, ("gold crust", 4, j), name="Golden scored batard")
for i in range(4):
    put(jamjar, (1.12+(i%2)*.15, .60+(i//2)*.16, .758),
        (0, 0, R(-.4, .4)), 1.1, ("jam", P(["linen", "red"])),
        name="Mountain berry jam")

# Second shelf
for i in range(2):
    x = -1.17+i*.62
    put(basket, (x, .792, 1.248), args=(False,), name="Woven shelf basket")
    put(basket_linen, (x, .792, 1.249), args=("ivory",), name="Linen napkin")
    for j in range(3):
        put(loaf, (x+(j-1)*.122, .774+R(-.045, .045), 1.337+.022*j),
            (.25, (1-j)*.53, R(-.3, .3)), .94,
            (P(["rye", "crust"]), 2, j), name="Rustic round sourdough")
for j in range(5):
    put(pretzel, (.016+j*.29, .642+R(-.025, .025), 1.354),
        (-.19, R(-.18, .18), R(-.12, .12)), R(.91, 1.05),
        name="Knotted salted pretzel")
    put(braid, (.02+j*.29, .908, 1.254), (0, 0, R(-.12, .12)),
        .97, name="Glazed braid")

# Upper shelf
for i in range(7):
    x = -1.32+i*.432
    put(loaf, (x, .84+R(-.035, .04), 1.741),
        (.19, R(-.14, .14), R(-.16, .16)), R(.91, 1.06),
        (P(["gold crust", "crust", "rye"]), 4, i % 3), name="Upper shelf loaf")
for i in range(4):
    put(jamjar, (-1.38+.15*i, .673, 1.741), (0, 0, R(-.3, .3)),
        .92, (P(["jam", "honey"]), P(["linen", "red"])),
        name="Cloth-topped jam jar")

put(copper_pan, (1.20, .975, 2.005), (pi/2, 0, -.16), .91,
    name="Hanging copper preserving pan")
for j in range(9):
    x = -1.385+j*.345+R(-.02, .02)
    z = 2.06+R(-.11, .075)
    put(ribbon_drop, (x, .315, z+.058),
        args=(round(2.346-z-.058, 3), P(["red", "wine", "silk"])),
        name="Satin hanging ribbon")
    put(ginger_cookie, (x, .315, z),
        (R(-.12, .12), R(-.19, .19), R(-.16, .16)), R(.78, 1.10),
        ("heart" if j % 2 == 0 else "star",), name="Iced gingerbread ornament")
lighting()

# ---------------------------------------------------------------------------
# 2. Coffee house
# ---------------------------------------------------------------------------

def cafe_room():
    for i in range(25):
        y = .14+i*.197
        box((0, y, .001), (3.24, .193, .045), "floor", .002)
    for side in (-1, 1):
        for i in range(25):
            y = .15+i*.196
            box((side*1.599, y, .55), (.034, .187, 1.10), "walnut", .003)
            box((side*1.576, y, .55), (.012, .151, .92), "oak dark", .002)
        for z in (.12, 1.075, 1.13):
            box((side*1.571, 2.50, z), (.077, 4.87, .045), "oak dark", .004)
    for i in range(17):
        x = (i-8)*.192
        box((x, 4.888, .59), (.182, .047, 1.17), "walnut", .003)
    for z in (.13, 1.14, 1.21):
        box((0, 4.844, z), (3.24, .089, .053), "oak dark", .004)
    for y in (.80, 2.05, 3.31, 4.55):
        box((0, y, 2.557), (3.23, .113, .16), "walnut H", .008)
    for x in (-1.19, -.4, .4, 1.19):
        box((x, 2.5, 2.633), (.13, 4.86, .09), "walnut", .005)


def round_table():
    lathe((0, 0, 0), [(0, .226), (.018, .237), (.038, .226),
                       (.062, .15), (.086, .10), (.118, .062),
                       (.17, .045), (.225, .045), (.245, .069),
                       (.276, .064), (.31, .042), (.58, .04),
                       (.606, .068), (.645, .08), (.674, .175)],
          "walnut", 20)
    hoop((0, 0, .242), .066, .005, "brass", 18)
    cyl((0, 0, .698), .356, .054, "oak", 32, .008)
    cyl((0, 0, .671), .335, .022, "walnut H", 32)
    hoop((0, 0, .685), .352, .004, "brass", 32)


def bentwood_chair():
    for x in (-.161, .161):
        for y in (-.155, .155):
            s1 = 1 if x > 0 else -1
            s2 = 1 if y > 0 else -1
            spline([(s1*.198, s2*.194, .015), (s1*.181, s2*.17, .19),
                    (x, y, .40), (x*.96, y*.96, .456)],
                   [.014, .016, .018, .019], "walnut", 7, 3)
    hoop((0, 0, .205), .206, .012, "walnut H", 22, 7, .88)
    hoop((0, 0, .445), .227, .022, "walnut H", 26, 8, .91)
    cyl((0, 0, .447), .208, .018, "rush dark", 24, .003, .91)
    for i in range(-7, 8):
        x = i*.025
        q = sqrt(max(.001, .199**2-x*x))
        rod((x, -.9*q, .46), (x, .9*q, .46), .0027, "rush", 4)
        rod((-q, x*.9, .462), (q, x*.9, .462), .0028, "rush", 4)
    spline([(-.162, .14, .425), (-.191, .194, .60),
            (-.189, .213, .825), (-.122, .226, .93),
            (0, .226, .958), (.122, .226, .93),
            (.189, .213, .825), (.191, .194, .60), (.162, .14, .425)],
           .018, "walnut", 8, 4)
    spline([(-.123, .172, .469), (-.146, .205, .65),
            (-.101, .214, .791), (0, .219, .825),
            (.101, .214, .791), (.146, .205, .65), (.123, .172, .469)],
           .012, "oak dark", 7, 4)


def sheepskin():
    grid = []
    for j in range(22):
        t = j/21
        if t < .52:
            y = -.19+t*.76
            z = .495+.018*sin(t*6)
        else:
            q = (t-.52)/.48
            y = .207+.055*sin(q*pi)
            z = .49+.47*q
        w = .19+.024*sin(t*18)+.013*cos(t*33)
        row = []
        for i in range(13):
            u = (i/12-.5)*2
            row.append(vertex((w*u, y+.011*cos(u*11+t*7),
                               z+.014*sin(u*14+t*7)+.008*cos(u*28))))
        if grid:
            bridge(grid[-1], row, "sheep", True, False)
        grid.append(row)
    for i in range(96):
        t = R(0, 1)
        u = R(-.18, .18)
        if t < .52:
            y, z = -.19+t*.76, .51
        else:
            y, z = .197, .49+.47*(t-.52)/.48
        ell((u, y, z+R(-.012, .013)), (.021, .018, .019),
            "sheep", 6, 4, .1)


def cup(color, full=True):
    lathe((0, 0, 0), [(0, .026), (.003, .046),
                       (.008, .071), (.012, .074), (.015, .069),
                       (.011, .038)], color, 18)
    lathe((0, 0, .012), [(0, .026), (.006, .032), (.026, .041),
                          (.061, .047), (.066, .048), (.068, .044),
                          (.058, .042), (.025, .035), (.012, .026)],
          color, 20)
    hoop((0, 0, .079), .046, .0015, "brass", 18, 4)
    spline([(.039, 0, .065), (.067, 0, .069), (.075, 0, .051),
            (.064, 0, .032), (.036, 0, .03)], .005, color, 6, 3)
    if full:
        cyl((0, 0, .068), .041, .003, "coffee", 18, 0)
        hoop((0, 0, .070), .031, .0023, "cream", 16, 4)
    rod((-.066, -.035, .018), (.011, -.065, .02), .0024, "chrome", 5)
    ell((-.069, -.033, .018), (.009, .006, .002), "chrome", 7, 4)


def newspaper():
    for i in range(5):
        box((0, 0, .0025*i), (.247, .176, .002), "paper", .0004,
            (0, 0, .009*i))
    for i in range(7):
        box((-.061+i*.018, -.007, .011), (.0012, .133, .0005), "grey", 0)
    box((.073, .012, .011), (.069, .078, .0007), "grey", 0)
    rod((-.12, -.086, .009), (.12, -.086, .009), .004, "paper", 5)


def cake_stand():
    lathe((0, 0, 0), [(0, .095), (.009, .11), (.017, .095),
                       (.025, .052), (.045, .03), (.099, .02),
                       (.115, .051), (.13, .15), (.14, .16),
                       (.148, .157)], "porcelain", 22)
    for j in range(3):
        cyl((0, 0, .165+j*.033), .124, .029, "cake", 22, .003)
        cyl((0, 0, .18+j*.033), .126, .009, "cream", 22)
    cyl((0, 0, .252), .126, .015, "cream", 22, .004)
    for i in range(12):
        a = TAU*i/12
        ell((.1*cos(a), .1*sin(a), .268), (.014, .014, .017),
            "cream", 7, 5)
        ell((.1*cos(a), .1*sin(a), .283), .008, "berry", 6, 4)


def counter():
    box((0, 0, .487), (2.40, .60, .97), "walnut", .012)
    for i in range(6):
        x = (i-2.5)*.388
        box((x, -.311, .495), (.362, .034, .838), "oak dark", .005)
        box((x, -.332, .495), (.311, .014, .76), "walnut", .004)
        box((x, -.343, .49), (.271, .009, .71), "walnut H", .003)
    for z in (.073, .898, .964):
        box((0, -.333, z), (2.46, .078, .058), "walnut H", .007)
    box((0, 0, 1.005), (2.49, .738, .079), "oak", .012)
    rod((-1.15, -.402, .187), (1.15, -.402, .187), .017, "brass", 10)
    for x in (-1.1, -.36, .36, 1.1):
        rod((x, -.31, .14), (x, -.402, .187), .012, "brass")


def espresso_machine():
    box((0, 0, .165), (.672, .385, .305), "chrome", .029)
    box((0, -.079, .247), (.691, .282, .154), "iron", .022)
    box((0, -.201, .257), (.672, .058, .118), "chrome", .013)
    for x in (-.303, .303):
        box((x, -.17, .156), (.057, .084, .25), "brass", .012)
    box((0, -.225, .035), (.70, .215, .055), "chrome", .012)
    for j in range(13):
        x = -.29+j*.048
        box((x, -.244, .065), (.009, .15, .008), "iron", .001)
    for x in (-.166, .111):
        cyl((x, -.205, .178), .069, .044, "brass", 16)
        cyl((x, -.207, .15), .051, .019, "chrome", 16)
        rod((x, -.212, .15), (x+.103, -.325, .14), .012, "black")
        rod((x, -.214, .145), (x, -.217, .119), .008, "chrome")
    for x in (-.24, -.15, -.06, .03, .12, .21):
        with pose((x, -.235, .271), (pi/2, 0, 0)):
            cyl((0, 0, 0), .019, .015, "brass", 12)
            cyl((0, 0, .01), .012, .008, "black", 12)
    with pose((0, -.24, .316), (pi/2, 0, 0)):
        cyl((0, 0, 0), .048, .021, "brass", 18)
        cyl((0, 0, .013), .038, .009, "porcelain", 18)
        rod((0, 0, .019), (.019, .023, .019), .0025, "black", 5)
    spline([(.28, -.18, .2), (.35, -.236, .189),
            (.36, -.30, .095), (.33, -.305, .078)],
           .009, "chrome", 7, 3)
    for z in (.348, .371):
        rod((-.32, -.16, z), (.32, -.16, z), .006, "brass")
    for x in (-.31, .31):
        rod((x, -.16, .33), (x, -.16, .379), .007, "brass")


def cake_cabinet():
    box((0, 0, .025), (.695, .417, .05), "walnut H", .007)
    for z in (.07, .235, .41):
        box((0, 0, z), (.66, .383, .008), "glass", .002)
        for side in (-1, 1):
            box((0, side*.197, z), (.695, .014, .017), "brass", .002)
    for x in (-.334, .334):
        for y in (-.191, .191):
            rod((x, y, .047), (x, y, .447), .008, "brass")
        box((x, 0, .251), (.004, .381, .39), "glass", .001)
    box((0, -.195, .246), (.654, .004, .384), "glass", .001)
    box((0, 0, .446), (.70, .414, .036), "walnut H", .006)
    for tier in range(2):
        for j in range(4):
            x = -.246+j*.165
            z = .077+tier*.165
            cyl((x, -.031, z+.009), .073, .014, "porcelain", 12)
            cyl((x, -.031, z+.043), .059, .058, "cake", 12, .003)
            cyl((x, -.031, z+.075), .061, .012, "cream", 12)
            for k in range(3):
                ell((x+.025*cos(TAU*k/3), -.031+.025*sin(TAU*k/3),
                     z+.092), .011, "berry", 6, 4)


def bottle(color):
    lathe((0, 0, 0), [(0, .031), (.008, .037), (.128, .037),
                       (.15, .032), (.172, .016), (.234, .014),
                       (.24, .019), (.251, .019)], color, 12)
    cyl((0, 0, .255), .018, .017, "brass", 10)
    cyl((0, 0, .087), .0375, .058, "paper", 12, .0005)


def coffee_tin(color):
    cyl((0, 0, .084), .059, .168, color, 16, .003)
    cyl((0, 0, .171), .061, .014, "brass", 16)
    hoop((0, 0, .014), .059, .002, "brass", 16, 4)
    hoop((0, 0, .141), .059, .002, "brass", 16, 4)


def back_shelves():
    for x in (-.84, .84):
        for side in (-1, 1):
            box((x+side*.625, 4.681, 1.817), (.05, .32, 1.342),
                "walnut", .004)
        for z in (1.29, 1.61, 1.94, 2.28):
            box((x, 4.672, z), (1.29, .346, .044), "oak dark", .005)
            box((x, 4.493, z), (1.31, .027, .058), "oak", .004)
            rod((x-.601, 4.47, z+.053), (x+.601, 4.47, z+.053),
                .0065, "brass", 7)


def clock():
    with pose((0, 0, 0), (pi/2, 0, 0)):
        cyl((0, 0, 0), .242, .067, "iron", 36, .006)
        cyl((0, 0, .034), .219, .011, "porcelain", 36)
        hoop((0, 0, .043), .221, .008, "brass", 36)
        for i in range(12):
            a = TAU*i/12
            rod((.177*sin(a), .177*cos(a), .045),
                (.202*sin(a), .202*cos(a), .045),
                .0045 if i % 3 else .007, "black", 5)
        rod((0, 0, .05), (-.087, .076, .05), .009, "black", 6)
        rod((0, 0, .055), (.136, .077, .055), .006, "black", 6)
        cyl((0, 0, .059), .017, .012, "brass", 12)


def pendant(length):
    rod((0, 0, 0), (0, 0, -length), .0045, "black", 6)
    cyl((0, 0, -.018), .059, .036, "brass", 12)
    lathe((0, 0, -length), [(-.06, .065), (-.02, .059),
                              (0, .027), (.025, .02)], "brass", 16)
    lathe((0, 0, -length-.055),
          [(-.221, .077), (-.213, .115), (-.181, .157),
           (-.137, .185), (-.09, .18), (-.046, .149),
           (-.015, .091), (0, .054)], "opal", 24)
    hoop((0, 0, -length-.271), .094, .006, "brass", 20)


def tiled_stove():
    box((0, 0, .81), (.592, .61, 1.62), "tile", .014)
    for j in range(9):
        for i in range(4):
            x = -.223+i*.149
            z = .108+j*.173
            box((x, -.314, z), (.143, .028, .166), "tile", .006)
            if j % 2 == 0:
                with pose((x, -.331, z), (pi/2, 0, 0)):
                    hoop((0, 0, 0), .046, .003, "tile", 12, 4)
        for s in (-1, 1):
            for i in range(4):
                box((s*.305, -.225+i*.15, .108+j*.173),
                    (.021, .143, .166), "tile", .005)
    for z in (.044, .59, 1.58, 1.66):
        box((0, 0, z), (.675, .678, .062), "tile", .011)
    box((0, -.344, .373), (.33, .044, .359), "iron", .018)
    box((0, -.368, .373), (.269, .014, .28), "black", .009)
    for i in range(5):
        rod((-.106+i*.053, -.381, .249),
            (-.106+i*.053, -.381, .497), .006, "iron")
    rod((.11, -.388, .36), (.157, -.388, .36), .012, "brass")
    cyl((0, .05, 2.078), .103, .808, "iron", 16)


def wooden_bench():
    for x in (-.48, .48):
        for y in (-.145, .145):
            box((x, y, .216), (.056, .056, .432), "walnut", .006)
    for i in range(4):
        box((0, -.147+i*.098, .46), (1.17, .095, .061), "oak", .006)
    for x in (-.49, .49):
        box((x, .165, .68), (.047, .05, .5), "walnut", .005)
    for z in (.65, .805):
        box((0, .168, z), (1.17, .052, .119), "oak", .006)


C = collections["cafe"]
put(stage, args=("cafe",), name="Coffee house | street ledge and enclosing walls")
put(cafe_room, name="Coffee house | parquet, wainscot and ceiling beams")
put(garland, (0, .19, .355), args=(3.03, .047, 0, 35, True),
    name="Lit fir garland on the window ledge")
for x in (-1.27, 1.27):
    put(lantern, (x, .291, .279), (0, 0, R(-.13, .13)), 1.02,
        name="Brass ledge lantern")
    light("Ledge candle glow", 'POINT', (x, .27, .477), None,
          1.15, (1., .48, .20), .068)

table_positions = [(-.840, 1.245, .08), (.729, 1.635, -.17),
                   (-.213, 2.553, .16)]
for index, (x, y, a) in enumerate(table_positions):
    put(round_table, (x, y, .024), (0, 0, a), name="Round oak cafe table")
    angles = [[-.12, 2.67, 1.38], [.41, 2.87, 1.68],
              [-.54, 2.90, 1.42]][index]
    for j, ang in enumerate(angles):
        cx, cy = x+.512*cos(ang), y+.512*sin(ang)
        rot = ang-pi/2
        put(bentwood_chair, (cx, cy, .025), (0, 0, rot),
            R(.95, 1.016), name="Bentwood chair with woven cane seat")
        if index == 0 and j == 1:
            put(sheepskin, (cx, cy, .027), (0, 0, rot),
                name="Curled sheepskin over chair")
    for j in range(2):
        ang = a+pi*j+.27
        put(cup, (x+.217*cos(ang), y+.18*sin(ang), .751),
            (0, 0, R(-.7, .7)), R(.94, 1.07),
            ("porcelain", True), name="Coffee cup, saucer and teaspoon")
    if index == 1:
        put(cake_stand, (x-.019, y+.004, .751), s=.88,
            name="Cream gateau on porcelain pedestal")
    else:
        put(newspaper, (x-.026, y-.075, .753),
            (0, 0, R(-.37, .37)), name="Folded morning paper")

put(counter, (-.19, 3.938, .025), name="Dark walnut service counter")
put(espresso_machine, (-.606, 3.90, 1.07), name="Chrome and brass espresso machine")
for i in range(4):
    put(cup, (-.825+.145*i, 3.903, 1.412), (0, 0, R(-.5, .5)),
        .76, ("porcelain", False), name="Warming espresso cup")
put(cake_cabinet, (.441, 3.88, 1.07), name="Glass confectionery case")
put(back_shelves, name="Back bar shelving")
for side in (-1, 1):
    for level, z in enumerate((1.315, 1.635, 1.965)):
        for j in range(7):
            x = side*.84+(j-3)*.164
            if level == 0:
                for k in range(2):
                    put(cup, (x, 4.611, z+k*.061),
                        (0, 0, R(-.3, .3)), .79,
                        ("porcelain", False), name="Stacked china")
            elif level == 1 or (j+level) % 3 == 0:
                put(bottle, (x, 4.607+R(-.04, .05), z),
                    (0, 0, R(-.2, .2)), R(.76, 1.09),
                    (P(["bottle", "amber"]),), name="Back bar bottle")
            else:
                put(coffee_tin, (x, 4.599, z), (0, 0, R(-.23, .23)),
                    R(.77, 1.15), (P(["paint green", "paint red", "iron"]),),
                    name="Brass-rimmed coffee tin")
put(clock, (0, 4.378, 2.118), s=.93, name="Station clock without lettering")
put(tiled_stove, (1.237, 3.299, .022), s=.91, name="Green ceramic tiled stove")
put(wooden_bench, (1.343, 2.35, .023), (0, 0, -pi/2), .88,
    name="Stove-side oak bench")

for i, (x, y, ln) in enumerate([(-.89, 1.3, .447), (.77, 1.95, .553),
                                (-.17, 3.04, .40)]):
    put(pendant, (x, y, 2.543), args=(ln,), name="Opal pendant lamp")
    light("Pendant pool %d" % i, 'POINT', (x, y, 2.543-ln-.318),
          None, 11., (1., .66, .376), .15)
light("Back bar warm wash", 'AREA', (0, 3.285, 2.378),
      (0, 4.53, 1.4), 28, (1., .69, .45), 1.85)
lighting(True)

# ---------------------------------------------------------------------------
# 3. Souvenirs, folk art and Christmas gifts
# ---------------------------------------------------------------------------

def crate():
    for s in (-1, 1):
        for j in range(3):
            z = .056+j*.10
            box((0, s*.18, z), (.586, .025, .087), "crate", .004)
            box((s*.285, 0, z), (.024, .342, .087), "crate", .004)
        for x in (-.25, .25):
            box((x, s*.159, .153), (.04, .038, .301), "pine V", .003)
            for z in (.059, .251):
                ell((x, s*.194, z), (.004, .002, .004), "iron", 6, 3)
    for j in range(4):
        box((0, -.139+j*.093, .309), (.591, .089, .023), "crate", .003)
    for s in (-1, 1):
        box((0, s*.18, .313), (.614, .034, .03), "pine", .003)


def birch_slice():
    lathe((0, 0, 0), [(0, .209), (.013, .215), (.079, .211),
                       (.094, .206)], "birch", 30, .89, True, .032)
    cyl((0, 0, .095), .196, .009, "pine", 30, .002, .89)
    for j in range(5):
        hoop((.006, 0, .101), .041+.03*j, .0011, "oak", 25, 4, .87)
    for j in range(13):
        a = TAU*j/13
        box((.211*cos(a), .187*sin(a), R(.02, .075)),
            (.019, .005, .004), "bark", 0, (0, 0, a+pi/2))


def ribbon(points, width, material, n=2):
    # Flat, slightly thick satin ribbon following a bent centre line.
    pts = [Vector(p) for p in points]
    rings = []
    for j, p in enumerate(pts):
        tangent = (pts[min(j+1, len(pts)-1)]-pts[max(0, j-1)]).normalized()
        axis = Vector((0, 1, 0))
        if abs(tangent.dot(axis)) > .94:
            axis = Vector((1, 0, 0))
        u = (axis-tangent*tangent.dot(axis)).normalized()*width*.5
        v = tangent.cross(u).normalized()*.0012
        ring = [vertex(p-u-v), vertex(p+u-v), vertex(p+u+v), vertex(p-u+v)]
        if rings:
            bridge(rings[-1], ring, material, False)
        rings.append(ring)
    face(rings[0][::-1], material)
    face(rings[-1], material)


def bow(color):
    for side in (-1, 1):
        pts = []
        for i in range(17):
            t = TAU*i/16
            pts.append((side*(.051-.048*cos(t)),
                        .009*sin(t)+side*.007,
                        .024+.031*sin(t)+.017*(1-cos(t))))
        ribbon(pts, .026, color)
        ribbon([(0, 0, .023), (side*.047, -.014, .014),
                (side*.089, -.035, .01), (side*.122, -.066, .003)],
               .022, color)
    ell((0, 0, .029), (.025, .022, .019), color, 9, 5)


def present(color, band):
    box((0, 0, .108), (.292, .235, .216), color, .009)
    box((0, 0, .212), (.307, .246, .029), color, .006)
    for x in (-.149, .149):
        box((x, 0, .11), (.003, .031, .218), band, .001)
    for y in (-.119, .119):
        box((0, y, .11), (.032, .003, .218), band, .001)
    box((0, 0, .229), (.309, .032, .004), band, .001)
    box((0, 0, .23), (.033, .248, .004), band, .001)
    with pose((0, 0, .233)):
        bow(band)


def wooden_animal(species, color):
    # Carved animal in profile; tapering legs, haunches, neck and muzzle.
    cow = species == "cow"
    ibex = species == "ibex"
    h = .116 if cow else .143
    ell((-.009, 0, h+.051), (.119, .048, .068), color, 15, 8, .025)
    ell((-.095, 0, h+.056), (.057, .051, .066), color, 11, 6)
    for sign in (-1, 1):
        for x in (-.092, .081):
            dx = R(-.016, .016)
            spline([(x, sign*.029, h+.047), (x+dx, sign*.035, h-.006),
                    (x+dx*.5, sign*.036, .062), (x+dx*.3, sign*.036, .015)],
                   [.024, .017, .011, .009], color, 7, 2)
            ell((x+dx*.3+.004, sign*.036, .012),
                (.016, .012, .012), "horn", 7, 4)
    neck = .205 if cow else .265
    spline([(.058, 0, h+.056), (.091, 0, h+.081),
            (.112, 0, neck), (.119, 0, neck+.026)],
           [.043, .039, .03, .027], color, 9, 3)
    ell((.138, 0, neck+.026), (.05, .035, .038), color, 12, 7)
    ell((.178, 0, neck+.009), (.034, .031, .023),
        "skin wood" if cow else color, 10, 6)
    for side in (-1, 1):
        ell((.15, side*.031, neck+.036), .005, "black", 6, 4)
        with pose((.12, side*.039, neck+.052), (side*.65, 0, -.3)):
            ell((0, 0, 0), (.023, .011, .012), color, 8, 5)
        if cow:
            spline([(.124, side*.019, neck+.05), (.12, side*.043, neck+.069),
                    (.125, side*.058, neck+.085)],
                   [.008, .006, .0013], "horn", 6, 3)
        elif ibex:
            spline([(.129, side*.017, neck+.053), (.115, side*.027, neck+.095),
                    (.076, side*.03, neck+.147), (.017, side*.037, neck+.16),
                    (-.012, side*.039, neck+.132)],
                   [.012, .011, .009, .006, .0018], "horn", 7, 3)
        else:
            spline([(.124, side*.022, neck+.05), (.111, side*.037, neck+.10),
                    (.089, side*.046, neck+.144), (.09, side*.055, neck+.178)],
                   [.007, .006, .004, .0015], "oak", 6, 3)
            for j in range(2):
                rod((.106-j*.011, side*(.038+.007*j), neck+.105+.03*j),
                    (.135-j*.011, side*(.05+.008*j), neck+.14+.035*j),
                    .003, "oak", 5)
    spline([(-.113, 0, h+.079), (-.157, 0, h+.055),
            (-.165, -.006, h-.002)], [.01, .007, .003], color, 6, 3)
    if cow:
        for x, z, rx, rz in [(-.071, h+.069, .035, .039),
                              (.021, h+.038, .028, .031)]:
            ell((x, -.043, z), (rx, .006, rz), "walnut", 9, 5)
        with pose((.099, 0, neck-.012), (0, -.4, 0)):
            hoop((0, 0, 0), .037, .007, "red", 14, 5)
        ell((.12, -.009, neck-.055), (.017, .014, .02), "brass", 8, 5)


def cowbell():
    lathe((0, 0, .022), [(0, .089), (.009, .095), (.022, .088),
                          (.084, .067), (.126, .052), (.147, .037),
                          (.156, .019)], "brass", 18, .77)
    hoop((0, 0, .03), .092, .005, "brass", 18, 6, .77)
    ell((0, 0, .014), .015, "iron", 8, 5)
    oval_xz((0, 0, .19), .033, .025, .007, "brass", 12)
    for s in (-1, 1):
        spline([(s*.021, 0, .193), (s*.042, 0, .222),
                (s*.059, 0, .32), (s*.059, 0, .39)],
               .018, "leather", 8, 3)
        for j in range(5):
            z = .232+j*.03
            x = s*(.045+.013*min(1, j/3))
            for side in (-1, 1):
                rod((x, -.017, z), (x+side*.008, -.018, z+.009),
                    .0025, "silk" if j % 2 else "red", 4)
    spline([(-.059, 0, .38), (-.049, 0, .421),
            (0, 0, .435), (.049, 0, .421), (.059, 0, .38)],
           .018, "leather", 7, 3)


def tiny_chalet():
    box((0, 0, .042), (.108, .080, .084), "oak", .002)
    for side in (-1, 1):
        box((side*.031, 0, .102), (.083, .104, .012),
            "snow", .002, (0, side*.59, 0))
    box((0, -.042, .024), (.023, .004, .048), "walnut", .001)
    for x in (-.034, .034):
        box((x, -.043, .048), (.021, .004, .022), "bulb", .001)
    box((.035, .02, .113), (.014, .015, .058), "walnut", .001)


def globe():
    lathe((0, 0, 0), [(0, .11), (.009, .12), (.024, .12),
                       (.036, .109), (.055, .106), (.066, .119),
                       (.077, .114)], "walnut H", 22)
    hoop((0, 0, .056), .109, .004, "brass", 22, 5)
    cyl((0, 0, .077), .106, .019, "snow", 20)
    with pose((-.023, -.016, .088), (0, 0, -.16), .85):
        tiny_chalet()
    for x, y, h in [(.054, .027, .142), (-.058, .042, .109)]:
        for j in range(4):
            lathe((x, y, .089+j*h*.18),
                  [(0, h*(.22-j*.038)), (h*.40, .001)],
                  "fir" if j % 2 else "fir light", 8)
    # Continuous thin-walled sphere.
    profile = []
    for i in range(17):
        t = -.77+(pi/2+.77)*i/16
        profile.append((.163+.136*sin(t), max(.0005, .136*cos(t))))
    for i in reversed(range(17)):
        t = -.77+(pi/2+.77)*i/16
        profile.append((.163+.134*sin(t), max(.0004, .134*cos(t))))
    lathe((0, 0, 0), profile, "glass", 26, caps=False)
    for j in range(20):
        x, y, z = R(-.083, .083), R(-.077, .077), R(.11, .26)
        if x*x+y*y+(z-.163)**2 < .121**2:
            ell((x, y, z), .0022, "snow", 5, 3)


def nutcracker(color):
    cyl((0, 0, .014), .084, .028, "walnut H", 16)
    for s in (-1, 1):
        x = s*.033
        cyl((x, 0, .107), .026, .159, "ivory", 10)
        cyl((x, 0, .078), .029, .091, "black", 10)
        box((x, -.018, .042), (.06, .084, .037), "black", .007)
        hoop((x, 0, .118), .03, .004, "brass", 10, 4)
    lathe((0, 0, .172), [(0, .068), (.031, .064),
                          (.136, .083), (.164, .085)], color, 14, .73)
    cyl((0, 0, .213), .073, .028, "black", 14, .002, .76)
    box((0, -.058, .214), (.035, .009, .024), "brass", .002)
    for j in range(3):
        for s in (-1, 1):
            ell((s*.025, -.056, .25+.029*j), .006, "brass", 6, 4)
            rod((0, -.062, .24+.029*j),
                (s*.045, -.055, .253+.029*j), .0027, "silk", 5)
    for s in (-1, 1):
        cyl((s*.095, 0, .262), .025, .145, color, 10)
        cyl((s*.095, 0, .328), .032, .025, "brass", 10)
        cyl((s*.095, 0, .207), .027, .026, "brass", 10)
        ell((s*.095, 0, .178), .024, "skin wood", 8, 5)
    cyl((0, 0, .391), .067, .114, "skin wood", 16)
    for s in (-1, 1):
        ell((s*.026, -.061, .409), (.009, .005, .01), "black", 7, 5)
        ell((s*.026, -.066, .413), .0026, "ivory", 5, 3)
        spline([(0, -.067, .38), (s*.026, -.077, .385),
                (s*.052, -.068, .37)], [.006, .01, .002],
               "black", 6, 3)
    box((0, -.067, .353), (.056, .013, .031), "ivory", .002)
    for i in range(5):
        box((-.022+i*.011, -.075, .353), (.0015, .002, .028), "black", 0)
    ell((0, -.072, .394), (.009, .011, .014), "skin wood", 7, 5)
    lathe((0, 0, .441), [(0, .075), (.016, .084), (.098, .072),
                          (.116, .077)], "black", 14)
    for z in (.457, .545):
        hoop((0, 0, z), .079 if z < .5 else .074, .005, "brass", 14)
    box((0, -.077, .496), (.03, .007, .041), "brass", .003)
    ell((0, 0, .577), (.019, .019, .027), "brass", 8, 5)


def enamel_mug(color):
    lathe((0, 0, 0), [(0, .048), (.007, .055), (.113, .056),
                       (.122, .061), (.125, .057), (.119, .052),
                       (.013, .051)], color, 18)
    hoop((0, 0, .122), .058, .004, "navy", 18, 5)
    spline([(.051, 0, .098), (.088, 0, .1), (.099, 0, .061),
            (.086, 0, .028), (.054, 0, .027)], .007, color, 6, 3)


def knit_hat(color, accent):
    lathe((0, 0, 0), [(0, .103), (.014, .112), (.064, .112),
                       (.079, .104), (.13, .095), (.17, .072),
                       (.189, .042), (.196, .013)], color, 22, .89)
    for j in range(25):
        a = TAU*j/25
        rod((.109*cos(a), .097*sin(a), .012),
            (.111*cos(a), .099*sin(a), .065), .0034, color, 4)
    for z in (.079, .122):
        hoop((0, 0, z), .104 if z < .1 else .098,
             .004, accent, 22, 5, .89)
    for i in range(12):
        a = TAU*i/12
        with pose((.101*cos(a), .09*sin(a), .101), (0, 0, a+pi/2)):
            for s in (-1, 1):
                rod((0, 0, 0), (s*.012, 0, .012), .003, accent, 4)
                rod((0, 0, 0), (s*.012, 0, -.012), .003, accent, 4)
    ell((0, 0, .218), (.045, .044, .044), accent, 12, 7, .1)
    for i in range(13):
        a = TAU*i/13
        ell((.033*cos(a), .033*sin(a), .22+R(-.015, .015)),
            .014, accent, 6, 4, .15)


def mitten(color, accent):
    ell((0, 0, .105), (.061, .028, .088), color, 12, 8, .025)
    lathe((0, 0, 0), [(0, .049), (.012, .055),
                       (.047, .055), (.06, .05)], accent, 14, .55)
    with pose((.047, 0, .093), (0, .59, 0)):
        ell((0, 0, 0), (.023, .024, .053), color, 9, 6)
    for s in (-1, 1):
        rod((0, -.029, .113), (s*.025, -.022, .135), .0035, accent, 5)
        rod((0, -.029, .113), (s*.025, -.022, .09), .0035, accent, 5)
    for j in range(8):
        x = -.043+.012*j
        rod((x, -.025, .004), (x, -.025, .047), .002, color, 4)


def straw_star():
    pts = star_pts(.127, 8, .39)
    tube([(x, 0, z) for x, z in pts], .0033, "rush", 5, True)
    for j in range(8):
        a = j*TAU/8
        for k in (-1, 0, 1):
            t = a+.057*k
            rod((.012*cos(t), -.002, .012*sin(t)),
                (.123*cos(t), 0, .123*sin(t)), .0019, "rush", 4)
    oval_xz((0, -.004, 0), .041, .041, .003, "red", 16, 5)
    oval_xz((0, -.004, 0), .018, .018, .003, "rush", 12, 5)


def bauble(color):
    ell((0, 0, 0), .066, color, 18, 11)
    cyl((0, 0, .068), .017, .019, "brass", 10)
    oval_xz((0, 0, .087), .011, .014, .0028, "brass", 10, 4)
    for j in (-1, 1):
        hoop((0, 0, j*.021), .0623, .0018, "silk", 18, 4)


def sledge():
    for s in (-1, 1):
        x = s*.186
        spline([(x, 0, 0), (x, 0, .77), (x, -.025, .94),
                (x, -.096, 1.024), (x, -.185, 1.032),
                (x, -.214, .951)],
               .021, "oak", 8, 4)
        spline([(x, .014, 0), (x, .014, .777), (x, -.012, .939),
                (x, -.075, 1.012)], .006, "iron", 6, 3)
        for z in (.15, .45, .746):
            rod((x, 0, z), (x, -.117, z), .016, "oak", 7)
    for j in range(5):
        box((-.148+j*.074, -.128, .451), (.065, .035, .803), "pine V", .009)
    for z in (.125, .443, .762):
        box((0, -.099, z), (.414, .038, .041), "oak", .005)
    spline([(-.186, -.212, .95), (-.29, -.254, .76),
            (-.24, -.254, .54), (.13, -.235, .61),
            (.186, -.212, .95)], .006, "rush", 6, 4)


def cotton_snow():
    for i in range(38):
        x = R(-1.53, 1.53)
        y = R(.12, .91)
        ell((x, y, .288+R(-.008, .014)),
            (R(.078, .24), R(.053, .15), R(.015, .038)),
            "snow", 9, 5, .13)


C = collections["gift"]
put(stage, args=("gift",), name="Gift shop | old green timber backdrop")
put(cotton_snow, name="Hand-laid cotton snow")
put(garland, (0, .317, 2.355), args=(3.03, .098, 0, 34, True),
    name="Gift shop | lit evergreen swags")

crate_layout = [
    (-1.214, .801, .3, -.035, 1.), (-.582, .874, .3, .045, 1.05),
    (.083, .856, .3, -.036, .98), (.729, .862, .3, .05, 1.02),
    (1.286, .84, .302, -.041, .78),
    (-1.185, .84, .632, .053, .94), (-.56, .897, .645, -.056, .97),
    (.724, .886, .634, -.067, .92),
    (-.89, .91, .957, -.04, .94), (.757, .913, .942, .044, .90)
]
for x, y, z, a, s in crate_layout:
    put(crate, (x, y, z), (0, 0, a), s, name="Weathered slatted display crate")

put(sledge, (.095, 1.123, .701), (-.062, -.18, .06), 1.38,
    name="Old wooden children's sledge")
for x, y, z, s in [(-1.345, .537, .313, 1.03), (-.528, .382, .313, 1.10),
                    (.297, .343, .312, .90), (.908, .416, .313, 1.07),
                    (-.217, .716, .630, .84), (.656, .747, 1.247, .90)]:
    put(birch_slice, (x, y, z), (0, 0, R(-.5, .5)), s,
        name="Natural birch riser")

for x, y, z, h in [(-1.318, .886, 1.00, .96),
                    (1.285, .851, .576, 1.35),
                    (.34, .862, .627, .68)]:
    put(tree, (x, y, z), (0, 0, R(-.8, .8)), args=(h, True),
        name="Miniature fir with fairy lights")

gift_colors = [("red", "silk"), ("forest", "red"), ("paper", "wine"),
               ("wine", "ivory"), ("sage", "silk"), ("blue", "linen")]
for i, (x, y, z, s) in enumerate([
    (-1.417, .267, .322, .76), (-1.043, .31, .316, 1.04),
    (-.799, .46, .326, .73), (-1.03, .322, .568, .64),
    (.08, .261, .314, .72), (.633, .289, .311, .92),
    (1.267, .274, .311, 1.06), (1.32, .293, .567, .69),
    (-.27, .80, .643, .73), (-.65, .86, 1.296, .84),
    (.97, .863, .972, .73), (-1.301, .821, .959, .54)
]):
    put(present, (x, y, z), (0, 0, R(-.28, .28)), s,
        gift_colors[i % len(gift_colors)], name="Wrapped parcel with satin bow")

for i, (x, y, z, a, s) in enumerate([
    (-1.28, .502, .425, .13, .84), (-.529, .37, .43, -.13, .94),
    (.305, .335, .405, .10, .80), (.884, .414, .425, -.19, .84),
    (-.91, .761, 1.279, .12, 1.06), (.674, .744, 1.342, -.16, 1.14)
]):
    put(wooden_animal, (x, y, z), (0, 0, a), s,
        (["cow", "ibex", "deer"][i % 3],
         ["pine V", "oak", "walnut"][i % 3]),
        name="Hand-carved alpine animal")

for x, y, z, s in [(-1.119, .665, .966, .85),
                    (.036, .665, .636, 1.05),
                    (.896, .701, .962, .86)]:
    put(globe, (x, y, z), (0, 0, R(-.28, .28)), s,
        name="Glass snow globe with chalet and fir")

for x, y, z, s, co in [(-.533, .744, .977, .89, "paint red"),
                         (-.292, .754, .969, .77, "paint green"),
                         (1.031, .696, 1.209, .79, "paint red"),
                         (.499, .628, .637, .80, "paint green")]:
    put(nutcracker, (x, y, z), (0, 0, R(-.12, .12)), s, (co,),
        name="Painted wooden nutcracker")

for x, y, z, co in [(-.733, .21, .314, "enamel"),
                     (-.89, .19, .318, "paint red"),
                     (.49, .169, .322, "enamel"),
                     (-1.383, .683, .642, "paint green")]:
    put(enamel_mug, (x, y, z), (0, 0, R(-.45, .45)), .89,
        (co,), name="Enamel mountain mug")

for x, y, z, color in [(-.232, .245, .321, "red"),
                       (.979, .227, .329, "forest"),
                       (-.714, .642, .643, "blue")]:
    put(knit_hat, (x, y, z), (0, 0, R(-.23, .23)), .94,
        (color, "ivory"), name="Ribbed wool bobble hat")
for i in range(4):
    put(mitten, (-.424+i*.109, .156, .351), (-1.33, .08, R(-.17, .17)),
        .8, ("red" if i < 2 else "forest", "ivory"), name="Knitted mitten")

for x, y, z in [(-1.477, .698, .649), (.402, .521, .332),
                (1.431, .575, .334)]:
    put(lantern, (x, y, z), (0, 0, R(-.16, .16)), .78,
        name="Little brass candle lantern")
    light("Gift lantern glow", 'POINT', (x, y-.04, z+.156), None,
          .58, (1., .45, .18), .048)

for i, x in enumerate((-1.28, -.335, .151, 1.225)):
    z = 1.618+R(-.08, .10)
    put(cowbell, (x, .468, z), (0, 0, R(-.19, .19)), .84,
        name="Alpine bell with embroidered leather collar")
    put(ribbon_drop, (x, .468, z+.357),
        args=(round(2.355-z-.357, 3), "leather"), name="Bell suspension strap")

for i in range(13):
    x = -1.45+i*.241+R(-.024, .024)
    z = 1.995+R(-.186, .165)
    y = R(.24, .402)
    if i % 3 == 0:
        put(straw_star, (x, y, z), (0, R(-.31, .31), R(-.18, .18)),
            R(.77, 1.03), name="Woven straw star")
        off = .108
    else:
        put(bauble, (x, y, z), (0, 0, R(-.38, .38)), R(.70, 1.11),
            (P(["bauble", "brass", "paint green"]),), name="Blown glass ornament")
        off = .075
    put(ribbon_drop, (x, y, z+off),
        args=(round(2.35-z-off, 3), "silk"), name="Gold ornament thread")
lighting()

# ---------------------------------------------------------------------------
# 4. Mountain fashion
# ---------------------------------------------------------------------------

def fashion_architecture():
    # Fine mineral plaster with dark reveal mouldings.
    for x in (-1.48, 1.48):
        box((x, 1.203, 1.39), (.041, .055, 2.23), "walnut", .004)
        box((x, 1.169, 1.39), (.009, .014, 2.22), "brass", .001)
    for z in (.375, 2.276):
        box((0, 1.198, z), (2.98, .051, .044), "walnut H", .004)
    for x in (-.77, .77):
        box((x, 1.231, 1.332), (.012, .013, 1.857), "stone", .001)
    box((0, .737, .31), (2.79, .741, .065), "oak dark", .008)
    box((0, .371, .332), (2.81, .034, .025), "brass", .003)


def tailored_surface(profile, color, n=32, folds=.003, chambers=0,
                     seam=False, front_open=False, offset=(0, 0, 0)):
    x0, y0, z0 = offset
    rings = []
    for j, entry in enumerate(profile):
        z, a, b = entry[:3]
        cy = entry[3] if len(entry) > 3 else 0
        row = []
        for i in range(n):
            t = TAU*i/n
            dr = folds*(.6*sin(7*t+z*4)+.42*cos(11*t-z*2)+
                        .29*sin(17*t+z*6))
            if chambers:
                dr += .002*sin(t*3+z*8)
            y = (b+dr)*sin(t)+cy
            x = (a+dr)*cos(t)
            row.append(vertex((x+x0, y+y0, z+z0)))
        if rings:
            bridge(rings[-1], row, color)
        else:
            face(row[::-1], color)
        rings.append(row)
    face(rings[-1], color)
    return rings


def dummy_stand():
    lathe((0, 0, 0), [(0, .193), (.013, .206), (.029, .204),
                       (.044, .176), (.054, .105), (.073, .074),
                       (.106, .049), (.135, .041), (.152, .051),
                       (.174, .045), (.201, .029), (.247, .022),
                       (.49, .022), (.511, .036), (.538, .036),
                       (.56, .022), (.72, .022)], "walnut", 20)
    for z, rad in [(.143, .048), (.519, .038), (.607, .027)]:
        hoop((0, 0, z), rad, .004, "brass", 16)
    tailored_surface([(.545, .142, .105), (.58, .169, .119),
                      (.71, .181, .121), (.835, .151, .106),
                      (.95, .176, .121), (1.065, .215, .14),
                      (1.16, .223, .123), (1.204, .195, .111),
                      (1.24, .109, .083), (1.276, .071, .067),
                      (1.37, .068, .063)], "linen", 24, .001)
    cyl((0, 0, 1.376), .077, .022, "walnut", 18)
    lathe((0, 0, 1.38), [(0, .039), (.019, .042), (.038, .025),
                           (.056, .019), (.072, .029), (.09, .023),
                           (.101, .008)], "brass", 16)
    ell((0, 0, 1.484), .013, "brass", 8, 5)


def quilt_body(color):
    sections = [(.494, .213, .145), (.59, .219, .155),
                (.69, .218, .157), (.79, .211, .15),
                (.89, .21, .151), (.99, .237, .167),
                (1.09, .252, .17), (1.18, .26, .152),
                (1.23, .213, .124)]
    profile = []
    for i in range(len(sections)-1):
        z, a, b = sections[i]
        zz, aa, bb = sections[i+1]
        for j in range(5):
            t = j/5
            puff = .0155*sin(pi*t)**.77
            profile.append((z+(zz-z)*t, a+(aa-a)*t+puff,
                            b+(bb-b)*t+puff))
    profile.append(sections[-1])
    tailored_surface(profile, color, 36, .0024, 1)
    for z, a, b in sections:
        hoop((0, 0, z), a+.001, .0019, "wine", 32, 4, b/a)
    for side in (-1, 1):
        pts = [(side*.207, 0, 1.161), (side*.262, -.002, 1.105),
               (side*.296, -.012, .99), (side*.324, -.034, .85),
               (side*.341, -.046, .725), (side*.338, -.064, .611),
               (side*.327, -.085, .552)]
        for j in range(6):
            a, b = Vector(pts[j]), Vector(pts[j+1])
            r0, r1 = .094-.005*j, .094-.005*(j+1)
            pp, rr = [], []
            for k in range(6):
                t = k/5
                pp.append(a.lerp(b, t))
                rr.append(r0+(r1-r0)*t+.010*sin(t*pi))
            tube(pp, rr, color, 12)
        with pose((side*.327, -.085, .544), (0, side*.08, 0)):
            cyl((0, 0, 0), .067, .064, "wine", 14)
            for j in range(12):
                t = TAU*j/12
                rod((.066*cos(t), .066*sin(t), -.026),
                    (.066*cos(t), .066*sin(t), .025), .0017, "parka", 4)
        spline([(side*.095, -.159, .698), (side*.142, -.139, .757),
                (side*.183, -.106, .821)], .006, "wine", 6, 3)
        spline([(side*.095, -.163, .701), (side*.142, -.143, .758),
                (side*.183, -.111, .823)], .0022, "brass", 5, 3)
    # Central placket and individually visible zip teeth.
    for side in (-1, 1):
        spline([(side*.012, -.15, .504), (side*.012, -.168, .694),
                (side*.012, -.164, .869), (side*.012, -.181, 1.064),
                (side*.012, -.165, 1.161), (side*.012, -.13, 1.243)],
               .007, "wine", 6, 3)
    for j in range(46):
        z = .515+j*.0155
        y = -.158-.025*exp(-((z-1.05)/.22)**2)
        if z > 1.16:
            y += (z-1.16)*.58
        box((.0025*(-1)**j, y-.004, z), (.013, .005, .004), "brass", 0)
    box((0, -.163, 1.178), (.017, .012, .04), "brass", .003)
    oval_xz((0, -.173, 1.147), .009, .019, .0028, "brass", 10, 4)


def parka_hood():
    # A deep gathered hood with a lined opening and separate fur ruff.
    rows = []
    for j in range(10):
        u = j/9
        ring = []
        for i in range(29):
            t = -.19*pi+1.38*pi*i/28
            x = (.185-.08*u)*cos(t)
            z = 1.251+(.182-.069*u)*sin(t)-.018*u
            y = -.113+.224*u+.028*sin(t)
            ring.append(vertex((x, y, z)))
        if rows:
            bridge(rows[-1], ring, "parka", True, False)
        rows.append(ring)
    pts = []
    for i in range(38):
        t = -.19*pi+1.38*pi*i/37
        pts.append((.188*cos(t), -.12+.028*sin(t), 1.251+.184*sin(t)))
    tube(pts, .028, "fur", 9)
    for i in range(58):
        t = -.19*pi+1.38*pi*i/57
        x, y, z = .188*cos(t), -.126+.028*sin(t), 1.251+.184*sin(t)
        ell((x+R(-.011, .011), y+R(-.017, .012), z+R(-.009, .009)),
            (R(.015, .027), R(.019, .031), R(.019, .033)),
            "fur", 7, 5, .15)
        for j in range(4):
            a = Vector((x, y-.017, z))
            b = a+Vector((R(-.022, .022), R(-.022, -.005), R(-.027, .019)))
            w = Vector((.0022, 0, .001))
            face((vertex(a-w), vertex(a+w), vertex(b)), "fur")
    for side in (-1, 1):
        spline([(side*.111, -.085, 1.199),
                (side*.094, -.156, 1.143),
                (side*.088, -.164, 1.044)], .003, "linen", 5, 3)
        cyl((side*.088, -.164, 1.039), .006, .024, "brass", 8)


def loden_coat():
    profile = [(.284, .248, .159), (.303, .254, .164),
               (.393, .245, .16), (.55, .231, .153),
               (.707, .21, .143), (.814, .188, .135),
               (.932, .201, .151), (1.062, .23, .16),
               (1.154, .240, .134), (1.208, .212, .118),
               (1.243, .139, .094)]
    tailored_surface(profile, "loden", 38, .0065)
    for side in (-1, 1):
        spline([(side*.192, .001, 1.162), (side*.25, -.002, 1.119),
                (side*.28, -.02, .967), (side*.307, -.056, .789),
                (side*.308, -.075, .584), (side*.30, -.09, .514)],
               [.076, .085, .078, .072, .065, .063], "loden", 13, 5)
        with pose((side*.30, -.09, .539), (0, side*.04, 0)):
            hoop((0, 0, 0), .064, .004, "forest", 14, 5)
        # Bound pocket welts
        spline([(side*.085, -.15, .605), (side*.141, -.132, .653),
                (side*.191, -.101, .719)], .009, "forest", 6, 3)
        spline([(side*.082, -.156, .601), (side*.141, -.138, .649),
                (side*.19, -.108, .715)], .0023, "sage", 5, 3)
        # Lapels
        pts = [(side*.027, -.167, .918), (side*.154, -.125, 1.137),
               (side*.117, -.119, 1.172), (side*.173, -.083, 1.19),
               (side*.103, -.091, 1.252), (side*.039, -.117, 1.236)]
        front = [vertex(p) for p in pts]
        face(front, "loden")
        tube(pts, .0035, "forest", 5, True)
    spline([(.035, -.164, .29), (.032, -.164, .541),
            (.027, -.146, .789), (.026, -.164, .99)],
           .0045, "forest", 5, 4)
    for j in range(6):
        z = .465+j*.113
        y = -.166+.021*exp(-((z-.78)/.14)**2)
        with pose((.043, y-.006, z), (pi/2, 0, 0)):
            cyl((0, 0, 0), .0185, .009, "horn", 12, .002)
            for x in (-.005, .005):
                for y2 in (-.005, .005):
                    cyl((x, y2, .005), .0017, .002, "black", 5, 0)
    for side in (-1, 1):
        spline([(side*.18, -.098, 1.145), (side*.161, -.107, .895),
                (side*.17, -.107, .706), (side*.204, -.108, .32)],
               .0018, "forest", 4, 4)


def scarf():
    for j in range(3):
        pts = []
        for i in range(26):
            t = TAU*i/26
            pts.append((.137*cos(t), .108*sin(t)-.013,
                        1.217+j*.035+.027*cos(t+.35*j)))
        tube(pts, (.034, .045), "camel", 9, True)
    for side in (-1, 1):
        rows = []
        length = .415 if side < 0 else .318
        for j in range(19):
            t = j/18
            z = 1.241-length*t
            x0 = side*(.045+.044*t)+.019*sin(t*5)
            y0 = -.151-.052*sin(t*pi*.75)
            row = []
            for i in range(10):
                u = i/9-.5
                x = x0+u*.094
                y = y0+.009*cos(u*TAU*2.7+t*5)
                row.append(vertex((x, y, z+.008*sin(u*7+t*5))))
            if rows:
                bridge(rows[-1], row, "wine" if j in (15, 17) else "camel",
                       True, False)
            rows.append(row)
        for i in range(10):
            p = Vector(V[rows[-1][i]])
            rod(p, p+Vector((R(-.008, .008), -.004, R(-.041, -.021))),
                .002, "camel", 4)


def norwegian(color, accent):
    profile = [(.542, .186, .139), (.58, .191, .142),
               (.631, .196, .142), (.77, .204, .145),
               (.916, .207, .149), (1.046, .226, .156),
               (1.15, .239, .134), (1.198, .212, .117),
               (1.232, .125, .087), (1.267, .086, .08)]
    tailored_surface(profile, color, 36, .004)
    for side in (-1, 1):
        pts = [(side*.19, 0, 1.145), (side*.249, 0, 1.104),
               (side*.28, -.011, .991), (side*.294, -.029, .862),
               (side*.312, -.048, .74), (side*.324, -.074, .597)]
        spline(pts, [.077, .082, .078, .071, .067, .058],
               color, 12, 4)
        for j in range(4):
            z = .733+j*.042
            x = side*(.313-(z-.733)*.13)
            with pose((x, -.045, z), (0, side*.1, 0)):
                hoop((0, 0, 0), .069, .005 if j in (0, 3) else .003,
                     accent, 14, 5)
        for j in range(8):
            t = TAU*j/8
            x = side*.301+.069*cos(t)
            y = -.038+.069*sin(t)
            for s in (-1, 1):
                rod((x, y, .795), (x+s*.012, y-.004, .813),
                    .003, accent, 4)
                rod((x, y, .795), (x+s*.012, y-.004, .777),
                    .003, accent, 4)
        cyl((side*.324, -.074, .594), .061, .069, color, 14)
        for j in range(15):
            a = TAU*j/15
            rod((side*.324+.06*cos(a), -.074+.06*sin(a), .561),
                (side*.324+.06*cos(a), -.074+.06*sin(a), .627),
                .002, accent, 4)
    for z, a, b in [(.584, .192, .144), (.62, .197, .145),
                    (.972, .219, .155), (1.012, .223, .158),
                    (1.104, .236, .148), (1.139, .24, .142)]:
        hoop((0, 0, z), a+.002, .0043, accent, 32, 5, b/a)
    # Geometric eight-pointed wool motifs around the chest.
    for j in range(16):
        t = TAU*j/16
        x, y = .232*cos(t), .156*sin(t)
        with pose((x, y, 1.057), (0, 0, t+pi/2)):
            for a in range(8):
                u = TAU*a/8
                rod((0, 0, 0), (.027*cos(u), 0, .029*sin(u)),
                    .0036, accent, 4)
                if a % 2 == 0:
                    for s in (-1, 1):
                        rod((.014*cos(u), 0, .015*sin(u)),
                            (.023*cos(u)+s*.008*sin(u), 0,
                             .025*sin(u)-s*.008*cos(u)), .0024, accent, 4)
    for z in (1.241, 1.261, 1.281):
        hoop((0, 0, z), .092, .012, color, 20, 6, .91)


def gilet():
    # Open-front, lightly padded waistcoat panels.
    for side in (-1, 1):
        last = None
        for j in range(25):
            t = j/24
            z = .628+.571*t
            a = .212+.038*sin(t*pi*.78)
            b = .15+.025*sin(t*pi*.92)
            puff = .009*sin(t*pi*6)**2
            gap = .10+.31*max(0, (t-.62)/.38)
            row = []
            for i in range(15):
                u = i/14
                angle = -pi/2+gap+(pi-gap)*u
                x = side*(a+puff)*cos(angle)
                y = (b+puff)*sin(angle)
                if t > .736 and .30 < u < .66:
                    x *= 1-.12*(t-.736)/.264
                row.append(vertex((x, y, z)))
            if last:
                if side == 1:
                    bridge(last, row, "gilet", True, False)
                else:
                    bridge(row, last, "gilet", True, False)
            last = row
        edge = []
        for i in range(15):
            t = i/14
            z = .628+.571*t
            a = .212+.038*sin(t*pi*.78)
            b = .15+.025*sin(t*pi*.92)
            gap = .10+.31*max(0, (t-.62)/.38)
            edge.append((side*a*sin(gap), -b*cos(gap)-.008, z))
        tube(edge, .0065, "dark leather", 6)
        for j in range(5):
            z = .685+.084*j
            ell((side*.029, -.168, z), .005, "brass", 6, 4)
        spline([(side*.079, -.151, .715), (side*.168, -.11, .778),
                (side*.184, -.10, .791)], .006, "dark leather", 6, 3)


def folded_sweater(color):
    # Rounded rectangle section, rolled edges and tucked sleeves.
    def roll(p, size, ma):
        x, y, z = p
        a, b, h = size
        rings = []
        for zz, sc in [(-h*.5, .89), (-h*.36, .98), (0, 1),
                       (h*.35, .98), (h*.5, .90)]:
            ring = []
            for i in range(24):
                t = TAU*i/24
                xx = math.copysign(abs(cos(t))**.40, cos(t))
                yy = math.copysign(abs(sin(t))**.40, sin(t))
                ring.append(vertex((x+xx*a*.5*sc, y+yy*b*.5*sc,
                                    z+zz+.0017*sin(3*t+zz*41))))
            if rings:
                bridge(rings[-1], ring, ma)
            else:
                face(ring[::-1], ma)
            rings.append(ring)
        face(rings[-1], ma)
    roll((0, 0, .031), (.36, .264, .062), color)
    roll((.015, -.026, .067), (.319, .205, .038), color)
    spline([(-.146, -.105, .074), (-.098, -.119, .08),
            (.051, -.121, .081), (.145, -.095, .074)], .004, color, 6, 3)
    for i in range(12):
        x = -.13+i*.023
        rod((x, -.128, .018), (x, -.13, .042), .0015, color, 4)


def console():
    for x in (-1.28, 1.28):
        for y in (-.113, .113):
            lathe((x, y, 0), [(0, .033), (.026, .039), (.056, .028),
                               (.209, .022), (.255, .035), (.294, .039),
                               (.332, .026), (.369, .041)], "walnut", 12)
    box((0, 0, .389), (2.82, .354, .056), "oak", .009)
    box((0, -.143, .338), (2.66, .033, .072), "walnut H", .005)
    box((0, -.166, .362), (2.75, .013, .011), "brass", .002)
    for x in (-.869, 0, .869):
        box((x, -.166, .33), (.816, .014, .054), "oak dark", .003)
        ell((x, -.181, .33), .012, "brass", 8, 5)


def leather_boot(color):
    # Sculpted toe box, welt, heel, ankle and curved shaft.
    for z, sy, ma in [(.012, 1., "black"), (.029, .99, "dark leather")]:
        with pose((0, -.049, z)):
            cyl((0, 0, 0), .083, .021, ma, 18, .004, 1.81*sy)
    box((0, .038, .031), (.139, .105, .053), "black", .008)
    profiles = [(.033, .076, .14, -.05), (.054, .079, .141, -.05),
                (.078, .077, .127, -.046), (.093, .075, .105, -.026),
                (.12, .072, .082, -.003), (.158, .068, .069, .012),
                (.187, .064, .067, .018), (.224, .068, .07, .021),
                (.266, .073, .074, .024), (.304, .076, .076, .023),
                (.325, .078, .077, .024)]
    tailored_surface(profiles, color, 20, .0025)
    hoop((0, .024, .323), .077, .006, "dark leather", 20, 6, .96)
    cyl((0, .024, .319), .067, .004, "black", 18, 0)
    for side in (-1, 1):
        spline([(side*.047, -.163, .052), (side*.056, -.113, .085),
                (side*.053, -.058, .123), (side*.043, -.042, .22),
                (side*.044, -.045, .293)], .002, "camel", 5, 3)
    for i in range(5):
        z = .125+i*.032
        y = -.066+.014*i/4
        for side in (-1, 1):
            ell((side*.032, y, z), .005, "brass", 6, 4)
            if i < 4:
                rod((side*.032, y-.003, z),
                    (-side*.032, y+.001, z+.032), .0028, "dark leather", 5)
    hoop((0, -.049, .04), .08, .0025, "camel", 20, 4, 1.77)


def felt_hat():
    lathe((0, 0, 0), [(0, .196), (.009, .212), (.016, .214),
                       (.023, .198), (.031, .139), (.044, .132),
                       (.121, .123), (.147, .107), (.153, .088),
                       (.14, .056), (.131, .026)], "felt", 30, .875)
    lathe((0, 0, .039), [(0, .135), (.008, .136),
                          (.035, .13), (.041, .129)], "leather", 24, .88)
    box((.091, -.091, .061), (.052, .012, .029), "brass", .003,
        (0, 0, -.58))
    spline([(.111, -.057, .079), (.136, -.022, .138),
            (.165, -.012, .197)], [.006, .009, .001], "fir light", 6, 3)


def leather_bag():
    profile = [(.012, .172, .067), (.024, .185, .075),
               (.053, .193, .083), (.19, .178, .074),
               (.229, .163, .061), (.244, .151, .046)]
    tailored_surface(profile, "leather", 26, .003)
    for side in (-1, 1):
        spline([(side*.14, -.057, .206), (side*.171, -.066, .136),
                (side*.179, -.065, .048), (side*.15, -.066, .026)],
               .004, "dark leather", 6, 3)
    box((0, -.073, .189), (.293, .024, .114), "leather", .018)
    box((0, -.09, .158), (.049, .009, .041), "brass", .004)
    box((0, -.096, .158), (.023, .009, .021), "dark leather", .002)
    for y in (-.042, .042):
        spline([(-.115, y, .218), (-.107, y, .304),
                (-.065, y, .355), (0, y, .369),
                (.065, y, .355), (.107, y, .304), (.115, y, .218)],
               .012, "dark leather", 8, 4)
        for x in (-.113, .113):
            oval_xz((x, y, .237), .018, .02, .004, "brass", 12, 5)
    for i in range(13):
        x = -.13+i*.021
        rod((x, -.086, .142), (x+.009, -.086, .142), .0012, "camel", 4)


def glove():
    ell((0, 0, .085), (.047, .017, .064), "dark leather", 12, 7)
    box((0, 0, .024), (.092, .035, .048), "leather", .009)
    for i, h in enumerate((.073, .093, .099, .085)):
        x = -.034+i*.022
        spline([(x, 0, .123), (x*.99, -.002, .149),
                (x*1.18, .003, .123+h)],
               [.012, .011, .008], "dark leather", 7, 3)
        ell((x*1.18, .003, .123+h), (.008, .009, .009),
            "dark leather", 6, 4)
    spline([(.032, 0, .069), (.058, -.008, .09), (.072, -.013, .137)],
           [.017, .014, .009], "dark leather", 7, 3)
    for i in range(3):
        x = -.022+i*.022
        rod((x, -.017, .055), (x, -.017, .119), .0014, "camel", 4)


def ski():
    rows = []
    for j in range(35):
        t = j/34
        z = (t-.5)*1.978
        w = .043+.014*(abs(t-.48)*2)**2
        if t > .93:
            w *= max(.15, sqrt(max(0, 1-((t-.93)/.077)**2)))
        curve = -.139*max(0, (t-.856)/.144)**2
        curve -= .025*max(0, (.065-t)/.065)**2
        ring = [vertex((-w, curve-.008, z)), vertex((w, curve-.008, z)),
                vertex((w, curve+.009, z)), vertex((-w, curve+.009, z))]
        if rows:
            bridge(rows[-1], ring, "pine V", False)
        rows.append(ring)
    face(rows[0][::-1], "pine V")
    face(rows[-1], "pine V")
    for side in (-1, 1):
        pts = []
        for i in range(21):
            t = i/20
            w = .036+.012*(abs(t-.48)*2)**2
            curve = -.139*max(0, (t-.856)/.144)**2
            pts.append((side*w, curve-.01, (t-.5)*1.956))
        tube(pts, .0024, "oak dark", 4)
    for z in (-.177, .053):
        box((0, -.022, z), (.108, .057, .043), "iron", .005)
        oval_xz((0, -.052, z+.04), .052, .052, .008, "leather", 12, 6)
    box((0, -.028, -.061), (.061, .031, .216), "dark leather", .005)
    for z in (-.785, -.759, .676, .693):
        box((0, -.014, z), (.092, .004, .009), "paint red", .001)


def bamboo_pole():
    rod((0, 0, -.806), (0, 0, .807), .009, "rush", 8)
    for j in range(8):
        cyl((0, 0, -.696+j*.179), .011, .014, "oak", 8)
    cyl((0, 0, .735), .021, .179, "dark leather", 10)
    oval_xz((.024, 0, .741), .039, .097, .005, "leather", 12, 5)
    hoop((0, 0, -.706), .087, .007, "rush dark", 15, 5)
    for j in range(6):
        a = TAU*j/6
        rod((0, 0, -.702), (.087*cos(a), .087*sin(a), -.706),
            .0032, "rush", 4)
    lathe((0, 0, -.821), [(0, .002), (.063, .011)], "iron", 8)


def birch_branch():
    points = [(-1.51, .031, -.083), (-1.19, .006, -.028),
              (-.88, .03, .007), (-.41, -.006, -.017),
              (.021, .011, .064), (.426, .002, .067),
              (.827, .028, .115), (1.13, -.024, .084), (1.48, 0, .15)]
    spline(points, [.029, .027, .025, .023, .021, .018, .013, .009, .003],
           "birch", 9, 3)
    for j in range(14):
        t = (j+.4)/14
        x = -1.47+2.94*t
        z = -.05+.17*t+.032*sin(8*t)
        sign = P([-1, 1])
        tip = (x+R(.05, .24), R(-.025, .026), z+sign*R(.07, .21))
        mid = (x+.041, R(-.024, .024), z+sign*.067)
        spline([(x, 0, z), mid, tip], [.009, .005, .0014],
               "birch", 6, 3)
        for k in range(2):
            q = Vector(mid).lerp(Vector(tip), .3+.37*k)
            rod(q, q+Vector((R(-.08, .09), .01, sign*R(.025, .071))),
                .002, "birch", 5)
    wire = []
    for j in range(80):
        t = j/79
        x = -1.49+2.98*t
        wire.append((x, -.032+.019*cos(t*TAU*13),
                     -.052+.173*t+.032*sin(8*t)+.021*sin(t*TAU*13)))
    tube(wire, .0015, "brass", 4)
    for p in wire[::2]:
        ell(p, (.005, .005, .007), "bulb", 6, 4)


C = collections["coat"]
put(stage, args=("coat",), name="Fashion | stone plaster and walnut window")
put(fashion_architecture, name="Fashion | raised mannequin platform")
put(ski, (-.493, 1.092, 1.375), (0, .596, .015), 1.06,
    name="Antique ash ski, left")
put(ski, (.493, 1.048, 1.375), (0, -.596, -.015), 1.06,
    name="Antique ash ski, right")
put(bamboo_pole, (-.815, 1.002, 1.391), (0, .611, 0), 1.07,
    name="Bamboo ski pole")
put(bamboo_pole, (.795, .975, 1.418), (0, -.634, 0), 1.07,
    name="Bamboo ski pole")

mannequins = [
    (-.953, .752, .348, -.113, 1.055),
    (0, .799, .348, .065, 1.124),
    (.949, .741, .348, .123, 1.035)
]
for i, (x, y, z, a, s) in enumerate(mannequins):
    loc, rot = (x, y, z), (0, 0, a)
    put(dummy_stand, loc, rot, s, name="Linen tailor form with turned walnut stand")
    if i == 0:
        put(quilt_body, loc, rot, s, ("parka",),
            name="Brick-red down parka | quilt chambers and zip")
        put(parka_hood, loc, rot, s, name="Gathered hood and fur ruff")
    elif i == 1:
        put(loden_coat, loc, rot, s, name="Loden overcoat with horn buttons")
        put(scarf, loc, rot, s, name="Folded fringed merino scarf")
    else:
        put(norwegian, loc, rot, s, ("navy", "ivory"),
            name="Norwegian patterned wool pullover")
        put(gilet, loc, rot, s, name="Open olive quilted gilet")

put(console, (0, .279, .278), name="Low oak and brass cashmere console")
for group, x in enumerate((-.978, -.465, .409, .875)):
    colors = [["camel", "ivory", "wine"], ["grey", "forest"],
              ["blue", "grey", "ivory"], ["wine", "camel"]][group]
    for j, color in enumerate(colors):
        put(folded_sweater, (x+R(-.016, .016), .285+R(-.013, .013),
                              .697+j*.083),
            (0, 0, R(-.083, .083)), R(.90, 1.), (color,),
            name="Folded cashmere jumper")

for i, x in enumerate((-1.387, -1.205, 1.189, 1.377)):
    put(leather_boot, (x, .359 if i < 2 else .346, .696),
        (0, 0, [-.16, .08, -.11, .16][i]), .92,
        ("leather" if i < 2 else "dark leather",), name="Hand-stitched leather boot")

put(felt_hat, (-.48, .273, .865), (0, -.055, -.14), .87,
    name="Alpine felt hat with leather band")
put(leather_bag, (.007, .227, .698), (0, 0, -.075), .89,
    name="Chestnut leather handbag with brass clasp")
for i in range(2):
    put(glove, (.662+i*.073, .176, .723+i*.015),
        (-1.34, -.07, -.29+i*.11), .83, name="Soft leather glove")

put(birch_branch, (0, .385, 2.175), (0, 0, -.018),
    name="Suspended birch branch wound with warm pin lights")
for x in (-1.24, 1.18):
    light("Warm plaster grazing wash", 'SPOT', (x, .835, 2.318),
          (x*.84, 1.212, 1.46), 14, (1., .72, .47), .10, 53)
lighting()

# ---------------------------------------------------------------------------
# Final bookkeeping
# ---------------------------------------------------------------------------

for collection in collections.values():
    collection["display_type"] = "Alpine December shop window"
    collection["opening_width_m"] = 3.2
    collection["opening_height_m"] = 2.4
    collection["triangles_expanded"] = sum(
        ob.data.get("estimated_triangles", 0)
        for ob in collection.objects if ob.type == 'MESH'
    )

print("Alpine shop displays built.")
for key, collection in collections.items():
    print(collection.name, "| objects:", len(collection.objects),
          "| triangles:", collection["triangles_expanded"])
print("Expanded triangle count:", triangle_count)
print("Shared asset meshes:", len(mesh_cache))

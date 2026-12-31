import sys
import bpy
import bmesh
import numpy as np
import mathutils
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from scipy.interpolate import PchipInterpolator, RegularGridInterpolator

PI = np.pi
TAU = 2.0 * PI
sin = np.sin
cos = np.cos
sqrt = np.sqrt
exp = np.exp
clip = np.clip
atan2 = np.arctan2

# Internal coordinates are millimetres:
# x = anatomical left, d = forward, z = above chin.
# Blender coordinates are assigned at mesh creation.

def arr(v):
    return np.asarray(v, dtype=float)

def unit(v):
    v = arr(v)
    return v / max(1.e-10, np.linalg.norm(v))

def mix(a, b, t):
    return a + (b - a) * t

def smooth(a, b, x):
    t = clip((x - a) / (b - a), 0., 1.)
    return t * t * (3. - 2. * t)

def ga(x, w):
    return exp(-(x / w) ** 2)

def gg(x, z, cx, cz, wx, wz):
    return ga(x - cx, wx) * ga(z - cz, wz)

def wrap(a):
    return (a + PI) % TAU - PI

def angles(n):
    return np.arange(n, dtype=float) * TAU / n

def pigment(c):
    return clip(arr(c), 0.00015, 0.98)

def smin(a, b, k):
    h = clip(0.5 + 0.5 * (b - a) / k, 0., 1.)
    return mix(b, a, h) - k * h * (1. - h)

def smax(a, b, k):
    return -smin(-a, -b, k)

def rng_for(F, offset):
    return np.random.default_rng(int(F.get("seed", 641)) + offset)

def interpolate_list(values, subdivisions):
    result = []
    for a, b in zip(values[:-1], values[1:]):
        for j in range(subdivisions):
            result.append(mix(a, b, j / subdivisions))
    result.append(values[-1])
    return np.asarray(result, dtype=float)

def profile_sample(profiles, subdivision):
    p = arr(profiles)
    t = np.arange(len(profiles), dtype=float)
    q = np.linspace(0, len(profiles) - 1,
                    (len(profiles) - 1) * subdivision + 1)
    return PchipInterpolator(t, p, axis=0)(q)


# ==========================================================================
# Bakeable materials
# ==========================================================================

MATERIALS = {}

MAT_CONFIG = {
    # grain wavelength, bump distance, strength, colour variation
    "Skin":    (0.00066, 0.000045, 0.23, 0.15),
    "Lip":     (0.00048, 0.000028, 0.18, 0.09),
    "Eye":     (0.00042, 0.000002, 0.02, 0.01),
    "Wet":     (0.00040, 0.000002, 0.02, 0.01),
    "Cavity":  (0.00095, 0.000009, 0.05, 0.02),
    "Hair":    (0.00036, 0.000048, 0.28, 0.14),
    "Brow":    (0.00042, 0.000022, 0.17, 0.10),
    "Knit":    (0.00145, 0.000290, 0.39, 0.17),
    "Cloth":   (0.00125, 0.000095, 0.27, 0.11),
    "Shell":   (0.00070, 0.000009, 0.08, 0.025),
    "Rubber":  (0.00090, 0.000022, 0.15, 0.05),
    "Foam":    (0.00080, 0.000075, 0.24, 0.09),
    "Metal":   (0.00060, 0.000008, 0.05, 0.02),
    "Lens":    (0.00040, 0.000001, 0.01, 0.003),
}

def material(kind):
    if kind in MATERIALS:
        return MATERIALS[kind]

    m = bpy.data.materials.new("Portrait_" + kind)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()

    def node(name, x, y):
        n = nt.nodes.new(name)
        n.location = (x, y)
        return n

    def link(a, b):
        nt.links.new(a, b)

    def mathnode(operation, a, b=None, x=0, y=0):
        n = node("ShaderNodeMath", x, y)
        n.operation = operation
        if isinstance(a, (int, float, np.floating)):
            n.inputs[0].default_value = float(a)
        else:
            link(a, n.inputs[0])
        if b is not None:
            if isinstance(b, (int, float, np.floating)):
                n.inputs[1].default_value = float(b)
            else:
                link(b, n.inputs[1])
        return n.outputs[0]

    def multiply_colour(base, factor, x, y):
        q = node("ShaderNodeMixRGB", x, y)
        q.blend_type = 'MULTIPLY'
        q.inputs[0].default_value = 1.
        link(base, q.inputs[1])
        link(factor, q.inputs[2])
        return q.outputs[0]

    def colour_mix(a, b, t, x, y):
        q = node("ShaderNodeMixRGB", x, y)
        q.blend_type = 'MIX'
        if isinstance(a, (list, tuple, np.ndarray)):
            q.inputs[1].default_value = (*a[:3], 1.)
        else:
            link(a, q.inputs[1])
        if isinstance(b, (list, tuple, np.ndarray)):
            q.inputs[2].default_value = (*b[:3], 1.)
        else:
            link(b, q.inputs[2])
        link(t, q.inputs[0])
        return q.outputs[0]

    def mapped(socket, a, b, c, d, x, y):
        q = node("ShaderNodeMapRange", x, y)
        q.clamp = True
        q.inputs["From Min"].default_value = float(a)
        q.inputs["From Max"].default_value = float(b)
        q.inputs["To Min"].default_value = float(c)
        q.inputs["To Max"].default_value = float(d)
        link(socket, q.inputs["Value"])
        return q.outputs[0]

    def noise3(size, x, y, detail=2.0):
        n = node("ShaderNodeTexNoise", x, y)
        n.noise_dimensions = '3D'
        n.inputs["Scale"].default_value = 1. / size
        n.inputs["Detail"].default_value = detail
        n.inputs["Roughness"].default_value = 0.68
        link(tex.outputs["Object"], n.inputs["Vector"])
        return n.outputs["Fac"]

    out = node("ShaderNodeOutputMaterial", 1450, 200)
    bs = node("ShaderNodeBsdfPrincipled", 1180, 200)
    link(bs.outputs["BSDF"], out.inputs["Surface"])

    vc = node("ShaderNodeVertexColor", -1500, 500)
    vc.layer_name = "Pigment"

    attr = node("ShaderNodeAttribute", -1500, -450)
    attr.attribute_name = "Detail"

    sep = node("ShaderNodeSeparateXYZ", -1280, -450)
    link(attr.outputs["Vector"], sep.inputs[0])

    tex = node("ShaderNodeTexCoord", -1700, -80)

    wave, distance, strength, variation = MAT_CONFIG[kind]
    grain = noise3(wave, -1280, 70, 2.5)
    f = mapped(grain, 0., 1., 1. - variation, 1. + variation,
               -1000, 90)
    colour = multiply_colour(vc.outputs["Color"], f, -720, 510)
    height = grain

    if kind == "Skin":
        for j, (size, amount) in enumerate((
            (0.0035, 0.21), (0.0078, 0.15), (0.021, 0.09)
        )):
            n = noise3(size, -1240, 820 + j * 240)
            r = mapped(n, 0.15, 0.85,
                       1. - amount, 1. + amount,
                       -980, 820 + j * 240)
            colour = multiply_colour(colour, r, -440 + j * 220,
                                     710 + j * 100)

        # Beard follicles are generated in physical object space.
        dots = node("ShaderNodeTexVoronoi", -1100, -880)
        dots.voronoi_dimensions = '3D'
        dots.feature = 'F1'
        dots.distance = 'EUCLIDEAN'
        dots.inputs["Scale"].default_value = 1120.
        dots.inputs["Randomness"].default_value = 0.94
        link(tex.outputs["Object"], dots.inputs["Vector"])
        mask = mapped(dots.outputs["Distance"], 0.055, 0.225,
                      1., 0., -800, -870)
        mask = mathnode('MULTIPLY', mask, sep.outputs["X"],
                        -530, -870)
        amount = mathnode('MULTIPLY', mask, 0.67, -320, -870)
        colour = colour_mix(colour, (0.028, 0.027, 0.028),
                            amount, 360, 650)
        height = mathnode('ADD', grain,
                          mathnode('MULTIPLY', mask, 0.32, -250, -690),
                          0, -650)

    elif kind == "Eye":
        # Detail XY are pupil-centred coordinates in millimetres.
        # Pigment supplies the individual's iris colour.
        x2 = mathnode('MULTIPLY', sep.outputs["X"], sep.outputs["X"],
                      -1000, -360)
        z2 = mathnode('MULTIPLY', sep.outputs["Y"], sep.outputs["Y"],
                      -1000, -520)
        radius = mathnode('SQRT', mathnode('ADD', x2, z2,
                          -800, -430), None, -620, -430)

        iris_mask = mapped(radius, 5.74, 5.93, 1., 0., -430, -350)
        pupil_mask = mapped(radius, 2.00, 2.20, 1., 0., -430, -520)
        limbal = mapped(radius, 5.03, 5.78, 1., 0.25, -430, -680)

        angle = mathnode('ARCTAN2', sep.outputs["Y"], sep.outputs["X"],
                         -980, -700)
        strand = mathnode('MULTIPLY', angle, 89., -760, -920)
        strand = mathnode('ADD', strand,
                          mathnode('MULTIPLY', radius, 1.75,
                                   -570, -1020), -380, -940)
        strand = mathnode('SINE', strand, None, -190, -940)
        strand = mapped(strand, -1., 1., 0.72, 1.26, 10, -940)

        ic = multiply_colour(vc.outputs["Color"], limbal, -100, 330)
        ic = multiply_colour(ic, strand, 80, 330)

        sclera = colour_mix(
            (0.62, 0.58, 0.55), (0.385, 0.238, 0.226),
            sep.outputs["Z"], -100, 540
        )
        colour = colour_mix(sclera, ic, iris_mask, 320, 460)
        colour = colour_mix(colour, (0.0016, 0.0020, 0.0024),
                            pupil_mask, 530, 460)
        shade = mapped(sep.outputs["Y"], 0.4, 4.2,
                       1., 0.63, 180, -360)
        colour = multiply_colour(colour, shade, 790, 460)

    elif kind in {"Hair", "Brow", "Knit", "Lip"}:
        # Detail X is an unwrapped strand/rib phase in radians.
        phase = sep.outputs["X"]
        fine = mathnode('SINE', phase, None, -1070, -490)
        fine = mapped(fine, -1., 1., 0., 1., -840, -490)
        q = node("ShaderNodeMixRGB", -400, -240)
        q.blend_type = 'MIX'
        q.inputs[0].default_value = {
            "Hair": 0.65, "Brow": 0.48, "Knit": 0.74, "Lip": 0.35
        }[kind]
        link(grain, q.inputs[1])
        link(fine, q.inputs[2])
        height = q.outputs[0]
        if kind in {"Hair", "Brow"}:
            streak = mapped(fine, 0., 1., 0.78, 1.16, -280, 100)
            colour = multiply_colour(colour, streak, 180, 490)

    bump = node("ShaderNodeBump", 850, -210)
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = distance
    link(height, bump.inputs["Height"])
    link(bump.outputs["Normal"], bs.inputs["Normal"])

    link(colour, bs.inputs["Base Color"])
    link(vc.outputs["Alpha"], bs.inputs["Roughness"])

    if kind == "Metal":
        bs.inputs["Metallic"].default_value = 0.85
    if kind == "Lens":
        bs.inputs["Metallic"].default_value = 0.52
    if kind == "Eye":
        bs.inputs["IOR"].default_value = 1.376
    if "Specular IOR Level" in bs.inputs:
        bs.inputs["Specular IOR Level"].default_value = (
            0.31 if kind in {"Skin", "Lip"} else 0.46
        )

    MATERIALS[kind] = m
    return m


# ==========================================================================
# Mesh accumulator
# ==========================================================================

class Mesh:
    def __init__(self, H, name, default="Skin"):
        self.H = H
        self.name = name
        self.default = default
        self.p = []
        self.col = []
        self.detail = []
        self.face_list = []
        self.kinds = []
        self.normal = {}

    def v(self, p, c, rough=0.53, detail=(0., 0., 0.)):
        i = len(self.p)
        self.p.append(arr(p))
        c = pigment(c)
        self.col.append((float(c[0]), float(c[1]), float(c[2]),
                         float(clip(rough, 0.035, 0.98))))
        self.detail.append(tuple(float(q) for q in detail))
        return i

    def face(self, indices, kind=None):
        f = tuple(int(i) for i in indices)
        if len(set(f)) < 3:
            return
        self.face_list.append(f)
        self.kinds.append(kind or self.default)

    def join(self, a, b, kind=None, closed=True):
        assert len(a) == len(b)
        n = len(a)
        for i in range(n if closed else n - 1):
            j = (i + 1) % n
            self.face((a[i], a[j], b[j], b[i]), kind)

    def cap(self, ring, kind=None):
        n = len(ring)
        if n == 4:
            self.face(ring, kind)
            return
        p = np.mean([self.p[i] for i in ring], axis=0)
        c = np.mean([self.col[i] for i in ring], axis=0)
        d = np.mean([self.detail[i] for i in ring], axis=0)
        k = self.v(p, c[:3], c[3], d)
        if n % 2 == 0:
            for i in range(0, n, 2):
                self.face((ring[i], ring[(i + 1) % n],
                           ring[(i + 2) % n], k), kind)
        else:
            for i in range(n):
                self.face((ring[i], ring[(i + 1) % n], k), kind)

    def bvh(self):
        return BVHTree.FromPolygons(
            [tuple(p) for p in self.p], self.face_list,
            all_triangles=False
        )

    def finish(self):
        if not self.face_list:
            return None

        used = sorted(set(i for f in self.face_list for i in f))
        renamed = {i: j for j, i in enumerate(used)}

        name = self.name + ("_high" if self.H.high else "_low")
        me = bpy.data.meshes.new(name)
        me.from_pydata(
            [self.H.world(self.p[i]) for i in used], [],
            [tuple(renamed[i] for i in f) for f in self.face_list]
        )

        kinds = list(dict.fromkeys(self.kinds))
        slots = {k: i for i, k in enumerate(kinds)}
        for k in kinds:
            me.materials.append(material(k))

        for f, kind in zip(me.polygons, self.kinds):
            f.material_index = slots[kind]
            f.use_smooth = True

        ca = me.color_attributes.new(
            name="Pigment", type='FLOAT_COLOR', domain='POINT'
        )
        ca.data.foreach_set(
            "color", np.asarray([self.col[i] for i in used],
                                dtype=np.float32).ravel()
        )
        da = me.attributes.new(
            name="Detail", type='FLOAT_VECTOR', domain='POINT'
        )
        da.data.foreach_set(
            "vector", np.asarray([self.detail[i] for i in used],
                                 dtype=np.float32).ravel()
        )

        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
        bm.to_mesh(me)
        bm.free()
        me.update()

        if self.normal:
            normals = []
            for i, original in enumerate(used):
                if original in self.normal:
                    x, d, z = self.normal[original]
                    normals.append((float(x), float(-d), float(z)))
                else:
                    normals.append(tuple(me.vertices[i].normal))
            me.normals_split_custom_set_from_vertices(normals)
            me.update()

        obj = bpy.data.objects.new(name, me)
        bpy.context.collection.objects.link(obj)
        obj["character"] = self.H.tag
        obj["lod"] = "high" if self.H.high else "low"
        obj["triangles"] = sum(len(f.vertices) - 2 for f in me.polygons)

        if not self.H.high:
            obj.hide_render = True
            obj.hide_set(True)

        return obj


def paired(J, F, builder):
    result = []
    for high in (True, False):
        H = Head(J, F, high)
        out = builder(H)
        if isinstance(out, list):
            result.extend(o for o in out if o is not None)
        elif out is not None:
            result.append(out)
    return result


# ==========================================================================
# Anatomical frame and implicit field
# ==========================================================================

PROFILE_Z = arr([
    -30, -10, 0, 8, 16, 25, 36, 48, 60, 73, 86, 98,
    110, 122, 134, 146, 158, 170, 182, 194, 204, 212,
    218, 222, 224, 225
])

PROFILE_W = arr([
    48, 51, 53, 54, 55, 56, 58, 60, 62, 64, 66, 67,
    68, 69.5, 71, 72.5, 73.5, 73.0, 70.5, 65,
    57, 46.5, 35, 23, 13, 0
])

PROFILE_F = arr([
    75, 80, 84, 88.5, 90, 88, 88.5, 91, 92, 93,
    93.5, 94, 95, 96, 98, 100, 100.5, 98, 94, 85,
    73, 56, 39, 23, 11, -5
])

PROFILE_B = arr([
    -49, -52, -54, -55, -57, -60, -64, -68, -72,
    -77, -82, -87, -91, -94, -95.5, -96, -95.5,
    -93, -89, -81, -70, -56, -42, -28, -17, -5
])

PROFILE_SAMPLES = np.linspace(-35, 225, 1041)
PW = PchipInterpolator(PROFILE_Z, PROFILE_W)(PROFILE_SAMPLES)
PF = PchipInterpolator(PROFILE_Z, PROFILE_F)(PROFILE_SAMPLES)
PB = PchipInterpolator(PROFILE_Z, PROFILE_B)(PROFILE_SAMPLES)


class Head:
    def __init__(self, J, F, high=True):
        self.J = J
        self.F = F
        self.high = high
        self.tag = str(F.get("name", "portrait"))
        self.seed = int(F.get("seed", 641))

        self.head = Vector(J["Head"])
        self.neck = Vector(J["neck"])
        crown = J.get("crown", J.get("Crown", None))
        if crown is None:
            crown = self.head + Vector((0., 0., 0.215))
        self.crown = Vector(crown)
        self.scale = max(0.00045, (self.crown.z - self.head.z) / 215.)
        self.origin = self.head - Vector((0., 0., self.scale * 10.))

        self.neck_z = (self.neck.z - self.origin.z) / self.scale
        self.neck_d = -(self.neck.y - self.origin.y) / self.scale

        self.age = float(F.get("age", 35))
        self.female = float(F.get("sex", "male").lower() in {
            "female", "woman", "girl", "f"
        })
        self.child = float(1. - smooth(9., 20., self.age))
        self.old = float(smooth(39., 74., self.age))

        f = self.female
        ch = self.child
        old = self.old

        self.width = F.get("face_width", 1. - 0.035 * f)
        self.jaw = F.get("jaw_width", 1. - 0.12 * f - 0.11 * ch)
        self.cranium = F.get("cranium_width", 1.)
        self.depth = F.get("skull_depth", 1.)
        self.cheek = F.get("cheek_fullness", 1. + 0.2 * f + 0.35 * ch)
        self.chin = F.get("chin_width", 1. - 0.14 * f)
        self.chin_projection = F.get("chin_projection", 0.)
        self.nose = F.get("nose_size", 1. - 0.1 * f - 0.2 * ch)
        self.alar = F.get("nose_width", self.nose)
        self.bridge = F.get("bridge_width", 1.)
        self.tip = F.get("tip_height", 0.)
        self.lip = F.get("lip_fullness", 1. + 0.18 * f - 0.22 * old)
        self.mouth_w = F.get("mouth_width", 51.) * 0.5
        self.mouth_z = 49. - 1.2 * ch
        self.smile = F.get("mouth_curve", 0.4)
        self.ex = 0.5 * F.get("pupil_distance", 63.)
        self.ez = 112.5 - 5.5 * ch
        self.es = 1. + 0.04 * ch
        self.eye_depth = F.get("eye_depth", 90.3 - 0.8 * f)
        self.eye_depth *= 1. + (self.depth - 1.) * 0.65
        self.brow_z = self.ez + 17.4 + f * 2.9
        self.brow = F.get("brow_strength", 1. - 0.32 * f)
        self.neck_w = F.get("neck_width", 57.5 - 8.5 * f - 8. * ch)
        self.asym = F.get("asymmetry", 0.35)

        self.skin = arr(F.get("skin_tone", (0.53, 0.28, 0.19)))
        self.iris = arr(F.get("eye_colour", (0.10, 0.16, 0.17)))
        self.hair = arr(F.get("hair_colour", (0.054, 0.027, 0.014)))
        self.style = F.get("hair_style", "short")
        self.beard = F.get("beard", "none")
        self.hat = F.get("headwear", "")
        self.freckles = F.get("freckles", 0.)

        self.skin_bvh = None
        self.skull_table = None

        self.freckle_data = []
        if self.freckles:
            rng = rng_for(F, 234)
            for _ in range(int(125 * self.freckles)):
                self.freckle_data.append((
                    rng.choice((-1., 1.)) * rng.uniform(5, 54),
                    rng.uniform(76, 112),
                    rng.uniform(0.6, 1.8)
                ))

    def world(self, p):
        return tuple(self.origin + Vector((
            float(p[0] * self.scale),
            float(-p[1] * self.scale),
            float(p[2] * self.scale)
        )))

    def profile(self, z):
        z = clip(z, -35, 224.999)
        w = np.interp(z, PROFILE_SAMPLES, PW)
        f = np.interp(z, PROFILE_SAMPLES, PF)
        b = np.interp(z, PROFILE_SAMPLES, PB)

        jaw_weight = 1. - smooth(22., 92., z)
        w *= self.width
        w *= 1. + (self.jaw - 1.) * jaw_weight
        w *= 1. + (self.cranium - 1.) * smooth(95., 158., z)
        w *= 1. + 0.036 * self.child * smooth(100., 160., z)

        f = -5. + (f + 5.) * self.depth
        b = -5. + (b + 5.) * self.depth
        f += self.chin_projection * ga(z - 17., 16.)
        f -= 2.7 * self.child * ga(z - 56., 44.)
        return np.maximum(0.1, w), f, b

    def neck_profile(self, a, z):
        t = smooth(self.neck_z - 47., 42., z)
        w = self.neck_w * (1. - 0.105 * t)
        flare = 0.18 * (1. - smooth(self.neck_z - 62.,
                                      self.neck_z + 3., z))
        w *= 1. + flare
        center = mix(self.neck_d, -9., t)
        u = abs(wrap(a))
        scm = 3.2 * ga(u - (0.47 + 0.84 * t), 0.15)
        scm *= ga(z + 12., 96.)
        adam = (3.0 - 2.1 * self.female) * ga(u, 0.21) * ga(z + 39., 11.)
        radius = w + scm + adam
        return np.array([radius * sin(a),
                         center + radius * 0.94 * cos(a), z])

    def field(self, P):
        """
        Compactly blended approximate signed-distance field (millimetres).

        The upper shell is a cranial loft. Mandible and throat are produced
        by rounded intersections/unions. Secondary anatomy is built from
        ellipsoids, capsules and curved relief fields.
        """
        P = np.asarray(P, dtype=float)
        x = P[..., 0]
        d = P[..., 1]
        z = P[..., 2]
        u = abs(x)

        w, front, back = self.profile(z)
        fr = np.maximum(0.1, front + 5.)
        br = np.maximum(0.1, -back - 5.)
        depth = np.where(d >= -5., fr, br)

        # Normalized elliptical distance with first-order metric correction.
        X = x / w
        Y = (d + 5.) / depth
        r = sqrt(X * X + Y * Y + 1.e-9)
        metric = sqrt((X / w) ** 2 + (Y / depth) ** 2 + 1.e-12)
        base = (r - 1.) * r / np.maximum(metric, 0.001)
        base = np.where(r < 0.18, -45., base)
        base = smax(base, z - 225., 0.65)

        front_mask = smooth(-7., 43., d)

        def ell(cx, cd, cz, rx, rd, rz, symmetric=True):
            xx = (u if symmetric else x) - cx
            yy = d - cd
            zz = z - cz
            a = xx / rx
            b = yy / rd
            c = zz / rz
            k0 = sqrt(a*a + b*b + c*c + 1.e-12)
            k1 = sqrt((a/rx)**2 + (b/rd)**2 +
                      (c/rz)**2 + 1.e-12)
            return k0 * (k0 - 1.) / np.maximum(k1, 0.001)

        def capsule(a, b, radius, symmetric=True):
            xx = u if symmetric else x
            vx = b[0] - a[0]
            vy = b[1] - a[1]
            vz = b[2] - a[2]
            t = clip(((xx-a[0])*vx + (d-a[1])*vy + (z-a[2])*vz)
                     / (vx*vx + vy*vy + vz*vz + 1.e-10), 0., 1.)
            return sqrt((xx-a[0]-t*vx)**2 +
                        (d-a[1]-t*vy)**2 +
                        (z-a[2]-t*vz)**2 + 1.e-10) - radius

        # Curved inferior mandibular plane. Unlike the first revision,
        # the chin cross-section keeps its width down to the lower border.
        lower = (
            -1.8
            + 0.0036 * (u / self.chin) ** 2
            + 0.078 * np.maximum(0., 86. - d)
            + 0.0046 * np.maximum(0., 68. - d) ** 2
        )
        lower += (3.4 - 2.7 * self.child) * smooth(27., 53., u)
        lower = smin(lower, 42. + 0.055 * u, 8.)
        lower += 8.2 * smooth(4., -63., d)
        lower -= 3.8 * self.child * ga(u - 37., 26.) * ga(d - 34., 38.)

        base = smax(base, lower - z, 9.8 + 3.0 * self.child)

        # Chin pad, symphysis, rounded jaw angle, soft jowls.
        base = smin(base, ell(0., 72. + self.chin_projection, 17.8,
                              24.5 * self.chin, 20., 16.2), 7.5)
        base = smin(base, ell(0., 72., 8.9,
                              20. * self.chin, 13.2, 8.5), 5.2)

        jaw_x = 48. * self.jaw * self.width
        jaw_d = 5. + 4. * self.child
        base = smin(base, ell(jaw_x, jaw_d, 49.,
                              12.0, 23., 15.), 9.5)

        jaw_body = capsule(
            (jaw_x, 10., 43.),
            (30. * self.jaw, 57., 25.),
            10.2 + 1.2 * self.child
        )
        base = smin(base, jaw_body, 8.5)

        if self.old > 0.01:
            base = smin(base, ell(38. * self.jaw, 52., 38.,
                                  11.5, 11.5, 15.), 4. + 3. * self.old)

        # Soft facial masses, each bounded by a local anatomical mask.
        relief = np.zeros_like(base)

        # Frontal eminences and temporal fossae.
        relief += 2.4 * gg(u, z, 23., 157., 21., 22.)
        relief += 1.1 * gg(u, z, 10., 148., 24., 17.)
        relief -= (1.8 + 2.5 * self.old) * gg(u, z, 59., 129., 12., 25.)

        # Brow, glabella, orbital socket.
        relief += 4.9 * self.brow * gg(u, z, 27., self.brow_z - 2.,
                                      24., 8.8)
        relief += 2.8 * self.brow * gg(u, z, 8., 127., 11., 11.)
        relief -= 4.8 * gg(u, z, self.ex, self.ez, 19., 10.1)
        relief -= 1.8 * gg(u, z, self.ex + 1., self.ez - 2., 23., 15.)
        relief += (1.3 + 1.6 * self.old) * gg(
            u, z, self.ex + 0.5, self.ez - 12., 17., 4.5
        )

        # Zygomatic arch, malar fat and buccal volume.
        relief += 4.1 * gg(u, z, 43., 96., 18., 13.)
        relief += 3.7 * self.cheek * gg(u, z, 33., 84., 23., 22.)
        relief += 1.5 * self.cheek * gg(u, z, 50., 79., 15., 19.)
        relief -= (1.0 + 3.4 * self.old) * gg(u, z, 44., 64., 14., 15.)
        relief += 1.3 * self.child * gg(u, z, 38., 64., 24., 22.)

        # Maxilla, muzzle, mental groove and chin dimple.
        relief += 2.55 * gg(u, z, 7., 56., 24., 15.)
        relief += 1.25 * gg(u, z, 19., 51., 14., 11.)
        relief -= 1.65 * gg(u, z, 0., 32., 19., 4.)
        relief -= 0.72 * gg(u, z, 0., 16., 3.6, 4.8)
        relief += 0.65 * gg(u, z, 8., 17., 8., 7.)

        # Philtral columns.
        relief += 1.0 * gg(u, z, 4.2, 62., 2.0, 7.)
        relief -= 0.74 * gg(u, z, 0., 62., 2., 6.3)

        # Curved nasolabial groove and adjacent roll.
        fold_x = 15.1 * self.alar + 0.41 * (74. - z)
        relief -= (0.72 + 1.75 * self.old) * ga(u - fold_x, 2.25) * ga(z - 61., 14.)
        relief += (0.46 + 1.05 * self.old) * ga(u - fold_x - 3.1, 3.0) * ga(z - 59., 14.)
        relief -= (0.45 + 0.72 * self.old) * gg(
            u, z, self.mouth_w + 1., 46., 3.1, 5.7
        )

        if self.old > 0.01:
            for j, zz in enumerate((141., 148., 155., 162.)):
                target = zz + 1.25 * cos(x / 13. + j * 1.21)
                relief -= self.old * 0.62 * ga(z - target, 1.15) * ga(x, 45.)
                relief += self.old * 0.27 * ga(z - target - 1.4, 1.45) * ga(x, 45.)

            for j in (-1., 1.):
                target = j * (3.5 + 0.065 * (z - 129.))
                relief -= 0.72 * self.old * ga(x - target, 1.15) * ga(z - 130., 9.)

            for j in (-1.5, -0.5, 0.5, 1.5):
                target = self.ez + j * (2.2 + 0.22 * (u - 46.))
                relief -= 0.54 * self.old * ga(z - target, 0.95) * ga(u - 51., 8.)

            relief -= 0.82 * self.old * ga(
                u - (28. + 0.22 * (44. - z)), 1.8
            ) * ga(z - 36., 10.)

        relief += self.asym * sin(0.095 * x + 0.15) * ga(z - 76., 61.)
        base -= relief * front_mask

        # Smooth implicit nose assembled from bridge, dorsum, lobule,
        # columella and alar cartilage.
        ns = self.nose
        nw = self.alar
        nz = self.tip
        dscale = (self.depth - 1.) * 90.

        bridge = capsule(
            (0., 94. + dscale, 122.),
            (0., 97. + dscale + 5. * ns, 91. + nz),
            5.8 * self.bridge
        )
        base = smin(base, bridge, 6.1)

        dorsum = ell(0., 96. + dscale + 7.2 * ns, 91. + nz,
                      7.3 * self.bridge, 8.9 * ns, 15.7)
        base = smin(base, dorsum, 5.8)

        tip = ell(0., 96. + dscale + 10.0 * ns, 80.4 + nz,
                  9.0 * ns, 10.0 * ns, 8.4 * ns)
        base = smin(base, tip, 4.2)

        base = smin(base, ell(5.0 * nw, 99. + dscale + 6.5 * ns,
                              79.9 + nz, 6.2 * nw, 7.5 * ns, 6.3), 3.8)

        base = smin(base, ell(11.2 * nw, 98. + dscale,
                              75.8 + nz, 6.35 * nw, 8.0 * ns, 6.4), 3.8)

        base = smin(base, ell(0., 100. + dscale + 5.2 * ns,
                              72.6 + nz, 3.4 * nw, 6.2 * ns, 5.4), 3.1)

        # The deep nostril channels are cut explicitly by the attached
        # alar topology, rather than by a destructive remesh.

        # Anatomical neck: slightly elliptical tapered trunk and flare.
        t = smooth(self.neck_z - 47., 42., z)
        neck_w = self.neck_w * (1. - 0.105 * t)
        neck_w *= 1. + 0.18 * (
            1. - smooth(self.neck_z - 62., self.neck_z + 3., z)
        )
        center = mix(self.neck_d, -9., t)

        nd = sqrt(x*x + ((d - center) / 0.94)**2 + 1.e-8) - neck_w
        na = abs(atan2(x, d - center))
        nd -= 3.2 * ga(na - (0.47 + 0.84 * t), 0.15) * ga(z + 12., 96.)
        nd -= (3. - 2.1 * self.female) * ga(na, 0.21) * ga(z + 39., 11.)
        nd += 1.0 * ga(na, 0.22) * ga(z + 59., 11.)
        nd = smax(nd, z - 48., 9.)

        base = smin(base, nd, 9.5)

        # Sternomastoid origins behind the ears flowing toward the clavicles.
        scm = capsule(
            (48. * self.width, -18., 68.),
            (26. * self.width, 24., self.neck_z - 36.),
            7.0
        )
        base = smin(base, scm, 6.5)

        return base

    def gradient(self, P, epsilon=0.22):
        P = np.asarray(P, dtype=float)
        g = []
        for j in range(3):
            delta = np.zeros(3)
            delta[j] = epsilon
            g.append((self.field(P + delta) -
                      self.field(P - delta)) / (2. * epsilon))
        g = np.stack(g, axis=-1)
        return g / np.maximum(
            1.e-8, np.linalg.norm(g, axis=-1, keepdims=True)
        )

    def march(self, origin, direction, maximum=175.):
        """
        Outward sphere tracing from an internal axis, followed by a
        safeguarded bracket refinement for the approximate field.
        """
        origin = np.asarray(origin, dtype=float)
        direction = np.asarray(direction, dtype=float)
        shape = origin.shape[:-1]
        t = np.zeros(shape)
        lo = np.zeros(shape)
        hi = np.full(shape, maximum)
        active = np.ones(shape, dtype=bool)

        for _ in range(13):
            q = origin + direction * t[..., None]
            val = self.field(q)
            outside = (val >= 0.) & active
            hi = np.where(outside, t, hi)
            lo = np.where(active & ~outside, t, lo)
            active &= ~outside
            step = clip(-val * 0.78, 0.32, 29.)
            t = np.where(active, np.minimum(maximum, t + step), t)

        for _ in range(10):
            mid = (lo + hi) * 0.5
            q = origin + direction * mid[..., None]
            inside = self.field(q) < 0.
            lo = np.where(inside, mid, lo)
            hi = np.where(inside, hi, mid)

        return origin + direction * ((lo + hi) * 0.5)[..., None]

    def front_project(self, x, z):
        x, z = np.broadcast_arrays(arr(x), arr(z))
        lo = np.full(x.shape, 18.)
        hi = np.full(x.shape, 145.)
        for _ in range(13):
            mid = (lo + hi) * 0.5
            p = np.stack((x, mid, z), axis=-1)
            inside = self.field(p) < 0.
            lo = np.where(inside, mid, lo)
            hi = np.where(inside, hi, mid)
        return 0.5 * (lo + hi)

    def skin_depth(self, x, z, fallback=72.):
        if self.skin_bvh is not None:
            hit = self.skin_bvh.ray_cast(
                Vector((float(x), 160., float(z))),
                Vector((0., -1., 0.)), 260.
            )
            if hit[0] is not None:
                return float(hit[0].y)
        return float(fallback)

    def skin_colour(self, p, region=None):
        x, d, z = p
        u = abs(x)
        front = smooth(1., 49., d)
        cheek = gg(u, z, 38., 89., 19., 16.)
        nose = gg(u, z, 5., 79., 15., 12.)
        forehead = gg(u, z, 0., 152., 52., 30.)
        socket = gg(u, z, self.ex, self.ez, 22., 13.)
        temple = gg(u, z, 58., 127., 15., 27.)
        muzzle = gg(u, z, 8., 53., 26., 14.)

        col = self.skin.copy()
        col *= 1. + front * (
            cheek * arr([0.215, -0.080, -0.054])
            + nose * arr([0.182, -0.085, -0.062])
            + forehead * arr([0.050, 0.071, -0.026])
            + socket * arr([-0.175, -0.226, -0.161])
            + temple * arr([-0.090, -0.061, -0.024])
            + muzzle * arr([0.029, -0.020, -0.025])
        )

        # Capillary patches at several anatomical scales.
        capillaries = (
            0.55 * sin(x * 0.83 + z * 0.48)
            + 0.3 * sin(x * 1.35 - z * 0.79)
            + 0.15 * sin(d * 0.53 + z * 0.37)
        )
        col *= 1. + front * (cheek + 0.65 * nose) * capillaries * arr(
            [0.077, -0.034, -0.029]
        )

        beard = 0.
        if self.beard in {"stubble", "full"}:
            beard = (1. - smooth(46., 81., z)) * smooth(4., 29., d)
            beard *= 1. - 0.96 * gg(u, z, 0., self.mouth_z, 27., 10.)
            beard += 0.4 * gg(u, z, 48., 76., 11., 18.)
            beard = float(clip(beard, 0., 1.))
            bcol = self.hair * 0.45 + arr([0.055, 0.070, 0.082])
            col = mix(col, bcol, beard * (
                0.32 if self.beard == "stubble" else 0.49
            ))

        if self.freckles and 72. < z < 116. and d > 50.:
            for fx, fz, width in self.freckle_data:
                if abs(x - fx) < 4. and abs(z - fz) < 4.:
                    col *= 1. - 0.33 * gg(
                        x, z, fx, fz, width, width
                    )

        if region == "ear":
            col *= arr([1.17, 0.84, 0.81])
        elif region == "lid":
            col *= arr([1.01, 0.87, 0.86])
        elif region == "crease":
            col *= arr([0.79, 0.66, 0.65])
        elif region == "lip":
            col = mix(col, self.skin * arr([1.11, 0.50, 0.57]), 0.87)

        oil = front * max(gg(u, z, 0., 91., 18., 34.),
                          gg(u, z, 0., 145., 35., 25.))
        rough = 0.565 - 0.105 * oil + 0.018 * self.old
        return pigment(col), rough, beard

    def sv(self, M, p, region=None, factor=1.):
        c, r, beard = self.skin_colour(p, region)
        return M.v(p, c * factor, r, (beard, 0., 0.))

    def ensure_skull_table(self):
        if self.skull_table is not None:
            return

        # A shared anatomical radial lookup for the haircut and hats.
        # The table excludes the nose and ear attachment patches.
        az = np.linspace(-PI, PI, 97)
        zz = np.concatenate((
            np.linspace(56., 180., 32),
            np.linspace(183., 216., 12),
            arr([218., 220., 222., 223., 224., 224.7, 224.98])
        ))
        A, Z = np.meshgrid(az, zz, indexing='ij')
        W, FR, BK = self.profile(Z)
        S = sin(A)
        C = cos(A)
        D = np.where(C >= 0., FR + 5., -BK - 5.)
        R = 1. / sqrt((S / W)**2 + (C / np.maximum(D, 0.1))**2)
        R += 1.9 * ga(abs(A) - 0.32, 0.30) * ga(Z - 157., 22.)
        R -= (1.4 + 1.4 * self.old) * ga(
            abs(A) - 1.11, 0.26
        ) * ga(Z - 131., 22.)

        # Close to the ears the hats bridge the helix rather than entering it.
        R += 10.5 * ga(abs(A) - 1.70, 0.31) * ga(Z - 110., 28.)

        self.skull_table = RegularGridInterpolator(
            (az, zz), R, bounds_error=False, fill_value=None
        )

    def skull_points(self, a, z, offset=0.):
        self.ensure_skull_table()
        a, z, offset = np.broadcast_arrays(arr(a), arr(z), arr(offset))
        a = wrap(a)
        z = clip(z, 56., 224.98)
        q = np.stack((a, z), axis=-1)
        r = self.skull_table(q)
        r = np.reshape(r, z.shape)

        # Approximate outward normal of the round cranial vault.
        up = clip((z - 149.) / 76., 0., 0.9999)
        radial = sqrt(np.maximum(0.0001, 1. - up * up))
        radius = r + offset * radial
        return np.stack((radius * sin(a),
                         -5. + radius * cos(a),
                         z + offset * up), axis=-1)

    def skull(self, a, z, offset=0.):
        return self.skull_points(a, z, offset).reshape(3)

    def hairline(self, a):
        a = wrap(a)
        u = abs(a)
        z = 165. + 8. * self.old - 5. * self.child
        z += (6.4 + 5.2 * self.old) * ga(u - 0.68, 0.28)
        z -= 23. * smooth(0.70, 1.12, u)
        z -= 16. * smooth(1.08, 1.40, u)
        z += 7.5 * ga(u - 1.62, 0.27)
        z -= 49. * smooth(1.72, 2.45, u)
        z += 1.25 * sin(7. * a + self.seed) + 0.77 * sin(13. * a + 2.)
        if self.style in {"wavy", "bob", "ponytail", "plaits"}:
            z -= 4.
        return z

    def hat_bottom(self, a):
        u = abs(wrap(a))
        return (140.5 + 1.2 * self.female
                - 29.5 * smooth(0.35, 1.62, u)
                - 20.5 * smooth(1.70, 2.85, u))


# ==========================================================================
# Projected skin topology
# ==========================================================================

HALF_ANGLES = list(np.arcsin(arr([
    0, 5, 10, 15, 21, 27, 33, 39, 45, 51, 57, 63, 68, 72
]) / 72.))
HALF_ANGLES += list(np.radians([104, 118, 133, 148, 164, 180]))

SKIN_Z = [
    -130, -103, -78, -57, -39, -26, -16, -9, -4, 0,
    4, 9, 15, 23, 32, 38, 44, 50, 56, 62, 68, 72, 76,
    81, 86, 91, 96, 101, 106, 112, 118, 125, 132, 138,
    146, 156, 166, 176, 186, 195, 203, 210, 216, 221, 224
]

def projected_grid(H, aa, zz):
    A, Z = np.meshgrid(aa, zz)
    Z = Z.copy()

    # Align the neck termination with the supplied neck joint.
    Z += (H.neck_z - 60. + 130.) * (1. - smooth(-130., -47., Z))
    Z -= 5.5 * H.child * ga(Z - 112., 28.)

    # Rays turn down beneath the mandible. They no longer collapse the
    # lower border to a single chin vertex.
    front = np.maximum(0., cos(A))
    slope = 0.54 * ga(Z + 3., 14.) * front ** 1.2
    slope *= smooth(-28., -6., Z)
    origin_z = Z + 98. * slope

    center = mix(H.neck_d, -5., smooth(-23., 81., Z))
    O = np.stack((np.zeros_like(A), center, origin_z), axis=-1)
    D = np.stack((sin(A), cos(A), -slope), axis=-1)
    D /= np.maximum(1.e-8, np.linalg.norm(D, axis=-1, keepdims=True))

    P = H.march(O, D)

    # Explicitly keep the last two rings on a regular dome.
    for j in range(len(zz)):
        if zz[j] >= 218.:
            r = H.skull_points(aa, np.full_like(aa, zz[j]), 0.)
            t = smooth(218., 224., zz[j])
            P[j] = mix(P[j], r, t)

    rest = P.copy()

    # Three tangential relaxation / field projection iterations.
    for _ in range(3):
        G = H.gradient(P)
        neigh = (
            np.roll(P, 1, axis=1) + np.roll(P, -1, axis=1)
            + np.roll(P, 1, axis=0) + np.roll(P, -1, axis=0)
        ) * 0.25
        shift = neigh - P
        shift -= G * np.sum(shift * G, axis=-1, keepdims=True)

        # Preserve local facial density and ring placement.
        feature = (
            ga(A, 0.87) * ga(Z - 90., 56.)
        )
        strength = 0.27 - 0.19 * feature
        strength[0] = 0.
        strength[-2:] = 0.

        Q = P + shift * strength[..., None]
        Q = mix(Q, rest, 0.12)
        val = H.field(Q)
        Q -= G * clip(val, -2.5, 2.5)[..., None]
        P[1:-2] = Q[1:-2]

    return P, H.gradient(P)


def rect_loop(index, x0, x1, y0, y1):
    pts = []
    uv = []
    for x in range(x0, x1):
        pts.append(index(x, y0))
        uv.append((2. * (x - x0) / (x1 - x0) - 1., -1.))
    for y in range(y0, y1):
        pts.append(index(x1, y))
        uv.append((1., 2. * (y - y0) / (y1 - y0) - 1.))
    for x in range(x1, x0, -1):
        pts.append(index(x, y1))
        uv.append((2. * (x - x0) / (x1 - x0) - 1., 1.))
    for y in range(y1, y0, -1):
        pts.append(index(x0, y))
        uv.append((-1., 2. * (y - y0) / (y1 - y0) - 1.))

    # Blend rectangular correspondence with uniform angular sampling.
    raw = np.unwrap([atan2(v, u) for u, v in uv])
    uniform = np.arange(len(pts)) * TAU / len(pts) + raw[0]
    return pts, 0.68 * raw + 0.32 * uniform


# ==========================================================================
# Recessed eyes and lid topology
# ==========================================================================

def aperture(H, side, a, width=14.5, upper=4.3, lower=5.65):
    c = cos(a)
    s = sin(a)
    u = width * c * H.es

    # Slightly flattened almond rather than a circular ellipse.
    h = (upper if s >= 0. else lower) * H.es
    v = h * s * (0.78 + 0.22 * abs(s))
    v += 0.50 * c - 0.12 * c * c
    v += 0.09 * side * H.asym

    return side * (H.ex + u), H.ez + v

def cornea(H, side, x, z):
    u = side * x - H.ex
    v = z - H.ez
    r = sqrt(u*u + v*v)
    radius = 12.0 * H.es

    # The central cornea is symmetric around the world -Y axis.
    # Only the hidden peripheral sclera bends toward the canthi.
    rc = 7.5 * H.es
    rr = min(r, rc)
    drop = radius - sqrt(max(0.01, radius*radius - rr*rr))
    drop += 0.68 * max(0., r - rc)
    peripheral = smooth(5.8, 14.5, abs(u))
    sidefall = 0.19 * u * peripheral

    return H.eye_depth - drop - sidefall + 0.44 * ga(r, 5.5)

def orbital_patch(H, M, side, border, aa):
    # width, upper height, lower depth, orbital-shell blend,
    # lid projection, region
    profiles = [
        (20.6, 14.3, 13.1, 0.00, 0.00, 0),
        (19.3, 12.65, 11.8, 0.08, 0.15, 0),
        (18.3, 11.35, 10.4, 0.18, -0.65, 1),
        (17.25, 9.35, 9.3, 0.38, 0.26, 2),
        (16.45, 7.85, 8.2, 0.63, 1.80, 2),
        (15.70, 6.50, 7.20, 0.82, 2.10, 2),
        (15.05, 5.20, 6.35, 0.95, 1.65, 2),
        (14.65, 4.52, 5.87, 1.00, 0.88, 2),
        (14.50, 4.30, 5.65, 1.00, 0.10, 3),
    ]

    sub = 3 if H.high else 1
    samples = profile_sample([q[:5] for q in profiles], sub)

    coords = []
    for row in samples:
        w, h, low, blend, lift = row
        coords.append([aperture(H, side, a, w, h, low) for a in aa])

    coords = arr(coords)
    base_d = H.front_project(coords[..., 0], coords[..., 1])

    old = border
    for k, (row, pts) in enumerate(zip(samples, coords)):
        w, upper, lower, blend, lift = row
        t = k / sub
        new = []

        for j, (a, xz) in enumerate(zip(aa, pts)):
            x, z = xz
            ball = cornea(H, side, x, z)
            skin = base_d[k, j]
            upper_half = sin(a) >= 0.
            d = mix(skin, ball, blend)
            d += lift * (1.0 if upper_half else 0.68)
            d += (0.6 + 0.65 * H.old) * max(0., -sin(a)) * ga(t - 2.2, 1.25)

            # Preserve a substantial upper fold and a recessed crease.
            if upper_half:
                d += 0.93 * ga(t - 4.55, 1.15) * sin(a)
                d -= 0.63 * ga(t - 2.05, 0.48) * sin(a)

            p = np.array([x, d, z])
            region = "lid" if t > 2.8 else None
            if 1.55 < t < 2.6 and upper_half:
                region = "crease"

            col, rough, _ = H.skin_colour(p, region)

            if t >= 7.55:
                if upper_half:
                    col = mix(col, H.hair * 0.42 + 0.004, 0.72)
                    rough = 0.31
                else:
                    col *= arr([0.82, 0.63, 0.63])
                    rough = 0.23

            # Pink lacrimal caruncle.
            inner = ga(cos(a) + 1., 0.08)
            inner *= smooth(5.5, 8., t)
            col = mix(col, H.skin * arr([1.04, 0.42, 0.43]),
                      0.82 * inner)
            new.append(M.v(p, col, rough))

        if k == 0:
            # Blend the rectangular orbital surrounding into its first loop.
            for j, v in enumerate(new):
                M.p[v] = mix(M.p[border[j]], M.p[v], 0.76)

        M.join(old, new, "Wet" if t > 7.65 else "Skin")
        old = new

    # Hidden posterior return. It prevents seeing into the socket from
    # oblique views. The eye mesh overlaps only this return.
    back = []
    for i, a in zip(old, aa):
        p = M.p[i].copy()
        p[1] -= 2.6
        p[0] += side * 0.2 * cos(a)
        p[2] += 0.20 * sin(a)
        back.append(M.v(p, H.skin * arr([0.46, 0.22, 0.22]), 0.42))
    M.join(old, back, "Cavity")
    M.cap(back, "Cavity")


def eye_mesh(H, side):
    M = Mesh(H, "eye_" + ("L_" if side > 0 else "R_") + H.tag, "Eye")
    n = 80 if H.high else 26

    # The visible corneal surface is bounded by the aperture. No exposed
    # white globe can emerge through the face above or below the eyelids.
    fractions = (
        [0.025, 0.09, 0.16, 0.23, 0.30, 0.38, 0.46,
         0.54, 0.62, 0.70, 0.78, 0.85, 0.91, 0.96, 1., 1.035]
        if H.high else [0.055, 0.30, 0.57, 0.81, 1.035]
    )

    old = None
    for t in fractions:
        ring = []
        for a in angles(n):
            ex, ez = aperture(H, side, a)
            x = side * H.ex + (ex - side * H.ex) * t
            z = H.ez + (ez - H.ez) * t
            d = cornea(H, side, x, z)
            d -= 0.3 * smooth(1., 1.035, t)

            u = (x - side * H.ex) / H.es
            v = (z - H.ez) / H.es
            corner = smooth(8.4, 14.5, abs(u)) * 0.62
            corner += 0.10 * ga(v - 1.2 * sin(1.8 * u), 0.17) * smooth(
                6.5, 13., abs(u)
            )

            ring.append(M.v([x, d, z], H.iris, 0.08,
                            (u, v, float(clip(corner, 0., 1.)))))

        if old is None:
            M.cap(ring, "Eye")
        else:
            M.join(old, ring, "Eye")
        old = ring

    # A short, concealed return, terminating inside the dark socket.
    back = []
    for i in old:
        p = M.p[i].copy()
        p[1] -= 1.1
        back.append(M.v(p, H.iris, 0.13, M.detail[i]))
    M.join(old, back, "Eye")
    return M.finish()


# ==========================================================================
# Lips, nose and ears
# ==========================================================================

def mouth_patch(H, M, border, aa):
    # width scale, upper/lower extent, forward roll
    profiles = [
        (1.19, 15.7, 15.6, 0.00),
        (1.12, 11.8, 12.4, 0.16),
        (1.065, 8.45, 9.8, 0.56),
        (1.025, 6.20, 7.95, 1.31),
        (0.999, 4.48, 6.05, 2.53),
        (0.984, 2.84, 4.12, 3.10),
        (0.972, 1.39, 2.10, 2.51),
        (0.960, 0.51, 0.75, 1.28),
        (0.946, 0.14, 0.20, 0.20)
    ]
    sub = 3 if H.high else 1
    rows = profile_sample(profiles, sub)
    coords = []
    for k, row in enumerate(rows):
        w, hu, hl, lift = row
        t = k / sub
        section = []
        for a in aa:
            c, s = cos(a), sin(a)
            x = H.mouth_w * w * c
            v = abs(s)
            cupid = 1.4 * ga(abs(x) - 6.2, 3.4) - 0.63 * ga(x, 3.0)
            seam = -0.62 * ga(x, 5.4)
            seam += H.smile * c*c - H.old * 1.30 * abs(c)**4
            seam += H.asym * 0.28 * c
            h = hu if s >= 0 else hl
            h *= mix(1., H.lip, smooth(1.8, 3.6, t))
            z = H.mouth_z + seam + (1 if s >= 0 else -1) * h * v**0.82
            if s >= 0:
                z += cupid * v * min(1., hu / 3.0)
            section.append((x, z))
        coords.append(section)

    coords = arr(coords)
    depths = H.front_project(coords[..., 0], coords[..., 1])
    old = border
    for k, row in enumerate(rows):
        t = k / sub
        new = []
        for j, a in enumerate(aa):
            x, z = coords[k, j]
            s = sin(a)
            d = depths[k, j]
            d += row[3] * H.lip * abs(s)**0.52
            d += (0.65 if s >= 0 else 0.30) * ga(x, 12.) * smooth(2., 6., t)
            d -= 0.65 * abs(cos(a))**5 * smooth(2., 6., t)

            p = np.array([x, d, z])
            if k == 0:
                p = mix(M.p[border[j]], p, 0.74)
            region = "lip" if t >= 2.9 else None
            col, rough, _ = H.skin_colour(p, region)

            if t >= 2.9:
                col *= 0.915 if s >= 0 else 1.0
                rough = 0.46 - 0.14 * smooth(4., 7., t)
                col *= 1. - 0.52 * smooth(6.6, 8., t)

            new.append(M.v(p, col, rough,
                           (x * TAU / 0.92, z, 0.)))
        M.join(old, new, "Lip" if t >= 2.9 else "Skin")
        old = new

    inside = []
    for i in old:
        p = M.p[i].copy()
        p[1] -= 3.0
        inside.append(M.v(p, (0.022, 0.004, 0.005), 0.48))
    M.join(old, inside, "Cavity")
    M.cap(inside, "Cavity")


def nostril_patch(H, M, side, border, aa):
    ns = H.nose
    nw = H.alar
    # Local contours progress around the underside of each alar wing.
    # The angle of the vestibule turns posteriorly and upward.
    profiles = [
        (10.2, 9.85, 7.9, 77.7, 0.0, 0.0),
        (9.5, 8.7, 6.8, 77.0, 0.4, 0.0),
        (8.7, 7.3, 5.4, 76.0, 1.1, 0.0),
        (8.1, 6.1, 4.1, 75.0, 1.7, 0.1),
        (7.7, 5.15, 3.0, 74.2, 1.6, 0.3),
        (7.4, 4.12, 2.10, 73.9, 0.45, 0.4),
        (7.3, 3.65, 1.70, 74.4, -2.2, 1.0),
        (7.3, 3.10, 1.40, 75.7, -6.8, 1.8)
    ]
    sub = 3 if H.high else 1
    rows = profile_sample(profiles, sub)
    coords = []
    for row in rows:
        cx, rx, rz, cz, lift, bend = row
        coords.append([
            (
                side * max(0.25, (cx + rx * cos(a)) * nw),
                cz + H.tip + rz * sin(a) + 0.65 * cos(a) + bend
            )
            for a in aa
        ])
    coords = arr(coords)
    depths = H.front_project(coords[..., 0], coords[..., 1])
    old = border
    for k, row in enumerate(rows):
        new = []
        t = k / sub
        for j, a in enumerate(aa):
            x, z = coords[k, j]
            d = depths[k, j]
            d += row[4] * (0.85 + 0.15 * cos(a))
            d += (-1.1 * sin(a) + 0.65 * cos(a)) * smooth(3., 5., t)

            if t > 5.:
                # Maintain a real cavity, independent of the forward tip.
                ref = depths[min(5 * sub, len(rows) - 1), j]
                d = min(d, ref - 3.4 * (t - 5.))

            p = np.array([x, d, z])
            if k == 0:
                p = mix(M.p[border[j]], p, 0.69)
            col, rough, _ = H.skin_colour(p)
            col *= 1. - 0.956 * smooth(4.2, 7., t)
            new.append(M.v(p, col, rough + 0.06 * smooth(4., 7., t)))
        M.join(old, new, "Cavity" if t >= 5.5 else "Skin")
        old = new
    M.cap(old, "Cavity")


def ear_patch(H, M, side, border, aa):
    zc = 103. - 1.1 * H.old
    rz = 31.5 + 2.6 * H.old - 1.2 * H.child
    w = float(H.profile(105.)[0])

    # radius, lateral projection, posterior shift
    profiles = [
        (1.00, -0.9, 0.0),
        (0.966, 5.8, 0.4),
        (0.893, 14.4, 1.7),
        (0.815, 17.1, 2.0),
        (0.730, 11.2, 1.1),
        (0.641, 9.1, 0.7),
        (0.539, 13.5, -0.6),
        (0.421, 10.2, -1.6),
        (0.284, 6.3, -2.0),
        (0.127, 4.6, -2.1)
    ]
    sub = 3 if H.high else 1
    rows = profile_sample(profiles, sub)
    old = border

    for k, row in enumerate(rows):
        r, lift, posterior = row
        t = k / sub
        new = []

        for j, a in enumerate(aa):
            c, s = cos(a), sin(a)
            z = zc + rz * s * r
            d = -5.8 - c * (16.0 + 2.4 * s) * r
            d -= 0.176 * (z - zc)
            d -= posterior

            x = w - 1.4 + lift

            # Helix projects furthest posteriorly.
            x += 2.3 * ga(c - 0.55, 0.53) * ga(t - 3., 1.45)
            # Rounded lower lobule.
            x += 3.1 * ga(s + 0.78, 0.32) * ga(t - 3.7, 2.4)
            # Antihelix bifurcation.
            x += 2.2 * ga(s - 0.48, 0.27) * ga(t - 5.8, 1.15)
            # Tragus and antitragus interrupt the conchal bowl.
            x += 4.4 * ga(c + 0.91, 0.27) * ga(t - 6.6, 1.0)
            x += 2.8 * ga(s + 0.76, 0.24) * ga(t - 6.6, 1.25)
            x -= 2.5 * ga(c + 0.63, 0.37) * ga(t - 8.1, 0.88)

            p = np.array([side * x, d, z])
            if k == 0:
                p = mix(M.p[border[j]], p, 0.75)

            dark = 1. - 0.18 * ga(t - 5., 0.76)
            dark -= 0.31 * smooth(6.8, 9., t)
            dark -= 0.17 * ga(c + 0.6, 0.36) * ga(t - 8.1, 0.8)
            new.append(H.sv(M, p, "ear", dark))

        M.join(old, new)
        old = new

    M.cap(old)


def skin_mesh(H):
    M = Mesh(H, "head_skin_" + H.tag)
    sub = 3 if H.high else 1
    half_angles = interpolate_list(HALF_ANGLES, sub)
    zz = interpolate_list(SKIN_Z, sub)
    half = len(half_angles) - 1
    n = half * 2

    aa = np.array([
        half_angles[i] if i >= 0 else -half_angles[-i]
        for i in range(-half, half)
    ])

    P, G = projected_grid(H, aa, zz)
    nz = len(zz)

    def zi(z):
        return SKIN_Z.index(z) * sub

    openings = []
    for side in (-1, 1):
        openings.append(("eye", side, sub, 10 * sub, zi(96), zi(132)))
        openings.append(("nose", side, 0, 4 * sub, zi(68), zi(86)))
        openings.append(("ear", side, 12 * sub, 15 * sub, zi(68), zi(132)))
    openings.append(("mouth", 0, -6 * sub, 6 * sub, zi(32), zi(68)))

    def skip(i, j):
        for _, side, lo, hi, low, high in openings:
            if side < 0:
                x0, x1 = -hi, -lo
            else:
                x0, x1 = lo, hi
            if x0 <= i < x1 and low <= j < high:
                return True
        return False

    indices = np.empty((nz, n), dtype=np.int32)

    for j in range(nz):
        for k in range(n):
            v = H.sv(M, P[j, k])
            indices[j, k] = v
            if 1 < j < nz - 2:
                M.normal[v] = G[j, k]

    def index(i, j):
        return int(indices[j, (i + half) % n])

    for j in range(nz - 1):
        for i in range(-half, half):
            if not skip(i, j):
                M.face((index(i, j), index(i + 1, j),
                        index(i + 1, j + 1), index(i, j + 1)))

    M.cap([index(i, nz - 1) for i in range(-half, half)])
    M.cap([index(i, 0) for i in range(half - 1, -half - 1, -1)])

    for kind, side, lo, hi, low, high in openings:
        if side < 0:
            def local(i, j):
                return index(-i, j)
        else:
            def local(i, j):
                return index(i, j)

        border, alpha = rect_loop(local, lo, hi, low, high)

        # The interpolated geometric normals give a smoother transition
        # between the field surface and the feature loops.
        for i in border:
            M.normal.pop(i, None)

        if kind == "eye":
            orbital_patch(H, M, side, border, alpha)
        elif kind == "mouth":
            mouth_patch(H, M, border, alpha)
        elif kind == "nose":
            nostril_patch(H, M, side, border, alpha)
        elif kind == "ear":
            ear_patch(H, M, side, border, alpha)

    H.skin_bvh = M.bvh()
    obj = M.finish()
    return obj


# ==========================================================================
# Surface-bound eyebrows
# ==========================================================================

def brow_mesh(H):
    M = Mesh(H, "hair_brows_" + H.tag, "Brow")
    rng = rng_for(H.F, 547)
    n = int(68 + 17 * H.old) if H.high else 17
    steps = 6 if H.high else 3

    for side in (-1, 1):
        for j in range(n):
            u = (j + rng.uniform(0., 0.68)) / n
            x0 = 12.3 + 41.4 * u
            arch = (3.8 + 2.4 * H.female) * sin(PI * u)
            z0 = H.brow_z + arch - 2.75 * u
            z0 += rng.uniform(-2.15, 1.4) * (1.1 - 0.5 * u)

            dx = rng.uniform(2.8, 5.3) * (0.55 + 0.55 * u)
            dz = rng.uniform(2.9, 5.0) * (1. - u) - 1.35 * u
            base = H.hair * rng.uniform(0.52, 1.05) + 0.0035
            old = None

            for t in np.linspace(0., 1., steps):
                x = side * (x0 + dx * t)
                z = z0 + dz * t + 0.68 * sin(PI * t)
                w = (0.24 if H.high else 0.68) * (
                    1. - 0.88 * t
                ) * (1. + 0.3 * H.old)

                row = []
                for k in (-1., 1.):
                    xx = x - side * k * w * dz / max(1., dx)
                    zz = z + k * w
                    d = H.skin_depth(xx, zz) + 0.20 + 0.15 * sin(PI * t)
                    row.append(M.v([xx, d, zz], base, 0.54,
                                   (j * 1.7 + k * 0.8, t, 0.)))
                if old is not None:
                    M.join(old, row, "Brow", False)
                old = row
    return M.finish()


# ==========================================================================
# Continuous sculpted hair volume
# ==========================================================================

def hair_surface(H, A, T, inner=False, under_lock=False):
    A, T = np.broadcast_arrays(arr(A), arr(T))
    aw = wrap(A)
    u = abs(aw)
    style = H.style
    long_style = style in {"wavy", "bob"}
    cropped = style == "cropped"
    messy = style == "messy"
    pony = style == "ponytail"

    edge = H.hairline(A)
    extension = smooth(0.925, 1.32, u) if long_style else 0.

    if long_style:
        bottom = (-76. if style == "wavy" else 12.)
        bottom = bottom + 10.0 * sin(3. * A + 0.8) + 4. * sin(8. * A)
        edge = mix(edge, bottom, extension)

    # Spherical cap parameterization, then a continuous curtain below
    # the occipital/temporal transition.
    start = np.minimum(164., np.maximum(edge, 91.))
    pole = np.arccos(clip((start - 149.) / 76., -1., 1.))
    split = 1. - 0.49 * extension if long_style else np.ones_like(T)
    split = np.broadcast_to(split, T.shape)
    cap_t = np.minimum(1., T / split)
    polar = np.maximum(0.002, pole * cap_t)
    z = 149. + 76. * cos(polar)
    if long_style:
        low_t = clip((T - split) / np.maximum(0.001, 1. - split), 0., 1.)
        z = np.where(T > split, mix(start, edge, low_t), z)
    else:
        z = mix(z, edge, smooth(0.83, 1., T))

    # Crown-to-parting flow; all frequencies share the same strand field.
    part = 0.32
    side = np.where(aw > part, -1., 1.)
    sweep = side * ga(aw - 0.08, 1.32) * (1. - T)**1.65
    sweep *= 0.13 if cropped else 0.52
    sweep += 0.07 * sin(2. * A + 4.1 * T) * sin(PI * T)
    flow = A + sweep

    skull_z = np.maximum(z, 91.)
    thickness = (
        7.8 if cropped else 14.5 if messy else
        18.0 if long_style else 12.8
    )
    thickness = thickness * (
        0.76 + 0.25 * sin(PI * cap_t)
    )
    thickness += 3.1 * ga(aw + 0.30, 0.82) * ga(T - 0.50, 0.31)
    thickness += 1.25 * sin(4. * flow + 1.1) * sin(PI * cap_t)

    if long_style:
        thickness += 6.4 * smooth(0.40, 0.93, T) * extension

    phase = A + 0.052 * sin(3. * A + 4.4 * T)
    phase += 0.035 * sin(5. * A - 3.5 * T)
    phase += 0.11 * sin(2.5 * T + A) * sin(PI * T)

    coarse = (0.5 + 0.5 * cos(17. * phase + 0.4))**4
    mid = (0.5 + 0.5 * cos(47. * phase + 1.7))**5
    fine = (0.5 + 0.5 * cos(109. * phase - 0.7))**6

    groove = (1.85 * coarse + 1.02 * mid + 0.54 * fine)
    groove *= smooth(0.025, 0.22, T)

    partline = ga(wrap(A - 0.31 - 0.14 * (1. - T)), 0.043)
    partline *= ga(T - 0.46, 0.34) * ga(aw, 1.33)
    groove += (1.2 if cropped else 2.4) * partline

    if not H.high:
        groove *= 0.64

    if messy:
        thickness += 2.0 * sin(9. * phase + T * 4.) * smooth(0.53, 1., T)
    if pony:
        thickness -= 2.1 * smooth(1.5, 2.7, u)

    # A soft, tapering hairline rather than a hard cap.
    edge_falloff = 1. - smooth(0.89, 1., T)
    if long_style:
        edge_falloff = mix(edge_falloff, 0.80, extension)
    thickness = 1.45 + np.maximum(0.3, thickness - 1.45 - groove) * edge_falloff

    if H.hat:
        bottom = H.hat_bottom(A)
        if H.hat == "helmet":
            bottom += 3.0
        covered = smooth(bottom - 11., bottom + 12., z)
        if H.hat == "headband":
            covered *= 1. - smooth(bottom + 65., bottom + 85., z)
        thickness = mix(thickness, 1.9 + 0.35 * sin(phase * 12.), covered)

    if inner:
        thickness = np.where(z < 92.,
                             np.maximum(1., thickness - 12.0),
                             -0.85)
    if under_lock:
        thickness += 0.25

    p = H.skull_points(flow, skull_z, thickness)
    p[..., 2] += z - skull_z

    # Long hair closes on itself below the nape, rather than becoming
    # a collection of tubes or separated scalp-to-shoulder ribbons.
    if long_style:
        fall = smooth(104., 42., z)
        wave = 5.5 * sin(A * 5.5 + T * 10.7)
        wave += 3.0 * sin(A * 8. + 5.3 * T)
        p[..., 0] += fall * (wave + 5.0) * np.sign(sin(A))
        p[..., 1] += fall * 5.0 * sin(A * 4. + 9.1 * T)
        p[..., 0] += 5.0 * np.sign(sin(A)) * extension * ga(u - 1.32, 0.39)
        if style == "bob":
            p[..., 0] -= np.sign(sin(A)) * 8.0 * smooth(0.80, 1., T)
            p[..., 1] += 4.1 * smooth(0.80, 1., T)
        if inner:
            p[..., 0] -= 5.3 * sin(A) * fall
            p[..., 1] -= 5.3 * cos(A) * fall

    base = np.broadcast_to(H.hair, p.shape).copy()
    if cropped:
        grey = np.array([0.315, 0.302, 0.278])
        amount = 0.42 * ga(u - 1.64, 0.59) * H.old
        base = mix(base, grey, amount[..., None])

    hue = 0.67 + 0.34 * T + 0.095 * sin(19. * phase + 0.53)
    hue += 0.085 * sin(41. * phase + 1.2)
    hue += 0.065 * sin(73. * phase - T)
    hue -= 0.11 * coarse + 0.084 * mid
    hue += 0.12 * ga(T - 0.57, 0.19) * sin(7. * A + 0.7)

    if inner:
        hue *= 0.63

    colour = base * hue[..., None]
    detail = phase * 1120.
    return p, colour, detail


def hair_volume(H):
    M = Mesh(H, "hair_volume_" + H.tag, "Hair")
    long_style = H.style in {"wavy", "bob"}

    n = 300 if H.high else 54
    rows = 120 if H.high else (25 if long_style else 23)
    aa = angles(n)
    tt = np.linspace(0.006, 1., rows + 1)

    A, T = np.meshgrid(aa, tt)
    P, C, D = hair_surface(H, A, T)

    old = None
    first = None

    for j in range(len(tt)):
        ring = [
            M.v(P[j, i], C[j, i], 0.50,
                (D[j, i], tt[j], 0.))
            for i in range(n)
        ]
        if old is not None:
            M.join(old, ring)
        else:
            first = ring
        old = ring
    M.cap(first)

    # For long styles the inner curtain rises all the way back to the
    # nape; short hair turns inward immediately under the hairline.
    inner_tt = (
        np.linspace(0.994, 0.39, 28 if H.high else 7)
        if long_style else
        np.array([0.993, 0.965, 0.925])
    )

    A, T = np.meshgrid(aa, inner_tt)
    P, C, D = hair_surface(H, A, T, inner=True)
    for j in range(len(inner_tt)):
        ring = [
            M.v(P[j, i], C[j, i], 0.55,
                (D[j, i], inner_tt[j], 0.))
            for i in range(n)
        ]
        M.join(old, ring)
        old = ring

    # Interior closure is buried beneath the scalp.
    M.cap(old)

    # Thin pointed terminal locks remain supported by the common volume.
    count = 32 if H.high else 21
    rng = rng_for(H.F, 807)

    for j in range(count):
        a = TAU * (j + rng.uniform(-0.25, 0.25)) / count
        length = rng.uniform(0.10, 0.21)
        halfwidth = rng.uniform(0.080, 0.145)
        steps = 8 if H.high else 4
        cols = 5 if H.high else 3

        lock_a = []
        lock_t = []
        us = np.linspace(-1., 1., cols)
        ts = np.linspace(0., 1., steps)

        for t in ts:
            width = halfwidth * (1. - 0.96 * t**1.6)
            lock_a.append(a + width * us + 0.026 * sin(PI * t + j))
            lock_t.append(np.full(cols, 1. - length + length * t))

        lock_a = arr(lock_a)
        lock_t = arr(lock_t)
        p, c, d = hair_surface(H, lock_a, lock_t, under_lock=True)

        normal = np.stack((sin(lock_a), cos(lock_a),
                           np.full_like(lock_a, 0.11)), axis=-1)
        relief = (0.35 + 1.26 * (1. - us**2))[None, :]
        relief = relief * (0.28 + 0.72 * sin(PI * ts[:, None]))
        p += normal * relief[..., None]

        # Tips are flat, pointed and only slightly beyond the silhouette.
        p[..., 2] -= (2.6 + 1.4 * sin(j)) * ts[:, None]**4
        old = None
        for k in range(steps):
            row = [
                M.v(p[k, q], c[k, q] * 1.08, 0.48,
                    (d[k, q], ts[k], 0.))
                for q in range(cols)
            ]
            if old is not None:
                M.join(old, row, "Hair", False)
            old = row

    return M.finish()


def plait_volume(H):
    M = Mesh(H, "hair_plaits_" + H.tag, "Hair")
    n = 28 if H.high else 8
    sections = 78 if H.high else 15

    for side in (-1., 1.):
        old = None
        for t in np.linspace(0., 1., sections + 1):
            center = np.array([
                side * (65. + 12.5 * sin(PI * t * 0.72)),
                -25.5 + 40. * t,
                108. - 195. * t
            ])

            ring = []
            for a in angles(n):
                phase = 3. * a - 10.5 * TAU * t
                r = (10.3 - 5.4 * t) * (
                    1. + 0.22 * cos(phase) + 0.07 * cos(2. * phase)
                )
                if t > 0.91:
                    r *= 1. - 0.79 * smooth(0.91, 1., t)
                p = center + np.array([
                    r * cos(a), 0.82 * r * sin(a),
                    1.35 * sin(phase)
                ])
                col = H.hair * (0.82 + 0.23 * cos(phase) + 0.17 * t)
                ring.append(M.v(p, col, 0.50,
                                (phase * 12., t, 0.)))
            if old is not None:
                M.join(old, ring)
            else:
                M.cap(ring)
            old = ring
        M.cap(old)

    return M.finish()


def ponytail_volume(H):
    M = Mesh(H, "hair_ponytail_" + H.tag, "Hair")
    n = 80 if H.high else 14
    steps = 70 if H.high else 17
    old = None
    for t in np.linspace(0., 1., steps + 1):
        center = np.array([
            6.5 * sin(PI * t),
            -94. - 29. * sin(PI * t * 0.80),
            130. - 199. * t
        ])
        ring = []
        for a in angles(n):
            phase = a + 0.20 * sin(6. * t + 2. * a)
            r = 9. + 15. * sin(PI * t)**0.73
            r *= 1. + 0.08 * cos(13. * phase)
            if t > 0.88:
                r *= 1. - 0.70 * smooth(0.88, 1., t)
            p = center + arr([r * cos(a), 0.70 * r * sin(a), 0.])
            ring.append(M.v(
                p, H.hair * (0.75 + 0.27 * t + 0.13 * sin(17. * phase)),
                0.5, (phase * 210., t, 0.)
            ))
        if old is not None:
            M.join(old, ring)
        else:
            M.cap(ring)
        old = ring
    M.cap(old)
    return M.finish()


# ==========================================================================
# Single beard volume and attached moustache region
# ==========================================================================

def beard_volume(H):
    M = Mesh(H, "hair_beard_" + H.tag, "Hair")
    n = 128 if H.high else 30
    rows = 55 if H.high else 10

    # The inner perimeter is the mouth opening. The outer perimeter
    # follows the upper cheeks, sideburns and lower chin line.
    old = None
    first = None

    for t in np.linspace(0., 1., rows + 1):
        ring = []
        for a in angles(n):
            c = cos(a)
            s = sin(a)
            x0 = (H.mouth_w + 3.1) * c
            z0 = H.mouth_z + (11.1 if s >= 0. else 12.1) * s
            x1 = 56.2 * np.sign(c) * abs(c)**0.74
            if s >= 0.:
                z1 = 67.5 + 15.4 * abs(c)**2.4 - 4.4 * ga(c, 0.27)
            else:
                z1 = -14.5 + 53. * abs(c)**1.75

            x = mix(x0, x1, t)
            z = mix(z0, z1, t)

            # Chin hairs turn under the rounded mandible.
            depth = H.skin_depth(x, max(1.8, z), 58.)
            if z < 2.:
                depth -= (2. - z) * 0.61

            facial = 0.8 + 0.2 * ga(x, 39.)
            thickness = 6.5 + 6.0 * max(0., -s) + 2.2 * t
            thickness *= facial
            thickness *= (0.33 + 0.67 * smooth(0., 0.12, t))
            thickness *= (1. - 0.82 * smooth(0.84, 1., t))

            flow = a + 0.05 * sin(3.5 * t + 5. * a)
            groove = 0.86 * (0.5 + 0.5 * cos(37. * flow))**3
            groove += 0.52 * (0.5 + 0.5 * cos(73. * flow))**4

            p = np.array([
                x + 1.8 * c * sin(PI * t),
                depth + max(0.55, thickness - groove),
                z
            ])
            col = H.hair * (
                0.72 + 0.26 * t + 0.14 * sin(29. * flow)
                + 0.08 * sin(57. * flow)
            )
            ring.append(M.v(p, col, 0.52, (flow * 530., t, 0.)))
        if old is not None:
            M.join(old, ring)
        else:
            first = ring
        old = ring

    # Recess both the outer edge and the mouth opening into the skin.
    for boundary in (first, old):
        inner = []
        for i in boundary:
            p = M.p[i].copy()
            p[1] -= 3.6
            inner.append(M.v(p, H.hair * 0.44, 0.58, M.detail[i]))
        M.join(boundary, inner)

    return M.finish()


def head_lod(H):
    result = [skin_mesh(H)]
    result.extend([eye_mesh(H, -1), eye_mesh(H, 1)])
    result.append(brow_mesh(H))

    if H.style not in {"none", "bald"}:
        result.append(hair_volume(H))
        if H.style == "plaits":
            result.append(plait_volume(H))
        elif H.style == "ponytail":
            result.append(ponytail_volume(H))

    if H.beard == "full":
        result.append(beard_volume(H))

    return result


def build_head(J, F):
    return paired(J, F, head_lod)


# ==========================================================================
# Shared tailored headwear utilities
# ==========================================================================

def eval_fn(f, a):
    if callable(f):
        return f(a)
    return np.zeros_like(a, dtype=float) + f

def garment_ring(M, H, a, z, offset, colour, rough, kind,
                 ribs=0., rib_count=100, phase=0.):
    z = eval_fn(z, a)
    off = eval_fn(offset, a)
    rib_phase = a * rib_count + phase

    if H.high and ribs:
        off = off + ribs * cos(rib_phase)

    P = H.skull_points(a, z, off)
    C = arr(colour)
    ring = []

    for i in range(len(a)):
        c = C * (1. + 0.043 * cos(rib_phase[i]))
        ring.append(M.v(P[i], c, rough,
                        (rib_phase[i], float(z[i]) * 0.1, 0.)))
    return ring


def band(M, H, bottom, top, offset, colour, kind="Knit",
         thickness=5., n=None, rough=0.76, ribs=0.):
    n = n or (160 if H.high else 32)
    aa = angles(n)

    profiles = (
        [(0., -3.5), (0., -1.1), (0.015, 0.),
         (0.05, 0.32), (0.12, 0.55),
         (0.24, 0.7), (0.38, 0.80), (0.50, 0.85),
         (0.62, 0.80), (0.76, 0.70), (0.88, 0.55),
         (0.95, 0.32), (0.985, 0.), (1., -1.1),
         (1., -3.5), (0.98, -thickness), (0.80, -thickness),
         (0.50, -thickness), (0.20, -thickness),
         (0.025, -thickness)]
        if H.high else
        [(0., -3.6), (0.025, 0.), (0.25, 0.6), (0.55, 0.9),
         (0.80, 0.6), (0.98, 0.), (1., -3.5),
         (0.75, -thickness), (0.25, -thickness)]
    )
    low = eval_fn(bottom, aa)
    high = eval_fn(top, aa)
    ofs = eval_fn(offset, aa)
    rings = []

    for t, e in profiles:
        z = mix(low, high, t)
        ring = garment_ring(M, H, aa, z, ofs + e, colour,
                            rough, kind, ribs)
        rings.append(ring)

    for a, b in zip(rings, rings[1:] + rings[:1]):
        M.join(a, b, kind)


def dome(M, H, bottom, offset, colour, kind="Knit",
         n=None, levels=None, height=7., rough=0.74,
         thickness=5., ribs=0., rear_colour=None):
    n = n or (128 if H.high else 32)
    levels = levels or (32 if H.high else 11)
    aa = angles(n)
    low = eval_fn(bottom, aa)
    ofs = eval_fn(offset, aa)

    polar_end = np.arccos(clip((low - 149.) / 76., -1., 1.))
    old = None

    for k, t in enumerate(np.linspace(0.008, 1., levels + 1)):
        p = polar_end * t
        z = 149. + 76. * cos(p)
        phase = aa * 100.
        rr = ribs * cos(phase) * smooth(0.1, 0.6, t) if H.high else 0.
        P = H.skull_points(aa, z, ofs + rr)

        # Rounded crown, with zero derivative at the pole.
        P[:, 2] += height * cos(0.5 * PI * t)**2
        ring = []

        for i, a in enumerate(aa):
            c = arr(colour)
            r = rough
            if rear_colour is not None:
                rear = smooth(1.25, 1.75, abs(wrap(a)))
                rear *= smooth(0.32, 0.68, t)
                c = mix(c, arr(rear_colour), rear)
                r = mix(rough, 0.46, rear)
            ring.append(M.v(P[i], c, r,
                            (phase[i], t * 9., 0.)))
        if old is None:
            M.cap(ring, kind)
        else:
            M.join(old, ring, kind)
        old = ring

    # Real folded bottom edge and concealed return.
    returns = (
        [(0., 1.), (0.55, 3.2), (2.1, thickness),
         (6., thickness), (13., thickness), (22., thickness)]
        if H.high else [(0.8, 3.7), (8., thickness), (22., thickness)]
    )
    for rise, inward in returns:
        ring = garment_ring(M, H, aa, low + rise, ofs - inward,
                            arr(colour) * 0.87, rough, kind)
        M.join(old, ring, kind)
        old = ring


def strip(M, points, lateral, widths, thickness, colour,
          kind="Cloth", rough=0.64):
    P = arr(points)
    rings = []
    for i, p in enumerate(P):
        tangent = unit(P[min(len(P)-1, i+1)] - P[max(0, i-1)])
        a = unit(lateral[i])
        a = unit(a - tangent * np.dot(a, tangent))
        b = unit(np.cross(tangent, a))
        w = widths[i] if not np.isscalar(widths) else widths
        h = thickness[i] if not np.isscalar(thickness) else thickness
        ring = [
            M.v(p + a * sx * w + b * sy * h, colour, rough)
            for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))
        ]
        rings.append(ring)

    for a, b in zip(rings[:-1], rings[1:]):
        M.join(a, b, kind)
    M.cap(rings[0], kind)
    M.cap(rings[-1], kind)


def cord(M, points, radii, colour, kind="Rubber",
         rough=0.48, sides=6, cyclic=False, initial=(0, 1, 0)):
    points = arr(points)
    rings = []
    previous = arr(initial)

    for i, p in enumerate(points):
        if cyclic:
            tangent = unit(points[(i+1) % len(points)]
                           - points[(i-1) % len(points)])
        else:
            tangent = unit(points[min(i+1, len(points)-1)]
                           - points[max(i-1, 0)])
        axis = previous - tangent * np.dot(previous, tangent)
        if np.linalg.norm(axis) < 0.01:
            axis = np.cross(tangent, [1., 0., 0.])
        if np.linalg.norm(axis) < 0.01:
            axis = np.cross(tangent, [0., 0., 1.])
        axis = unit(axis)
        b = unit(np.cross(tangent, axis))
        previous = axis
        radius = radii if np.isscalar(radii) else radii[i]
        rings.append([
            M.v(p + radius * (cos(a) * axis + sin(a) * b),
                colour, rough, (a * 4., i * 0.15, 0.))
            for a in angles(sides)
        ])

    for a, b in zip(rings[:-1], rings[1:]):
        M.join(a, b, kind)
    if cyclic:
        M.join(rings[-1], rings[0], kind)
    else:
        M.cap(rings[0], kind)
        M.cap(rings[-1], kind)


def block(M, center, axes, dimensions, colour, kind="Rubber",
          rough=0.43):
    center = arr(center)
    ax, ay, az = [unit(a) for a in axes]
    w, d, h = arr(dimensions) * 0.5
    sides = 12 if M.H.high else 6
    sections = (
        [(-1., 0.76), (-0.86, 0.97), (-0.65, 1.),
         (0.65, 1.), (0.86, 0.97), (1., 0.76)]
        if M.H.high else [(-1., 0.9), (1., 0.9)]
    )
    old = None
    for z, radius in sections:
        ring = []
        for a in angles(sides):
            x = np.sign(cos(a)) * abs(cos(a))**0.33
            y = np.sign(sin(a)) * abs(sin(a))**0.33
            p = center + radius * (w*x*ax + d*y*ay) + h*z*az
            ring.append(M.v(p, colour, rough))
        if old is not None:
            M.join(old, ring, kind)
        else:
            M.cap(ring, kind)
        old = ring
    M.cap(old, kind)


def panel(M, position, colour, kind="Cloth", rough=0.67,
          nu=16, nv=10, thickness=5.):
    grids = []
    for inward in (0., thickness):
        grid = []
        for j in range(nv + 1):
            row = []
            for i in range(nu + 1):
                u = i / nu
                v = j / nv
                p = position(u, v, inward)
                c = arr(colour) * (0.86 if inward else 1.)
                row.append(M.v(p, c, rough,
                               (u * TAU * 14., v * 8., 0.)))
            grid.append(row)
        for a, b in zip(grid[:-1], grid[1:]):
            M.join(a, b, kind, False)
        grids.append(grid)

    A, B = grids
    M.join(A[0], B[0], kind, False)
    M.join(A[-1], B[-1], kind, False)
    M.join([r[0] for r in A], [r[0] for r in B], kind, False)
    M.join([r[-1] for r in A], [r[-1] for r in B], kind, False)


# ==========================================================================
# Beanie, pompom and headband
# ==========================================================================

def make_pompom(M, H, colour):
    center = H.skull(0., 224.98, 5.5)
    center[2] += 28.5
    n = 64 if H.high else 12
    levels = 32 if H.high else 6
    old = None

    for j in range(1, levels):
        a1 = PI * j / levels
        ring = []
        for a in angles(n):
            lobes = (
                1.65 * sin(13. * a + 4. * a1)
                + 1.18 * sin(23. * a - 9. * a1)
                + 0.9 * sin(11. * a1 + 2. * a)
            ) * sin(a1)
            r = 22.8 + lobes
            p = center + r * arr([
                sin(a1) * sin(a), sin(a1) * cos(a), cos(a1)
            ])
            c = arr(colour) * (0.97 + 0.045 * lobes)
            ring.append(M.v(p, c, 0.86, (a * 76., a1 * 10., 0.)))
        if old is not None:
            M.join(old, ring, "Knit")
        else:
            M.cap(ring, "Knit")
        old = ring
    M.cap(old, "Knit")


def beanie_lod(H):
    M = Mesh(H, "hat_beanie_" + H.tag, "Knit")
    colour = arr(H.F.get("hat_colour", (0.23, 0.036, 0.028)))
    bottom = H.hat_bottom

    # The fitted dome and turned-up brim are separate layers of the
    # same knitted garment. The outer brim is 8 mm above the dome.
    dome(M, H, lambda a: bottom(a) + 4.5, 5.5, colour,
         "Knit", n=192 if H.high else 28,
         levels=36 if H.high else 10,
         height=6.0, rough=0.77, thickness=4.7, ribs=0.25)

    band(M, H, bottom, lambda a: bottom(a) + 60.,
         13.2, colour * 1.05, "Knit", thickness=5.5,
         n=224 if H.high else 32, rough=0.79, ribs=0.40)

    if H.F.get("pompom", False):
        make_pompom(M, H, arr(H.F.get("pom_colour", colour * 1.1)))

    return M.finish()

def build_beanie(J, F):
    return paired(J, F, beanie_lod)


def headband_lod(H):
    M = Mesh(H, "hat_headband_" + H.tag, "Knit")
    colour = arr(H.F.get("hat_colour", (0.13, 0.053, 0.083)))
    bottom = lambda a: H.hat_bottom(a) - 1.5
    band(M, H, bottom, lambda a: bottom(a) + 75.,
         8.5, colour, "Knit", thickness=5.,
         n=224 if H.high else 44, rough=0.77, ribs=0.37)
    return M.finish()

def build_headband(J, F):
    return paired(J, F, headband_lod)


# ==========================================================================
# Ear flaps, helmet pads and visors
# ==========================================================================

def ear_pad(M, H, side, colour, offset=22., low=65.,
            high=135., kind="Foam"):
    def pos(u, v, inside):
        a = side * mix(1.24, 2.02, u)
        q = 2. * u - 1.
        z = mix(low + 14. * q*q, high - 3. * q*q, v)
        p = H.skull(a, max(56., z),
                    offset - inside + 2.2 * sin(PI*v) * sin(PI*u))
        p[2] += min(0., z - 56.)
        return p

    panel(M, pos, colour, kind, 0.72,
          nu=20 if H.high else 5,
          nv=16 if H.high else 5, thickness=6.0)


def visor(M, H, colour, z0, angle, reach, kind="Shell"):
    def pos(u, v, inside):
        a = mix(-angle, angle, u)
        shape = max(0.005, 1. - (2. * u - 1.)**2)
        p = H.skull(a, z0, 13.)
        p[0] += 9.0 * v * sin(a)
        p[1] += reach * v * shape**0.66
        p[2] = z0 - 3.7 * v - 3.8 * (2. * u - 1.)**2
        p[2] += 1.4 * sin(PI * v) - inside
        return p
    panel(M, pos, colour, kind, 0.35,
          nu=36 if H.high else 10,
          nv=8 if H.high else 2, thickness=4.5)


def earflap_lod(H):
    M = Mesh(H, "hat_earflap_" + H.tag, "Cloth")
    col = arr(H.F.get("hat_colour", (0.090, 0.069, 0.046)))
    trim = arr(H.F.get("trim_colour", (0.25, 0.18, 0.105)))
    bottom = lambda a: H.hat_bottom(a) + 1.5

    dome(M, H, bottom, 12., col, "Cloth", height=8., thickness=5.)
    band(M, H, bottom, lambda a: bottom(a) + 34.,
         18., trim, "Knit", thickness=5.5, ribs=0.36)

    for side in (-1., 1.):
        ear_pad(M, H, side, col, 20., 42., 134., "Cloth")
        pts = [H.skull(side * 1.58, z, 22.) for z in (68., 59., 56.)]
        pts += [arr([side * 73., -3., 38.]),
                arr([side * 69., 1., 19.]),
                arr([side * 65., 4., 1.])]
        cord(M, pts, 2.5, trim, "Knit", 0.74,
             sides=8 if H.high else 4)

    return M.finish()

def build_earflap_hat(J, F):
    return paired(J, F, earflap_lod)


# ==========================================================================
# Modern ski helmet and fitted chin webbing
# ==========================================================================

def helmet_bottom(a):
    u = abs(wrap(a))
    return (143.5 - 26.5 * smooth(0.30, 1.51, u)
            - 17.5 * smooth(1.66, 2.95, u))

def helmet_webbing(M, H, side, dark):
    # Webbing follows the cheek, mandibular angle and under-chin plane.
    for rear in (False, True):
        controls = arr([
            H.skull(side * (1.90 if rear else 1.27),
                    96. if rear else 91., 20.),
            [side * (70. if rear else 64.),
             -8. if rear else 34., 69.],
            [side * (63. if rear else 57.),
             7. if rear else 43., 46.],
            [side * 51., 35., 27.],
            [side * 40., 43., 10.],
            [side * 28., 43., -3.]
        ])

        t = np.linspace(0., 1., len(controls))
        samples = np.linspace(0., 1., 18 if H.high else 6)
        P = PchipInterpolator(t, controls, axis=0)(samples)
        lateral = [[0.15 * side, 1., 0.32] for _ in P]
        strip(M, P, lateral, 4.65, 1.05, dark, "Cloth", 0.64)


def helmet_lod(H):
    M = Mesh(H, "hat_helmet_" + H.tag, "Shell")
    shell = arr(H.F.get("helmet_colour", (0.035, 0.064, 0.098)))
    rear = shell * arr([0.55, 0.60, 0.64])
    dark = arr([0.008, 0.011, 0.015])
    rubber = arr([0.018, 0.022, 0.026])

    dome(M, H, helmet_bottom, 21.5, shell, "Shell",
         n=144 if H.high else 32,
         levels=34 if H.high else 11,
         height=10., rough=0.30, thickness=6.5,
         rear_colour=rear)

    # Molded lower rim.
    band(M, H, helmet_bottom,
         lambda a: helmet_bottom(a) + 9.,
         22.6, rubber, "Rubber", thickness=5.3,
         n=144 if H.high else 24, rough=0.50)

    visor(M, H, shell, 147., 0.84, 16., "Shell")

    for side in (-1., 1.):
        # Vent recesses have dark inserts and a contrasting edge.
        vent_specs = [(0.66, 0.42, 1.10), (1.11, 0.46, 1.19),
                      (1.55, 0.52, 1.25), (2.40, 0.96, 1.54)]

        for j, (az, p0, p1) in enumerate(vent_specs):
            steps = 18 if H.high else 5
            path = []
            lateral = []
            widths = []

            for t in np.linspace(0., 1., steps):
                a = side * (az + 0.11 * sin(PI * t))
                p = mix(p0, p1, t)
                z = 149. + 76. * cos(p)
                q = H.skull(a, z, 22.6)
                end = np.arccos(clip((helmet_bottom(a)-149.)/76., -1., 1.))
                q[2] += 10. * cos(0.5 * PI * min(1., p/end))**2
                path.append(q)
                lateral.append([cos(a), -sin(a), 0.])
                widths.append(0.35 + 2.5 * sin(PI * t)**0.52)

            strip(M, path, lateral, widths, 0.38, dark,
                  "Rubber", 0.56)

        ear_pad(M, H, side, rubber, 22., 64., 130., "Foam")
        helmet_webbing(M, H, side, dark)

    P = [
        [x, 43. + 4.3 * cos(x / 28. * PI / 2.),
         -3. - 3.7 * cos(x / 28. * PI / 2.)]
        for x in np.linspace(-28., 28., 18 if H.high else 6)
    ]
    strip(M, P, [[0., 1., 0.]] * len(P), 4.8, 1.1,
          dark, "Cloth", 0.65)

    block(M, [10., 47.2, -5.1],
          [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
          [21., 10., 11.], (0.047, 0.052, 0.056))
    block(M, [12., 52.1, -5.],
          [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
          [9., 2.5, 5.2], (0.28, 0.018, 0.009))

    adjust = H.skull(PI, 109., 24.)
    block(M, adjust,
          [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
          [36., 11., 19.], rubber)
    if H.high:
        circle = [
            adjust + arr([9.5 * cos(a), -6.4, 9.5 * sin(a)])
            for a in angles(32)
        ]
        cord(M, circle, 2.0, dark, "Rubber", 0.39,
             sides=8, cyclic=True, initial=(0, 1, 0))

    return M.finish()

def build_ski_helmet(J, F):
    return paired(J, F, helmet_lod)


# ==========================================================================
# Cylindrical goggles, gasket, frame and helmet strap
# ==========================================================================

def goggles_lod(H):
    M = Mesh(H, "hat_goggles_" + H.tag, "Rubber")
    pushed = bool(H.F.get("goggles_up", False))
    z0 = 178.5 if pushed else H.ez + 0.6
    lenscol = arr(H.F.get("lens_colour", (0.075, 0.18, 0.25)))
    framecol = arr(H.F.get("goggle_colour", (0.017, 0.022, 0.029)))
    strapcol = arr(H.F.get("strap_colour", (0.050, 0.062, 0.074)))
    n = 112 if H.high else 30

    def lens_point(a, r, offset=0.):
        c = np.sign(cos(a)) * abs(cos(a))**0.73
        s = np.sign(sin(a)) * abs(sin(a))**0.79
        x = 79.5 * c * r
        z = z0 + 30.5 * s * r
        if s < 0.:
            z += 14.5 * ga(x, 15.5) * (-s) * r
        radius = 121. if pushed else 113.
        center = 17. if pushed else 13.
        d = center + sqrt(max(1., radius*radius - x*x))
        if pushed:
            d -= 0.30 * (z - z0)
        return np.array([x, d + offset, z])

    old = None
    levels = (
        [0.025, 0.10, 0.20, 0.32, 0.44, 0.56, 0.68,
         0.78, 0.87, 0.94, 0.98, 1.]
        if H.high else [0.08, 0.36, 0.68, 1.]
    )
    for r in levels:
        ring = []
        for a in angles(n):
            p = lens_point(a, r)
            col = lenscol * (0.77 + 0.28 * (p[2] - z0 + 31.) / 62.)
            col += arr([0.012, 0.014, 0.018]) * (1. - r)
            ring.append(M.v(p, col, 0.095))
        if old is not None:
            M.join(old, ring, "Lens")
        else:
            M.cap(ring, "Lens")
        old = ring

    sections = [
        (1.006, 0.8, "Rubber", 1.0),
        (1.018, 2.1, "Rubber", 1.0),
        (1.047, 2.8, "Rubber", 1.15),
        (1.075, 1.6, "Rubber", 1.0),
        (1.094, -1.8, "Rubber", 1.0),
        (1.094, -5.3, "Rubber", 1.0),
        (1.078, -8.5, "Rubber", 0.8),
        (1.053, -10.5, "Foam", 0.65),
        (1.025, -14., "Foam", 0.75),
        (0.991, -16.5, "Foam", 0.75),
        (0.957, -16., "Foam", 0.6),
        (0.940, -12., "Foam", 0.6),
        (0.945, -5.7, "Rubber", 0.65),
        (0.965, -2.1, "Rubber", 0.7)
    ]
    if not H.high:
        sections = [sections[i] for i in (2, 4, 6, 9, 11, 13)]

    for dr, doff, kind, value in sections:
        ring = [
            M.v(lens_point(a, dr, doff), framecol * value,
                0.76 if kind == "Foam" else 0.4)
            for a in angles(n)
        ]
        M.join(old, ring, kind)
        old = ring

    M.cap(old, "Rubber")

    strap_z = 174. if pushed else 119.
    offset = 27.5 if H.hat == "helmet" else 12.5

    for side in (-1., 1.):
        def position(u, v, inward):
            a = side * mix(1.03, PI, u)
            z = strap_z - 18. - 4. * cos(a) + 36. * v
            p = H.skull(a, z, offset - inward)
            if u < 0.23:
                anchor = lens_point(0. if side > 0 else PI, 1.065, -4.)
                anchor[2] += (v - 0.5) * 35.
                p = mix(anchor, p, smooth(0., 0.23, u))
            return p

        panel(M, position, strapcol, "Cloth", 0.61,
              nu=40 if H.high else 8,
              nv=9 if H.high else 2, thickness=4.)

        buckle = H.skull(side * 1.63, strap_z, offset + 3.)
        block(M, buckle, [[0, 1, 0], [side, 0, 0], [0, 0, 1]],
              [21., 6., 39.], framecol, "Rubber", 0.43)

    return M.finish()

def build_goggles(J, F):
    return paired(J, F, goggles_lod)


# ==========================================================================
# Peaked police cap
# ==========================================================================

def police_lod(H):
    M = Mesh(H, "hat_police_" + H.tag, "Cloth")
    navy = arr(H.F.get("hat_colour", (0.008, 0.018, 0.040)))
    black = arr([0.006, 0.009, 0.014])
    silver = arr([0.44, 0.49, 0.54])

    def lower(a):
        return 141. - 13. * smooth(0.6, 1.7, abs(wrap(a)))

    band(M, H, lower, lambda a: lower(a) + 36.,
         11., navy, "Cloth", 5.5, rough=0.62)

    n = 128 if H.high else 36
    aa = angles(n)
    profiles = [
        (1., 11., 0., 0.),
        (0.96, 16., 2., 1.),
        (0.85, 21., 6., 3.),
        (0.74, 25., 8., 5.),
        (0.64, 26., 10., 7.),
        (0.56, 24., 9., 7.),
        (0.45, 19., 7., 6.),
        (0.33, 14., 5., 4.),
        (0.22, 11., 3., 3.),
        (0.10, 9., 2., 1.),
        (0.01, 8., 1., 0.)
    ]
    profiles = profile_sample(profiles, 3 if H.high else 1)
    old = None

    for t, offset, rise, forward in profiles:
        polar = np.arccos(clip((lower(aa) + 22. - 149.) / 76., -1., 1.))
        z = 149. + 76. * cos(polar * t)
        P = H.skull_points(aa, z, offset)
        P[:, 2] += rise + 4. * cos(aa)
        P[:, 1] += forward
        ring = [M.v(p, navy * (0.93 + 0.07 * t), 0.64) for p in P]
        if old is not None:
            M.join(old, ring, "Cloth")
        old = ring
    M.cap(old, "Cloth")

    visor(M, H, black, 147., 1., 47., "Shell")
    band(M, H, lambda a: lower(a) + 4.,
         lambda a: lower(a) + 8.2,
         12.5, silver, "Metal", 2.0,
         n=112 if H.high else 28, rough=0.28)

    center = H.skull(0., 165., 14.5)
    contour = []
    n = 32 if H.high else 16
    for i, a in enumerate(angles(n)):
        r = 10.2 if i % 2 == 0 else 7.2
        contour.append(center + arr([r*sin(a), 1., r*cos(a)]))
    cord(M, contour, 0.90, silver, "Metal", 0.25,
         sides=6 if H.high else 4, cyclic=True)

    block(M, center + [0., 1.5, 0.],
          [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
          [9., 3., 12.], silver, "Metal", 0.27)
    block(M, center + [0., 3.2, 0.],
          [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
          [4.5, 1.5, 7.], navy, "Cloth", 0.48)

    return M.finish()

def build_police_cap(J, F):
    return paired(J, F, police_lod)


# ==========================================================================
# Anatomically fitted neckwear
# ==========================================================================

def neck_band(M, H, low, high, offset, colour,
              thickness=6., twist=1.):
    n = 128 if H.high else 28

    profiles = [
        (0., -3.8), (0., -1.3), (0.018, 0.),
        (0.055, 0.7), (0.12, 1.2), (0.20, 1.9),
        (0.30, 2.8), (0.40, 2.4), (0.50, 1.5),
        (0.60, 2.6), (0.70, 3.), (0.80, 2.3),
        (0.88, 1.5), (0.94, 0.8), (0.982, 0.),
        (1., -1.3), (1., -3.8), (0.98, -thickness),
        (0.88, -thickness), (0.70, -thickness),
        (0.45, -thickness), (0.20, -thickness),
        (0.04, -thickness)
    ]

    if not H.high:
        profiles = [profiles[i] for i in (0, 2, 5, 7, 9, 11, 14, 16, 19, 21)]

    rings = []
    for t, extra in profiles:
        ring = []
        for a in angles(n):
            z1 = low(a) if callable(low) else low
            z2 = high(a) if callable(high) else high
            z = mix(z1, z2, t)
            z += (1.8 * sin(3. * a + 5.2 * t)
                  + 1.4 * sin(5. * a - 8.4 * t)) * sin(PI * t)

            p = H.neck_profile(a, z)
            ofs = offset + extra
            ofs += 1.3 * sin(5.8 * t * PI + a * twist) * sin(PI * t)
            p[0] += ofs * sin(a)
            p[1] += ofs * cos(a)

            ring.append(M.v(p, colour, 0.77,
                            (a * 83., z * 0.12, 0.)))
        rings.append(ring)

    for a, b in zip(rings, rings[1:] + rings[:1]):
        M.join(a, b, "Knit")


def gaiter_lod(H):
    M = Mesh(H, "neckwear_gaiter_" + H.tag, "Knit")
    col = arr(H.F.get("neckwear_colour", (0.032, 0.042, 0.048)))
    bottom = lambda a: H.neck_z - 54. + 3.5 * sin(a)
    top = lambda a: -4. + 24. * smooth(0.38, 1.72, abs(wrap(a)))

    neck_band(M, H, bottom, top, 11., col, 5.5, 2.)
    neck_band(M, H, lambda a: top(a) - 28.,
              lambda a: top(a) + 1.5, 16., col * 1.04, 5.)

    return M.finish()

def build_neckwarmer(J, F):
    return paired(J, F, gaiter_lod)


def scarf_lod(H):
    M = Mesh(H, "neckwear_scarf_" + H.tag, "Knit")
    col = arr(H.F.get("neckwear_colour", (0.26, 0.035, 0.028)))

    neck_band(
        M, H,
        lambda a: H.neck_z - 48. + 5. * sin(a - 0.45),
        lambda a: H.neck_z + 22. + 7. * sin(a - 0.45),
        20., col * 0.87, 7., 2.
    )
    neck_band(
        M, H,
        lambda a: H.neck_z - 14. + 7. * sin(a + 0.72),
        lambda a: -7. + 17. * smooth(0.35, 1.9, abs(wrap(a)))
                  + 5. * sin(a + 0.72),
        28., col, 7., 2.
    )

    def hanging(u, v, inward):
        x = 16. + (u - 0.5) * 65. + 8. * sin(PI * v)
        z = H.neck_z + 13. - 175. * v + 4. * (u - 0.5)
        neck = H.neck_profile(0., max(z, H.neck_z - 42.))
        d = neck[1] + 29. - inward + 4. * cos(PI * (u - 0.5))
        d += 6. * sin(PI * v) + 2. * sin(TAU * u + 2. * v)
        return np.array([x, d, z])

    panel(M, hanging, col * 0.97, "Knit", 0.79,
          nu=22 if H.high else 8,
          nv=36 if H.high else 12, thickness=6.)

    for j in range(14 if H.high else 8):
        count = 14 if H.high else 8
        p = hanging((j + 0.5) / count, 1., 2.)
        pts = [p + [0.7 * sin(j + t * 2.), 0., -t * 13.]
               for t in np.linspace(0., 1., 5)]
        cord(M, pts, [1.35, 1.25, 1., 0.78, 0.3],
             col * 0.9, "Knit", 0.78,
             sides=6 if H.high else 4)

    return M.finish()

def build_scarf(J, F):
    return paired(J, F, scarf_lod)


# ==========================================================================
# Demo skeleton and seven individually specified portraits
# ==========================================================================

def reference_joints():
    raw = {
        "Hips": (0, 0, 0.970),
        "Spine02": (0, 0, 1.070),
        "Spine01": (0, 0.005, 1.180),
        "Spine": (0, 0.012, 1.300),
        "neck": (0, 0.012, 1.485),
        "Head": (0, -0.005, 1.565),
        "crown": (0, 0, 1.780),
        "LeftShoulder": (0.025, 0, 1.435),
        "LeftArm": (0.185, 0.015, 1.425),
        "LeftForeArm": (0.376, 0.020, 1.213),
        "LeftHand": (0.543, -0.031, 1.027),
        "LeftUpLeg": (0.092, 0, 0.925),
        "LeftLeg": (0.108, -0.008, 0.505),
        "LeftFoot": (0.118, 0.020, 0.095),
        "LeftToeBase": (0.130, -0.115, 0.035),
        "LeftToeEnd": (0.137, -0.20, 0.03)
    }
    J = {k: Vector(v) for k, v in raw.items()}
    for key in list(J):
        if key.startswith("Left"):
            p = J[key]
            J["Right" + key[4:]] = Vector((-p.x, p.y, p.z))
    return J


def demo_joints(x, height, length):
    reference = reference_joints()
    J = {}
    body_scale = height / reference["crown"].z
    for name, p in reference.items():
        J[name] = Vector((
            x + p.x * body_scale, p.y * body_scale, p.z * body_scale
        ))

    skull_scale = length / 0.225
    top = Vector((x, 0., height))
    J["crown"] = top
    J["Head"] = top + (
        reference["Head"] - reference["crown"]
    ) * skull_scale
    J["neck"] = J["Head"] + (
        reference["neck"] - reference["Head"]
    ) * skull_scale
    return J


DEMO = [
    {
        "name": "01_Lukas",
        "sex": "male", "age": 38, "seed": 1103,
        "height": 1.780, "head_length": 0.225,
        "skin_tone": (0.503, 0.257, 0.168),
        "eye_colour": (0.095, 0.156, 0.174),
        "hair_colour": (0.047, 0.022, 0.012),
        "hair_style": "short", "beard": "stubble",
        "face_width": 1.028, "cranium_width": 1.012,
        "skull_depth": 1.008, "jaw_width": 1.08,
        "chin_width": 1.13, "chin_projection": 1.2,
        "cheek_fullness": 0.92, "brow_strength": 1.10,
        "nose_size": 1.055, "nose_width": 0.995,
        "bridge_width": 1.07, "tip_height": -0.1,
        "mouth_width": 52.0, "lip_fullness": 0.93,
        "mouth_curve": 0.17, "pupil_distance": 63.5,
        "eye_depth": 90.2, "freckles": 0.14,
        "asymmetry": 0.55
    },
    {
        "name": "02_Anna",
        "sex": "female", "age": 32, "seed": 1217,
        "height": 1.681, "head_length": 0.216,
        "skin_tone": (0.593, 0.326, 0.225),
        "eye_colour": (0.103, 0.185, 0.114),
        "hair_colour": (0.155, 0.055, 0.021),
        "hair_style": "wavy", "beard": "none",
        "face_width": 0.976, "cranium_width": 1.022,
        "skull_depth": 0.993, "jaw_width": 0.866,
        "chin_width": 0.93, "chin_projection": -0.4,
        "cheek_fullness": 1.26, "brow_strength": 0.64,
        "nose_size": 0.904, "nose_width": 0.91,
        "bridge_width": 0.89, "tip_height": 1.3,
        "mouth_width": 50.0, "lip_fullness": 1.25,
        "mouth_curve": 0.88, "pupil_distance": 62.2,
        "eye_depth": 89.3, "freckles": 0.62,
        "asymmetry": 0.34
    },
    {
        "name": "03_Georg",
        "sex": "male", "age": 68, "seed": 1379,
        "height": 1.735, "head_length": 0.227,
        "skin_tone": (0.435, 0.215, 0.137),
        "eye_colour": (0.105, 0.143, 0.157),
        "hair_colour": (0.212, 0.196, 0.175),
        "hair_style": "cropped", "beard": "full",
        "headwear": "beanie",
        "hat_colour": (0.102, 0.032, 0.021),
        "face_width": 1.046, "cranium_width": 1.01,
        "skull_depth": 1.024, "jaw_width": 1.045,
        "chin_width": 1.04, "chin_projection": -0.45,
        "cheek_fullness": 0.76, "brow_strength": 1.21,
        "nose_size": 1.136, "nose_width": 1.13,
        "bridge_width": 1.115, "tip_height": -1.7,
        "mouth_width": 53.0, "lip_fullness": 0.74,
        "mouth_curve": -0.18, "pupil_distance": 65.0,
        "eye_depth": 89.4, "asymmetry": 0.72
    },
    {
        "name": "04_Helene",
        "sex": "female", "age": 65, "seed": 1489,
        "height": 1.627, "head_length": 0.215,
        "skin_tone": (0.536, 0.284, 0.194),
        "eye_colour": (0.125, 0.167, 0.154),
        "hair_colour": (0.337, 0.316, 0.28),
        "hair_style": "bob", "beard": "none",
        "headwear": "headband",
        "hat_colour": (0.117, 0.046, 0.080),
        "face_width": 0.949, "cranium_width": 1.038,
        "skull_depth": 1.018, "jaw_width": 0.924,
        "chin_width": 0.87, "chin_projection": 0.7,
        "cheek_fullness": 0.89, "brow_strength": 0.76,
        "nose_size": 0.99, "nose_width": 0.954,
        "bridge_width": 0.965, "tip_height": -0.85,
        "mouth_width": 47.0, "lip_fullness": 0.85,
        "mouth_curve": 0.32, "pupil_distance": 61.1,
        "eye_depth": 88.7, "freckles": 0.19,
        "asymmetry": 0.63
    },
    {
        "name": "05_Felix",
        "sex": "male", "age": 16, "seed": 1567,
        "height": 1.704, "head_length": 0.220,
        "skin_tone": (0.493, 0.249, 0.161),
        "eye_colour": (0.165, 0.084, 0.034),
        "hair_colour": (0.075, 0.032, 0.012),
        "hair_style": "messy", "beard": "none",
        "headwear": "beanie",
        "hat_colour": (0.024, 0.091, 0.124),
        "face_width": 0.998, "cranium_width": 1.024,
        "skull_depth": 0.986, "jaw_width": 0.945,
        "chin_width": 0.965, "chin_projection": -0.8,
        "cheek_fullness": 1.17, "brow_strength": 0.80,
        "nose_size": 0.952, "nose_width": 0.945,
        "bridge_width": 0.96, "tip_height": 0.5,
        "mouth_width": 49.0, "lip_fullness": 1.065,
        "mouth_curve": 0.52, "pupil_distance": 63.0,
        "eye_depth": 90.1, "freckles": 0.31,
        "asymmetry": 0.34
    },
    {
        "name": "06_Mia",
        "sex": "female", "age": 9, "seed": 1693,
        "height": 1.335, "head_length": 0.203,
        "skin_tone": (0.612, 0.336, 0.221),
        "eye_colour": (0.122, 0.192, 0.225),
        "hair_colour": (0.241, 0.126, 0.047),
        "hair_style": "plaits", "beard": "none",
        "headwear": "beanie", "pompom": True,
        "hat_colour": (0.340, 0.066, 0.072),
        "pom_colour": (0.603, 0.356, 0.274),
        "face_width": 1.012, "cranium_width": 1.047,
        "skull_depth": 0.978, "jaw_width": 0.827,
        "chin_width": 0.86, "chin_projection": -1.2,
        "cheek_fullness": 1.48, "brow_strength": 0.49,
        "nose_size": 0.785, "nose_width": 0.841,
        "bridge_width": 0.86, "tip_height": 1.4,
        "mouth_width": 44.5, "lip_fullness": 1.12,
        "mouth_curve": 0.93, "pupil_distance": 61.5,
        "eye_depth": 89.4, "freckles": 0.47,
        "asymmetry": 0.22
    },
    {
        "name": "07_Niklas",
        "sex": "male", "age": 30, "seed": 1777,
        "height": 1.823, "head_length": 0.228,
        "skin_tone": (0.275, 0.122, 0.071),
        "eye_colour": (0.082, 0.035, 0.013),
        "hair_colour": (0.017, 0.008, 0.004),
        "hair_style": "cropped", "beard": "none",
        "headwear": "helmet",
        "helmet_colour": (0.032, 0.069, 0.101),
        "goggle_colour": (0.013, 0.017, 0.024),
        "strap_colour": (0.062, 0.072, 0.081),
        "lens_colour": (0.175, 0.078, 0.026),
        "goggles_up": True,
        "neckwear_colour": (0.023, 0.030, 0.036),
        "face_width": 1.039, "cranium_width": 0.995,
        "skull_depth": 1.01, "jaw_width": 1.023,
        "chin_width": 1.05, "chin_projection": 1.0,
        "cheek_fullness": 1.08, "brow_strength": 1.12,
        "nose_size": 0.992, "nose_width": 1.13,
        "bridge_width": 1.045, "tip_height": 0.35,
        "mouth_width": 54.5, "lip_fullness": 1.16,
        "mouth_curve": 0.21, "pupil_distance": 64.1,
        "eye_depth": 89.9, "asymmetry": 0.43
    }
]


def triangle_report(objects):
    counts = {
        "skin": 0, "eyes": 0, "hair": 0, "headwear": 0,
        "neckwear": 0
    }
    for obj in objects:
        if obj is None or obj["lod"] != "low":
            continue
        name = obj.name
        tris = int(obj["triangles"])
        if name.startswith("head_"):
            counts["skin"] += tris
        elif name.startswith("eye_"):
            counts["eyes"] += tris
        elif name.startswith("hair_"):
            counts["hair"] += tris
        elif name.startswith("hat_"):
            counts["headwear"] += tris
        elif name.startswith("neckwear_"):
            counts["neckwear"] += tris
    return counts


def glasses_lod(H):
    """Glasses: two rims, the bridge, the arms back to the ears (glasses_shape 0 round, 1 square)"""
    M = Mesh(H, "hat_glasses_" + H.tag, "Shell")
    col = arr(H.F.get("glasses_colour", (0.020, 0.017, 0.015)))
    sq = float(H.F.get("glasses_shape", 0.))
    thick = float(H.F.get("glasses_thick", 1.25))
    wide = float(H.F.get("glasses_wide", 1.))
    front = float(H.F.get("glasses_front", 103.))
    n = 48 if H.high else 14
    sides = 8 if H.high else 4
    rx, rz = mix(20.5, 23.5, sq), mix(18.5, 15.5, sq)
    ex = 31.5 * wide

    def rim(side, t):
        c, s = cos(t), sin(t)
        e = mix(1., 0.62, sq)
        x = rx * (1. if c >= 0. else -1.) * abs(c)**e
        z = rz * (1. if s >= 0. else -1.) * abs(s)**e - 2.0
        px = ex + x
        return arr([side * px, front - 0.0052 * px * px, H.ez + z])

    for side in (-1., 1.):
        cord(M, [rim(side, TAU * i / n) for i in range(n)], thick, col,
             "Shell", 0.30, sides=sides, cyclic=True)
        a = rim(side, 0.35)
        ear = arr([side * 75.5 * float(H.F.get("glasses_head", 1.)), 8., H.ez + 9.])
        low = arr([side * 76.5 * float(H.F.get("glasses_head", 1.)), -4., H.ez - 4.])
        m = 12 if H.high else 5
        pts = [mix(a, ear, i / m) + arr([side * 5.5 * sin(PI * i / m), 0., 0.])
               for i in range(m + 1)] + [low]
        cord(M, pts, thick * 0.95, col, "Shell", 0.30, sides=sides)
    b0, b1 = rim(-1., 2.75), rim(1., 2.75)
    m = 8 if H.high else 3
    cord(M, [mix(b0, b1, i / m) + arr([0., 2.0 * sin(PI * i / m), 2.6 * sin(PI * i / m)])
             for i in range(m + 1)], thick, col, "Shell", 0.30, sides=sides)
    return M.finish()


def build_glasses(J, F):
    return paired(J, F, glasses_lod)


def build_demo():
    scene = bpy.context.scene
    all_objects = []

    for i, F in enumerate(DEMO):
        J = demo_joints(
            (i - 3) * 0.5, F["height"], F["head_length"]
        )
        print("Building", F["name"], flush=True)

        objects = build_head(J, F)
        hat = F.get("headwear", "")

        if hat == "beanie":
            objects.extend(build_beanie(J, F))
        elif hat == "headband":
            objects.extend(build_headband(J, F))
        elif hat == "helmet":
            objects.extend(build_ski_helmet(J, F))
            objects.extend(build_goggles(J, F))
            objects.extend(build_neckwarmer(J, F))
        elif hat == "earflap":
            objects.extend(build_earflap_hat(J, F))
        elif hat == "police":
            objects.extend(build_police_cap(J, F))

        parent = bpy.data.collections.new(F["name"])
        scene.collection.children.link(parent)

        high_collection = bpy.data.collections.new(F["name"] + "_HIGH")
        low_collection = bpy.data.collections.new(F["name"] + "_LOW")
        parent.children.link(high_collection)
        parent.children.link(low_collection)

        for obj in objects:
            if obj is None:
                continue

            low = obj["lod"] == "low"
            target = low_collection if low else high_collection

            for existing in list(obj.users_collection):
                existing.objects.unlink(obj)
            target.objects.link(obj)

            obj["age"] = F["age"]
            obj["sex"] = F["sex"]
            obj["seed"] = F["seed"]
            obj["head_joint"] = list(J["Head"])
            obj["neck_joint"] = list(J["neck"])
            obj["crown_joint"] = list(J["crown"])
            obj.hide_render = low
            all_objects.append(obj)

        low_collection.hide_render = True
        low_collection.hide_viewport = True

        report = triangle_report(objects)
        print("LOD report", F["name"], report, flush=True)

        if not 5000 <= report["skin"] <= 6500:
            print("  CHECK: head triangle target", report["skin"], flush=True)
        if report["eyes"] > 600:
            print("  CHECK: eye triangle target", report["eyes"], flush=True)
        if report["hair"] > 5000:
            print("  CHECK: hair triangle target", report["hair"], flush=True)
        if hat == "beanie" and report["headwear"] > 1500:
            print("  CHECK: beanie triangle target",
                  report["headwear"], flush=True)
        if hat == "helmet" and report["headwear"] > 4000:
            print("  CHECK: helmet/goggles triangle target",
                  report["headwear"], flush=True)

    bpy.context.view_layer.update()

    for obj in all_objects:
        obj.select_set(False)

    scene["asset_description"] = "Winter portrait lineup, revision 2"
    scene["generator_seed"] = 41721
    scene["axis_convention"] = "Metres, Z up, face -Y, anatomical left +X"
    scene["lod_note"] = "High visible; low hidden in separate collections"
    return all_objects


if __name__ == "__main__":
    bpy.ops.wm.read_factory_settings(use_empty=True)
    np.random.seed(41721)
    build_demo()
    bpy.ops.wm.save_as_mainfile(filepath=sys.argv[1])

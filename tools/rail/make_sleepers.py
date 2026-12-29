# sleepers.py <out dir>: the two railways' sleepers with their fastenings, built round the rails' middles at x = +-0.5; the
# top of the plate they stand on is z = 0 (the rail's foot); x across the track. Saved as .blend for bake.py
import bpy, sys, math, random
from mathutils import Matrix, Vector
D = sys.argv[1]
def fresh(): bpy.ops.wm.read_factory_settings(use_empty=True)
def mat(name, base, dark, rough, metal=0, scale=(1, 1, 1), kind='noise', bump=.3, rust=None):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; N = nt.nodes; L = nt.links
    b = next(n for n in N if n.type == 'BSDF_PRINCIPLED')
    tc = N.new('ShaderNodeTexCoord'); mp = N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = scale; L.new(tc.outputs['Object'], mp.inputs['Vector'])
    n1 = N.new('ShaderNodeTexNoise'); n1.inputs['Scale'].default_value = 14; n1.inputs['Detail'].default_value = 9; n1.inputs['Roughness'].default_value = .68; L.new(mp.outputs[0], n1.inputs['Vector'])
    n2 = N.new('ShaderNodeTexNoise'); n2.inputs['Scale'].default_value = 3.1; n2.inputs['Detail'].default_value = 4; L.new(tc.outputs['Object'], n2.inputs['Vector'])
    r = N.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].position = .36; r.color_ramp.elements[1].position = .66
    r.color_ramp.elements[0].color = (*dark, 1); r.color_ramp.elements[1].color = (*base, 1); L.new(n1.outputs['Fac'], r.inputs['Fac'])
    mx = N.new('ShaderNodeMix'); mx.data_type = 'RGBA'; L.new(r.outputs[0], mx.inputs['A'])
    mx.inputs['B'].default_value = (*(rust or [c * .55 for c in base]), 1)
    r2 = N.new('ShaderNodeValToRGB'); r2.color_ramp.elements[0].position = .46; r2.color_ramp.elements[1].position = .68; r2.color_ramp.elements[1].color = (.8, .8, .8, 1); L.new(n2.outputs['Fac'], r2.inputs['Fac'])
    L.new(r2.outputs[0], mx.inputs['Factor']); L.new(mx.outputs['Result'], b.inputs['Base Color'])
    b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal
    bp = N.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = bump; bp.inputs['Distance'].default_value = .006; L.new(n1.outputs['Fac'], bp.inputs['Height']); L.new(bp.outputs[0], b.inputs['Normal'])
    return m
def add(name, verts, faces, m, bev=0, seg=1):
    me = bpy.data.meshes.new(name); me.from_pydata(verts, [], faces); me.materials.append(m); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    if bev:
        b = o.modifiers.new('b', 'BEVEL'); b.width = bev; b.segments = seg; b.limit_method = 'ANGLE'; b.angle_limit = .6
    return o
def box(name, x0, x1, y0, y1, z0, z1, m, bev=0, seg=1):
    v = [(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)]
    return add(name, v, [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)], m, bev, seg)
def cyl(name, x, y, z0, z1, r, n, m, bev=0, turn=0):
    v = [(x + r * math.cos(turn + 2 * math.pi * k / n), y + r * math.sin(turn + 2 * math.pi * k / n), z) for z in (z0, z1) for k in range(n)]
    f = [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(k, (k + 1) % n, n + (k + 1) % n, n + k) for k in range(n)]
    return add(name, v, f, m, bev)
def fastening(side, iron, steel, dark):
    x = .5 * side
    # the ribbed plate under the rail
    box('plate', x - .17, x + .17, -.075, .075, -.016, 0, iron, .003)
    for s in (-1, 1):
        rx = x + s * .072
        box('rib', rx - .009 + s * .005, rx + .009 + s * .005, -.055, .055, 0, .026, iron, .003)
        # the tension clip: a round bar bent into a W, pressed down by the bolt's nut
        cx = x + s * .098
        cu = bpy.data.curves.new('clip', 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = .0072; cu.bevel_resolution = 1; cu.resolution_u = 5
        P = [(-.030, -.012, .018), (-.044, -.040, .017), (-.014, -.056, .022), (.014, -.044, .026), (.012, -.018, .030), (.030, 0, .032), (.012, .018, .030), (.014, .044, .026), (-.014, .056, .022), (-.044, .040, .017), (-.030, .012, .018)]
        sp = cu.splines.new('BEZIER'); sp.bezier_points.add(len(P) - 1)
        for b, p in zip(sp.bezier_points, P): b.co = (cx + s * p[0], p[1], p[2]); b.handle_left_type = b.handle_right_type = 'AUTO'
        cu.materials.append(dark); o = bpy.data.objects.new('clip', cu); bpy.context.scene.collection.objects.link(o)
        cyl('washer', cx, 0, .034, .038, .019, 14, steel); cyl('nut', cx, 0, .038, .056, .0165, 6, steel, .0015, .3 * side); cyl('bolt', cx, 0, .056, .072, .0098, 10, steel, .0015)
        for t in (-1, 1): cyl('screw', x + s * .148, t * .047, 0, .013, .0125, 4 if iron.name == 'iron_w' else 6, steel, .002, .5)
def snow_lump(m, x0, x1, y0, y1, h, seed):
    random.seed(seed); nx, ny = 14, 7; V = []; F = []
    for j in range(ny + 1):
        for i in range(nx + 1):
            u, v = i / nx, j / ny
            e = min(1, min(u, 1 - u) * 5) * min(1, min(v, 1 - v) * 3.2); e = e * e * (3 - 2 * e)
            V.append((x0 + (x1 - x0) * u + (random.random() - .5) * .02, y0 + (y1 - y0) * v + (random.random() - .5) * .02, -.0165 + h * e * (.75 + .5 * random.random())))
    for j in range(ny):
        for i in range(nx): a = j * (nx + 1) + i; F.append((a, a + 1, a + nx + 2, a + nx + 1))
    o = add('snow', V, F, m); 
    for p in o.data.polygons: p.use_smooth = True
    sb = o.modifiers.new('s', 'SUBSURF'); sb.levels = sb.render_levels = 1
snowc = ((.80, .84, .90), (.68, .74, .83))
def wood(k):
    fresh(); random.seed(k)
    m = mat('oak', (.150, .118, .090), (.040, .030, .024), .86, 0, (.9, 16, 16), bump=.9, rust=(.20, .175, .15)); iron = mat('iron_w', (.155, .072, .040), (.075, .036, .024), .78, .35, rust=(.10, .055, .036)); st = mat('steel', (.20, .13, .095), (.09, .055, .04), .6, .6); dk = mat('clip', (.085, .075, .070), (.045, .04, .038), .5, .6)
    # the beam: hewn edges, checked ends, a cracked, slightly hollow top
    n = 40; V = []; F = []; prof = [(-.125, -.17), (-.128, -.05), (-.112, -.0195), (-.05, -.0165), (.01, -.0180), (.06, -.0162), (.113, -.020), (.128, -.05), (.125, -.17)]
    for i in range(n + 1):
        x = -1.0 + 2.0 * i / n
        for (y, z) in prof: V.append((x + (random.random() - .5) * .012, y + (random.random() - .5) * .005, z + (random.random() - .5) * (.0035 if abs(abs(x) - .5) > .19 else 0)))
    q = len(prof)
    for i in range(n):
        for j in range(q - 1): a = i * q + j; F.append((a, a + 1, a + q + 1, a + q))
    F.append(tuple(range(q))); F.append(tuple(range(n * q, n * q + q))[::-1])
    b = add('beam', V, F, m)
    for y, x0, x1 in ((.03, -.98, -.72), (-.045, -.28, .18), (.055, .0, .34), (-.02, .73, .97)):   # drying cracks
        box('crack', x0, x1, y - .0025, y + .0025, -.03, -.0150, dk)
    box('band', -.985, -.955, -.129, .129, -.12, -.0155, iron, .001); box('band', .955, .985, -.129, .129, -.12, -.0155, iron, .001)
    for s in (-1, 1): fastening(s, iron, st, dk)
    if k == 1:
        sn = mat('snow', *snowc, .85, bump=.15); snow_lump(sn, -.99, -.73, -.11, .12, .035, 4); snow_lump(sn, -.22, .30, -.12, .10, .040, 5)
def concrete(k):
    fresh()
    m = mat('concrete', (.40, .385, .36), (.27, .262, .25), .88, 0, bump=.35, rust=(.25, .225, .20)); iron = mat('iron_c', (.125, .068, .044), (.07, .04, .03), .75, .35); st = mat('steel', (.20, .14, .10), (.09, .06, .045), .58, .6); dk = mat('clip', (.08, .072, .07), (.045, .04, .038), .5, .6); pad = mat('guide', (.035, .036, .038), (.02, .02, .02), .7)
    # a prestressed sleeper: raised seats under the rails, waisted and lower in the middle, sloping flanks
    X = [(-1.2, .110, .080, -.045), (-1.17, .148, .092, -.026), (-.80, .150, .092, -.0165), (-.29, .150, .088, -.0165), (-.17, .125, .070, -.048), (0, .118, .066, -.052)]
    X = X + [(-x, a, b, z) for x, a, b, z in X[-2::-1]]; V = []; F = []
    for x, wb, wt, z in X: V += [(x, -wb, -.20), (x, -wt - .008, z - .012), (x, -wt + .006, z), (x, wt - .006, z), (x, wt + .008, z - .012), (x, wb, -.20)]
    for i in range(len(X) - 1):
        for j in range(5): a = i * 6 + j; F.append((a, a + 1, a + 7, a + 6))
    F.append((0, 1, 2, 3, 4, 5)); e = (len(X) - 1) * 6; F.append(tuple(range(e, e + 6))[::-1])
    add('body', V, F, m, .004)
    for s in (-1, 1):
        fastening(s, iron, st, dk)
        for t in (-1, 1): box('guide', .5 * s + t * .165 - .012, .5 * s + t * .165 + .012, -.07, .07, -.018, .008, pad, .003)
    if k == 1:
        sn = mat('snow', *snowc, .85, bump=.15); snow_lump(sn, -.30, .24, -.085, .09, .055, 7); snow_lump(sn, .78, 1.18, -.09, .09, .036, 8)
for nm, f in (('wood', wood), ('concrete', concrete)):
    for k in (0, 1):
        f(k); bpy.ops.wm.save_as_mainfile(filepath=f'{D}/sl_{nm}{k}.blend'); print(nm, k)

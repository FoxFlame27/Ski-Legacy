# make_coupler.py out.glb : what joins two units of the mountain train nose to nose: two automatic coupler heads pressed
# together on their shafts, the clamp ring with its bolts, the two air hoses and the jumper cable hanging between them.
# Middle at the origin, x across, y up, z along the train (glTF axes); 0.66 m from nose to nose.
import bpy, sys, math
from mathutils import Vector
bpy.ops.wm.read_factory_settings(use_empty=True)
def mat(name, col, metal, rough):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*col, 1); b.inputs['Metallic'].default_value = metal; b.inputs['Roughness'].default_value = rough
    return m
STEEL = mat('steel_dark', (0.050, 0.052, 0.056), 0.75, 0.46); BARE = mat('steel_bare', (0.32, 0.32, 0.33), 0.9, 0.36)
RUB = mat('rubber', (0.022, 0.022, 0.024), 0.0, 0.82); RED = mat('tap_red', (0.55, 0.03, 0.03), 0.0, 0.45); YEL = mat('tap_yellow', (0.75, 0.48, 0.03), 0.0, 0.45)
def done(o, m, bev=0.006, seg=2):
    o.data.materials.clear(); o.data.materials.append(m)
    if bev:
        b = o.modifiers.new('b', 'BEVEL'); b.width = bev; b.segments = seg; b.limit_method = 'ANGLE'; b.angle_limit = math.radians(35)
    for p in o.data.polygons: p.use_smooth = True
    w = o.modifiers.new('w', 'WEIGHTED_NORMAL'); w.keep_sharp = True
    return o
# Blender: x across, y = -z (glTF), z up
def box(c, s, m, bev=0.006):
    bpy.ops.mesh.primitive_cube_add(size=1, location=c); o = bpy.context.object; o.scale = s
    bpy.ops.object.transform_apply(location=False, scale=True); return done(o, m, bev)
def cyl(c, r, l, m, axis='Y', n=28, bev=0.004, r2=None):
    bpy.ops.mesh.primitive_cone_add(vertices=n, radius1=r, radius2=r if r2 is None else r2, depth=l, location=c)
    o = bpy.context.object
    o.rotation_euler = {'Y': (math.pi / 2, 0, 0), 'X': (0, math.pi / 2, 0), 'Z': (0, 0, 0)}[axis]
    bpy.ops.object.transform_apply(location=False, rotation=True); return done(o, m, bev)
def hose(pts, r, m):
    cu = bpy.data.curves.new('h', 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = r; cu.bevel_resolution = 4; cu.resolution_u = 10
    sp = cu.splines.new('BEZIER'); sp.bezier_points.add(len(pts) - 1)
    for b, p in zip(sp.bezier_points, pts): b.co = p; b.handle_left_type = b.handle_right_type = 'AUTO'
    o = bpy.data.objects.new('h', cu); bpy.context.collection.objects.link(o); cu.materials.append(m)
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.object.convert(target='MESH')
    for p in bpy.context.object.data.polygons: p.use_smooth = True
for s in (1, -1):
    cyl((0, s * 0.26, 0), 0.066, 0.16, STEEL)                               # the shaft
    cyl((0, s * 0.185, 0), 0.088, 0.045, BARE)                              # the clamp ring round it
    for a in range(6): cyl((0.105 * math.cos(a * math.pi / 3), s * 0.150, 0.105 * math.sin(a * math.pi / 3)), 0.012, 0.022, BARE, n=6, bev=0.002)
    cyl((0, s * 0.128, 0), 0.128, 0.030, STEEL)                             # the flange
    box((0, s * 0.066, 0), (0.300, 0.100, 0.235), STEEL, 0.016)             # the head
    box((0, s * 0.012, 0), (0.340, 0.022, 0.275), BARE, 0.008)              # its face
    box((0, s * 0.075, 0.150), (0.190, 0.090, 0.060), STEEL, 0.010)         # the electric coupler's cover on top
    box((0, s * 0.075, 0.184), (0.150, 0.060, 0.012), STEEL, 0.004)
    cyl((s * 0.168, s * 0.075, 0.02), 0.030, 0.045, BARE, 'X')              # the uncoupling lever's boss
    box((s * 0.200, s * 0.075, -0.045), (0.016, 0.026, 0.150), RED, 0.005)
    for x, c in ((0.135, RED), (-0.135, YEL)):                              # the taps the hoses hang on
        cyl((x * s, s * 0.285, -0.075), 0.022, 0.060, BARE); cyl((x * s, s * 0.262, -0.045), 0.010, 0.035, c, 'Z', 12, 0.002)
        cyl((x * s, s * 0.245, -0.078), 0.027, 0.030, STEEL)
for x, d in ((0.135, 0.150), (-0.135, 0.120)):
    hose([(x, 0.250, -0.078), (x * 1.06, 0.150, -0.078 - d * 0.75), (x * 1.10, 0, -0.078 - d), (x * 1.06, -0.150, -0.078 - d * 0.75), (x, -0.250, -0.078)], 0.0165, RUB)
    cyl((x * 1.10, 0, -0.078 - d), 0.024, 0.070, BARE)
hose([(0.055, 0.560, 0.130), (0.072, 0.300, 0.245), (0.080, 0, 0.292), (0.072, -0.300, 0.245), (0.055, -0.560, 0.130)], 0.013, RUB)
bpy.ops.object.select_all(action='SELECT')
bpy.context.view_layer.objects.active = [o for o in bpy.data.objects if o.type == 'MESH'][0]
bpy.ops.object.convert(target='MESH'); bpy.ops.object.join(); bpy.context.object.name = 'coupler'
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
print('triangles', sum(len(p.vertices) - 2 for p in bpy.context.object.data.polygons), [round(v, 3) for v in bpy.context.object.dimensions])
bpy.ops.export_scene.gltf(filepath=sys.argv[-1], export_format='GLB', export_yup=True)

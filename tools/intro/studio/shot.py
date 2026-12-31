# shot.py <0 the loose snow | 1 the name lying open> <width> <samples> <out prefix> [grid scale]: the light on the snow, path
# traced (Blender's python module bpy, Cycles): <out>_sun.npy the sun's, <out>_sky.npy the sky's, <out>_pos.npy where each
# pixel lies. ONLY=sun / sky: that one; NOPOS=1: without the places; CROP=x0:y0:x1:y1: a part of the picture; THREADS=n
import os, pickle, resource, sys, time
import bpy, mathutils
from geo import *
from exr import load
state, W, spp, out = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]; gs = float(sys.argv[5]) if len(sys.argv) > 5 else max(1., 2400 / W * .8)
SUN_SIZE, FSTOP, SSS, ALB = 1.4, 1.25, .0060, .93
t0 = time.time(); H = int(round(W * V / U)); bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene; vl = bpy.context.view_layer
def mesh(name, v, f):
    m = bpy.data.meshes.new(name); n, k = len(f), f.shape[1]; m.vertices.add(len(v)); m.vertices.foreach_set('co', v.ravel()); m.loops.add(n * k); m.loops.foreach_set('vertex_index', f.ravel().astype(np.int32)); m.polygons.add(n)
    m.polygons.foreach_set('loop_start', np.arange(0, n * k, k, dtype=np.int32)); m.polygons.foreach_set('use_smooth', np.ones(n, bool)); m.update(); o = bpy.data.objects.new(name, m); sc.collection.objects.link(o); return o
pk = 'snow.pkl'
if os.path.exists(pk) and os.path.getmtime(pk) > os.path.getmtime(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'geo.py')): s = pickle.load(open(pk, 'rb'))
else: s = Snow(); pickle.dump(s, open(pk, 'wb'))
v, f = sheet(s.after if state else s.before, gs); g = mesh('ground', v, f); obs = [g]
if state: obs.append(mesh('crumbs', *crumbs(s)))
print('geometry %.0f s, %d points' % (time.time() - t0, len(v)), flush=True); del v, f, s
m = bpy.data.materials.new('snow'); m.use_nodes = True; p = [n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'][0]
for k, x in (('Base Color', (ALB, ALB, ALB, 1)), ('Roughness', .75), ('IOR', 1.31), ('Specular IOR Level', .25), ('Subsurface Weight', 1.), ('Subsurface Radius', (1, 1, 1)), ('Subsurface Scale', SSS), ('Subsurface Anisotropy', .0)): p.inputs[k].default_value = x
for o in obs: o.data.materials.append(m)
# light: the sun low from behind on the left, the clear sky; each in its own picture
l = bpy.data.lights.new('sun', 'SUN'); l.energy = math.pi; l.angle = math.radians(SUN_SIZE); lo = bpy.data.objects.new('sun', l); sc.collection.objects.link(lo);
d = TO_SUN
lo.rotation_euler = mathutils.Vector(d).to_track_quat('Z', 'Y').to_euler()
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; nt = w.node_tree; bg = nt.nodes['Background']
tc, sx, r = nt.nodes.new('ShaderNodeTexCoord'), nt.nodes.new('ShaderNodeVectorMath'), nt.nodes.new('ShaderNodeMapRange'); sx.operation = 'DOT_PRODUCT'; sx.inputs[1].default_value = (d[0] * .8, d[1] * .8, .15)   # (brighter towards the sun)
nt.links.new(tc.outputs['Generated'], sx.inputs[0]); nt.links.new(sx.outputs['Value'], r.inputs[0]); r.inputs[1].default_value = -.8; r.inputs[2].default_value = .9; r.inputs[3].default_value = .55; r.inputs[4].default_value = 1.75; r_out = r.outputs[0]; bg.inputs[0].default_value = (1, 1, 1, 1)
c = bpy.data.cameras.new('c'); co = bpy.data.objects.new('c', c); sc.collection.objects.link(co); sc.camera = co; c.sensor_fit = 'VERTICAL'; c.sensor_height = 24 * 2 * V; c.sensor_width = 24 * 2 * U; c.lens = 24 * F; co.location = CAM.tolist(); co.rotation_euler = (TILT, 0, 0); c.clip_start = .01
r = sc.render; r.engine = 'CYCLES'; r.resolution_x, r.resolution_y, r.resolution_percentage = W, H, 100; r.threads_mode = 'FIXED'; r.threads = int(os.environ.get('THREADS', 4))
cy = sc.cycles; cy.samples = spp; cy.use_adaptive_sampling = False; cy.max_bounces = 10; cy.diffuse_bounces = 8; cy.glossy_bounces = 1; cy.use_denoising = False; cy.sample_clamp_indirect = 8; cy.caustics_reflective = cy.caustics_refractive = False; cy.filter_width = 1.3
r.use_persistent_data = True; r.image_settings.media_type = 'MULTI_LAYER_IMAGE'; r.image_settings.file_format = 'OPEN_EXR_MULTILAYER'; r.image_settings.color_depth = '16'; r.image_settings.exr_codec = 'NONE'
CROP = os.environ.get('CROP')   # x0,y0,x1,y1 of the picture: only that part
if CROP: x0, y0, x1, y1 = map(float, CROP.split(':')); r.use_border = r.use_crop_to_border = True; r.border_min_x, r.border_min_y, r.border_max_x, r.border_max_y = x0, y0, x1, y1
# where every point of the picture lies (no lens blur, one ray)
if state and not os.environ.get('NOPOS'):
    vl.use_pass_position = True; cy.samples = 1; r.filepath = out + '_pos.exr'; r.image_settings.color_depth = '32'; bpy.ops.render.render(write_still=True); q = load(r.filepath); np.save(out + '_pos.npy', np.stack([q['Position.' + k] for k in 'XYZ'])); os.remove(r.filepath); del q; vl.use_pass_position = False; r.image_settings.color_depth = '16'
c.dof.use_dof = True; c.dof.focus_distance = DIST; c.dof.aperture_fstop = FSTOP
cy.use_denoising = True; cy.denoiser = 'OPENIMAGEDENOISE'; cy.denoising_input_passes = 'RGB_ALBEDO_NORMAL'
for n in ('sun', 'sky'):
    if n not in os.environ.get('ONLY', 'sun sky').split(): continue
    lo.hide_render = n == 'sky'; bg.inputs[1].default_value = 0
    if n == 'sky': nt.links.new(r_out, bg.inputs[1])
    cy.samples = spp; p = out + '_' + n; r.filepath = p + '.exr'; bpy.ops.render.render(write_still=True); np.save(p + '.npy', load(p + '.exr')['Combined.G'].astype(np.float16)); os.remove(p + '.exr')
    print(n, '%.0f s, at most %d MB' % (time.time() - t0, resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024), flush=True)

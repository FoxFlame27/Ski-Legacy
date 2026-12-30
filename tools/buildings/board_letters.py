# board_letters.py: raised, painted wooden letters for a house's blank name board, as a mesh (board_letters.mjs puts it into
# the house's glb). usage: python board_letters.py "TEXT" <width m> <cap height m> <depth m> <out.json>      (python with bpy)
import bpy, sys, json, numpy as np
text, width, cap, depth, out = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4]), sys.argv[5]
FONT = '/usr/share/fonts/truetype/crosextra/Caladea-Bold.ttf'
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
c = bpy.data.curves.new('t', 'FONT'); c.body = text; c.font = bpy.data.fonts.load(FONT); c.size = 1; c.space_character = 1.09; c.space_word = 1.15
c.align_x = 'CENTER'; c.align_y = 'BOTTOM_BASELINE'; c.resolution_u = 2
o = bpy.data.objects.new('t', c); bpy.context.scene.collection.objects.link(o)
def mesh():
    dg = bpy.context.evaluated_depsgraph_get(); dg.update(); m = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); m.calc_loop_triangles(); return m
def box(m): v = np.array([tuple(q.co) for q in m.vertices]); return v.min(0), v.max(0)
a, b = box(mesh()); k = cap / (b[1] - a[1]); c.size = k
c.bevel_mode = 'ROUND'; c.bevel_depth = 0.006; c.bevel_resolution = 0; c.extrude = depth / 2 - 0.006; c.offset = -0.004
a, b = box(mesh())
if b[0] - a[0] > width: c.space_character *= .96; c.size *= width / (b[0] - a[0])
m = mesh(); a, b = box(m); mid = (a + b) / 2
P, N, I, seen = [], [], [], {}
nor = m.corner_normals
for t in m.loop_triangles:
    for q, l in zip(t.vertices, t.loops):
        n = t.normal if not t.use_smooth else nor[l].vector
        key = (q, round(n[0], 2), round(n[1], 2), round(n[2], 2))
        if key not in seen: seen[key] = len(P) // 3; v = m.vertices[q].co; P += [v[0] - mid[0], v[1] - mid[1], v[2] - a[2]]; N += list(n)   # (x right, y up, z out of the board)
        I.append(seen[key])
json.dump({'P': [round(float(v), 5) for v in P], 'N': [round(float(v), 4) for v in N], 'I': I}, open(out, 'w'))
print(text, 'size', (b - a).round(3), 'vertices', len(P) // 3, 'triangles', len(I) // 3)

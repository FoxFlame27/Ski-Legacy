# the game's five rocks from the scanned ones: unit scale kept, long side along x, base at 0
import bpy,sys,math,random
from mathutils import Vector,Matrix,Euler
D,O=sys.argv[1],sys.argv[2]; which=sys.argv[3:]
def fresh(): bpy.ops.wm.read_factory_settings(use_empty=True)
def load(n):
    b=set(bpy.data.objects); bpy.ops.import_scene.gltf(filepath=f'{D}/{n}.glb'); o=[q for q in bpy.data.objects if q not in b and q.type=='MESH'][0]
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active=o; bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM'); bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
    c=sum((Vector(b) for b in o.bound_box),Vector())/8; o.data.transform(Matrix.Translation(-c)); return o
def dup(o): q=o.copy(); q.data=o.data.copy(); bpy.context.collection.objects.link(q); return q
def put(o,loc,rot,s): o.matrix_world=Matrix.LocRotScale(Vector(loc),Euler([math.radians(a) for a in rot]),Vector(s) if hasattr(s,'__len__') else Vector((s,s,s)))
def save(n,tris):
    ms=[o for o in bpy.data.objects if o.type=='MESH']; bpy.ops.object.select_all(action='DESELECT')
    for o in ms: o.select_set(True)
    bpy.context.view_layer.objects.active=ms[0]
    if len(ms)>1: bpy.ops.object.join()
    o=bpy.context.object; bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
    t=sum(len(p.vertices)-2 for p in o.data.polygons)
    if t>tris: m=o.modifiers.new('d','DECIMATE'); m.ratio=tris/t; bpy.ops.object.modifier_apply(modifier='d')
    b=[Vector(c) for c in o.bound_box]; lo=[min(p[k] for p in b) for k in range(3)]; hi=[max(p[k] for p in b) for k in range(3)]
    if hi[1]-lo[1]>hi[0]-lo[0]: o.data.transform(Matrix.Rotation(math.pi/2,4,'Z')); o.data.update(); b=[(min(v.co[k] for v in o.data.vertices),max(v.co[k] for v in o.data.vertices)) for k in range(3)]; lo=[q[0] for q in b]; hi=[q[1] for q in b]
    o.data.transform(Matrix.Translation((-(lo[0]+hi[0])/2,-(lo[1]+hi[1])/2,-lo[2]))); w=hi[0]-lo[0]
    for q in [q for q in bpy.data.objects if q is not o]: bpy.data.objects.remove(q)
    print('ROCK',n,'h %.3f d %.3f'%((hi[2]-lo[2])/w,(hi[1]-lo[1])/w),'tris',sum(len(p.vertices)-2 for p in o.data.polygons))
    bpy.ops.export_scene.gltf(filepath=f'{O}/{n}.glb',export_format='GLB',export_image_format='WEBP',export_image_quality=86,export_animations=False)
for n in which:
    fresh(); random.seed(5)
    if n=='granite_boulder': load('namaqualand_boulder_04')
    if n=='limestone_block': load('namaqualand_boulder_03')
    if n=='gneiss_slab': load('namaqualand_boulder_02')
    if n=='crag_spire':
        a=load('namaqualand_boulder_03'); b=load('namaqualand_boulder_04'); c=dup(a); d=dup(b); e=dup(a)
        put(a,(0,0,1.75),(82,8,20),(1.05,1.2,1.0)); put(c,(.95,.25,1.05),(76,-14,75),(.62,.85,.62)); put(b,(-.95,-.2,.75),(18,24,40),(.72,.72,.95)); put(d,(.35,-.85,.45),(-14,10,150),(.62,.62,.6)); put(e,(-.55,.7,1.15),(96,6,-35),(.6,.8,.62))
    if n=='scree_pile':
        o=load('rock_moss_set_02'); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.remove_doubles(threshold=.0005); bpy.ops.mesh.separate(type='LOOSE'); bpy.ops.object.mode_set(mode='OBJECT')
        ps=[q for q in bpy.data.objects if q.type=='MESH']; ps=[q for q in ps if len(q.data.polygons)>120 or bpy.data.objects.remove(q)]
        for q in ps: c=sum((Vector(b) for b in q.bound_box),Vector())/8; q.data.transform(Matrix.Translation(-c)); m=q.modifiers.new('d','DECIMATE'); m.ratio=.42
        bpy.ops.object.select_all(action='SELECT'); bpy.context.view_layer.objects.active=ps[0]; bpy.ops.object.convert(target='MESH')
        print('pieces',len(ps)); R=random.Random(3); N=26
        for i in range(N):
            q=dup(ps[i%len(ps)]); r=1.55*math.sqrt(R.random()) if i>5 else .5*R.random(); a=R.uniform(0,6.283); size=max(q.dimensions); s=R.uniform(.45,1.0)*(1.15-.35*r)/max(.3,size)
            put(q,(r*math.cos(a),r*math.sin(a)*.95,max(.08,.72-.46*r)*R.uniform(.55,1)),(R.uniform(-50,50),R.uniform(-50,50),R.uniform(0,360)),s)
        for q in ps: bpy.data.objects.remove(q)
    save(n,{'granite_boulder':6500,'limestone_block':6500,'gneiss_slab':6500,'crag_spire':14000,'scree_pile':14000}[n])

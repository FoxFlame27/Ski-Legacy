# bake_room.py: bake.py for the inside of a room. COLS=a,b: these collections only; INBOX=x0,x1,y0,y1,z0,z1: faces of the
# hull that look away from it are left out; AODIST m; the glass_ / lamp_ / screen_ materials stay parts of their own
# bake.py in.blend out.glb [texsize] [prefix[,prefix]] : one mesh, one material with baked colour (with soft occlusion),
# roughness / metal and a normal map. With prefixes only the objects whose name begins so; "!A,!B" = all but these.
import bpy,sys,math,os,numpy as np
src,out=sys.argv[1:3]; N=int(sys.argv[3]) if len(sys.argv)>3 else 2048; sel=sys.argv[4].split(',') if len(sys.argv)>4 else []
bpy.ops.wm.open_mainfile(filepath=src); sc=bpy.context.scene
COLS=[c for c in os.environ.get('COLS','').split(',') if c]
if COLS:
    ok={o.name for c in COLS for o in bpy.data.collections[c].objects}
    for o in list(sc.objects):
        if o.name not in ok: bpy.data.objects.remove(o)
if os.environ.get('PRE'): exec(open(os.environ['PRE']).read())
inc=[s for s in sel if s[0]!='!']; exc=[s[1:] for s in sel if s[0]=='!']
keep=[]
for o in list(sc.objects):
    ok=o.type in('MESH','CURVE','SURFACE','FONT') and not o.hide_render and (not inc or any(o.name.startswith(p) for p in inc)) and not any(o.name.startswith(p) for p in exc)
    if ok: keep.append(o)
dg=bpy.context.evaluated_depsgraph_get(); parts=[]
for o in keep:
    me=bpy.data.meshes.new_from_object(o.evaluated_get(dg),preserve_all_data_layers=True,depsgraph=dg)
    if not me.polygons: continue
    # the materials' object / generated coordinates have to survive the join: kept as attributes
    n=len(me.vertices); co=np.empty(n*3,np.float32); me.vertices.foreach_get('co',co); p=co.reshape(-1,3)
    lo,hi=p.min(0),p.max(0); gen=(p-lo)/np.maximum(hi-lo,1e-6)
    a=me.attributes.new('bk_obj','FLOAT_VECTOR','POINT'); a.data.foreach_set('vector',co)
    a=me.attributes.new('bk_gen','FLOAT_VECTOR','POINT'); a.data.foreach_set('vector',gen.astype(np.float32).ravel())
    a=me.attributes.new('bk_rnd','FLOAT','POINT'); a.data.foreach_set('value',np.full(n,(hash(o.name)%997)/997,np.float32))
    q=bpy.data.objects.new('b_'+o.name,me); q.matrix_world=o.matrix_world.copy(); sc.collection.objects.link(q); parts.append(q)
for o in list(sc.objects):
    if o not in parts: bpy.data.objects.remove(o)
for m in bpy.data.materials:
    if not m.use_nodes: continue
    nt=m.node_tree
    for nd in list(nt.nodes):
        if nd.type=='TEX_COORD':
            for sk,at in(('Object','bk_obj'),('Generated','bk_gen')):
                if nd.outputs[sk].is_linked:
                    b=nt.nodes.new('ShaderNodeAttribute'); b.attribute_name=at
                    for l in list(nd.outputs[sk].links): nt.links.new(b.outputs['Vector'],l.to_socket)
        elif nd.type=='OBJECT_INFO' and nd.outputs['Random'].is_linked:
            b=nt.nodes.new('ShaderNodeAttribute'); b.attribute_name='bk_rnd'
            for l in list(nd.outputs['Random'].links): nt.links.new(b.outputs['Fac'],l.to_socket)
        elif nd.type.startswith('TEX_') and 'Vector' in nd.inputs and not nd.inputs['Vector'].is_linked and nd.type!='TEX_IMAGE':
            b=nt.nodes.new('ShaderNodeAttribute'); b.attribute_name='bk_gen'; nt.links.new(b.outputs['Vector'],nd.inputs['Vector'])
glassparts=[q for q in parts if 'GLASS' in q.name] if os.environ.get('GLASS') else []
parts=[q for q in parts if q not in glassparts]
bpy.ops.object.select_all(action='DESELECT')
for q in parts: q.select_set(True)
bpy.context.view_layer.objects.active=parts[0]; bpy.ops.object.join(); ob=bpy.context.object
bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
import os
if os.environ.get('ROTZ'):
    from mathutils import Matrix
    ob.data.transform(Matrix.Rotation(math.radians(float(os.environ['ROTZ'])),4,'Z'))
if os.environ.get('ORG'):
    from mathutils import Matrix,Vector
    ob.data.transform(Matrix.Translation(-Vector([float(v) for v in os.environ['ORG'].split(',')])))
import bmesh
if os.environ.get('INBOX'):
    b=[float(v) for v in os.environ['INBOX'].split(',')]; bm=bmesh.new(); bm.from_mesh(ob.data); n0=len(bm.faces); kill=[]
    for f in bm.faces:
        c=f.calc_center_median(); n=f.normal
        if any((c[i]<b[2*i]-.004 and n[i]<-.7) or (c[i]>b[2*i+1]+.004 and n[i]>.7) for i in range(3)): kill.append(f)
    bmesh.ops.delete(bm,geom=kill,context='FACES'); bm.to_mesh(ob.data); bm.free(); print('hull faces left out',len(kill),'of',n0,flush=True)
# the parts that keep a material of their own
SEP={}
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active=ob
names=[s_.material.name if s_.material else '' for s_ in ob.material_slots]
own=[i for i,n in enumerate(names) if n.split('_')[0] in ('glass','lamp','screen','poster')]
if own:
    from mathutils import Matrix
    for i in own:
        bm=bmesh.new(); bm.from_mesh(ob.data); bmesh.ops.delete(bm,geom=[f for f in bm.faces if f.material_index!=i],context='FACES')
        if bm.faces:
            m2=bpy.data.meshes.new(names[i]); bm.to_mesh(m2); o2=bpy.data.objects.new(names[i],m2); sc.collection.objects.link(o2); SEP[names[i]]=(o2,ob.material_slots[i].material)
        bm.free()
    bm=bmesh.new(); bm.from_mesh(ob.data); bmesh.ops.delete(bm,geom=[f for f in bm.faces if f.material_index in own],context='FACES'); bm.to_mesh(ob.data); bm.free()
    print('own parts',{k:len(v[0].data.polygons) for k,v in SEP.items()},flush=True)
me=ob.data
for u in list(me.uv_layers): me.uv_layers.remove(u)
me.uv_layers.new(name='UVMap')
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.quads_convert_to_tris(); 
bpy.ops.uv.smart_project(angle_limit=math.radians(60),island_margin=0.0,area_weight=0.3)
bpy.ops.uv.average_islands_scale(); bpy.ops.uv.pack_islands(margin=2.5/N,rotate=True)
bpy.ops.object.mode_set(mode='OBJECT')
if not ob.material_slots: ob.data.materials.append(bpy.data.materials.new('x'))
sc.render.engine='CYCLES'; sc.cycles.device='CPU'; sc.render.threads_mode='FIXED'; sc.render.threads=3; sc.render.bake.margin=6; sc.render.bake.use_clear=True
def img(name,cs): 
    i=bpy.data.images.new(name,N,N,float_buffer=False); i.colorspace_settings.name=cs; return i
I={'col':img('col','sRGB'),'rm':img('rm','Non-Color'),'nor':img('nor','Non-Color'),'ao':img('ao','Non-Color'),'met':img('met','Non-Color')}
mats=[s.material for s in ob.material_slots if s.material]; mats=list(dict.fromkeys(mats)); st={}
for m in mats:
    m.use_nodes=True; nt=m.node_tree; out_=next((n for n in nt.nodes if n.type=='OUTPUT_MATERIAL' and n.is_active_output),None) or nt.nodes.new('ShaderNodeOutputMaterial')
    pb=next((n for n in nt.nodes if n.type=='BSDF_PRINCIPLED'),None); t=nt.nodes.new('ShaderNodeTexImage'); em=nt.nodes.new('ShaderNodeEmission'); st[m]=(nt,out_,pb,t,em,out_.inputs['Surface'].links[0].from_socket if out_.inputs['Surface'].is_linked else None)
def target(k):
    for m,(nt,o,pb,t,em,s) in st.items(): t.image=I[k]; nt.nodes.active=t
def emit(sock):
    for m,(nt,o,pb,t,em,s) in st.items():
        for l in list(em.inputs['Color'].links): nt.links.remove(l)
        if pb is None: em.inputs['Color'].default_value=(.5,.5,.5,1)
        else:
            i=pb.inputs[sock]
            if i.is_linked: nt.links.new(i.links[0].from_socket,em.inputs['Color'])
            else:
                v=i.default_value; em.inputs['Color'].default_value=tuple(v) if hasattr(v,'__len__') else (v,v,v,1)
        nt.links.new(em.outputs[0],o.inputs['Surface'])
def bake(k,sock=None,typ='EMIT',spp=1):
    target(k); sc.cycles.samples=spp
    if sock: emit(sock)
    else:
        for m,(nt,o,pb,t,em,s) in st.items():
            if s: nt.links.new(s,o.inputs['Surface'])
    bpy.ops.object.bake(type=typ)
bake('col','Base Color',spp=1); print('col',flush=True); bake('rm','Roughness',spp=1); bake('met','Metallic'); print('rm',flush=True)
sc.world=sc.world or bpy.data.worlds.new('w'); 
bake('nor',None,'NORMAL',spp=1); print('nor',flush=True); 
for m,(nt,o,pb,t,em,s_) in st.items():
    a=nt.nodes.new('ShaderNodeAmbientOcclusion'); a.samples=16; a.inputs['Distance'].default_value=float(os.environ.get('AODIST','1.4'))
    for l in list(em.inputs['Color'].links): nt.links.remove(l)
    nt.links.new(a.outputs['AO'],em.inputs['Color']); nt.links.new(em.outputs[0],o.inputs['Surface'])
target('ao'); sc.cycles.samples=2; bpy.ops.object.bake(type='EMIT'); print('ao',flush=True)
def px(k): a=np.empty(N*N*4,np.float32); I[k].pixels.foreach_get(a); return a.reshape(N,N,4)
c,r,mt,ao=px('col'),px('rm'),px('met'),px('ao')[...,:1]
import scipy.ndimage as nd
ao=nd.gaussian_filter(ao[...,0],1.4)[...,None]
# (the pixels are display-encoded: a soft occlusion goes into the colour, the rest of it into the ORM's red)
c[...,:3]*=(0.45+0.55*np.clip(ao,0,1))**0.6; c[...,3]=1; I['col'].pixels.foreach_set(c.ravel())
o=np.ones((N,N,4),np.float32); o[...,0]=ao[...,0]; o[...,1]=np.clip(r[...,0],.08,1); o[...,2]=mt[...,0]; I['rm'].pixels.foreach_set(o.ravel())
f=bpy.data.materials.new('baked'); f.use_nodes=True; nt=f.node_tree; pb=nt.nodes['Principled BSDF']
def tex(k): t=nt.nodes.new('ShaderNodeTexImage'); t.image=I[k]; return t
nt.links.new(tex('col').outputs[0],pb.inputs['Base Color']); s=nt.nodes.new('ShaderNodeSeparateColor'); nt.links.new(tex('rm').outputs[0],s.inputs[0]); nt.links.new(s.outputs['Green'],pb.inputs['Roughness']); nt.links.new(s.outputs['Blue'],pb.inputs['Metallic'])
nm=nt.nodes.new('ShaderNodeNormalMap'); nt.links.new(tex('nor').outputs[0],nm.inputs['Color']); nt.links.new(nm.outputs[0],pb.inputs['Normal'])
me.materials.clear(); me.materials.append(f); me.polygons.foreach_set('material_index',np.zeros(len(me.polygons),np.int32))
for a in ('bk_obj','bk_gen','bk_rnd'): me.attributes.remove(me.attributes[a])
for i in I.values(): i.pack()
gl=None
if glassparts:
    bpy.ops.object.select_all(action='DESELECT')
    for q in glassparts: q.select_set(True)
    bpy.context.view_layer.objects.active=glassparts[0]; bpy.ops.object.join(); gl=bpy.context.object; bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
    from mathutils import Matrix,Vector
    if os.environ.get('ROTZ'): gl.data.transform(Matrix.Rotation(math.radians(float(os.environ['ROTZ'])),4,'Z'))
    if os.environ.get('ORG'): gl.data.transform(Matrix.Translation(-Vector([float(v) for v in os.environ['ORG'].split(',')])))
    gm=bpy.data.materials.new('glass'); gm.use_nodes=True; pb=gm.node_tree.nodes['Principled BSDF']; pb.inputs['Base Color'].default_value=(.35,.42,.46,1); pb.inputs['Roughness'].default_value=.06; pb.inputs['Alpha'].default_value=.35
    gl.data.materials.clear(); gl.data.materials.append(gm); gl.data.polygons.foreach_set('material_index',np.zeros(len(gl.data.polygons),np.int32)); gl.name='glass'
    for at in ('bk_obj','bk_gen','bk_rnd'):
        if at in gl.data.attributes: gl.data.attributes.remove(gl.data.attributes[at])
extra=[]
for n,(o2,m0) in SEP.items():
    pb0=next((x for x in m0.node_tree.nodes if x.type=='BSDF_PRINCIPLED'),None)
    m=bpy.data.materials.new('own_'+n); m.use_nodes=True; pb=m.node_tree.nodes['Principled BSDF']
    if n.startswith('glass'):
        pb.inputs['Base Color'].default_value=(.55,.62,.64,1); pb.inputs['Roughness'].default_value=.05; pb.inputs['Alpha'].default_value=.3 if 'smok' in n else .16; m.surface_render_method='BLENDED'
    elif n.startswith('lamp'):
        warm='warm' in n or 'opal' in n or 'display' in n; e=(1,.78,.52,1) if warm else (1,.95,.88,1)
        pb.inputs['Base Color'].default_value=(.9,.88,.84,1); pb.inputs['Emission Color'].default_value=e; pb.inputs['Emission Strength'].default_value=1.0
    else:
        pb.inputs['Base Color'].default_value=(.02,.025,.03,1); pb.inputs['Roughness'].default_value=.12; pb.inputs['Emission Color'].default_value=(.10,.16,.2,1); pb.inputs['Emission Strength'].default_value=1.0
    o2.data.materials.clear(); o2.data.materials.append(m); o2.data.polygons.foreach_set('material_index',np.zeros(len(o2.data.polygons),np.int32))
    for at in ('bk_obj','bk_gen','bk_rnd'):
        if at in o2.data.attributes: o2.data.attributes.remove(o2.data.attributes[at])
    extra.append(o2)
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
for o2 in extra: o2.select_set(True)
if gl: gl.select_set(True)
bpy.ops.export_scene.gltf(filepath=out,use_selection=True,export_format='GLB',export_image_format='JPEG',export_jpeg_quality=92,export_yup=True,export_tangents=False)
print('BAKED tris',len(me.polygons),'from',len(parts),'objects')

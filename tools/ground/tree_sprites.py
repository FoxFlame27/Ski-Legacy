# tree_sprites.py <folder>: our own trees (public/models/trees) seen level from the side, small, in their own colours
# -> sp_<tree>_<turn>.png (RGBA) for make_woods.py. Needs Blender's Python (bpy).
import bpy, sys, os, math, mathutils
HERE=os.path.dirname(os.path.abspath(__file__)); OUT=os.path.abspath(sys.argv[1])
for t in ('spruce_a','spruce_b','fir','laden','young'):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=os.path.join(HERE,'../../public/models/trees/%s.glb'%t))
    M=[o for o in bpy.data.objects if o.type=='MESH']; M.sort(key=lambda o:-len(o.data.polygons)); print(t,[(o.name,len(o.data.polygons)) for o in M])
    k=M[0]
    for o in M[1:]: o.hide_render=True
    m=k.data.materials[0]; nt=m.node_tree; im=[n.image for n in nt.nodes if n.type=='TEX_IMAGE']; print('  images',[(i.name,tuple(i.size)) for i in im],'attrs',[a.name for a in k.data.color_attributes],[u.name for u in k.data.uv_layers])
    P=[n for n in nt.nodes if n.type=='BSDF_PRINCIPLED'][0]; src=P.inputs['Base Color'].links[0].from_node if P.inputs['Base Color'].links else None; print('  base from',src and (src.type,src.name),'metal',P.inputs['Metallic'].default_value,'linked',bool(P.inputs['Metallic'].links))
    T=[n for n in nt.nodes if n.type=='TEX_IMAGE' and any(l.to_node==P or True for l in n.outputs['Color'].links)][0]
    nt.nodes.clear(); T=nt.nodes.new('ShaderNodeTexImage'); T.image=im[0]; D=nt.nodes.new('ShaderNodeEmission'); X=nt.nodes.new('ShaderNodeBsdfTransparent'); G=nt.nodes.new('ShaderNodeMath'); G.operation='GREATER_THAN'; G.inputs[1].default_value=0.42
    A=nt.nodes.new('ShaderNodeMixShader'); O=nt.nodes.new('ShaderNodeOutputMaterial'); L=nt.links.new; L(T.outputs['Color'],D.inputs['Color']); L(T.outputs['Alpha'],G.inputs[0]); L(G.outputs[0],A.inputs[0]); L(X.outputs[0],A.inputs[1]); L(D.outputs[0],A.inputs[2]); L(A.outputs[0],O.inputs['Surface'])
    bb=[k.matrix_world@mathutils.Vector(c) for c in k.bound_box]; h=max(b.z for b in bb); r=max(max(abs(b.x),abs(b.y)) for b in bb); print('  height %.1f radius %.1f'%(h,r))
    sc=bpy.context.scene; sc.render.engine='CYCLES'; sc.cycles.samples=16; sc.cycles.use_denoising=False; sc.cycles.transparent_max_bounces=400; sc.cycles.max_bounces=2
    sc.render.film_transparent=True; sc.view_settings.view_transform='Standard'; sc.render.image_settings.file_format='PNG'; sc.render.image_settings.color_mode='RGBA'
    w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(1,1,1,1); w.node_tree.nodes['Background'].inputs[1].default_value=0.75
    l=bpy.data.lights.new('s','SUN'); l.energy=1.6; l.angle=0.5; lo=bpy.data.objects.new('s',l); sc.collection.objects.link(lo); lo.rotation_euler=(math.radians(38),math.radians(18),0)
    c=bpy.data.cameras.new('c'); c.type='ORTHO'; co=bpy.data.objects.new('c',c); sc.collection.objects.link(co); sc.camera=co
    W,H=2*r+0.08,h+0.06; c.ortho_scale=max(W,H); sc.render.resolution_x=int(W*224); sc.render.resolution_y=int(H*224)
    for q in range(4):
        a=q*math.pi/2+0.3; el=math.radians(8)
        co.location=(60*math.sin(a)*math.cos(el),-60*math.cos(a)*math.cos(el),H/2-0.03+60*math.sin(el)); co.rotation_euler=(math.pi/2-el,0,a); lo.rotation_euler=(math.radians(40),0,a+0.5)
        sc.render.filepath=os.path.join(OUT,'sp_%s_%d.png'%(t,q)); bpy.ops.render.render(write_still=True)

# rockconv.py dir out.glb tris [grey] : a scanned rock -> one light mesh, unit frame kept in metres, its colour towards the local grey stone
import bpy,sys,os,numpy as np
src,out,tris,grey=sys.argv[1],sys.argv[2],int(sys.argv[3]),float(sys.argv[4])
bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=src+'/m.gltf')
ms=[o for o in bpy.data.objects if o.type=='MESH']
bpy.ops.object.select_all(action='DESELECT')
for o in ms: o.select_set(True)
bpy.context.view_layer.objects.active=ms[0]
if len(ms)>1: bpy.ops.object.join()
ob=bpy.context.object; bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM'); bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
n=sum(len(p.vertices)-2 for p in ob.data.polygons)
if n>tris:
    m=ob.modifiers.new('d','DECIMATE'); m.ratio=tris/n; bpy.ops.object.modifier_apply(modifier='d')
bpy.ops.object.shade_smooth()
for im in bpy.data.images:
    if 'diff' in im.name.lower() or 'diff' in im.filepath.lower():
        a=np.empty(im.size[0]*im.size[1]*4,np.float32); im.pixels.foreach_get(a); a=a.reshape(-1,4); l=a[:,:3]@np.array([.3,.59,.11],np.float32)
        t=np.stack([l*1.0,l*.985,l*.955],1); a[:,:3]=a[:,:3]*(1-grey)+t*grey; a[:,:3]*=.40/max(.05,float(np.median(l)))
        im.pixels.foreach_set(np.clip(a,0,1).ravel()); im.update(); im.pack()
v=np.empty(len(ob.data.vertices)*3); ob.data.vertices.foreach_get('co',v); v=v.reshape(-1,3); d=np.ptp(v,axis=0)
print('ROCK',os.path.basename(out),'tris',sum(len(p.vertices)-2 for p in ob.data.polygons),'dims',d.round(2),'mats',len(ob.data.materials))
bpy.ops.export_scene.gltf(filepath=out,export_format='GLB',export_image_format='WEBP',export_image_quality=88,export_animations=False)

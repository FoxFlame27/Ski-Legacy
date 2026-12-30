# shoot.py <bread|cafe|gift|coat|ski|sport> <out.png> [samples] [width] : one display photographed as its window opening (3.2 x 2.4 m)
import bpy, sys, math, os
key,out=sys.argv[1],sys.argv[2]; spp=int(sys.argv[3]) if len(sys.argv)>3 else 48; W=int(sys.argv[4]) if len(sys.argv)>4 else 640
for o in list(bpy.data.objects): bpy.data.objects.remove(o,do_unlink=True)   # (Blender's own start cube, lamp and camera)
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'displays_sport.py' if key in ('ski','sport') else 'displays.py')).read()
g={'__name__':'__main__'}; exec(compile(src,'model1.py','exec'),g)
sc=bpy.context.scene
for c in bpy.data.collections:
    if c.name.startswith('DISP_'): c.hide_render=c.name!='DISP_'+key
cam=bpy.data.cameras.new('shot'); co=bpy.data.objects.new('shot',cam); sc.collection.objects.link(co); sc.camera=co
co.location=(0,-4.2,1.45); co.rotation_euler=(math.pi/2,0,0); cam.sensor_fit='HORIZONTAL'; cam.sensor_width=36; cam.lens=36*4.2/3.2; cam.shift_y=(1.2-1.45)/3.2
w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(.75,.85,1,1); w.node_tree.nodes['Background'].inputs[1].default_value=0.16
sc.render.engine='CYCLES'; sc.cycles.samples=spp; sc.cycles.use_denoising=True; sc.cycles.max_bounces=5; sc.cycles.caustics_reflective=False; sc.cycles.caustics_refractive=False
sc.render.resolution_x=W; sc.render.resolution_y=W*3//4; sc.view_settings.view_transform='Standard'; sc.view_settings.look='None'; sc.view_settings.exposure=0
sc.render.filepath=out; sc.render.image_settings.file_format='PNG'
bpy.ops.render.render(write_still=True); print('done',key)

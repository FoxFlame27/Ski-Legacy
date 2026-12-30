# fix.py: m2.blend -> m3.blend: the shop's steel lettering, the parts sorted (LIT_ the little rooms behind the upper panes,
# glass_ and lamp_ materials of their own), its ice left to tools/buildings/icicles.py
import bpy,math
from mathutils import Matrix,Vector
from shapely.geometry import LineString,Polygon
from shapely.ops import unary_union
import os
S=os.environ.get('WORK',os.getcwd())+'/'   # (where m2.blend, shop.py saved, lies)
bpy.ops.wm.open_mainfile(filepath=S+'m2.blend'); sc=bpy.context.scene
M={m.name:m for m in bpy.data.materials}
steel=M['01 | Graphite powder coat / exposed arrises']; opal=M['23 | Warm opal 2850 K']; led=M['24 | Linear warm LED']; clear=M['22 | Low iron glazing']
for o in list(sc.objects):
    if any(o.name.startswith(q) for q in ('Canopy | clear icicles','Canopy | frozen melt','Rainwater | ice tongue')): bpy.data.objects.remove(o)
# ---- the lettering: the same drawn letters as on the wall inside, as steel boxes with a warm edge of light behind them
A={'L':[[(0,1),(0,0),(1,0)]],'E':[[(1,1),(0,1),(0,0),(1,0)],[(0,.52),(.80,.52)]],
 'G':[[(1,.80),(.78,1),(.22,1),(0,.80),(0,.20),(.22,0),(.78,0),(1,.20),(1,.48),(.58,.48)]],'A':[[(0,0),(.5,1),(1,0)],[(.20,.36),(.80,.36)]],
 'C':[[(1,.80),(.78,1),(.22,1),(0,.80),(0,.20),(.22,0),(.78,0),(1,.20)]],'Y':[[(0,1),(.5,.5),(1,1)],[(.5,.5),(.5,0)]],
 'S':[[(1,.82),(.78,1),(.22,1),(0,.82),(0,.68),(.20,.53),(.80,.47),(1,.32),(1,.18),(.78,0),(.22,0),(0,.18)]],
 'K':[[(0,1),(0,0)],[(.95,1),(0,.40)],[(.30,.60),(1,0)]],'I':[[(0,1),(0,0)]],'H':[[(0,1),(0,0)],[(1,1),(1,0)],[(0,.52),(1,.52)]],
 'O':[[(.22,0),(0,.2),(0,.8),(.22,1),(.78,1),(1,.8),(1,.2),(.78,0),(.22,0),(0,.2)]],'P':[[(0,0),(0,1),(.76,1),(1,.82),(1,.62),(.76,.46),(0,.46)]],
 '1':[[(.18,.76),(.5,1),(.5,0)],[(.16,0),(.84,0)]],'4':[[(.78,0),(.78,1),(0,.33),(1,.33)]],'5':[[(1,1),(.04,1),(.04,.56),(.78,.56),(1,.38),(1,.17),(.8,0),(0,0)]],
 '0':[[(.22,0),(0,.2),(0,.8),(.22,1),(.78,1),(1,.8),(1,.2),(.78,0),(.22,0),(0,.2)]]}
WD={'I':0.0,'1':.62}
def word(t,h,sp=.42,wd=.62,st=.115):
    """the letters of t (height h) from x = 0 on, and how long it is"""
    out=[]; x=0
    for ch in t:
        if ch==' ': x+=h*.50; continue
        w=h*wd*WD.get(ch,1.0)
        for p in A[ch]:
            q=[(x+a*w,b*h) for a,b in p]
            if ch=='I': q=[(x,b*h) for a,b in p]
            out.append(LineString(q).buffer(h*st/2,cap_style=2 if len(p)==2 or ch in 'LEYA145P' else 2,join_style=2,mitre_limit=3))
        x+=w+h*sp
    return unary_union(out),x-h*sp
def move(g,x,z):
    from shapely.affinity import translate
    return translate(g,x,z)
def peaks(w,h,st): return LineString([(0,0),(.29*w,.80*h),(.44*w,.42*h),(.60*w,h),(w,0)]).buffer(st/2,cap_style=2,join_style=2,mitre_limit=4)
def solid(name,geo,mat,y0,y1,bev=.0025):
    c=bpy.data.curves.new(name,'CURVE'); c.dimensions='2D'; c.fill_mode='BOTH'; c.extrude=max(1e-4,(y0-y1)/2-bev); c.bevel_depth=bev; c.bevel_resolution=1
    for g in (geo.geoms if hasattr(geo,'geoms') else [geo]):
        for r in [g.exterior]+list(g.interiors):
            p=list(r.coords)[:-1]; s=c.splines.new('POLY'); s.points.add(len(p)-1); s.use_cyclic_u=True
            for i,(a,b) in enumerate(p): s.points[i].co=(a,b,0,1)
    o=bpy.data.objects.new(name,c); o.matrix_world=Matrix.Translation((0,(y0+y1)/2,0))@Matrix.Rotation(math.pi/2,4,'X'); sc.collection.objects.link(o); c.materials.append(mat)
    dg=bpy.context.evaluated_depsgraph_get(); me=bpy.data.meshes.new_from_object(o.evaluated_get(dg)); me.transform(o.matrix_world); bpy.data.objects.remove(o)
    q=bpy.data.objects.new(name,me); sc.collection.objects.link(q)
    if not me.materials: me.materials.append(mat)
    return q
H,z1=.60,4.83
a,wa=word('LEGACY',H); b,wb=word('1450',H); mw=1.36; gap=.46; tot=wa+gap+mw+gap+wb; x=-tot/2
top=unary_union([move(a,x,z1),move(peaks(mw,.70,.069),x+wa+gap,z1),move(b,x+wa+2*gap+mw,z1)])
h2=.27; c,wc=word('SKI SHOP',h2,sp=.62,st=.135); low=move(c,-wc/2,4.42)
print('lettering',round(tot,2),'m wide; second line',round(wc,2))
FACE=-4.762
for n,g in (('name',top),('kind',low)):
    solid('Lettering | '+n+' face',g,steel,FACE-.022,FACE-.070)
    solid('LAMP_LETTERING_'+n,g.buffer(.011,join_style=2),led,FACE,FACE-.022,.001)
# ---- the little rooms behind the upper panes: baked apart, they are lit at night
ROOM=('Loft | oak floor','Loft | plaster','Loft | back','Loft | deep oak','Loft | shelf knee','Loft | boot','Loft | injection','Loft | ski boot','Loft | buckle','Loft | ratchet','Loft | helmet','Loft | textile','Loft | spun brass','Loft | gathered','Loft | curtain','Side | room back','Side | window return','Side | oak reveal','Side | deep interior','Side | folded half','Side | curtain rod','Side | folded knit')
n=0
for o in sc.objects:
    if o.type=='MESH' and o.name.startswith(ROOM): o.name='LIT_'+o.name; n+=1
print('lit parts',n)
clear.name='glass_clear'; opal.name='lamp_opal'; led.name='lamp_warm'
bpy.ops.wm.save_as_mainfile(filepath=S+'m3.blend'); print('ok')

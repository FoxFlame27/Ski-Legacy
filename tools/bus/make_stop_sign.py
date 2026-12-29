# make_stop_sign.py <out.glb> : the ski bus stop's sign, as they stand in the Alps: the yellow disc with the green H on a
# galvanised post, the line's plate, a timetable in its case, a concrete foot with snow on it. 2.6 m high, y up, both sides lettered.
import bpy, math, os, sys, random, tempfile
from PIL import Image, ImageDraw, ImageFont, ImageFilter
HERE=os.path.dirname(os.path.abspath(__file__)); FONTS=os.path.join(HERE,'..','..','native','data','fonts'); OUT=sys.argv[1]
S=2; N=1024*S; F=lambda n,s: ImageFont.truetype(os.path.join(FONTS,'barlow-condensed-%s.ttf'%n),int(s*S))
im=Image.new('RGB',(N,N),(128,130,132)); d=ImageDraw.Draw(im); R=lambda *a:[v*S for v in a]
YEL,GRN=(250,204,21),(12,112,58)
# the disc
d.rectangle(R(0,0,512,512),fill=YEL); d.ellipse(R(14,14,498,498),fill=GRN); d.ellipse(R(52,52,460,460),fill=YEL)
for a in ((166,138,212,374),(300,138,346,374),(166,234,346,278)): d.rectangle(R(*a),fill=GRN)
# the line's plate
d.rectangle(R(0,520,512,680),fill=(18,42,78)); d.rectangle(R(0,520,22,680),fill=(200,32,42))
d.text((46*S,600*S),'SKIBUS',font=F('800-italic',118),fill=(255,255,255),anchor='lm'); W=(226,233,243); d.rounded_rectangle(R(372,552,486,634),14*S,fill=W)   # (a little bus)
for x in (382,408,434): d.rectangle(R(x,564,x+20,592),fill=(18,42,78))
d.rectangle(R(460,564,478,592),fill=(18,42,78))
for x in (400,458): d.ellipse(R(x-13,621,x+13,647),fill=W,outline=(18,42,78),width=5*S)
# the timetable
d.rectangle(R(528,0,1000,704),fill=(246,246,242)); d.rectangle(R(528,0,1000,92),fill=(18,42,78)); d.text((548*S,46*S),'Fahrplan',font=F('700',56),fill=(255,255,255),anchor='lm'); d.text((980*S,50*S),'Timetable',font=F('500',36),fill=(206,218,236),anchor='rm')
d.text((548*S,118*S),'täglich  daily',font=F('600',26),fill=(40,48,60),anchor='lm')
for i,h in enumerate(range(8,23)):
    y=142+i*36
    if i%2==0: d.rectangle(R(540,y,988,y+36),fill=(230,234,239))
    d.text((572*S,(y+18)*S),str(h),font=F('700',27),fill=(18,42,78),anchor='mm')
    for k,m in enumerate(('05','20','35','50')): d.text(((660+k*84)*S,(y+18)*S),m,font=F('500',25),fill=(30,36,44),anchor='mm')
d.line(R(606,142,606,682),fill=(150,158,168),width=2*S)
# plain colours, a little uneven: zinc, concrete, snow, black rubber, aluminium
random.seed(4); SW={}
for i,(n,c,v) in enumerate((('zinc',(150,154,157),9),('concrete',(138,135,129),14),('snow',(238,241,246),3),('black',(26,27,29),3),('alu',(176,179,182),5),('back',(120,123,126),7))):
    x=8+i*168; t=Image.new('RGB',(40,40)); t.putdata([tuple(max(0,min(255,q+random.randint(-v,v))) for q in c) for _ in range(1600)]); im.paste(t.resize((160*S,300*S),Image.BICUBIC).filter(ImageFilter.GaussianBlur(3)),(x*S,716*S)); SW[n]=(x+12,728,x+148,1004)
im=im.resize((1024,1024),Image.LANCZOS); tex=os.path.join(tempfile.mkdtemp(),'bus_stop_sign.png'); im.save(tex)
bpy.ops.wm.read_factory_settings(use_empty=True)
mat=bpy.data.materials.new('bus_stop_sign'); mat.use_nodes=True; nt=mat.node_tree; b=nt.nodes['Principled BSDF']; b.inputs['Roughness'].default_value=.55; b.inputs['Metallic'].default_value=0
t=nt.nodes.new('ShaderNodeTexImage'); t.image=bpy.data.images.load(tex); nt.links.new(t.outputs['Color'],b.inputs['Base Color'])
V,FC,UV,SM=[],[],[],[]
def uvr(r): return (r[0]/1024,1-r[3]/1024,r[2]/1024,1-r[1]/1024)
def poly(ps,uv,smooth=False): k=len(V); V.extend(ps); FC.append(tuple(range(k,k+len(ps)))); UV.append(uv); SM.append(smooth)
def tile(r,ps):   # (a swatch: any place in it will do)
    u=uvr(SW[r]); return [(u[0]+(u[2]-u[0])*((p[0]*1.7+p[1]*.4+9)%1),u[1]+(u[3]-u[1])*((p[2]*.8+9.3)%1)) for p in ps]
def flat(r,ps,smooth=False):
    q=uvr(SW[r]); n=len(ps); poly(ps,[(q[0]+(q[2]-q[0])*(.5+.45*math.cos(i*6.283/n)),q[1]+(q[3]-q[1])*(.5+.45*math.sin(i*6.283/n))) for i in range(n)],smooth)
def lathe(r,c,prof,n=28,axis='z'):   # prof: (radius, height) from below up
    P=lambda ra,h,a:(c[0]+ra*math.cos(a),c[1]+ra*math.sin(a),c[2]+h) if axis=='z' else (c[0]+ra*math.cos(a),c[1]+h,c[2]+ra*math.sin(a))
    for (r0,h0),(r1,h1) in zip(prof,prof[1:]):
        for i in range(n):
            a,e=i*2*math.pi/n,(i+1)*2*math.pi/n; ps=[P(r0,h0,a),P(r0,h0,e),P(r1,h1,e),P(r1,h1,a)]
            ps=[p for j,p in enumerate(ps) if not any(math.dist(p,q)<1e-6 for q in ps[:j])]
            if len(ps)>2: flat(r,ps if axis=='z' else ps[::-1],True)
def box(r,x0,x1,y0,y1,z0,z1,e=.004):
    a=[(x0,y0,z0),(x1,y0,z0),(x1,y1,z0),(x0,y1,z0),(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)]
    for f in ((0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)): flat(r,[a[i] for i in f])
def sheet(rect,x0,x1,z0,z1,y,front):   # front: seen from -y
    u=uvr(rect); ps=[(x0,y,z0),(x1,y,z0),(x1,y,z1),(x0,y,z1)]; q=[(u[0],u[1]),(u[2],u[1]),(u[2],u[3]),(u[0],u[3])]
    if not front: ps=[(x1,y,z0),(x0,y,z0),(x0,y,z1),(x1,y,z1)]
    poly(ps,q)
# foot, post
lathe('concrete',(0,0,0),[(0,0),(.27,0),(.27,.09),(.255,.105),(.05,.115)],36)
random.seed(9); lathe('snow',(0,0,0),[(.262,.098),(.268,.118),(.235,.150),(.15,.176),(.034,.196)],36)
lathe('zinc',(0,0,0),[(.0365,.09),(.0365,.20),(.030,.205),(.030,2.545),(.026,2.556),(0,2.556)],20)
# the disc: a pressed sheet with a rolled rim, held by two clamps
C=(0,-.045,2.30); r=.262
lathe('alu',C,[(r,-.011),(r+.008,-.007),(r+.008,.007),(r,.011)],56,'y')
u=uvr((0,0,512,512)); A=[i*2*math.pi/56 for i in range(56)]
poly([(C[0]+r*math.cos(a),C[1]-.011,C[2]+r*math.sin(a)) for a in A],[((u[0]+u[2])/2+(u[2]-u[0])*.5*math.cos(a),(u[1]+u[3])/2+(u[3]-u[1])*.5*math.sin(a)) for a in A])
D=(0,.045,2.30)
lathe('alu',D,[(r,-.011),(r+.008,-.007),(r+.008,.007),(r,.011)],56,'y')
poly([(D[0]-r*math.cos(a),D[1]+.011,D[2]+r*math.sin(a)) for a in A],[((u[0]+u[2])/2+(u[2]-u[0])*.5*math.cos(a),(u[1]+u[3])/2+(u[3]-u[1])*.5*math.sin(a)) for a in A])
for z in (2.16,2.44): box('zinc',-.045,.045,-.036,.036,z-.014,z+.014)
# snow on the disc's upper rim
k=22; L=[(math.radians(38+104*i/k),.5-.5*math.cos(2*math.pi*i/k)) for i in range(k+1)]
for (a,h),(e,g) in zip(L,L[1:]):
    w=.052; q=lambda t,v,y,s:(math.cos(t)*(r+.006+v*s),y,2.30+math.sin(t)*(r+.006+v*s))
    for (y0,s0),(y1,s1) in zip([(-w,0),(-w*.92,.026),(-w*.4,.046),(w*.4,.046),(w*.92,.026)],[(-w*.92,.026),(-w*.4,.046),(w*.4,.046),(w*.92,.026),(w,0)]): flat('snow',[q(a,h,y0,s0),q(a,h,y1,s1),q(e,g,y1,s1),q(e,g,y0,s0)][::-1],True)
# the line's plate
box('alu',-.262,.262,-.044,.044,1.842,2.000); sheet((0,520,512,680),-.256,.256,1.848,1.994,-.0452,True); sheet((0,520,512,680),-.256,.256,1.848,1.994,.0452,False)
# the timetable's case, one on either side: frame, sheet, a hood
for s in (-1,1):
    y0,y1=(-.075,-.031) if s<0 else (.031,.075)
    box('alu',-.215,.215,y0,y1,1.115,1.735); yf=y0-.0006 if s<0 else y1+.0006
    sheet((528,0,1000,704),-.190,.190,1.140,1.710,yf,s<0)
    for a in ((-.215,-.192,1.115,1.735),(.192,.215,1.115,1.735),(-.192,.192,1.115,1.138),(-.192,.192,1.712,1.735)): box('black',a[0],a[1],(y0-.007) if s<0 else y1,y0 if s<0 else (y1+.007),a[2],a[3])
box('alu',-.228,.228,-.096,.096,1.735,1.747)
P=[(-.226,.0),(-.20,.022),(-.09,.036),(.04,.040),(.15,.031),(.205,.020),(.226,0)]
for (a,h),(e,g) in zip(P,P[1:]):
    pr=lambda x,h:[(x,-.094,1.747),(x,-.088,1.747+h*.6),(x,-.045,1.747+h),(x,.045,1.747+h),(x,.088,1.747+h*.6),(x,.094,1.747)]
    A0,A1=pr(a,h),pr(e,g)
    for i in range(5): flat('snow',[A0[i],A1[i],A1[i+1],A0[i+1]],True)
me=bpy.data.meshes.new('bus_stop_sign'); me.from_pydata(V,[],FC); ul=me.uv_layers.new(name='UVMap'); j=0
for p,q,s in zip(me.polygons,UV,SM):
    p.use_smooth=s
    for c in q: ul.data[j].uv=c; j+=1
import bmesh
bm=bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm,verts=bm.verts,dist=2e-5); bmesh.ops.triangulate(bm,faces=[f for f in bm.faces if len(f.verts)>4]); bm.to_mesh(me); bm.free()
me.materials.append(mat); o=bpy.data.objects.new('bus_stop_sign',me); bpy.context.scene.collection.objects.link(o)
m=o.modifiers.new('e','EDGE_SPLIT'); m.split_angle=math.radians(38)
bpy.ops.export_scene.gltf(filepath=OUT,export_format='GLB',export_apply=True,export_yup=True,export_image_format='JPEG',export_image_quality=92)
print('sign',len(V),len(FC))

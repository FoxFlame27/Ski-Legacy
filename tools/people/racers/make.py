# make.py <name> [tex size] : one person: Astra's clothes (low/high pairs, baked), head/hair/hats from the field (painted), one 2048 atlas, weights, three detail steps, the game's file
import sys,os,time,math,io,importlib.util; HERE=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,HERE)
import numpy as np, bpy, bmesh
from mathutils import Vector
import headsdf as H, paint as PT, skel as K, locks as LK, racer as RC
from cast import CAST
T0=time.time(); log=lambda *a: print('[%5.0f]'%(time.time()-T0),*a,flush=True)
BODY=os.environ.get('BODY',HERE+'/body.py'); W=os.environ.get('OUT',HERE+'/out')+'/ch'; os.makedirs(W,exist_ok=True)
name=sys.argv[1]; c=CAST[name]; N=int(sys.argv[2]) if len(sys.argv)>2 else 2048
bpy.ops.wm.read_factory_settings(use_empty=True); sc=bpy.context.scene
sp=importlib.util.spec_from_file_location('bodymod',BODY); BM=importlib.util.module_from_spec(sp); sp.loader.exec_module(BM)
J=K.joints(**c['J']); s=J['Hips'][2]/.97
PAL=getattr(BM,'COLORS',None) or BM.PALETTE
JV={k:Vector(tuple(v)) for k,v in J.items()}; JV['Crown']=JV['HeadTop']
B=dict(BM.DEFAULT_B); B.update(scale=c['J'].get('scale',1.0)); B.update(c['B'])
if 'skinc' in c: PAL['skin']=c['skinc']; PAL['nail']=tuple(min(1,v*k) for v,k in zip(c['skinc'],(1.12,1.2,1.35)))
for k,v in c.get('palette',{}).items(): PAL[k]=v
parts=[]   # (low object, high objects or None, weight kind, texel weight)
JACK=set()
for fn,args,kw,kind,tw in c['wear']:
    kw=dict(kw); mc=kw.pop('lin',None) or (kw.get('style') or (args[0] if args and isinstance(args[0],dict) else {})).get('color') or B.get('trouser_color','black'); mc=PAL[mc] if isinstance(mc,str) else mc; PAL['lining']=tuple(v*.55 for v in mc)
    b0=set(bpy.data.objects); BB=dict(B); BB.update(kw.pop('B',{}) if 'B' in kw else {}); getattr(BM,fn)(JV,BB,*args,**kw)
    new=[o for o in bpy.data.objects if o not in b0 and o.type=='MESH']
    for lo in [o for o in new if o.name.split('.')[0].endswith('_low')]:
        hi=[o for o in new if o.name==lo.name.replace('_low','_high')]
        if any(k in fn for k in('jacket','shell','coat','parka')): JACK.add(len(parts))
        parts.append([lo,hi,kind,tw]); log(fn,lo.name,len(lo.data.polygons),[len(h.data.polygons) for h in hi])
def meshobj(n,P,Q):
    me=bpy.data.meshes.new(n); me.from_pydata(P.tolist(),[],Q.tolist()); me.validate(); me.shade_smooth(); o=bpy.data.objects.new(n,me); sc.collection.objects.link(o); return o
def decim(o,tris):
    n=sum(len(p.vertices)-2 for p in o.data.polygons)
    if n<=tris: return
    for x in bpy.context.selected_objects: x.select_set(False)
    m=o.modifiers.new('d','DECIMATE'); m.ratio=tris/n; bpy.context.view_layer.objects.active=o; o.select_set(True); bpy.ops.object.modifier_apply(modifier='d')
# the head and what it wears; the field's frame: x left, f forward, z up from the pupils
q=H.params(**c['face']); hs=s*c['J'].get('head',1.0)*c.get('headsize',1.0); piv=J['Head']; O=np.array([0,piv[1]-.0125*s,piv[2]+(.0985)*hs-.0*s])
def out(P): return np.stack([P[:,0]*hs+O[0],-P[:,1]*hs+O[1],P[:,2]*hs+O[2]],1)
def inn(P): return np.stack([(P[:,0]-O[0])/hs,-(P[:,1]-O[1])/hs,(P[:,2]-O[2])/hs],1)
hats=[e for e in c['extra'] if e[0] in(2,3,6,7)]
def hidden(P,ex,th=-.0055):
    r=np.zeros(len(P),bool)
    for k,a,b,d in ex:
        for i in range(len(P)): r[i]|=H.extra(P[i,0],P[i,1],P[i,2],q,k,a,b,d,0)<th if not r[i] else True
    return r
def under(P,head=False):   # (what a closed hat or scarf covers completely)
    r=np.zeros(len(P),bool); w=q[0]
    for k,a,b,d in c['extra']:
        if k in(2,3):
            for i in range(len(P)):
                pl=H.hplane(P[i,1],P[i,2],k); r[i]|= pl>.012 and (k==2 or pl<.060)
        if k in(6,7): r|=P[:,2]<-.128+.02*np.clip(P[:,1]*-10,0,1)
    if c.get('helmet'): r|=(P[:,2]>.055)
    if 'build_police_cap' in c.get('kit',[]): r|=(P[:,2]>.050)
    for e in c['extra']:   # (the ear tips under long hair)
        if e[0]==4 and head: a=(np.abs(P[:,0])>.071)&(np.abs(P[:,1])<.034)&(np.abs(P[:,2])<.032); a[a]=np.array([H.extra(x[0],x[1],x[2],q,4,float(e[1]),float(e[2]),float(e[3]),0) for x in P[a]])>-.0004; r|=a
    return r|(P[:,2]<c.get('neckcut',-.205))
def buried(P): return np.array([H.field(x[0],x[1],x[2],q,0) for x in P])<-.0010   # (the inside of a hair or beard shell, under the skin)
def cut(P,Q,bad):
    k=~bad[Q].all(1); Q=Q[k]; u,inv=np.unique(Q,return_inverse=True); return P[u],inv.reshape(-1,4)
hp,hq,_=H.head(q,.0016); hp,hq=cut(hp,hq,under(hp,True)); o=meshobj('head_low',out(hp),hq[:,::-1]); decim(o,c.get('headtris',5600)); parts.append([o,0,'head',c.get('headtex',2.7)]); log('head',len(o.data.polygons))
o['fk']=0
# the eyes
er=.0120*q[16]; ex_,ef=.0315*q[18],.0655+q[23]*.002; ep=[];eq=[]
for sd in(1,-1):
    b=len(ep); R=9; A=16; ep.append((sd*ex_,ef+er,0.0))
    for i in range(1,R):
        an=1.25*(i/(R-1))**1.0
        for k in range(A): t=2*math.pi*k/A; ep.append((sd*ex_+er*math.sin(an)*math.cos(t),ef+er*math.cos(an),er*math.sin(an)*math.sin(t)))
    for k in range(A): eq.append((b,b+1+(k+1)%A,b+1+k))
    for i in range(R-2):
        for k in range(A): a0=b+1+i*A; eq.append((a0+k,a0+(k+1)%A,a0+A+(k+1)%A,a0+A+k))
o=meshobj('eyes_low',out(np.array(ep)),np.array([list(t) for t in eq],dtype=object)); o['fk']=9; parts.append([o,9,'head',3.2])
bm=bmesh.new(); bm.from_mesh(o.data); bmesh.ops.recalc_face_normals(bm,faces=bm.faces); 
if sum(f.normal.y for f in bm.faces)>0: bmesh.ops.reverse_faces(bm,faces=bm.faces)
bm.to_mesh(o.data); bm.free()
BUD={1:1300,2:1900,3:1100,4:1500,5:800,6:900,7:1700}
for k,a,b,d in c['extra']:
    P,Q=H.part(q,k,a-(.016 if k==4 else 0),b,d,.0019)
    if k in(1,4,5): P,Q=cut(P,Q,buried(P))
    if k in(1,4) and (any(e[0]==2 for e in c['extra']) or c.get('helmet') or 'build_police_cap' in c.get('kit',[])): P,Q=cut(P,Q,under(P))
    o=meshobj('x%d_low'%k,out(P),Q[:,::-1]); decim(o,BUD[k]); o['fk']=k; o['p']=[float(a),float(b),float(d)]; parts.append([o,k,{4:'hair',6:'neck',7:'neck'}.get(k,'head'),{1:1.0,4:.9,5:1.1}.get(k,.9)]); log('extra',k,len(o.data.polygons))
    if k in(1,4,5):   # (the locks over it)
        hat=[e[0] for e in c['extra'] if e[0] in(2,3)]; z=P[:,2]; ok=np.array([abs(H.extra(x[0],x[1],x[2],q,k,float(a),float(b),float(d),0))<.0012 and H.field(x[0],x[1],x[2],q,0)>.0022 and not (x[1]>.035 and abs(x[0])<.058 and (-.030 if k==5 else -.2)<x[2]<.042) for x in P])
        if hat and k!=5:
            pl=np.array([H.hplane(x[1],x[2],hat[0]) for x in P]); ok&=(pl<.004) if hat[0]==2 else ((pl<.004)|(pl>.070))
        if c.get('helmet') and k!=5: ok&=(z<-.015)&(P[:,1]<.0)
        if 'build_police_cap' in c.get('kit',[]): ok&=z<.040
        if k==4: ok&=z>-a+.030
        if k==5: ok&=~((np.abs(P[:,0])<.028)&(z>-.084)&(P[:,1]>.05))&~((np.abs(P[:,0])>.060)&(z>-.046)&(P[:,1]<.030))   # (no strands over the lips, none on the ears)
        if ok.sum()>30:
            lv,li,ln_,lu,la=LK.make(q,k,float(a),float(b),float(d),P,ok,{4:330,1:430,5:300}[k]); me=bpy.data.meshes.new('lk'); me.from_pydata(out(lv).tolist(),[],li[:,::-1].tolist()); ul=me.uv_layers.new(name='UVMap'); vi=np.empty(len(me.loops),np.int32); me.loops.foreach_get('vertex_index',vi); ul.data.foreach_set('uv',(lu[vi]*[1,3]).ravel()); at_=me.attributes.new('lk','FLOAT_VECTOR','POINT'); at_.data.foreach_set('vector',la.ravel())
            at_=me.attributes.new('ln','FLOAT_VECTOR','POINT'); at_.data.foreach_set('vector',(ln_*[1,-1,1]).ravel()); o=bpy.data.objects.new('lk%d_low'%k,me); sc.collection.objects.link(o); o['fk']=10; parts.append([o,10,{4:'hair'}.get(k,'head'),1.7]); log('locks',k,len(li))
# helmet, goggles, police cap: the second kit
if c.get('kit'):
    sp=importlib.util.spec_from_file_location('headmod',HERE+'/head.py'); HM=importlib.util.module_from_spec(sp); sp.loader.exec_module(HM)
    F=dict(name='k',sex='male',age=35,cranium_width=1.05,skull_depth=1.02,face_width=1.04); F.update(c.get('kitF',{})); hd=Vector((0,O[1]+.0125*hs,O[2]-.1025*hs)); HJ={k:Vector(tuple(v)) for k,v in J.items()}; HJ['Head']=hd; HJ['crown']=HJ['Crown']=hd+Vector((0,0,.215*hs))
    for fn in c['kit']:
        b0=set(bpy.data.objects); getattr(HM,fn)(HJ,F); new=[o for o in bpy.data.objects if o not in b0 and o.type=='MESH']; lo=[o for o in new if 'low' in o.name.lower()]; hi=[o for o in new if 'low' not in o.name.lower()]; log(fn,[(o.name,len(o.data.polygons)) for o in new])
        if 'cap' in fn:   # (a flatter crown)
            zb=O[2]+.050*hs
            for o_ in new:
                for v_ in o_.data.vertices:
                    if v_.co.z>zb: v_.co.z=zb+(v_.co.z-zb)*.74
        lo[0]['kit']=1; decim(lo[0],2600 if 'helmet' in fn else 1300); parts.append([lo[0],hi,'head',1.0])
# a ski racer: the race suit, the bib, the race helmet
COLL=set(JACK)
if c.get('race'):
    for lo,hi,kind,tw in parts:   # (race boots are narrow: the shaft drawn in round the shin)
        if kind!='footski': continue
        for o_ in [lo]+list(hi):
            M_=o_.matrix_world.copy(); Mi=M_.inverted()
            for v_ in o_.data.vertices:
                p_=M_@v_.co; sd='Left' if p_.x*J['LeftFoot'][0]>0 else 'Right'; F_,K_=J[sd+'Foot'],J[sd+'Leg']; t_=(p_.z-F_[2])/(K_[2]-F_[2]); ax_=F_+(K_-F_)*t_; k_=1-.17*min(1,max(0,(p_.z/s-.10)/.15))-.06*min(1,max(0,p_.z/s/.05)); v_.co=Mi@Vector((ax_[0]+(p_.x-ax_[0])*k_,ax_[1]+(p_.y-ax_[1])*(k_ if p_.z/s>.13 else 1),p_.z))
    rq,rT,(P_,I_),(P2_,I2_)=RC.pieces(J,s,c['B'])
    def into_boots(P_):   # (own names: the script goes on with its own)
        BV=np.concatenate([np.array([(lo.matrix_world@v.co)[:] for v in lo.data.vertices]) for lo,hi,kind,tw in parts if kind=='footski'])/s
        for sg in (-1,1):   # (the suit's legs end inside the boots)
            B_=BV[BV[:,0]*sg>0]; zt=float(np.percentile(B_[:,2],99.5)); zs=np.arange(zt-.14,zt+.001,.01); R_=[]
            for z in zs:
                q=B_[np.abs(B_[:,2]-z)<.012]; R_.append([(q[:,0].min()+q[:,0].max())/2,(q[:,1].min()+q[:,1].max())/2,(q[:,0].max()-q[:,0].min())/2,(q[:,1].max()-q[:,1].min())/2] if len(q)>5 else (R_[-1] if R_ else [0,0,.05,.06]))
            R_=np.array(R_); m=(P_[:,0]*sg>0)&(P_[:,2]<zt+.07); X=P_[m]; f=lambda k: np.interp(X[:,2],zs,R_[:,k]); cx,cy,rx,ry=f(0),f(1),f(2)*.84,f(3)*.84
            ux,uy=(X[:,0]-cx)/rx,(X[:,1]-cy)/ry; l=np.maximum(1e-6,np.hypot(ux,uy)); g=np.minimum(1,1/l); t=np.clip((zt+.07-X[:,2])/.07,0,1); t=t*t*(3-2*t)
            X[:,0]+=(cx+ux*g*rx-X[:,0])*t; X[:,1]+=(cy+uy*g*ry-X[:,1])*t; P_[m]=X
        return P_
    P_=into_boots(P_.copy())
    o=meshobj('suit_low',P_*s,I_); decim(o,6800); COLL.add(len(parts)); parts.append([o,20,'body',1.05]); log('suit',len(I_),len(o.data.polygons))
    o=meshobj('bib_low',P2_*s,I2_); decim(o,2600); parts.append([o,21,'body',1.15]); log('bib',len(I2_),len(o.data.polygons))
    P_,Q_=RC.helmet(c['race'].get('bar',0)); o=meshobj('racehelmet_low',out(P_),Q_[:,::-1]); decim(o,3300); parts.append([o,22,'head',1.25]); log('helmet',len(o.data.polygons))
# ---- rounder shoulders: a finer low jacket laid onto the full model; and whatever sits under a cap, a helmet or in a collar stays inside it
from mathutils.bvhtree import BVHTree
def bvh(objs):
    V_=[];F_=[]
    for o_ in objs:
        bpy.context.view_layer.update(); M_=o_.matrix_world; b_=len(V_); V_+=[M_@v.co for v in o_.data.vertices]; F_+=[[b_+k for k in p.vertices] for p in o_.data.polygons]
    return BVHTree.FromPolygons(V_,F_)
for i in JACK:
    lo,hi=parts[i][:2]
    if not hi: continue
    for x in bpy.context.selected_objects: x.select_set(False)
    bpy.context.view_layer.objects.active=lo; lo.hide_viewport=False; lo.hide_set(False); lo.select_set(True); n0_=len(lo.data.polygons)
    m=lo.modifiers.new('s','SUBSURF'); m.levels=1; m.subdivision_type='CATMULL_CLARK'; m.boundary_smooth='PRESERVE_CORNERS'; bpy.ops.object.modifier_apply(modifier='s')
    T_=bvh(hi); M_=lo.matrix_world; Mi=M_.inverted(); mv=0
    for v in lo.data.vertices:
        w_=M_@v.co; nr=(M_.to_3x3()@v.normal).normalized(); h_=T_.find_nearest(w_,.011*s)
        if h_[0] is not None and h_[1].dot(nr)>.35: v.co=Mi@h_[0]; mv+=1
    decim(lo,7600); lo.data.shade_smooth(); log('finer',lo.name,n0_,len(lo.data.polygons),'on the full model',mv)
def coords(o_): a=np.empty(len(o_.data.vertices)*3); o_.data.vertices.foreach_get('co',a); a=a.reshape(-1,3); M_=np.array(o_.matrix_world); return a@M_[:3,:3].T+M_[:3,3]
for lo,hi,kind,tw in parts: a=lo.data.attributes.new('og','FLOAT_VECTOR','POINT'); a.data.foreach_set('vector',coords(lo).ravel())
def ray(T_,c_,d_,far):
    h_=T_.ray_cast(Vector(c_),Vector(d_),far); return h_[3] if h_[0] is not None else None
HEADS=[p for p in parts if not isinstance(p[1],list) and p[1] not in(9,20,21,22)]
kits=[p[0] for p in parts if (isinstance(p[1],list) or p[1]==22) and p[2]=='head' and ('police' in p[0].name.lower() or 'helmet' in p[0].name.lower())]; log('hats of the kit',[o.name for o in kits])
if kits:
    T_=bvh(kits); n=0
    for lo,hi,kind,tw in HEADS:
        if hi in(6,7): continue
        P_=coords(lo); g=.0030 if hi==10 else .0055
        for j,p_ in enumerate(P_):
            if p_[2]<O[2]-.030*hs: continue
            c_=(0.0,O[1]+.008*hs,float(p_[2])); dx,dy=p_[0],p_[1]-c_[1]; r_=math.hypot(dx,dy)
            if r_<1e-4: continue
            R_=ray(T_,c_,(dx/r_,dy/r_,0),.25)
            if R_ is not None and R_-g<r_<R_+.030*hs: k=(R_-g)/r_; P_[j,0]=dx*k; P_[j,1]=c_[1]+dy*k; n+=1
        lo.data.vertices.foreach_set('co',(np.c_[P_,np.ones(len(P_))]@np.linalg.inv(np.array(lo.matrix_world)).T)[:,:3].ravel()); lo.data.update()
    log('tucked under the cap',n)
if COLL:
    T_=bvh([parts[i][0] for i in COLL]); zN,zH=float(J['neck'][2]),float(J['Head'][2]); yN,yH=float(J['neck'][1]),float(J['Head'][1]); axis=lambda z: yN+(yH-yN)*min(1.3,max(-1.0,(z-zN)/(zH-zN)))
    NA=72; top=np.full(NA,-9.0); Ri=np.zeros(NA)
    for a_ in range(NA):
        t=2*math.pi*a_/NA; d_=(math.cos(t),math.sin(t),0.0); z=zH+.06*s
        while z>zN-.12*s:
            R_=ray(T_,(0.0,axis(z),z),d_,.17*s)
            if R_ is not None: top[a_]=z; Ri[a_]=R_; break
            z-=.004*s
    n=0
    for lo,hi,kind,tw in HEADS:
        P_=coords(lo); g={10:.0030,4:.0062,1:.0062,7:.0055,6:.0055}.get(hi,.0045)*s
        for j,p_ in enumerate(P_):
            z=float(p_[2])
            if z>zH+.11*s: continue
            cy=axis(z); dx,dy=p_[0],p_[1]-cy; r_=math.hypot(dx,dy); a_=int(round(math.atan2(dy,dx)/(2*math.pi)*NA))%NA
            if r_<1e-4 or top[a_]<-5: continue
            if z<=top[a_]:
                R_=ray(T_,(0.0,cy,z),(dx/r_,dy/r_,0),.24*s); lim=None if R_ is None else R_-g
                if lim is not None and hi in(0,1,5): lim=min(lim,Ri[a_]-g-max(0.0,top[a_]-z-.030*s)*.95)
                if lim is not None and hi in(4,10): lim=min(lim,Ri[a_]-g-max(0.0,top[a_]-z-.016*s)*.45)
            else: lim=Ri[a_]-g+(z-top[a_])*1.15 if hi in(4,6,7,10) and z-top[a_]<.06*s and not (hi==10 and kind!='hair') else None
            if lim is not None and r_>lim>.01: k=lim/r_; P_[j,0]=dx*k; P_[j,1]=cy+dy*k; n+=1
        lo.data.vertices.foreach_set('co',(np.c_[P_,np.ones(len(P_))]@np.linalg.inv(np.array(lo.matrix_world)).T)[:,:3].ravel()); lo.data.update()
    log('tucked into the collar',n,'collar top',round(float(top.max()),3),'inner radius',round(float(np.median(Ri[top>-5])),3) if (top>-5).any() else None)
# one mesh, one atlas
def uvs(o):
    for x in bpy.context.selected_objects: x.select_set(False)
    bpy.context.view_layer.objects.active=o; o.hide_viewport=False; o.hide_set(False); o.select_set(True)
    if not o.data.uv_layers:
        o.data.uv_layers.new(name='UVMap'); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.smart_project(angle_limit=math.radians(66),island_margin=.002); bpy.ops.object.mode_set(mode='OBJECT')
    else: o.data.uv_layers[0].name='UVMap'
    while len(o.data.uv_layers)>1: o.data.uv_layers.remove(o.data.uv_layers[-1])
lows=[]
for i,(lo,hi,kind,tw) in enumerate(parts):
    lo.hide_render=False; bpy.context.view_layer.update()
    M=np.array(lo.matrix_world); lo.data.transform(lo.matrix_world); lo.matrix_world.identity(); uvs(lo)
    me=lo.data; n=len(me.vertices); P=np.empty(n*3); me.vertices.foreach_get('co',P); P=P.reshape(-1,3)
    a=me.attributes.new('part','INT','POINT'); a.data.foreach_set('value',np.full(n,i,np.int32)); a=me.attributes.new('fpart','INT','FACE'); a.data.foreach_set('value',np.full(len(me.polygons),i,np.int32))
    # texel density: the uv area follows the surface times its weight
    nl=len(me.loops); uv=np.empty(nl*2); me.uv_layers[0].data.foreach_get('uv',uv); uv=uv.reshape(-1,2); me.calc_loop_triangles(); LT=np.empty(len(me.loop_triangles)*3,np.int32); me.loop_triangles.foreach_get('loops',LT); LT=LT.reshape(-1,3); VT=np.empty(len(me.loop_triangles)*3,np.int32); me.loop_triangles.foreach_get('vertices',VT); VT=VT.reshape(-1,3)
    A3=np.linalg.norm(np.cross(P[VT[:,1]]-P[VT[:,0]],P[VT[:,2]]-P[VT[:,0]]),axis=1).sum(); d1=uv[LT[:,1]]-uv[LT[:,0]]; d2=uv[LT[:,2]]-uv[LT[:,0]]; A2=np.abs(d1[:,0]*d2[:,1]-d1[:,1]*d2[:,0]).sum()
    uv*=math.sqrt(A3/max(A2,1e-12))*tw; uv+=[i*20.0,0]; me.uv_layers[0].data.foreach_set('uv',uv.ravel()); lows.append(lo)
for x in bpy.context.selected_objects: x.select_set(False)
for o in lows: o.select_set(True)
bpy.context.view_layer.objects.active=lows[0]; bpy.ops.object.join(); L=bpy.context.object; L.name='low'
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.pack_islands(margin=.0016,rotate=True,merge_overlap=True,shape_method='CONCAVE'); bpy.ops.object.mode_set(mode='OBJECT'); log('packed')
me=L.data; me.shade_smooth(); 
def arr(me,what,key,n,dt=np.float64): a=np.empty(n,dt); what.foreach_get(key,a); return a
nv=len(me.vertices); P=arr(me,me.vertices,'co',nv*3).reshape(-1,3); part=arr(me,me.attributes['part'].data,'value',nv,np.int32)
me.calc_loop_triangles(); nt=len(me.loop_triangles); LT=arr(me,me.loop_triangles,'loops',nt*3,np.int32).reshape(-1,3); LV=arr(me,me.loops,'vertex_index',len(me.loops),np.int32); LN=arr(me,me.corner_normals,'vector',len(me.loops)*3).reshape(-1,3); UV=arr(me,me.uv_layers[0].data,'uv',len(me.loops)*2).reshape(-1,2)
LKI=[i for i,p in enumerate(parts) if p[1]==10 and not isinstance(p[1],list)]; LKA=arr(me,me.attributes['lk'].data,'vector',nv*3).reshape(-1,3) if LKI else np.zeros((nv,3)); LNV=arr(me,me.attributes['ln'].data,'vector',nv*3).reshape(-1,3) if LKI else None; ISL=np.isin(part,LKI)
if LKI: m_=ISL[LV]; LN[m_]=LNV[LV[m_]]
log('triangles',nt,'uv cover',round(float(np.abs((lambda a,b:a[:,0]*b[:,1]-a[:,1]*b[:,0])(UV[LT[:,1]]-UV[LT[:,0]],UV[LT[:,2]]-UV[LT[:,0]])).sum()/2),3))
tp=part[LV[LT[:,0]]]; order=np.argsort(tp,kind='stable'); LT=LT[order]; tp=tp[order]
col=np.zeros((N,N,3),np.float32); rough=np.full((N,N),.8,np.float32); nor=np.zeros((N,N,3),np.float32); nor[...,2]=1
# the clothes: baked from the full models, the parts moved apart
HI=[i for i,p in enumerate(parts) if isinstance(p[1],list) and p[1]]
if HI:
    off=np.zeros((len(parts),3)); 
    for k,i in enumerate(HI): off[i]=(0,0,4.0*k)
    for i,p in enumerate(parts):
        if i not in HI: off[i]=(50+i*4,0,0)
    PE=P+off[part]; me.vertices.foreach_set('co',PE.ravel()); me.update()
    sc.render.engine='CYCLES'; sc.cycles.samples=1; sc.cycles.use_denoising=False; sc.render.bake.use_selected_to_active=True; sc.render.bake.margin=0; sc.render.bake.cage_extrusion=.012*s; sc.render.bake.max_ray_distance=.030*s; sc.render.bake.use_clear=False
    m=bpy.data.materials.new('bk'); m.use_nodes=True; tn=m.node_tree.nodes.new('ShaderNodeTexImage'); m.node_tree.nodes.active=tn; me.materials.clear(); me.materials.append(m); me.polygons.foreach_set('material_index',np.zeros(len(me.polygons),np.int32))
    for o in bpy.data.objects: o.hide_render=True; o.select_set(False)
    L.hide_render=False
    for i in HI:
        for h in parts[i][1]: h.hide_render=False; h.hide_viewport=False; h.hide_set(False); h.location=Vector(h.location)+Vector(tuple(off[i])); h.select_set(True)
    bpy.context.view_layer.objects.active=L; L.select_set(True); bpy.context.view_layer.update()
    bim={}
    for ty in('DIFFUSE','ROUGHNESS','NORMAL','AO'):
        n2=N if ty!='AO' else N//2; im=bpy.data.images.new(ty,n2,n2,alpha=True,float_buffer=True); im.colorspace_settings.name='Non-Color'; im.generated_color=(0,0,0,0); tn.image=im
        if ty=='DIFFUSE': sc.render.bake.use_pass_direct=False; sc.render.bake.use_pass_indirect=False; sc.render.bake.use_pass_color=True
        sc.cycles.samples=8 if ty=='AO' else 1; bpy.ops.object.bake(type=ty); a=np.empty(n2*n2*4,np.float32); im.pixels.foreach_get(a); bim[ty]=a.reshape(n2,n2,4); log('baked',ty)
    me.vertices.foreach_set('co',P.ravel()); me.update()
    ok=bim['NORMAL'][...,3]>.5; ao=np.repeat(np.repeat(bim['AO'][...,0],2,0),2,1); aok=np.repeat(np.repeat(bim['AO'][...,3],2,0),2,1)>.5; ao=np.where(aok,ao,1)
    nz=bim['NORMAL'][...,2]*2-1; bad=ok&aok&((ao<.16)|(nz<.12)); from scipy import ndimage as ND0; bad=ND0.binary_dilation(ND0.binary_opening(bad,iterations=1),iterations=4); log('texels inside a fold, filled from beside',int((bad&ok).sum())); ok&=~bad
    col[ok]=bim['DIFFUSE'][ok][:,:3]*(.45+.55*np.clip(ao[ok]*1.05,0,1))[:,None]; rough[ok]=bim['ROUGHNESS'][ok][:,0]; nn=bim['NORMAL'][...,:3]*2-1; nn/=np.maximum(np.linalg.norm(nn,axis=2,keepdims=True),1e-6); nor[ok]=nn[ok]
else: ok=np.zeros((N,N),bool)
# head, hair, hats: from the field
tid=np.full((N,N),-1,np.int32); bar=np.zeros((N,N,3)); PT.raster(UV,LT.astype(np.int64),N,tid,bar); log('raster',round(float((tid>=0).mean()),3))
FP=inn(arr(me,me.attributes['og'].data,'vector',nv*3).reshape(-1,3)); FP[ISL]=LKA[ISL]; FPL=FP[LV]; FN=np.stack([LN[:,0],-LN[:,1],LN[:,2]],1); C=np.zeros(18); C[0:3]=c['skinc']; C[3:6]=c['hair']; C[6]=c.get('stubble',0); C[7]=c.get('freckles',0); C[8]=0; C[9]=c.get('makeup',0); C[10]=c.get('grey',0)
# (the field's frame is mirrored against Blender's: x, -y, z. The painter works in one handedness, so the across-direction is turned back below)
for i,(lo,hi,kind,tw) in enumerate(parts):
    if isinstance(hi,list): continue
    a=int(np.searchsorted(tp,i)); b=int(np.searchsorted(tp,i,side='right')); e=[x for x in c['extra'] if x[0]==hi]; p=np.array(e[0][1:] if e else (0,0,0),float)
    hc=c.get('col',{}).get(hi)
    if hc: C[11:14]=hc[0]; C[14]=1 if len(hc)>1 else 0; C[15:18]=hc[1] if len(hc)>1 else hc[0]
    if hi in(20,21,22):
        o_=np.zeros((N,N,3)); g_=np.zeros((N,N,3)); h_=np.ones((N,N)); r_=np.zeros((N,N,3)); OG=arr(me,me.attributes['og'].data,'vector',nv*3).reshape(-1,3)[LV]/s
        RC.texels(tid,bar,a,b,LT.astype(np.int64),FPL if hi==22 else OG,FN if hi==22 else LN,UV,hi,rq,rT,np.array([1.0 if c['race'].get('bar') else 0.,0,0,0]),o_,g_,h_,r_); m_=(tid>=a)&(tid<b); X_=o_[m_]; N_=g_[m_]
        c_,q_=RC.paint_suit(X_,rq,c['race']) if hi==20 else RC.paint_bib(X_,rq,c['race'],N_) if hi==21 else RC.paint_helm(X_,c['race'],N_)
        col[m_]=c_*h_[m_][:,None]; rough[m_]=q_; nor[m_]=r_[m_]; log('race piece painted',hi,int(m_.sum())); continue
    PT.fill(tid,bar,a,b,LT.astype(np.int64),FPL,FN,UV,hi,q,p,C,col,rough,nor,np.array([ex_,ef,er,*c['eye']])); log('painted',lo.name if False else kind,hi)
fok=np.zeros((N,N),bool); 
for i,x in enumerate(parts):
    if not isinstance(x[1],list): a=int(np.searchsorted(tp,i)); b=int(np.searchsorted(tp,i,side='right')); fok|=(tid>=a)&(tid<b)
ok|=fok
# (a garment's texels without a hit: from the same garment, never from the neighbour in the atlas)
from scipy import ndimage as ND
for i in HI:
    a=int(np.searchsorted(tp,i)); b=int(np.searchsorted(tp,i,side='right')); mk=(tid>=a)&(tid<b); mi=mk&~ok
    if mi.any() and (mk&ok).any(): ix=ND.distance_transform_edt(~(mk&ok),return_distances=False,return_indices=True); y_,x_=ix[0][mi],ix[1][mi]; col[mi]=col[y_,x_]; rough[mi]=rough[y_,x_]; nor[mi]=nor[y_,x_]; ok|=mi
if c.get('miss') is not False: log('texels of clothes without a hit',int(((tid>=0)&~ok).sum()))
# the officer's back panel: its lettering
if name=='police_officer':
    from PIL import Image as IM, ImageDraw as ID, ImageFont as IF
    y_,x_=np.where((tid>=0)&np.isin(np.where(tid>=0,tp[np.maximum(tid,0)],-1),list(JACK))); t_=tid[y_,x_]; b_=bar[y_,x_]; X_=(P[LV[LT[t_]]]*b_[...,None]).sum(1); N_=(LN[LT[t_]]*b_[...,None]).sum(1)
    w_=(col[y_,x_].min(1)>.35)&(N_[:,1]>.45)&(X_[:,2]>J['neck'][2]-.32)&(np.abs(X_[:,0])<.20*s); mid=w_&(np.abs(X_[:,0])<.05*s)
    zs=np.sort(X_[mid,2])[::-1]; z0=zs[max(3,len(zs)//500)]; zs=zs[zs<=z0]; g_=np.where(np.diff(zs)<-.008)[0]; z1=zs[g_[0]] if len(g_) else zs[-1]; h_=z0-z1; pan=w_&(X_[:,2]<z0-.25*h_)&(X_[:,2]>z1+.25*h_); xa,xb=np.percentile(X_[pan,0],[1,99]); log('back panel',round(xa,3),round(xb,3),round(z1,3),round(z0,3))
    asp=(xb-xa)/(z0-z1); im=IM.new('L',(int(400*asp),400),0); d_=ID.Draw(im); fz=330; F_=IF.truetype('/home/user/ski-legacy/native/data/fonts/barlow-condensed-700.ttf',fz)
    while d_.textlength('POLICE',font=F_)>im.width*.86: fz-=6; F_=IF.truetype('/home/user/ski-legacy/native/data/fonts/barlow-condensed-700.ttf',fz)
    d_.text((im.width/2,im.height/2),'POLICE',font=F_,fill=255,anchor='mm'); M_=np.asarray(im).astype(np.float32)/255
    in_=(N_[:,1]>.2)&(X_[:,0]>xa)&(X_[:,0]<xb)&(X_[:,2]>z1)&(X_[:,2]<z0); u_=(xb-X_[in_,0])/(xb-xa); v_=(z0-X_[in_,2])/(z0-z1)   # (seen from behind his right hand is on the right)
    k_=ND.map_coordinates(M_,[v_*(M_.shape[0]-1),u_*(M_.shape[1]-1)],order=1)[:,None]; yy,xx=y_[in_],x_[in_]; col[yy,xx]=col[yy,xx]*(1-k_)+np.array([.010,.022,.055])*k_
# the parka: scraps of the hood's fur trim caught on the cloth take the cloth's own colour
if name=='fan_elder':
    jm=(tid>=0)&np.isin(np.where(tid>=0,tp[np.maximum(tid,0)],-1),list(JACK)); med=np.median(col[jm],0); bad_=jm&(col[...,0]>col[...,1]*1.08)&(col[...,0]>.03); bad_=ND.binary_dilation(bad_,iterations=5)&jm; good=jm&~bad_
    ix=ND.distance_transform_edt(~good,return_distances=False,return_indices=True); y_,x_=ix[0][bad_],ix[1][bad_]; col[bad_]=col[y_,x_]*.4+med*.6; rough[bad_]=rough[y_,x_]; log('fur scraps painted over',int(bad_.sum()))
# grow the colours over the gaps
from scipy import ndimage as ND
ix=ND.distance_transform_edt(~ok,return_distances=False,return_indices=True); col=col[ix[0],ix[1]]; rough=rough[ix[0],ix[1]]; nor=nor[ix[0],ix[1]]
from PIL import Image
sr=lambda a: np.where(a<=.0031308,a*12.92,1.055*np.clip(a,1e-6,None)**(1/2.4)-.055)
def webp(a,ql): b=io.BytesIO(); Image.fromarray((np.clip(a,0,1)*255+.5).astype(np.uint8)[::-1]).save(b,'WEBP',quality=ql,method=4); return b.getvalue()
orm=np.stack([np.ones_like(rough),rough,np.zeros_like(rough)],2)[::2,::2]
imgs=[(webp(sr(col),90),'image/webp'),(webp(nor*.5+.5,88),'image/webp'),(webp(orm,80),'image/webp')]; log('images',[len(i[0]) for i in imgs])
# weights
E=arr(me,me.edges,'vertices',len(me.edges)*2,np.int32).reshape(-1,2); WW=np.zeros((nv,len(K.NAMES)))
for i,(lo,hi,kind,tw) in enumerate(parts):
    m=part==i
    if not m.any(): continue
    if kind in('foot','footski','hand'):
        for sd,f in(('L',P[:,0]>=0),('R',P[:,0]<0)):
            mm=m&f
            if mm.any(): WW[mm]=K.weights(P[mm],J,'foot'+sd+('ski' if kind=='footski' else '') if kind!='hand' else 'hand'+sd)
    else: WW[m]=K.weights(P[m],J,kind)
body=np.isin(part,[i for i,p in enumerate(parts) if p[2] in('body','coat','neck')]); WS=K.smooth_w(WW,P,E,4,.5); WW=np.where(body[:,None],WS,WW)
# detail steps
def corners(o,vc=None):
    me=o.data; me.calc_loop_triangles(); nt=len(me.loop_triangles); LT=arr(me,me.loop_triangles,'loops',nt*3,np.int32).reshape(-1,3); LV=arr(me,me.loops,'vertex_index',len(me.loops),np.int32); LN=arr(me,me.corner_normals,'vector',len(me.loops)*3).reshape(-1,3) if vc is None else vc; UV=arr(me,me.uv_layers[0].data,'uv',len(me.loops)*2).reshape(-1,2); P=arr(me,me.vertices,'co',len(me.vertices)*3).reshape(-1,3)
    key=np.c_[LV,np.round(UV*8192).astype(np.int64),np.round(LN*200).astype(np.int64)]; _,fi,inv=np.unique(key,axis=0,return_index=True,return_inverse=True); inv=inv.ravel()
    return P[LV[fi]],LN[fi],UV[fi],LV[fi],inv[LT]
from scipy.spatial import cKDTree
tree=cKDTree(P); prims=[]
Pn,Nn,Un,Vn,In=corners(L,LN); KM=np.array([1.0 if x[2] in('body','coat') and i in JACK else 0.0 for i,x in enumerate(parts)])[part]; prims.append(dict(P=Pn,N=Nn,UV=Un,W=WW[Vn],I=In,M=KM[Vn],mat=0))
for tri,vc in((4600,0),(1050,1)):
    D=L.copy(); D.data=L.data.copy(); sc.collection.objects.link(D)
    if LKI:   # (the far steps without the locks)
        bm=bmesh.new(); bm.from_mesh(D.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm,geom=[bm.verts[i_] for i_ in np.where(ISL)[0]],context='VERTS'); bm.to_mesh(D.data); bm.free()
    if vc:
        bm=bmesh.new(); bm.from_mesh(D.data); bmesh.ops.remove_doubles(bm,verts=bm.verts,dist=.0016*s); bm.to_mesh(D.data); bm.free()
    decim(D,tri); D.data.shade_smooth(); p_,n_,u_,v_,i_=corners(D); j=tree.query(p_)[1]; d=dict(P=p_,N=n_,UV=u_,W=WW[j],I=i_,M=KM[j],mat=0)
    if vc:
        uy=np.clip((u_*N).astype(int),0,N-1); bl=np.stack([ND.uniform_filter(col[...,k_],24) for k_ in range(3)],2); 
        # (colour of the nearest near-model corner: its own uv is safe)
        cn=np.zeros((nv,3)); cc=np.zeros(nv); uu=np.clip((UV*N).astype(int),0,N-1); np.add.at(cn,LV,bl[uu[:,1],uu[:,0]]); np.add.at(cc,LV,1); cn/=np.maximum(cc,1)[:,None]
        P1=arr(D.data,D.data.vertices,'co',len(D.data.vertices)*3).reshape(-1,3); N1=arr(D.data,D.data.vertex_normals,'vector',len(D.data.vertices)*3).reshape(-1,3); T1=arr(D.data,D.data.loop_triangles,'vertices',len(D.data.loop_triangles)*3,np.int32).reshape(-1,3); j=tree.query(P1,k=6)[1]; d=dict(P=P1,N=N1,UV=None,C=cn[j].mean(1),W=WW[j[:,0]],I=T1,M=KM[j[:,0]],mat=1)
    prims.append(d); log('step',len(d['I']))
if c.get('race'):
    # the start number: a cloth patch lying on the bib's white field, front and back; one on the near body, one on the middle step (primitives 3 and 4, material 'number')
    def number_on(P_,I_,off):
        from mathutils.bvhtree import BVHTree as BT
        T2=BT.FromPolygons([tuple(v) for v in P_],[tuple(int(k) for k in t) for t in I_]); PP=[];NN=[];UU=[];II=[]
        for back in (0,1):
            sg=1. if back else -1.; zc=(1.155 if back else 1.128)+rq[21]*.8; w,h=.235,.215 if back else .205; nx,nz=14,12; b0=len(PP)
            for j in range(nz+1):
                for i in range(nx+1):
                    u,v=i/nx,j/nz; x=(u-.5)*w*(-1 if back else 1); z=zc+(.5-v)*h; H=T2.ray_cast(Vector((x*s,sg*.6,z*s)),Vector((0,-sg,0))); y=H[0].y if H[0] is not None else sg*.12
                    PP.append((x*s,y,z*s)); UU.append((u,1-v))
            for j in range(nz):
                for i in range(nx): k=b0+j*(nx+1)+i; II+=[(k,k+nx+1,k+1),(k+1,k+nx+1,k+nx+2)]
            Q=np.array(PP[b0:]).reshape(nz+1,nx+1,3); du=np.gradient(Q,axis=1); dv=np.gradient(Q,axis=0); n=np.cross(dv,du); n/=np.linalg.norm(n,axis=2,keepdims=True); n*=np.sign(n[...,1:2]*sg); Q=Q+n*off
            for r in range(3): n[1:-1,1:-1]=(n[1:-1,1:-1]*2+n[:-2,1:-1]+n[2:,1:-1]+n[1:-1,:-2]+n[1:-1,2:])/6
            n/=np.linalg.norm(n,axis=2,keepdims=True); PP[b0:]=[tuple(v) for v in Q.reshape(-1,3)]; NN+=[tuple(v) for v in n.reshape(-1,3)]
        PP=np.array(PP); bm_=np.where(np.array([i for i,x in enumerate(parts) if x[1]==21])[:1]==part[:,None])[0]; d_,j_=cKDTree(P[bm_]).query(PP,k=4); k_=1/np.maximum(d_,.002); k_/=k_.sum(1,keepdims=True)
        return dict(P=PP,N=np.array(NN),UV=np.array(UU),W=(WW[bm_[j_]]*k_[...,None]).sum(1),I=np.array(II),mat=2)
    prims.append(number_on(prims[0]['P'],prims[0]['I'],.0028)); prims.append(number_on(prims[1]['P'],prims[1]['I'],.006)); log('start number',[len(p['I']) for p in prims])
mats=[{'name':'person','pbrMetallicRoughness':{'baseColorTexture':{'index':0},'metallicRoughnessTexture':{'index':2},'metallicFactor':0.0,'roughnessFactor':1.0},'normalTexture':{'index':1}},{'name':'far','pbrMetallicRoughness':{'metallicFactor':0.0,'roughnessFactor':.85}}]
if c.get('race'): mats.append({'name':'number','pbrMetallicRoughness':{'baseColorFactor':[.70,.70,.68,1],'metallicFactor':0.0,'roughnessFactor':.60}})
R0=K.oldrest(HERE+'/../../../public/models/skier_red_rigged.glb'); out_=W+'/'+name+'.glb'; K.write(out_,J,R0,prims,imgs,mats); log('wrote',out_,os.path.getsize(out_),'tris',[len(p['I']) for p in prims])
np.savez(W+'/'+name+'.npz',P=Pn,N=Nn,UV=Un,W=WW[Vn],I=In,J=np.array([J[n] for n in K.NAMES])); Image.fromarray((np.clip(sr(col),0,1)*255).astype(np.uint8)[::-1]).save(W+'/'+name+'_base.png'); Image.fromarray(((nor*.5+.5)*255).astype(np.uint8)[::-1]).save(W+'/'+name+'_nor.png')
Image.fromarray((np.clip(rough,0,1)*255).astype(np.uint8)[::-1]).save(W+'/'+name+'_rough.png')

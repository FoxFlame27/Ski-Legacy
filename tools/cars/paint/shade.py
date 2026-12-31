# how open every corner of a car model stands (1: free, 0: deep in a gap), for its normals' length:
#   shade.py <plain.glb> <fit name> <out.bin>     out: float32 for every corner, primitive after primitive (mesh by mesh, as the file lists them)
import os
HERE=os.path.dirname(os.path.abspath(__file__))+'/'; WORK=os.environ.get('CARS_WORK','.').rstrip('/')+'/'   # (paint.sh)
import sys,json,time,numpy as np
sys.path[:0]=[HERE]
from mats import load,acc,nodem
import embreex.rtcore_scene as rs, embreex.rtcore as rc
from embreex.mesh_construction import TriangleMesh
path,car,out=sys.argv[1:4]; t0=time.time()
fits=json.load(open(HERE+'fits.json')); F=fits[car]; fit=np.array(F['fit'],float).reshape(4,4).T
glass={g['i'] for g in F.get('glass',[])}
j,b=load(path)
inst={}                      # mesh -> its places (a mesh used twice is baked at its first place)
def walk(i,P):
    n=j['nodes'][i]; M=P@nodem(n)
    if 'mesh' in n and n.get('name') not in set(F.get('hide',[])): inst.setdefault(n['mesh'],[]).append(M)
    for c in n.get('children',[]): walk(c,M)
for r in j['scenes'][j.get('scene',0)]['nodes']: walk(r,np.eye(4))
P=[]   # (mesh, prim, V world, N world, F, material, skip)
for mi,m in enumerate(j['meshes']):
    for k,p in enumerate(m['primitives']):
        v=acc(j,b,p['attributes']['POSITION']); n=acc(j,b,p['attributes']['NORMAL']) if 'NORMAL' in p['attributes'] else None
        f=acc(j,b,p['indices']).reshape(-1,3).astype(np.int64) if 'indices' in p else np.arange(len(v)).reshape(-1,3)
        for q,M in enumerate(inst.get(mi,[])):
            M=fit@M; A=M[:3,:3]; w=(A@v.T).T+M[:3,3]
            if n is None: nn=np.zeros_like(w)
            else:
                nn=(np.linalg.inv(A).T@n.T).T; nn/=np.maximum(1e-9,np.linalg.norm(nn,axis=1))[:,None]
                if np.linalg.det(A)<0: pass
            P.append([mi,k,w,nn,f,p.get('material',-1),q])
        if mi not in inst: P.append([mi,k,None,None,None,p.get('material',-1),0])
mats=j['materials']
def isglass(m): return m>=0 and (m in glass or 'glass' in mats[m]['name'].lower() and mats[m].get('alphaMode','OPAQUE')!='OPAQUE' or mats[m].get('alphaMode')=='BLEND')
# the wheels turn: shaded by themselves alone (their cylinders: comp.py)
W=json.load(open(HERE+'wheels.json')).get(car,[])
def wheel(p):
    c=p.mean(0); lo,hi=p.min(0),p.max(0)
    for k,(x,y,z,r,w) in enumerate(W):
        if abs(c[0]-x)<w and np.hypot(c[1]-y,c[2]-z)<r and max(hi[1]-lo[1],hi[2]-lo[2])<2.1*r: return k
    return -1
S=F.get('steer') or {}
T=[];Tw=[[] for _ in W]; tag=[]
for q in P:
    if q[2] is None: tag.append(None); continue
    tri=q[2][q[4]]; t=np.full(len(tri),-1)
    if W:
        c=tri.mean(1)
        for k,(x,y,z,r,w) in enumerate(W): t[(np.abs(c[:,0]-x)<w)&(np.hypot(c[:,1]-y,c[:,2]-z)<r)]=k
    tag.append(t)
    if isglass(q[5]): continue
    T.append(tri)
    for k in range(len(W)): Tw[k].append(tri[t==k])
def scene(tris):
    s=rs.EmbreeScene(rc.EmbreeDevice()); TriangleMesh(s,np.concatenate(tris).astype(np.float32)); return s
full=scene(T); own=[scene(x) if sum(map(len,x)) else None for x in Tw]
rng=np.random.default_rng(3); K=72
u=(np.arange(K)+.5)/K; a=np.arange(K)*2.399963; r=np.sqrt(u); D=np.stack([r*np.cos(a),r*np.sin(a),np.sqrt(1-u)],1)   # cosine-weighted
def bake(sc,V,N,far):
    o=np.zeros(len(V)); up=np.where(np.abs(N[:,1:2])<0.9,np.array([[0,1.,0]]),np.array([[1.,0,0]])); X=np.cross(up,N); X/=np.maximum(1e-9,np.linalg.norm(X,axis=1))[:,None]; Y=np.cross(N,X)
    for s in range(0,len(V),20000):
        e=slice(s,min(len(V),s+20000)); n=e.stop-s; th=rng.random(n)*6.2832; c,q=np.cos(th),np.sin(th)
        d0=D[None,:,0]*c[:,None]-D[None,:,1]*q[:,None]; d1=D[None,:,0]*q[:,None]+D[None,:,1]*c[:,None]
        d=(X[e][:,None]*d0[...,None]+Y[e][:,None]*d1[...,None]+N[e][:,None]*D[None,:,2,None]).reshape(-1,3).astype(np.float32)
        org=np.repeat(V[e]+N[e]*0.0012,K,0).astype(np.float32)
        h=sc.run(org,d,query='DISTANCE',dists=np.full(len(d),far,np.float32))
        k=np.clip(h/far,0,1); k=np.where(h>=far*0.999,1,k*k)      # (what stands near shuts out more than what stands far)
        o[e]=k.reshape(n,K).mean(1)
    return o
res={}
for q,t in zip(P,tag):
    mi,k=q[0],q[1]
    if q[2] is None: res.setdefault((mi,k),None); continue
    if q[6]: continue
    V,N,f=q[2],q[3],q[4]; o=np.ones(len(V))
    if not isglass(q[5]) and len(f):
        vt=np.full(len(V),-1); vt[f.ravel()]=np.repeat(t,3)
        for w in np.unique(vt):
            m=vt==w
            sc=full if w<0 or own[w] is None else own[w]
            o[m]=bake(sc,V[m],N[m],0.45 if w<0 else 0.12)
    res[(mi,k)]=o
buf=[]; 
for mi,m in enumerate(j['meshes']):
    for k,p in enumerate(m['primitives']):
        o=res.get((mi,k)); n=j['accessors'][p['attributes']['POSITION']]['count']; buf.append(np.ones(n) if o is None else o)
A=np.concatenate(buf).astype(np.float32); A.tofile(out)
print(car,'corners',len(A),'dark (<0.3) %.1f%%'%(100*(A<.3).mean()),'mean %.2f'%A.mean(),'%.0f s'%(time.time()-t0))

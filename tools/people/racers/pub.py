# pub.py <name> <out.glb> : finishing touches on a made person and packing for the game: fingers relaxed, jacket cloth less shiny, the far copy's own colours, both sides drawn, small pictures, meshopt
import sys,json,struct,io,subprocess,os,shutil; HERE=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,HERE)
import numpy as np; from PIL import Image; from scipy.spatial import cKDTree; from scipy import ndimage as ND
import paint as PT, skel as K; from cast import CAST
W=os.environ.get('OUT',os.path.dirname(os.path.abspath(__file__))+'/out')+'/'; n,o=sys.argv[1:3]; a=W+'ch/'+n+'.glb'; c=CAST[n]
D=open(a,'rb').read(); jl=struct.unpack_from('<I',D,12)[0]; G=json.loads(D[20:20+jl]); B=D[20+jl+8:]; V=[B[v.get('byteOffset',0):v.get('byteOffset',0)+v['byteLength']] for v in G['bufferViews']]
DT={5126:np.float32,5121:np.uint8,5125:np.uint32,5123:np.uint16}; NC={'VEC2':2,'VEC3':3,'VEC4':4,'SCALAR':1,'MAT4':16}
def get(i): A=G['accessors'][i]; return np.frombuffer(V[A['bufferView']],DT[A['componentType']]).reshape(A['count'],NC[A['type']]).copy()
def put(i,x):
    A=G['accessors'][i]; V[A['bufferView']]=x.astype(DT[A['componentType']]).tobytes()
    if 'min' in A: A['min']=[float(v) for v in x.min(0)]; A['max']=[float(v) for v in x.max(0)]
sst=lambda a,b,x: (lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
prim=G['meshes'][0]['primitives']; Z=np.load(W+'ch/'+n+'.npz'); J=np.stack([Z['J'][:,0],Z['J'][:,2],-Z['J'][:,1]],1); IX={k:i for i,k in enumerate(K.NAMES)}
# ---- the fingers: from flat and spread to relaxed
wear=[w[0] for w in c['wear']]; hands=[w for w in c['wear'] if w[0] in('build_hand','build_glove','build_mitten','build_scrubs')]; grip=c['B'].get('grip') and any(w[0]=='build_glove' for w in c['wear'])
if hands and not grip:
    mit='build_mitten' in wear
    for sd in('Left','Right'):
        O=J[IX[sd+'Hand']]; ref=None
        for p in prim:
            at=p['attributes']; P=get(at['POSITION']).astype(float); N=get(at['NORMAL']).astype(float); jj=get(at['JOINTS_0']); ww=get(at['WEIGHTS_0'])/255.; w=(ww*(jj==IX[sd+'Hand'])).sum(1); m=w>.85
            if m.sum()<8: continue
            if ref is None:
                Q=P[m]-O; far=Q[np.argsort(-(Q**2).sum(1))[:max(8,m.sum()//12)]].mean(0); d=far/np.linalg.norm(far); L=(Q@d).max(); tip=Q[(Q@d)>.55*L]; tip=tip-tip.mean(0); tip=tip-np.outer(tip@d,d); u,s_,vt=np.linalg.svd(tip,full_matrices=False); lat=vt[0]; nn=np.cross(d,lat); nn/=np.linalg.norm(nn)
                sx=np.sign(O[0]); nn*=np.sign(nn@np.array([-sx,-1,0])) or 1; lat=np.cross(nn,d); lat*=np.sign(lat[2]) or 1; mid=(Q@lat)[(Q@d)>.55*L]; mid=(mid.min()+mid.max())/2; h0=np.median((Q@nn)[(Q@d)>.55*L]); ref=1; print(sd,'hand length',round(L,3),'palm',nn.round(2),'spread',round(float(np.ptp(tip@vt[0])),3))
            Q=P[m]-O; t=Q@d; l=Q@lat; h=Q@nn; nd,nl,nh=N[m]@d,N[m]@lat,N[m]@nn; t0=.47*L; l=mid+(l-mid)*(1-(.10 if mit else .24)*sst(t0,t0+.4*L,t))
            th=(l-mid>.27*L)&(t<.72*L) if not mit else np.zeros(len(t),bool); h=h+np.where(th,(l-mid-.27*L)*.55,0)
            ka=(.75 if mit else 1.15)/(.53*L)*(1-.9*np.clip((l-mid)/L,-.3,.3)); ar=np.maximum(t-t0,0); q=ka*ar; r=1/ka; hh=h-h0
            t2=np.where(t>t0,t0+(r-hh)*np.sin(q),t); h2=np.where(t>t0,h0+r-(r-hh)*np.cos(q),h); nd2=nd*np.cos(q)-nh*np.sin(q); nh2=nd*np.sin(q)+nh*np.cos(q)
            P[m]=O+np.outer(t2,d)+np.outer(l,lat)+np.outer(h2,nn); N[m]=np.outer(nd2,d)+np.outer(nl,lat)+np.outer(nh2,nn); put(at['POSITION'],P); put(at['NORMAL'],N)
# ---- pictures
def imv(i): return G['images'][G['textures'][i]['source']]['bufferView']
mt=G['materials'][0]; bB,bN,bR=imv(mt['pbrMetallicRoughness']['baseColorTexture']['index']),imv(mt['normalTexture']['index']),imv(mt['pbrMetallicRoughness']['metallicRoughnessTexture']['index'])
op=lambda b: np.asarray(Image.open(io.BytesIO(V[b])).convert('RGB'))
def sv(x,q): b=io.BytesIO(); Image.fromarray(x.astype(np.uint8)).save(b,'WEBP',quality=q,method=5); return b.getvalue()
at=prim[0]['attributes']; UV=get(at['TEXCOORD_0']).astype(float); MK=get(at['TEXCOORD_1'])[:,0]; I=get(prim[0]['indices']).reshape(-1,3).astype(np.int64)
jj=get(at['JOINTS_0']); ww=get(at['WEIGHTS_0']); dj=jj[np.arange(len(jj)),ww.argmax(1)]; CL=~np.isin(dj,[IX[k] for k in K.NAMES if any(w in k for w in('Head','neck','Hand','Foot','Toe'))])   # (cloth: all but head, hands and shoes)
R=op(bR).astype(np.float32).copy(); N0=R.shape[0]; tid=np.full((N0,N0),-1,np.int32); bar=np.zeros((N0,N0,3)); PT.raster(UV,I[CL[I].all(1)],N0,tid,bar); g=R[...,1]/255; jk=ND.binary_dilation(tid>=0,iterations=3)&(g>.28)&(g<.70); g=np.where(jk,.58+(g-.28)*.36,g); R[...,1]=g*255; V[bR]=sv(R,82)
V[bN]=sv(op(bN),78)
# ---- the far copy's colours: of the near model's outermost corner beside it, looking the same way
s2l=lambda q: np.where(q<=.04045,q/12.92,((q+.055)/1.055)**2.4); bs=s2l(op(bB).astype(np.float32)/255); bl=np.stack([ND.uniform_filter(bs[...,k],13) for k in range(3)],2); T=bl.shape[0]
P0,Nn=get(at['POSITION']).astype(float),get(at['NORMAL']).astype(float); cn=bl[np.clip((UV[:,1]*T).astype(int),0,T-1),np.clip((UV[:,0]*T).astype(int),0,T-1)]; tr=cKDTree(P0)
for p in prim:
    a2=p['attributes']
    if 'COLOR_0' not in a2: continue
    P=get(a2['POSITION']).astype(float); N=get(a2['NORMAL']).astype(float); C=get(a2['COLOR_0']); dd,j=tr.query(P,k=40); of=((P0[j]-P[:,None])*N[:,None]).sum(2); al=(Nn[j]*N[:,None]).sum(2); sc=of*1.0-dd*.35-np.where(al>.35,0,.05); k=np.argsort(-sc,axis=1)[:,:5]; C[:,:3]=np.take_along_axis(cn[j],k[...,None],1).mean(1); put(a2['COLOR_0'],C)
for m in G['materials']: m['doubleSided']=True
# ---- packed
out=b''
for v,d in zip(G['bufferViews'],V): out+=b'\0'*(-len(out)%4); v['byteOffset']=len(out); v['byteLength']=len(d); out+=d
out+=b'\0'*(-len(out)%4); G['buffers'][0]['byteLength']=len(out)
G['extensionsUsed']=['EXT_texture_webp']; G['extensionsRequired']=['EXT_texture_webp']
for t in G['textures']:
    if 'source' in t: t['extensions']={'EXT_texture_webp':{'source':t.pop('source')}}
JS=json.dumps(G,separators=(',',':')).encode(); JS+=b' '*(-len(JS)%4); t=W+'tmp_%d.glb'%os.getpid()
open(t,'wb').write(struct.pack('<III',0x46546C67,2,12+8+len(JS)+8+len(out))+struct.pack('<II',len(JS),0x4E4F534A)+JS+struct.pack('<II',len(out),0x004E4942)+out)
if len(sys.argv)>3: shutil.copy(t,sys.argv[3])
subprocess.run(['nice',HERE+'/../../../node_modules/.bin/gltf-transform','meshopt',t,t+'.o.glb','--quantize-normal','12'],check=True,stdout=subprocess.DEVNULL)
if os.path.lexists(o): os.remove(o)
shutil.move(t+'.o.glb',o); os.remove(t); print(o,os.path.getsize(o))

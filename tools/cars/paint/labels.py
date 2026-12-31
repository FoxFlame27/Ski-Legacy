# which material every triangle of a car's model should really have: labels.py <car> -> paint/lab_<car>.bin (a byte a triangle, mesh by mesh,
# primitive by primitive: 255 stays, else a place in the list of paint/lab_<car>.json), from what is seen outside and inside (vis.py)
import os
HERE=os.path.dirname(os.path.abspath(__file__))+'/'; WORK=os.environ.get('CARS_WORK','.').rstrip('/')+'/'   # (paint.sh)
import sys,json,io,numpy as np
sys.path.insert(0,HERE)
from mats import load,acc,nodem
from PIL import Image
S=WORK
car=sys.argv[1]; D=np.load(S+'paint/%s.npz'%car); V,N,mat,part,o,i=D['V'],D['N'],D['mat'],D['part'],D['out'],D['ins']
j,b=load(S+'plain/%s.glb'%car); order=[]      # part -> (mesh, primitive, its corner list)
def walk(k):
    n=j['nodes'][k]
    if 'mesh' in n:
        for q,p in enumerate(j['meshes'][n['mesh']]['primitives']): order.append((n['mesh'],q,p))
    for c in n.get('children',[]): walk(c)
for r in j['scenes'][j.get('scene',0)]['nodes']: walk(r)
c=V.mean(1); ax=np.abs(c[:,0]); y,z=c[:,1],c[:,2]
out=o.max(1); ins=i.max(1); L=np.full(len(V),255,np.uint8); T=[]
def target(**k): T.append(k); return len(T)-1
def uvs():
    U=np.full((len(V),2),np.nan); at=0
    for (m,q,p) in order:
        n=j['accessors'][p['indices']]['count']//3 if 'indices' in p else j['accessors'][p['attributes']['POSITION']]['count']//3
        if 'TEXCOORD_0' in p['attributes']:
            u=acc(j,b,p['attributes']['TEXCOORD_0']); f=acc(j,b,p['indices']).reshape(-1,3).astype(np.int64) if 'indices' in p else np.arange(n*3).reshape(-1,3)
            U[at:at+n]=u[f].mean(1)
        at+=n
    return U
def picture(m):
    t=j['materials'][m]['pbrMetallicRoughness']['baseColorTexture']['index']; t=j['textures'][t]; k=t.get('source',t.get('extensions',{}).get('EXT_texture_webp',{}).get('source')); v=j['bufferViews'][j['images'][k]['bufferView']]
    return np.asarray(Image.open(io.BytesIO(b[v.get('byteOffset',0):v.get('byteOffset',0)+v['byteLength']])).convert('RGB')).astype(int)
def colour(m):
    U=uvs(); I=picture(m); u=U-np.floor(U); h,w=I.shape[:2]; q=mat==m; r=np.zeros((len(V),3),int); r[q]=I[np.minimum(h-1,(u[q,1]*h).astype(int)),np.minimum(w-1,(u[q,0]*w).astype(int))]; return r
PAINT=dict(name='CarPaint',m=0.62,r=0.26,coat=1.0)
if car in ('car_audi_rs6_full','car_audi_rs6'):
    t=target(use=21); q=np.isin(mat,(34,35))&(out>=ins); L[q]=t
elif car in ('car_vw_golf_gti_full','car_vw_golf_gti'):
    t=target(use=0); q=(mat==38)&(out>ins); L[q]=t
elif car=='car_lamborghini_huracan':
    t=target(**PAINT,c=[0.870,0.069,0.0009]); L[np.isin(mat,(26,33,34))]=t
elif car=='car_mercedes_gls':
    t=target(**PAINT,c=[0.62,0.63,0.64])
    for m in (6,10,11,13): L[(mat==m)&(colour(m).min(1)>246)]=t
elif car=='car_toyota_gr_yaris':
    t=target(**PAINT,c=[0.66,0.66,0.66]); L[mat==23]=t
elif car=='car_porsche_taycan':
    # one picture for the whole outside, the body plain red in it with its painted shading: those triangles become paint, the shading a grey
    # picture under it. Not the rear light's strips, the crest, the red weave
    m=5; I=picture(m); h,w=I.shape[:2]; at=0; body=np.zeros(len(V),bool); share=np.zeros(len(V))
    B=np.array([(a,b_,1-a-b_) for a in (.05,.2,.35,.5,.65,.8) for b_ in (.05,.2,.35,.5,.65,.8) if a+b_<=.96])
    not_=[(50,0,345,47),(34,246,316,292),(866,706,958,824),(766,2,952,36)]
    R=I[...,0]; G=np.maximum(I[...,1],I[...,2]); red=(R>26)&(R-G>0.45*R)&(R<178)&(I[...,1]<0.34*R+4)
    for (me,q,p) in order:
        k=j['accessors'][p['indices']]['count']//3 if 'indices' in p else j['accessors'][p['attributes']['POSITION']]['count']//3
        if p.get('material')==m:
            u=acc(j,b,p['attributes']['TEXCOORD_0']); f=acc(j,b,p['indices']).reshape(-1,3).astype(np.int64)
            uv=u[f]-np.floor(u[f].mean(1,keepdims=True)); P=np.einsum('sk,tkc->tsc',B,uv); x=np.clip((P[...,0]*w).astype(int),0,w-1); y_=np.clip((P[...,1]*h).astype(int),0,h-1)
            s=red[y_,x].mean(1); mx,my=P[...,0].mean(1)*w,P[...,1].mean(1)*h; ok=s>0.5
            ok|=(mx>575)&(mx<950)&(my>972)&(my<1014)      # (the lettering on the boot lid: black on the body)
            for (x0,y0,x1,y1) in not_: ok&=~((mx>x0)&(mx<x1)&(my>y0)&(my<y1))
            x0,y0,x1,y1=not_[1]; ok|=(mx>x0)&(mx<x1)&(my>y0)&(my<y1)&(s>0.985)&(P[:,:,1].max(1)*h<262)      # (the bonnet's edge beside the right lamp: body red, right over the weave)
            body[at:at+k]=ok; share[at:at+k]=s
        at+=k
    lin=lambda c: np.where(c<=0.04045,c/12.92,((c+0.055)/1.055)**2.4); srgb=lambda c: np.where(c<=0.0031308,c*12.92,1.055*c**(1/2.4)-0.055)
    r=lin(R/255.0)/lin(155/255.0); dark=(I.max(2)<70); own=red|dark; r=np.where(own,r,1.0)
    for (x0,y0,x1,y1) in not_: r[y0:y1,x0:x1]=1
    # what is not the body (lamps, calipers, vents) must not darken the paint beside it in the smaller levels: only the letters stay dark
    keep=np.zeros_like(own); keep[972:1016,572:956]=True; r=np.where(dark&~red&~keep,1.0,r)
    g=Image.fromarray((np.clip(srgb(np.clip(r,0,1)),0,1)*255).astype(np.uint8)).resize((2048,2048),Image.LANCZOS); g.convert('RGB').save(S+'paint/tay_shade.webp',quality=90,method=6)
    t=target(**PAINT,c=[1,1,1],tex=S+'paint/tay_shade.webp'); L[body]=t; print('body',body.sum(),'of',(mat==m).sum(),'unsure',int(((share>0.15)&(share<0.85)&(mat==m)).sum()))
    for lo in np.unique(np.round(c[(mat==m)&~body],0),axis=0)[:0]: print(lo)
n=[]; at=0
for (m,q,p) in order:
    k=j['accessors'][p['indices']]['count']//3 if 'indices' in p else j['accessors'][p['attributes']['POSITION']]['count']//3; n.append((m,q,at,k)); at+=k
assert at==len(V)
done={}
for m,q,a,k in n: done.setdefault((m,q),L[a:a+k])
buf=[]
for m,me in enumerate(j['meshes']):
    for q,p in enumerate(me['primitives']):
        k=j['accessors'][p['indices']]['count']//3 if 'indices' in p else j['accessors'][p['attributes']['POSITION']]['count']//3
        buf.append(done.get((m,q),np.full(k,255,np.uint8)))
np.concatenate(buf).tofile(S+'paint/lab_%s.bin'%car); json.dump(T,open(S+'paint/lab_%s.json'%car,'w'))
for k,t in enumerate(T): print(car,'->',t.get('use',t.get('name')),'triangles',int((L==k).sum()),'from',{int(m):int(((L==k)&(mat==m)).sum()) for m in np.unique(mat[L==k])})

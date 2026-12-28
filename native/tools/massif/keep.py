# The massifs round the ski area (data/massif_near.png, massif_far.png), made once and kept in the repository.
#   SKI_LEGACY_HDUMP="$W/dump.f32,-16384,16,2049" ski_legacy --verify-heights   (today's ground without the massifs)
#   MASSIF_WORK=$W python keep.py; python make.py m11 "Kb=.2,s0=.81,foot=.76,hw=.36"; python pack.py m11
# $W also holds lines.json (runs, lifts, roads, railways as polylines) and map.json (data/map.json.zst unpacked); both are
# here as lines.json.gz / map.json.gz (lines.json: made by lines.mjs, again whenever a run, lift or road moves). Needs numpy, scipy, numba, zstandard.
# keep.py: which ground has to stay (runs, lifts, roads, railways, pads, village, courses, everything cut), on any grid
import json,numpy as np
from scipy import ndimage as nd
import os; W=os.environ.get('MASSIF_WORK','.')+'/'; HERE=os.path.dirname(os.path.abspath(__file__))+'/'
J=json.load(open(W+'lines.json')); M=json.load(open(W+'map.json'))
import zstandard; LIFTS=json.loads(zstandard.ZstdDecompressor().stream_reader(open(HERE+'../../data/resort.json.zst','rb')).read())['lifts']
def lift(ax,az,bx,bz):
    for l in LIFTS:
        p,q=l['bottom'],l['top']
        if abs(p[0]-ax)+abs(p[2]-az)<12 and abs(q[0]-bx)+abs(q[2]-bz)<12 or abs(q[0]-ax)+abs(q[2]-az)<12 and abs(p[0]-bx)+abs(p[2]-bz)<12: return l
DN=2049; D=np.memmap(W+'dump.f32',np.float32,mode='r',shape=(6,DN,DN))
def vc(z): t=np.clip(z/1500,0,1); return (280*np.sin(z/2600)+120*np.sin(z/900))*t*t*(3-2*t)
def keep(X0,C,N):
    st=int(C/16); i0=int((X0+16384)/16); sl=slice(i0,i0+(N-1)*st+1,st); h=np.array(D[1][sl,sl]).astype(float)
    cut=nd.maximum_filter(np.abs(np.array(D[2])),st)[sl,sl]>.02; pad=np.array(D[5][sl,sl])>0
    gx,gz=np.meshgrid(X0+np.arange(N)*C,X0+np.arange(N)*C); K=np.zeros((N,N),bool); core=K.copy(); under=np.full((N,N),-1e9); race=K.copy(); roof=np.full((N,N),1e9)
    g0=np.hypot(*np.gradient(nd.gaussian_filter(h,.8),C)); calm=nd.maximum_filter(g0,3)<1.05
    def disc(A,x,z,r,c):
        a=max(0,int((x-r-X0)/C)); b=min(N-1,int((x+r-X0)/C)+1); e=max(0,int((z-r-X0)/C)); f=min(N-1,int((z+r-X0)/C)+1)
        if b<a or f<e: return
        q=(gx[e:f+1,a:b+1]-x)**2+(gz[e:f+1,a:b+1]-z)**2; A[e:f+1,a:b+1]|=(q<=(r+C*.75)**2)&(calm[e:f+1,a:b+1]|(q<=c*c))
    def seg(A,ax,az,bx,bz,w,c):
        n=max(1,int(np.hypot(bx-ax,bz-az)/C*2)); 
        for t in np.linspace(0,1,n+1): disc(A,ax+(bx-ax)*t,az+(bz-az)*t,w,c)
    for a in J['corr']:
        if a[5]=='race': seg(race,*a[:4],a[4]+30,1e9)
        elif a[5]=='lift':
            l=lift(*a[:4]) if np.hypot(a[0]-a[2],a[1]-a[3])>150 else None
            seg(K,*a[:4],a[4]+18,0 if l else a[4]+2)
            if l:
                # (only round the towers; between them the rope is high over the ground: a roof the ground stays under)
                P=[(l['bottom'][0],l['bottom'][2],l['bottom'][1]+4)]+sorted([(t[0],t[1],t[3]) for t in l['towers']],key=lambda t:np.hypot(t[0]-l['bottom'][0],t[1]-l['bottom'][2]))+[(l['top'][0],l['top'][2],l['top'][1]+4)]
                for t in l['towers']: disc(K,t[0],t[1],30,22)
                for u,v in zip(P[:-1],P[1:]):
                    n=max(1,int(np.hypot(u[0]-v[0],u[1]-v[1])/C*2)); sag=.02*np.hypot(u[0]-v[0],u[1]-v[1])
                    for t in np.linspace(0,1,n+1):
                        x,z,y=[u[k]+(v[k]-u[k])*t for k in range(3)]; y-=sag*4*t*(1-t)+16
                        i0_=max(0,int((x-30-X0)/C)); i1_=min(N-1,int((x+30-X0)/C)+1); j0_=max(0,int((z-30-X0)/C)); j1_=min(N-1,int((z+30-X0)/C)+1)
                        if i1_>=i0_ and j1_>=j0_: roof[j0_:j1_+1,i0_:i1_+1]=np.minimum(roof[j0_:j1_+1,i0_:i1_+1],y)
        else: seg(K,*a[:4],a[4]+30,max(50,.55*a[4]))
    for x,z,r,b in J['pads']: disc(K,x,z,r+b,r+min(b,12))
    for L in J['roads']:
        for p in L: disc(K,p[0],p[1],45,18)
    for r in M['roads']:
        for x,z in zip(r['pts'][::2],r['pts'][1::2]): disc(K,x,z,45,18)
    for k,T in (('rail','railTun'),('ex','exTun')):
        for p in J[k]:
            q=max([max(0,min(p[3]-a,b-p[3])) for a,b in J[T]] or [0])
            if q<110: disc(K,p[0],p[1],60,20)
            else:
                i=int(round((p[0]-X0)/C)); j=int(round((p[1]-X0)/C)); m=max(1,int(48/C))
                if m<=i<N-m-1 and m<=j<N-m-1: u=under[j-m:j+m+1,i-m:i+m+1]; under[j-m:j+m+1,i-m:i+m+1]=np.maximum(u,np.minimum(h[j-m:j+m+1,i-m:i+m+1],p[2]+26))
    for q in M['secrets']+M['huts']: disc(K,q['x'],q['z'],60,60)
    disc(K,0,0,760,760); K|=(np.abs(gx-vc(gz))<380)&(gz>0)&(gz<7600)
    K|=nd.binary_dilation(cut,iterations=max(1,int(32/C)))|pad
    d3=nd.distance_transform_edt(~race)*C; K|=d3<170
    d=nd.distance_transform_edt(~K)*C
    print('roof below old ground at',int(((roof<h)&~K).sum()),'cells'); return h,d,under,d3,roof
if __name__=='__main__':
    for n,X0,C,N in (('o',-16384,32,1025),('i',-8192,16,1025)):
        h,d,u,d3,rf=keep(X0,C,N); np.savez(W+'keep_%s.npz'%n,h=h,d=d,under=u,d3=d3,roof=rf); print(n,'kept',(d<=0).mean().round(3))

# locks.py : fine locks of hair over the hair's body: thin ribbons that follow the flow, each running out into a point
import numpy as np, math
from numba import njit
from headsdf import field, extra, noise, sst
@njit(cache=True,fastmath=True)
def surf(x,f,z,q,k,p0,p1,p2):
    d=extra(x,f,z,q,k,p0+(.14 if k==4 else 0.0),p1,p2,0); return min(d,field(x,f,z,q,0)-.0006)
@njit(cache=True,fastmath=True)
def grow(q,k,p0,p1,p2,R,LN,LAY,JIT,WV,n,lift,X,G):
    e=.0009
    for a in range(len(R)):
        x,f,z=R[a]; st=LN[a]/n
        for i in range(n+1):
            s=i/n; off=LAY[a]*min(1.0,s*4)+lift*s**1.6-.0018*(1-min(1.0,s*4)); gx=gf=gz=0.0
            for it in range(5):
                gx=surf(x+e,f,z,q,k,p0,p1,p2)-surf(x-e,f,z,q,k,p0,p1,p2); gf=surf(x,f+e,z,q,k,p0,p1,p2)-surf(x,f-e,z,q,k,p0,p1,p2); gz=surf(x,f,z+e,q,k,p0,p1,p2)-surf(x,f,z-e,q,k,p0,p1,p2); l=math.sqrt(gx*gx+gf*gf+gz*gz)+1e-9; gx/=l; gf/=l; gz/=l
                d=max(-.004,min(.004,surf(x,f,z,q,k,p0,p1,p2)-off)); x-=gx*d; f-=gf*d; z-=gz*d
                if abs(d)<.0001: break
            X[a,i,0],X[a,i,1],X[a,i,2]=x,f,z; G[a,i,0],G[a,i,1],G[a,i,2]=gx,gf,gz
            # the way the hair lies here
            if k==5: vx,vf,vz=x*1.5,.12,-1.0
            elif k==4:
                t=sst(.02,.07,z); vx,vf,vz=x*9*t-x*1.1*(1-t)*s,(f+.03)*9*t-.05,-1.0
                if f>-.02 and z>.0:   # (in front: parted, to the sides and back)
                    w=sst(-.02,.02,f)*sst(.0,.03,z); sd=1.0 if x>.014 else -1.0; vx=vx*(1-w)+sd*1.3*w; vf=vf*(1-w)-.75*w; vz=vz*(1-w)-.45*w
            elif int(p1)==1:
                t=sst(.02,.05,z); sd=1.0 if x>.028 else -1.0; vx,vf,vz=sd*t,-.45-.15*t,-1.0*(1-t)-.10*t
            else: vx,vf,vz=0.0,-.30,-1.0
            wv=JIT[a]+(.10 if k==4 else .16)*math.sin(WV[a]+s*4.0); sx,sf,sz=gf*vz-gz*vf,gz*vx-gx*vz,gx*vf-gf*vx; l=math.sqrt(sx*sx+sf*sf+sz*sz)+1e-9; vn=math.sqrt(vx*vx+vf*vf+vz*vz); vx,vf,vz=vx/vn+sx/l*wv,vf/vn+sf/l*wv,vz/vn+sz/l*wv
            d=vx*gx+vf*gf+vz*gz; vx-=gx*d; vf-=gf*d; vz-=gz*d; l=math.sqrt(vx*vx+vf*vf+vz*vz)+1e-9; x+=vx/l*st; f+=vf/l*st; z+=vz/l*st
NCOL=24
def make(q,k,p0,p1,p2,P,ok,count,seed=5):
    """P: points of the hair's body (field frame), ok: which may carry a root. -> verts, tris, normals (field frame), uv, (u,id,v)"""
    rs=np.random.RandomState(seed); C=P[ok]; C=C[rs.permutation(len(C))]; keep=[]; md={4:.0058,1:.0050,5:.0042}[k]; grid={}
    for p in C:
        c=tuple(np.floor(p/md).astype(int)); near=False
        for a in range(-1,2):
            for b in range(-1,2):
                for d in range(-1,2):
                    for o in grid.get((c[0]+a,c[1]+b,c[2]+d),()):
                        if ((o-p)**2).sum()<md*md: near=True; break
        if near: continue
        grid.setdefault(c,[]).append(p); keep.append(p)
        if len(keep)>=count: break
    R=np.array(keep,float); m=len(R); n={4:6,1:4,5:4}[k]; r=rs.rand
    if k==4: LN=np.where(R[:,2]<0,np.clip(R[:,2]+p0+(r(m)-.25)*.050,.035,.17),.06+.05*r(m)); W=.0030+.0020*r(m); lift=.0012
    elif k==1: LN=(.030+.020*r(m)) if int(p1)==1 else (.018+.016*r(m)); W=.0020+.0014*r(m); lift=.0009
    else: LN=.014+.013*r(m); W=.0015+.0010*r(m); lift=.0013
    LAY=.0003+.0020*r(m) if k==4 else .0002+.0010*r(m); JIT=(r(m)-.5)*({4:.14,1:.26,5:.36}[k]); X=np.zeros((m,n+1,3)); G=np.zeros((m,n+1,3)); grow(q,k,p0,p1,p2,R,LN,LAY,JIT,r(m)*6.28,n,lift,X,G)
    if k!=5:   # (none over the face)
        x_,f_,z_=np.abs(X[...,0]),X[...,1],X[...,2]; bad=((f_>.032)&(z_<.046)&(x_<.069)).any(1) if k==4 else ((f_>.045)&(z_<.030)&(x_<.062)).any(1); X=X[~bad]; G=G[~bad]; W=W[~bad]; m=len(X)
    T=np.gradient(X,axis=1); T/=np.linalg.norm(T,axis=2,keepdims=True)+1e-12; Sd=np.cross(T,G); Sd/=np.linalg.norm(Sd,axis=2,keepdims=True)+1e-12
    V=[];N=[];U=[];A=[];I=[]; s=np.arange(n+1)/n; w=(.55+.45*np.minimum(1,s*4))*(1-s**2.6)
    for a in range(m):
        b=len(V); c=a%NCOL
        for i in range(n):
            for e in(-1,1):
                g=G[a,i]+Sd[a,i]*e*.24; V.append(X[a,i]+Sd[a,i]*e*W[a]*w[i]-G[a,i]*.0006); N.append(g/np.linalg.norm(g)); U.append(((c+.5+e*.46*max(w[i],.35))/NCOL,s[i])); A.append((e*max(w[i],.35),c,s[i]))
            if i: j=b+2*i; I+= [(j-2,j-1,j+1),(j-2,j+1,j)]
        V.append(X[a,n]); N.append(G[a,n]); U.append(((c+.5)/NCOL,1.0)); A.append((0,c,1.0)); j=b+2*n; I.append((j-2,j-1,j))
    return np.array(V),np.array(I),np.array(N),np.array(U),np.array(A)

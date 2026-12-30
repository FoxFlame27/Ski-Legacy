# samples.py: every run every 8 m with its own half width, and how level it lies (the ground without the snow banks' own shape)
import numpy as np
from common import *
def raw(P,tag="l",lev=False):
    P=np.asarray(P,float).reshape(-1,2); a=S+'p_%s.f64'%tag; b=S+'o_%s.f32'%tag; P.tofile(a)
    subprocess.run([HT,'='+a+','+b],cwd=ROOT,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,env=os.environ if lev else dict(os.environ,SKI_LEGACY_NOLEVELS="1"))
    o=np.fromfile(b,np.float32).reshape(-1,4).astype(float); os.remove(a); os.remove(b); return o
C_=np.array([c for c in w['corridors']],float); PI=C_[(C_[:,5]==0)&(C_[:,4]<40)]; WIDE=C_[(C_[:,5]==0)&(C_[:,4]>=40)]
OFF=np.array([-1,-.75,-.5,-.25,0,.25,.5,.75,1])*.94
def samples(step=8.0):
    mt=cKDTree((PI[:,:2]+PI[:,2:4])/2); rows=[]
    for i,(n,q) in enumerate(Q):
        d=np.diff(q,axis=0); L=np.hypot(d[:,0],d[:,1]); s=np.r_[0,np.cumsum(L)]; s_=np.arange(4,s[-1]-4,step); f=lambda a:np.c_[np.interp(a,s,q[:,0]),np.interp(a,s,q[:,1])]
        X=f(s_); T=f(s_+3)-f(s_-3); T/=np.hypot(*T.T)[:,None]
        dd,j=mt.query(X,k=4); hw=np.full(len(X),0.0)
        for k in range(4):   # (its own piece: nearest one that runs the same way)
            e=PI[j[:,k],2:4]-PI[j[:,k],:2]; e/=np.hypot(*e.T)[:,None]+1e-9; m=(hw==0)&(np.abs((e*T).sum(1))>.9); hw[m]=PI[j[m,k],4]
        hw[hw==0]=PI[j[hw==0,0],4]
        rows.append(np.c_[np.full(len(X),i),s_,X,-T[:,1],T[:,0],T,hw])
    return np.concatenate(rows)   # run, s, x, z, sideways x z, along x z, half width
def across(M,h):   # heights across, at OFF
    return np.array([h(M[:,2:4]+M[:,4:6]*(M[:,8]*o)[:,None]) for o in OFF]).T
def lean(M,H):
    W=2*M[:,8]*.94; q=np.degrees(np.arctan(np.abs(np.diff(H,axis=1))/(M[:,8]*.235)[:,None])); jump=np.minimum(H[:,4]-H[:,3],H[:,4]-H[:,5])>0.7
    return np.degrees(np.arctan((H[:,-1]-H[:,0])/W)),q[:,1:7].max(1),jump

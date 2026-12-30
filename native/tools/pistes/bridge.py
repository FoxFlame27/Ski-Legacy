# bridge.py: the two places where a run crosses the Legacy Express on the open hillside (Hasenweg, Lärchenweg): the snow is
# laid out as one even slope over the line, high enough for the trains, down to the run again on the other side. The game
# cuts the line free below it and puts a bridge there (native/src/world/ski_bridges.cpp: the same stretches of the line).
#   level.py, bridge.py -> level.npz with two more areas (100, 101), pack.py -> levels.bin.zst
import numpy as np, sys
import level as V
from samples import *
SPAN=[('Hasenweg',2190,2242,2012,2168),('Lärchenweg',2398,2484,1372,1604)]   # run, the bridge's stretch of the line, the stretch of the run that may change
TOP,FALL,HALF=6.35,0.07,13.0   # the snow over the rails in the middle, its fall across the line, how wide the bridge is each way
E_=t['net']['express']; EX=np.c_[V.f32(E_['X']),V.f32(E_['Y']),V.f32(E_['Z'])].astype(float)
def near(P,s0,s1):   # track station, metres right of it, the rails' height
    i0,i1=int(s0/2)-30,int(s1/2)+30; A=EX[i0:i1]; B=EX[i0+1:i1+1]; best=np.full(len(P),1e18); out=np.zeros((len(P),3))
    for k in range(len(A)):
        e=B[k,[0,2]]-A[k,[0,2]]; l=np.hypot(*e); w=P-A[k,[0,2]]; u=np.clip(w@e/l**2,0,1); q=w-u[:,None]*e; d=(q*q).sum(1); m=d<best
        best[m]=d[m]; out[m]=np.c_[(i0+k+u)*2.0,(-w[:,0]*e[1]+w[:,1]*e[0])/l,A[k,1]+(B[k,1]-A[k,1])*u][m]
    return out
def top(o): return o[:,2]+TOP-FALL*np.clip(o[:,1],-HALF,HALF)
def main(out):
    old=np.load(out); K=old['k']<100; old={k:v[np.repeat(True,len(v))] if len(v)!=len(K) else v[K] for k,v in old.items()}
    # the ground with the other areas already level, and the line no longer held under the bridges
    from scipy.interpolate import RegularGridInterpolator as RG
    G=[]
    for k in np.unique(old['k']):
        m=old['k']==k; P=old['P'][m]; xs=np.unique(P[:,0]); zs=np.unique(P[:,1]); G.append(RG((zs,xs),old['H'][m].reshape(len(zs),len(xs)),bounds_error=False,fill_value=0))
    plain=V.raw
    def raw_(P,tag='l'): o=plain(P,tag); o[:,0]+=sum(g(np.asarray(P)[:,::-1]) for g in G); return o
    V.raw=raw_
    rail=near(V.fix[:,:2],0,0) if False else None
    keep=np.ones(len(V.fix),bool)
    for _,s0,s1,_,_ in SPAN:
        a=EX[int(s0/2)-13:int(s1/2)+14][:,[0,2]]; d=V.cKDTree(a).query(V.fix[:,:2])[0]; keep&=~((d<0.6)&(np.abs(V.fix[:,2]-10)<.01))
    V.fix=V.fix[keep]; V.FT=V.cKDTree(V.fix[:,:2]); print('rail points let go',(~keep).sum())
    M=samples(); names=[n for n,_ in Q]; res=[]
    for j,(name,s0,s1,a,b) in enumerate(SPAN):
        m=(M[:,0]==names.index(name))&(M[:,1]>=a)&(M[:,1]<=b)
        def deck(P,s0=s0,s1=s1):
            o=near(P,s0,s1); i=np.where((o[:,0]>s0-1)&(o[:,0]<s1+1)&(np.abs(o[:,1])<HALF+1.5))[0]; return i,top(o[i])
        res.append(V.solve((100+j,M[m][:,2:4],deck)))
    n=lambda c,f:np.concatenate([old[f]]+[c(o) for o in res])
    np.savez(out,k=n(lambda o:np.full(len(o[1]),o[0]),'k'),P=n(lambda o:o[1],'P'),H=n(lambda o:o[2],'H'),R=n(lambda o:o[3],'R'),inn=n(lambda o:o[4],'inn'),edge=n(lambda o:o[5],'edge'),hold=n(lambda o:o[6],'hold'))
    return res,M,names
if __name__=='__main__': main(sys.argv[1] if len(sys.argv)>1 else 'level.npz')

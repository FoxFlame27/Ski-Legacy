# after.py: the runs' lean, steps and slopes with level.npz added
import numpy as np, sys
from common import *
from scipy.interpolate import RegularGridInterpolator
d=np.load('level.npz'); K=d['k']; grids=[]
for k in np.unique(K):
    m=K==k; P=d['P'][m]; xs=np.unique(P[:,0]); zs=np.unique(P[:,1]); grids.append((xs,zs,d['H'][m].reshape(len(zs),len(xs)),d['R'][m].reshape(len(zs),len(xs)),d['inn'][m].reshape(len(zs),len(xs)),k))
def delta(P):
    o=np.zeros(len(P))
    for xs,zs,H,_,_,_ in grids:
        m=(P[:,0]>xs[0])&(P[:,0]<xs[-1])&(P[:,1]>zs[0])&(P[:,1]<zs[-1])
        if m.any(): o[m]+=RegularGridInterpolator((zs,xs),H)(P[m][:,::-1])
    return o
if __name__=='__main__':
    from samples import *
    t0=np.load('s0.npz'); M,H=t0['M'],t0['H']; hw=M[:,8]; H2=H+across(M,delta); names=[n for n,_ in Q]; ok=hw<40
    a,ai,jump=lean(M,H); b,bi,_=lean(M,H2)
    for q in (8,10,13,15,20): print('lean over %d deg: %.1f%% -> %.1f%% of the length'%(q,100*(np.abs(a)>q).mean(),100*(np.abs(b)>q).mean()))
    print('steep inside over 18/27: %.1f%% %.1f%% -> %.1f%% %.1f%%'%tuple(100*(v[~jump]>q).mean() for v in (ai,bi) for q in (18,27)))
    y=H2[:,4]; y0=H[:,4]; same=M[1:,0]==M[:-1,0]; g=(y[:-1]-y[1:])/8; g0=(y0[:-1]-y0[1:])/8
    print('along: steepest %.2f -> %.2f, climbs over 2%%: %d -> %d samples'%(g0[same].max(),g[same].max(),(g0[same]<-.02).sum(),(g[same]<-.02).sum()))
    bad=ok&~jump&((np.abs(b)>11)|(bi>22)); i=0
    while i<len(M):
        if not bad[i]: i+=1; continue
        j=i
        while j+1<len(M) and M[j+1,0]==M[i,0] and bad[j+1]: j+=1
        k=i+np.argmax(np.maximum(np.abs(b[i:j+1])*1.6,bi[i:j+1]))
        print('%-20s s %4.0f-%4.0f (%.0f,%.0f) lean %+.0f -> %+.0f inner %.0f -> %.0f  [%s]'%(names[int(M[k,0])],M[i,1],M[j,1],M[k,2],M[k,3],a[k],b[k],ai[k],bi[k],' '.join('%+.1f'%(v-H2[k,4]) for v in H2[k]))); i=j+1
    for s in np.where(same&(g<-.02)&(g<g0-.02))[0][:12]: print('climbs now: %s s %.0f %.2f -> %.2f'%(names[int(M[s,0])],M[s,1],g0[s],g[s]))
    # the banks: the steepest ground beside the runs
    for xs,zs,D_,R,inn,k in grids:
        T=R+D_; gz,gx=np.gradient(T,2.0); sl=np.degrees(np.arctan(np.hypot(gx,gz))); gz,gx=np.gradient(R,2.0); s0=np.degrees(np.arctan(np.hypot(gx,gz))); ch=np.abs(D_)>.3
        if ch.any(): print('area %2d: changed %5.0f m2, steepest changed ground %.0f -> %.0f deg, over 45 deg %.0f -> %.0f m2; in the runs steepest %.0f -> %.0f'%(k,ch.sum()*4,s0[ch].max(),sl[ch].max(),4*(s0[ch]>45).sum(),4*(sl[ch]>45).sum(),np.percentile(s0[ch&inn],99) if (ch&inn).any() else 0,np.percentile(sl[ch&inn],99) if (ch&inn).any() else 0))

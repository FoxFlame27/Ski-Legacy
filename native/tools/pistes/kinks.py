# kinks.py: hard creases in the ground within 160 m of a run (a step in the slope between two neighbouring metres), and on which grid they lie
from samples import *
import collections
rng=np.random.default_rng(3)
M=samples(40.0); P=[]; ax=[]
for k in range(len(M)):   # a line of 64 points 1 m apart, along x or z, through a random place beside the run
    c=np.floor(M[k,2:4]+rng.uniform(-150,150,2)); a=k%2
    q=np.repeat(c[None],64,0); q[:,a]+=np.arange(64); P.append(q); ax.append(a)
P=np.array(P); h=raw(P.reshape(-1,2))[:,0].reshape(len(P),64); d2=np.abs(np.diff(h,2,axis=1)); d3=d2/(1e-3+np.median(d2,1)[:,None])
print('lines',len(P),'share of points with a kink over 0.5 / 1 / 2 m: %.2f%% %.2f%% %.2f%%'%tuple(100*(d2>q).mean() for q in (.5,1,2)))
i,j=np.where(d2>0.8); X=P[i,j+1]; a=np.array(ax)[i]; v=X[np.arange(len(i)),a]
for g in (2,8,10,16,32,64,256): print('on a %3d m grid: %.0f%% (by chance %.0f%%)'%(g,100*(np.minimum(v%g,g-v%g)<=1).mean(),100*min(1,3/g)))
o=np.argsort(-d2[i,j])[:400]; print(collections.Counter((int(X[k,0]//100*100),int(X[k,1]//100*100)) for k in o).most_common(12))
np.savez('kinks.npz',X=X,d=d2[i,j],a=a)

# grow.py: broad snowy massifs. The ground that must stay is the level everything drains to; the rest is lifted toward the
# envelope of today's mountains, cut by streams, slides where it gets steeper than snow holds, and the hollows fill with snow.
import numpy as np,sys,time,heapq
from numba import njit
from scipy import ndimage as nd
import os; W=os.environ.get('MASSIF_WORK','.')+'/'; HERE=os.path.dirname(os.path.abspath(__file__))+'/'
C=16.
def jit(N,seed=9): g=np.random.default_rng(seed); return g.uniform(-.46,.46,N*N),g.uniform(-.46,.46,N*N)
@njit(cache=True)
def flow(h,fix,N,C,jx,jz):
    rec=np.full(N*N,-1,np.int64); seen=np.zeros(N*N,np.bool_); q=[(0.,0)]; q.pop(); f=h.copy().ravel(); fx=fix.ravel()
    for k in range(N*N):
        if fx[k]:
            seen[k]=True; rec[k]=k
            j=k//N; i=k%N; e=(j==0 or i==0 or j==N-1 or i==N-1)
            if not e:
                e=not(fx[k-1] and fx[k+1] and fx[k-N] and fx[k+N])
            if e: heapq.heappush(q,(f[k],k))
    while len(q):
        z,k=heapq.heappop(q); j=k//N; i=k%N
        for dj in range(-1,2):
            for di in range(-1,2):
                a=j+dj; b=i+di
                if a<0 or b<0 or a>=N or b>=N: continue
                m=a*N+b
                if seen[m]: continue
                seen[m]=True; rec[m]=k
                if f[m]<z+.01: f[m]=z+.01
                heapq.heappush(q,(f[m],m))
    for k in range(N*N):
        if rec[k]==k or rec[k]<0: continue
        j=k//N; i=k%N; best=0.; br=rec[k]
        for dj in range(-1,2):
            for di in range(-1,2):
                a=j+dj; b=i+di
                if (dj==0 and di==0) or a<0 or b<0 or a>=N or b>=N: continue
                m=a*N+b; s=(f[k]-f[m])/np.hypot(di+jx[m]-jx[k],dj+jz[m]-jz[k])
                if s>best: best=s; br=a*N+b
        rec[k]=br
    return f,rec
@njit(cache=True)
def step(f,rec,U,K,dt,smax,N,C,m,jx,jz):
    o=np.argsort(f); A=np.full(N*N,C*C)
    for q in range(N*N-1,-1,-1):
        k=o[q]
        if rec[k]!=k and rec[k]>=0: A[rec[k]]+=A[k]
    for q in range(N*N):
        k=o[q]; r=rec[k]
        if r==k or r<0: continue
        dx=C*np.hypot(r%N-k%N+jx[r]-jx[k],r//N-k//N+jz[r]-jz[k])
        c=K[k]*dt*A[k]**m/dx; z=(f[k]+U[k]*dt+c*f[r])/(1+c); top=f[r]+smax[k]*dx
        f[k]=z if z<top else top
@njit(cache=True)
def lic(n,vx,vz,N,L):
    o=np.zeros((N,N))
    for j in range(N):
        for i in range(N):
            s=n[j,i]; c=1.
            for sg in (-1.,1.):
                x=float(i); y=float(j)
                for k in range(L):
                    a=int(x+.5); b=int(y+.5)
                    if a<0 or b<0 or a>=N or b>=N: break
                    x+=sg*vx[b,a]; y+=sg*vz[b,a]; a=int(x+.5); b=int(y+.5)
                    if a<0 or b<0 or a>=N or b>=N: break
                    w=1.-(k+1.)/(L+1.); s+=n[b,a]*w; c+=w
            o[j,i]=s/c
    return o
def rib(h,rng,C=16.,big=False):
    # ribs and gullies: noise drawn out along the fall line
    N=h.shape[0]; g=nd.gaussian_filter(h,7 if big else 3); gz,gx=np.gradient(g); l=np.hypot(gx,gz)+1e-9
    r=0
    for wl,a,L in (((5.5,1.,26),(3.2,.55,16)) if C<20 else ((3.6,1.,14),)) if not big else (((22.,1.,60),(12.,.75,44)) if C<20 else ((11.,1.,32),(6.,.75,22))):
        n=nd.gaussian_filter(rng.standard_normal((N,N)),wl/2.6); n/=n.std(); q=lic(n,gx/l,gz/l,N,L); r=r+a*q/q.std()
    r/=r.std(); return -np.abs(r)*1.2+.9
def grow(h0,d,under,over,steps=46,Kb=.0075,m=.45,s0=.74,sv=.16,env=1500,seed=5,lift=.05,say=True,snow=3,ribs=16.,big=40.,sg=1.2,crest=.06,hw=.42,C=16.,env_top=None,start=None,foot=.76,maxcut=1.45,tun=None):
    N=h0.shape[0]; fix=(d<=0); fix[0,:]=fix[-1,:]=fix[:,0]=fix[:,-1]=True
    rng=np.random.default_rng(seed); J=jit(N)
    def fbm(l,o=5,g=.5):
        r=np.zeros((N,N)); a=1
        for k in range(o): s=l/C/2**k; r+=a*nd.zoom(rng.standard_normal((int(N/s)+4,)*2),s,order=3)[:N,:N]; a*=g
        return r/r.std()
    top=nd.gaussian_filter(nd.maximum_filter(h0,size=int(env/C)),env*.4/C)*(1+.05*fbm(2600,3)) if env_top is None else env_top
    low=nd.gaussian_filter(nd.minimum_filter(h0 if start is None else start,size=int(1200/C)),700/C)
    hard=np.exp(.35*fbm(900,4,.6)); rock=fbm(700,4,.6)
    h=np.where(fix,h0,(nd.gaussian_filter(h0,220/C) if start is None else start)+5*fbm(500,5,.55)); U=np.maximum(2.,(top-low)*lift+2)*np.clip(d/500,0,1)*np.clip(1+.3*fbm(2200,3),.4,1.8)
    t=time.time()
    for i in range(steps):
        if ribs and i in (steps-14,steps-7): h=np.where(fix,h0,h+ribs*rib(h,rng,C)*np.clip(d/220,0,1)*sst(.25,.6,np.hypot(*np.gradient(nd.gaussian_filter(h,2.5),C))))
        if big and i in (steps-16,steps-9): h=np.where(fix,h0,h+big*rib(h,rng,C,True)*np.clip(d/400,0,1)*sst(.2,.5,np.hypot(*np.gradient(nd.gaussian_filter(h,4),C))))
        rel=np.clip((h-low)/np.maximum(top-low,80),0,1.2)
        sm=s0*np.exp(sv*rock)*(foot+(1.06-foot)*sst(.05,.75,rel))*(1+hw*sst(.62,.95,rel)*sst(-.2,.9,rock))   # (the headwalls under the crests: steeper, rock)
        f,rec=flow(h,fix,N,C,*J); step(f,rec,U.ravel(),(Kb*hard).ravel(),1.,np.clip(sm,.45,maxcut).ravel(),N,C,m,*J)
        h=np.minimum(np.maximum(f.reshape(N,N),under),over); h[fix]=h0[fix]
        if i%8==7:
            now=nd.gaussian_filter(nd.maximum_filter(h,size=int(env/C)),env*.4/C); U*=np.clip(1+(top-now)/900,.8,1.25)
        if i%3==2: g=nd.gaussian_filter(h,.6); h=np.where(fix,h,g)
    def cap(h,s):
        r=-fall((-h).astype(np.float64),s*np.clip(np.exp(.22*rock),.75,1.35),N,C,*J,-9000.); r=np.minimum(r,h); r=np.where(fix,h0,r); return r if tun is None else np.where((tun>-1e8)&~fix,np.maximum(r,tun),r)
    h=cap(h,1.12); g=nd.gaussian_filter(h,.7); h=np.where(fix,h0,.5*h+.5*g)
    # the snow: gullies and hollows filled round, crests left sharp but not pointed
    w=np.clip(d/120,0,1)
    for k in range(snow):
        g=nd.gaussian_filter(h,sg+.4*k); h=h+w*np.where(g>h,.6,crest)*(g-h)
        h=np.where(fix,h0,h)
    h=np.where(fix,h0,np.minimum(np.maximum(h,under),over)); md=nd.median_filter(h,3); h=np.where((np.abs(h-md)>10)&~fix,md,h); h=cap(h,1.3)
    if C<20:   # (the short steep faces between a road and a run below it: buttresses and snow gullies, not a smooth dark block)
        for k in range(2):
            g=np.hypot(*np.gradient(nd.gaussian_filter(h,1.5),C)); m=sst(.85,1.2,g)*np.clip(d/40,0,1)*(1-sst(180,320,d)); h=np.where(fix,h0,h+m*(20*rib(h,rng,C)-6))
        h=np.where(fix,h0,np.minimum(np.maximum(h,under-30),over+30)); h=cap(h,1.75)
    for e in ((0,2),(1,2),(-1,-3),(-2,-3)):
        if start is None or C>20: h[e[0],:]=h[e[1],:]; h[:,e[0]]=h[:,e[1]]
    if say: print('%.0f s'%(time.time()-t))
    return h
@njit(cache=True)
def fall(a,s,N,C,jx,jz,lim=-1500.):
    a=a.copy(); q=[(-a[0,0],0)]; q.pop(); r=a.ravel()
    for k in range(N*N):
        if r[k]>-9e5: heapq.heappush(q,(-r[k],k))
    while len(q):
        z,k=heapq.heappop(q); z=-z; j=k//N; i=k%N
        if z<a[j,i]: continue
        for dj in range(-1,2):
            for di in range(-1,2):
                b=j+dj; c=i+di
                if b<0 or c<0 or b>=N or c>=N: continue
                m=b*N+c
                if m==k: continue
                v=z-s[b,c]*C*np.hypot(di+jx[m]-jx[k],dj+jz[m]-jz[k])
                if v>a[b,c] and v>lim: a[b,c]=v; heapq.heappush(q,(-v,b*N+c))
    return a
def flanks(h,keep,under,rock,down=.75,up=.88,C=16.,roof=None):
    # what lies beside high ground that stays falls away from it as a snowy flank does, and low ground is not walled in: the
    # lowest and the highest the free ground may be
    N=h.shape[0]; J=jit(N); k=keep|(under>-1e8); a=np.where(keep,h,under)
    A=np.where(k,a,-1e6).astype(np.float64); z=np.exp(.3*rock)
    lo=fall(A,down*np.clip(z,.75,1.5),N,C,*J); hard=fall(A,1.45*np.clip(z,.85,1.2),N,C,*J); hi=-fall(np.where(keep,-h,-1e6).astype(np.float64),up*np.clip(np.exp(.18*rock),.8,1.4),N,C,*J,-4500.)
    lo=np.where(lo<=hi,lo,np.maximum(hi,hard)); lo=np.maximum(lo,-1500); lo=np.clip(nd.gaussian_filter(lo,1.5),lo-20,lo+4); hi=np.minimum(hi,6000); hi=np.clip(nd.gaussian_filter(hi,1.5),hi-4,hi+12)
    if roof is not None:
        R=np.where(roof<1e8,-roof,-1e6); R=-fall(np.where(keep,-1e6,R).astype(np.float64),np.full_like(R,1.0),N,C,*J,-4500.); hi=np.minimum(hi,R); lo=np.minimum(lo,R)
    hi=np.maximum(hi,lo); hi=np.where(keep,h,hi); lo=np.where(keep,h,lo); return np.where(under>-1e8,np.maximum(lo,under),lo),np.where(under>-1e8,np.maximum(hi,under),hi),np.where(keep,-1e9,np.maximum(hard if roof is None else np.minimum(hard,R),under))
def sst(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
def stat(h,d,C=16.):
    g=np.degrees(np.arctan(np.hypot(*np.gradient(h,C)))); f=d>60; print('slope 10/25/50/75/90/99',np.percentile(g[f],[10,25,50,75,90,99]).round(1),'over 50:',round(float((g[f]>50).mean()),3),'top',h.max().round())

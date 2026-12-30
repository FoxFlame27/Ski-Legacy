# level.py: every run level across again where two runs, or the two legs of a bend, pull at each other's snow.
# For each leaning stretch the ground round it is solved anew on the game's 2 m grid: level across inside every run
# (a natural lean up to 7 degrees stays), smooth along it, the bank between two runs as even as it can be, and nothing
# moves at roads, railways, lift towers, stations and buildings.   level.py -> level.npz (points and what to add there)
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as sl, struct, sys, os
from multiprocessing import Pool
from scipy.spatial import cKDTree
from common import *
STEP=2.0; REACH=88.0; LEAN=0.115
from samples import raw,PI,WIDE,samples,across,lean
ss=lambda a,b,x:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
# which run each piece belongs to, and where along it
mid=(PI[:,:2]+PI[:,2:4])/2
# what must not move
bin_=zstandard.ZstdDecompressor().stream_reader(open(D+'transport.bin.zst','rb')).read()
f32=lambda o:np.frombuffer(bin_,'<f4',o['n'],o['off'])
fix=[]   # x, z, radius
for q in t['net']['roads']:
    X,Z=f32(q['X']),f32(q['Z']); fix.append(np.c_[X,Z,np.full(len(X),7.5)])
for k,rad in (('rail',6.5),('express',10.0)):
    q=t['net'][k]; X,Z=f32(q['X']),f32(q['Z']); hid=np.zeros(len(X),bool)
    for u in q['tunnels']: hid[int(u['s0']/2)+8:max(0,int(u['s1']/2)-8)]=True
    fix.append(np.c_[X,Z,np.full(len(X),rad)][~hid])
tow=[]
for l in r['lifts']:
    for q in l.get('towers',[]):
        p=(q['x'],q['z']) if isinstance(q,dict) else (q[0],q[-1] if len(q)<4 else q[2]); tow.append(p)
for l in w['layout']['lifts']:
    for q in l.get('towers',[]): tow.append((q[0],q[1]))
tow=np.unique(np.round(np.array(tow,float),1),axis=0); fix.append(np.c_[tow,np.full(len(tow),4.0)])
hard=np.array([[q['x'],q['z'],max(q.get('r',0),np.hypot(q.get('hw',0),q.get('hd',0)))+1.5] for q in r['colliders'] if not q.get('soft')]); fix.append(hard)
fix=np.concatenate(fix); FT=cKDTree(fix[:,:2]); print('things that stay',len(fix),'towers',len(tow),'solid',len(hard))
def stretches():
    M=samples(); H=across(M,lambda p:raw(p)[:,0]); t_,inner,jump=lean(M,H); np.savez('s0.npz',M=M,H=H)
    return M,~jump&((np.abs(t_)>9.5)|(inner>18))
def pieces(P,near):   # nearest piece by distance over width: distance, width, direction, signed offset, index
    best=np.full(len(P),1e9); out=np.zeros((len(P),6)); idx=np.full(len(P),-1)
    edge=np.full(len(P),1e9)
    for i in near:
        ax,az,bx,bz,hw,_=PI[i]; ex,ez=bx-ax,bz-az; l=np.hypot(ex,ez)+1e-9; ex/=l; ez/=l
        u=np.clip((P[:,0]-ax)*ex+(P[:,1]-az)*ez,0,l); qx=P[:,0]-ax-ex*u; qz=P[:,1]-az-ez*u; dd=np.hypot(qx,qz); n=dd/hw
        edge=np.minimum(edge,dd-hw); m=n<best
        best[m]=n[m]; out[m]=np.c_[dd,np.full(len(P),hw),np.full(len(P),ex),np.full(len(P),ez),-qx*ez+qz*ex,u][m]; idx[m]=i
    return best,out,idx,edge
def solve(job):
    k,pts=job[:2]; deck=job[2] if len(job)>2 else None   # (deck: bridge.py's heights for the snow over a railway)
    T=cKDTree(pts); lo=np.floor((pts.min(0)-REACH-6)/STEP).astype(int); hi=np.ceil((pts.max(0)+REACH+6)/STEP).astype(int); nx,nz=hi-lo+1
    gx,gz=np.meshgrid(np.arange(nx),np.arange(nz)); P=np.c_[(gx.ravel()+lo[0])*STEP,(gz.ravel()+lo[1])*STEP]
    far=T.query(P)[0]; o=raw(P,'c%d'%k); R=o[:,0]; pad=o[:,2]
    near=np.where((np.abs(mid[:,0]-P[:,0].mean())<np.ptp(P[:,0])/2+80)&(np.abs(mid[:,1]-P[:,1].mean())<np.ptp(P[:,1])/2+80))[0]
    nd,g,idx,edge=pieces(P,near); inn=edge<0.4
    dfix,fi=FT.query(P,distance_upper_bound=20); hold=np.zeros(len(P)); ok=np.isfinite(dfix); hold[ok]=1-ss(0,2.5,dfix[ok]-fix[fi[ok],2])
    hold=np.maximum(hold,ss(0.93,0.995,pad)); out_=far>REACH   # (a station's level floor stays, the slope down from it may change)
    if deck: jd,td=deck(P); hold[jd]=0
    # each piece's own lean: the ground across it, by a straight line
    lean=np.zeros(len(PI))
    m=inn&(nd<0.9)
    for i in np.unique(idx[m]):
        j=np.where(m&(idx==i))[0]
        c=(PI[i,:2]+PI[i,2:4])/2; q=np.hypot(P[:,0]-c[0],P[:,1]-c[1])<PI[i,4]; e=np.r_[PI[i,2:4]-PI[i,:2]]; e/=np.hypot(*e)+1e-9
        a=(P[q]-c)@np.c_[e,[-e[1],e[0]]]; A=np.c_[a,np.ones(len(a))]; lean[i]=np.linalg.lstsq(A,R[q],rcond=None)[0][1] if len(a)>5 else 0
    s2=np.zeros(len(PI)); mm=mid
    for i in near:
        dd=np.hypot(*(mid[near]-mid[i]).T); dr=(PI[near,2:4]-PI[near,:2]); dr/=np.hypot(*dr.T)[:,None]+1e-9; di=PI[i,2:4]-PI[i,:2]; di/=np.hypot(*di)+1e-9
        k_=np.exp(-(dd/18)**2)*(dr@di>.7); s2[i]=np.clip(lean[near],-LEAN*(.45 if deck else 1),LEAN*(.45 if deck else 1))@k_/k_.sum()
    n=len(P); rows=[];cols=[];vals=[];rhs=[]; nr=0
    def bil(Q):   # bilinear weights at points
        fx=np.clip(Q[:,0]/STEP-lo[0],0,nx-1.001); fz=np.clip(Q[:,1]/STEP-lo[1],0,nz-1.001); i=fx.astype(int); j=fz.astype(int); a=fx-i; b=fz-j
        return np.c_[j*nx+i,j*nx+i+1,(j+1)*nx+i,(j+1)*nx+i+1],np.c_[(1-a)*(1-b),a*(1-b),(1-a)*b,a*b]
    def add(parts,target,wt):
        nonlocal nr
        c=len(target); 
        for (ci,cv),f in parts: rows.append(np.repeat(np.arange(c)+nr,ci.shape[1])); cols.append(ci.ravel()); vals.append((cv*(f*wt)[:,None]).ravel())
        rhs.append(target*wt); nr+=c
    live=~out_
    J=np.where(inn&live)[0]; e=g[J,2:4]; nn=np.c_[-e[:,1],e[:,0]]; Pj=P[J]; h=2.2
    core=1-0.5*ss(0.85,1.0,nd[J])
    from scipy.interpolate import RegularGridInterpolator
    G0=RegularGridInterpolator((np.arange(nz),np.arange(nx)),R.reshape(nz,nx),bounds_error=False,fill_value=None); at=lambda q:G0(np.c_[q[:,1]/STEP-lo[1],q[:,0]/STEP-lo[0]])
    cen=PI[idx[J],:2]+e*g[J,5:6]   # (the point of the middle line beside each node)
    cur=lambda hh:(at(cen+e*hh)-2*at(cen)+at(cen-e*hh))/hh**2
    keep=np.clip((cur(6.0)+cur(9.0)+cur(12.0))/3,-0.04,0.04)
    if deck: keep=keep*0
    I=lambda j:(j[:,None],np.ones((len(j),1)))
    # (1) level across: the slope sideways is the run's own, never more than LEAN
    add([(bil(Pj+nn*h),np.full(len(J),1/(2*h))),(bil(Pj-nn*h),np.full(len(J),-1/(2*h)))],s2[idx[J]],1.0*core)
    # (2) smooth along it
    h2=6.0
    add([(bil(Pj+e*h2),np.full(len(J),1/h2)),(bil(Pj),np.full(len(J),-2/h2)),(bil(Pj-e*h2),np.full(len(J),1/h2))],keep,np.full(len(J),0.55))
    # (2b) no ripples
    jg=np.where(inn&live&(gx.ravel()>0)&(gx.ravel()<nx-1)&(gz.ravel()>0)&(gz.ravel()<nz-1))[0]
    for dn in (1,nx): add([(I(jg+dn),np.full(len(jg),1/STEP**2)),(I(jg),np.full(len(jg),-2/STEP**2)),(I(jg-dn),np.full(len(jg),1/STEP**2))],np.zeros(len(jg)),np.full(len(jg),0.22))
    # (3) what it is now, along the middle
    jm=np.where(live&inn&(nd<0.4))[0]; add([(I(jm),np.ones(len(jm)))],R[jm],np.full(len(jm),0.004 if deck else 0.012))
    # (4) beside the runs: even banks, back to the hillside
    for d,dn in ((np.array([1,0]),1),(np.array([0,1]),nx)):
        a=np.arange(n); a=a[(gx.ravel()<nx-1) if dn==1 else (gz.ravel()<nz-1)]; b=a+dn
        kf=np.where(inn[a]&inn[b],0.02,0.16); add([(I(b),np.full(len(a),1/STEP)),(I(a),np.full(len(a),-1/STEP))],(R[b]-R[a])/STEP,kf)
    jo=np.where(live&~inn)[0]; add([(I(jo),np.ones(len(jo)))],R[jo],np.full(len(jo),0.0035))
    # (5) what stays
    jf=np.where(out_|(hold>0.02))[0]; add([(I(jf),np.ones(len(jf)))],R[jf],np.where(out_[jf],30,30*hold[jf]**2))
    if deck: add([(I(jd),np.ones(len(jd)))],td,np.full(len(jd),3.0))
    base=nr; A=sp.csr_matrix((np.concatenate(vals),(np.concatenate(rows),np.concatenate(cols))),shape=(nr,n)); b=np.concatenate(rhs)
    N=(A.T@A).tocsc(); B_=A.T@(b-A@R); H=sl.spsolve(N,B_,permc_spec='MMD_AT_PLUS_A')
    # (6) it goes down all the way: where it would climb now, it is held to a gentle fall (a few rounds)
    jc=np.where(inn&live&(nd<0.75)&(hold<.02))[0]; ec=g[jc,2:4]; h3=4.0; c1,v1=bil(P[jc]+ec*h3); c0,v0=bil(P[jc]-ec*h3); f=np.zeros(len(jc),bool)
    fall0=((R[c0]*v0).sum(1)-(R[c1]*v1).sum(1))/(2*h3); need=np.minimum(0.045,np.maximum(fall0,0.02))
    for it in range(6):
        T_=R+H; fall=((T_[c0]*v0).sum(1)-(T_[c1]*v1).sum(1))/(2*h3); nw=(fall<need-0.01)&~f
        if not nw.any(): break
        f|=nw; q=np.where(f)[0]; rr=np.repeat(np.arange(len(q)),4)
        D_=sp.csr_matrix((np.r_[v0[q].ravel(),-v1[q].ravel()]/(2*h3)*0.9,(np.r_[rr,rr],np.r_[c0[q].ravel(),c1[q].ravel()])),shape=(len(q),n))
        H=sl.spsolve((N+D_.T@D_).tocsc(),B_+D_.T@(need[q]*0.9-D_@R),permc_spec='MMD_AT_PLUS_A')
    H[out_]=0
    return k,P,H,R,inn,edge,hold
if __name__=='__main__':
    M,bad=stretches(); B=M[bad][:,2:4]; print('leaning places',bad.sum(),'of',len(M))
    from scipy.cluster.hierarchy import fcluster,linkage
    lab=fcluster(linkage(B,'single'),REACH*2+14,'distance'); jobs=[(i,B[lab==i]) for i in np.unique(lab)]; print(len(jobs),'areas',[len(j[1]) for j in jobs])
    if len(sys.argv)>1: jobs=[j for j in jobs if j[0] in [int(v) for v in sys.argv[1].split(',')]]
    with Pool(3) as p: out=p.map(solve,jobs,chunksize=1)
    np.savez('level.npz',k=np.concatenate([np.full(len(o[1]),o[0]) for o in out]),P=np.concatenate([o[1] for o in out]),H=np.concatenate([o[2] for o in out]),R=np.concatenate([o[3] for o in out]),inn=np.concatenate([o[4] for o in out]),edge=np.concatenate([o[5] for o in out]),hold=np.concatenate([o[6] for o in out]))
    for o in out:
        k,P,H,R,inn,edge,hold=o; c=P[np.argmax(np.abs(H))]
        print('area %2d (%6.0f,%6.0f) %6d points: change in the runs %.1f to %.1f m, beside them %.1f to %.1f, at things that stay %.2f, most at %.0f,%.0f'%(k,P[:,0].mean(),P[:,1].mean(),len(P),H[inn].min(),H[inn].max(),H[~inn].min(),H[~inn].max(),np.abs(H[hold>.9]).max() if (hold>.9).any() else 0,c[0],c[1]))

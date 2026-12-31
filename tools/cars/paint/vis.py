# which triangles of a car are seen from outside, and which from its seats (glass counts as shut): <car> -> paint/<car>.npz
import os
HERE=os.path.dirname(os.path.abspath(__file__))+'/'; WORK=os.environ.get('CARS_WORK','.').rstrip('/')+'/'   # (paint.sh)
import sys,json,numpy as np
sys.path.insert(0,HERE)
from mats import load,acc,parts
import numba as nb
@nb.njit(cache=True)
def fill(tri,W,H,z,ids):
    for t in range(len(tri)):
        a,b,c=tri[t]
        x0=max(0,int(min(a[0],b[0],c[0]))); x1=min(W-1,int(max(a[0],b[0],c[0]))+1); y0=max(0,int(min(a[1],b[1],c[1]))); y1=min(H-1,int(max(a[1],b[1],c[1]))+1)
        d=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(d)<1e-9: continue
        for y in range(y0,y1+1):
            for x in range(x0,x1+1):
                u=((b[1]-c[1])*(x+.5-c[0])+(c[0]-b[0])*(y+.5-c[1]))/d; v=((c[1]-a[1])*(x+.5-c[0])+(a[0]-c[0])*(y+.5-c[1]))/d; w=1-u-v
                if u<0 or v<0 or w<0: continue
                q=u*a[2]+v*b[2]+w*c[2]
                if q<z[y,x]: z[y,x]=q; ids[y,x]=t
@nb.njit(cache=True)
def cube(T,eye,R,F,near,z,ids):   # perspective: 1/depth interpolated; triangles clipped at the near plane
    for t in range(len(T)):
        P=np.zeros((3,3))
        for k in range(3):
            d=T[t,k]-eye
            for r in range(3): P[k,r]=R[r,0]*d[0]+R[r,1]*d[1]+R[r,2]*d[2]
        Q=np.zeros((4,3)); n=0
        for k in range(3):
            a=P[k]; b=P[(k+1)%3]
            if a[2]>near: Q[n]=a; n+=1
            if (a[2]>near)!=(b[2]>near):
                s=(near-a[2])/(b[2]-a[2]); Q[n]=a+(b-a)*s; n+=1
        for m in range(1,n-1):
            A=Q[0]; B=Q[m]; C=Q[m+1]
            ax=A[0]/A[2]*F+F; ay=F-A[1]/A[2]*F; bx=B[0]/B[2]*F+F; by=F-B[1]/B[2]*F; cx=C[0]/C[2]*F+F; cy=F-C[1]/C[2]*F
            x0=max(0,int(min(ax,bx,cx))); x1=min(2*F-1,int(max(ax,bx,cx))+1); y0=max(0,int(min(ay,by,cy))); y1=min(2*F-1,int(max(ay,by,cy))+1)
            d=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
            if abs(d)<1e-9: continue
            for y in range(y0,y1+1):
                for x in range(x0,x1+1):
                    u=((by-cy)*(x+.5-cx)+(cx-bx)*(y+.5-cy))/d; v=((cy-ay)*(x+.5-cx)+(ax-cx)*(y+.5-cy))/d; w=1-u-v
                    if u<0 or v<0 or w<0: continue
                    q=u/A[2]+v/B[2]+w/C[2]
                    if q>z[y,x]: z[y,x]=q; ids[y,x]=t
def run(path,fit,eyes,out):
    j,b=load(path); P=parts(j,b); M=np.array(fit,float).reshape(4,4).T
    V=[];Mt=[];Pi=[]
    for i,(n,m,v,f,p) in enumerate(P):
        w=(M[:3,:3]@v.T).T+M[:3,3]; V.append(w[f]); Mt.append(np.full(len(f),m)); Pi.append(np.full(len(f),i))
    V=np.concatenate(V); Mt=np.concatenate(Mt); Pi=np.concatenate(Pi); lo=V.reshape(-1,3).min(0); hi=V.reshape(-1,3).max(0); c=(lo+hi)/2; s=np.linalg.norm(hi-lo)
    N=np.cross(V[:,1]-V[:,0],V[:,2]-V[:,0]); N/=np.maximum(1e-12,np.linalg.norm(N,axis=1))[:,None]
    W=2600; seen=np.zeros((len(V),2),np.int64)   # pixels from outside on the front / the back of the triangle
    for el in (-4,12,32,58,86):
        for az in (range(0,360,30) if el<80 else (0,)):
            a,e=np.radians(az),np.radians(el); f=-np.array([np.sin(a)*np.cos(e),np.sin(e),np.cos(a)*np.cos(e)]); r=np.cross(f,[0,1,0]); r/=np.linalg.norm(r); u=np.cross(r,f); k=W/s
            X=V-c; T=np.stack([X@r*k+W/2,-(X@u)*k+W/2,X@f],-1); z=np.full((W,W),1e9); ids=np.full((W,W),-1,np.int64); fill(T,W,W,z,ids)
            cnt=np.bincount(ids[ids>=0],minlength=len(V)); fr=(N@f)<0; seen[fr,0]+=cnt[fr]; seen[~fr,1]+=cnt[~fr]
    ins=np.zeros((len(V),2),np.int64); F=700
    for eye in eyes:
        eye=np.array(eye,float); fr=((eye-V[:,0])*N).sum(1)>0
        for az,el in ((0,0),(90,0),(180,0),(270,0),(0,90),(0,-90)):
            a,e=np.radians(az),np.radians(el); f=np.array([np.sin(a)*np.cos(e),np.sin(e),np.cos(a)*np.cos(e)]); r=np.cross(f,[0,1,0]) if el==0 else np.array([1.,0,0]); u=np.cross(r,f); R=np.stack([r,u,f])
            z=np.zeros((2*F,2*F)); ids=np.full((2*F,2*F),-1,np.int64); cube(V,eye,R,F,0.02,z,ids)
            cnt=np.bincount(ids[ids>=0],minlength=len(V)); ins[fr,0]+=cnt[fr]; ins[~fr,1]+=cnt[~fr]
    np.savez(out,V=V,N=N,mat=Mt,part=Pi,out=seen,ins=ins)
    print(path.split('/')[-1],'tris',len(V),'box',np.round(lo,2),np.round(hi,2))
    for m in np.unique(Mt):
        q=Mt==m; o=seen[q].max(1)>0; i=ins[q].max(1)>0
        if (o|i).any(): print('  %2d %-34s tris %6d  outside %6d  inside %6d  both %6d'%(m,j['materials'][m]['name'][:34],q.sum(),o.sum(),i.sum(),(o&i).sum()))
if __name__=='__main__':
    car=sys.argv[1]; fits=json.load(open(HERE+'fits.json')); 
    eyes=[eval(e) for e in sys.argv[2:]]
    run(WORK+'plain/%s.glb'%car,fits[car]['fit'],eyes,WORK+'paint/%s.npz'%car)

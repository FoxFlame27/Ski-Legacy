# paint.py : the texture of the parts that come from the field (head, hair, hats): every texel's own point on the surface, its normal and its paint
import numpy as np, math, headsdf as H
from numba import njit, prange
from headsdf import field, extra, noise, hsh, sst, lerp3, HX, HY, hairh, strand
@njit(cache=True,fastmath=True)
def raster(UV,TRI,N,tid,bar):
    """triangle and weights of every texel (a texel and a half beyond the edges too)"""
    for t in range(len(TRI)):
        a,b,c=TRI[t]; ax,ay=UV[a,0]*N-.5,UV[a,1]*N-.5; bx,by=UV[b,0]*N-.5,UV[b,1]*N-.5; cx,cy=UV[c,0]*N-.5,UV[c,1]*N-.5
        D=(bx-ax)*(cy-ay)-(cx-ax)*(by-ay)
        if abs(D)<1e-9: continue
        l=max(math.hypot(bx-ax,by-ay),math.hypot(cx-bx,cy-by),math.hypot(ax-cx,ay-cy)); e=min(.6,1.5*l/abs(D))
        for y in range(max(0,int(min(ay,by,cy))-2),min(N-1,int(max(ay,by,cy))+3)+1):
            for x in range(max(0,int(min(ax,bx,cx))-2),min(N-1,int(max(ax,bx,cx))+3)+1):
                w1=((x-ax)*(cy-ay)-(cx-ax)*(y-ay))/D; w2=((bx-ax)*(y-ay)-(x-ax)*(by-ay))/D; w0=1-w1-w2; m=min(w0,w1,w2)
                if m<-e: continue
                if tid[y,x]>=0 and (m<0) : 
                    if min(bar[y,x,0],bar[y,x,1],bar[y,x,2])>=m: continue
                tid[y,x]=t; bar[y,x,0]=w0; bar[y,x,1]=w1; bar[y,x,2]=w2
@njit(cache=True,fastmath=True,inline='always')
def F(x,f,z,q,k,p,fine):
    return field(x,f,z,q,0) if k==0 else extra(x,f,z,q,k,p[0],p[1],p[2],fine)
@njit(cache=True,fastmath=True,inline='always')
def G2(a,s): return math.exp(-a*a/(s*s))
@njit(cache=True,fastmath=True)
def skin(x,f,z,nz,q,C,o):
    """C: 0-2 skin, 3-5 hair, 6 stubble, 7 freckles, 8 scalp hair (0/1), 9 make-up"""
    ax=abs(x); age,child,fem=q[22],q[23],q[24]; noseL,noseW,mouthW,lip=q[8],q[9],q[14],q[13]; eg,es=q[18],q[16]
    r,g,b=C[0],C[1],C[2]; mz=-0.0705-.0015*(noseL-1)*20+child*.006; nzz=-0.0385*noseL; mw=0.0250*mouthW; w=q[0]
    m1=noise(x*70,f*70,z*70); m2=noise(x*260,f*260,z*260); m3=noise(x*900,f*900,z*900)
    k=1+.055*m1+.045*m2+.035*m3; r*=k; g*=k*(1-.03*m1); b*=k*(1-.04*m1)
    face=sst(.01,.04,f)
    red=.42*math.exp(-((ax-.043*w)/.017)**2-((z+.034)/.016)**2)*face+.45*math.exp(-(ax/.013)**2-((z-nzz)/.012)**2)*sst(.085,.098,f)+.40*sst(.068*w,.076*w,ax)*sst(-.03,-.0,f+.02)+.10*math.exp(-(ax/.02)**2-((z+.10)/.014)**2)*face
    red*=(1+.5*m2+.3*m3); red=max(0.0,min(.75,red)); r*=1-.05*red; g*=1-.40*red; b*=1-.38*red
    yl=.10*sst(.03,.06,z)*face; b*=1-yl; r*=1+.02*yl
    ez=z; ex=ax-.0315*eg; so=math.exp(-(ex/.019)**2-((ez-.001)/.0115)**2)*face; r*=1-.20*so; g*=1-.28*so; b*=1-.20*so
    bag=math.exp(-((ex+.002)/.014)**2-((ez+.0125)/.0045)**2)*face*(.6+.8*age); r*=1-.10*bag; g*=1-.16*bag; b*=1-.09*bag
    if C[9]>0: cr=math.exp(-(ex/.016)**2-((ez-.0085)/.0045)**2)*face*C[9]; r*=1-.35*cr; g*=1-.45*cr; b*=1-.40*cr
    # lips
    t=ax/mw
    if t<1.06 and f>.07:
        up=mz+(.0098-.0022*math.exp(-(ax/.0035)**2)-.0014*sst(.2,.0,t)*0)*max(0.0,1-t**1.7)*(.6+.4*lip); lo=mz-.0112*max(0.0,1-t**2.0)*(.6+.4*lip); d=min(up-z,z-lo); l=sst(-.0009,.0010,d)
        ln=noise(x*1500,z*160,3.)*.5+.5*noise(x*3200,z*300,5.)
        lr,lg,lb=(.40,.150,.130) if fem>.5 else (.40,.185,.150)
        if child>.5: lr,lg,lb=.46,.19,.16
        if C[9]>0: lr,lg,lb=.36,.075,.075
        kk=.62*(1+.12*ln)*(C[0]/.60*.4+.6); l*=.80*(1-.35*age); r=r*(1-l)+lr*l*1.05*(1+.10*ln); g=g*(1-l)+lg*l*(1+.12*ln); b=b*(1-l)+lb*l*(1+.12*ln)
        s=math.exp(-((z-mz+(ax/mw)**2*.0006)/.0009)**2); r*=1-.60*s; g*=1-.70*s; b*=1-.70*s
    # nostrils
    ns=math.exp(-((ax-.0072*noseW)/.0030)**2-((z-nzz+.0100)/.0028)**2)*sst(.085,.09,f); r*=1-.75*ns; g*=1-.85*ns; b*=1-.85*ns
    # lashes and the wet edge
    hw=.0150*es; dx=ax-.0315*eg; tt=dx/hw+.06; 
    if abs(tt)<1.25 and f>.06:
        a=min(1.0,abs(tt)); eo=q[15]; u=(.0054*eo*(1-a**2.3)-.0012*(tt+.2))*es+q[17]*dx+.0002; v=(-.0048*(1-a**2.0)-.0010*(-tt+.2)*.6)*es+q[17]*dx
        la=sst(.0021+.0007*fem,.0002,z-u)*sst(-.0022,-.0004,z-u)*sst(1.18,.96,abs(tt)); la*=.90-.25*(1-fem)*(1-0*child); le=math.exp(-((z-v+.0006)/.0009)**2)*sst(1.15,.9,abs(tt))*(.35+.25*fem)
        for e,cr,cg,cb in((la,.018,.012,.010),(le,.10,.045,.035)): r=r*(1-e)+cr*e; g=g*(1-e)+cg*e; b=b*(1-e)+cb*e
        ti=math.exp(-((dx+hw*.95)/.0020)**2-((z+.0012)/.0018)**2); r=r*(1-ti*.6)+.45*ti*.6; g=g*(1-ti*.6)+.17*ti*.6; b=b*(1-ti*.6)+.15*ti*.6
    # brows: strokes along the arch
    bx=ax-.0315*eg
    if f>.045 and abs(bx)<.030 and .004<z<.034:
        zb=.0168+.0022*fem+.0035*(1-((bx-.004)/.022)**2)-.0004*age+.0010*child*-1; hb=(.0040-.0014*fem-.0012*child+.0008*age)*sst(-.0255,-.0185,bx)*sst(.0225,-.004,bx)
        dz=z-zb; m=sst(hb+.0006,hb*.45,abs(dz)) if hb>.0003 else 0.0
        s=noise(bx*2300-dz*1400,dz*2300+bx*500,1.+(x>0)*9)*.6+noise(bx*4200-dz*2600,dz*3600+bx*900,4.)*.5; m*=sst(-.38,.25,s+.25*(m-.4)); m*=.86*(1-.35*child-.18*fem)
        r=r*(1-m)+C[3]*.75*m; g=g*(1-m)+C[4]*.72*m; b=b*(1-m)+C[5]*.70*m
    # stubble
    if C[6]>0:
        upl=lerp3(f,np.array([-.02,.005,.030,.050,.070,.10]),np.array([.0,-.010,-.040,-.052,-.051,-.048]),6); lz=((ax/.0255)**2+((z-mz)/.0100)**2)
        m=sst(.006,-.010,z-upl)*sst(.9,1.6,lz)*sst(-.022,.004,f)*sst(-.165,-.135,z)*(1+.35*m1); d=sst(.10,.55,noise(x*2600,f*2600,z*2600)); m*=C[6]
        a=m*(.22+.50*d); r=r*(1-a)+.115*a; g=g*(1-a)+.095*a; b=b*(1-a)+.090*a
    if C[7]>0:
        m=sst(.42,.62,noise(x*420,f*420,z*420))*C[7]*math.exp(-((ax-.024)/.028)**2-((z+.022)/.016)**2)*face; g*=1-.35*m; b*=1-.45*m; r*=1-.16*m
    if age>.3:
        m=sst(.55,.75,noise(x*170,f*170,z*170+3))*sst(.0,.04,z)*(age-.2)*.5; g*=1-.30*m; b*=1-.38*m; r*=1-.18*m
    ro=.63+.06*m2-.07*math.exp(-(ax/.02)**2)*face+.0*nz
    if t<1.0 and abs(z-mz)<.011 and f>.08: ro=.50
    if C[8]>0:
        line=lerp3(f,HX,HY,9); m=sst(-.004,.008,z-line+noise(x*160,f*160,z*60)*.0035); 
        r=r*(1-m)+C[3]*.6*m; g=g*(1-m)+C[4]*.6*m; b=b*(1-m)+C[5]*.6*m; ro=ro*(1-m)+.7*m
    o[0]=r;o[1]=g;o[2]=b;o[3]=ro
@njit(cache=True,parallel=True,fastmath=True)
def fill(tid,bar,T0,T1,TRI,P,NR,UV,kind,q,p,C,col,rough,nor,eye):
    """P, NR: the low mesh's points / normals in the field's frame. kind 9: the eyes (eye: x of the ball, f, r, iris rgb)"""
    N=tid.shape[0]
    for y in prange(N):
        o=np.zeros(4)
        for x_ in range(N):
            t=tid[y,x_]
            if t<T0 or t>=T1: continue
            a,b,c=TRI[t]; w0,w1,w2=bar[y,x_]; X=P[a]*w0+P[b]*w1+P[c]*w2; n0=NR[a]*w0+NR[b]*w1+NR[c]*w2; n0=n0/(math.sqrt((n0*n0).sum())+1e-12)
            if kind==10:   # (a lock of hair: X = across -1..1, which, along 0..1)
                u,i_,v=X[0],math.floor(X[1]+.5),X[2]; e=.04
                h0=noise(u*3.2+i_*9.3,v*1.6,1.+i_)*.55+noise(u*8+i_*5.1,v*2.6,4.+i_)*.45; h1=noise((u+e)*3.2+i_*9.3,v*1.6,1.+i_)*.55+noise((u+e)*8+i_*5.1,v*2.6,4.+i_)*.45
                k=(1+.13*(hsh(int(i_),3,7)*2-1)+.32*h0)*(.74+.28*sst(.0,.35,v)+.08*v)*(1-.10*u*u); k=max(.25,k); gr=C[10]*(.5+.5*noise(u*7+i_*3.7,v*2,9.))
                for c_ in range(3): col[y,x_,c_]=C[3+c_]*k*(1-gr)+(.34-.01*c_)*gr*k
                rough[y,x_]=.70+.10*h0; nx=max(-.45,min(.45,-(h1-h0)/e*.16)); nor[y,x_,0]=nx; nor[y,x_,1]=0; nor[y,x_,2]=math.sqrt(1-nx*nx); continue
            if kind==9:
                s=1.0 if X[0]>0 else -1.0; dx,df,dz=X[0]-s*eye[0],X[1]-eye[1],X[2]; l=math.sqrt(dx*dx+df*df+dz*dz)+1e-9; an=math.acos(max(-1.0,min(1.0,df/l))); ph=math.atan2(dz,dx)
                v=noise(ph*3,an*9,s*3.)*.5+.5; wx=dx/l
                r,g,bb=.56,.49,.45; ve=sst(.80,.98,1-abs(noise(ph*5+an*3,an*6,2.+s)))*sst(.5,.9,an); g*=1-.35*ve; bb*=1-.35*ve; co=sst(.55,.95,abs(wx)); r*=1-.10*co; g*=1-.28*co; bb*=1-.26*co
                if an<.53:
                    fb=noise(ph*14,an*7,s)*.5+noise(ph*34,an*5,s+4)*.35; k=.75+.55*fb+.35*sst(.42,.25,an); lr=sst(.40,.50,an); r=eye[3]*k*(1-.85*lr); g=eye[4]*k*(1-.85*lr); bb=eye[5]*k*(1-.85*lr); e=sst(.50,.53,an); r=r*(1-e)+.45*e; g=g*(1-e)+.40*e; bb=bb*(1-e)+.37*e
                pu=sst(.205,.180,an); r*=1-pu; g*=1-pu; bb*=1-pu
                sh=1-.55*sst(.0008,.0052,dz)-.12*sst(-.003,-.0058,dz); col[y,x_,0]=r*sh; col[y,x_,1]=g*sh; col[y,x_,2]=bb*sh; rough[y,x_]=.07; nor[y,x_,0]=0; nor[y,x_,1]=0; nor[y,x_,2]=1; continue
            # onto the surface
            x,f,z=X[0],X[1],X[2]
            for it in range(4):
                d=F(x,f,z,q,kind,p,0); 
                if abs(d)<.00004: break
                d=max(-.002,min(.002,d*1.05)); x-=n0[0]*d; f-=n0[1]*d; z-=n0[2]*d
            e=.0004; gm=max(.35,min(1.4,(F(x+n0[0]*e,f+n0[1]*e,z+n0[2]*e,q,kind,p,0)-F(x-n0[0]*e,f-n0[1]*e,z-n0[2]*e,q,kind,p,0))/(2*e)))
            e=.00022 if kind else .00030; gx=F(x+e,f,z,q,kind,p,1)-F(x-e,f,z,q,kind,p,1); gf=F(x,f+e,z,q,kind,p,1)-F(x,f-e,z,q,kind,p,1); gz=F(x,f,z+e,q,kind,p,1)-F(x,f,z-e,q,kind,p,1)
            if kind==0:   # (pores)
                s=.00007*1.0*2; k1=2100.0
                gx-=(noise((x+e)*k1,f*k1,z*k1)-noise((x-e)*k1,f*k1,z*k1))*s; gf-=(noise(x*k1,(f+e)*k1,z*k1)-noise(x*k1,(f-e)*k1,z*k1))*s; gz-=(noise(x*k1,f*k1,(z+e)*k1)-noise(x*k1,f*k1,(z-e)*k1))*s
            l=math.sqrt(gx*gx+gf*gf+gz*gz)+1e-12; gx/=l; gf/=l; gz/=l
            if gx*n0[0]+gf*n0[1]+gz*n0[2]<-.1: gx,gf,gz=n0[0],n0[1],n0[2]
            # tangent frame of the low mesh
            E1=P[b]-P[a]; E2=P[c]-P[a]; u1,v1=UV[b,0]-UV[a,0],UV[b,1]-UV[a,1]; u2,v2=UV[c,0]-UV[a,0],UV[c,1]-UV[a,1]; D=u1*v2-u2*v1; s=1.0 if D>0 else -1.0
            T=(E1*v2-E2*v1)*s; Bt=(E2*u1-E1*u2)*s; T=T-n0*(T*n0).sum(); T=T/(math.sqrt((T*T).sum())+1e-15); Bt=Bt-n0*(Bt*n0).sum(); Bt=Bt-T*(Bt*T).sum(); Bt=Bt/(math.sqrt((Bt*Bt).sum())+1e-15)
            nx=gx*T[0]+gf*T[1]+gz*T[2]; ny=gx*Bt[0]+gf*Bt[1]+gz*Bt[2]; nz_=max(.15,gx*n0[0]+gf*n0[1]+gz*n0[2]); l=math.sqrt(nx*nx+ny*ny+nz_*nz_); nor[y,x_,0]=nx/l; nor[y,x_,1]=ny/l; nor[y,x_,2]=nz_/l
            # small hollows are darker
            ao=0.0; wt=.55
            for i in range(3): s=.0022*(2.0**i); ao+=wt*max(0.0,s*.93-F(x+gx*s,f+gf*s,z+gz*s,q,kind,p,0)/gm)/s; wt*=.6
            ao=max(.25,1-.85*ao) if kind else max(.70,1-.42*ao)
            if kind==0: skin(x,f,z,gz,q,C,o)
            elif kind in(1,4,5):
                st=int(p[1]) if kind==1 else 0; u,v=strand(x,f,z,st)
                if kind==4 and z<-.01: u=math.atan2(x,-(f+.016))*.085
                if kind==5: u=math.atan2(x,f+.02)*.09
                k=1+.30*noise(u*160+z*6,z*9,2.)+.28*noise(u*700,z*18,4.)+.24*noise(u*1100,z*22,6.); h=hairh(x,f,z,st,1)/.003; k*=.86+.20*h; k*=1+.25*sst(.0,-.12,z)*(kind==4)
                gr=C[10]*(.5+.5*noise(u*950,z*16,9.)) ; o[0]=C[3]*k*(1-gr)+.34*gr*k; o[1]=C[4]*k*(1-gr)+.33*gr*k; o[2]=C[5]*k*(1-gr)+.32*gr*k; o[3]=.78+.08*noise(u*900,z*30,1.)
            else:
                k=1+.08*noise(x*60,f*60,z*60)+.10*noise(x*700,f*700,z*700)+.10*noise(x*2200,f*2200,z*2200); 
                pc=0.0
                if kind==2 and p[1]>0 and z>.112: pc=1.0
                if kind in(2,3) and C[14]>0:   # (a knitted band in the second colour)
                    pl=H.hplane(f,z,int(kind)); st_=pl-.064 if kind==2 else pl-.030; w_=.010; pc=max(pc,1.0 if (abs(st_-.012)<w_*.5) or (kind==2 and abs(st_-.030)<w_*.3) else 0.0)
                if kind==7 and C[14]>0: pc=1.0 if math.sin(math.atan2(x,f)*9)>.55 else 0.0
                o[0]=(C[11]*(1-pc)+C[15]*pc)*k; o[1]=(C[12]*(1-pc)+C[16]*pc)*k; o[2]=(C[13]*(1-pc)+C[17]*pc)*k; o[3]=.93
            col[y,x_,0]=o[0]*(ao*.85+.15); col[y,x_,1]=o[1]*ao; col[y,x_,2]=o[2]*ao; rough[y,x_]=o[3]

# headsdf.py : a person's head as one continuous signed distance field (numba), taken off at 1 mm by surface nets, with painted skin.
# Local frame of the field: metres, x the person's left, f forward, z up; origin between the pupils' height and the ear axis.
import numpy as np, math
from numba import njit, prange
@njit(cache=True,fastmath=True,inline='always')
def smin(a,b,k):
    h=max(k-abs(a-b),0.0)/k; return min(a,b)-h*h*k*.25
@njit(cache=True,fastmath=True,inline='always')
def smax(a,b,k):
    h=max(k-abs(a-b),0.0)/k; return max(a,b)+h*h*k*.25
@njit(cache=True,fastmath=True,inline='always')
def ell(x,f,z,cx,cf,cz,rx,rf,rz):
    a=(x-cx);b=(f-cf);c=(z-cz)
    k0=math.sqrt((a/rx)**2+(b/rf)**2+(c/rz)**2); k1=math.sqrt((a/(rx*rx))**2+(b/(rf*rf))**2+(c/(rz*rz))**2)+1e-9
    return k0*(k0-1)/k1 if k0>1e-6 else -min(rx,rf,rz)
@njit(cache=True,fastmath=True,inline='always')
def cone(x,f,z,ax,af,az,bx,bf,bz,r0,r1):
    px,pf,pz=x-ax,f-af,z-az; dx,df,dz=bx-ax,bf-af,bz-az
    t=(px*dx+pf*df+pz*dz)/(dx*dx+df*df+dz*dz+1e-12); t=min(1.0,max(0.0,t))
    return math.sqrt((px-dx*t)**2+(pf-df*t)**2+(pz-dz*t)**2)-(r0+(r1-r0)*t)
@njit(cache=True,fastmath=True,inline='always')
def sst(a,b,x):
    t=min(1.0,max(0.0,(x-a)/(b-a))); return t*t*(3-2*t)
# parameters (index into the array q)
NAMES=['w','jawW','jawD','chinW','chinF','cheekbone','cheekfat','brow','noseL','noseW','noseF','noseUp','bridge','lip','mouthW','eyeOpen','eyeSize','eyeTilt','eyeGap','ear','neck','adam','age','child','fem','smile','lidfold','chinL','foreh','hollow']
DEF=dict(w=1,jawW=1,jawD=1,chinW=1,chinF=0,cheekbone=1,cheekfat=1,brow=1,noseL=1,noseW=1,noseF=1,noseUp=0,bridge=1,lip=1,mouthW=1,eyeOpen=1,eyeSize=1,eyeTilt=0,eyeGap=1,ear=1,neck=1,adam=1,age=0,child=0,fem=0,smile=0,lidfold=1,chinL=0,foreh=0,hollow=0)
@njit(cache=True,fastmath=True)
def field(x,f,z,q,part):
    """part 0: the skin; 1: without lids and lips (for hats, hair)"""
    w,jawW,jawD,chinW,chinF,cheekbone,cheekfat,brow,noseL,noseW,noseF,noseUp,bridge,lip,mouthW,eyeOpen,eyeSize,eyeTilt,eyeGap,ear,neck,adam,age,child,fem,smile,lidfold,chinL,foreh,hollow=q
    ax=abs(x); sx=ax/w
    cz=-0.112-chinL+child*.012      # the chin's underside
    # --- the skull
    d=ell(sx,f,z,0,-0.0085,0.030,0.0755,0.0970,0.083)
    d=smin(d,ell(sx,f,z,0,0.034+foreh*.4,0.036,0.063,0.0565+foreh*.6,0.054),0.030)
    d=smin(d,ell(sx,f,z,0.026,0.060,0.055,0.030,0.030,0.030),0.022)               # frontal eminences
    # --- the face's mass
    d=smin(d,ell(sx,f,z,0,0.026,-0.030,0.060,0.0585,0.066),0.030)
    d=smax(d,-ell(sx,f,z,0.0865,0.047,0.020,0.0145+hollow*.004,0.028,0.026),0.016)  # temples
    d=smin(d,ell(sx,f,z,0.0490,0.0160,-0.0420,0.0165-.0045*fem-.004*child-.0045*hollow,0.0300,0.0340),0.020)          # the chewing muscle
    # --- the lower jaw: branch, angle, body, chin
    jw=0.0500*jawW; jz=-0.062-0.006*jawD
    d=smin(d,cone(sx,f,z,0.0600,-0.004,-0.014,jw+.002,0.000,jz,0.0110,0.0120),0.024)
    d=smin(d,cone(sx,f,z,jw,0.001,jz,0.0150*chinW,0.0665+chinF,cz+0.0145,0.0125,0.0150),0.026)
    d=smin(d,ell(sx,f,z,0,0.0720+chinF,cz+0.0165,0.0200*chinW,0.0155,0.0155),0.016)
    d=smin(d,ell(sx,f,z,0,0.030,cz+0.030,0.040,0.045,0.022),0.030)                 # the floor of the mouth
    # --- cheekbones and cheeks
    d=smin(d,ell(sx,f,z,0.0455,0.0565,-0.0225,0.0205,0.0185*cheekbone,0.0135),0.022)
    d=smin(d,cone(sx,f,z,0.054,0.046,-0.019,0.0665,0.008,-0.010,0.0085,0.0065),0.020)
    fat=0.0245*(0.86+0.14*cheekfat)+child*.0035
    d=smin(d,ell(sx,f,z,0.0355,0.0480+child*.004,-0.0530,0.0265,fat,0.0300),0.024)
    d=smin(d,ell(sx,f,z,0,0.0660,-0.0590,0.0310,0.0275,0.0270),0.020)               # the teeth's barrel
    # --- the brow
    d=smin(d,cone(sx,f,z,0.0110,0.0870+.0015*brow,0.0175,0.0420,0.0700+.0015*brow,0.0195,0.0070*(.72+.28*brow),0.0065*(.72+.28*brow)),0.020)
    # --- the eye sockets
    ex=0.0315*eyeGap; ez=0.0; er=0.0120*eyeSize; ef=0.0655+child*.002
    d=smax(d,-ell(sx*w,f,z,ex+.0005,0.0930,0.0005,0.0185,0.0165,0.0120),0.014)
    d=smax(d,-ell(sx*w,f,z,0.0165,0.0960,0.0015,0.0070,0.0120,0.0085),0.010)      # the inner corner's hollow
    # --- the nose
    nz=-0.0385*noseL; nf=0.1010+0.0065*noseF
    d=smin(d,cone(ax,f,z,0,0.0815+.0035*bridge,0.004,0,nf-.0105,nz+.010,0.0060+.0008*noseW,0.0080),0.012)
    d=smin(d,cone(ax,f,z,0,nf-.0110,nz+.010,0,nf-.0095,nz+noseUp*.004,0.0080,0.0098*(.6+.4*noseW)),0.008)
    d=smin(d,ell(ax,f,z,0.0050*noseW,nf-.0068,nz-.0010+noseUp*.004,0.0062,0.0062,0.0060),0.006)
    d=smin(d,ell(ax,f,z,0.0108*noseW,0.0790,nz+.013,0.0085,0.0140,0.0190),0.013)
    d=smin(d,ell(ax,f,z,0.0128*noseW,0.0885,nz-.0040,0.0058,0.0100,0.0068),0.0048)    # wings
    d=smin(d,cone(ax,f,z,0,nf-.0110,nz-.0068,0,0.0880,nz-.0105,0.0040,0.0040),0.005)   # septum
    d=smax(d,-ell(ax,f,z,0.0072*noseW,0.0940,nz-.0098,0.0034,0.0062,0.0052),0.0022)   # nostrils
    # --- mouth
    mz=-0.0705-.0015*(noseL-1)*20+child*.006; mw=0.0250*mouthW; cor=mz-.0006+smile*.0035; mc=0.0790+smile*-.001
    if part==0:
        # the lips roll: upper with its bow, lower fuller
        lu=0.0049*(.55+.45*lip); ll=0.0062*(.55+.45*lip)
        d=smax(d,-cone(ax,f,z,0,0.1005,mz+.0175,0,0.0998,mz+.0085,0.0030,0.0036),0.0042)          # philtrum
        u=cone(ax,f,z,0.0052,0.0921,mz+.0036,mw*.62,0.0872,mz+.0026,lu,lu*.86); u=smin(u,cone(ax,f,z,mw*.62,0.0872,mz+.0026,mw,mc-.001,cor+.0010,lu*.86,0.0016),0.003)
        u=smin(u,ell(ax,f,z,0,0.0933,mz+.0022,0.0050,0.0042,0.0036*(.55+.45*lip)),0.004)
        l=cone(ax,f,z,0.0045,0.0908,mz-.0060*(.6+.4*lip),mw*.60,0.0860,mz-.0044*(.6+.4*lip),ll,ll*.80); l=smin(l,cone(ax,f,z,mw*.60,0.0860,mz-.0044,mw,mc-.001,cor-.0010,ll*.80,0.0014),0.003)
        d=smin(d,u,0.0050); d=smin(d,l,0.0052)
        m=cone(ax,f,z,0,0.0985,mz-.0002,mw*.55,0.0925,mz-.0006,0.0011,0.0010); m=min(m,cone(ax,f,z,mw*.55,0.0925,mz-.0006,mw*1.02,0.0830,cor,0.0010,0.0012))
        # (a slit going in between the lips)
        zz=mz-.0002-(ax/mw)**2*(mz-cor); s=max(abs(z-zz)-0.00035,max(ax-mw*1.0,0.0800-f)); d=smax(d,-s,0.0030)
        d=smax(d,-ell(ax,f,z,mw*1.06,0.0865,cor-.0008,0.0018,0.0034,0.0017),0.006)                        # the corners
    d=smax(d,-ell(ax,f,z,0,0.0985+chinF*.5,mz-.0190,0.0170,0.0068,0.0046),0.011)                            # under the lower lip
    # --- the folds from the nose to the mouth, with age (and a smile)
    fo=0.0009+0.0024*age+0.0014*smile-.0006*child
    d=smax(d,-cone(ax,f,z,0.0215*noseW,0.0855,nz-.004,0.0335*mouthW,0.0755,mz+.004,fo*.5,fo*.40),0.0035+0.0040*age)
    if age>.2:
        a=(age-.2)/.8
        d=smin(d,ell(ax,f,z,0.0420,0.0520,-0.0820,0.0130,0.0150,0.0120),0.018*a+.001)                       # jowls
        d+=0.0009*a*math.exp(-((ax-0.0315-(z-mz)*.18)/0.0016)**2)*sst(mz-.026,mz-.016,z)*sst(mz-.001,mz-.007,z)*sst(.05,.06,f)
        for i in range(3):
            zz=0.044+0.0125*i+0.0022*math.sin(x*60+i*2.1)+.0012*math.sin(x*173+i); d+=0.00040*a*math.exp(-((z-zz)/0.0011)**2)*sst(0.050,0.028,ax)*sst(.05,.07,f)
        d+=0.0007*a*math.exp(-((ax-0.0062-(z-.018)*.10)/0.0010)**2)*sst(0.010,0.016,z)*sst(0.036,0.028,z)*sst(.06,.08,f)    # frown
        for i in range(4):
            t=-.5+.33*i; dx=ax-0.049; zz=0.002+dx*t*1.3; d+=0.00055*a*math.exp(-((z-zz)/0.0008)**2)*sst(0.0,0.004,dx)*sst(0.022,0.010,dx)
        d+=0.0008*a*math.exp(-((z+0.0135+(ax-.031)**2*-14)/0.0016)**2)*sst(.016,.022,ax)*sst(.046,.038,ax)*sst(.05,.06,f)       # bags
    # --- eyelids: a shell over the ball, cut by the almond between them
    if part==0:
        dx=ax-ex; r=math.sqrt(dx*dx+(f-ef)**2+(z-ez)**2)
        hw=0.0150*eyeSize; t=dx/hw+0.06; tt=min(1.0,abs(t)); 
        up=ez+(0.0054*eyeOpen*(1-tt**2.3)-0.0012*(t+.2))*eyeSize*(1 if t<0 else 1)+eyeTilt*dx+.0002; lo=ez+(-0.0048*(1-tt**2.0)-0.0010*(t*-1+.2)*.6)*eyeSize+eyeTilt*dx
        lid=r-(er+0.0021)
        # upper lid's roll and fold
        d=smin(d,lid,0.0065)
        crz=up+0.0062*lidfold; d+=0.0011*math.exp(-((z-crz)/0.0011)**2)*sst(1.12,.75,abs(t))*sst(.060,.068,f)*(1 if lidfold>0 else 0)
        d-=0.0007*math.exp(-((z-up-.0011)/0.0010)**2)*sst(1.05,.8,abs(t))*sst(.060,.068,f)
        d+=0.0006*math.exp(-((z-lo+.0060)/0.0014)**2)*sst(1.05,.7,abs(t))*sst(.060,.068,f)
        ap=max(max(z-up,lo-z),abs(dx+.0006)-hw*1.03); ap=max(ap,ef-f)
        d=smax(d,-ap,0.0010)
        d=max(d,-(r-er*1.004))                                    # (the ball itself is its own mesh)
        # the pink inner corner
        d=smin(d,ell(ax,f,z,ex-hw*.96,0.0725,ez-.0014,0.0022,0.0030,0.0015),0.0012)
    # --- ears
    if part==0 or part==1:
        ca,sa=math.cos(.20),math.sin(.20); ey,ezz=f+0.0095,z+0.0170; u=ey*ca-ezz*-sa; v=-ey*sa*1.0+ezz*ca   # (tilted back)
        S=ear*(1-.08*child); u/=S; v/=S; off=(ax-(0.0735*w+0.0035)-(-u)*0.42)/S          # (stands off behind)
        plate=ell(off,u,v,0,-0.001,0.002,0.0040,0.0165,0.0295)
        rim=1e9
        for i in range(9):
            a0=-0.75+i*.42; a1=a0+.42; c0,s0,c1,s1=math.cos(a0),math.sin(a0),math.cos(a1),math.sin(a1)
            rim=min(rim,cone(off,u,v,0.0032,0.0150*c0-.001,0.0275*s0+.003,0.0032,0.0150*c1-.001,0.0275*s1+.003,0.0026,0.0026))
        lobe=ell(off,u,v,0.0008,0.0040,-0.0265,0.0042,0.0080,0.0085)
        e=smin(plate,rim,0.0040); e=smin(e,lobe,0.0070)
        anti=min(cone(off,u,v,0.0030,-0.0070,-0.012,0.0036,-0.0062,0.008,0.0022,0.0024),cone(off,u,v,0.0036,-0.0062,0.008,0.0026,0.003,0.018,0.0024,0.0018)); e=smin(e,anti,0.0035)
        e=smax(e,-ell(off,u,v,0.0050,0.0035,-0.0055,0.0062,0.0070,0.0098),0.0030)      # concha
        e=smin(e,ell(off,u,v,0.0030,0.0118,-0.0050,0.0030,0.0036,0.0050),0.0030)        # tragus
        d=smin(d,e*S,0.0060)
    # --- the neck
    n0=0.0530*neck*(1-.06*fem); 
    nk=ell(ax,f+0.0100+(z+.12)*-.16,0,0,0,0,n0,n0*1.06,1.0) if False else math.sqrt((ax)**2+((f+0.0165-(z+.10)*.20)/1.15)**2)-n0*(1+0.20*sst(-.17,-.26,z))
    nk=smax(nk,z+0.030,0.03); d=smin(d,nk,0.022)
    d=smin(d,cone(ax,f,z,0.0590*(.3+.7*neck),-0.020,-0.040,0.0150,0.0250*neck,-0.205,0.0070*neck,0.0060*neck),0.022)     # sternomastoid
    if adam>0: d=smin(d,ell(ax,f,z,0,0.0340,-0.1450,0.0100,0.0070,0.0150),0.022*adam)
    return d
@njit(cache=True,parallel=True,fastmath=True)
def grid(X,F,Z,q,part):
    o=np.empty((len(X),len(F),len(Z)),np.float32)
    for i in prange(len(X)):
        for j in range(len(F)):
            for k in range(len(Z)): o[i,j,k]=field(X[i],F[j],Z[k],q,part)
    return o
@njit(cache=True,parallel=True,fastmath=True)
def grad(P,q,part,e):
    G=np.empty_like(P); D=np.empty(len(P))
    for i in prange(len(P)):
        x,f,z=P[i,0],P[i,1],P[i,2]; D[i]=field(x,f,z,q,part)
        G[i,0]=field(x+e,f,z,q,part)-field(x-e,f,z,q,part); G[i,1]=field(x,f+e,z,q,part)-field(x,f-e,z,q,part); G[i,2]=field(x,f,z+e,q,part)-field(x,f,z-e,q,part)
        n=math.sqrt(G[i,0]**2+G[i,1]**2+G[i,2]**2)+1e-12; G[i]/=n
    return D,G
def nets(V,org,h):
    """naive surface nets: quads round the sign changes"""
    s=V<0; nx,ny,nz=V.shape
    c=np.zeros((nx-1,ny-1,nz-1),np.int8)
    for a in(0,1):
        for b in(0,1):
            for d in(0,1): c+=s[a:nx-1+a,b:ny-1+b,d:nz-1+d]
    act=(c>0)&(c<8); idx=np.full(act.shape,-1,np.int64); I=np.argwhere(act); idx[act]=np.arange(len(I))
    acc=np.zeros((len(I),3)); cnt=np.zeros(len(I))
    for a0 in range(3):
        for u in(0,1):
            for v in(0,1):
                o=[0,0,0]; o[(a0+1)%3]=u; o[(a0+2)%3]=v; p=I+o; e=p.copy(); e[:,a0]+=1
                A=V[p[:,0],p[:,1],p[:,2]].astype(float); B=V[e[:,0],e[:,1],e[:,2]].astype(float); m=(A<0)!=(B<0); t=np.where(m,A/(A-B+1e-30),0)
                pt=np.array(o,float)[None].repeat(len(I),0); pt[:,a0]+=t; acc[m]+=pt[m]; cnt[m]+=1
    P=org+(I+acc/cnt[:,None])*h; Q=[]
    for a0 in range(3):
        b,d=(a0+1)%3,(a0+2)%3; sl=[slice(None)]*3; sl[a0]=slice(0,-1); s0=s[tuple(sl)]; sl[a0]=slice(1,None); s1=s[tuple(sl)]; E=np.argwhere(s0!=s1); E=E[(E[:,b]>0)&(E[:,d]>0)&(E[:,b]<V.shape[b]-1)&(E[:,d]<V.shape[d]-1)]
        inside=s[E[:,0],E[:,1],E[:,2]]
        def g(u,v): p=E.copy(); p[:,b]-=u; p[:,d]-=v; return idx[p[:,0],p[:,1],p[:,2]]
        q=np.stack([g(1,1),g(0,1),g(0,0),g(1,0)],1); q[~inside]=q[~inside][:,::-1]; Q.append(q)
    return P,np.concatenate(Q)
# ---------------------------------------------------------------- noise, hair, hats, neckwear
@njit(cache=True,fastmath=True,inline='always')
def hsh(i,j,k):
    n=(i*374761393+j*668265263+k*1274126177)&0xffffffff; n=((n^(n>>13))*1274126177)&0xffffffff; return ((n^(n>>16))&0xffff)/65535.0
@njit(cache=True,fastmath=True)
def noise(x,y,z):
    i,j,k=math.floor(x),math.floor(y),math.floor(z); a,b,c=x-i,y-j,z-k; a=a*a*(3-2*a);b=b*b*(3-2*b);c=c*c*(3-2*c); i,j,k=int(i),int(j),int(k); r=0.0
    for u in range(2):
        for v in range(2):
            for w in range(2): r+=(a if u else 1-a)*(b if v else 1-b)*(c if w else 1-c)*hsh(i+u,j+v,k+w)
    return r*2-1
@njit(cache=True,fastmath=True,inline='always')
def lerp3(x,X,Y,n):
    if x<=X[0]: return Y[0]
    for i in range(1,n):
        if x<X[i]: t=(x-X[i-1])/(X[i]-X[i-1]); return Y[i-1]+(Y[i]-Y[i-1])*t
    return Y[n-1]
HX=np.array([-.09,-.06,-.030,-.004,.010,.022,.045,.066,.09]); HY=np.array([-.088,-.082,-.050,.004,.006,.012,.050,.069,.063])
@njit(cache=True,fastmath=True)
def strand(x,f,z,style):
    """(across, along) of the hair's flow: down from the crown; style 1: from a side parting"""
    if style==1 and z>.03:
        return (f*1.0+.12*abs(x-.028)),x
    return math.atan2(x,-(f+.030))*.075,z
@njit(cache=True,fastmath=True)
def hairh(x,f,z,style,fine):
    u,v=strand(x,f,z,style); c=.0
    c+=noise(u*150+v*9,v*14,3.1)*.0020+noise(u*420+v*20,v*22,7.7)*.0011
    if fine: c+=noise(u*640+v*14,v*12,1.3)*.00050+noise(u*1050,v*18,5.3)*.00026
    return c
@njit(cache=True,fastmath=True)
def hatell(x,f,z,w,sl):
    d=ell(x/w,f+max(0.0,z-.04)*sl*.35,z,0,-0.0080,0.034,0.0840,0.1045,0.0915+.020*sl)
    return d
@njit(cache=True,fastmath=True,inline='always')
def hplane(f,z,kind):
    if kind==3: return z-(.034+(f-.09)*(.66 if f>0 else .45)+(0.0 if f>0 else -.0189))
    return z-(.0315+(f-.09)*.41)
@njit(cache=True,fastmath=True)
def extra(x,f,z,q,kind,p0,p1,p2,fine):
    """kind 1 short hair (p0 thickness, p1 style, p2 hat over it 0 none 1 beanie 3 band), 2 beanie (p0 slouch, p1 pompom), 3 headband,
    4 long hair (p0 length, p2 hat), 5 beard (p0 thickness), 6 neck warmer, 7 scarf"""
    w=q[0]; neck=q[20]; mz=-0.0705+q[23]*.006
    if kind==1 or kind==4:
        d1=field(x,f,z,q,1); T=p0 if kind==1 else .016
        line=lerp3(f,HX,HY,9); m=sst(-.004,.010,z-line+noise(x*160,f*160,z*60)*.0035)
        # (over the forehead the hair stands higher, at the temples and the neck it is short)
        th=T*(.42+.58*sst(.0,.075,z))*(1.0 if kind==4 else (.55+.45*sst(-.05,.03,z)))*(.30+.70*sst(.0,.036,z-line))
        h=hairh(x,f,z,int(p1),fine); d=d1-th*m-h*m+(1-m)*.004
        if kind==4:
            L=p0; zz=z+.02; rx=.080*w+.010*sst(.0,-.12,z); rf=.086+.006*sst(0,-.1,z); fc=-.016
            r=math.sqrt((x/rx)**2+((f-fc)/rf)**2); wave=noise(math.atan2(x,-(f-fc))*4,z*22,2.2)*.007
            ring=abs(r-1.0)*min(rx,rf)-(.0095+.006*sst(.0,-.08,z))*sst(-L-.012,-L+.07,z)-wave
            front=(f-.030-.018*sst(.0,-.10,z)); c=smax(ring,front,.010); c=smax(c,z-.02,.03); c=smax(c,-(z+L+noise(x*70,f*70,1.0)*.022),.012)
            u=math.atan2(x,-(f-fc))*.085; c-=noise(u*150+z*10,z*12,3.1)*.0028+noise(u*420+z*16,z*16,7.7)*.0013
            if fine: c-=noise(u*640+z*10,z*9,1.3)*.00050+noise(u*1050,z*13,5.3)*.00026
            d=smin(d,c,.012)
        if p2>0:   # (pressed flat under the hat)
            k=int(p2); pl=hplane(f,z,k); d=max(d,min(hatell(x,f,z,w,0)+.0035,1.0)*(1.0) if pl>.004 else d)
        return d
    if kind==2:
        e=hatell(x,f,z,w,p0); pl=hplane(f,z,2); ph=math.atan2(x,f+.008)
        fold=noise(ph*2.2,z*26,4.4)*.0022*sst(.05,.11,z)
        shell=smax(e-fold-(.0010*abs(math.cos(ph*46))*(1-sst(.09,.12,z)) if fine else 0),-(e+.0050),.002); shell=smax(shell,-(pl-.004),.003)
        br=smax(e-.0088-(.0014*abs(math.cos(ph*34)) if fine else 0)-noise(ph*3,z*20,9.)*.0010,-(e+.0040),.004); br=smax(br,-(pl),.006); br=smax(br,pl-.056-noise(ph*2,1.,2.)*.002,.007)
        d=min(shell,br)
        if fine: d-=noise(x*1400,f*1400,z*1400)*.00022
        if p1>0:
            r=math.sqrt(x*x+(f+.018+.03*p0)**2+(z-(.146+.012*p0))**2); a,b=math.atan2(x,f+.018),math.asin(max(-1.0,min(1.0,(z-(.146+.012*p0))/max(r,1e-6))))
            d=smin(d,r-.0265-noise(a*7,b*7,r*60)*.0052-(noise(a*26,b*26,r*200)*.0022 if fine else 0),.002)
        return d
    if kind==3:
        e=hatell(x,f,z,w,0); pl=hplane(f,z,3); ph=math.atan2(x,f+.008); d1=field(x,f,z,q,1)
        o=min(e,d1-.004) if False else e
        o=smin(o,d1-.0055,.010)
        rx=.080*w; r=math.sqrt((x/rx)**2+((f+.016)/.086)**2); o=smin(o,(r-1.0)*rx-.0185+.034*sst(-.012,.050,pl)+.03*sst(-.02,.03,f),.006)   # (over long hair at the sides and the back)
        d=smax(o-(.0011*abs(math.cos(ph*40)) if fine else 0)-noise(ph*3,z*20,9.)*.0007,-(o+.0095),.003); d=smax(d,-pl,.005); d=smax(d,pl-.074,.005)
        if fine: d-=noise(x*1400,f*1400,z*1400)*.00022
        return d
    if kind==5:
        d1=field(x,f,z,q,1); ax=abs(x)
        up=lerp3(f,np.array([-.02,.005,.030,.050,.070,.10]),np.array([.0,-.004,-.036,-.050,-.050,-.047]),6)
        lipz=((ax/.0225)**2+((z-(mz+.0002))/.0085)**2); m=sst(.0045,-.006,z-up+noise(x*140,f*140,z*140)*.004)*sst(.85,1.5,lipz)*sst(-.022,.0,f)
        m*=sst(-.160,-.128,z)
        T=p0*(.40+.60*sst(-.066,-.105,z)); u=math.atan2(x,f+.02)*.09; h=noise(u*260+z*8,z*30,1.)*.0016+noise(u*700,z*50,2.)*.0008+(noise(u*1000,z*30,3.)*.00035 if fine else 0)
        return d1-T*m-h*m+(1-m)*.004
    if kind==6 or kind==7:
        cf=-.0165+(z+.10)*.20; n0=.0530*neck; ph=math.atan2(x,f-cf); r=math.sqrt(x*x+((f-cf)/1.12)**2)
        if kind==6:
            top=-.086+.020*math.cos(ph)*-1.0+(-.004); top=-.094+.030*sst(.4,-.6,math.cos(ph)); R=n0+.012+.016*sst(-.15,-.09,z)*sst(-.2,.9,math.cos(ph))+.004*math.sin(z*150+ph*1.4+2*math.sin(ph*2))+noise(ph*2.,z*30,1.)*.004
            d=smax(r-R,-(r-R+.006),.003); d=smax(d,z-top,.006); d=smax(d,-(z+.215),.004)
            if fine: d-=noise(x*1200,f*1200,z*1200)*.0002
            return d
        d=1e9
        for i in range(3):
            a0=ph+i*2.1; zc=-.112-.024*i+.010*math.sin(a0)+.004*math.sin(3*a0+i); R=n0+.015+.004*i+.003*math.sin(2*a0+i)+.010*sst(-.2,1.,math.cos(ph))
            hh=.026+.004*math.sin(a0*2); tk=.0125+.0025*math.sin(a0*3+1)
            a,b=(r-R-(z-zc)*(-.35))/tk,(z-zc)/hh; k0=math.sqrt(a*a+b*b); s_=(k0-1)*tk*.75
            s_-=.0016*math.sin(b*7+math.sin(a0*3)*2)*sst(1.2,.6,abs(b))+noise(ph*5,z*60,i*3.)*.0018+((.0009*abs(math.cos(z*520+ph*3))) if fine else 0)
            d=smin(d,s_,.003)
        if fine: d-=noise(x*1200,f*1200,z*1200)*.00025
        return d
    return 1.0
@njit(cache=True,parallel=True,fastmath=True)
def egrid(X,F,Z,q,kind,p0,p1,p2):
    o=np.empty((len(X),len(F),len(Z)),np.float32)
    for i in prange(len(X)):
        for j in range(len(F)):
            for k in range(len(Z)): o[i,j,k]=extra(X[i],F[j],Z[k],q,kind,p0,p1,p2,0)
    return o
def part(q,kind,p0=0.,p1=0.,p2=0.,h=.0014,zmin=-.225,zmax=.128):
    if kind==4: zmin=-p0-.03
    if kind==2: zmax=.20
    b=.118 if kind==4 else .108
    X=np.arange(-b,b,h); F=np.arange(-.135,.135,h); Z=np.arange(zmin,zmax,h); V=egrid(X,F,Z,q,kind,p0,p1,p2)
    V[:,:,0]=np.maximum(V[:,:,0],.0005); P,Q=nets(V,np.array([X[0],F[0],Z[0]]),h); return P,Q
def params(**k): d=dict(DEF); d.update(k); return np.array([float(d[n]) for n in NAMES])
def head(q,h=.0011,zmin=-.225,part=0):
    X=np.arange(-.105,.105+h,h); F=np.arange(-.125,.125,h); Z=np.arange(zmin,.128,h)
    V=grid(X,F,Z,q,part); V[:,:,0]=np.maximum(V[:,:,0],.001); P,Q=nets(V,np.array([X[0],F[0],Z[0]]),h)
    for _ in range(2): D,G=grad(P,q,part,.0004); P=P-G*np.clip(D,-h,h)[:,None]*.9
    D,G=grad(P,q,part,.0005)
    return P,Q,G

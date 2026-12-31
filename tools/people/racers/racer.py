# racer.py : what a ski racer wears, each piece one continuous field: the tight race suit over an athlete's body, the start number's bib,
# the smooth race helmet. Taken off by surface nets, painted texel by texel (panels, seams, lettering are exact at any size).
# Body frame: metres at a person of 1.78 m (scale 1), x the person's left, y backwards (they face -y), z up. Helmet: the head's frame (headsdf).
import numpy as np, math
from numba import njit, prange
from scipy.interpolate import PchipInterpolator
import headsdf as H
from headsdf import smin, smax, ell, cone, sst, noise
Z0,DZ=.70,.005
#      z     half   front  back   centre  roundness
SEC=[(.70, .150, .082, .092, .012, 2.0),(.76, .156, .086, .096, .012, 2.0),(.84, .168, .098, .108, .011, 2.05),(.90, .174, .105, .116, .010, 2.1),(.95, .172, .105, .114, .008, 2.15),
     (1.00,.163, .102, .105, .005, 2.2),(1.05,.152, .099, .096, .003, 2.25),(1.10,.1465,.099, .090, .002, 2.3),(1.16,.150, .103, .091, .004, 2.3),(1.22,.160, .109, .097, .007, 2.3),
     (1.28,.171, .115, .105, .010, 2.35),(1.33,.177, .116, .110, .012, 2.35),(1.38,.174, .109, .111, .013, 2.3),(1.42,.158, .095, .105, .015, 2.2),(1.45,.130, .081, .094, .015, 2.1),
     (1.475,.097,.070, .081, .014, 2.0),(1.50, .072, .0625,.0705,.011, 2.0),(1.53,.0635,.0605,.0655,.007, 2.0),(1.56,.0615,.0595,.0635,.003, 2.0),(1.62,.0600,.0590,.0620,.000, 2.0)]
def table(chest=1.,waist=1.,hips=1.,neck=1.,wide=1.,belly=0.,**_):
    S=np.array(SEC); z=S[:,0]; m=PchipInterpolator([.70,.92,1.09,1.30,1.42,1.49,1.62],[hips,hips,waist,chest,chest*.5+wide*.5,neck,neck])(z)
    S=S.copy(); S[:,1]*=m*np.interp(z,[1.30,1.42,1.49],[1,wide,1]); S[:,2]*=m; S[:,3]*=m; S[:,2]+=belly*np.exp(-((z-1.10)/.09)**2); g=Z0+DZ*np.arange(int(round((1.62-Z0)/DZ))+1)
    return np.stack([PchipInterpolator(z,S[:,k])(np.clip(g,z[0],z[-1])) for k in range(1,6)],1)
def params(J,s,**b):
    """J: the person's joints (world), s its scale; b: measures"""
    P=lambda n: np.array(J[n],float)/s
    A,E,W,U,K,F=[P('Left'+n) for n in('Arm','ForeArm','Hand','UpLeg','Leg','Foot')]
    q=np.r_[A,E,W,U,K,F, b.get('limb',1.),b.get('fem',0.),b.get('leg',1.),P('neck')[2]-1.485,b.get('plate',1.),b.get('bust',0.)]
    wide=(A[0]/.185)*b.get('shoulders',1.); hw=(U[0]/.092)*.5+.5
    return q,table(b.get('chest',1.),b.get('waist',1.),b.get('hips',1.)*hw,b.get('neck',1.),wide,b.get('belly',0.))
@njit(cache=True,fastmath=True,inline='always')
def rcone(x,y,z,q,a,b,t0,t1,ox,oy,oz,r0,r1):
    """a capsule on the bone a-b between t0 and t1, moved by o"""
    ax,ay,az=q[a],q[a+1],q[a+2]; bx,by,bz=q[b]-ax,q[b+1]-ay,q[b+2]-az
    return cone(x,y,z,ax+bx*t0+ox,ay+by*t0+oy,az+bz*t0+oz,ax+bx*t1+ox,ay+by*t1+oy,az+bz*t1+oz,r0,r1)
@njit(cache=True,fastmath=True)
def body(x,y,z,q,T,arms):
    ax=math.sqrt(x*x+1e-7); L=q[18]; G=q[20]; dn=q[21]*sst(1.30,1.45,z); zt=z-dn
    k=(min(1.6199,max(.70,zt))-.70)/.005; i=min(int(k),len(T)-2); t=k-i
    a=T[i,0]*(1-t)+T[i+1,0]*t; f=T[i,1]*(1-t)+T[i+1,1]*t; b=T[i,2]*(1-t)+T[i+1,2]*t; cy=T[i,3]*(1-t)+T[i+1,3]*t; n=T[i,4]*(1-t)+T[i+1,4]*t
    dy=y-cy; bb=f if dy<0 else b; r=((ax/a)**n+(abs(dy)/bb)**n+1e-12)**(1/n); l=math.sqrt(ax*ax+dy*dy+1e-10); d=l-l/r
    d=smax(d,.770-z,.05)
    # --- the trunk's muscles: chest, back, seat
    if .95<z<1.60:
        d=smin(d,ell(ax,y,zt,.074,-.066,1.340,.074,.052,.052),.030)            # chest
        d=smin(d,ell(ax,y,zt,.118,.052,1.275,.052,.058,.115),.035)             # the broad back muscle
        d=smin(d,ell(ax,y,zt,.082,.080,1.385,.062,.036,.058),.030)             # shoulder blade
        d=smin(d,cone(ax,y,zt,.030,.018,1.515,q[0]-.030,.018,q[2]-q[21]+.018,.034,.034),.045)   # neck to shoulder
        if q[23]>0: d=smin(d,ell(ax,y,zt,.070,-.088,1.292,.056,.036+q[23],.054),.030)
    if .70<z<1.10:
        d=smin(d,ell(ax,y,z,q[9]-.006,q[10]+.062,q[11]+.004,.083*G,.070*G,.090),.040)   # seat
        d+=.010*math.exp(-(x/.011)**2)*sst(.045,.085,y)*sst(1.02,.95,z)*sst(.80,.86,z)   # its cleft
    # --- a leg
    if z<1.08:
        e=rcone(ax,y,z,q,9,12,0.,1.,0.,0.,0.,.0895*G,.0530*G)
        e=smin(e,rcone(ax,y,z,q,9,12,.18,.76,.017,-.024,0.,.0705*G,.0420*G),.030)      # the thigh's front, outside
        e=smin(e,rcone(ax,y,z,q,9,12,.14,.50,-.020,.006,0.,.071*G,.055*G),.030)      # inside
        e=smin(e,rcone(ax,y,z,q,9,12,.16,.84,.002,.030,0.,.061*G,.034*G),.030)       # behind
        e=smin(e,ell(ax,y,z,q[12]-.026,q[13]-.026,q[14]+.072,.027*G,.026*G,.044),.024)   # the drop over the knee
        e=smin(e,ell(ax,y,z,q[12]+.030,q[13]-.022,q[14]+.092,.024*G,.024*G,.052),.024)
        e=smin(e,ell(ax,y,z,q[12],q[13]-.034,q[14]+.004,.031*G,.027*G,.040),.016)        # kneecap
        e=smin(e,rcone(ax,y,z,q,12,15,0.,1.,0.,0.,0.,.0495*G,.034*G),.024)
        e=smin(e,rcone(ax,y,z,q,12,15,.12,.42,-.014,.022,0.,.041*G,.030*G),.022)     # calf, inner head
        e=smin(e,rcone(ax,y,z,q,12,15,.10,.36,.017,.021,0.,.038*G,.029*G),.022)      # outer head
        e=smax(e,.0145*sst(.850,.700,z)-ax,.012)                                       # (the legs stay two)
        d=smin(d,e,.050*sst(.74,.86,z)+.002) if z>.70 else e
    # --- an arm
    if arms and z>.90 and ax>.07:
        u=rcone(ax,y,z,q,0,3,0.,1.,0.,0.,0.,.0485*L,.0385*L)
        u=smin(u,ell(ax,y,z,q[0]+.003,q[1],q[2]-.020,.0555*L,.0585*L,.070),.026)      # deltoid
        u=smin(u,rcone(ax,y,z,q,0,3,.36,.80,.0,-.014,.0,.0365*L,.0330*L),.020)      # biceps
        u=smin(u,rcone(ax,y,z,q,0,3,.24,.72,.004,.015,-.002,.0375*L,.0325*L),.020)   # triceps
        u=smin(u,rcone(ax,y,z,q,3,6,0.,1.,0.,0.,0.,.0385*L,.0272*L),.020)
        u=smin(u,rcone(ax,y,z,q,3,6,.08,.46,.005,-.006,.004,.0375*L,.0310*L),.020)   # forearm
        u=smin(u,ell(ax,y,z,q[3]+.004,q[4]+.020,q[5]-.002,.022,.022,.026),.018)        # elbow
        d=smin(d,u,.052)
    return d
@njit(cache=True,fastmath=True,inline='always')
def plate(x,y,z,q):
    """the back protector under the suit: a rounded plate that shows"""
    ax=abs(x); w=.098-.030*sst(1.20,1.02,z)-.014*sst(1.34,1.43,z); m=min(w-ax,min(z-1.000,1.425-z)); return .0062*sst(.0,.020,m)*sst(.02,.05,y)*q[22]
@njit(cache=True,fastmath=True)
def folds(x,y,z,q):
    """the little creases of tight cloth: groin, back of the knee, inside of the elbow, armpit, waist (metres, shows in the light only)"""
    ax=abs(x); sd=1.0 if x>0 else 7.0; h=0.0
    n1=noise(x*9+sd,y*9,z*9)
    # groin: rays running up and outwards from the crotch
    gx,gz=ax-.012,z-.835; r=math.sqrt(gx*gx+gz*gz+1e-6); an=math.atan2(gz,gx); m=sst(.17,.05,r)*sst(.02,.05,r)*sst(.02,-.04,y); h+=m*.0011*math.sin(an*13+n1*1.6+r*20)
    m=sst(.20,.08,r)*sst(.03,.06,r)*sst(.03,.07,y)*sst(.90,.84,z); h+=m*.0008*math.sin(an*11+n1*2)
    # the knee's hollow and above the kneecap
    dz=z-q[14]; m=math.exp(-(dz/.050)**2)*sst(.0,.030,y-q[13]); h+=m*.0012*math.sin(dz*330+n1*2.4+ax*18)
    m=math.exp(-((dz-.070)/.030)**2)*sst(.0,-.030,y-q[13]); h+=m*.0005*math.sin(dz*300+n1*3)
    # the elbow
    ex,ey,ez=ax-q[3],y-q[4],z-q[5]; ux,uy,uz=q[6]-q[0],q[7]-q[1],q[8]-q[2]; l=math.sqrt(ux*ux+uy*uy+uz*uz); t=(ex*ux+ey*uy+ez*uz)/l
    if ax>.20 and z>.9: h+=math.exp(-(t/.040)**2)*sst(.012,-.020,ey)*.0011*math.sin(t*360+n1*2.5)+math.exp(-(t/.030)**2)*sst(.0,.020,ey)*.0006*math.sin(t*280+n1*3)
    # the armpit: rays round the arm
    px,pz=ax-(q[0]-.040),z-(q[2]-.105); r=math.sqrt(px*px+pz*pz+1e-6); an=math.atan2(pz,px); m=sst(.115,.03,r)*sst(.004,.02,r)
    if ax>.08 and z>1.15: h+=m*.0010*math.sin(an*9+n1*2.2)
    # the waist
    h+=math.exp(-((z-1.075)/.045)**2)*sst(.05,.11,ax)*.0007*math.sin(z*210+n1*3+ax*30)
    return h
@njit(cache=True,fastmath=True,inline='always')
def g1(a,w): return math.exp(-(a/w)*(a/w))
@njit(cache=True,fastmath=True)
def seams(x,y,z,q):
    """the suit's flat seams: a hand's breadth of anatomy each -> depth 0..1"""
    ax=abs(x); m=0.0
    if ax<.30 and z>.80:
        m=max(m,g1(x,.0012)*sst(.02,-.02,y)*sst(.862,.870,z)*.9)                                    # front zip
        s=(z-1.470)+(ax-.060)*1.55; m=max(m,g1(s*.54,.0011)*sst(1.285,1.30,z))                      # raglan
        if y>0: m=max(m,g1(z-1.030-.16*ax,.0011)*sst(.175,.165,ax))                                  # over the seat
    if z<.86:                                                                                         # the leg: outside, round the knee
        f=(z-q[14])/(q[11]-q[14]); cx=q[12]+(q[9]-q[12])*f if z>q[14] else q[12]+(q[15]-q[12])*(q[14]-z)/(q[14]-q[17]); cy=q[13]+(q[10]-q[13])*f if z>q[14] else q[13]+(q[16]-q[13])*(q[14]-z)/(q[14]-q[17])
        an=math.atan2(ax-cx,-(y-cy)); r=math.sqrt((ax-cx)**2+(y-cy)**2)
        m=max(m,g1((an-1.95)*r,.0011)*sst(.79,.77,z)); m=max(m,g1((an+1.45)*r,.0011)*sst(.80,.77,z))
        kz=(z-q[14]-.012)/.088; ka=an*r/.050; m=max(m,g1((math.sqrt(kz*kz+ka*ka+1e-9)-1)*.055,.0011)*(1.0 if abs(an)<1.4 else 0.0))
    if ax>.20 and z>.9:                                                                               # the sleeve: under the arm
        ux,uy,uz=q[6]-q[0],q[7]-q[1],q[8]-q[2]; l=math.sqrt(ux*ux+uy*uy+uz*uz); ux/=l;uy/=l;uz/=l; px,py,pz=ax-q[3],y-q[4],z-q[5]; t=px*ux+py*uy+pz*uz; wx,wy,wz=px-ux*t,py-uy*t,pz-uz*t
        an=math.atan2(wy,wx*uz*-1+wz*ux); r=math.sqrt(wx*wx+wy*wy+wz*wz); m=max(m,g1((abs(an)-2.75)*r,.0011)); m=max(m,g1(t-.052,.0010)*.8)
    return m
@njit(cache=True,fastmath=True)
def suit(x,y,z,q,T,fine):
    d=body(x,y,z,q,T,1)-.0015-plate(x,y,z,q)
    ax=abs(x); ux,uy,uz=q[6]-q[3],q[7]-q[4],q[8]-q[5]; l=math.sqrt(ux*ux+uy*uy+uz*uz)
    if ax>.30 and z>.8: d=smax(d,((ax-q[6])*ux+(y-q[7])*uy+(z-q[8])*uz)/l+.004,.004)      # the sleeve ends in the glove
    d=smax(d,.262-z,.004)                                                                   # the leg ends in the boot
    d=smax(d,z-q[21]-(1.5375+.24*(y-.01)),.004)                                             # the collar
    d-=.0011*g1(z-q[21]-(1.5325+.24*(y-.01)),.0030)
    if fine: d+=folds(x,y,z,q)+.0007*seams(x,y,z,q)-.0009*g1(abs(x)-.0055,.0030)*sst(.02,-.02,y)*sst(.862,.870,z)
    return d
@njit(cache=True,fastmath=True)
def border(x,y,z,q):
    """how far inside the bib's outline (negative: inside) - hem, armholes, neck"""
    ax=abs(x); zz=z-q[21]*.8
    hem=(.918-.016*g1(x,.10)*(1.0 if y<0 else .6)+.0022*math.sin(math.atan2(x,y)*7))-z
    w=q[0]/.185; e=(math.sqrt(((y-.010)/.079)**2+((zz-1.398)/.122)**2)-1)*.080; arm=max(-max(e,.139*w-.030*math.exp(-((zz-1.36)/.055)**2)-ax),ax-(q[0]-.004)-.060*sst(1.22,1.15,zz))
    n=(math.sqrt((ax/.0835)**2+((y+.004)/.0790)**2)-1)*.081; nk=-max(n,1.385-zz)
    return hem,arm,nk
@njit(cache=True,fastmath=True)
def bib(x,y,z,q,T,fine):
    d=body(x,y,z,q,T,1)-.0015-plate(x,y,z,q)-.0042-.0050*sst(1.03,.92,z)
    n1=noise(x*7,y*7,z*7); an=math.atan2(x,-y)
    d-=(.0016*math.sin(an*9+n1*2.5)+.0010*math.sin(an*17+n1*3))*sst(1.02,.925,z)                                   # the hem's soft waves
    hem,arm,nk=border(x,y,z,q)
    if fine:
        d+=.0011*math.sin((z-1.06)*150+n1*4+x*14)*sst(.03,.12,abs(x))*g1(z-1.085,.060)                               # drawn in at the waist
        ax=abs(x); px,pz=ax-(q[0]-.045),z-1.285; r=math.sqrt(px*px+pz*pz+1e-6); d+=.0012*sst(.11,.02,r)*math.sin(math.atan2(pz,px)*8+n1*2)
        for b in(hem,arm,nk): d+=.0006*(g1(b+.0105,.0009)+g1(b+.0125,.0009))-.0004*g1(b+.006,.004)              # the sewn edges
    return d
# ---------------------------------------------------------------- the race helmet (head's frame: x left, f forward, z up from the pupils)
@njit(cache=True,fastmath=True,inline='always')
def rim(a):
    """the lower edge all round, a: angle from the front (0) to the back (pi)"""
    z=.0405-.0035*math.cos(a*2)*0-.100*sst(.86,1.20,a); z+=-.004*sst(1.2,1.7,a)-.012*sst(1.75,2.7,a); return z
@njit(cache=True,fastmath=True)
def helm(x,f,z,p,fine):
    ax=abs(x)
    d=ell(ax,f,z,0,-.0120,.0310,.0985,.1235,.1085)
    d=smin(d,ell(ax,f,z,.0790,-.0050,-.0200,.0250,.0480,.0500),.030)                                               # over the ears
    d=smin(d,ell(ax,f,z,0,-.0780,-.0180,.0720,.0520,.0560),.030)                                                    # the nape
    a=math.atan2(ax,f+.006); rr=math.sqrt(ax*ax+(f+.006)**2)
    e=rim(a)-z; d0=d; d=smax(d,e*(.62 if .80<a<1.26 else 1.0),.0060)
    d=smax(d,-(d0+.0190),.0050)                                                                                      # hollow
    # the padded edge
    ee=e*(.62 if .80<a<1.26 else 1.0);
    if fine:
        d+=.0008*g1(ee+.0085,.0009)                                                                                  # the rubber lip's joint
        for i in range(2):                                                                                           # two small vents over the brow, two behind
            vx=ax-.030-.0*i; vz=(z-.082) if i==0 else (z-.060); vf=f if i==0 else -f
            if vf>.04: q_=math.sqrt((vx/.0150)**2+(vz/.0036)**2+1e-9)-1; d+=.0030*sst(.15,-.25,q_)
        d+=.0005*g1(math.sqrt((f+.004)**2+(z+.030)**2)-.0095,.0010)*sst(.08,.09,ax)                                # the strap's rivet
        d+=.00045*g1(ax-(.050+.18*max(0.,z-.09)),.0010)*sst(.095,.115,z)*0
    # the chin strap
    s=cone(ax,f,z,.0885,.0060,-.0560,.0640,.0330,-.1010,.0042,.0040); s=min(s,cone(ax,f,z,.0885,-.0140,-.0580,.0640,.0330,-.1010,.0040,.0040)); s=smin(s,cone(ax,f,z,.0640,.0330,-.1010,.0300,.0560,-.1235,.0042,.0044),.004); s=smin(s,cone(ax,f,z,.0300,.0560,-.1235,0.,.0600,-.1262,.0046,.0048),.004)
    if p[0]>0:                                                                                                       # (slalom: the bar in front of the chin)
        c=cone(ax,f,z,.0985,.0180,-.0360,.0880,.0800,-.0660,.0052,.0050); c=smin(c,cone(ax,f,z,.0880,.0800,-.0660,.0520,.1230,-.0760,.0050,.0050),.010); c=smin(c,cone(ax,f,z,.0520,.1230,-.0760,0.,.1370,-.0785,.0050,.0050),.012); s=min(s,c)
    return min(d,s)
@njit(cache=True,parallel=True,fastmath=True)
def dgrid(X,Y,Z,B,kind,q,T,p):
    """the field on a grid; B: the blocks (8 cells) worth the work"""
    o=np.full((len(X),len(Y),len(Z)),np.float32(.05)); n=8
    for bi in prange(B.shape[0]):
        for i in range(bi*n,min(len(X),bi*n+n)):
            for bj in range(B.shape[1]):
                for bk in range(B.shape[2]):
                    if not B[bi,bj,bk]: continue
                    for j in range(bj*n,min(len(Y),bj*n+n)):
                        for k in range(bk*n,min(len(Z),bk*n+n)): o[i,j,k]=dist(X[i],Y[j],Z[k],kind,q,T,p,0)
    return o
@njit(cache=True,fastmath=True)
def dist(x,y,z,kind,q,T,p,fine):
    if kind==20: return suit(x,y,z,q,T,fine)
    if kind==21: return bib(x,y,z,q,T,fine)
    return helm(x,y,z,p,fine)
@njit(cache=True,parallel=True,fastmath=True)
def many(P,kind,q,T,p,fine):
    o=np.empty(len(P))
    for i in prange(len(P)): o[i]=dist(P[i,0],P[i,1],P[i,2],kind,q,T,p,fine)
    return o
@njit(cache=True,parallel=True,fastmath=True)
def borders(P,q):
    o=np.empty((len(P),3))
    for i in prange(len(P)): o[i,0],o[i,1],o[i,2]=border(P[i,0],P[i,1],P[i,2],q)
    return o
def clip(P,Q,b):
    """a mesh of quads cut along b = 0 (what lies at b < 0 stays) -> points, triangles, the cut's edges"""
    T_=np.concatenate([Q[:,[0,1,2]],Q[:,[0,2,3]]]); T_=T_[(T_[:,0]!=T_[:,1])&(T_[:,1]!=T_[:,2])&(T_[:,0]!=T_[:,2])]; b=np.where(np.abs(b)<2e-5,-2e-5,b); i=b<0; n=i[T_].sum(1); out=[T_[n==3]]; new={}; add=[]; edge=[]
    def cut_(a,c):
        k=(min(a,c),max(a,c))
        if k not in new: t=b[k[0]]/(b[k[0]]-b[k[1]]); new[k]=len(P)+len(add); add.append(P[k[0]]*(1-t)+P[k[1]]*t)
        return new[k]
    ex=[]
    for t_ in T_[(n==1)|(n==2)]:
        k=int(np.argmax(i[t_])) if i[t_].sum()==1 else int(np.argmin(i[t_])); a,c,e=t_[k],t_[(k+1)%3],t_[(k+2)%3]; u,v=cut_(a,c),cut_(a,e)
        if i[a]: ex.append((a,u,v)); edge.append((u,v))
        else: ex+=[(u,c,e),(u,e,v)]; edge.append((v,u))
    T_=np.concatenate([out[0],np.array(ex,int).reshape(-1,3)]); P2=np.concatenate([P,np.array(add).reshape(-1,3)]); u,inv=np.unique(T_,return_inverse=True); m=-np.ones(len(P2),int); m[u]=np.arange(len(u))
    return P2[u],inv.reshape(-1,3),m[np.array(edge,int).reshape(-1,2)]
def surface(kind,q,T,p,lo,hi,h):
    X,Y,Z=[np.arange(lo[k],hi[k]+h,h) for k in range(3)]; n=8
    # (blocks near the surface: the field at their middles; it may overrate a distance by half)
    c=[A[0]+h*(np.arange((len(A)+n-1)//n)*n+n/2-.5) for A in(X,Y,Z)]; C=np.stack(np.meshgrid(*c,indexing='ij'),-1).reshape(-1,3); B=(np.abs(many(C,kind,q,T,p,0))<h*n*2.4+.006).reshape([len(a) for a in c])
    V=dgrid(X,Y,Z,B,kind,q,T,p)
    # (blocks left out inside the body: negative)
    ins=(many(C,kind,q,T,p,0)<0).reshape([len(a) for a in c])&~B
    for i,j,k in np.argwhere(ins): V[i*n:i*n+n,j*n:j*n+n,k*n:k*n+n]=-.05
    return H.nets(V,np.array([X[0],Y[0],Z[0]]),h)
# ---------------------------------------------------------------- the painter's geometry: every texel's point on the piece, its normal, its shade
@njit(cache=True,parallel=True,fastmath=True)
def texels(tid,bar,T0,T1,TRI,P,NR,UV,kind,q,T,p,out,GN,shade,nor):
    N=tid.shape[0]
    for yy in prange(N):
        for xx in range(N):
            t=tid[yy,xx]
            if t<T0 or t>=T1: continue
            a,b,c=TRI[t]; w0,w1,w2=bar[yy,xx]; X=P[a]*w0+P[b]*w1+P[c]*w2; n0=NR[a]*w0+NR[b]*w1+NR[c]*w2; n0=n0/(math.sqrt((n0*n0).sum())+1e-12); x,f,z=X[0],X[1],X[2]; e=.0006
            for it in range(6):
                d=dist(x,f,z,kind,q,T,p,0)
                if abs(d)<.00004: break
                g=(dist(x+n0[0]*e,f+n0[1]*e,z+n0[2]*e,kind,q,T,p,0)-d)/e; g=max(.45,min(2.5,g)); d=max(-.0030,min(.0030,d/g)); x-=n0[0]*d; f-=n0[1]*d; z-=n0[2]*d
            e=.00045; gx=dist(x+e,f,z,kind,q,T,p,1)-dist(x-e,f,z,kind,q,T,p,1); gf=dist(x,f+e,z,kind,q,T,p,1)-dist(x,f-e,z,kind,q,T,p,1); gz=dist(x,f,z+e,kind,q,T,p,1)-dist(x,f,z-e,kind,q,T,p,1)
            l=math.sqrt(gx*gx+gf*gf+gz*gz)+1e-12; gx/=l;gf/=l;gz/=l
            if gx*n0[0]+gf*n0[1]+gz*n0[2]<.1: gx,gf,gz=n0[0],n0[1],n0[2]
            out[yy,xx,0]=x; out[yy,xx,1]=f; out[yy,xx,2]=z; GN[yy,xx,0]=gx; GN[yy,xx,1]=gf; GN[yy,xx,2]=gz
            E1=P[b]-P[a]; E2=P[c]-P[a]; u1,v1=UV[b,0]-UV[a,0],UV[b,1]-UV[a,1]; u2,v2=UV[c,0]-UV[a,0],UV[c,1]-UV[a,1]; D=u1*v2-u2*v1; s=1.0 if D>0 else -1.0
            Tn=(E1*v2-E2*v1)*s; Bt=(E2*u1-E1*u2)*s; Tn=Tn-n0*(Tn*n0).sum(); Tn=Tn/(math.sqrt((Tn*Tn).sum())+1e-15); Bt=Bt-n0*(Bt*n0).sum(); Bt=Bt-Tn*(Bt*Tn).sum(); Bt=Bt/(math.sqrt((Bt*Bt).sum())+1e-15)
            nx=gx*Tn[0]+gf*Tn[1]+gz*Tn[2]; ny=gx*Bt[0]+gf*Bt[1]+gz*Bt[2]; nz=max(.15,gx*n0[0]+gf*n0[1]+gz*n0[2]); l=math.sqrt(nx*nx+ny*ny+nz*nz); nor[yy,xx,0]=nx/l; nor[yy,xx,1]=ny/l; nor[yy,xx,2]=nz/l
            ao=0.0; wt=.42
            for i in range(5):
                st=.006*(1.9**i); d=dist(x+n0[0]*st,f+n0[1]*st,z+n0[2]*st,kind,q,T,p,0);
                if kind==20 and z>.84:
                    b1,b2,b3=border(x+n0[0]*st,f+n0[1]*st,z+n0[2]*st,q); d=min(d,max(bib(x+n0[0]*st,f+n0[1]*st,z+n0[2]*st,q,T,0),max(b1,max(b2,b3))))
                ao+=wt*max(0.0,st*.92-d)/st; wt*=.78
            shade[yy,xx]=max(.35,1-.55*ao)

# ---------------------------------------------------------------- the pieces, ready to be joined with the rest of the person
def pieces(J,s,b,h=.0042):
    """-> suit (points, triangles), bib (points, triangles), in the body frame; what the bib hides of the suit is left out"""
    q,T=params(J,s,**b); p=np.zeros(4); r=max(abs(q[6]),abs(q[3]))+.05
    lo,hi=np.array([-r,-.24,.24]),np.array([r,.26,1.60]); P,Q=surface(20,q,T,p,lo,hi,h)[:2]; B=borders(P,q).max(1); P,I,_=clip(P,Q,-(B+.022))
    lo,hi=np.array([-.26,-.24,.88]),np.array([.26,.26,1.56]); P2,Q2=surface(21,q,T,p,lo,hi,h)[:2]; P2,I2,_=clip(P2,Q2,borders(P2,q).max(1))
    return q,T,(P,I),(P2,I2)
def helmet(bar,h=.0026):
    p=np.array([1.0 if bar else 0.0,0,0,0]); P,Q=surface(22,np.zeros(24),np.zeros((2,5)),p,np.array([-.13,-.16,-.15]),np.array([.13,.17,.13]),h)[:2]; return P,Q

def number_patch(q,T,back,zc,w=.215,h=.185,nx=10,nz=8):
    """a curved patch on the bib for the start number -> points, triangles, uv (v down)"""
    sg=1.0 if back else -1.0; P=[];U=[]
    for j in range(nz+1):
        for i in range(nx+1):
            u,v=i/nx,j/nz; x=(u-.5)*w*(-1 if back else 1); z=zc+(.5-v)*h; a,b=.0,.24
            for _ in range(34):
                m=(a+b)/2
                if bib(x,sg*m,z,q,T,0)<0: a=m
                else: b=m
            P.append((x,sg*(a+.0016),z)); U.append((u,v))
    I=[]
    for j in range(nz):
        for i in range(nx): k=j*(nx+1)+i; I+=[(k,k+nx+1,k+1),(k+1,k+nx+1,k+nx+2)]
    return np.array(P),np.array(I),np.array(U)
# ---------------------------------------------------------------- the painting: panels, lettering, roughness (all measured on the body, so edges are exact)
from PIL import Image as _I, ImageDraw as _D, ImageFont as _F
_FT='/home/user/ski-legacy/native/data/fonts/barlow-condensed-700.ttf'; _TX={}
def word(t):
    """a word's picture (height 256 = the capital's height plus a little), slanted like sports lettering -> mask, width / height"""
    if t not in _TX:
        f=_F.truetype(_FT,300); w=int(f.getlength(t))+120; im=_I.new('L',(w,400),0); _D.Draw(im).text((60,200),t,font=f,fill=255,anchor='lm'); im=im.transform(im.size,_I.AFFINE,(1,.20,-40,0,1,0),_I.BICUBIC); m=np.asarray(im).astype(np.float32)/255
        r=np.where(m.max(1)>.3)[0]; c=np.where(m.max(0)>.3)[0]; m=m[r[0]:r[-1]+1,c[0]:c[-1]+1]; _TX[t]=(np.pad(m,2),m.shape[1]/m.shape[0])
    return _TX[t]
def put(t,u,v,h):
    """the word centred at u = v = 0 (metres, v up), capitals h high -> coverage"""
    from scipy.ndimage import map_coordinates
    m,a=word(t); return map_coordinates(m,[(.5-v/h)*(m.shape[0]-1),(.5+u/(h*a))*(m.shape[1]-1)],order=1,cval=0.)
def ss(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
def ed(d,w=.0007): return ss(-w,w,d)          # (a printed edge, d: metres)
def mix(a,b,k): return a*(1-k[:,None])+np.asarray(b)*k[:,None]
def hs(i,j=0,k=0): return np.modf(np.abs(np.sin(i*127.1+j*311.7+k*74.7)*43758.5453))[0]
def limbs(X,q):
    x,y,z=X[:,0],X[:,1],X[:,2]; ax=np.abs(x); H_,Kn,Fo=q[9:12],q[12:15],q[15:18]; up=z>Kn[2]
    f=np.where(up,(z-Kn[2])/(H_[2]-Kn[2]),(z-Fo[2])/(Kn[2]-Fo[2])); A=np.where(up[:,None],Kn,Fo); B=np.where(up[:,None],H_,Kn); c=A+(B-A)*np.clip(f,-.3,1.1)[:,None]
    lx,ly=ax-c[:,0],y-c[:,1]; la=np.arctan2(lx,-ly); lr=np.sqrt(lx*lx+ly*ly)
    E,W=q[3:6],q[6:9]; Ar=q[0:3]; U=(W-E)/np.linalg.norm(W-E); V=(E-Ar)/np.linalg.norm(E-Ar); p=np.stack([ax,y,z],1)-E; t=p@U; up2=t<0; D=np.where(up2[:,None],V,U); t=(p*D).sum(1); r=p-D*t[:,None]; n=np.stack([-D[:,2],0*t,D[:,0]],1); n/=np.linalg.norm(n,axis=1)[:,None]; aa=np.arctan2(-r[:,1],(r*n).sum(1)); ar=np.linalg.norm(r,axis=1)
    arm=((z-1.470)+(ax-.060)*1.55>0)&(z>1.27)|((ax>.215)&(z>.93))
    return ax,la,lr,t,aa,ar,arm
def paint_suit(X,q,D):
    ax,la,lr,t,aa,ar,arm=limbs(X,q); x,y,z=X.T; sx=np.sign(x); hip,kn=q[11],q[14]; d=hip-z; c0,c1,c2=[np.array(D[k]) for k in('base','side','line')]; st=D.get('style','sweep'); n=len(X); C=np.tile(c0,(n,1)); w=la*lr       # (d: down from the hip joint, w: round the leg from its front)
    leg=~arm
    if st=='sweep':
        e=(la-(1.05+.75*np.sin((d-.02)*5.2)))*np.maximum(lr,.05); k=ed(e)*(la>-.4); k=np.where((z>.95)&leg,ed(np.abs(np.arctan2(x,-y))*.14-(.150+.05*np.sin(z*7))),k); C=mix(C,c1,k*leg); C=mix(C,c2,ed(.0055-np.abs(e+.013))*leg*(z<.95)); C=mix(C,c2,ed(.0022-np.abs(e+.026))*leg*(z<.95))
        e=t+.050-.035*np.cos(aa-.6); C=mix(C,c1,ed(e)*arm); C=mix(C,c2,ed(.006-np.abs(e+.014))*arm)
    elif st=='chevron':
        g=d-.055*np.abs(np.arctan2(np.sin(la-.35),np.cos(la-.35)))
        for a,b,c in((.285,.335,c1),(.350,.366,c2),(.381,.390,c1),(.60,.80,c1),(.575,.585,c2)): C=mix(C,c,ed(g-a)*ed(b-g)*leg)
        C=mix(C,c1,ed(np.abs(la)*lr-.105)*leg*(z<.95)*(z>.70))
        g=t-.030*np.abs(aa)
        for a,b,c in((-.120,-.075,c1),(-.062,-.050,c2),(.060,.30,c1),(.038,.047,c2)): C=mix(C,c,ed(g-a)*ed(b-g)*arm)
    elif st=='shards':      # (a field of triangles, from one colour into the other down the body)
        u_,v_=np.where(arm,aa*ar,w),np.where(arm,t+.40,d+.2); s_=.040; a_=u_/s_+v_/s_*.5; b_=v_/s_*.866; i,j=np.floor(a_),np.floor(b_); up_=(a_-i)+(b_-j)>1; r1=hs(i,j,up_*1.); r2=hs(i+5,j+9,up_*1.); g=np.where(arm,ss(-.18,.20,t),ss(.12,.62,d)); k=(r1<g*1.12-.06).astype(float); C=mix(C,c1,k); C=mix(C,c2,((r2<.075)&(g>.05)&(g<.96)).astype(float)); C*=(.90+.20*hs(i+2,j+3,up_*2.))[:,None]
    elif st=='dots':        # (printed dots growing into the second colour)
        u_,v_=np.where(arm,aa*ar,w),np.where(arm,t+.40,d+.2); s_=.0125; a_=u_/s_+np.floor(v_/s_)*.5; du,dv=(a_-np.floor(a_)-.5)*s_,(v_/s_-np.floor(v_/s_)-.5)*s_; g=np.where(arm,ss(-.16,.16,t),ss(.16,.55,d)); C=mix(C,c1,ed(g*.0098-np.sqrt(du*du+dv*dv)-.0004,.0005)); k=np.where(arm,ed(t-.165),ed(d-.565)); C=mix(C,c1,k)
        e=(la-1.75)*np.maximum(lr,.05); C=mix(C,c2,ed(.014-np.abs(e))*leg*(z<.93))
    # the lettering
    le=c2 if D.get('ink') is None else np.array(D['ink']); u=(d-.235); k=put('SKI LEGACY',u,(la-.62)*np.maximum(lr,.05)*sx,.052)*leg*(z<hip-.02)*(z>kn+.03); hb=D.get('patch')
    if hb is not None: m=ed(.036-np.abs((la-.62)*lr))*ed(.155-np.abs(u)); C=mix(C,hb,m*leg)
    C=mix(C,le,k); C=mix(C,le,put('SL RACING',t-.128,-aa*ar*sx,.030)*arm*(t>.01)); C=mix(C,le,put('LEGACY',d-.565,(la-1.30)*np.maximum(lr,.03)*sx,.034)*leg*(z<kn-.02))
    zf=ed(.0045-ax)*(y<0)*(z>.862); C=mix(C,(.02,.02,.022),zf); col_=ed(z-q[21]-(1.478+.24*(y-.01))); C=mix(C,c1,col_)
    return C,np.full(n,.40)+.05*(noise_(X*900))
def noise_(P): return hs(np.floor(P[:,0]),np.floor(P[:,1]),np.floor(P[:,2]))-.5
def paint_bib(X,q,D,N):
    x,y,z=X.T; zz=z-q[21]*.8; bk=y>.008; n=len(X); W=np.array((.70,.70,.68)); B=np.array(D['bib']); I=np.array(D.get('bibink',(.75,.75,.74))); C=np.tile(W,(n,1)); u=np.where(bk,-x,x); a=np.abs(np.arctan2(x,-(y-.008))); a=np.where(bk,np.pi-a,a)*.135
    lo=np.where(bk,1.345,1.292); hi=np.where(bk,1.60,1.352); top=ed(zz-lo)*ed(hi-zz); C=mix(C,B,top); C=mix(C,B,ed(.0022-np.abs(zz-lo+.0065))); C=mix(C,I,put('LEGACY CUP',u,zz-np.where(bk,1.378,1.322),.036)*(np.abs(u)<.15))
    e=a-.150-.02*np.sin((zz-1.0)*8); C=mix(C,B,ed(e)*(zz<lo-.012)); C=mix(C,B,ed(.0018-np.abs(e+.0075))*(zz<lo-.012))
    b=ed(.975-zz); C=mix(C,(.030,.032,.038),b); C=mix(C,(.75,.75,.74),put('SKI LEGACY',u,zz-.949,.027)*b)
    hem,arm,nk=borders(X,q).T; m=np.maximum(np.maximum(hem,arm),nk); C=mix(C,B*.8,ed(m+.0115)*(1-b)); C*=(1-.06*np.exp(-((m+.0125)/.0010)**2))[:,None]
    return C,np.full(n,.60)
def paint_helm(X,D,N):
    x,f,z=X.T; ax=np.abs(x); sx=np.sign(x); n=len(X); c0,c1,c2=[np.array(v) for v in D['helm']]; C=np.tile(c0,(n,1)); R_=np.full(n,.20)
    e=z-(.030+.42*(f+.02)**2*4-.10*(f+.02)); C=mix(C,c1,ed(-e+.012-.35*(f>0)*f)); C=mix(C,c2,ed(.0030-np.abs(e-.017+.35*(f>0)*f)))
    C=mix(C,c1,ed(.021-ax)*(z>.02)); C=mix(C,c2,ed(.0016-np.abs(ax-.0255))*(z>.02))
    C=mix(C,D.get('helmink',c2),put('SL',-(f+.012)*sx,z-.047,.026)*(ax>.05))
    a=np.arctan2(ax,f+.006); zr=np.array([rim(v) for v in a]); inside=(N[:,0]*x+N[:,1]*(f+.012)+N[:,2]*(z-.031))<0; low=z<zr-.0035; lip=(z<zr+.0085)&~low
    bar=low&(((f>.022)&(z>-.092)&(ax>.045))|(f>.10)); C[lip|inside]=(.018,.018,.020); R_[lip|inside]=.75; C[low]=(.020,.020,.022); R_[low]=.65; C[bar]=D.get('barc',(.62,.62,.60)); R_[bar]=.30
    return C,R_

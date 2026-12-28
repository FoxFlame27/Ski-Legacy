from grow import *; import sys
kw=eval('dict('+(sys.argv[2] if len(sys.argv)>2 else '')+')'); tag=sys.argv[1]; part=kw.pop('part','oi'); wall=kw.pop('wall',3300.)
def noise(X0,C,N,l,o,g,seed):
    # (the same field on any grid)
    r=0; a=1; rng=np.random.default_rng(seed); x=X0+np.arange(N)*C
    for k in range(o):
        q=l/2**k; n=int(40000/q)+8; t=rng.standard_normal((n,n)); u=(x+20000)/q+2; r=r+a*nd.map_coordinates(t,np.meshgrid(u,u,indexing='ij'),order=3,mode='nearest'); a*=g
    return r/r.std()
# the main chains: long walls of snow that run on for kilometres, as across a real valley (x, z, crest height)
CHAINS=[[(-16384,7600,1900),(-11500,9300,2300),(-7400,9900,2450),(-3300,10200,2400),(700,11200,2550),(4300,10700,2500),(8300,9700,2350),(12500,8300,2150),(16384,8800,1900)],
 [(9200,8800,2200),(9900,5200,2250),(9100,1800,2450),(9900,-1700,2350),(9300,-5200,2300),(10200,-8800,2250),(13500,-11500,2000)],
 [(-7300,10000,2350),(-9900,6600,2300),(-9300,3000,2350),(-10100,-600,2250),(-9500,-4300,2400),(-10300,-8200,2250),(-13500,-11200,2000)],
 [(-16384,-11200,1900),(-10300,-8300,2250),(-5200,-10300,2450),(300,-9700,2500),(5200,-10500,2350),(10200,-8900,2250),(16384,-10800,1900)]]
def chains(gx,gz,n,m,width):
    o=np.zeros(gx.shape)
    for L in CHAINS:
        P=np.array(L,float); d=np.linspace(0,len(P)-1,(len(P)-1)*24+1); from scipy.interpolate import CubicSpline; Q=CubicSpline(np.arange(len(P)),P)(d)
        for a,b in zip(Q[:-1],Q[1:]):
            ex,ez=b[0]-a[0],b[1]-a[1]; t=np.clip(((gx-a[0])*ex+(gz-a[1])*ez)/(ex*ex+ez*ez),0,1); q=np.hypot(a[0]+ex*t-gx-170*m,a[1]+ez*t-gz-170*n); y=a[2]+(b[2]-a[2])*t
            o=np.maximum(o,y*(1+.075*n)*np.clip(1-q/width,0,1)**1.08)
    return o
if 'o' in part:
    C=32.; N=1025; X0=-16384.; q=np.load('keep_o.npz'); h0,d,un=q['h'],q['d'],q['under']; x=X0+np.arange(N)*C; gx,gz=np.meshgrid(x,x); r=np.hypot(gx,gz-1500)
    a=noise(X0,C,N,7600.,2,.35,11); b=noise(X0,C,N,5200.,2,.4,12); lines=np.maximum(np.clip(1-np.abs(a)/.55,0,1),.8*np.clip(1-np.abs(b)/.4,0,1))
    far=sst(4300,8200,r); e0=nd.gaussian_filter(nd.maximum_filter(h0,size=int(1500/C)),600/C)
    top=np.maximum(e0,(500+1550*lines**.8*(1+.16*noise(X0,C,N,2600.,3,.5,13)))*far); top=np.maximum(top,chains(gx,gz,noise(X0,C,N,2100.,3,.55,31),noise(X0,C,N,6000.,2,.5,32),wall)*sst(3600,6200,r)); top=nd.gaussian_filter(top,170/C)
    un,ov,tn=flanks(h0,d<=0,un,noise(X0,C,N,420.,4,.6,14),C=C,roof=q['roof']); st=.45*top+.55*nd.gaussian_filter(h0,400/C)+200*(1-1.3*np.abs(noise(X0,C,N,2600.,3,.5,21))); e=grow(h0,d,un,ov,C=C,tun=tn,start=st,env_top=top,**dict(dict(steps=44,Kb=.010,s0=.74,ribs=14.,snow=2),**kw)); stat(e,d,C); np.savez(tag+'_o.npz',h=e.astype(np.float32),top=top.astype(np.float32))
if 'i' in part:
    o=np.load(tag+'_o.npz'); C=16.; N=1025; X0=-8192.; q=np.load('keep_i.npz'); h0,d,un=q['h'],q['d'],q['under']
    up=lambda f: nd.map_coordinates(f.astype(float),np.meshgrid(256+np.arange(N)/2,256+np.arange(N)/2,indexing='ij'),order=3)
    st=up(o['h']); d=d.copy(); d[0,:]=d[-1,:]=d[:,0]=d[:,-1]=0; h1=h0.copy()
    for s in ((0,slice(None)),(-1,slice(None)),(slice(None),0),(slice(None),-1)): h1[s]=st[s]
    un,ov,tn=flanks(h0,q['d']<=0,un,noise(X0,C,N,420.,4,.6,14),C=C,roof=q['roof']); e=grow(h1,d,un,ov,C=C,tun=tn,env_top=up(o['top']),start=st,**dict(dict(steps=18,Kb=.010,s0=.76,ribs=13.),**kw))
    # the helicopter's drop zones: a gentle snowy shoulder to land on
    import json; g=np.arange(N)*C+X0; gx,gz=np.meshgrid(g,g)
    for z in json.load(open(W+'map.json'))['drops']:
        r=np.hypot(gx-z['x'],gz-z['z']); m=r<60; H=np.percentile(e[m],50); A=np.c_[gx[m]-z['x'],gz[m]-z['z'],np.ones(m.sum())]; q=np.linalg.lstsq(A,e[m],rcond=None)[0]; s=np.hypot(q[0],q[1]); k=min(1.,.30/s); p=H+(gx-z['x'])*q[0]*k+(gz-z['z'])*q[1]*k
        w=1-sst(16,130,r); e=np.where(d>0,e+(p-e)*w,e); print('drop',z['label'],round(H),'was sloping',round(s,2))
    stat(e,d,C)
    np.save(tag+'_i.npy',e.astype(np.float32))
    full=np.kron(o['h'],np.ones((1,1))); f=nd.map_coordinates(o['h'].astype(float),np.meshgrid(np.arange(2049)/2,np.arange(2049)/2,indexing='ij'),order=1).astype(np.float32); f[512:512+N,512:512+N]=e; np.save(tag+'.npy',f)

from grow import *; import sys
kw=eval('dict('+(sys.argv[2] if len(sys.argv)>2 else '')+')'); tag=sys.argv[1]; part=kw.pop('part','oi')
def noise(X0,C,N,l,o,g,seed):
    # (the same field on any grid)
    r=0; a=1; rng=np.random.default_rng(seed); x=X0+np.arange(N)*C
    for k in range(o):
        q=l/2**k; n=int(40000/q)+8; t=rng.standard_normal((n,n)); u=(x+20000)/q+2; r=r+a*nd.map_coordinates(t,np.meshgrid(u,u,indexing='ij'),order=3,mode='nearest'); a*=g
    return r/r.std()
if 'o' in part:
    C=32.; N=1025; X0=-16384.; q=np.load('keep_o.npz'); h0,d,un=q['h'],q['d'],q['under']; x=X0+np.arange(N)*C; gx,gz=np.meshgrid(x,x); r=np.hypot(gx,gz-1500)
    a=noise(X0,C,N,7600.,2,.35,11); b=noise(X0,C,N,5200.,2,.4,12); lines=np.maximum(np.clip(1-np.abs(a)/.55,0,1),.8*np.clip(1-np.abs(b)/.4,0,1))
    far=sst(4300,8200,r); e0=nd.gaussian_filter(nd.maximum_filter(h0,size=int(1500/C)),600/C)
    top=np.maximum(e0,(500+1550*lines**.8*(1+.16*noise(X0,C,N,2600.,3,.5,13)))*far); top=nd.gaussian_filter(top,240/C)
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

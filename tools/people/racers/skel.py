# skel.py : the people's one skeleton (names and bone axes of the game's skiers), joints per person, weights, GLB writer
import json,struct,math,numpy as np
B0={'Hips':(0,0,.97),'Spine02':(0,0,1.07),'Spine01':(0,.005,1.18),'Spine':(0,.012,1.30),'neck':(0,.012,1.485),'Head':(0,-.005,1.565),'HeadTop':(0,0,1.78),
 'LeftShoulder':(.025,0,1.435),'LeftArm':(.185,.015,1.425),'LeftForeArm':(.376,.020,1.213),'LeftHand':(.543,-.031,1.027),
 'LeftUpLeg':(.092,0,.925),'LeftLeg':(.108,-.008,.505),'LeftFoot':(.118,.020,.095),'LeftToeBase':(.130,-.115,.035),'LeftToeEnd':(.137,-.20,.03)}
def mirror(J):
    for k in list(J):
        if k.startswith('Left'): v=J[k]; J['Right'+k[4:]]=np.array([-v[0],v[1],v[2]])
    return J
def joints(scale=1.0,shoulders=1.0,hips=1.0,leg=1.0,head=1.0,arm=1.0):
    """scale: the whole body; shoulders / hips: how wide; leg: leg length against the rest; head: head size; arm: arm length"""
    J={k:np.array(v,float) for k,v in B0.items()}
    # legs longer / shorter: everything over the hips moves with them
    hz=J['LeftUpLeg'][2]; d=(leg-1)*hz
    for k in J:
        z=J[k][2]; J[k][2]=z*leg if z<=hz+1e-6 else z+d
    sh=J['LeftArm'].copy()
    for k in ('LeftForeArm','LeftHand'): J[k]=sh+(J[k]-sh)*arm
    dx=sh[0]*(shoulders-1)
    for k in ('LeftArm','LeftForeArm','LeftHand'): J[k][0]+=dx
    dh=J['LeftUpLeg'][0]*(hips-1)
    J['LeftUpLeg'][0]+=dh; J['LeftLeg'][0]+=dh*.5
    h=J['Head']; J['HeadTop']=h+(J['HeadTop']-h)*head
    J={k:v*scale for k,v in J.items()}
    return mirror(J)
ORDER=[('Hips',None),('Spine02','Hips'),('Spine01','Spine02'),('Spine','Spine01'),('neck','Spine'),('Head','neck')]
for s in('Left','Right'): ORDER+=[(s+'Shoulder','Spine'),(s+'Arm',s+'Shoulder'),(s+'ForeArm',s+'Arm'),(s+'Hand',s+'ForeArm')]
for s in('Left','Right'): ORDER+=[(s+'UpLeg','Hips'),(s+'Leg',s+'UpLeg'),(s+'Foot',s+'Leg'),(s+'ToeBase',s+'Foot')]
NAMES=[n for n,_ in ORDER]; PAR=[NAMES.index(p) if p else -1 for _,p in ORDER]; IX={n:i for i,n in enumerate(NAMES)}
CHILD={'Hips':'Spine02','Spine02':'Spine01','Spine01':'Spine','Spine':'neck','neck':'Head','Head':'HeadTop'}
for s in('Left','Right'):
    CHILD.update({s+'Shoulder':s+'Arm',s+'Arm':s+'ForeArm',s+'ForeArm':s+'Hand',s+'UpLeg':s+'Leg',s+'Leg':s+'Foot',s+'Foot':s+'ToeBase',s+'ToeBase':s+'ToeEnd'})
def g(v): return np.array([v[0],v[2],-v[1]])      # Blender (z up, facing -y) -> glTF (y up, facing +z)
def qmat(q):
    X,Y,Z,W=q; return np.array([[1-2*(Y*Y+Z*Z),2*(X*Y-W*Z),2*(X*Z+W*Y)],[2*(X*Y+W*Z),1-2*(X*X+Z*Z),2*(Y*Z-W*X)],[2*(X*Z-W*Y),2*(Y*Z+W*X),1-2*(X*X+Y*Y)]])
def matq(m):
    t=np.trace(m)
    if t>0: s=math.sqrt(t+1)*2; q=[(m[2,1]-m[1,2])/s,(m[0,2]-m[2,0])/s,(m[1,0]-m[0,1])/s,s/4]
    else:
        i=int(np.argmax(np.diag(m))); j=(i+1)%3; k=(i+2)%3; s=math.sqrt(max(1e-12,1+m[i,i]-m[j,j]-m[k,k]))*2; q=[0,0,0,0]
        q[i]=s/4; q[j]=(m[j,i]+m[i,j])/s; q[k]=(m[k,i]+m[i,k])/s; q[3]=(m[k,j]-m[j,k])/s
    q=np.array(q); return q/np.linalg.norm(q)
def align(a,b):
    a=a/np.linalg.norm(a); b=b/np.linalg.norm(b); v=np.cross(a,b); c=a@b
    if c<-.9999: return np.diag([1,-1,-1.])
    K=np.array([[0,-v[2],v[1]],[v[2],0,-v[0]],[-v[1],v[0],0]]); return np.eye(3)+K+K@K/(1+c)
def oldrest(path):
    """the bones' world turns of the game's skier (its clips are made for these axes)"""
    b=open(path,'rb').read(); n=struct.unpack('<I',b[12:16])[0]; j=json.loads(b[20:20+n]); N=j['nodes']; par={c:i for i,x in enumerate(N) for c in x.get('children',[])}
    def W(i):
        x=N[i]; M=np.eye(4); M[:3,:3]=qmat(x.get('rotation',[0,0,0,1]))*np.array(x.get('scale',[1,1,1])); M[:3,3]=x.get('translation',[0,0,0]); return W(par[i])@M if i in par else M
    R={}
    for i,x in enumerate(N):
        if x['name'] in IX: m=W(i)[:3,:3]; R[x['name']]=m/np.linalg.norm(m,axis=0)
    return R
def rest(J,R0):
    """world matrices of the new skeleton: the old bone axes turned with the limb onto the new joints"""
    M=[]
    for n in NAMES:
        p=g(J[n])
        if n.endswith('Hand'): d=g(J[n])-g(J[n[:-4]+'ForeArm'])
        else: d=g(J[CHILD[n]])-p
        R=R0[n]
        if n not in('Hips','Spine02','Spine01','Spine','neck','Head'): R=align(R[:,1],d)@R
        else: R=np.eye(3)
        m=np.eye(4); m[:3,:3]=R; m[:3,3]=p; M.append(m)
    return M
# ---------------------------------------------------------------- weights
def ss(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
def weights(P,J,kind,faces=None,smooth=2):
    """P: (n,3) Blender coordinates; kind: 'body' (clothes, body), 'head', 'neck' (scarf, collars, necks), 'handL/R', 'footL/R', 'coat'. -> (n,NB)"""
    n=len(P); W=np.zeros((n,len(NAMES))); s=J['Hips'][2]/.97; x,y,z=P[:,0],P[:,1],P[:,2]
    if kind=='head': W[:,IX['Head']]=1; return W
    if kind=='hair':   # (long hair: its ends lie on the shoulders)
        a=ss(J['Head'][2]-.02*s,J['neck'][2]-.03*s,z)*.55; W[:,IX['Head']]=1-a; W[:,IX['neck']]=a*.6; W[:,IX['Spine']]=a*.4; return W
    # the trunk by height
    ch=['Hips','Spine02','Spine01','Spine','neck','Head']; hz=[J[c][2] for c in ch]; rest_=np.ones(n); T=np.zeros((n,6))
    band=[.05,.05,.05,.05,.030,.025]
    for i in range(5,0,-1): a=ss(hz[i]-band[i]*s,hz[i]+band[i]*s,z); T[:,i]=rest_*a; rest_=rest_*(1-a)
    T[:,0]=rest_
    if kind=='neck':
        for i,c in enumerate(ch): W[:,IX[c]]=T[:,i]
        return W
    armw=np.zeros(n)
    for S,sg in(('Left',1),('Right',-1)):
        A=J[S+'Arm']; E=J[S+'ForeArm']; H=J[S+'Hand']; ad=(E-A)/np.linalg.norm(E-A); fd=(H-E)/np.linalg.norm(H-E)
        X=x*sg; Ax=A[0]*sg; Q=P-A
        # the armhole: a plane through the shoulder joint, square to half way between the arm and straight out
        nrm=ad*.55+np.array([sg*.85,0,-.05]); nrm/=np.linalg.norm(nrm); d=Q@nrm
        t=np.clip(Q@ad,0,None); da=np.linalg.norm(Q-np.outer(t,ad),axis=1)
        # under the armpit: outside the line half way between the arm and the body's side it is sleeve
        pit=np.array([Ax-.035*s,A[2]-.115*s]); side=(X-pit[0])*math.cos(.36)-(pit[1]-z)*math.sin(.36)   # (> 0: the arm's side)
        a=ss(-.045*s,.075*s,d)
        below=ss(0,.05*s,pit[1]-z); a=a*(1-below)+below*(side>0)
        if kind.startswith('hand'): a=np.ones(n) if kind[-1]==S[0] else np.zeros(n)
        m=(ad+fd)/np.linalg.norm(ad+fd); fe=ss(-.055*s,.055*s,(P-E)@m); ha=ss(-.030*s,.022*s,(P-H)@fd)
        W[:,IX[S+'Arm']]+=a*(1-fe); W[:,IX[S+'ForeArm']]+=a*fe*(1-ha); W[:,IX[S+'Hand']]+=a*fe*ha
        # the collar bone carries the top of the shoulder
        c=(1-a)*ss(.05*s,Ax-.01*s,X)*ss(A[2]-.16*s,A[2]-.03*s,z)*.75*(X>0)
        W[:,IX[S+'Shoulder']]+=c; armw+=a+c
    armw=np.clip(armw,0,1); rem=1-armw
    legw=np.zeros(n); Lw={}
    zh=J['LeftUpLeg'][2]
    lr=ss(-.022*s,.022*s,x)
    # the thigh takes over below the hip joint: in front higher (the crease) than behind (the seat)
    top=zh+.035*s-np.clip(y/s,-.12,.12)*.45*s; low=top-.155*s
    lw=ss(0,1,(top-z)/(top-low))
    if kind=='coat': lw=lw*(1-.35*ss(zh-.10*s,zh-.30*s,z)); lr=ss(-.09*s,.09*s,x)
    for S,sh_ in(('Left',lr),('Right',1-lr)):
        K=J[S+'Leg']; F=J[S+'Foot']; U=J[S+'UpLeg']; td=(K-U)/np.linalg.norm(K-U); sd=(F-K)/np.linalg.norm(F-K); m=(td+sd)/np.linalg.norm(td+sd)
        kn=ss(-.06*s,.06*s,(P-K)@m); an=ss(-.02*s,.045*s,(P-F)@sd)
        if kind=='coat': kn=kn*.5; an=an*0
        if kind.startswith('foot'):
            on=1.0 if kind[4]==S[0] else 0.0
            if kind.endswith('ski'): an=ss(-.02*s,.10*s,(P-F)@sd)   # (the shell bends at the pivot)
            tb=0 if kind.endswith('ski') else ss(-.012*s,.030*s,J[S+'ToeBase'][1]-y)*an
            W[:,IX[S+'Leg']]=on*(1-an); W[:,IX[S+'Foot']]=on*(an-tb); W[:,IX[S+'ToeBase']]=on*tb; continue
        W[:,IX[S+'UpLeg']]+=rem*lw*sh_*(1-kn); W[:,IX[S+'Leg']]+=rem*lw*sh_*kn*(1-an); W[:,IX[S+'Foot']]+=rem*lw*sh_*kn*an
    if kind.startswith('foot'): return W
    for i,c in enumerate(ch): W[:,IX[c]]+=rem*(1-lw)*T[:,i]
    if kind.startswith('hand'):
        W[:]=0*W+W; 
    return W
def smooth_w(W,P,edges,it=3,k=.5):
    n=len(W); key=np.round(P*2e4).astype(np.int64); _,inv=np.unique(key,axis=0,return_inverse=True); inv=inv.ravel(); m=inv.max()+1
    A=np.zeros((m,W.shape[1])); c=np.bincount(inv,minlength=m)[:,None]; np.add.at(A,inv,W); A/=c
    a,b=inv[edges[:,0]],inv[edges[:,1]]; q=a!=b; a,b=a[q],b[q]; deg=np.bincount(a,minlength=m)+np.bincount(b,minlength=m); deg=np.maximum(deg,1)[:,None]
    for _ in range(it): N=np.zeros_like(A); np.add.at(N,a,A[b]); np.add.at(N,b,A[a]); A=A*(1-k)+N/deg*k
    return A[inv]
def pack4(W):
    j=np.argsort(-W,axis=1)[:,:4]; w=np.take_along_axis(W,j,1); w/=np.maximum(w.sum(1,keepdims=True),1e-9); u=np.floor(w*255+.5).astype(int); u[:,0]+=255-u.sum(1); j=np.where(u>0,j,0)
    return j.astype(np.uint8),u.astype(np.uint8)
# ---------------------------------------------------------------- the file
def write(out,J,R0,prims,images,mats):
    """prims: [{P,N,UV?,C?,W,I,mat}] in Blender axes; images: [(bytes,mime)]; mats: glTF materials"""
    M=rest(J,R0); nodes=[]; bin_=bytearray(); views=[]; acc=[]
    def view(b,target=None):
        while len(bin_)%4: bin_.append(0)
        v={'buffer':0,'byteOffset':len(bin_),'byteLength':len(b)}; 
        if target: v['target']=target
        bin_.extend(b); views.append(v); return len(views)-1
    def ac(a,ct,ty,target=None,norm=False,mm=False):
        a=np.ascontiguousarray(a); d={'bufferView':view(a.tobytes(),target),'componentType':ct,'count':len(a),'type':ty}
        if norm: d['normalized']=True
        if mm: d['min']=[float(v) for v in a.min(0)]; d['max']=[float(v) for v in a.max(0)]
        acc.append(d); return len(acc)-1
    for i,n in enumerate(NAMES):
        L=np.linalg.inv(M[PAR[i]])@M[i] if PAR[i]>=0 else M[i]
        nodes.append({'name':n,'translation':[float(v) for v in L[:3,3]*100],'rotation':[float(v) for v in matq(L[:3,:3])]})
    for i in range(len(NAMES)):
        ch=[k for k in range(len(NAMES)) if PAR[k]==i]
        if ch: nodes[i]['children']=ch
    nb=len(NAMES); nodes.append({'name':'own_rig'}); nodes.append({'name':'char1','mesh':0,'skin':0}); nodes.append({'name':'Armature','scale':[.01,.01,.01],'children':[nb,nb+1,0]})
    S=np.diag([.01,.01,.01,1]); inv=[]
    for m in M: w=m.copy(); w[:3,:3]=m[:3,:3]*.01; inv.append(np.linalg.inv(w).T.astype(np.float32))
    ibm=ac(np.array(inv).reshape(-1,16),5126,'MAT4')
    pr=[]
    conv=lambda a: np.stack([a[:,0],a[:,2],-a[:,1]],1).astype(np.float32)
    for q in prims:
        at={'POSITION':ac(conv(q['P']),5126,'VEC3',34962,mm=True),'NORMAL':ac(conv(q['N']),5126,'VEC3',34962)}
        if q.get('UV') is not None: uv=q['UV'].astype(np.float32).copy(); uv[:,1]=1-uv[:,1]; at['TEXCOORD_0']=ac(uv,5126,'VEC2',34962)
        if q.get('M') is not None: at['TEXCOORD_1']=ac(np.c_[q['M'],0*q['M']].astype(np.float32),5126,'VEC2',34962)
        if q.get('C') is not None: at['COLOR_0']=ac(np.c_[np.clip(q['C'],0,1),np.ones(len(q['C']))].astype(np.float32),5126,'VEC4',34962)
        j,w=pack4(q['W']); at['JOINTS_0']=ac(j,5121,'VEC4',34962); at['WEIGHTS_0']=ac(w,5121,'VEC4',34962,norm=True)
        pr.append({'attributes':at,'indices':ac(q['I'].astype(np.uint32).ravel(),5125,'SCALAR',34963),'material':q['mat']})
    im=[{'mimeType':mt,'bufferView':view(b)} for b,mt in images]
    doc={'asset':{'version':'2.0','generator':'people.py'},'scene':0,'scenes':[{'nodes':[nb+2]}],'nodes':nodes,'meshes':[{'name':'char1','primitives':pr}],'skins':[{'joints':list(range(nb)),'inverseBindMatrices':ibm,'skeleton':0}],
      'accessors':acc,'materials':mats,'images':im,'textures':[{'source':i,'sampler':0} for i in range(len(im))],'samplers':[{'magFilter':9729,'minFilter':9987,'wrapS':10497,'wrapT':10497}]}
    while len(bin_)%4: bin_.append(0)
    doc['bufferViews']=views; doc['buffers']=[{'byteLength':len(bin_)}]
    js=json.dumps(doc,separators=(',',':')).encode(); js+=b' '*(-len(js)%4)
    open(out,'wb').write(struct.pack('<III',0x46546C67,2,12+8+len(js)+8+len(bin_))+struct.pack('<II',len(js),0x4E4F534A)+js+struct.pack('<II',len(bin_),0x004E4942)+bytes(bin_))

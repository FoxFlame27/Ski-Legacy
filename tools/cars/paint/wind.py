# pieces of a car's model whose triangles run the wrong way round (drawn inside out: culled from outside): wind.py <plain glb…>
import os
HERE=os.path.dirname(os.path.abspath(__file__))+'/'; WORK=os.environ.get('CARS_WORK','.').rstrip('/')+'/'   # (paint.sh)
import sys,json,numpy as np
S=WORK; sys.path.insert(0,HERE)
from mats import load,acc,nodem
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
fits=json.load(open(HERE+'fits.json'))
for path in sys.argv[1:]:
    name=path.split('/')[-1][:-4]; j,b=load(path); F=fits.get(name) or fits.get(name.replace('_full','')); fit=np.array(F['fit'],float).reshape(4,4).T; rows=[]; hide=set(F.get('hide',[]))
    def walk(i,P):
        n=j['nodes'][i]; M=P@nodem(n)
        if 'mesh' in n and n.get('name') not in hide:
            for q,p in enumerate(j['meshes'][n['mesh']]['primitives']):
                if 'NORMAL' not in p['attributes']: continue
                v=acc(j,b,p['attributes']['POSITION']); nn=acc(j,b,p['attributes']['NORMAL']); f=acc(j,b,p['indices']).reshape(-1,3).astype(int) if 'indices' in p else np.arange(len(v)).reshape(-1,3)
                A=fit@M; w=(A[:3,:3]@v.T).T+A[:3,3]; det=np.linalg.det(A[:3,:3]); N=(np.linalg.inv(A[:3,:3]).T@nn.T).T
                if abs(det)<1e-9: continue
                N/=np.maximum(1e-9,np.linalg.norm(N,axis=1))[:,None]
                t=w[f]; g=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0])*np.sign(det); ar=np.linalg.norm(g,axis=1)/2; d=(g*N[f].mean(1)).sum(1)
                _,u=np.unique(np.round(w,5),axis=0,return_inverse=True); u=u.reshape(-1); fu=u[f]; k=u.max()+1
                C=coo_matrix((np.ones(len(f)*2),(np.r_[fu[:,0],fu[:,1]],np.r_[fu[:,1],fu[:,2]])),shape=(k,k)); _,lab=connected_components(C,directed=False); l=lab[fu[:,0]]
                bad=np.bincount(l,weights=(d<0)*ar,minlength=l.max()+1); tot=np.bincount(l,weights=ar,minlength=l.max()+1); m=j['materials'][p['material']]
                for c in np.where((bad>0.9*tot)&(tot>0.0004))[0]:
                    ce=t[l==c].reshape(-1,3); rows.append((tot[c],p['material'],m['name'],'double' if m.get('doubleSided') else 'single',(l==c).sum(),np.round(ce.mean(0),2),np.round(np.ptp(ce,axis=0),2)))
        for c in n.get('children',[]): walk(c,M)
    for r in j['scenes'][j.get('scene',0)]['nodes']: walk(r,np.eye(4))
    s=[r for r in rows if r[3]=='single']; print('==',name,'wrong way round: single-sided',len(s),'area %.3f'%sum(r[0] for r in s),'| double',len(rows)-len(s),'area %.3f'%sum(r[0] for r in rows if r[3]!='single'))
    for r in sorted(s,key=lambda r:-r[0])[:8]: print('   area %.4f mat %d %s tris %d at %s size %s'%(r[0],r[1],r[2],r[4],r[5],r[6]))

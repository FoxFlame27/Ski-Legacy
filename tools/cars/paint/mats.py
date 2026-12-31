import sys,json,struct,numpy as np
def load(p):
    b=open(p,'rb').read(); n=struct.unpack('<I',b[12:16])[0]; j=json.loads(b[20:20+n]); o=20+n; m=struct.unpack('<I',b[o:o+4])[0]; return j,b[o+8:o+8+m]
CT={5120:'i1',5121:'u1',5122:'i2',5123:'u2',5125:'u4',5126:'f4'}; NC={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}
def acc(j,b,i):
    a=j['accessors'][i]; v=j['bufferViews'][a['bufferView']]; c=NC[a['type']]; dt=np.dtype('<'+CT[a['componentType']]); o=v.get('byteOffset',0)+a.get('byteOffset',0); st=v.get('byteStride',0) or dt.itemsize*c
    if st==dt.itemsize*c: x=np.frombuffer(b,dt,a['count']*c,o).reshape(-1,c)
    else: x=np.stack([np.frombuffer(b,dt,c,o+k*st) for k in range(a['count'])])
    x=x.astype(np.float64) if a.get('normalized') or a['componentType']==5126 else x
    if a.get('normalized'): x=x/{5120:127,5121:255,5122:32767,5123:65535}[a['componentType']]
    return x
def nodem(n):
    if 'matrix' in n: return np.array(n['matrix'],float).reshape(4,4).T
    t=np.array(n.get('translation',[0,0,0]),float); q=n.get('rotation',[0,0,0,1]); s=np.array(n.get('scale',[1,1,1]),float); x,y,z,w=q
    R=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
    M=np.eye(4); M[:3,:3]=R*s; M[:3,3]=t; return M
def parts(j,b):
    out=[]
    def walk(i,P):
        n=j['nodes'][i]; M=P@nodem(n)
        if 'mesh' in n:
            for k,p in enumerate(j['meshes'][n['mesh']]['primitives']):
                v=acc(j,b,p['attributes']['POSITION']); v=(M[:3,:3]@v.T).T+M[:3,3]
                f=acc(j,b,p['indices']).reshape(-1,3).astype(np.int64) if 'indices' in p else np.arange(len(v)).reshape(-1,3)
                out.append((n.get('name','?'),p.get('material',-1),v,f,p))
        for c in n.get('children',[]): walk(c,M)
    for r in j['scenes'][j.get('scene',0)]['nodes']: walk(r,np.eye(4))
    return out
if __name__=='__main__':
    for p in sys.argv[1:]:
        j,b=load(p); P=parts(j,b); A={}; T={}; lo=np.min([v.min(0) for _,_,v,_,_ in P],0); hi=np.max([v.max(0) for _,_,v,_,_ in P],0)
        for _,m,v,f,_ in P:
            a=0.5*np.linalg.norm(np.cross(v[f[:,1]]-v[f[:,0]],v[f[:,2]]-v[f[:,0]]),axis=1).sum(); A[m]=A.get(m,0)+a; T[m]=T.get(m,0)+len(f)
        print('==',p.split('/')[-1],'size',np.round(hi-lo,2),'tris',sum(T.values()),'parts',len(P),'images',[ (i.get('name','')[:18],i.get('mimeType','')[6:]) for i in j.get('images',[])][:12])
        for m in sorted(A,key=lambda k:-A[k])[:14]:
            q=j['materials'][m] if m>=0 else {}; r=q.get('pbrMetallicRoughness',{})
            print('   %2d %-26s area %6.2f tris %7d col %s %s%s m %.2f r %.2f %s'%(m,q.get('name','?')[:26],A[m],T[m],np.round(r.get('baseColorFactor',[1,1,1,1]),2).tolist(),'TEX ' if 'baseColorTexture' in r else '','N ' if 'normalTexture' in q else '',r.get('metallicFactor',1),r.get('roughnessFactor',1),q.get('alphaMode','')))

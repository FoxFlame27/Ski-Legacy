# bends.py [write]: the massifs keep clear of where the Express runs since its real curves (Dec 29 2026: a massif's slope lay
# over the new curve behind Big Air). Lowers the "distance to the ground that stays" (the PNGs' second channel) round every
# open piece of line that moved more than 6 m from lines.json's old one. Needs data/transport.* (export_net.mjs).
import json,gzip,io,os,sys,struct,zlib,numpy as np,zstandard,numba
from scipy.spatial import cKDTree
M=os.path.dirname(os.path.abspath(__file__))+'/'; D=M+'../../data/'
rd=lambda f: zstandard.ZstdDecompressor().stream_reader(io.BytesIO(open(D+f,'rb').read())).read()
E=json.loads(rd('transport.json.zst'))['net']['express']; b=rd('transport.bin.zst')
src=E if 'X' in E else E['line']; X,Z=(np.frombuffer(b,np.float32,src[k]['n'],src[k]['off']) for k in 'XZ')
old=np.array(json.load(gzip.open(M+'lines.json.gz'))['ex'],float)[:,:2]; new=np.stack([X,Z],1); s=np.arange(len(X))*2.0
tun=np.zeros(len(s),bool)
for t in E['tunnels']: tun|=(s>t['s0']+4)&(s<t['s1']-4)
tree=cKDTree(new[(cKDTree(old).query(new)[0]>6)&~tun])
png=None; exec(open(M+'pack.py').read().split('def png')[1].join(['def png','']).split('O=HERE')[0])
@numba.njit
def unfilter(raw,out):
    H,W=out.shape
    for y in range(H):
        for x in range(W):
            a=int(out[y,x-4]) if x>=4 else 0; u=int(out[y-1,x]) if y else 0; c=int(out[y-1,x-4]) if y and x>=4 else 0
            p=a+u-c; pa=abs(p-a); pb=abs(p-u); pc=abs(p-c); r=a if pa<=pb and pa<=pc else (u if pb<=pc else c)
            out[y,x]=(int(raw[y,x+1])+r)&255
for fn,x0,cell in (('massif_near.png',-8192,16),('massif_far.png',-16384,32)):
    f=open(M+fn,'rb').read(); pos=8; dat=b''
    while pos<len(f):
        n,=struct.unpack('>I',f[pos:pos+4]); k=f[pos+4:pos+8]
        if k==b'IHDR': w,h=struct.unpack('>II',f[pos+8:pos+16])
        if k==b'IDAT': dat+=f[pos+8:pos+8+n]
        pos+=12+n
    raw=np.frombuffer(zlib.decompress(dat),np.uint8).reshape(h,w*4+1); out=np.zeros((h,w*4),np.uint8); unfilter(raw,out)
    A=np.frombuffer(out.tobytes(),'>u2').reshape(h,w,2); G=A[...,1].astype(float); gz,gx=np.mgrid[0:h,0:w]*cell+x0
    m=tree.query(np.stack([gx.ravel(),gz.ravel()],1),distance_upper_bound=200)[0].reshape(G.shape)
    G2=np.minimum(G,np.round(np.where(np.isfinite(m),np.clip((m-22)*0.55,0,255),255))); print(fn,'cells changed',int((G2<G).sum()))
    if 'write' in sys.argv: png(M+fn,A[...,0]/8-3000,G2)

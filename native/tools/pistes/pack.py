# pack.py <out.bin.zst>: level.npz -> the tiles the game adds to its ground (World::load: "SLL1", the layout of cuts.bin)
import numpy as np, struct, sys, zstandard
d=np.load('level.npz'); C,T=2,32; tiles={}
for k in np.unique(d['k']):
    m=d['k']==k; P=d['P'][m]; H=d['H'][m]; xs=np.unique(P[:,0]); zs=np.unique(P[:,1]); G=H.reshape(len(zs),len(xs)); i0=int(round(xs[0]/C)); j0=int(round(zs[0]/C))
    for tx in range(i0//T-1,(i0+len(xs))//T+1):
        for tz in range(j0//T-1,(j0+len(zs))//T+1):
            v=np.zeros((T+1,T+1)); a=np.arange(T+1)+tx*T-i0; b=np.arange(T+1)+tz*T-j0; ia=(a>=0)&(a<len(xs)); ib=(b>=0)&(b<len(zs))
            if ia.any() and ib.any(): v[np.ix_(ib,ia)]=G[np.ix_(b[ib],a[ia])]
            if np.abs(v).max()>0.004: tiles[(tx,tz)]=tiles.get((tx,tz),0)+v
out=bytearray(b'SLL1'+struct.pack('<iii',C,T,len(tiles)))
for (tx,tz),v in sorted(tiles.items()):
    scale=max(np.abs(v).max()/32000,0.001); q=np.round(v/scale).astype(np.int64); p=np.zeros_like(q); p[:,1:]+=q[:,:-1]; p[1:,:]+=q[:-1,:]; p[1:,1:]-=q[:-1,:-1]
    r=((q-p+32768)%65536-32768).astype(np.int32); z=(((r<<1)^(r>>31))&0xffff).astype(np.uint16).ravel()
    out+=struct.pack('<iif',tx,tz,scale)+(z&255).astype(np.uint8).tobytes()+(z>>8).astype(np.uint8).tobytes()
open(sys.argv[1],'wb').write(zstandard.ZstdCompressor(level=19).compress(bytes(out))); print(len(tiles),'tiles',len(out),'bytes, packed',len(open(sys.argv[1],'rb').read()))

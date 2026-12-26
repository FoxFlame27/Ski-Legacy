# pack.py <tag>: the massif for the game: two 16-bit grey + alpha PNGs (inner 16 m, outer 32 m grid): height (m + 3000) * 8, how far the ground that stays is (m, up to 255)
import numpy as np,sys,zlib,struct
import os; HERE=os.path.dirname(os.path.abspath(__file__))+'/'; t=sys.argv[1]
def png(fn,h,d):
    n=h.shape[0]; a=np.zeros((n,n,2),'>u2'); a[...,0]=np.round((h+3000)*8).clip(0,65535); a[...,1]=np.round(d).clip(0,255)
    b=np.frombuffer(a.tobytes(),np.uint8).reshape(n,n*4).astype(np.int16); up=np.vstack([np.zeros((1,n*4),np.int16),b[:-1]]); lf=np.hstack([np.zeros((n,4),np.int16),b[:,:-4]]); ul=np.hstack([np.zeros((n,4),np.int16),up[:,:-4]])
    p=lf+up-ul; pa,pb,pc=np.abs(p-lf),np.abs(p-up),np.abs(p-ul); pr=np.where((pa<=pb)&(pa<=pc),lf,np.where(pb<=pc,up,ul)); r=((b-pr)&255).astype(np.uint8)
    raw=np.hstack([np.full((n,1),4,np.uint8),r]).tobytes(); ch=lambda k,v: struct.pack('>I',len(v))+k+v+struct.pack('>I',zlib.crc32(k+v))
    open(fn,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',n,n,16,4,0,0,0))+ch(b'IDAT',zlib.compress(raw,9))+ch(b'IEND',b'')); print(fn,__import__('os').path.getsize(fn))
O=HERE
png(O+'massif_near.png',np.load(t+'_i.npy'),np.load('keep_i.npz')['d']); png(O+'massif_far.png',np.load(t+'_o.npz')['h'],np.load('keep_o.npz')['d'])

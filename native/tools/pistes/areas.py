# areas.py <area,...> <out.jpg> [half m]: the ground before and after, seen from above (light from the left, a line every 2 m), run edges red, things that stay cyan
import sys, numpy as np
from after import *
from PIL import Image, ImageDraw
from scipy.ndimage import zoom
want=[int(v) for v in sys.argv[1].split(',')]; HALF=float(sys.argv[3]) if len(sys.argv)>3 else 110; tiles=[]
d0=np.load('level.npz')
for xs,zs,DL,R,inn,k in grids:
    if k not in want: continue
    m=d0['k']==k; edge=d0['edge'][m].reshape(len(zs),len(xs)); hold=d0['hold'][m].reshape(len(zs),len(xs))
    j,i=np.unravel_index(np.argmax(np.abs(DL)),DL.shape); n=int(HALF/2)
    if len(sys.argv)>4: cx,cz=[float(v) for v in sys.argv[4].split(',')]; i=int(np.argmin(abs(xs-cx))); j=int(np.argmin(abs(zs-cz)))
    i=int(np.clip(i,n,len(xs)-n-1)) if len(xs)>2*n+1 else len(xs)//2; j=int(np.clip(j,n,len(zs)-n-1)) if len(zs)>2*n+1 else len(zs)//2
    sl=(slice(max(0,j-n),j+n),slice(max(0,i-n),i+n)); row=[]
    for T in (R,R+DL):
        t=zoom(T[sl],5,order=1); e=zoom(edge[sl].clip(-50,50),5,order=1); h=zoom(hold[sl],5,order=1); gz,gx=np.gradient(t,.4)
        s=np.clip(.62+(-gx*-.5-gz*-.35)/np.sqrt(1+gx*gx+gz*gz)*.9,0,1); im=np.stack([s*235,s*240,s*250],-1)
        ln=np.abs((t%2)-1)>1-.05*np.hypot(gx,gz).clip(.05,2)*2; im[ln]*=.72
        im[np.abs(e)<.45]=(225,40,30); im[(h>.5)&(e>-99)]=im[(h>.5)&(e>-99)]*.6+np.array([0,160,190])*.4
        row.append(im)
    a=Image.fromarray(np.concatenate([row[0],np.zeros((row[0].shape[0],8,3))+30,row[1]],1).astype(np.uint8)); a=a.resize((1400,int(1400*a.height/a.width))); ImageDraw.Draw(a).text((8,6),'area %d  middle %.0f,%.0f  change %.1f to %.1f m'%(k,xs[i],zs[j],DL.min(),DL.max()),fill=(200,0,0)); tiles.append(a)
o=Image.new('RGB',(1400,sum(t.height+6 for t in tiles))); y=0
for t in tiles: o.paste(t,(0,y)); y+=t.height+6
o.save(sys.argv[2],quality=86); print(o.size)

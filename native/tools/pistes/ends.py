# ends.py <out.json> [picture.jpg]: the last hundred metres of the four runs that come down to the village, led to one crossing
# of the Express where the line lies level with the snow (export_world.mjs puts them in place of the old ones).
# (run from native/build/pistes, before the world's data is made anew: it starts from the runs as they were)
import sys, json
from samples import *
import zstandard
B=zstandard.ZstdDecompressor().stream_reader(open(D+'transport.bin.zst','rb')).read(); X_=t['net']['express']; f_=lambda k:np.frombuffer(B,np.float32,X_[k]['n'],X_[k]['off']).astype(float)
EX=np.c_[f_('X'),f_('Y'),f_('Z')]
def P(s,l):   # s along the line, l to its right (the village's side)
    i=int(s//2); a=EX[i][[0,2]]; b=EX[i+1][[0,2]]; d=(b-a)/np.hypot(*(b-a)); m=a+(b-a)*(s/2-i); return m+np.array([-d[1],d[0]])*l
S0,S1=201.0,217.0                       # where the lane goes in (16 m before the line) and comes out (16 m past it)
IN,OUT=P(S0,-16),P(S1,16); DIR=(OUT-IN)/np.hypot(*(OUT-IN)); END=OUT+DIR*7
def bez(p0,d0,p1,d1,n=60):
    L=np.hypot(*(p1-p0)); a=p0+d0*L*.42; b=p1-d1*L*.42; u=np.linspace(0,1,n)[:,None]; return (1-u)**3*p0+3*(1-u)**2*u*a+3*(1-u)*u*u*b+u**3*p1
# run: how many metres before its old end it leaves its line, points it passes on the way (s, l)
RUNS={'Panorama':(122,[(177,-35)]),'Legacy Peak Run':(130,[]),'Kandahar':(128,[]),'Edelweiss':(78,[])}
def ends():
    out={}
    for n,(back,via) in RUNS.items():
        q=[p for m,p in Q if m==n][0]; d=np.diff(q,axis=0); L=np.r_[0,np.cumsum(np.hypot(d[:,0],d[:,1]))]; k=int(np.searchsorted(L,L[-1]-back)); p0=q[k]; d0=q[k+1]-q[k-1]; d0/=np.hypot(*d0)
        pts=[p0]; dirs=[d0]
        for s,l in via: pts.append(P(s,l)); dirs.append(None)
        pts.append(IN); dirs.append(DIR)
        for i in range(1,len(pts)-1): v=pts[i+1]-pts[i-1]; dirs[i]=v/np.hypot(*v)
        c=[bez(pts[i],dirs[i],pts[i+1],dirs[i+1]) for i in range(len(pts)-1)]; c.append(np.array([IN+DIR*u for u in np.linspace(0,np.hypot(*(END-IN)),40)]))
        c=np.concatenate([c[0]]+[x[1:] for x in c[1:]]); s=np.r_[0,np.cumsum(np.hypot(*np.diff(c,axis=0).T))]; m=int(round(s[-1]/8)); g=np.linspace(0,s[-1],m+1)
        out[n]=dict(keep=k+1,pts=np.c_[np.interp(g,s,c[:,0]),np.interp(g,s,c[:,1])][1:].round(3).tolist())
    return out
if __name__=='__main__':
    o=ends(); json.dump(o,open(sys.argv[1],'w')); print({n:(v['keep'],len(v['pts'])) for n,v in o.items()},'lane',IN.round(1),OUT.round(1),'end',END.round(1),'direction',DIR.round(3))
    for n,v in o.items():
        q=[p for m,p in Q if m==n][0]; c=np.r_[q[:v['keep']],v['pts']][-24:]; e=np.diff(c,axis=0); h=np.unwrap(np.arctan2(e[:,0],e[:,1])); r=8/np.maximum(np.abs(np.diff(h)),1e-6); print('  ',n,'tightest bend %.0f m'%r.min())
    if len(sys.argv)>2:
        from PIL import Image, ImageDraw
        x0,z0,w=-70.,-215.,150.; k=8; g=np.arange(0,w,1.); XX,ZZ=np.meshgrid(x0+g,z0+g); H=raw(np.c_[XX.ravel(),ZZ.ravel()],'e',True)[:,0].reshape(XX.shape)
        gy,gx=np.gradient(H); sh=np.clip(.62+.5*(gx*.7+gy*.7),0,1); im=Image.fromarray((sh*255).astype(np.uint8)).resize((int(w*k),)*2,Image.BICUBIC).convert('RGB'); dr=ImageDraw.Draw(im); xy=lambda p:((p[0]-x0)*k,(p[1]-z0)*k)
        for lv in np.arange(-12,40,1.):
            m=(H>lv); e=(m[1:,:-1]!=m[:-1,:-1])|(m[:-1,1:]!=m[:-1,:-1])
            for j,i in zip(*np.where(e)): dr.rectangle([i*k+2,j*k+2,i*k+4,j*k+4],fill=(120,150,200) if lv%5 else (40,70,160))
        for o_ in (-2.3,2.3): dr.line([xy(P(s,o_)) for s in np.arange(100,275,2.)],fill=(60,40,30),width=5)
        for (n,v),c in zip(o.items(),((30,140,60),(30,90,200),(200,40,40),(200,140,0))):
            q=[p for m,p in Q if m==n][0]; dr.line([xy(p) for p in q],fill=c,width=2); dr.line([xy(p) for p in np.r_[q[:v['keep']],v['pts']]],fill=c,width=5)
        for s in range(100,275,10): a=xy(P(s,-7)); dr.text(a,str(s),fill=(0,0,0))
        dr.rectangle([*xy((-6,-76)),*xy((6,-65))],outline=(200,0,0),width=3); im.save(sys.argv[2],quality=90)

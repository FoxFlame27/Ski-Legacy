# the four runs' last hundred metres led over the gallery in front of the village tunnel (native/tools/pistes/ends.py, Jan 1 2027)
import sys, json, os
R=os.path.abspath(os.path.join(os.path.dirname(__file__),'..','..')); sys.path.insert(0,R+'/tools/pistes')
os.environ['PISTES_WORK']=R+'/build/pistes'
os.chdir(R+'/build/pistes')
import numpy as np
from samples import *
import zstandard
B=zstandard.ZstdDecompressor().stream_reader(open(D+'transport.bin.zst','rb')).read(); X_=t['net']['express']; f_=lambda k:np.frombuffer(B,np.float32,X_[k]['n'],X_[k]['off']).astype(float)
EX=np.c_[f_('X'),f_('Y'),f_('Z')]
def P(s,l):
    i=int(s//2); a=EX[i][[0,2]]; b=EX[i+1][[0,2]]; d=(b-a)/np.hypot(*(b-a)); m=a+(b-a)*(s/2-i); return m+np.array([-d[1],d[0]])*l
def Y(s): return np.interp(s/2,np.arange(len(EX)),EX[:,1])
if __name__=='__main__':
    for s in range(236,284,4): print(s,P(s,0).round(1),round(float(Y(s)),2),[round(float(h),2) for h in raw(np.array([P(s,l) for l in (-30,-24,-20,-16,-13,0,13,16,20,24,30)]),'e',True)[:,0]])
    for n,q in Q:
        if n in ('Panorama','Legacy Peak Run','Kandahar','Edelweiss'):
            d=np.diff(q,axis=0); L=np.r_[0,np.cumsum(np.hypot(d[:,0],d[:,1]))]; k=np.searchsorted(L,L[-1]-230); print(n,len(q),q[-1].round(1)); g=np.arange(L[k],L[-1],14); pp=np.c_[np.interp(g,L,q[:,0]),np.interp(g,L,q[:,1])]; hh=raw(pp,'e',True)[:,0]; print('   ',[(round(L[-1]-a),*p.round(0).astype(int).tolist(),round(float(h),1)) for a,p,h in zip(g,pp,hh)])
IN,OUT=P(262,-17),P(270,12); DIR=(OUT-IN)/np.hypot(*(OUT-IN)); END=np.array([16.5,-76.0]); EDIR=np.array([-1.0,-0.15]); EDIR/=np.hypot(*EDIR)
un=lambda v:np.array(v,float)/np.hypot(*v)
M,MD,YM=np.array([49.,-148.]),un((8,25)),2.9      # the four of them together from here on
def bez(p0,d0,p1,d1,n=60,k=.40):
    L=np.hypot(*(p1-p0)); a=p0+d0*L*k; b=p1-d1*L*k; u=np.linspace(0,1,n)[:,None]; return (1-u)**3*p0+3*(1-u)**2*u*a+3*(1-u)*u*u*b+u**3*p1
def smooth(c,sg=6.0):   # (no bend tighter than people can ski it)
    s=np.r_[0,np.cumsum(np.hypot(*np.diff(c,axis=0).T))]; g=np.linspace(0,s[-1],int(s[-1])+1); X=np.c_[np.interp(g,s,c[:,0]),np.interp(g,s,c[:,1])]
    n=24; a=2*X[0]-X[n:0:-1]; b=2*X[-1]-X[-2:-n-2:-1]; E=np.r_[a,X,b]; k=np.exp(-np.arange(-n,n+1)**2/(2*sg*sg)); k/=k.sum(); return np.c_[np.convolve(E[:,0],k,'valid'),np.convolve(E[:,1],k,'valid')]
RUNS={'Panorama':(112,[(-6,-184)]),'Legacy Peak Run':(140,[(-12,-201)]),'Kandahar':(118,[]),'Edelweiss':(98,[])}
def ends():
    out={}
    for n,(back,via) in RUNS.items():
        q=[p for m,p in Q if m==n][0]; d=np.diff(q,axis=0); L=np.r_[0,np.cumsum(np.hypot(d[:,0],d[:,1]))]; k=int(np.searchsorted(L,L[-1]-back)); p0=q[k]; d0=un(q[k+1]-q[k-1])
        pts=[p0]+[np.array(v,float) for v in via]+[M,IN]; dirs=[d0]+[None]*len(via)+[MD,DIR]
        for i in range(1,1+len(via)): dirs[i]=un(pts[i+1]-pts[i-1])
        c=[bez(pts[i],dirs[i],pts[i+1],dirs[i+1]) for i in range(len(pts)-1)]; c.append(np.array([IN+(OUT-IN)*u for u in np.linspace(0,1,30)])); c.append(bez(OUT,DIR,END,EDIR,30,.5))
        c=np.concatenate([c[0]]+[x[1:] for x in c[1:]]); c=smooth(c); s=np.r_[0,np.cumsum(np.hypot(*np.diff(c,axis=0).T))]; m=int(round(s[-1]/6)); g=np.linspace(0,s[-1],m+1)
        X=np.c_[np.interp(g,s,c[:,0]),np.interp(g,s,c[:,1])]; h=raw(X,'e',True)[:,0]
        h0=raw(np.array([p0]),'e',True)[0,0]; sl=(h0-raw(np.array([q[k-2]]),'e',True)[0,0])/np.hypot(*(q[k-2]-p0))
        sm=s[int(np.argmin(np.hypot(*(c-M).T)))]; sx=s[int(np.argmin(np.hypot(*(c-P(261,0)).T)))]; st=(0.85-YM)/(sx-sm)
        u=np.clip(g/sm,0,1); m0=np.clip(sl*sm,3*(YM-h0),0); m1=np.clip(st*sm,3*(YM-h0),0)
        y=(2*u**3-3*u**2+1)*h0+(u**3-2*u**2+u)*m0+(3*u**2-2*u**3)*YM+(u**3-u**2)*m1
        y=np.where(g>sm,YM+(g-sm)*st,y); w=np.clip((g-sx)/(g[-1]-sx),0,1); y=np.where(g>sx,0.85-0.40*w,y)
        out[n]=dict(keep=k+1,frm=p0,pts=X[1:],y=y[1:],h=h[1:],h0=h0,len=sx,e=st*100)
    return out
if __name__=='__main__':
    o=ends(); print('lane',IN.round(1),OUT.round(1))
    for n,v in o.items():
        X=np.r_[[v['frm']],v['pts']]; e=np.diff(X,axis=0); a=np.unwrap(np.arctan2(e[:,0],e[:,1])); r=6/np.maximum(np.abs(np.diff(a)),1e-6); print(n,v['keep'],'from',v['frm'].round(1),'h0',round(float(v['h0']),2),'len',round(float(v['len'])),'power',round(float(v['e']),2),'tightest',r.min().round(0),'at',X[int(r.argmin())+1].round(0),'fill',round(float((v['y']-v['h'])[:-9].max()),1),round(float((v['y']-v['h'])[:-9].min()),1))
        print('   ',[(int(p[0]),int(p[1]),round(float(y),1),round(float(h),1)) for p,y,h in zip(v['pts'],v['y'],v['h'])][::2])
    if len(sys.argv)>1:
        with open(sys.argv[1],'w') as f:
            for n,v in o.items():
                f.write('    {"%s", %d, {%.2f, %.2f}, {%s}},\n'%(n,v['keep'],*v['frm'],', '.join('{%.2f, %.2f, %.2f}'%(p[0],p[1],y) for p,y in zip(v['pts'],v['y']))))
        from PIL import Image, ImageDraw
        x0,z0,wd=-75.,-225.,160.; k=7; g=np.arange(0,wd,1.); XX,ZZ=np.meshgrid(x0+g,z0+g); H=raw(np.c_[XX.ravel(),ZZ.ravel()],'e',True)[:,0].reshape(XX.shape)
        gy,gx=np.gradient(H); sh=np.clip(.62+.5*(gx*.7+gy*.7),0,1); im=Image.fromarray((sh*255).astype(np.uint8)).resize((int(wd*k),)*2,Image.BICUBIC).convert('RGB'); dr=ImageDraw.Draw(im); xy=lambda p:((p[0]-x0)*k,(p[1]-z0)*k)
        for o_ in (-2.3,2.3): dr.line([xy(P(s,o_)) for s in np.arange(100,290,2.)],fill=(60,40,30),width=4)
        for s in (252,272): dr.line([xy(P(s,-15)),xy(P(s,15))],fill=(200,0,200),width=3)
        for (n,v),c in zip(o.items(),((30,140,60),(30,90,200),(200,40,40),(200,140,0))):
            q=[p for m,p in Q if m==n][0]; dr.line([xy(p) for p in np.r_[q[:v['keep']],v['pts']]],fill=c,width=4)
        im.save(sys.argv[2],quality=88)

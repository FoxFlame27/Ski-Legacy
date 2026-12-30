# bridge_check.py [out.jpg]: the two crossings as bridge.py laid them out: the run's profile, its lean, the room over the rails; a picture from above
import numpy as np, sys
from bridge import *
from scipy.interpolate import RegularGridInterpolator as RG
d=np.load('level.npz'); M=samples(); names=[n for n,_ in Q]; pics=[]
for j,(name,s0,s1,a,b) in enumerate(SPAN):
    m=d['k']==100+j; P=d['P'][m]; xs=np.unique(P[:,0]); zs=np.unique(P[:,1]); sh=(len(zs),len(xs)); R=d['R'][m].reshape(sh); H=d['H'][m].reshape(sh); T=RG((zs,xs),R+H); T0=RG((zs,xs),R)
    k=np.where((M[:,0]==names.index(name))&(M[:,1]>=a-30)&(M[:,1]<=b+30))[0]; A=lambda f:np.array([f((M[k,2:4]+M[k,4:6]*(M[k,8]*o)[:,None])[:,::-1]) for o in (-1,-.5,0,.5,1)])
    h,h0=A(T),A(T0); o=near(M[k,2:4],s0,s1); print(name)
    for i in range(len(k)):
        g=(h[2,i]-h[2,min(i+1,len(k)-1)])/8*100; g0=(h0[2,i]-h0[2,min(i+1,len(k)-1)])/8*100
        print('%5.0f lat %+6.1f over the rail %+6.1f | was %6.1f (%4.0f%%) now %6.1f (%4.0f%%) lean %+5.1f deg | %s'%(M[k[i],1],o[i,1],h[2,i]-o[i,2],h0[2,i],g0,h[2,i],g,np.degrees(np.arctan((h[4,i]-h[0,i])/(2*M[k[i],8]))),' '.join('%6.1f'%v for v in h[:,i])))
    q=near(P,s0,s1); st=(q[:,0]>s0)&(q[:,0]<s1)&(np.abs(q[:,1])<6.5); c=(R+H).ravel()[st]-q[st,2]; print('over the rails within 6.5 m: %.2f to %.2f m; largest rise %.1f m, deepest cut %.1f m'%(c.min(),c.max(),H.max(),H.min()))
    out=(np.abs(H)>.05).ravel(); print('changed %d m2'%(out.sum()*4))
if len(sys.argv)>1:
    from PIL import Image
    from scipy.ndimage import zoom
    for j,(name,s0,s1,a,b) in enumerate(SPAN):
        m=d['k']==100+j; P=d['P'][m]; xs=np.unique(P[:,0]); zs=np.unique(P[:,1]); sh=(len(zs),len(xs)); R=d['R'][m].reshape(sh); H=d['H'][m].reshape(sh); q=near(P,s0,s1); row=[]
        for T in (R,R+H):
            t=zoom(T,4,order=1); gz,gx=np.gradient(t,.5); s=np.clip(.62+(-gx*-.5-gz*-.35)/np.sqrt(1+gx*gx+gz*gz)*.9,0,1); im=np.stack([s*235,s*240,s*250],-1); ln=np.abs((t%2)-1)>1-.05*np.hypot(gx,gz).clip(.05,2)*2; im[ln]*=.72
            e=zoom(d['edge'][m].reshape(sh).clip(-50,50),4,order=1); im[np.abs(e)<.45]=(225,40,30); l=zoom(np.abs(q[:,1]).reshape(sh).clip(0,99),4,order=1); s_=zoom(q[:,0].reshape(sh),4,order=1); im[np.abs(l-2.3)<.4]=(40,60,90); im[(np.abs(l-6.4)<.35)&(s_>s0)&(s_<s1)]=(0,120,200); row.append(im)
        x=Image.fromarray(np.concatenate([row[0],np.zeros((row[0].shape[0],8,3))+30,row[1]],1).astype(np.uint8)); pics.append(x.resize((1300,int(1300*x.height/x.width))))
    o=Image.new('RGB',(1300,sum(p.height+6 for p in pics))); y=0
    for p in pics: o.paste(p,(0,y)); y+=p.height+6
    o.save(sys.argv[1],quality=88)

# common.py: the game's data and its own ground for the piste tools beside it (poles and nets against the edges of the runs: the
# game checks that itself, the [edges] lines of its log: native/src/world/piste_edges.cpp)
import json, zstandard, sys, collections, subprocess, numpy as np, os
ROOT=os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','..'))
S=os.environ.get('PISTES_WORK',ROOT+'/native/build/pistes')+'/'   # (the working files; run the tools from there)
D=ROOT+'/native/data/'
HT=S+'ground'   # (the game's own ground as a program: mk.sh)
os.makedirs(S,exist_ok=True)
def rd(f): return json.loads(zstandard.ZstdDecompressor().stream_reader(open(D+f,'rb')).read())
w=rd('world.json.zst'); r=rd('resort.json.zst'); t=rd('transport.json.zst')
def ask(P):
    P=np.asarray(P,float).reshape(-1,2); P.tofile(S+'p.f64')
    subprocess.run([HT,'@'+S+'p.f64,'+S+'o.f32'],cwd=ROOT,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    return np.fromfile(S+'o.f32',np.float32).reshape(-1,8)
pistes=w['layout']['pistes']
Q=[(q['name'],np.array([[p[0],p[1]] for p in q['pts']])) for q in pistes]
allp=np.concatenate([q for _,q in Q]); own=np.concatenate([[i]*len(q) for i,(_,q) in enumerate(Q)])
from scipy.spatial import cKDTree
KT=cKDTree(allp)
def run(P): d,i=KT.query(P); return own[i],d

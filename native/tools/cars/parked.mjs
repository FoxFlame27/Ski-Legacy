// parked.mjs <car> <out.glb> <error m> [least share]: the car as it stands in the street, its outside taken anew from the full model
// with the surface's direction kept (the old one had been thinned by distance alone: dented, wavy panels)
import fs from 'fs';
const R=new URL("../../../node_modules/",import.meta.url).pathname;
const {NodeIO,MeshoptDecoder,MeshoptEncoder,MeshoptSimplifier,ALL_EXTENSIONS}=await (async()=>{
  const {createRequire}=await import('module'); const q=createRequire(R+'x.js'); const c=q('@gltf-transform/core'),x=q('@gltf-transform/extensions'),m=await import(R+'meshoptimizer/index.module.js');
  return {...c,...x,...m};})();
await MeshoptDecoder.ready; await MeshoptEncoder.ready; await MeshoptSimplifier.ready; MeshoptSimplifier.useExperimentalFeatures=true;
const [car,out,err,least]=[process.argv[2],process.argv[3],+process.argv[4],+(process.argv[5]||0.1)];
const D=new URL("../../../public/models/",import.meta.url).pathname;
const io=new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({'meshopt.decoder':MeshoptDecoder,'meshopt.encoder':MeshoptEncoder});
const base=await io.read(D+car+'.glb'),full=await io.read(D+car+'_full.glb');
const mul=(M,v,w)=>[0,1,2].map(r=>M[r]*v[0]+M[4+r]*v[1]+M[8+r]*v[2]+(w?M[12+r]:0));
const inv=M=>{const [a,b,c,,d,e,f,,g,h,i,,x,y,z]=M,A=e*i-f*h,B=f*g-d*i,C=d*h-e*g,q=1/(a*A+b*B+c*C);
  const I=[A*q,(c*h-b*i)*q,(b*f-c*e)*q,0,B*q,(a*i-c*g)*q,(c*d-a*f)*q,0,C*q,(b*g-a*h)*q,(a*e-b*d)*q,0,0,0,0,1]; const t=mul(I,[x,y,z],0); I[12]=-t[0];I[13]=-t[1];I[14]=-t[2]; return I;};
const nrm=v=>{const l=Math.hypot(...v)||1;return v.map(c=>c/l);};
const nT=(I,v)=>nrm([0,1,2].map(r=>I[r*4]*v[0]+I[r*4+1]*v[1]+I[r*4+2]*v[2]));   // (normals: by the inverse's transpose)
const OUT=/paint|window|glass|light|coloured|carbon|grille|phong|blackwash|silver|chrome|reflector|white|lens|badge|plate/i, IN=/^cab_|interior|engine|leather|grille/i;
const byName=new Map(); for(const n of full.getRoot().listNodes()) if(n.getMesh()){const k=n.getName(); if(!byName.has(k)) byName.set(k,[]); byName.get(k).push(n);}
// the car's size in its own units, for the error
const size=doc=>{let lo=[9e9,9e9,9e9],hi=[-9e9,-9e9,-9e9];for(const n of doc.getRoot().listNodes()){const m=n.getMesh();if(!m)continue;const W=n.getWorldMatrix();for(const p of m.listPrimitives()){const P=p.getAttribute('POSITION'),v=[];for(let i=0;i<P.getCount();i+=7){const q=mul(W,P.getElement(i,v),1);for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],q[k]);hi[k]=Math.max(hi[k],q[k]);}}}}return Math.max(...hi.map((v,k)=>v-lo[k]));};
const L=size(full),unit=L/5; const Lb=size(base); console.log(car,'length full',L.toFixed(3),'base',Lb.toFixed(3));
const S=Lb/L, buf=base.getRoot().listBuffers()[0], seen=new Set(); let was=0,now=0,src=0,miss=0; const per={};
for(const n of base.getRoot().listNodes()){const m=n.getMesh(); if(!m||seen.has(m))continue; seen.add(m);
  const fn=(byName.get(n.getName())||[])[0], W=n.getWorldMatrix(), WI=inv(W);
  for(const p of m.listPrimitives()){const mat=p.getMaterial()?.getName()||'',t0=p.getIndices().getCount()/3; was+=t0;
    if(!OUT.test(mat)||IN.test(mat)){now+=t0;continue;}
    const fps=fn?fn.getMesh().listPrimitives().filter(q=>q.getMaterial()?.getName()===mat):[];
    if(!fps.length||m.listPrimitives().filter(q=>q.getMaterial()?.getName()===mat).length!==1){miss+=t0;now+=t0;continue;}
    // (the full model keeps a panel's paint in several pieces: all of them, one after the other)
    const FW=fn.getWorldMatrix(),FI=inv(FW),T=fps[0].getAttribute('TEXCOORD_0'),c=fps.reduce((a,q)=>a+q.getAttribute('POSITION').getCount(),0);
    const pos=new Float32Array(c*3),nor=new Float32Array(c*3),uv=T?new Float32Array(c*2):null,ids=[]; let at=0;
    for(const q of fps){const P=q.getAttribute('POSITION'),N=q.getAttribute('NORMAL'),U=q.getAttribute('TEXCOORD_0');
      for(let i=0;i<P.getCount();i++){const o=at+i;pos.set(mul(FW,P.getElement(i,[]),1).map(x=>x/unit),o*3);nor.set(nT(FI,N.getElement(i,[])),o*3);if(uv&&U)uv.set(U.getElement(i,[]).slice(0,2),o*2);}
      for(const i of q.getIndices().getArray()) ids.push(i+at); at+=P.getCount();}
    const idx=new Uint32Array(ids),t1=idx.length/3; src+=t1;
    const body=/paint/i.test(mat),glass=/glass|window/i.test(mat),E=body?err:glass?err*1.6:err*3.2,W8=body?.35:glass?.3:.12;
    const scale=MeshoptSimplifier.getScale(pos,3);
    const [res]=t1>40&&!/grille|badge|plate/i.test(mat)?MeshoptSimplifier.simplifyWithAttributes(idx,pos,3,nor,3,[W8,W8,W8],null,Math.ceil(t1*least)*3,E/scale,['LockBorder']):[idx];
    // (only the corners still used)
    const map=new Map(),ni=new Uint32Array(res.length); res.forEach((o,i)=>{if(!map.has(o))map.set(o,map.size);ni[i]=map.get(o);});
    const k=map.size,np=new Float32Array(k*3),nn=new Int8Array(k*3),nu=T?new Float32Array(k*2):null;
    for(const [o,i] of map){np.set(mul(WI,[pos[o*3]*unit*S,pos[o*3+1]*unit*S,pos[o*3+2]*unit*S],1),i*3);
      const w=nrm([0,1,2].map(r=>W[r*4]*nor[o*3]+W[r*4+1]*nor[o*3+1]+W[r*4+2]*nor[o*3+2])); nn.set(w.map(x=>Math.max(-127,Math.min(127,Math.round(x*127)))),i*3); if(T)nu.set(uv.subarray(o*2,o*2+2),i*2);}
    const A=(type,arr,norm)=>base.createAccessor().setType(type).setArray(arr).setNormalized(!!norm).setBuffer(buf);
    for(const s of p.listSemantics()) if(!['POSITION','NORMAL','TEXCOORD_0'].includes(s)) p.setAttribute(s,null);
    p.setAttribute('POSITION',A('VEC3',np)).setAttribute('NORMAL',A('VEC3',nn,true)); if(p.getAttribute('TEXCOORD_0')) p.setAttribute('TEXCOORD_0',nu?A('VEC2',nu):null);
    p.setIndices(A('SCALAR',k<65535?new Uint16Array(ni):ni)); now+=ni.length/3; const e=per[mat]??=[0,0,0]; e[0]+=t1;e[1]+=t0;e[2]+=ni.length/3;
  }}
console.log('triangles before',was,'now',now,'| not matched',miss); for(const [k,e] of Object.entries(per).sort((a,b)=>b[1][2]-a[1][2]).slice(0,10)) console.log('  ',k,'full',e[0],'old',e[1],'new',e[2]);
for(const a of base.getRoot().listAccessors()) if(a.listParents().filter(x=>x.propertyType!=='Root').length===0) a.dispose();
await io.write(out,base); console.log(fs.statSync(out).size);

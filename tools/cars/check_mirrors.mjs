// Every car's mirror glasses (native/src/game/cabin.cpp: three boxes and a material each) must still have that material in
// the car's file: a cabin material laid over one of them makes the mirror blind.
//   node tools/cars/check_mirrors.mjs <models dir> <the cars' fits.json, as for cabin_materials.mjs>
import { NodeIO } from '@gltf-transform/core'; import { ALL_EXTENSIONS } from '@gltf-transform/extensions'; import { MeshoptDecoder } from 'meshoptimizer'; import fs from 'fs';
await MeshoptDecoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder });
const root = new URL('../../', import.meta.url).pathname, dir = process.argv[2] || root + 'public/models', src = fs.readFileSync(root + 'native/src/game/cabin.cpp', 'utf8');
const V = String.raw`vec3\(([-\d.f, ]+)\)`, vec = (t) => t.split(',').map((q) => parseFloat(q));
const fits = JSON.parse(fs.readFileSync(process.argv[3])), at = (m, p) => [0, 1, 2].map((r) => m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r]);
let bad = 0;
for (const line of src.split('\n')) {
  const name = /^\s*\{"(car_\w+)"/.exec(line)?.[1], g = new RegExp(String.raw`glasses\((\d+), ${V}, ${V}, (\d+), ${V}, ${V}\)`).exec(line); if (!name || !g || !fits[name]) continue;
  const lo = vec(g[2]), hi = vec(g[3]), B = [['left', +g[1], lo, hi], ['right', +g[1], [-hi[0], lo[1], lo[2]], [-lo[0], hi[1], hi[2]]], ['inside', +g[4], vec(g[5]), vec(g[6])]].map((b) => ({ b, n: {} }));
  const doc = await io.read(`${dir}/${name}.glb`), mats = doc.getRoot().listMaterials();
  for (const node of doc.getRoot().listNodes()) {
    const mesh = node.getMesh(); if (!mesh) continue; const W = node.getWorldMatrix();
    for (const p of mesh.listPrimitives()) {
      const A = p.getAttribute('POSITION'), I = p.getIndices(), k = mats.indexOf(p.getMaterial()), e = [0, 0, 0], P = new Array(A.getCount());
      for (let i = 0; i < P.length; i++) { A.getElement(i, e); P[i] = at(fits[name].fit, at(W, e)); }
      const N = I ? I.getCount() : P.length, id = (t) => (I ? I.getScalar(t) : t);
      for (let t = 0; t < N; t += 3) {
        const a = P[id(t)], b = P[id(t + 1)], c = P[id(t + 2)];
        for (const o of B) if ([a, b, c].every((q) => q.every((v, i) => v > o.b[2][i] - 1e-3 && v < o.b[3][i] + 1e-3))) o.n[k] = (o.n[k] || 0) + Math.hypot((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]), (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) * 5000;
      }
    }
  }
  const t = B.map(({ b, n }) => { const own = n[b[1]] || 0, cab = Object.entries(n).filter(([k]) => mats[k]?.getName().startsWith('cab_')).reduce((s, [, v]) => s + v, 0), ok = own > 80;   // (the housing may well be a cabin material)
    if (!ok) bad++; return `${b[0]} ${own.toFixed(0)} cm2${cab > 0.5 ? ` (+${cab.toFixed(0)} of cabin materials)` : ''}${ok ? '' : ' BLIND'}`; });
  console.log(name.padEnd(26), t.join(', '));
}
console.log(bad ? `${bad} mirrors blind` : 'all mirrors in order'); process.exit(bad ? 1 : 0);

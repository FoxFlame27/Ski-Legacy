// Pieces of a car's model whose triangles run the wrong way round (against their own normals) are drawn inside out: gone from
// outside, or lit from the wrong side. Every connected piece that is turned like that as a whole is turned back.
// usage: node wind_faces.mjs <in.glb> <out.glb>      (triangles and corners keep their order: labels.py's numbers stay good)
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
const [src, dst] = process.argv.slice(2);
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const doc = await io.read(src), root = doc.getRoot();
let pieces = 0, turned = 0;
for (const mesh of root.listMeshes()) for (const prim of mesh.listPrimitives()) {
  const P = prim.getAttribute('POSITION'), N = prim.getAttribute('NORMAL'), I = prim.getIndices();
  if (!P || !N || !I) continue;
  const idx = I.getArray().slice(), nt = idx.length / 3, n = P.getCount(), up = Uint32Array.from({ length: n }, (_, i) => i), e = [];
  const find = (i) => { while (up[i] !== i) i = up[i] = up[up[i]]; return i; };
  const at = new Map();
  for (let i = 0; i < n; i++) { P.getElement(i, e); const k = `${e[0].toFixed(5)},${e[1].toFixed(5)},${e[2].toFixed(5)}`; if (at.has(k)) up[find(i)] = find(at.get(k)); else at.set(k, i); }
  for (let t = 0; t < nt; t++) { const a = find(idx[t * 3]); up[find(idx[t * 3 + 1])] = a; up[find(idx[t * 3 + 2])] = find(a); }
  const sum = new Map(), a = [], b = [], c = [], na = [], nb = [], nc = [];
  for (let t = 0; t < nt; t++) {
    const [i, j, k] = [idx[t * 3], idx[t * 3 + 1], idx[t * 3 + 2]];
    P.getElement(i, a); P.getElement(j, b); P.getElement(k, c); N.getElement(i, na); N.getElement(j, nb); N.getElement(k, nc);
    const u = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], v = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
    const g = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]], d = g[0] * (na[0] + nb[0] + nc[0]) + g[1] * (na[1] + nb[1] + nc[1]) + g[2] * (na[2] + nb[2] + nc[2]);
    const r = find(i), s = sum.get(r) || [0, 0], ar = Math.hypot(...g); s[0] += ar; if (d < 0) s[1] += ar; sum.set(r, s);
  }
  const wrong = new Set([...sum].filter(([, s]) => s[1] > 0.9 * s[0]).map(([r]) => r));
  if (!wrong.size) continue;
  for (let t = 0; t < nt; t++) if (wrong.has(find(idx[t * 3]))) { const k = idx[t * 3 + 1]; idx[t * 3 + 1] = idx[t * 3 + 2]; idx[t * 3 + 2] = k; turned++; }
  pieces += wrong.size;
  prim.setIndices(doc.createAccessor().setType('SCALAR').setArray(idx).setBuffer(I.getBuffer()));
}
await io.write(dst, doc);
console.log(`${dst.split('/').pop()}: ${pieces} pieces, ${turned} triangles turned the right way round`);

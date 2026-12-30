// lit_letters.mjs: the front faces of the ski shop's metal letters (LEGACY 1450 SKI SHOP) as a part of their own, "own_sign",
// 4 mm before the metal: lit acrylic in a dark rim (dark metal letters alone could hardly be read on the larch battens).
//   node tools/buildings/skishop/lit_letters.mjs [public/models/village/skishop_out.glb]
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const F = process.argv[2] || new URL('../../../public/models/village/skishop_out.glb', import.meta.url).pathname, d = await io.read(F), R = d.getRoot();
if (R.listMaterials().some((m) => m.getName() === 'own_sign')) { console.log('they are lit already'); process.exit(0); }
const P = [], at = new Map(), I = [];
for (const node of R.listNodes()) {
  if (!node.getMesh()) continue;
  const M = node.getWorldMatrix();
  for (const p of node.getMesh().listPrimitives()) {
    if (p.getMaterial()?.getName() !== 'baked') continue;
    const a = p.getAttribute('POSITION'), ix = p.getIndices().getArray(), e = [0, 0, 0];
    const v = (i) => { a.getElement(i, e); return [0, 1, 2].map((k) => M[k] * e[0] + M[4 + k] * e[1] + M[8 + k] * e[2] + M[12 + k]); };
    for (let t = 0; t < ix.length; t += 3) {
      const T = [v(ix[t]), v(ix[t + 1]), v(ix[t + 2])];
      if (T.some((q) => Math.abs(q[2] - 4.83) > 0.006 || Math.abs(q[0]) > 4 || q[1] < 4.4 || q[1] > 5.62)) continue;
      const u = [0, 1, 2].map((k) => T[1][k] - T[0][k]), w = [0, 1, 2].map((k) => T[2][k] - T[0][k]), nz = u[0] * w[1] - u[1] * w[0], len = Math.hypot(u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], nz);
      if (nz < 0.97 * len) continue;
      for (const q of T) { const key = q.map((c) => Math.round(c * 2000)).join(); if (!at.has(key)) { at.set(key, P.length / 3); P.push(q[0], q[1], 4.834); } I.push(at.get(key)); }
    }
  }
}
const n = P.length / 3, buf = R.listBuffers()[0], acc = (type, a) => d.createAccessor().setType(type).setArray(a).setBuffer(buf);
const N = new Float32Array(n * 3); for (let i = 0; i < n; i++) N[i * 3 + 2] = 1;
const mat = d.createMaterial('own_sign').setBaseColorFactor([0.9, 0.85, 0.75, 1]).setRoughnessFactor(0.5).setMetallicFactor(0);
R.getDefaultScene().addChild(d.createNode('sign letters').setMesh(d.createMesh('sign letters').addPrimitive(d.createPrimitive().setMaterial(mat)
  .setAttribute('POSITION', acc('VEC3', new Float32Array(P))).setAttribute('NORMAL', acc('VEC3', N)).setAttribute('TEXCOORD_0', acc('VEC2', new Float32Array(n * 2))).setIndices(acc('SCALAR', new Uint16Array(I))))));
await io.write(F, d); console.log(n, 'points,', I.length / 3, 'triangles');

// split_door.mjs: the ski bus's front door as a model of its own (public/models/ski_bus_micruss.glb -> ski_bus_body.glb,
// ski_bus_door.glb), so that it can open (native/src/game/buses.cpp). The door's panels, pane, seals and handle are pieces
// of their own in the bus's meshes: every loose piece that lies wholly in the doorway goes to the door. Same materials in
// the same order in both.
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const DIR = new URL('../../public/models/', import.meta.url).pathname;
const LO = [-3.55, -2.04, 4.88], HI = [-3.08, 4.09, 7.27];   // (the doorway in the model's units: x, y up, z forward)
for (const door of [false, true]) {
  const d = await io.read(DIR + 'ski_bus_micruss.glb');
  let kept = 0, moved = 0;
  for (const n of d.getRoot().listNodes()) {
    const m = n.getMesh(); if (!m) continue;
    const M = n.getWorldMatrix(), v = [0, 0, 0];
    for (const p of m.listPrimitives()) {
      const a = p.getAttribute('POSITION'), I = p.getIndices(), idx = I.getArray(), N = a.getCount(), W = new Float32Array(N * 3), rep = new Int32Array(N), key = new Map();
      for (let i = 0; i < N; i++) {
        a.getElement(i, v);
        for (let c = 0; c < 3; c++) W[i * 3 + c] = M[c] * v[0] + M[4 + c] * v[1] + M[8 + c] * v[2] + M[12 + c];
        const k = `${Math.round(W[i * 3] * 500)},${Math.round(W[i * 3 + 1] * 500)},${Math.round(W[i * 3 + 2] * 500)}`;
        rep[i] = key.get(k) ?? (key.set(k, i), i);
      }
      const par = Int32Array.from({ length: N }, (_, i) => i), f = (q) => { while (par[q] !== q) { par[q] = par[par[q]]; q = par[q]; } return q; };
      for (let t = 0; t < idx.length; t += 3) { const r = f(rep[idx[t]]); par[f(rep[idx[t + 1]])] = r; par[f(rep[idx[t + 2]])] = r; }
      const inside = new Map();
      for (let i = 0; i < idx.length; i++) {
        const q = idx[i], r = f(rep[q]);
        const ok = [0, 1, 2].every((c) => W[q * 3 + c] >= LO[c] && W[q * 3 + c] <= HI[c]);
        inside.set(r, (inside.get(r) ?? true) && ok);
      }
      const out = [];
      // (the panel on the door's inside, below its window, is sewn to the steps: the triangles standing in the doorway itself)
      const stands = (t) => {
        const P = [0, 1, 2].map((c) => { const q = idx[t + c] * 3; return [W[q], W[q + 1], W[q + 2]]; });
        if (!P.every((q) => q[0] >= LO[0] && q[0] <= -3.11 && q[1] >= LO[1] && q[1] <= -0.19 && q[2] >= LO[2] && q[2] <= HI[2])) return false;
        const e = [0, 1, 2].map((c) => P[1][c] - P[0][c]), g = [0, 1, 2].map((c) => P[2][c] - P[0][c]);
        const nn = [e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0]], l = Math.hypot(...nn);
        return l > 0.2 && Math.abs(nn[0]) > 0.9 * l;
      };
      for (let t = 0; t < idx.length; t += 3) { const mine = inside.get(f(rep[idx[t]])) || stands(t); if (mine === door) out.push(idx[t], idx[t + 1], idx[t + 2]); }
      if (door) moved += out.length / 3; else kept += out.length / 3;
      if (!out.length) { p.dispose(); continue; }
      p.setIndices(d.createAccessor().setType('SCALAR').setArray(N < 65536 ? new Uint16Array(out) : new Uint32Array(out)).setBuffer(d.getRoot().listBuffers()[0]));
    }
    if (!m.listPrimitives().length) n.setMesh(null);
  }
  await io.write(DIR + (door ? 'ski_bus_door.glb' : 'ski_bus_body.glb'), d);
  console.log(door ? 'door' : 'body', door ? moved : kept, 'triangles', d.getRoot().listMaterials().map((q, i) => i + ':' + q.getName()).join(' '));
}

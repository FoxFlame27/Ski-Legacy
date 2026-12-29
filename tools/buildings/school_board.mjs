// school_board.mjs: the ski school's green "Legacy Village" board (public/models/village/skischool.glb) hung on the front
// of the gable's king post; it hung on the wall behind it, where the post stood across it. The house's own frame: metres,
// the front to +z; the board, its frame, battens and screws at z 4.44..4.73, the post's front at z 6.938.
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const F = new URL('../../public/models/village/skischool.glb', import.meta.url).pathname, DZ = 2.40;
const d = await io.read(F); let moved = 0, parts = 0;
for (const node of d.getRoot().listNodes()) {
  if (!node.getMesh()) continue;
  const M = node.getWorldMatrix();
  for (const p of node.getMesh().listPrimitives()) {
    const a = p.getAttribute('POSITION'), N = a.getCount(), I = p.getIndices().getArray(), P = [], e = [0, 0, 0];
    for (let i = 0; i < N; i++) { a.getElement(i, e); P.push([0, 1, 2].map((k) => M[k] * e[0] + M[4 + k] * e[1] + M[8 + k] * e[2] + M[12 + k])); }
    // what hangs together: points in one place are one point
    const at = new Map(), w = P.map((q, i) => { const k = q.map((v) => Math.round(v * 2e3)).join(); if (!at.has(k)) at.set(k, i); return at.get(k); });
    const f = Array.from({ length: N }, (_, i) => i), top = (i) => { while (f[i] !== i) i = f[i] = f[f[i]]; return i; };
    for (let t = 0; t < I.length; t += 3) { const r = top(w[I[t]]); f[top(w[I[t + 1]])] = r; f[top(w[I[t + 2]])] = r; }
    const C = new Map();
    for (let i = 0; i < N; i++) { const r = top(w[i]); if (!C.has(r)) C.set(r, []); C.get(r).push(i); }
    for (const c of C.values()) {
      const lo = [0, 1, 2].map((k) => Math.min(...c.slice(0, 4000).map((i) => P[i][k]))), hi = [0, 1, 2].map((k) => Math.max(...c.slice(0, 4000).map((i) => P[i][k])));
      if (lo[0] < -2.35 || hi[0] > 2.35 || lo[1] < 4.68 || hi[1] > 5.68 || lo[2] < 4.43 || hi[2] > 4.76 || hi[2] < 4.53) continue;
      for (const i of c) { a.getElement(i, e); e[2] += DZ / M[10]; a.setElement(i, e); moved++; }
      parts++;
    }
  }
}
console.log(parts, 'parts,', moved, 'points moved');
if (moved) await io.write(F, d);

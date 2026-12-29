// fit_inside.mjs [--dry]: whatever of the ski bus's inside (public/models/bus/*.glb) stands in or beyond its panes and its skin is
// moved back behind them (1.6 cm), so that nothing shows through from the street. The bus's own frame: metres, y up, front +z.
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const DIR = new URL('../../public/models/', import.meta.url).pathname, DRY = process.argv.includes('--dry'), GAP = 0.016;
const S = [0.3374, 0.3374, 0.3719], O = [0, 1.0783, 0.3712];   // (the body's fit: native/src/world/transport)
const T = [];
for (const f of ['ski_bus_body.glb', 'ski_bus_door.glb']) {
  const d = await io.read(DIR + f), v = [0, 0, 0];
  for (const n of d.getRoot().listNodes()) {
    if (!n.getMesh()) continue;
    const M = n.getWorldMatrix();
    for (const p of n.getMesh().listPrimitives()) {
      if (!['Body', 'Windows', 'BlackStuff', 'Interior'].includes(p.getMaterial()?.getName())) continue;
      const a = p.getAttribute('POSITION'), I = p.getIndices().getArray();
      const P = Array.from({ length: a.getCount() }, (_, i) => { a.getElement(i, v); return [0, 1, 2].map((c) => (M[c] * v[0] + M[4 + c] * v[1] + M[8 + c] * v[2] + M[12 + c]) * S[c] + O[c]); });
      for (let i = 0; i < I.length; i += 3) T.push([P[I[i]], P[I[i + 1]], P[I[i + 2]]]);
    }
  }
}
// where the outermost skin is, along axis A (0: x, 1: y, 2: z), at (u, w) on the other two; side: which way out. In the gaps
// (between the door and its frame) that of the skin beside it
function grid(A) {
  const [U, W] = A === 0 ? [1, 2] : A === 1 ? [0, 2] : [0, 1], C = 0.05, G = new Map();
  T.forEach((t, i) => {
    const lo = (c) => Math.min(t[0][c], t[1][c], t[2][c]), hi = (c) => Math.max(t[0][c], t[1][c], t[2][c]);
    for (let a = Math.floor(lo(U) / C); a <= Math.floor(hi(U) / C); a++) for (let b = Math.floor(lo(W) / C); b <= Math.floor(hi(W) / C); b++) { const k = a * 4096 + b; (G.get(k) ?? (G.set(k, []), G.get(k))).push(i); }
  });
  const at = (u, w, side) => {
    let best = -1;
    for (const i of G.get(Math.floor(u / C) * 4096 + Math.floor(w / C)) ?? []) {
      const [a, b, c] = T[i], d = (b[U] - a[U]) * (c[W] - a[W]) - (c[U] - a[U]) * (b[W] - a[W]);
      if (Math.abs(d) < 1e-9) continue;
      const s = ((u - a[U]) * (c[W] - a[W]) - (c[U] - a[U]) * (w - a[W])) / d, t = ((b[U] - a[U]) * (w - a[W]) - (u - a[U]) * (b[W] - a[W])) / d;
      if (s < -0.001 || t < -0.001 || s + t > 1.001) continue;
      best = Math.max(best, side * (a[A] + s * (b[A] - a[A]) + t * (c[A] - a[A])));
    }
    return best;
  };
  return (p, side, least) => {
    let q = at(p[U], p[W], side);
    if (q >= least) return q;
    q = Infinity;
    for (const o of [0.03, 0.06, 0.1]) {
      for (const [a, b] of [[o, 0], [-o, 0], [0, o], [0, -o]]) { const k = at(p[U] + a, p[W] + b, side); if (k >= least) q = Math.min(q, k); }
      if (q < Infinity) return q;
    }
    return Infinity;
  };
}
const skin = [grid(0), grid(1), grid(2)], FROM = [0.7, 2.45, 2.9], LEAST = [0.8, 2.5, 3.3];
for (const f of ['shell', 'seats', 'front', 'fittings']) {
  const d = await io.read(DIR + 'bus/' + f + '.glb'), v = [0, 0, 0]; let moved = 0, worst = 0; const where = new Map();
  for (const n of d.getRoot().listNodes()) {
    if (!n.getMesh()) continue;
    const M = n.getWorldMatrix(); if (Math.abs(M[0] - 1) > 1e-4 || Math.abs(M[12]) + Math.abs(M[13]) + Math.abs(M[14]) > 1e-4) throw Error(f + ': its node is not at rest');
    const done = new Set();
    for (const p of n.getMesh().listPrimitives()) {
      const a = p.getAttribute('POSITION'); if (done.has(a)) continue; done.add(a);
      for (let i = 0; i < a.getCount(); i++) {
        a.getElement(i, v);
        let hit = 0, ax = 0;
        for (let turn = 0; turn < 4; turn++) {   // (back in by the shortest way)
          let k = -1, by = Infinity, to = 0;
          for (const A of [0, 1, 2]) {
            const side = v[A] < 0 ? -1 : 1;
            if (side * v[A] < FROM[A]) continue;
            const q = skin[A](v, side, LEAST[A]) - GAP;
            if (side * v[A] > q + 1e-5 && side * v[A] - q < by) { k = A; by = side * v[A] - q; to = side * q; }
          }
          if (k < 0) break;
          v[k] = to; hit += by; ax = k;
        }
        if (!hit) continue;
        moved++; worst = Math.max(worst, hit); a.setElement(i, v);
        const k = `${v[0] < 0 ? 'R' : 'L'} y${v[1].toFixed(1)} z${v[2].toFixed(1)} ${'xyz'[ax]}`; where.set(k, Math.max(where.get(k) ?? 0, hit));
      }
    }
  }
  console.log(f, moved, 'points, the furthest', (worst * 100).toFixed(1), 'cm;', [...where].sort((a, b) => b[1] - a[1]).slice(0, 9).map(([k, q]) => k + ' ' + (q * 100).toFixed(1)).join(', '));
  if (!DRY) await io.write(DIR + 'bus/' + f + '.glb', d);
}

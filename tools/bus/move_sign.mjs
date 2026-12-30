// move_sign.mjs: the next stop's sign hung 1.60 m over the aisle's floor, right where one gets on: your head went through
// it. It hangs over the windscreen now, where nobody walks (public/models/bus/front.glb; its lit panes: game/bus_inside.cpp).
//   node tools/bus/move_sign.mjs
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
const FILE = new URL('../../public/models/bus/front.glb', import.meta.url).pathname;
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const d = await io.read(FILE);
const DY = -0.14, DZ = 1.40, v = [0, 0, 0], done = new Set();
let moved = 0;
for (const n of d.getRoot().listNodes()) {
  if (!n.getMesh()) continue;
  const M = n.getWorldMatrix();
  if (Math.abs(M[0] - 1) > 1e-6 || Math.abs(M[5] - 1) > 1e-6 || Math.abs(M[12]) + Math.abs(M[13]) + Math.abs(M[14]) > 1e-6) { console.log(n.getName(), 'has a place of its own', M.map((q) => +q.toFixed(4)).join(' ')); }
  for (const p of n.getMesh().listPrimitives()) {
    const a = p.getAttribute('POSITION');
    if (done.has(a)) continue;
    done.add(a);
    const at = (i) => { a.getElement(i, v); return [M[0] * v[0] + M[4] * v[1] + M[8] * v[2] + M[12], M[1] * v[0] + M[5] * v[1] + M[9] * v[2] + M[13], M[2] * v[0] + M[6] * v[1] + M[10] * v[2] + M[14]]; };
    const s = Math.hypot(M[4], M[5], M[6]), s2 = Math.hypot(M[8], M[9], M[10]);
    for (let i = 0; i < a.getCount(); i++) {
      const q = at(i);
      if (Math.abs(q[0]) < 0.345 && q[1] > 2.605 && q[1] < 2.845 && q[2] > 1.94 && q[2] < 2.062) { a.setElement(i, [v[0], v[1] + DY / s, v[2] + DZ / s2]); moved++; }
    }
  }
}
console.log(moved, 'points of the sign moved');
if (moved && !process.argv.includes('--dry')) await io.write(FILE, d);

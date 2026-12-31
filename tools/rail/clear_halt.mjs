// clear_halt.mjs: the waiting room of the halt (public/models/rail/station_halt.glb) had a painted board standing 35 cm
// outside each of its 13 panes: out they go, you look through the glass at the snow. The house's own frame, metres.
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const F = new URL('../../public/models/rail/station_halt.glb', import.meta.url).pathname, v = [0, 0, 0];
const board = (x, y, z) => y > 0.51 && y < 3.38 && ((Math.abs(z + 6.93) < 0.02 && x > -2.17 && x < 5.37) || (Math.abs(x - 5.72) < 0.02 && z > -6.58 && z < -0.49));
const d = await io.read(F); let n = 0;
for (const node of d.getRoot().listNodes()) {
  if (!node.getMesh()) continue;
  const M = node.getWorldMatrix();
  for (const p of node.getMesh().listPrimitives()) {
    const a = p.getAttribute('POSITION'), ix = p.getIndices(), src = ix.getArray(), out = [];
    const hit = new Uint8Array(a.getCount());
    for (let i = 0; i < hit.length; i++) { a.getElement(i, v); hit[i] = board(M[0] * v[0] + M[12], M[5] * v[1] + M[13], M[10] * v[2] + M[14]) ? 1 : 0; }
    for (let i = 0; i < src.length; i += 3) { if (hit[src[i]] && hit[src[i + 1]] && hit[src[i + 2]]) n++; else out.push(src[i], src[i + 1], src[i + 2]); }
    if (out.length < src.length) ix.setArray(new src.constructor(out));
  }
}
console.log(n, 'triangles of painted boards taken out');
if (n) await io.write(F, d);

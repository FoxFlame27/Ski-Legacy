// trim_halt.mjs: the stone base of the halt (public/models/rail/station_halt.glb) cut back to its two gable walls, so that
// it doesn't stick out through the snow banked up there. The house's own frame: metres, the gable walls at x = +-8.74 (the wood pile at the -x one).
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const F = new URL('../../public/models/rail/station_halt.glb', import.meta.url).pathname, EDGE = 8.80, v = [0, 0, 0];
const d = await io.read(F); let n = 0;
for (const node of d.getRoot().listNodes()) {
  if (!node.getMesh()) continue;
  const M = node.getWorldMatrix();
  for (const p of node.getMesh().listPrimitives()) {
    const a = p.getAttribute('POSITION');
    for (let i = 0; i < a.getCount(); i++) {
      a.getElement(i, v);
      const x = M[0] * v[0] + M[12], y = M[5] * v[1] + M[13], z = M[10] * v[2] + M[14];
      if (Math.abs(x) > EDGE + 1e-3 && y < 0.22 && z < -1.45) { v[0] = (Math.sign(x) * EDGE - M[12]) / M[0]; a.setElement(i, v); n++; }
    }
  }
}
console.log(n, 'points moved to x', EDGE);
if (n) await io.write(F, d);

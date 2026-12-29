// strip_inside.mjs [out.glb]: the ski bus's body without its old inside (public/models/ski_bus_body.glb, from split_door.mjs): the
// inside is a model of its own now (public/models/bus/*.glb). The materials stay in their places in the list (their
// numbers are used by native/src/game/vehicles.cpp), only what they were on goes.
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const FILE = new URL('../../public/models/ski_bus_body.glb', import.meta.url).pathname, OUT = process.argv[2] ?? FILE;
const INNER = new Set((process.env.INNER ?? 'Interior,InteriorRacks,Seats,SeatMetal,SeatPlastic').split(','));
const d = await io.read(FILE), used = new Map();
for (const n of d.getRoot().listNodes()) {
  const m = n.getMesh(); if (!m) continue;
  for (const p of m.listPrimitives()) {
    const q = p.getMaterial()?.getName() ?? '-', t = (p.getIndices()?.getCount() ?? 0) / 3;
    used.set(q, (used.get(q) ?? 0) + t);
    if (!INNER.has(q)) continue;
    for (const a of p.listAttributes()) if (a.listParents().length <= 2) a.dispose();
    p.getIndices()?.dispose(); p.dispose();
  }
  if (!m.listPrimitives().length) n.setMesh(null);
}
await io.write(OUT, d);
console.log([...used].map(([k, v]) => (INNER.has(k) ? '- ' : '+ ') + k + ' ' + v).join('\n'));

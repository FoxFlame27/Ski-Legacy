// board_letters.mjs: puts the letters of board_letters.py on a house's blank name board, in the paint of one spot of the
// house's own picture (u, v), so that they need no material of their own. The house's frame: metres, the front to +z.
//   node tools/buildings/board_letters.mjs <house.glb> <letters.json> <x> <y of the middle> <z of the board> <u> <v>
import fs from 'fs';
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const [F, L, ...q] = process.argv.slice(2), [x, y, z, u, v] = q.map(Number), T = JSON.parse(fs.readFileSync(L)), d = await io.read(F), R = d.getRoot();
if (R.listNodes().some((n) => n.getName() === 'letters')) { console.log('it has its letters already'); process.exit(0); }
const n = T.P.length / 3, buf = R.listBuffers()[0], P = new Float32Array(T.P), uv = new Float32Array(n * 2);
for (let i = 0; i < n; i++) { P[i * 3] += x; P[i * 3 + 1] += y; P[i * 3 + 2] += z; uv[i * 2] = u; uv[i * 2 + 1] = v; }
const acc = (type, a) => d.createAccessor().setType(type).setArray(a).setBuffer(buf);
const p = d.createPrimitive().setMaterial(R.listMaterials().find((m) => m.getName() === 'baked')).setAttribute('POSITION', acc('VEC3', P)).setAttribute('NORMAL', acc('VEC3', new Float32Array(T.N)))
  .setAttribute('TEXCOORD_0', acc('VEC2', uv)).setIndices(acc('SCALAR', n > 65535 ? new Uint32Array(T.I) : new Uint16Array(T.I)));
R.getDefaultScene().addChild(d.createNode('letters').setMesh(d.createMesh('letters').addPrimitive(p)));
await io.write(F, d); console.log('written', n, 'points');

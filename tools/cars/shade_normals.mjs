// The shade in a car's gaps, corner by corner, kept in the length of the normals (1: open, short: deep in a gap; the shader reads it:
// engine/shaders.h, own shade). usage: node shade_normals.mjs <in.glb> <out.glb> <shade.bin of tools/cars/shade.py>
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
import fs from 'node:fs';
const [src, dst, shadeFile] = process.argv.slice(2);
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const doc = await io.read(src), root = doc.getRoot(), raw = fs.readFileSync(shadeFile), S = new Float32Array(raw.buffer, raw.byteOffset, raw.length / 4);
let at = 0; const e = [];
for (const mesh of root.listMeshes()) for (const prim of mesh.listPrimitives()) {
  const N = prim.getAttribute('NORMAL'), n = prim.getAttribute('POSITION').getCount();
  if (N) {
    const a = new Int16Array(n * 3);
    for (let i = 0; i < n; i++) { N.getElement(i, e); const l = Math.hypot(...e) || 1, k = Math.max(0.08, Math.min(1, S[at + i])) / l * 32767; for (let c = 0; c < 3; c++) a[i * 3 + c] = Math.round(e[c] * k); }
    prim.setAttribute('NORMAL', doc.createAccessor().setType('VEC3').setArray(a).setNormalized(true).setBuffer(N.getBuffer()));
  }
  at += n;
}
if (at !== S.length) throw new Error(`the shade is for another model: ${S.length} corners, here ${at}`);
root.listAccessors().forEach((a) => { if (!a.listParents().some((p) => p !== root)) a.dispose(); });
await io.write(dst, doc);
console.log(`${dst.split('/').pop()}: ${at} corners shaded, ${(fs.statSync(dst).size / 1e6).toFixed(2)} MB (was ${(fs.statSync(src).size / 1e6).toFixed(2)})`);

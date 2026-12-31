// The body of a car in one real paint: the panels that came in a palette's flat colour (or with the cabin's leather on their
// outside) get the car's paint, so that every one takes the colour you pick. Which triangle belongs where: tools/cars/labels.py.
// usage: node paint_materials.mjs <in.glb> <out.glb> <labels.bin> <labels.json>
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS, KHRMaterialsClearcoat } from '@gltf-transform/extensions';
import { prune } from '@gltf-transform/functions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
import sharp from 'sharp';
import fs from 'node:fs';
const [src, dst, labFile, tabFile] = process.argv.slice(2);
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const doc = await io.read(src), root = doc.getRoot(), buffer = root.listBuffers()[0], mats = root.listMaterials();
const lab = new Uint8Array(fs.readFileSync(labFile)), table = JSON.parse(fs.readFileSync(tabFile));
const coat = doc.createExtension(KHRMaterialsClearcoat), made = [];
for (const t of table) {
  if (t.use !== undefined) { made.push(mats[t.use]); continue; }
  const m = (t.from !== undefined ? mats[t.from].clone() : doc.createMaterial()).setName(t.name).setDoubleSided(t.ds !== false);   // (new ones come last: the cabins name materials by number)
  if (t.c) m.setBaseColorFactor([...t.c, 1]);
  if (t.r !== undefined) m.setRoughnessFactor(t.r);
  if (t.m !== undefined) m.setMetallicFactor(t.m);
  if (t.e) m.setEmissiveFactor(t.e);
  if (t.tex) m.setBaseColorTexture(doc.createTexture(t.name).setMimeType('image/webp').setImage(new Uint8Array(await sharp(t.tex).webp({ quality: 92 }).toBuffer())));
  if (t.coat) m.setExtension('KHR_materials_clearcoat', coat.createClearcoat().setClearcoatFactor(t.coat).setClearcoatRoughnessFactor(0.04));
  made.push(m);
}
// a primitive made of some of another one's triangles: its corners copied raw, unused ones left out
function part(prim, idx, tris) {
  const sem = prim.listSemantics(), A = sem.map((s) => prim.getAttribute(s)), map = new Map(), from = [], ind = [];
  for (const t of tris) for (let k = 0; k < 3; k++) { const i = idx[t * 3 + k]; let j = map.get(i); if (j === undefined) { j = from.length; map.set(i, j); from.push(i); } ind.push(j); }
  const out = doc.createPrimitive().setMode(prim.getMode());
  sem.forEach((s, a) => {
    const q = A[a].getArray(), n = A[a].getElementSize(), arr = new q.constructor(from.length * n);
    from.forEach((i, j) => { for (let e = 0; e < n; e++) arr[j * n + e] = q[i * n + e]; });
    out.setAttribute(s, doc.createAccessor().setType(A[a].getType()).setArray(arr).setNormalized(A[a].getNormalized()).setBuffer(buffer));
  });
  return out.setIndices(doc.createAccessor().setType('SCALAR').setArray(from.length > 65535 ? new Uint32Array(ind) : new Uint16Array(ind)).setBuffer(buffer));
}
let at = 0, moved = 0;
for (const mesh of root.listMeshes()) for (const prim of mesh.listPrimitives()) {
  const P = prim.getAttribute('POSITION'), idx = prim.getIndices() ? prim.getIndices().getArray() : Uint32Array.from({ length: P.getCount() }, (_, i) => i), nt = idx.length / 3;
  const groups = new Map();
  for (let t = 0; t < nt; t++) { const l = lab[at + t]; if (!groups.has(l)) groups.set(l, []); groups.get(l).push(t); }
  at += nt;
  if (groups.size === 1) { const [l] = groups.keys(); if (l !== 255) { prim.setMaterial(made[l]); moved += nt; } continue; }
  for (const [l, tris] of groups) { mesh.addPrimitive(part(prim, idx, tris).setMaterial(l === 255 ? prim.getMaterial() : made[l])); if (l !== 255) moved += tris.length; }
  mesh.removePrimitive(prim); prim.dispose();
}
if (at !== lab.length) throw new Error(`the labels are for another model: ${lab.length} triangles, here ${at}`);
// (every material keeps its place in the list; one that nothing wears any more only gives its pictures back)
const worn = new Set(root.listMeshes().flatMap((m) => m.listPrimitives()).map((p) => p.getMaterial()));
for (const m of root.listMaterials()) if (!worn.has(m)) {
  m.setBaseColorTexture(null).setMetallicRoughnessTexture(null).setNormalTexture(null).setOcclusionTexture(null).setEmissiveTexture(null);
  for (const x of m.listExtensions()) m.setExtension(x.extensionName, null);
}
await doc.transform(prune({ propertyTypes: ['Accessor', 'Buffer', 'Mesh', 'Primitive', 'Texture'], keepAttributes: true, keepLeaves: true, keepSolidTextures: true }));
await io.write(dst, doc);
console.log(`${dst.split('/').pop()}: ${moved} triangles moved, ${(fs.statSync(dst).size / 1e6).toFixed(2)} MB (was ${(fs.statSync(src).size / 1e6).toFixed(2)})`);

// The inside of a car model, piece by piece in its real material. The models came with their materials crushed into a
// palette (one flat colour per piece): here every piece is told by its palette colour and place, checked against
// photographs of the real cabin, and gets its own named material with a texture laid along it (the wood's grain along
// the trim, the seats' perforation square to the cushion). No corner moves: positions and normals stay bit for bit.
// usage: node cabin_materials.mjs <car> <in.glb> <out.glb> <textures dir> <fits.json>
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { prune } from '@gltf-transform/functions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
import sharp from 'sharp';
import fs from 'node:fs';
const [car, src, dst, texDir, fitsFile] = process.argv.slice(2);
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const doc = await io.read(src), root = doc.getRoot(), buffer = root.listBuffers()[0];
const fit = JSON.parse(fs.readFileSync(fitsFile))[car].fit;
const lin = (c) => c.map((v) => (v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4));

// ---- the materials: colour (sRGB), roughness, metallic, texture (its size in metres), light of its own
const M = {
  leather_black: { c: [0.150, 0.149, 0.152], r: 0.52, m: 0 },
  leather_seat: { c: [0.142, 0.141, 0.144], r: 0.48, m: 0 },
  leather_perforated: { c: [1, 1, 1], r: 0.55, m: 0, tex: 'perforated', size: [0.056, 0.056] },
  leather_dash: { c: [0.135, 0.136, 0.140], r: 0.62, m: 0 },
  leather_wheel: { c: [0.118, 0.117, 0.119], r: 0.46, m: 0 },
  wood_walnut: { c: [1, 1, 1], r: 0.42, m: 0, tex: 'walnut', size: [0.60, 0.15] },
  silver_satin: { c: [0.80, 0.805, 0.81], r: 0.27, m: 1 },
  silver_bright: { c: [0.88, 0.885, 0.89], r: 0.18, m: 1 },
  alu_grille: { c: [1, 1, 1], r: 0.36, m: 1, tex: 'grille', size: [0.060, 0.060] },
  black_gloss: { c: [0.075, 0.075, 0.080], r: 0.16, m: 0 },
  black_satin: { c: [0.095, 0.095, 0.098], r: 0.55, m: 0 },
  black_soft: { c: [0.120, 0.120, 0.124], r: 0.78, m: 0 },
  alu_pedal: { c: [0.72, 0.72, 0.73], r: 0.34, m: 1 },
  fabric_roof: { c: [0.200, 0.200, 0.206], r: 0.95, m: 0 },
  fabric_belt: { c: [0.105, 0.105, 0.108], r: 0.85, m: 0 },
  carpet_black: { c: [0.110, 0.110, 0.113], r: 1, m: 0 },
  light_strip: { c: [0.62, 0.56, 0.52], r: 0.40, m: 0, e: [0.085, 0.048, 0.030] },
};
// ---- which piece is what: (palette key "material.colour", its middle in the car: x to the left, y up, z ahead)
const CARS = {
  car_mercedes_gls: (k, x, y, z, nx) => {   // (nx: which way it faces, across)
    const ax = Math.abs(x), cabin = ax < 0.83 && y > 0.40 && z > -2.30 && z < 1.12;
    if (k === '3.0' && ax < 0.62 && y > 1.20 && y < 1.82 && z < 1.12) return 'black_satin';   // (the lamps' console, the sensors behind the mirror, the glass roof's frame)
    if (!cabin) return null;
    switch (k) {
      case '5.13': return 'leather_dash';
      case '4.13': return 'leather_dash';
      case '5.12': case '4.12': return 'leather_black';
      case '5.6': return z < 0.0 ? 'black_gloss' : z < 0.44 && ax < 0.045 && y > 0.945 ? 'leather_black' : 'wood_walnut';   // (behind: the rear screen's frame; the hand's rest over the touch pad)
      case '4.2': case '0.2': case '4.16': return 'wood_walnut';
      case '5.8': case '3.8': case '4.8': return 'black_gloss';
      case '5.0': case '4.0': return y > 1.2 ? 'black_satin' : 'black_satin';
      case '5.9': case '4.9': case '7.9': return 'silver_satin';
      case '3.9': return y > 1.45 ? 'black_satin' : 'silver_satin';
      case '5.11': case '4.11': return 'silver_bright';
      case '5.14': case '4.14': case '3.14': return 'light_strip';
      case '4.15': return y > 1.06 && y < 1.22 ? 'alu_grille' : y >= 1.22 ? 'black_satin' : 'black_soft';
      case '4.4': return y < 1.09 ? 'black_gloss' : null;
      case '4.5': return 'alu_pedal';
      case '7.12': return 'leather_seat';
      case '7.19': return 'leather_perforated';
      case '7.0': return 'black_satin';
      case '7.17': case '3.17': return 'fabric_belt';
      case '3.12': return y > 1.24 ? 'fabric_roof' : 'black_soft';
      case '3.15': return y > 1.5 ? 'black_satin' : 'black_satin';
      case '3.18': case '5.18': return 'carpet_black';
      case '3.4': return y > 1.0 ? 'black_soft' : null;                    // (the doors' seals)
      case '0.4': case '0.0': if (ax > 0.45 && y > 1.12 && nx * Math.sign(x) < -0.05) return 'black_satin'; break;   // (the window frames' inner faces; bright trim outside only)
      case '0.24': return y < 0.62 && z > -1.4 && ax < 0.80 ? 'carpet_black' : null;   // (the floor pan where the carpet leaves a gap)
      case '3.2': case '3.6': case '3.13': case '3.1': return 'black_satin';
    }
    // the steering wheel
    if (Math.hypot(x - 0.39, y - 1.156) < 0.215 && z > 0.48 && z < 0.72) {
      if (k === '0.12') return 'leather_wheel';
      if (k === '0.9') return 'silver_satin';
      if (k === '0.11') return 'black_gloss';
      if (k === '0.0') return 'black_satin';
    }
    return null;
  },
};
const rule = CARS[car];
// the direction a texture runs in: u, v (metres) from the place p and the way n the piece faces
const lay = {
  walnut: (p, n) => (Math.abs(n[0]) > 0.6 && Math.abs(p[0]) > 0.6 ? [p[2], p[1]] : p[1] < 1.0 ? [p[2], p[0]] : [p[0], p[1] - p[2] * 0.6]),
  perforated: (p, n) => { const a = n.map(Math.abs); return a[0] > a[1] && a[0] > a[2] ? [p[2], p[1]] : a[1] > a[2] ? [p[0], p[2]] : [p[0], p[1]]; },
  grille: (p, n) => { const a = n.map(Math.abs); return a[0] > a[1] && a[0] > a[2] ? [p[2], p[1]] : a[1] > a[2] ? [p[0], p[2]] : [p[0], p[1]]; },
};
const mul = (A, B) => { const o = new Array(16).fill(0); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) for (let k = 0; k < 4; k++) o[c * 4 + r] += A[k * 4 + r] * B[c * 4 + k]; return o; };
const at = (A, p, w = 1) => [0, 1, 2].map((r) => A[r] * p[0] + A[4 + r] * p[1] + A[8 + r] * p[2] + A[12 + r] * w);

const mats = root.listMaterials(), made = {}, count = {};
async function material(name) {
  if (made[name]) return made[name];
  const d = M[name], m = doc.createMaterial('cab_' + name).setBaseColorFactor([...lin(d.c), 1]).setRoughnessFactor(d.r).setMetallicFactor(d.m);
  if (d.tex) m.setBaseColorTexture(doc.createTexture(d.tex).setMimeType('image/webp').setImage(new Uint8Array(await sharp(`${texDir}/${d.tex}.png`).webp({ quality: 90 }).toBuffer())));
  if (d.e) m.setEmissiveFactor(d.e);
  return (made[name] = m);
}
// a primitive made of some of another one's triangles: its corners copied raw, unused ones left out
function part(prim, idx, tris, uvOf) {
  const sem = prim.listSemantics().filter((s) => s !== 'TEXCOORD_0' || !uvOf);
  const A = sem.map((s) => prim.getAttribute(s)), map = new Map(), from = [], uv = [], ind = [];
  for (const t of tris) for (let k = 0; k < 3; k++) {
    const i = idx[t * 3 + k], q = uvOf ? uvOf(t, i) : null, key = q ? `${i}:${q[2]}` : i;
    let j = map.get(key);
    if (j === undefined) { j = from.length; map.set(key, j); from.push(i); if (q) uv.push(q[0], q[1]); }
    ind.push(j);
  }
  const out = doc.createPrimitive().setMode(prim.getMode());
  sem.forEach((s, a) => {
    const src = A[a].getArray(), n = A[a].getElementSize(), arr = new src.constructor(from.length * n);
    from.forEach((i, j) => { for (let e = 0; e < n; e++) arr[j * n + e] = src[i * n + e]; });
    out.setAttribute(s, doc.createAccessor().setType(A[a].getType()).setArray(arr).setNormalized(A[a].getNormalized()).setBuffer(buffer));
  });
  if (uvOf) out.setAttribute('TEXCOORD_0', doc.createAccessor().setType('VEC2').setArray(new Float32Array(uv)).setBuffer(buffer));
  out.setIndices(doc.createAccessor().setType('SCALAR').setArray(from.length > 65535 ? new Uint32Array(ind) : new Uint16Array(ind)).setBuffer(buffer));
  return out;
}

let before = 0, after = 0;
for (const node of root.listNodes()) {
  const mesh = node.getMesh();
  if (!mesh) continue;
  const G = mul(fit, node.getWorldMatrix());
  for (const prim of mesh.listPrimitives()) {
    const mi = mats.indexOf(prim.getMaterial()), P = prim.getAttribute('POSITION'), U = prim.getAttribute('TEXCOORD_0'), N = prim.getAttribute('NORMAL');
    const idx = prim.getIndices() ? prim.getIndices().getArray() : Uint32Array.from({ length: P.getCount() }, (_, i) => i), nt = idx.length / 3;
    before += nt;
    if (!U || mi < 0) { after += nt; continue; }
    const pos = [], e = [];
    for (let i = 0; i < P.getCount(); i++) pos.push(at(G, P.getElement(i, e)));
    const groups = new Map(), rest = [];
    for (let t = 0; t < nt; t++) {
      const a = idx[t * 3], b = idx[t * 3 + 1], c = idx[t * 3 + 2];
      const cell = Math.min(63, Math.floor((Math.min(255, Math.floor(U.getElement(a, e)[0] * 256))) / 4));
      const p = pos[a], q = pos[b], w = pos[c], cx = (q[1] - p[1]) * (w[2] - p[2]) - (q[2] - p[2]) * (w[1] - p[1]), cy = (q[2] - p[2]) * (w[0] - p[0]) - (q[0] - p[0]) * (w[2] - p[2]), cz = (q[0] - p[0]) * (w[1] - p[1]) - (q[1] - p[1]) * (w[0] - p[0]);
      const m = rule(`${mi}.${cell}`, ...[0, 1, 2].map((k) => (p[k] + q[k] + w[k]) / 3), cx / (Math.hypot(cx, cy, cz) || 1));
      if (m) { if (!groups.has(m)) groups.set(m, []); groups.get(m).push(t); } else rest.push(t);
    }
    if (!groups.size) { after += nt; continue; }
    for (const [name, tris] of groups) {
      const d = M[name];
      let uvOf = null;
      if (d.tex) uvOf = (t, i) => {
        const [a, b, c] = [0, 1, 2].map((k) => pos[idx[t * 3 + k]]), u = b.map((v, k) => v - a[k]), w = c.map((v, k) => v - a[k]);
        let n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]; const l = Math.hypot(...n) || 1; n = n.map((v) => v / l);
        const q = lay[d.tex](pos[i], n), s = [q[0] / d.size[0], q[1] / d.size[1]];
        return [s[0], s[1], `${s[0].toFixed(4)},${s[1].toFixed(4)}`];
      };
      const p = part(prim, idx, tris, uvOf).setMaterial(await material(name));
      mesh.addPrimitive(p); after += tris.length; count[name] = (count[name] || 0) + tris.length;
    }
    if (rest.length) { mesh.addPrimitive(part(prim, idx, rest, null).setMaterial(prim.getMaterial())); after += rest.length; }
    mesh.removePrimitive(prim); prim.dispose();
  }
}
await doc.transform(prune({ keepAttributes: true, keepLeaves: true, keepSolidTextures: true }));
await io.write(dst, doc);
console.log(`triangles ${before} -> ${after}`, count, `${(fs.statSync(dst).size / 1e6).toFixed(2)} MB (was ${(fs.statSync(src).size / 1e6).toFixed(2)})`);

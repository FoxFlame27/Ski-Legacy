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
  leather_black: { c: [0.262, 0.262, 0.266], r: 0.56, m: 0 },
  leather_seat: { c: [0.240, 0.240, 0.244], r: 0.50, m: 0 },
  tartan: { c: [1, 1, 1], r: 0.92, m: 0, tex: 'tartan', size: [0.12, 0.12] },
  thread_red: { c: [0.420, 0.105, 0.095], r: 0.80, m: 0 },
  piping: { c: [0.640, 0.632, 0.615], r: 0.60, m: 0 },
  leather_perforated: { c: [1, 1, 1], r: 0.55, m: 0, tex: 'perforated', size: [0.056, 0.056] },
  leather_dash: { c: [0.250, 0.252, 0.257], r: 0.64, m: 0 },
  leather_wheel: { c: [0.205, 0.205, 0.208], r: 0.50, m: 0 },
  wood_walnut: { c: [1, 1, 1], r: 0.56, m: 0, tex: 'walnut', size: [0.60, 0.15] },
  silver_satin: { c: [0.80, 0.805, 0.81], r: 0.27, m: 1 },
  silver_bright: { c: [0.88, 0.885, 0.89], r: 0.18, m: 1 },
  speaker_plate: { c: [1, 1, 1], r: 0.50, m: 0, tex: 'grille', size: [0.060, 0.060] },
  black_gloss: { c: [0.075, 0.075, 0.080], r: 0.16, m: 0 },
  black_satin: { c: [0.135, 0.135, 0.139], r: 0.55, m: 0 },
  black_soft: { c: [0.165, 0.165, 0.170], r: 0.78, m: 0 },
  wood_ash: { c: [1, 1, 1], r: 0.70, m: 0, tex: 'ash', size: [0.60, 0.15] },
  fabric_light: { c: [0.640, 0.640, 0.635], r: 0.95, m: 0 },
  honeycomb: { c: [1, 1, 1], r: 0.52, m: 0, tex: 'honeycomb', size: [0.12, 0.12] },
  alcantara: { c: [1, 1, 1], r: 0.96, m: 0, tex: 'alcantara', size: [0.16, 0.16] },
  alcantara_grey: { c: [1, 1, 1], r: 0.96, m: 0, tex: 'alcantara_grey', size: [0.16, 0.16] },
  carbon: { c: [1, 1, 1], r: 0.22, m: 0, tex: 'carbon', size: [0.05, 0.05] },
  alu_dark: { c: [0.40, 0.405, 0.415], r: 0.36, m: 1 },
  alu_brushed: { c: [0.70, 0.705, 0.71], r: 0.40, m: 1 },
  alu_pedal: { c: [0.72, 0.72, 0.73], r: 0.34, m: 1 },
  fabric_roof: { c: [0.200, 0.200, 0.206], r: 0.95, m: 0 },
  fabric_belt: { c: [0.135, 0.135, 0.139], r: 0.85, m: 0 },
  leather_red: { c: [0.170, 0.018, 0.018], r: 0.52, m: 0 },
  carpet_black: { c: [0.160, 0.160, 0.164], r: 1, m: 0 },
  light_strip: { c: [0.62, 0.56, 0.52], r: 0.40, m: 0, e: [0.085, 0.048, 0.030] },
};
// ---- which piece is what: (palette key "material.colour", its middle in the car: x to the left, y up, z ahead)
const CARS = {
  car_vw_golf_gti_full: (k, x, y, z, nx, tone) => {   // (named materials: by their number)
    switch (k.split('.')[0]) {
      case '1': if (z > 0.33 && z < 0.56 && (y > 1.18 || (Math.abs(x) > 0.84 && y > 0.92))) return null;   // (the mirrors' glasses keep their own)
        return tone > 0.60 && Math.abs(x) < 0.90 && y > 0.25 && y < 1.32 && z > -0.9 && z < 1.05 ? 'silver_satin' : null;   // (the trims in the shared picture: were flat white)
      case '0': return y > 0.80 && z > -1.5 && z < 1.25 && Math.abs(x) < 0.94 && nx * Math.sign(x) < -0.15 ? 'black_soft' : null;   // (the door frames' inner side: no paint in the cabin)
      case '24': return 'tartan';                     // (the seats' middles)
      case '21': return y > 0.84 && z > -0.5 ? 'alcantara_grey' : 'leather_seat';   // (the front seats' headrests and shoulders: grey suede; the back seats: leather)
      case '19': return 'carpet_black';
      case '23': return y < 0.62 && z > -0.30 ? 'alcantara' : 'alcantara_grey';   // (the cushions' sides; the shoulders' grey cloth)
      case '12': return y > 0.86 && z < -0.32 ? 'leather_red' : null;             // (the panel on the backrests' outer edge; the piping stays bright)
    }
    return null;
  },
  car_audi_rs6_full: (k, x, y, z, nx, tone) => {   // (Valcona leather with sewn honeycombs, an Alcantara wheel, dark aluminium, gloss black console)
    const ax = Math.abs(x), cabin = ax < 0.86 && y > 0.25 && z > -2.2 && z < 1.05, wheel = Math.hypot(x - 0.3805, y - 0.9151, z - 0.4681) < 0.25;
    if (!cabin) return null;
    switch (k.split('.')[0]) {
      case '18': return 'honeycomb';                  // (the seats' middles)
      case '19': return wheel ? 'alcantara_grey' : 'black_satin';
      case '13': return ax < 0.30 && y < 0.86 ? 'black_gloss' : wheel ? 'silver_satin' : 'alu_dark';   // (console; the wheel's spokes; dash and doors)
      case '14': return 'silver_satin';               // (the sills)
      case '21': return y > 1.12 ? 'alcantara' : 'leather_dash';   // (pillars and belt guides; doors and dash)
      case '3': return wheel ? 'leather_wheel' : y < 0.42 ? 'carpet_black' : 'black_satin';
      case '20': return tone > 0.5 ? 'thread_red' : null;   // (the seams: were white dashes that broke up)
    }
    return null;
  },
  car_tesla_m3_full: (k, x, y, z, nx) => {   // (a bare black cabin, a strip of open-pored ash across the dash, a light headlining)
    const wheel = Math.hypot(x - 0.47, y - 0.81, z - 0.61) < 0.25, ax = Math.abs(x);
    if (ax > 0.92 || y < 0.15 || z > 1.35 || z < -2.2) return null;
    switch (k.split('.')[0]) {
      case '18': return 'wood_ash';
      case '15': return 'fabric_light';               // (headlining and pillars)
      case '14': return wheel ? 'leather_wheel' : ax < 0.13 && y < 0.72 && z > -0.35 ? 'black_gloss' : 'leather_black';
      case '16': return 'black_satin';
      case '17': return y < 0.42 ? 'carpet_black' : 'alcantara';
    }
    return null;
  },
  car_mercedes_sls: (k, x, y, z, nx) => {   // (named materials; black leather, a console of brushed aluminium)
    switch (k.split('.')[0]) {
      case '38': return 'alu_brushed';                // (the console from the radio down to the arm rest: was yellowish white)
      case '18': return 'silver_satin';               // (the vents' rings, the wheel's lower spoke, the knobs)
      case '21': return 'silver_bright';
      case '20': return 'leather_wheel';
      case '22': return 'leather_black';
      case '23': return 'black_satin';
      case '29': return 'fabric_roof';
      case '35': return 'carpet_black';
      case '34': return 'fabric_belt';
      case '36': return 'black_satin';                // (round the reading lamps)
      case '32': return 'black_satin';
      case '39': return 'black_soft';                 // (the doors' seals)
      case '26': return nx * Math.sign(x) < -0.05 && Math.abs(x) < 0.95 ? 'black_satin' : null;   // (the sills' and frames' inner faces)
    }
    return null;
  },
  car_toyota_gr_yaris: (k, x, y, z, nx, tone) => {   // (satin silver round the vents, on the wheel, the doors' pulls and round the gear lever)
    if (k.split('.')[0] !== '14' || tone < 0.5) return null;
    return z < 0.12 && y > 0.45 && Math.abs(x) > 0.12 && Math.abs(x) < 0.64 ? 'leather_seat' : 'silver_satin';
  },
  car_audi_etron_gt: (k, x, y, z, nx, tone) => {   // (black leather with sewn honeycombs, an Alcantara roof, a strip of carbon across the dash)
    const ax = Math.abs(x), wheel = Math.hypot(x - 0.365, y - 0.87, z - 0.40) < 0.25;
    if (ax > 0.96 || y < 0.15 || z > 1.30 || z < -1.9) return null;
    switch (k.split('.')[0]) {
      case '6': return 'honeycomb';                   // (the seats' middles)
      case '9': return z < 0.10 && ax < 0.66 ? 'leather_seat' : 'leather_black';   // (bolsters and headrests; arm rests, the tunnel's edge)
      case '1': return wheel ? 'leather_wheel' : y < 0.50 && z > -0.20 ? 'carpet_black' : 'leather_seat';   // (the rim; the footwells; the seats' shoulders)
      case '3': return 'leather_wheel';               // (the airbag under the rings)
      case '4': if (!wheel && y > 0.66 && z > 0.22 && ax < 0.66 && tone > 0.39 && tone < 0.56) return 'carbon';
        return !wheel && y > 0.70 && y < 0.97 && ((x < -0.30 && z > 0.35) || ax > 0.64) ? 'carbon' : null;   // (the strip across the dash and along the doors; keys, screens and lettering keep their picture)
      case '7': if (wheel) return 'black_satin';
        if (y > 0.985) return 'alcantara';            // (roof and pillars)
        if (ax > 0.62) return y > 0.80 ? 'leather_dash' : y > 0.52 ? 'alcantara' : 'black_soft';   // (the doors: ledge, middle, pocket)
        return y > 0.72 ? 'leather_dash' : y < 0.34 ? 'carpet_black' : 'leather_black';
    }
    return null;
  },
  car_lamborghini_huracan: (k, x, y, z, nx) => {   // (Alcantara, visible carbon on vents, console and seat shells)
    const ax = Math.abs(x);
    if (ax > 0.93 || y < 0.15 || z > 1.10 || z < -0.75) return null;
    switch (k.split('.')[0]) {
      case '26': return y > 0.90 && nx * Math.sign(x) < 0.05 ? 'alcantara' : ax < 0.86 && nx * Math.sign(x) < -0.05 ? 'leather_dash' : null;   // (roof and pillars; the doors' inner side)
      case '23': case '14': return 'carbon';          // (the vents' hoods, the console's rails; the seats' shells)
      case '30': return nx * Math.sign(x) < 0.05 ? 'black_satin' : null;   // (the windows' inner frames)
      case '9': return z > 0.50 && z < 0.64 && ((ax > 0.028 && ax < 0.147 && y > 0.710 && y < 0.770) || (ax > 0.57 && ax < 0.68 && y > 0.735 && y < 0.762)) ? 'carpet_black' : null;   // (the vents' slats: matt black, they caught the window in splinters)
    }
    return null;
  },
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
      case '4.15': return y > 1.21 ? 'black_satin' : y > 1.06 ? (z > 0.6175 ? 'speaker_plate' : 'silver_satin') : y > 0.90 ? 'silver_satin' : 'black_soft';   // (tweeter; speaker and seat keys on the wood; window keys; the door's low speaker)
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
// a picture stored upside down (KHR_texture_transform, which the game does not read): the corners' places in it are turned instead
{
  const turned = new Map();
  for (const m of root.listMaterials()) {
    const infos = [m.getBaseColorTextureInfo(), m.getMetallicRoughnessTextureInfo(), m.getNormalTextureInfo(), m.getOcclusionTextureInfo(), m.getEmissiveTextureInfo()].filter(Boolean), T = infos.map((i) => i.getExtension('KHR_texture_transform'));
    const t = T.find(Boolean); if (!t) continue;
    turned.set(m, { s: t.getScale(), o: t.getOffset() }); infos.forEach((i) => i.setExtension('KHR_texture_transform', null));
  }
  let n = 0;
  for (const mesh of root.listMeshes()) for (const p of mesh.listPrimitives()) {
    const t = turned.get(p.getMaterial()), U = p.getAttribute('TEXCOORD_0'); if (!t || !U) continue;
    const a = new Float32Array(U.getCount() * 2), e = [0, 0];
    for (let i = 0; i < U.getCount(); i++) { U.getElement(i, e); a[i * 2] = e[0] * t.s[0] + t.o[0]; a[i * 2 + 1] = e[1] * t.s[1] + t.o[1]; }
    p.setAttribute('TEXCOORD_0', doc.createAccessor().setType('VEC2').setArray(a).setBuffer(buffer)); n++;
  }
  if (n) console.log(`pictures turned the right way up on ${n} pieces`);
}
// the materials whose own picture says what a piece is: how light it is there (0..1; 0 if it has a hue of its own)
const LOOK = { car_vw_golf_gti_full: [1], car_toyota_gr_yaris: [14], car_audi_etron_gt: [4] };
const GREY = { car_audi_etron_gt: 4 };   // (this material's trims have a mauve cast in their picture: the real ones are plain satin grey)
const CHIPS = { car_toyota_gr_yaris: 0.952 };   // (the plain colours lie below there in its picture; above are letters, white on nothing)
const SEAMS = { car_audi_rs6_full: [20, 0.104] };   // (the material whose picture has the sewn seams along its top edge, down to there)
const looks = new Map();
if (SEAMS[car]) looks.set(SEAMS[car][0], (u, v) => (v - Math.floor(v) < SEAMS[car][1] ? 1 : 0));
if (car in GREY) {
  const t = root.listMaterials()[GREY[car]].getBaseColorTexture(), { data, info } = await sharp(Buffer.from(t.getImage())).removeAlpha().raw().toBuffer({ resolveWithObject: true });
  for (let i = 0; i < data.length; i += info.channels) {
    const hi = Math.max(data[i], data[i + 1], data[i + 2]), lo = Math.min(data[i], data[i + 1], data[i + 2]);
    if (hi - lo < 40 && data[i] > data[i + 1]) data[i] = data[i + 1] = data[i + 2] = Math.round((hi + lo) / 2);   // (lamps and coloured signs stay)
  }
  t.setImage(new Uint8Array(await sharp(data, { raw: { width: info.width, height: info.height, channels: info.channels } }).webp({ quality: 92 }).toBuffer())).setMimeType('image/webp');
}
for (const i of LOOK[car] || []) {
  const { data, info } = await sharp(Buffer.from(root.listMaterials()[i].getBaseColorTexture().getImage())).removeAlpha().raw().toBuffer({ resolveWithObject: true });
  looks.set(i, (u, v) => {
    const x = Math.min(info.width - 1, Math.floor((u - Math.floor(u)) * info.width)), y = Math.min(info.height - 1, Math.floor((v - Math.floor(v)) * info.height)), o = (y * info.width + x) * info.channels;
    if (CHIPS[car] && v - Math.floor(v) < CHIPS[car]) return 0;
    const c = [data[o], data[o + 1], data[o + 2]], hi = Math.max(...c), lo = Math.min(...c);
    return hi - lo > 40 ? 0 : (hi + lo) / 510;
  });
}
// the direction a texture runs in: u, v (metres) from the place p and the way n the piece faces
const lay = {
  tartan: (p, n) => { const a = n.map(Math.abs); return a[0] > 0.75 ? [p[2], p[1]] : a[1] > a[2] ? [p[0], p[2]] : [p[0], p[1]]; },
  walnut: (p, n) => (Math.abs(n[0]) > 0.6 && Math.abs(p[0]) > 0.6 ? [p[2], p[1]] : p[1] < 1.0 ? [p[2], p[0]] : [p[0], p[1] - p[2] * 0.6]),
  perforated: (p, n) => { const a = n.map(Math.abs); return a[0] > a[1] && a[0] > a[2] ? [p[2], p[1]] : a[1] > a[2] ? [p[0], p[2]] : [p[0], p[1]]; },
  grille: (p, n) => { const a = n.map(Math.abs); return a[0] > a[1] && a[0] > a[2] ? [p[2], p[1]] : a[1] > a[2] ? [p[0], p[2]] : [p[0], p[1]]; },
};
for (const k of ['honeycomb', 'alcantara', 'alcantara_grey', 'carbon']) lay[k] = lay.perforated;
lay.ash = (p) => [p[0], p[1]];
const mul = (A, B) => { const o = new Array(16).fill(0); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) for (let k = 0; k < 4; k++) o[c * 4 + r] += A[k * 4 + r] * B[c * 4 + k]; return o; };
const at = (A, p, w = 1) => [0, 1, 2].map((r) => A[r] * p[0] + A[4 + r] * p[1] + A[8 + r] * p[2] + A[12 + r] * w);

function invert(m) {   // (of an affine matrix, by columns)
  const [a, b, c, , d, e, f, , g, h, i, , x, y, z] = m, A = e * i - f * h, B = f * g - d * i, C = d * h - e * g, D = 1 / (a * A + b * B + c * C);
  const o = [A * D, (c * h - b * i) * D, (b * f - c * e) * D, 0, B * D, (a * i - c * g) * D, (c * d - a * f) * D, 0, C * D, (b * g - a * h) * D, (a * e - b * d) * D, 0, 0, 0, 0, 1];
  for (let r = 0; r < 3; r++) o[12 + r] = -(o[r] * x + o[4 + r] * y + o[8 + r] * z);
  return o;
}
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

// the light welt sewn into a seat's seams: a thin cord along every edge where the plain leather meets the perforated
const PIPING = { car_mercedes_gls: ['leather_seat', 'leather_perforated', 0.0022] };
function welt(idx, pos, nor, A, B, r) {
  const id = (i) => pos[i].map((v) => Math.round(v * 20000)).join(','), P = new Map(), edges = (tris) => {
    const m = new Map();
    for (const t of tris) for (let k = 0; k < 3; k++) {
      const i = idx[t * 3 + k], j = idx[t * 3 + (k + 1) % 3], a = id(i), b = id(j);
      if (a === b) continue;
      P.set(a, i); P.set(b, j); m.set(a < b ? a + '|' + b : b + '|' + a, 1);
    }
    return m;
  };
  const ea = edges(A), eb = edges(B), next = new Map();
  for (const e of ea.keys()) if (eb.has(e)) { const [a, b] = e.split('|'); for (const [p, q] of [[a, b], [b, a]]) { if (!next.has(p)) next.set(p, []); next.get(p).push(q); } }
  const used = new Set(), chains = [], walk = (a, b) => {
    const c = [a];
    for (;;) {
      const e = a < b ? a + '|' + b : b + '|' + a;
      if (used.has(e)) break;
      used.add(e); c.push(b);
      const n = next.get(b);
      if (n.length !== 2) break;
      [a, b] = [b, n[0] === a ? n[1] : n[0]];
    }
    return c;
  };
  for (const [p, n] of next) if (n.length !== 2) for (const q of n) chains.push(walk(p, q));
  for (const [p, n] of next) for (const q of n) chains.push(walk(p, q));
  const V = [], N = [], I = [], sub = (a, b) => a.map((v, k) => v - b[k]), len = (a) => Math.hypot(...a), unit = (a) => { const l = len(a) || 1; return a.map((v) => v / l); };
  const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], K = 7;
  let metres = 0;
  for (const c of chains) {
    if (c.length < 3) continue;
    let p = c.map((k) => pos[P.get(k)]), n = c.map((k) => nor[P.get(k)]);
    const L = p.slice(1).reduce((s, q, i) => s + len(sub(q, p[i])), 0), ring = c[0] === c[c.length - 1];
    if (L < 0.12) continue;
    metres += L;
    for (let it = 0; it < 2; it++) p = p.map((q, i) => (i === 0 || i === p.length - 1 ? q : q.map((v, k) => v * 0.5 + (p[i - 1][k] + p[i + 1][k]) * 0.25)));
    const base = V.length;
    p.forEach((q, i) => {
      const a = p[i ? i - 1 : ring ? p.length - 2 : 0], b = p[i < p.length - 1 ? i + 1 : ring ? 1 : i], t = unit(sub(b, a)), side = unit(cross(t, n[i])), up = cross(side, t);
      for (let k = 0; k < K; k++) { const w = k / K * 2 * Math.PI, d = side.map((v, m) => v * Math.cos(w) + up[m] * Math.sin(w)); V.push(q.map((v, m) => v + d[m] * r + up[m] * r * 0.45)); N.push(d); }
    });
    for (let i = 0; i + 1 < p.length; i++) for (let k = 0; k < K; k++) { const a = base + i * K + k, b = base + i * K + (k + 1) % K; I.push(a, b, a + K, b, b + K, a + K); }
  }
  return { V, N, I, metres };
}

let before = 0, after = 0, cord = 0;
for (const node of root.listNodes()) {
  const mesh = node.getMesh();
  if (!mesh) continue;
  const G = mul(fit, node.getWorldMatrix());
  for (const prim of mesh.listPrimitives()) {
    const mi = mats.indexOf(prim.getMaterial()), P = prim.getAttribute('POSITION'), U = prim.getAttribute('TEXCOORD_0'), N = prim.getAttribute('NORMAL');
    const idx = prim.getIndices() ? prim.getIndices().getArray() : Uint32Array.from({ length: P.getCount() }, (_, i) => i), nt = idx.length / 3;
    before += nt;
    if (mi < 0) { after += nt; continue; }
    const pos = [], e = [];
    for (let i = 0; i < P.getCount(); i++) pos.push(at(G, P.getElement(i, e)));
    const groups = new Map(), rest = [];
    for (let t = 0; t < nt; t++) {
      const a = idx[t * 3], b = idx[t * 3 + 1], c = idx[t * 3 + 2];
      const cell = U ? Math.min(63, Math.max(0, Math.floor((Math.min(255, Math.floor(U.getElement(a, e)[0] * 256))) / 4))) : 0;
      const p = pos[a], q = pos[b], w = pos[c], cx = (q[1] - p[1]) * (w[2] - p[2]) - (q[2] - p[2]) * (w[1] - p[1]), cy = (q[2] - p[2]) * (w[0] - p[0]) - (q[0] - p[0]) * (w[2] - p[2]), cz = (q[0] - p[0]) * (w[1] - p[1]) - (q[1] - p[1]) * (w[0] - p[0]);
      let tone = 0;
      if (looks.has(mi) && U) {   // (its darkest corner counts: a white letter on a black key is no trim)
        const L = looks.get(mi), ab = [a, b, c].map((i) => [...U.getElement(i, [])]), mid = [0, 1].map((k) => (ab[0][k] + ab[1][k] + ab[2][k]) / 3);
        tone = Math.min(L(...mid), ...ab.map((t) => L(t[0] * 0.8 + mid[0] * 0.2, t[1] * 0.8 + mid[1] * 0.2)));
      }
      const m = rule(`${mi}.${cell}`, ...[0, 1, 2].map((k) => (p[k] + q[k] + w[k]) / 3), cx / (Math.hypot(cx, cy, cz) || 1), tone);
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
    const pip = PIPING[car];
    if (pip && groups.has(pip[0]) && groups.has(pip[1])) {
      // (back from the car's axes into the piece's own)
      const inv = invert(G), Gt = [0, 1, 2].map((r) => [0, 1, 2].map((c) => G[r * 4 + c])), nor = [];
      const IT = [0, 1, 2].map((r) => [0, 1, 2].map((c) => inv[r * 4 + c]));   // (inverse transposed: normals into the car's axes)
      for (let i = 0; i < N.getCount(); i++) { const n = N.getElement(i, e), q = IT.map((v) => v[0] * n[0] + v[1] * n[1] + v[2] * n[2]), l = Math.hypot(...q) || 1; nor.push(q.map((v) => v / l)); }
      const w = welt(idx, pos, nor, groups.get(pip[0]), groups.get(pip[1]), pip[2]);
      if (w.I.length) {
        const v = new Float32Array(w.V.flatMap((q) => at(inv, q))), n = new Float32Array(w.N.flatMap((q) => { const o = Gt.map((g) => g[0] * q[0] + g[1] * q[1] + g[2] * q[2]), l = Math.hypot(...o) || 1; return o.map((x) => x / l); }));
        const acc = (type, a) => doc.createAccessor().setType(type).setArray(a).setBuffer(buffer);
        mesh.addPrimitive(doc.createPrimitive().setAttribute('POSITION', acc('VEC3', v)).setAttribute('NORMAL', acc('VEC3', n)).setAttribute('TEXCOORD_0', acc('VEC2', new Float32Array(w.V.length * 2)))
          .setIndices(acc('SCALAR', new Uint32Array(w.I))).setMaterial(await material('piping')));
        cord += w.I.length / 3; console.log(`piping: ${w.metres.toFixed(1)} m, ${w.I.length / 3} triangles`);
      }
    }
    if (rest.length) { mesh.addPrimitive(part(prim, idx, rest, null).setMaterial(prim.getMaterial())); after += rest.length; }
    mesh.removePrimitive(prim); prim.dispose();
  }
}
// (every material keeps its place in the list: the cabins name their mirrors, leather and trim by number, game/cabin; one that
// nothing wears any more only gives its pictures back)
const worn = new Set(doc.getRoot().listMeshes().flatMap((m) => m.listPrimitives()).map((p) => p.getMaterial()));
for (const m of doc.getRoot().listMaterials()) if (!worn.has(m)) {
  m.setBaseColorTexture(null).setMetallicRoughnessTexture(null).setNormalTexture(null).setOcclusionTexture(null).setEmissiveTexture(null);
  for (const x of m.listExtensions()) m.setExtension(x.extensionName, null);
}
await doc.transform(prune({ propertyTypes: ['Accessor', 'Buffer', 'Mesh', 'Primitive', 'Texture'], keepAttributes: true, keepLeaves: true, keepSolidTextures: true }));
await io.write(dst, doc);
console.log(`triangles ${before} -> ${after} + ${cord}`, count, `${(fs.statSync(dst).size / 1e6).toFixed(2)} MB (was ${(fs.statSync(src).size / 1e6).toFixed(2)})`);

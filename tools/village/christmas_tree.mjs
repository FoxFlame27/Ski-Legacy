// christmas_tree.mjs: the village's Christmas tree (public/models/christmas_tree.glb), from the game's own spruce
// (public/models/trees/spruce_a.glb): glossy red and gold baubles hanging from the ends of its boughs, a string of small
// warm lights wound round it, a five-pointed star that glows, in a planked box with snow on it. The box round it all stays
// the old model's (the village's layout scales the tree by it: 1.885 units are 8.5 m).
//   node tools/village/christmas_tree.mjs
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptDecoder, MeshoptEncoder } from 'meshoptimizer';
import { dequantize, meshopt } from '@gltf-transform/functions';
import sharp from 'sharp';
await MeshoptDecoder.ready; await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder, 'meshopt.encoder': MeshoptEncoder });
const DIR = new URL('../../public/models/', import.meta.url).pathname;
const Y0 = -0.9505, H = 1.885, M = H / 8.5;   // (foot, height, one metre in the model's units)
const BOX = 0.62, STAR = 0.62;                // (metres: the box under the tree, the star over it)
const d = await io.read(DIR + 'trees/spruce_a.glb');
await d.transform(dequantize());
const root = d.getRoot(), buf = root.listBuffers()[0], node = root.listNodes().find((n) => n.getMesh()), mesh = node.getMesh();
let seed = 7; const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };

// the tree itself: its foot in the box, its tip under the star
const tree = mesh.listPrimitives()[0], P = tree.getAttribute('POSITION'), N = P.getCount(), T = new Float32Array(N * 3), v = [0, 0, 0];
const k = (8.5 - BOX * 0.55 - STAR * 0.75) * M, foot = Y0 + BOX * 0.55 * M;
for (let i = 0; i < N; i++) { P.getElement(i, v); T[i * 3] = v[0] * k * 0.94; T[i * 3 + 1] = foot + Math.max(v[1], -0.01) * k; T[i * 3 + 2] = v[2] * k * 0.94; }
tree.setAttribute('POSITION', d.createAccessor().setType('VEC3').setArray(T).setBuffer(buf));
const tip = foot + k;

// the outline: how far the boughs reach at a height and an angle
const NA = 48, NY = 64, reach = new Float32Array(NA * NY), at = new Int32Array(NA * NY).fill(-1);
// (where the boughs can be seen: points spread over the cards, those on a card's clear corners left out, or a bauble
// hangs from nothing)
const S = [];
{
  const mat = tree.getMaterial(), img = sharp(Buffer.from(mat.getBaseColorTexture().getImage())), { data, info } = await img.ensureAlpha().raw().toBuffer({ resolveWithObject: true });
  const I = tree.getIndices().getArray(), uv = tree.getAttribute('TEXCOORD_0'), a = [0, 0], q = [[0, 0], [0, 0], [0, 0]];
  const seen = (u, w) => { const x = Math.floor((u - Math.floor(u)) * info.width), y = Math.floor((w - Math.floor(w)) * info.height); return data[(y * info.width + x) * 4 + 3] > 140; };
  for (let t = 0; t < I.length; t += 3) {
    for (let c = 0; c < 3; c++) { uv.getElement(I[t + c], a); q[c][0] = a[0]; q[c][1] = a[1]; }
    for (let i = 0; i < 5; i++) for (let j = 0; j < 5 - i; j++) {
      const w = [(i + 1 / 3) / 5, (j + 1 / 3) / 5]; w.push(1 - w[0] - w[1]);
      if (!seen(q[0][0] * w[0] + q[1][0] * w[1] + q[2][0] * w[2], q[0][1] * w[0] + q[1][1] * w[1] + q[2][1] * w[2])) continue;
      for (let c = 0; c < 3; c++) S.push(T[I[t] * 3 + c] * w[0] + T[I[t + 1] * 3 + c] * w[1] + T[I[t + 2] * 3 + c] * w[2]);
    }
  }
}
const THICK = 30, NS = S.length / 3, grid = new Map(), CELL = 0.12 * M, key = (x, y, z) => `${Math.floor(x / CELL)},${Math.floor(y / CELL)},${Math.floor(z / CELL)}`;
for (let i = 0; i < NS; i++) { const h = key(S[i * 3], S[i * 3 + 1], S[i * 3 + 2]); grid.set(h, (grid.get(h) ?? 0) + 1); }
const thick = (x, y, z) => { let n = 0; for (const a of [-1, 0, 1]) for (const b of [-1, 0, 1]) for (const c of [-1, 0, 1]) n += grid.get(key(x + a * CELL, y + b * CELL, z + c * CELL)) ?? 0; return n; };   // (needles about a point)
for (let i = 0; i < NS; i++) {
  const x = S[i * 3], y = S[i * 3 + 1], z = S[i * 3 + 2], r = Math.hypot(x, z);
  if (y < foot + 0.8 * k && thick(x, y, z) < THICK) continue;   // (a lone twig carries nothing)
  const a = Math.floor(((Math.atan2(z, x) / (2 * Math.PI)) + 1) * NA) % NA, b = Math.min(NY - 1, Math.max(0, Math.floor((y - foot) / k * NY)));
  if (r > reach[b * NA + a]) { reach[b * NA + a] = r; at[b * NA + a] = i; }
}
const outAt = (y, th) => {   // (evened out over the neighbours: a string hangs from bough to bough)
  let s = 0, w = 0; const fb = (y - foot) / k * NY - 0.5, fa = ((th / (2 * Math.PI)) % 1 + 1) % 1 * NA - 0.5;
  for (let j = -1; j <= 1; j++) for (let i = -2; i <= 2; i++) {
    const b = Math.round(fb) + j, a = ((Math.round(fa) + i) % NA + NA) % NA; if (b < 0 || b >= NY || !reach[b * NA + a]) continue;
    const q = Math.exp(-(i * i) / 2 - j * j); s += reach[b * NA + a] * q; w += q;
  }
  return w ? s / w : 0;
};

const parts = new Map();   // material name -> { pos, nor, idx }
const part = (n) => parts.get(n) ?? (parts.set(n, { pos: [], nor: [], idx: [] }), parts.get(n));
const ball = (g, c, r, u, w) => {
  const o = g.pos.length / 3;
  for (let j = 0; j <= w; j++) for (let i = 0; i <= u; i++) {
    const p = j / w * Math.PI, t = i / u * 2 * Math.PI, n = [Math.sin(p) * Math.cos(t), Math.cos(p), Math.sin(p) * Math.sin(t)];
    g.pos.push(c[0] + n[0] * r, c[1] + n[1] * r, c[2] + n[2] * r); g.nor.push(...n);
  }
  for (let j = 0; j < w; j++) for (let i = 0; i < u; i++) {
    const a = o + j * (u + 1) + i, b = a + u + 1;
    if (j) g.idx.push(a, a + 1, b); if (j < w - 1) g.idx.push(a + 1, b + 1, b);
  }
};
const face = (g, q) => {   // (a flat polygon, counter-clockwise)
  const e = [0, 1, 2].map((c) => q[1][c] - q[0][c]), f = [0, 1, 2].map((c) => q[2][c] - q[0][c]);
  const n = [e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]], l = Math.hypot(...n) || 1, o = g.pos.length / 3;
  for (const p of q) { g.pos.push(...p); g.nor.push(n[0] / l, n[1] / l, n[2] / l); }
  for (let i = 2; i < q.length; i++) g.idx.push(o, o + i - 1, o + i);
};
const block = (g, x0, y0, z0, x1, y1, z1) => {
  const p = (i) => [i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0];
  for (const f of [[0, 2, 3, 1], [4, 5, 7, 6], [0, 4, 6, 2], [1, 3, 7, 5], [2, 6, 7, 3], [0, 1, 5, 4]]) face(g, f.map(p));
};

// the baubles: under the ends of the boughs, bigger ones further down, never two close together
const hung = [];
for (let t = 0; t < 4000 && hung.length < 84; t++) {
  const b = Math.floor((0.05 + 0.86 * Math.pow(rnd(), 1.35)) * NY), a = Math.floor(rnd() * NA), i = at[b * NA + a]; if (i < 0) continue;
  const y = S[i * 3 + 1], th = Math.atan2(S[i * 3 + 2], S[i * 3]), r0 = Math.hypot(S[i * 3], S[i * 3 + 2]);
  if (r0 < outAt(y, th) * 0.88) continue;
  const size = (0.075 + 0.055 * (1 - (y - foot) / k) + 0.02 * rnd()) * M, r = r0 - 0.05 * M, c = [Math.cos(th) * r, y - size * 1.0, Math.sin(th) * r];
  if (hung.some((h) => Math.hypot(h[0] - c[0], h[1] - c[1], h[2] - c[2]) < 0.44 * M)) continue;
  hung.push(c);
  const gold = hung.length % 3 === 0;
  ball(part(gold ? 'bauble_gold' : 'bauble_red'), c, size, 14, 9);
  ball(part('bauble_gold'), [c[0], c[1] + size * 1.04, c[2]], size * 0.2, 6, 4);   // (its cap)
}

// the lights: one string from the lowest boughs to the tip, about 22 cm between two of them
let y = foot + 0.06 * k, th = 0, lights = 0;
while (y < foot + 0.955 * k) {
  const r = outAt(y, th) * (0.90 + 0.10 * rnd());
  if (r > 0.01 && thick(Math.cos(th) * r, y, Math.sin(th) * r) > 4) { ball(part('lamp_fairy'), [Math.cos(th) * r, y + (rnd() - 0.5) * 0.05 * M, Math.sin(th) * r], (0.021 + 0.005 * rnd()) * M, 6, 4); lights++; }
  const step = 0.22 * M / Math.max(r, 0.10 * M); th += Math.min(step, 0.9); y += Math.min(step, 0.9) / (2 * Math.PI) * 0.50 * M;
}

// the star
{
  const g = part('lamp_star'), c = [0, tip + STAR * 0.32 * M, 0], R = STAR * 0.5 * M, r = R * 0.42, D = R * 0.30, ring = [];
  for (let i = 0; i < 10; i++) { const a = Math.PI / 2 + i * Math.PI / 5, q = i % 2 ? r : R; ring.push([c[0] + Math.cos(a) * q, c[1] + Math.sin(a) * q, 0]); }
  for (const s of [1, -1]) for (let i = 0; i < 10; i++) { const p = ring[i], q = ring[(i + 1) % 10], m = [c[0], c[1], D * s]; face(g, s > 0 ? [m, p, q] : [m, q, p]); }
}

// the box: upright boards of slightly different wood, corner posts, a rim, snow on top
{
  const W = 0.86 * M, y0 = Y0, y1 = Y0 + BOX * M, n = 9;
  for (let s = 0; s < 4; s++) for (let i = 0; i < n; i++) {
    const g = { pos: [], nor: [], idx: [] }, a = -W + 2 * W * i / n + 0.006 * M, b = -W + 2 * W * (i + 1) / n - 0.006 * M, dep = (0.02 + 0.012 * rnd()) * M;
    block(g, a, y0, W - 0.03 * M, b, y1 - 0.02 * M * rnd(), W + dep);
    const o = part(['box_a', 'box_b', 'box_c'][Math.floor(rnd() * 3)]), base = o.pos.length / 3, C = [1, 0, -1, 0][s], S = [0, 1, 0, -1][s];
    for (let q = 0; q < g.pos.length; q += 3) {
      o.pos.push(g.pos[q] * C + g.pos[q + 2] * S, g.pos[q + 1], -g.pos[q] * S + g.pos[q + 2] * C);
      o.nor.push(g.nor[q] * C + g.nor[q + 2] * S, g.nor[q + 1], -g.nor[q] * S + g.nor[q + 2] * C);
    }
    for (const q of g.idx) o.idx.push(base + q);
  }
  const p = 0.07 * M, e = W + 0.02 * M;
  for (const sx of [-1, 1]) for (const sz of [-1, 1]) block(part('box_b'), sx * e - p, y0, sz * e - p, sx * e + p, y1 + 0.05 * M, sz * e + p);
  const g = part('snow'), m = 12, s0 = g.pos.length / 3, L = W * 0.985, f = (x, z) => y1 - 0.05 * M + 0.16 * M * Math.pow(Math.max(0, 1 - Math.pow(Math.max(Math.abs(x), Math.abs(z)) / L, 4)), 0.5) * (0.8 + 0.2 * Math.sin(x * 31 + z * 17));
  for (let j = 0; j <= m; j++) for (let i = 0; i <= m; i++) {
    const x = -L + 2 * L * i / m, z = -L + 2 * L * j / m, h = 0.004, nx = (f(x - h, z) - f(x + h, z)) / (2 * h), nz = (f(x, z - h) - f(x, z + h)) / (2 * h), l = Math.hypot(nx, 1, nz);
    g.pos.push(x, f(x, z), z); g.nor.push(nx / l, 1 / l, nz / l);
  }
  for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) { const a = s0 + j * (m + 1) + i, b = a + m + 1; g.idx.push(a, b, a + 1, a + 1, b, b + 1); }
}

const LOOK = {   // colour (linear), roughness, metallic, glow
  bauble_red: [[0.42, 0.008, 0.012], 0.16, 0.35], bauble_gold: [[0.86, 0.50, 0.13], 0.22, 1.0], lamp_fairy: [[1.0, 0.72, 0.38], 0.4, 0, [1, 0.62, 0.26]],
  lamp_star: [[0.95, 0.58, 0.16], 0.25, 0.6, [1, 0.66, 0.28]], box_a: [[0.20, 0.105, 0.052], 0.8, 0], box_b: [[0.145, 0.074, 0.037], 0.82, 0], box_c: [[0.25, 0.14, 0.074], 0.78, 0], snow: [[0.80, 0.84, 0.90], 0.75, 0],
};
let tris = tree.getIndices().getCount() / 3;
for (const [name, g] of parts) {
  const [col, rough, metal, glow] = LOOK[name], mat = d.createMaterial(name).setBaseColorFactor([...col, 1]).setRoughnessFactor(rough).setMetallicFactor(metal);
  if (glow) mat.setEmissiveFactor(glow);
  const uv = new Float32Array(g.pos.length / 3 * 2);
  mesh.addPrimitive(d.createPrimitive().setMaterial(mat)
    .setAttribute('POSITION', d.createAccessor().setType('VEC3').setArray(new Float32Array(g.pos)).setBuffer(buf))
    .setAttribute('NORMAL', d.createAccessor().setType('VEC3').setArray(new Float32Array(g.nor)).setBuffer(buf))
    .setAttribute('TEXCOORD_0', d.createAccessor().setType('VEC2').setArray(uv).setBuffer(buf))
    .setIndices(d.createAccessor().setType('SCALAR').setArray(new Uint32Array(g.idx)).setBuffer(buf)));
  tris += g.idx.length / 3;
}
let lo = [9, 9, 9], hi = [-9, -9, -9];
for (const p of mesh.listPrimitives()) { const a = p.getAttribute('POSITION'); for (let i = 0; i < a.getCount(); i++) { a.getElement(i, v); for (let c = 0; c < 3; c++) { lo[c] = Math.min(lo[c], v[c]); hi[c] = Math.max(hi[c], v[c]); } } }
mesh.setName('christmas_tree'); node.setName('christmas_tree');
await d.transform(meshopt({ encoder: MeshoptEncoder, level: 'medium' }));
const out = process.argv[2] ?? DIR + 'christmas_tree.glb';
await io.write(out, d);
console.log(`${tris} triangles, ${hung.length} baubles, ${lights} lights, box ${lo.map((x) => x.toFixed(3))} .. ${hi.map((x) => x.toFixed(3))}, node`, node.getTranslation(), node.getScale());

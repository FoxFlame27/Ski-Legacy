// Ski Legacy native port: the mountain roads' hairpins that were too tight to drive (centre line under 10 m radius),
// eased to 10.6 m and more. Run by export_world.mjs after the transport's export, on data/transport.json + .bin:
//   node native/tools/ease_bends.mjs [check]
// road_bends.mjs holds the new lines ("road:first point": [[x, z], ...]), fitted so that both ends and their directions
// stay; nothing moves more than 2 m. All that belongs to the road goes along: the buses' ways, guard rails, signs, their
// colliders. Other roads than those it was fitted to are left alone.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';
import { BENDS } from './road_bends.mjs';
import { writeData } from './datafile.mjs';

const OUT = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'data');
const read = (f) => { const p = path.join(OUT, f); return fs.existsSync(p + '.zst') ? zlib.zstdDecompressSync(fs.readFileSync(p + '.zst')) : fs.readFileSync(p); };
const J = JSON.parse(read('transport.json')), raw = read('transport.bin'), N = J.net;
const bin = new Uint8Array(raw), dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength);
const F = (off) => dv.getFloat32(off, true), P = (off, v) => dv.setFloat32(off, v, true);

const tightest = (r) => {   // (over 8 m to either side)
  let best = Infinity;
  for (let i = 2; i + 2 < r.n; i++) {
    const [a, b, c] = [i - 2, i, i + 2].map((k) => [F(r.X.off + 4 * k), F(r.Z.off + 4 * k)]);
    const cr = Math.abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
    best = Math.min(best, Math.hypot(b[0] - a[0], b[1] - a[1]) * Math.hypot(c[0] - b[0], c[1] - b[1]) * Math.hypot(c[0] - a[0], c[1] - a[1]) / (2 * cr + 1e-9));
  }
  return best;
};
if (process.argv.includes('check')) {
  N.roads.forEach((r, i) => console.log('road', i, 'tightest radius', tightest(r).toFixed(1), 'm'));
  process.exit(0);
}
if (N.easedBends) { console.log('[bends] eased already'); process.exit(0); }

const bends = [];
for (const [key, line] of Object.entries(BENDS)) {
  const [ri, lo] = key.split(':').map(Number), r = N.roads[ri];
  const old = r && lo + line.length <= r.n ? line.map((_, k) => [F(r.X.off + 4 * (lo + k)), F(r.Z.off + 4 * (lo + k))]) : null;
  if (!old || line.some((q, k) => Math.hypot(q[0] - old[k][0], q[1] - old[k][1]) > 2.5)) { console.warn('[bends] road', ri, 'is another one than the bend was fitted to: left as it is'); continue; }
  const xs = old.map((q) => q[0]), zs = old.map((q) => q[1]);
  bends.push({ old, d: line.map((q, k) => [q[0] - old[k][0], q[1] - old[k][1]]), x0: Math.min(...xs) - 15, x1: Math.max(...xs) + 15, z0: Math.min(...zs) - 15, z1: Math.max(...zs) + 15 });
  line.forEach((q, k) => { P(r.X.off + 4 * (lo + k), q[0]); P(r.Z.off + 4 * (lo + k), q[1]); });
  let s = 0;
  P(r.S.off, 0);
  for (let i = 1; i < r.n; i++) { s += Math.hypot(F(r.X.off + 4 * i) - F(r.X.off + 4 * i - 4), F(r.Z.off + 4 * i) - F(r.Z.off + 4 * i - 4)); P(r.S.off + 4 * i, s); }
  r.length = Math.fround(s);
}
// what lies at (x, z) goes along with the nearest piece of road: wholly to 9 m from its middle, not at all from 15 m
const move = (x, z) => {
  let mx = 0, mz = 0;
  for (const b of bends) {
    if (x < b.x0 || x > b.x1 || z < b.z0 || z > b.z1) continue;
    let best = 1e9, k = 0, u = 0;
    for (let i = 0; i + 1 < b.old.length; i++) {
      const [ax, az] = b.old[i], ex = b.old[i + 1][0] - ax, ez = b.old[i + 1][1] - az;
      const t = Math.min(1, Math.max(0, ((x - ax) * ex + (z - az) * ez) / (ex * ex + ez * ez))), q = Math.hypot(ax + ex * t - x, az + ez * t - z);
      if (q < best) { best = q; k = i; u = t; }
    }
    let w = Math.min(1, Math.max(0, (15 - best) / 6));
    w = w * w * (3 - 2 * w);
    mx += (b.d[k][0] * (1 - u) + b.d[k + 1][0] * u) * w;
    mz += (b.d[k][1] * (1 - u) + b.d[k + 1][1] * u) * w;
  }
  return [mx, mz];
};
const count = {};
const tell = (what, m) => { if (Math.abs(m[0]) + Math.abs(m[1]) > 1e-4) count[what] = (count[what] || 0) + 1; return m; };
const at = (what, xo, zo, ox = 0, oz = 0) => {   // (a point in the binary)
  const x = F(xo), z = F(zo), m = tell(what, move(x + ox, z + oz));
  if (m[0] || m[1]) { P(xo, x + m[0]); P(zo, z + m[1]); }
};
const way = (what, w) => { for (let i = 0; i < w.X.n; i++) at(what, w.X.off + 4 * i, w.Z.off + 4 * i); };
for (const w of N.busLegs) way('bus legs', w);
for (const b of N.fleet?.buses || []) { way('bus ways', b.out); way('bus ways', b.back); }
if (N.fleet?.park0) way('bus ways', N.fleet.park0);
const r4 = (v) => Math.round(v * 1e4) / 1e4;
for (const g of N.rails) for (const c of [0, 2]) { const m = tell('guard rails', move(g[c], g[c + 1])); g[c] = r4(g[c] + m[0]); g[c + 1] = r4(g[c + 1] + m[1]); }
if (N.railSegs) for (let k = 0; k + 12 <= N.railSegs.n; k += 12) for (const c of [0, 4]) at('rail sections', N.railSegs.off + 4 * (k + c), N.railSegs.off + 4 * (k + c + 2));
for (const key of ['props', 'instanced']) for (const p of J[key] || []) {
  if (p.inst) for (const q of p.inst) { const m = tell(key, move(q[3], q[11])); q[3] = r4(q[3] + m[0]); q[11] = r4(q[11] + m[1]); }
  else for (let i = 0; i < (p.instN || 0); i++) at(key, p.instOff + 48 * i + 12, p.instOff + 48 * i + 44);
}
for (const c of J.colliders) { const m = tell('colliders', move(c.x, c.z)); c.x = r4(c.x + m[0]); c.z = r4(c.z + m[1]); }
for (const q of J.meshes) for (let i = 0; i < q.verts; i++) at('mesh points', q.vOff + 28 * i, q.vOff + 28 * i + 8, q.origin[0], q.origin[2]);
N.easedBends = bends.length;
writeData(OUT, 'transport.json', JSON.stringify(J));
writeData(OUT, 'transport.bin', bin);
console.log('[bends]', bends.length, 'hairpins eased to 10.6 m and more;', JSON.stringify(count));

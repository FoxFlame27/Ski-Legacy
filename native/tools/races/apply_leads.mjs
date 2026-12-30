// apply_leads.mjs: the races start right beside the platform of their train station (leads.py found the places; Dec 30 2026).
// export_play.mjs hands every course through here before it writes it: the first metres of the old line are replaced by the
// lead-in, and everything that is counted in metres down the line moves with it. Only the native game's data: the web
// game's courses stay as they are.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
let LEADS = null;
export const leads = () => (LEADS ??= JSON.parse(fs.readFileSync(path.join(HERE, 'leads.json'), 'utf8')));
const r4 = (v) => Math.round(v * 1e4) / 1e4;

/** o: the course as it is written (plain arrays in `line`, not yet packed); changed in place. Returns null or the old start's area */
export function applyLead(o) {
  const q = leads()[o.id];
  if (!q || o.bus) return null;
  const L = o.line, ds = L.ds, j = q.join / ds, S0 = o.start.s, [sx, sy, sz, sh] = q.start;
  const old = { X: L.X.slice(), Y: L.Y.slice(), Z: L.Z.slice(), H: L.H.slice() };
  // (behind the wands the line goes on for as long as it did, straight and level: the hall)
  const back = Math.round(S0 / ds), P = [];
  for (let i = back; i > 0; i--) P.push([sx - Math.sin(sh) * i * ds, sy, sz - Math.cos(sh) * i * ds]);
  for (const p of q.pts.slice(0, -1)) P.push(p);
  const m = P.length, shift = m * ds - q.join, like = (a, i) => a[Math.min(j, Math.round((i * j) / m))];
  const cut = (a, f) => [...P.map((p, i) => f(p, i)), ...a.slice(j)];
  L.X = cut(L.X, (p) => p[0]); L.Y = cut(L.Y, (p) => p[1]); L.Z = cut(L.Z, (p) => p[2]);
  for (const k of ['W', 'F']) { const a = L[k]; L[k] = cut(a, (_, i) => like(a, i)); }
  L.B = cut(L.B, () => 0);
  const n = (L.n = L.X.length), at = (i) => Math.max(0, Math.min(n - 1, i));
  const head = (i) => Math.atan2(L.X[at(i + 1)] - L.X[at(i - 1)], L.Z[at(i + 1)] - L.Z[at(i - 1)]), turn = (a, b) => Math.atan2(Math.sin(b - a), Math.cos(b - a));
  const H = L.H, K = L.K;
  L.H = cut(H, (_, i) => head(i)); L.K = cut(K, (_, i) => turn(head(i - 1), head(i + 1)) / (2 * ds));
  if (o.bar) o.bar = o.bar.map((b) => { const a = [...b]; return cut(a, (_, i) => like(a, i)).join(''); });
  if (o.high) o.high = o.high.map((a) => cut(a, () => 0));
  // everything counted down the line
  const mv = (p) => { if (p && Number.isFinite(p.s)) p.s = r4(p.s + shift); return p; };
  mv(o.finish);
  const st = { x: r4(sx), y: r4(sy), z: r4(sz), heading: r4(sh) };
  o.checkpoints = o.checkpoints.map((c) => (c.s <= S0 + 1 ? { ...c, ...st } : mv(c)));
  o.gates = o.gates.filter((g) => g.s > q.join).map(mv);
  for (const f of o.features) { f.s0 = r4(f.s0 + shift); f.s1 = r4(f.s1 + shift); if (Number.isFinite(f.land1)) f.land1 = r4(f.land1 + shift); }
  if (o.house) { const b = S0 - o.house.s; o.house = { x: r4(sx - Math.sin(sh) * b), y: st.y, z: r4(sz - Math.cos(sh) * b), heading: st.heading, s: o.house.s }; }
  const dy = sy - o.start.y;
  o.start = { ...st, s: S0 };
  o.length = r4(o.length + shift); o.drop = Math.round(o.drop + dy);
  // (the time for the metres more, at the speed one has on the first few hundred)
  const t = Math.round((shift / 14) * 10) / 10;
  if (Number.isFinite(o.par)) { const p0 = o.par; o.par = r4(o.par + t); if (o.medals) for (const k of Object.keys(o.medals)) if (Number.isFinite(o.medals[k])) o.medals[k] = Math.round((o.medals[k] + (t * o.medals[k]) / p0) * 10) / 10; }
  // the floodlights beside the stretch that is gone stand beside the new one: the same way down it, as far from its middle
  const near = (x, z) => { let b = 0, d = 1e9; for (let i = 0; i <= j + 20; i++) { const e = Math.hypot(old.X[i] - x, old.Z[i] - z); if (e < d) { d = e; b = i; } } return [b, d]; };
  o.masts = o.masts.map((v) => {
    const [i] = near(v[0], v[2]);
    if (i >= j) return v;
    const k = Math.min(m, Math.round((i * m) / j)), a = turn(old.H[i], L.H[k]), c = Math.cos(a), s = Math.sin(a), w = v.slice();
    for (const e of [0, 4, 7]) { const x = v[e] - old.X[i], y = v[e + 1] - old.Y[i], z = v[e + 2] - old.Z[i]; w[e] = r4(L.X[k] + x * c + z * s); w[e + 1] = r4(L.Y[k] + y); w[e + 2] = r4(L.Z[k] - x * s + z * c); }
    w[3] = r4(v[3] + a);
    return w;
  });
  // (what stood round the old start is gone)
  return { covers: (x, z) => { const [i, d] = near(x, z); return i < j - 4 && d < 34; }, shift };
}

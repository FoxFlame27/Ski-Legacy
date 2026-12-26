// The runs' own design (the C++ version, Dec 25 2026, the user: "forget the old pistes, I'm making a skiing game and have
// to make realistic pistes like in the video"). The router only finds a way down that holds its grade, in short straight
// legs with corners. Here every run is drawn afresh along that way: flowing bends, a lane through the forest with the
// trees as its edge, then open snow again, a straight pitch, a long arc. Lines and widths come from the run's name, so
// they are the same every time.
import { world } from './world.js';
import { railNearest } from './railroute.js';
import { clamp, smoothstep, mulberry32 } from '../core/noise.js';

const STEP = 8;            // m between a run's points
const NARROW = 8.6;        // m: the least groomed half-width (a lane of 17 m)
const TREES_TO = 1180;     // m: above it there is no forest to lead a lane through

// how a run is put together: the share of forest lanes, how lively its bends are
const KIND = {
  Panorama: { lanes: 0.25, bends: 0.8 }, Gletscherpiste: { lanes: 0, bends: 0.9 }, Sonnenwiese: { lanes: 0.2, bends: 0.7 },
  'Legacy Valley Run': { lanes: 0.55, line: true }, 'Bunny Hill': { lanes: 0, bends: 0.5 }, Kandahar: { lanes: 0.4, bends: 0.7 },
  // (the user, of the straight white strips above the village: "ugly") the last wood before the village in real bends, so
  // that from below the trees stand in front of it: [from, to, amplitude, wavelength] in metres from the village's middle
  Adlerflug: { sway: [190, 640, 30, 215] },
  Sonnenplatte: { lanes: 0, bends: 0.6 }, Hirschweg: { lanes: 0.4, bends: 0, hairpins: true },
};

// (Dec 26 2026, the user: "make sure it's never too open, some pistes can be but not too many") the few wide ones, half-width
// in metres, and only above the forest; every other run is at most OPEN wide, less in the woods, least above the village,
// where from below only short pieces of it may show between the trees
const WIDE = { Gletscherpiste: 30, Sonnenwiese: 25, Panorama: 23, Sonnenhang: 20, Ostkar: 20, 'Bunny Hill': 18, Sonnenplatte: 17 };
const OPEN = 15, WOODS = 12.5, VILLAGE = 9.6;

const _r = {}, railD = (x, z) => { const r = railNearest(x, z, _r); return r ? r.d : 1e6; };

function resample(pts, spacing) {
  const acc = [0];
  for (let i = 1; i < pts.length; i++) acc.push(acc[i - 1] + Math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]));
  const L = acc.at(-1), n = Math.max(2, Math.round(L / spacing)), out = [];
  for (let k = 0, i = 1; k <= n; k++) {
    const s = (L * k) / n;
    while (i < pts.length - 1 && acc[i] < s) i++;
    const t = clamp((s - acc[i - 1]) / Math.max(1e-6, acc[i] - acc[i - 1]), 0, 1);
    out.push([pts[i - 1][0] + (pts[i][0] - pts[i - 1][0]) * t, pts[i - 1][1] + (pts[i][1] - pts[i - 1][1]) * t]);
  }
  return out;
}
const lengthOf = (p) => { let l = 0; for (let i = 1; i < p.length; i++) l += Math.hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]); return l; };
function relax(p, times, hold = null) {
  let a = p.map((q) => [q[0], q[1]]);
  for (let k = 0; k < times; k++) {
    const b = a.map((q) => [q[0], q[1]]);
    for (let i = 1; i < a.length - 1; i++) {
      const w = hold ? 1 - hold[i] : 1;
      b[i][0] += ((a[i - 1][0] + a[i][0] * 2 + a[i + 1][0]) / 4 - a[i][0]) * w;
      b[i][1] += ((a[i - 1][1] + a[i][1] * 2 + a[i + 1][1]) / 4 - a[i][1]) * w;
    }
    a = b;
  }
  return a;
}
const blur = (v, times) => { let a = Float64Array.from(v); for (let k = 0; k < times; k++) { const b = Float64Array.from(a); for (let i = 1; i < a.length - 1; i++) b[i] = (a[i - 1] + a[i] * 2 + a[i + 1]) / 4; a = b; } return a; };

/** { pts, w }: the run's new line and its groomed half-width at every point. others: [{ pts, hw }] the runs laid out before. */
export function designRun(name, diff, pts, hw, others, lifts) {
  let seed = 11; for (const c of name) seed = (seed * 33 + c.charCodeAt(0)) >>> 0;
  const rnd = mulberry32(seed), kind = { lanes: 0.62, bends: 1, ...KIND[name] };
  hw = Math.min(hw, WIDE[name] ?? OPEN);
  const old = resample(pts, STEP), L0 = lengthOf(old), n0 = old.length;
  if (L0 < 260) return { pts, w: pts.map(() => hw) };
  let base = old, keep0 = null, need = new Float64Array(n0).fill(1);
  if (!kind.line) {
    // the way down without its corners; it still passes the mid-stations' exits
    const hold = old.map(([x, z]) => { let h = 0; for (const l of lifts) if (l.mid) h = Math.max(h, 1 - smoothstep(35, 90, Math.hypot(l.mid.x - x, l.mid.z - z)));
      // (and it keeps its place at the village's lifts, and where the railway's bridges and tunnels were fitted to it)
      return Math.max(h * 0.9, 1 - (kind.sway ? smoothstep(kind.sway[0], kind.sway[0] + 110, Math.hypot(x, z)) : smoothstep(420, 640, Math.hypot(x, z))), 1 - smoothstep(60, 150, railD(x, z))); });
    keep0 = blur(hold.map((h) => 1 - h), 10);
    base = relax(old, 6); if (!kind.hairpins) base = relax(base, 114, hold);
    // how much longer the old way was here: the bends must win that length back, or the run gets too steep
    const R = 22;
    for (let i = 0; i < n0; i++) {
      const a = Math.max(0, i - R), b = Math.min(n0 - 1, i + R);
      let l = 0; for (let k = a + 1; k <= b; k++) l += Math.hypot(base[k][0] - base[k - 1][0], base[k][1] - base[k - 1][1]);
      need[i] = clamp(((b - a) * STEP * (L0 / ((n0 - 1) * STEP))) / Math.max(1, l), 1, 1.6);
    }
    need = kind.hairpins ? need.fill(1) : blur(need, 12);
  }
  // ------ the parts, one after the other: [from, to, width share, amplitude, wavelength]
  const parts = [], Lb = lengthOf(base), at = (s) => clamp(Math.round((s / Lb) * (n0 - 1)), 0, n0 - 1);
  let s = 70 + rnd() * 50, lane = rnd() < 0.5, side = rnd() < 0.5 ? 1 : -1;
  parts.push([0, s, 0.9, 0, 200]);
  while (s < Lb - 90) {
    const p = base[at(s + 80)], woods = world.baseHeight(p[0], p[1]) < TREES_TO && Math.hypot(p[0], p[1]) > 330;
    let l, k, A, wave;
    if (lane && woods && rnd() < kind.lanes * 1.7) {
      l = 190 + rnd() * 250; k = 0.40 + rnd() * 0.14; A = 17 + rnd() * 17; wave = 165 + rnd() * 90;   // (the lane through the forest)
    } else if (rnd() < 0.3) {
      l = 90 + rnd() * 110; k = 0.72 + rnd() * 0.12; A = 4; wave = 220;                                 // (a straight pitch)
    } else {
      l = 140 + rnd() * 190; k = 0.92 + rnd() * 0.08; A = 26 + rnd() * 26; wave = 330 + rnd() * 240;    // (open snow in a long arc)
    }
    parts.push([s, Math.min(Lb, s + l), k, A * kind.bends, wave]);
    s += l; lane = !lane;
  }
  // ------ laid along the base line
  const W = new Float64Array(n0).fill(hw), off = new Float64Array(n0);
  let ph = 0;
  const amp = new Float64Array(n0), wv = new Float64Array(n0).fill(260);
  for (const [a, b, k, A, wave] of parts) for (let i = at(a); i <= at(b); i++) { W[i] = Math.max(Math.min(hw, NARROW), hw * k); amp[i] = A; wv[i] = wave; }
  if (name !== 'Bunny Hill') for (let i = 0; i < n0; i++) {
    const [x, z] = base[i], v = Math.hypot(x, z), h = world.baseHeight(x, z);
    const cap = Math.min(hw, WOODS + (hw - WOODS) * smoothstep(TREES_TO - 160, TREES_TO + 60, h));
    W[i] = Math.min(W[i], cap + (Math.min(cap, VILLAGE) - cap) * (1 - smoothstep(900, 1350, v)) * smoothstep(120, 260, v));
  }
  if (kind.sway) for (let i = 0; i < n0; i++) { const v = Math.hypot(base[i][0], base[i][1]), [from, to, A, wave] = kind.sway; if (v > from && v < to) { amp[i] = A; wv[i] = wave; W[i] = Math.min(W[i], NARROW); } }
  const w1 = blur(W, 8), a1 = blur(amp, 14), l1 = blur(wv, 14);
  if (kind.line) return { pts: base, w: Array.from(w1) };
  const ds = Lb / (n0 - 1);
  for (let i = 0; i < n0; i++) {
    const A = Math.min(62, Math.max(a1[i], (l1[i] / Math.PI) * Math.sqrt(Math.max(0, need[i] - 1.03)))), e = Math.min(i, n0 - 1 - i) * ds;
    ph += (ds / l1[i]) * 2 * Math.PI;
    off[i] = side * A * Math.sin(ph) * smoothstep(20, 130, e);
  }
  // ------ clear of the other runs, the stations and the houses: there the bends get smaller
  const pads = world.pads.filter((p) => p.r > 3), keep = Float64Array.from(keep0);
  const near = (x, z, w) => {
    let m = 1e9;
    for (const o of others) for (let k = 0; k < o.pts.length; k += 2) { const d = Math.hypot(o.pts[k][0] - x, o.pts[k][1] - z) - o.hw - w; if (d < m) m = d; }
    for (const p of pads) { const d = Math.hypot(p.x - x, p.z - z) - p.r - w; if (d < m) m = d; }
    return m;
  };
  const nrm = base.map((_, i) => { const a = base[Math.max(0, i - 2)], b = base[Math.min(n0 - 1, i + 2)], l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1; return [-(b[1] - a[1]) / l, (b[0] - a[0]) / l]; });
  // (tie: where the smooth line would leave the ground its way down was found on, over a rib or into a gully, it goes
  // back to that way)
  const rough = relax(old, 7), hOld = old.map((p) => world.baseHeight(p[0], p[1])), tol = old.map((p) => (railD(p[0], p[1]) < 260 ? 3.5 : 11)); let tie = new Float64Array(n0);
  const place = (i) => { const x = base[i][0] + nrm[i][0] * off[i] * keep[i], z = base[i][1] + nrm[i][1] * off[i] * keep[i], t = tie[i]; return [x + (rough[i][0] - x) * t, z + (rough[i][1] - z) * t]; };
  const d0 = base.map((p) => near(p[0], p[1], hw));
  for (let it = 0; it < 10; it++) {
    let bad = 0;
    for (let i = 0; i < n0; i++) { const p = place(i), d = near(p[0], p[1], hw); if (d < 10 && d < d0[i] - 0.5) { keep[i] *= 0.5; bad++; }
      if (Math.abs(world.baseHeight(p[0], p[1]) - hOld[i]) > tol[i]) { keep[i] *= 0.75; tie[i] = Math.min(1, tie[i] + 0.3); bad++; } }
    // (a bend never swings so far across the slope that it climbs)
    const H = base.map((_, i) => { const p = place(i); return world.baseHeight(p[0], p[1]); });
    for (let i = 6; i < n0 - 6; i++) if (H[i + 4] > H[i - 2] + 0.4 && !kind.hairpins) { for (let k = i - 4; k <= i + 6; k++) if (k >= 0 && k < n0) keep[k] *= 0.88; if (it > 2) tie[i] = Math.min(1, tie[i] + 0.2); bad++; }
    if (!bad) break;
    const b = blur(keep, 5); for (let i = 0; i < n0; i++) keep[i] = Math.min(keep[i] + 0.12, b[i]);
    const c = blur(tie, 5); for (let i = 0; i < n0; i++) tie[i] = Math.max(tie[i] - 0.05, c[i]);
  }
  const line = relax(base.map((_, i) => place(i)), 5);
  line[0] = old[0]; line[n0 - 1] = old[n0 - 1];
  // the same spacing again, the widths with it
  const acc = [0]; for (let i = 1; i < n0; i++) acc.push(acc[i - 1] + Math.hypot(line[i][0] - line[i - 1][0], line[i][1] - line[i - 1][1]));
  const out = resample(line, STEP), T = acc.at(-1), w = [];
  for (let k = 0, i = 1; k < out.length; k++) { const q = (T * k) / (out.length - 1); while (i < n0 - 1 && acc[i] < q) i++; w.push(w1[i]); }
  return { pts: out, w };
}

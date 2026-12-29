// Chooses the Legacy Express's curves into and out of every stop: node tools/express-bends.mjs [--dry]
// The platforms are straight and stay where they are; from their ends a curve of at least RMIN m leads onto the line
// planned by tools/express-route.mjs (src/world/expresscurves.js: two arcs and a straight). Tried: every kind, radius
// and place to join; kept: the shortest way that keeps off the race courses, their starts, the line itself and steep
// ground. Writes src/world/expressbends.js. Rerun after tools/express-route.mjs.
globalThis.performance ??= { now: Date.now };
import fs from 'node:fs';
const { freeCourses } = await import('../src/modes/parkour/freeworld.js');
const { world } = await import('../src/world/world.js');
const { planExpress } = await import('../src/world/expressroute.js');
const { curveWay, curvePoints } = await import('../src/world/expresscurves.js');
const L = planExpress([]), n = L.n, STEP = 2, HOLD = 128, half = HOLD / STEP;   // (HOLD: the straight either side of a stop's middle; the planned kinks lie some 170-195 m out: joined behind them)
const w = (i) => ((i % n) + n) % n;
const head = (i) => Math.atan2(L.X[w(i + 1)] - L.X[w(i - 1)], L.Z[w(i + 1)] - L.Z[w(i - 1)]);
const courses = freeCourses().map((e) => { const T = e.course.track, o = []; for (let i = 0; i < T.n; i += 4) o.push([T.X[i], T.Z[i]]); return { id: e.id, start: e.start, line: o }; });
const wrapA = (a) => Math.atan2(Math.sin(a), Math.cos(a));
const placed = [];   // (the curves chosen so far, their points: later ones keep off them)
const gone = new Uint8Array(n);   // (the old line's samples they replace)
const result = [];
const turnAt = (st, dir) => { const i = Math.round(st.s / STEP), a = head(i + dir * 100), b = head(i); return Math.abs(wrapA(a - b)); };
const jobs = [];
for (const st of L.stations) for (const dir of [1, -1]) jobs.push({ st, dir, turn: turnAt(st, dir) });
jobs.sort((a, b) => a.turn - b.turn);   // (the gentle ones first: they have the least choice of place)
const only = process.argv.find((a) => a.startsWith('--only='))?.slice(7).split(',');
for (const { st, dir, turn } of jobs) {
  if (only && !only.includes(st.id)) continue;
  const c = Math.round(st.s / STEP), i0 = c + dir * half, near = courses.filter((e) => Math.hypot(e.start.x - L.X[w(c)], e.start.z - L.Z[w(c)]) < 4000);
  const flip = dir > 0 ? 0 : Math.PI, x0 = L.X[w(i0)], z0 = L.Z[w(i0)], h0 = head(i0 - dir * 4) + flip, yS = world.height(L.X[w(c)], L.Z[w(c)]);
  let best = null, tried = 0;
  const old = []; for (let k = 0; k <= 1600 / STEP; k += 5) { const j = w(i0 + dir * k); old.push([L.X[j], L.Z[j]]); }
  // (where the planned line's two arms lie on each other further out: joined before that, they still would)
  let clash = 0;
  for (let k = 0; k < 2600 / STEP; k += 4) for (let m = half; m < 2600 / STEP; m += 4) { const a = w(i0 + dir * k), b = w(c - dir * m); if (Math.abs(L.X[a] - L.X[b]) < 14 && Math.abs(L.Z[a] - L.Z[b]) < 14) clash = k * STEP; }
  const off = st.id === 'village' ? 5 : clash ? 0.02 : 0.12;   // (among the houses the line stays where it is, but for the kink itself)
  for (const r of [420, 300, 220, 170, 140, 120, 105]) {
    for (let d = 84; d <= (turn > 2.4 ? 2800 : turn > 1 ? 1500 : 700); d += turn > 1 ? 20 : 10) {
      const i1 = i0 + (dir * d) / STEP, x1 = L.X[w(i1)], z1 = L.Z[w(i1)], h1 = head(i1) + flip;
      for (const kind of ['LSL', 'RSR', 'LSR', 'RSL']) {
        const way = curveWay(x0, z0, h0, x1, z1, h1, r, kind);
        if (!way || way.turn > 5.2) continue;
        let cost = (way.len - d) * 0.6 + way.turn * 60 + (r < 170 ? (170 - r) * 2.2 : 0) + d * 0.05 + (dir > 0 && d < clash + 30 ? 2500 : 0);
        if (best && cost >= best.cost) continue;
        tried++;
        const P = curvePoints(x0, z0, h0, way, 10);
        let bad = 0, steep = 0, over = 0;
        for (let k = 0; k < P.length && cost < (best ? best.cost : Infinity); k++) {
          const [x, z] = P[k], l = (k + 1) * 10;
          let od = 1e9; for (const [px, pz] of old) { const q = (px - x) * (px - x) + (pz - z) * (pz - z); if (q < od) od = q; }
          cost += Math.min(40, Math.max(0, Math.sqrt(od) - 5) * off);
          for (const e of near) {
            const ds = Math.hypot(x - e.start.x, z - e.start.z);
            if (ds < 95) cost += 260 * (1 - ds / 95) + 60;
            for (const [px, pz] of e.line) { const q = Math.abs(px - x) + Math.abs(pz - z); if (q < 70) { const t = Math.hypot(px - x, pz - z); if (t < 45) { cost += 45; bad = Math.max(bad, 45 - t); break; } } }
          }
          // (the stop's own platform and the straights at its ends: never across them)
          if (k > 8) for (let j = -half - 30; j <= half; j += 5) { const q = w(c + dir * j); if (Math.hypot(L.X[q] - x, L.Z[q] - z) < 45) { cost += 160; over++; break; } }
          for (const q of placed) for (const [px, pz] of q) if (Math.abs(px - x) < 26 && Math.abs(pz - z) < 26 && Math.hypot(px - x, pz - z) < 26) { cost += 150; over++; break; }
          // (the ground against what the grade allows from the platform: what is left is a tunnel or a viaduct)
          const g = world.height(x, z), lim = 0.25 * (l + 8), dev = Math.max(0, Math.abs(g - yS) - lim);
          steep = Math.max(steep, dev); cost += Math.min(30, dev * 0.35);
          for (let j = i1 - dir * 4000 / STEP, m = 0; m < 2000; m += 6) {   // (the old line that stays, both ways along)
            const jj = w(i1 + dir * (12 + m)); const jb = w(c - dir * (half + m));
            if (!gone[jb] && Math.abs(L.X[jb] - x) < 22 && Math.abs(L.Z[jb] - z) < 22 && Math.hypot(L.X[jb] - x, L.Z[jb] - z) < 22) { cost += 150; over++; break; }
            if (m > 60 && Math.hypot(L.X[jj] - x, L.Z[jj] - z) < 20 && k < P.length - 12) { cost += 150; over++; break; }
          }
        }
        if (!best || cost < best.cost) best = { cost, r, d, kind, way, P, bad, steep, over };
      }
    }
  }
  placed.push(best.P); for (let k = 0; k <= best.d / STEP; k++) gone[w(i0 + dir * k)] = 1;
  result.push({ id: st.id, dir, r: best.r, join: best.d, kind: best.kind });
  console.log(st.id.padEnd(11), dir > 0 ? 'out' : 'in ', 'turn', (turn * 57.3).toFixed(0).padStart(4), '-> r', best.r, best.kind, 'join', best.d, 'len', best.way.len.toFixed(0), 'turns', (best.way.turn * 57.3).toFixed(0), 'cost', best.cost.toFixed(0), 'near course', best.bad.toFixed(0), 'over/under', best.steep.toFixed(0), 'line', best.over, 'clash', clash);
}
const text = `// GENERATED by tools/express-bends.mjs (do not edit by hand: rerun it). The Legacy Express's curves into and out of its
// stops: the stop, the side (1: out, -1: in), the radius (m), where it joins the planned line (m along it), the kind.
export const EXPRESS_BENDS = [
${result.map((r) => `  ${JSON.stringify([r.id, r.dir, r.r, r.join, r.kind])},`).join('\n')}
];
`;
if (!process.argv.includes('--dry')) fs.writeFileSync(new URL('../src/world/expressbends.js', import.meta.url), text);

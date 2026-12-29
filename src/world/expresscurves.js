// The Legacy Express's way into and out of every stop: a curve of a real radius instead of a kink where the straight
// platform meets the line. Pure math (no THREE): expressroute.js lays them, tools/express-bends.mjs chooses them.
const TAU = Math.PI * 2, mod = (a) => ((a % TAU) + TAU) % TAU;
/** The shortest way with one radius from (x0, z0) heading h0 to (x1, z1) heading h1 (heading: atan2(dx, dz)), of one
 *  kind ('LSL', 'RSR', 'LSR', 'RSL'; L: the heading grows): { len, turn, parts: [[k, len]...] } or null. */
export function curveWay(x0, z0, h0, x1, z1, h1, r, kind) {
  const s0 = kind[0] === 'L' ? 1 : -1, s1 = kind[2] === 'L' ? 1 : -1;
  // (the circle's centre: a quarter turn to the side the heading grows to)
  const cx0 = x0 + Math.cos(h0) * r * s0, cz0 = z0 - Math.sin(h0) * r * s0, cx1 = x1 + Math.cos(h1) * r * s1, cz1 = z1 - Math.sin(h1) * r * s1;
  const dx = cx1 - cx0, dz = cz1 - cz0, D = Math.hypot(dx, dz), H = Math.atan2(dx, dz);
  let hs, S;
  if (s0 === s1) { hs = H; S = D; } else {
    if (D < 2 * r) return null;
    S = Math.sqrt(D * D - 4 * r * r); hs = H + s0 * Math.atan2(2 * r, S);
  }
  const a = mod((hs - h0) * s0), b = mod((h1 - hs) * s1);
  return { len: (a + b) * r + S, turn: a + b, parts: [[s0 / r, a * r], [0, S], [s1 / r, b * r]] };
}
/** Points every `step` m along such a way (without its first and last point). */
export function curvePoints(x0, z0, h0, way, step = 2) {
  const out = [];
  let x = x0, z = z0, h = h0, next = step, done = 0;
  for (const [k, len] of way.parts) {
    while (next < done + len && next < way.len - step * 0.5) {
      const l = next - done;
      if (k) out.push([x + (Math.cos(h) - Math.cos(h + k * l)) / k, z + (Math.sin(h + k * l) - Math.sin(h)) / k]);
      else out.push([x + Math.sin(h) * l, z + Math.cos(h) * l]);
      next += step;
    }
    if (k) { const h1 = h + k * len; x += (Math.cos(h) - Math.cos(h1)) / k; z += (Math.sin(h1) - Math.sin(h)) / k; h = h1; }
    else { x += Math.sin(h) * len; z += Math.cos(h) * len; }
    done += len;
  }
  return out;
}

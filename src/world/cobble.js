// The village streets' paving, painted pixel by pixel: hand-cut granite setts about 12 cm across in slightly wandering
// rows, each with its own stone, rounded shoulders and worn crown, dirty snow trodden into the joints and thin snow
// lying where fewer people walk; the strip's sides run out raggedly under the snow (alpha). Repeats along y (3 m).
// Used by decor.js; the C++ port takes the finished pixels through native/tools/export_resort.mjs (slExact).


export function cobblePixels(S) {
  let seed = 7;
  const rnd = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
  // value noise on a grid that wraps in y (and x), smooth
  const noise = (nx, ny) => {
    const g = new Float32Array(nx * ny);
    for (let i = 0; i < g.length; i++) g[i] = rnd();
    return (u, v) => {
      const x = u * nx, y = v * ny, xi = Math.floor(x), yi = Math.floor(y);
      let fx = x - xi, fy = y - yi;
      fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
      const x0 = ((xi % nx) + nx) % nx, x1 = (x0 + 1) % nx, y0 = (((yi % ny) + ny) % ny) * nx, y1 = ((((yi + 1) % ny) + ny) % ny) * nx;
      return (g[y0 + x0] * (1 - fx) + g[y0 + x1] * fx) * (1 - fy) + (g[y1 + x0] * (1 - fx) + g[y1 + x1] * fx) * fy;
    };
  };
  const warpA = noise(7, 7), warpB = noise(9, 9), warpC = noise(40, 40), warpD = noise(40, 40), big = noise(4, 4), mid = noise(13, 13), fine = noise(60, 60), grain = noise(256, 256), dust = noise(110, 110), edge = noise(6, 22);
  const ROWS = 24;
  const rows = [];
  for (let r = 0; r < ROWS; r++) {
    const st = [];
    let x = -rnd() * 0.05;
    while (x < 1.06) {
      const w = (0.86 + rnd() * 0.5) / ROWS, t = rnd(), warm = rnd();
      const L = 0.3 + 0.24 * rnd() + (t < 0.12 ? -0.09 : t > 0.9 ? 0.1 : 0);
      const c = warm < 0.2 ? [1.07, 0.99, 0.9] : warm < 0.34 ? [1.06, 0.97, 0.95] : warm < 0.6 ? [0.97, 1, 1.05] : [1.01, 1, 0.99];
      st.push({ x, w, L, c, tx: (rnd() - 0.5) * 0.5, ty: (rnd() - 0.5) * 0.5, r: 0.2 + rnd() * 0.14, in: rnd() * 0.035 });
      x += w;
    }
    rows.push(st);
  }
  // the height (0 joint .. 1 crown) and the stone under a point
  const at = (u, v, o) => {
    const uu = u + (warpA(u, v) - 0.5) * 0.022 + (warpC(u, v) - 0.5) * 0.007, vv = v + (warpB(u, v) - 0.5) * 0.024 + (warpD(u, v) - 0.5) * 0.007;
    const y = (((vv % 1) + 1) % 1) * ROWS, r = Math.floor(y) % ROWS, st = rows[r];
    let k = 0;
    while (k < st.length - 1 && uu >= st[k + 1].x) k++;
    const s = st[k], half = 0.5 - 0.042 - s.in * 0.5;
    const px = ((uu - s.x) / s.w - 0.5) * s.w * ROWS, py = y - Math.floor(y) - 0.5, hx = s.w * ROWS * 0.5 - 0.042 - s.in, hy = half;
    // a rounded box: the distance inside its edge
    const qx = Math.abs(px) - (hx - s.r), qy = Math.abs(py) - (hy - s.r);
    const d = s.r - (Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0));
    o.s = s; o.d = d; o.px = px; o.py = py;
    const e = Math.min(1, Math.max(0, d / 0.2));
    o.h = d <= 0 ? 0 : Math.sqrt(1 - (1 - e) * (1 - e)) * (0.9 + 0.1 * (px * s.tx + py * s.ty)) + (fine(u, v) - 0.5) * 0.1;
    return o.h;
  };
  const out = new Uint8ClampedArray(S * S * 4), A = {}, B = {};
  const srgb = (x) => 255 * (x <= 0 ? 0 : Math.pow(x, 1 / 2.2));
  for (let j = 0; j < S; j++) {
    for (let i = 0; i < S; i++) {
      const u = (i + 0.5) / S, v = (j + 0.5) / S, e = 1.5 / S;
      const h = at(u, v, A), gx = at(u + e, v, B) - h, gy = at(u, v + e, B) - h;
      const s = A.s, g = grain(u, v), g2 = Math.sin(i * 12.9898 + j * 78.233) * 43758.5453, sp = g2 - Math.floor(g2);
      // granite: the stone's own grey, coarse mottling, dark mica and pale quartz specks, polished paler on the crown
      let L = s.L * (0.84 + 0.2 * mid(u * 3 % 1, v * 3 % 1) + 0.22 * (g - 0.5)) * (0.86 + 0.18 * h);
      if (sp < 0.05) L *= 0.62; else if (sp > 0.955) L *= 1.3;
      // the shoulders' light and shade, and the joints' depth
      L *= 1 + Math.max(-0.42, Math.min(0.3, (gx * 0.5 + gy) * -0.85));
      L *= 0.55 + 0.45 * Math.min(1, Math.max(0, A.d) / 0.13);
      let R = L * L * s.c[0], G = L * L * s.c[1], Bl = L * L * s.c[2];
      // snow: trodden grey into the joints, thin and broken over the stones in patches, more toward the sides
      const side = Math.abs(u - 0.5) * 2, lie0 = big(u, v) * 0.65 + mid(u, v) * 0.35;
      const lie = globalThis.SL_FOREST_RUNS ? 0.44 + (lie0 - 0.5) * 0.25 : lie0;   // (the C++ port lays the snow patches by the place in the world: shaders.h kind 11)
      const joint = 1 - Math.min(1, Math.max(0, A.d / 0.045));
      const cover = Math.max(0, lie - 0.5 + 0.55 * Math.max(0, side - 0.45)) * 2.6;
      const top = Math.min(1, Math.max(0, (cover - h * 0.72 + (g - 0.5) * 0.12 + (dust(u, v) - 0.5) * 0.3 + (fine(u, v) - 0.5) * 0.42) * 1.7));
      const w = Math.max(joint * 0.9, top * 0.95), sn = (0.42 + 0.3 * Math.min(1, cover * 0.9) + (top > joint ? 0.12 : 0)) * (0.92 + 0.16 * g) * (1 + Math.max(-0.12, Math.min(0.1, gy * -0.3)));
      R += (sn * 0.975 - R) * w; G += (sn * 0.99 - G) * w; Bl += (sn * 1.03 - Bl) * w;
      const k = (j * S + i) * 4;
      out[k] = srgb(R); out[k + 1] = srgb(G); out[k + 2] = srgb(Bl);
      // the sides: under the snow along a ragged line
      const a = 1 - Math.min(1, Math.max(0, (side + (edge(u, v) - 0.5) * 0.34 + (fine(u, v) - 0.5) * 0.12 - 0.76) / 0.2));
      const end = Math.min(1, (1 - side) / 0.05);
      out[k + 3] = 255 * a * a * (3 - 2 * a) * end;
    }
  }
  return out;
}

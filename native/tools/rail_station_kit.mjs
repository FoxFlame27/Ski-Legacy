// The railway stations as they are now (Dec 29 2026, the user: "make sure train stations are way better"): modelled
// houses, platform roof and platform furniture (public/models/rail/*.glb) in the places the old, built ones had. The
// exporter's hooks (resort_hooks.mjs) hand every station part through here: it is tagged as a placed model (slFit), and
// what has to be lettered in the game (names, timetables, track numbers, clocks) goes out as `signs`
// (native/src/world/rail_signs.cpp draws them).
// The models face +z (the track) in their own frame; a station house's frame has the track on -z: turned half round.
export function makeKit(THREE) {
  const TURN = new THREE.Matrix4().makeRotationY(Math.PI), RAISE = 0.09; // (the mountain platforms' paving over the built ones')
  const signs = [];
  // a blank board: c its middle, n the way it faces, w x h, in the modeller's frame (x along, y away from the track, z up)
  const S = (k, c, n, w, h = w, more = {}) => ({ k, c: [c[0], c[2], -c[1]], n: [n[0], n[2], -n[1]], w, h, ...more });
  const F = [0, -1, 0], B = [0, 1, 0], R = [1, 0, 0], L = [-1, 0, 0];
  const SIGNS = {
    station_village: [S('front', [0, 1.334, 5.305], F, 6.4, 1.05), S('case', [-1.943, 1.282, 1.928], F, 0.7, 1, { i: 0 }), S('case', [1.943, 1.282, 1.928], F, 0.7, 1, { i: 1 }),
      S('clock', [0, 5.991, 11.061], F, 1.1), S('clock', [1.009, 7, 11.061], R, 1.1), S('clock', [0, 8.009, 11.061], B, 1.1), S('clock', [-1.009, 7, 11.061], L, 1.1),
      S('clock', [8.107, 0.019, 4.442], L, 0.8), S('clock', [8.493, 0.019, 4.442], R, 0.8)],
    station_halt: [S('front', [0, -3.369, 2.825], F, 4.6, 0.75), S('front', [0, -3.23, 2.825], B, 4.6, 0.75), S('case', [-2.016, 1.47, 1.976], R, 1.2, 0.9, { i: 2 }),
      S('clock', [5.152, -2.4, 2.8], R, 0.6), S('clock', [4.848, -2.4, 2.8], L, 0.6), S('end', [-8.572, 3.2, 2.2], L, 1.7, 0.45), S('end', [8.865, 3.2, 2.2], R, 1.7, 0.45)],
    station_glacier: [S('front', [6.2, 8.892, 11.9], F, 4, 1), S('clock', [0, 0.934, 7.9], F, 0.8), S('departures', [-2.98, 3.954, 2.7], F, 2.94, 0.823)],
    platform_roof: [S('clock', [0.136, -2.9, 2.77], R, 0.744), S('clock', [-0.136, -2.9, 2.77], L, 0.744),
      S('departures', [-7.413, -2.9, 2.7], R, 1.418, 0.518), S('departures', [-7.587, -2.9, 2.7], L, 1.418, 0.518), S('departures', [7.587, -2.9, 2.7], R, 1.418, 0.518), S('departures', [7.413, -2.9, 2.7], L, 1.418, 0.518),
      S('track', [-11.933, -3.72, 2.893], R, 0.55), S('track', [-12.067, -3.72, 2.893], L, 0.55), S('track', [12.067, -3.72, 2.893], R, 0.55), S('track', [11.933, -3.72, 2.893], L, 0.55)],
    board: [S('name', [0, -0.09, 2.575], F, 3, 0.75), S('name', [0, 0.09, 2.575], B, 3, 0.75)],
    info: [S('case', [0, -0.13, 1.156], F, 0.7, 1, { i: 0 }), S('case', [0, 0.13, 1.156], B, 0.7, 1, { i: 1 }), S('info', [0, -0.081, 1.946], F, 0.266), S('info', [0, 0.081, 1.946], B, 0.266)],
    ticket: [S('screen', [-0.042, -0.314, 1.322], F, 0.34, 0.26)],
  };
  const LIT = new Set(['station_village', 'station_halt', 'station_glacier']);
  let ctx = null; // (the station being built: { id, name, alt, line, rows, track })
  const fitOf = (m) => m.toArray();
  /** o drawn as the model instead of what was built: fit (its own frame -> o's); the letters on it for the station at hand */
  function as(o, model, fit = new THREE.Matrix4(), more = {}) {
    for (const c of [...o.children]) c.userData.slInFit = false;
    o.userData.slFit = { model: 'rail/' + model, fit: fitOf(fit) };
    if (SIGNS[model]) o.userData.slSigns = { list: SIGNS[model], st: { ...ctx, ...more } };
    if (LIT.has(model)) { const l = new THREE.Object3D(); l.userData = { slInFit: true, slFit: { model: 'rail/' + model + '_lit', fit: fitOf(fit) } }; o.add(l); }
    return o;
  }
  /** (the exporter, where it writes the model down) its letters, in the world */
  function sign(o, W) {
    const q = o.userData.slSigns;
    if (!q) return;
    const n3 = new THREE.Matrix3().setFromMatrix4(W), r4 = (v) => Math.round(v * 1e4) / 1e4;
    for (const s of q.list) {
      const c = new THREE.Vector3(...s.c).applyMatrix4(W), n = new THREE.Vector3(...s.n).applyMatrix3(n3), k = n.length();
      n.divideScalar(k);
      signs.push({ k: s.k, c: [r4(c.x), r4(c.y), r4(c.z)], n: [r4(n.x), r4(n.y), r4(n.z)], w: r4(s.w * k), h: r4(s.h * k), ...(s.i !== undefined ? { i: s.i } : {}), ...q.st });
    }
  }
  const prop = (model, more) => as(new THREE.Object3D(), model, new THREE.Matrix4(), more);
  const box = (cols, o, hx, hz, top) => { o.updateMatrix(); const e = o.matrix.elements; cols.push({ x: o.position.x, z: o.position.z, hw: hx, hd: hz, rot: -Math.atan2(e[8], e[10]), ...(top ? { top: o.position.y + top } : {}) }); };
  const HOUSE = { valley: 'station_village', halt: 'station_halt', glacier: 'station_glacier' };
  const R_ = (x0, x1, z0, z1, top) => ({ cx: (x0 + x1) / 2, cz: (z0 + z1) / 2, hx: (x1 - x0) / 2, hz: (z1 - z0) / 2, ...(top !== undefined ? { top } : {}) });
  return {
    signs, sign,
    at(st) { ctx = st; },
    house: (g, kind) => as(g, HOUSE[kind], TURN),
    roof: (g, len, width) => as(g, 'platform_roof', new THREE.Matrix4().makeTranslation(0, 0, width).multiply(TURN)),
    /** the ground plans that changed (stationbuildings.js stationPlan): the halt with its open waiting room and its posts */
    plan(kind, apron) {
      if (kind !== 'halt') return null;
      // (x runs the other way in a house's frame: the closed house at +2.2 .. +9)
      return {
        floorY: 0.12,
        floors: [{ x0: -9.2, x1: 9.2, z0: apron, z1: 7 }],
        // (the closed house up to its front wall and the wood stacked at its gable; the open waiting room's walls; the posts;
        // its benches, stove, ski rack and table; beside it the skis' rail, two sledges, a barrel, the board and a stand)
        colliders: [R_(2.05, 8.5, 0.32, 7), R_(8.4, 9.0, 1.0, 7), R_(-9, 2.2, 6.75, 7), R_(-5.75, -5.25, 1.3, 7), ...[-8.6, -2.6, 2.6, 8.6].map((x) => R_(x - 0.16, x + 0.16, -0.46, -0.14)),
          R_(-5.2, 0.9, 5.85, 6.75, 0.55), R_(-5.28, -4.62, 1.05, 6.2, 0.55), R_(0.8, 2.2, 5.05, 6.75), R_(1.58, 2.05, 2.0, 5.05), R_(-1.9, -0.95, 4.3, 5.3, 0.86),
          R_(-9, -5.75, 6.1, 6.75), R_(-6.76, -6.24, 3.7, 5.36, 0.56), R_(-7.64, -7.12, 3.88, 5.54, 0.56), R_(-6.6, -5.96, 1.0, 1.64, 1.2), R_(-8.87, -7.35, 1.8, 2.73), R_(-8.62, -8.0, 3.14, 3.55)],
      };
    },
    /** no lamp of its own where the platform's roof hangs its own */
    underRoof: (st, off) => Math.abs(off) < (st.id === 'tal' ? 17 : st.halt ? 11 : 0),
    props(bench, lamp, up = RAISE) {
      const T = new THREE.Matrix4().makeTranslation(0, up, 0);
      return { bench: as(bench, 'bench', T.clone().multiply(TURN)), lamp: as(lamp, 'lamp', T) };
    },
    info: (g, up = RAISE) => as(g, 'info', new THREE.Matrix4().makeTranslation(0, up, 0)),
    board: (g, wM, up = 0) => as(g, 'board', new THREE.Matrix4().makeTranslation(0, up, 0).scale(new THREE.Vector3(1, 1, 1).multiplyScalar(Math.min(1.5, Math.max(1, wM / 3))))),
    /** the Express's furniture at (x, y, z), its front turned to yaw */
    put(grp, model, p, yaw, more) { const o = prop(model, more); o.position.set(p[0], p[1], p[2]); o.rotation.y = yaw; grp.add(o); return o; },
    /** what else stands on a station's platform: M the house's frame, y the paving's height in it; plus = -1: the platform over the way */
    extras(grp, cols, M, kind, y, plus = 1) {
      const add = (model, x, z, turn, hx, hz, top) => {
        const o = prop(model);
        o.applyMatrix4(M.clone().multiply(new THREE.Matrix4().makeTranslation(x, y, z)).multiply(new THREE.Matrix4().makeRotationY(Math.PI + turn)));
        grp.add(o); box(cols, o, hx, hz, top);
      };
      if (kind === 'valley' && plus > 0) {
        add('ticket', 11.4, -1.7, 0, 0.4, 0.33); add('bin', 9.9, -1.65, 0, 0.6, 0.29, 1.05); add('info', -11.4, -1.7, 0, 0.46, 0.14);
        add('grit', -12.9, -1.65, 0.05, 0.5, 0.36, 0.7); add('rack', -6.0, -1.72, 0, 1.2, 0.36); add('cart', 5.9, -0.15, 0.35, 0.9, 0.46, 0.8);
      } else if (kind === 'halt' && plus > 0) { add('ticket', 10.6, -1.7, 0, 0.4, 0.33); add('info', -10.8, -1.7, 0, 0.46, 0.14); }
      else { add('info', 11.4, -1.7, 0, 0.46, 0.14); add('bin', -11.4, -1.65, 0, 0.6, 0.29, 1.05); add('grit', 12.8, -1.65, -0.04, 0.5, 0.36, 0.7); }
    },
    shelter(grp, cols, p, yaw) {
      const o = this.put(grp, 'shelter', p, yaw), c = Math.cos(yaw), s = Math.sin(yaw), W = (x, z, hx, hz, top) => cols.push({ x: p[0] + c * x + s * z, z: p[2] - s * x + c * z, hw: hx, hd: hz, rot: -yaw, ...(top ? { top: p[1] + top } : {}) });
      W(0, -0.72, 2.1, 0.06); W(-2.08, 0, 0.06, 0.75); W(2.08, 0, 0.06, 0.75); W(0, -0.4, 1.9, 0.26, 0.5);
      return o;
    },
  };
}

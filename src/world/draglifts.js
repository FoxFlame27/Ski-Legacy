// Button lifts (Tellerlifte) with a short, very easy run beside each (the C++ version; user, Dec 25 2026: "a few for very
// beginners like on Brauneck: almost just a hill, but on a mountain, and the other pistes end there, or you take the lift
// where the seat is under your bum and you get dragged up on your skis"). Each lies by a mountain hut or a station where
// other runs end. The lift itself (rope, hangers, riding it) is native/src/world/drag_lifts.cpp.
//   b: the loading spot, a: which way is up (x, z), L: how long; hub: where the other runs end (a groomed way joins them)
import { world } from './world.js';
import { gradePistes } from './pistegrade.js';

const HILLS = [
  { name: 'Hirschalm-Tellerlift', run: 'Hirschwiese', b: [2722, 299], a: [0.26, 0.966], L: 152, side: -1, hub: [2930, 160] },
  { name: 'Murmel-Tellerlift', run: 'Murmelwiese', b: [3831, -21], a: [-1, 0], L: 152, side: 1, hub: [3868, 168] },
  { name: 'Gletscherzwerg-Tellerlift', run: 'Zwergerlhang', b: [3730, -3467], a: [0.866, -0.5], L: 152, side: 1, hub: [3752, -3560] },
  { name: 'Silber-Tellerlift', run: 'Zwergerlwiese', b: [-996, 36], a: [-0.866, 0.5], L: 152, side: 1, hub: [-1070, -20] },
];
// Short button lifts that only join one lift to the next, higher one (user, Dec 28 2026: "if there is another lift thats
// higher than the other one there should be a way to get there without taking your skis off"): from where you come out of
// the lower one (`from`) to the higher one's queue (`to`). Elsewhere the ground between them is level enough to skate.
const LINKS = [
  { name: 'Talwiesen-Tellerlift', b: [236, 1803], t: [226, 1640], side: 1, from: [215, 1825], to: [198, 1626] },      // Valley Gondola -> Valley Chair, Sonnenkopf Gondola
  { name: 'Gipfel-Zubringer', b: [3985, -4300], t: [3968, -4352], side: 1, from: [3973, -4292], to: [3950, -4359] },   // Gletscherjet, Firnfeld Chair -> Gipfelbahn
  { name: 'Firn-Zubringer', b: [3546, -3690], t: [3724, -3605], side: 1, from: [3530, -3685], to: [3761, -3603] },     // Firnboden Chair -> Firnfeld Chair
];
// A few more of them (user, Dec 31 2026: "there should be a few more button lifts also, a few like directly very close to
// Legacy Village"): three at the village's own edge, the others beside stations where people arrive anyway. They are laid
// out last of all, round the finished roads and railways (expressground.js): every run, lift, road, track and race before
// them stays what it was.
//   hub: where people come from; in: where the groomed way from there meets the queue (u along the lift, v across it);
//   from: that way goes on to there, on the ground as it is; sign: where the run's signpost stands (resortdressing.js),
//   kept clear of trees; natural: the ground is a hill already, only the two stations are levelled (the others are graded as
//   the runs are)
const MORE_HILLS = [
  { name: 'Enzian-Tellerlift', run: 'Enzianwiese', b: [166, -94], a: [0.326, -0.946], L: 112, side: -1, hub: [130, -96], sign: [234, -212] },
  { name: 'Oberdorf-Tellerlift', run: 'Dorfwiese', b: [-222, -16], a: [-0.574, -0.819], L: 112, side: 1, hub: [-209, -8], sign: [-317, -106], natural: true },
  { name: 'Sonnbichl-Tellerlift', run: 'Sonnbichl', b: [-242, 146], a: [-0.999, 0.052], L: 128, side: -1, hub: [-166, 115], from: [-152, 100], sign: [-390, 132] },
  { name: 'Chalet-Tellerlift', run: 'Chaletwiese', b: [356, 1186], a: [-0.208, -0.978], L: 112, side: -1, hub: [360, 1211] },
  { name: 'Tannen-Tellerlift', run: 'Tannenwiese', b: [290, 1567], a: [0.530, -0.848], L: 116, side: 1, hub: [347, 1586], in: [-13, 1] },
  { name: 'Talboden-Tellerlift', run: 'Talbodenwiese', b: [250, 4251], a: [0.643, -0.766], L: 144, side: 1, hub: [212, 4252] },
];
const LIFT_OFF = 10, RUN_OFF = 11, RUN_HW = 13; // m either side of the hill's middle

export function buildDragLifts({ layout, addPiste }) {
  layout.drags = [];
  const hill = (h, n, end) => { // (end: where its run comes out: u along the lift, how far beside it)
    const l = Math.hypot(h.a[0], h.a[1]), ux = h.a[0] / l, uz = h.a[1] / l, vx = -uz * h.side, vz = ux * h.side;
    const at = (u, v) => [h.b[0] + ux * u + vx * v, h.b[1] + uz * u + vz * v];
    const b = at(0, -LIFT_OFF), t = at(h.L, -LIFT_OFF);
    // level ground to queue on and to let go on, a smooth track between them (natural: the queue as low as the run's foot)
    const foot = h.natural ? [[end[0], end[1] - LIFT_OFF], [2, 4], [8, 8], [14, RUN_OFF]] : [];
    const y0 = Math.min(world.height(b[0], b[1]), ...foot.map((p) => world.height(...at(...p)))), y1 = world.height(t[0], t[1]);
    world.addPad({ x: b[0] - ux * 4, z: b[1] - uz * 4, r: 9, blend: 16, h: y0 }); world.addPad({ x: t[0] + ux * 5, z: t[1] + uz * 5, r: 8, blend: 16, h: y1 });
    // the run: off the top of the lift in a bend, two easy swings, out beside the queue
    const pts = [];
    for (let k = 0; k <= n; k++) {
      const q = k / n, u = h.L + 6 - (h.L + 6 - end[0]) * q, e = Math.min(1, Math.min(q, 1 - q) * 5), o = q < 0.5 ? 5 : end[1];
      pts.push(at(u, -LIFT_OFF + o + (RUN_OFF + LIFT_OFF - o) * e * e * (3 - 2 * e) + Math.sin(q * Math.PI * 3) * 3.5 * e));
    }
    const piste = addPiste(h.run, 0, pts, { hw: RUN_HW });
    world.addCorridor([at(-8, -LIFT_OFF), at(h.L + 8, -LIFT_OFF)], 4.6, 'piste');
    world.addCorridor([...(h.from ? [h.from] : []), h.hub, at(...(h.in || [-4, RUN_OFF - 6]))], 7, 'piste');
    if (h.sign) world.addCorridor([[h.sign[0] - 0.05, h.sign[1]], [h.sign[0] + 0.05, h.sign[1]]], 2, 'lift');
    layout.drags.push({ name: h.name, run: layout.pistes.indexOf(piste), b, t, side: h.side });
    return { at, piste };
  };
  for (const h of HILLS) hill(h, 40, [-4, 5]);
  for (const h of LINKS) {
    const L = Math.hypot(h.t[0] - h.b[0], h.t[1] - h.b[1]), ux = (h.t[0] - h.b[0]) / L, uz = (h.t[1] - h.b[1]) / L;
    const at = (u) => [h.b[0] + ux * u, h.b[1] + uz * u];
    const y0 = world.height(h.b[0], h.b[1]), y1 = world.height(h.t[0], h.t[1]);
    world.addPad({ x: at(-4)[0], z: at(-4)[1], r: 7, blend: 14, h: y0 }); world.addPad({ x: at(L + 5)[0], z: at(L + 5)[1], r: 7, blend: 14, h: y1 });
    world.addCorridor([h.from, at(-6)], 5, 'piste');
    world.addCorridor([at(-8), at(L + 8)], 4.6, 'piste');
    world.addCorridor([at(L + 6), h.to], 6, 'piste');
    layout.drags.push({ name: h.name, run: -1, b: h.b, t: h.t, side: h.side });
  }
  layout.lastHills = () => {
    const R = globalThis.SL_RELIEF;
    if (R) { R.hold = true; world.clearMeshCache(); } // (laid out on the ground everything else was laid out on)
    for (const h of MORE_HILLS) {
      // (pieces over 5 m long: the village's terraces keep off such ways, village_layout.mjs; out past the station's hut, boards and
      // nets: nobody skis into them, and the skiers of the game have a free way round to the queue)
      const { at, piste } = hill(h, Math.floor((h.L + 14) / 5.2), [-8, 12]);
      if (!h.natural) { // graded like every other run (layout.js gradeRuns), its way in an even ramp, both under the roads' own banks
        const way = Array.from({ length: 9 }, (_, k) => at(...(h.in || [-4, RUN_OFF - 6])).map((v, c) => v + (h.hub[c] - v) * k / 8));
        const cut = gradePistes([{ pts: piste.pts, w: RUN_HW, diff: 0, name: h.run }, { pts: way, w: 5, bank: 10, diff: 0 }]);
        world.addCut(cut); world.cuts.pop(); world.cuts.splice(world.cuts.findIndex((c) => c.id === 'piste-grade') + 1, 0, cut);
        cut.apply(...at(0, 0), 0); // (fitted now)
      }
      if (R) keepGround(R, at, h.L);
    }
    if (R) { R.hold = false; world.clearMeshCache(); }
  };
}
// The worn mountains (native/tools/alps_dem.mjs) keep off these hills as they do off every other run: each lies on the ground it
// was laid out on, and they come back over the 40 m round it (R.w: how far the next such ground is, in 0.25 m steps).
function keepGround(R, at, L) {
  const o = at(0, 0), a = at(1, 0), b = at(0, 1), m = at(L / 2, 6), k = (v) => Math.round((v - R.x0) / R.cell), n = 14;
  for (let j = k(m[1]) - n; j <= k(m[1]) + n; j++) for (let i = k(m[0]) - n; i <= k(m[0]) + n; i++) {
    const x = R.x0 + i * R.cell - o[0], z = R.x0 + j * R.cell - o[1], u = x * (a[0] - o[0]) + z * (a[1] - o[1]), v = x * (b[0] - o[0]) + z * (b[1] - o[1]);
    const d = Math.hypot(Math.max(-14 - u, u - L - 16, 0), Math.max(-18 - v, v - 30, 0)) - R.cell * 1.5;
    R.w[j * R.n + i] = Math.min(R.w[j * R.n + i], Math.max(0, d) * 4);
  }
}

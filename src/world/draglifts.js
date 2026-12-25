// Button lifts (Tellerlifte) with a short, very easy run beside each (the C++ version; user, Dec 25 2026: "a few for very
// beginners like on Brauneck: almost just a hill, but on a mountain, and the other pistes end there, or you take the lift
// where the seat is under your bum and you get dragged up on your skis"). Each lies by a mountain hut or a station where
// other runs end. The lift itself (rope, hangers, riding it) is native/src/world/drag_lifts.cpp.
//   b: the loading spot, a: which way is up (x, z), L: how long; hub: where the other runs end (a groomed way joins them)
import { world } from './world.js';

const HILLS = [
  { name: 'Hirschalm-Tellerlift', run: 'Hirschwiese', b: [2722, 299], a: [0.26, 0.966], L: 152, side: -1, hub: [2930, 160] },
  { name: 'Murmel-Tellerlift', run: 'Murmelwiese', b: [3831, -21], a: [-1, 0], L: 152, side: 1, hub: [3868, 168] },
  { name: 'Gletscherzwerg-Tellerlift', run: 'Zwergerlhang', b: [3730, -3467], a: [0.866, -0.5], L: 152, side: 1, hub: [3752, -3560] },
  { name: 'Silber-Tellerlift', run: 'Zwergerlwiese', b: [-996, 36], a: [-0.866, 0.5], L: 152, side: 1, hub: [-1070, -20] },
];
const LIFT_OFF = 10, RUN_OFF = 11, RUN_HW = 13; // m either side of the hill's middle

export function buildDragLifts({ layout, addPiste }) {
  layout.drags = [];
  for (const h of HILLS) {
    const l = Math.hypot(h.a[0], h.a[1]), ux = h.a[0] / l, uz = h.a[1] / l, vx = -uz * h.side, vz = ux * h.side;
    const at = (u, v) => [h.b[0] + ux * u + vx * v, h.b[1] + uz * u + vz * v];
    const b = at(0, -LIFT_OFF), t = at(h.L, -LIFT_OFF);
    // level ground to queue on and to let go on, a smooth track between them
    const y0 = world.height(b[0], b[1]), y1 = world.height(t[0], t[1]);
    world.addPad({ x: b[0] - ux * 4, z: b[1] - uz * 4, r: 9, blend: 16, h: y0 }); world.addPad({ x: t[0] + ux * 5, z: t[1] + uz * 5, r: 8, blend: 16, h: y1 });
    // the run: off the top of the lift in a bend, two easy swings, out beside the queue
    const pts = [];
    for (let k = 0; k <= 40; k++) {
      const q = k / 40, u = h.L + 6 - (h.L + 10) * q, e = Math.min(1, Math.min(q, 1 - q) * 5);
      pts.push(at(u, -LIFT_OFF + 5 + (RUN_OFF + LIFT_OFF - 5) * e * e * (3 - 2 * e) + Math.sin(q * Math.PI * 3) * 3.5 * e));
    }
    const piste = addPiste(h.run, 0, pts, { hw: RUN_HW });
    world.addCorridor([at(-8, -LIFT_OFF), at(h.L + 8, -LIFT_OFF)], 4.6, 'piste');
    world.addCorridor([h.hub, at(-4, RUN_OFF - 6)], 7, 'piste');
    layout.drags.push({ name: h.name, run: layout.pistes.indexOf(piste), b, t, side: h.side });
  }
}

// lines.mjs <outdir>: every line and place that has to keep its ground when the massifs are grown (keep.py), as
// lines.json: runs, lifts, roads, railways, pads. Run it again whenever a road or a run is moved.
import fs from 'node:fs';
globalThis.SL_FOREST_RUNS = true; await import('../alps_dem.mjs');
globalThis.localStorage ??= { getItem: () => null, setItem() {}, removeItem() {} };
const O = process.argv[2], R = '../../../src/', t0 = Date.now(), log = (...a) => console.log(((Date.now() - t0) / 1000).toFixed(1), ...a);
const L = await import(R + 'world/layout.js'), S = await import(R + 'world/secrets.js'), { world } = await import(R + 'world/world.js');
L.initLayout(); log('layout');
S.initSecrets(); L.planPisteFences();
const RD = await import(R + 'game/bus/roads.js'); RD.planBusRoads(L.layout.busStops); log('roads');
const F = await import(R + 'modes/parkour/freeworld.js'); F.registerFreeWorldCourses();
(await import(R + 'world/expressscenery.js')).planExpressScenery(F.freeCourses());
(await import(R + 'world/expressground.js')).buildExpressGround(F.freeCourses()); log('express');
const seg = new Set(); for (const a of world.corridorGrid.values()) for (const s of a) seg.add(s);
const { RAIL } = await import(R + 'world/railroute.js'), { EXPRESS } = await import(R + 'world/expressroute.js');
const line = o => { const r = []; for (let i = 0; i < o.n; i += 4) r.push([o.X[i], o.Z[i], o.Y ? o.Y[i] : null, o.S ? o.S[i] : i * 2]); return r; };
const J = { corr: [...seg].map(s => [s.ax, s.az, s.bx, s.bz, s.w, s.kind]), pads: world.pads.map(p => [p.x, p.z, p.r, p.blend]),
  roads: RD.busRoads.roads.map(line), rail: line(RAIL), railTun: RAIL.tunnels.map(t => [t.s0, t.s1]),
  ex: line(EXPRESS), exTun: EXPRESS.tunnels.map(t => [t.s0, t.s1]) };
fs.writeFileSync(O + '/lines.json', JSON.stringify(J)); log('lines', J.corr.length, 'pads', J.pads.length, 'roads', J.roads.length);

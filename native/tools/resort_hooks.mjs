// Node module loader hooks for export_resort.mjs: small source patches applied while the game's own modules load, so
// the exporter can tell which GLB (and which fit) every mesh in the built scene came from, and which materials glow
// at night. Nothing here changes what the game builds; it only tags it.
const PATCHES = [
  {
    // (the full-detail models, their interiors, of the car you drive: which cars have one, for export_net.mjs)
    file: '/src/game/drive.js',
    edits: [['const FULL = { car_audi_rs6', 'export const FULL = { car_audi_rs6']],
  },
  {
    // (the showroom's cars: which stand where, for export_rooms.mjs)
    file: '/src/game/carrental.js',
    edits: [['const DISPLAY = [[', 'export const DISPLAY = [['], ['const UPPER = [[', 'export const UPPER = [[']],
  },
  {
    // (the rooms' soft reflections are a PMREM render: none in Node; export_rooms.mjs)
    file: '/src/engine/roomenv.js',
    edits: [['export function roomEnvironment(renderer, sigma) {', 'export function roomEnvironment(renderer, sigma) { if (!renderer) return null;']],
  },
  {
    file: '/src/core/assets.js',
    edits: [
      // models come from the exporter's Node GLB loader (geometry + material slots, no textures)
      ['export function loadGLB(name, onProgress) {', 'export function loadGLB(name, onProgress) { if (globalThis.__slLoadGLB) return globalThis.__slLoadGLB(name);'],
      // fitModel: tag the group with its model and fit matrix (model space -> group space)
      ['  g.userData.size = box.getSize(new THREE.Vector3());\n  return g;\n}',
        '  g.userData.size = box.getSize(new THREE.Vector3());\n  m.updateMatrix();\n  g.userData.slFit = { model: gltf.modelName, fit: m.matrix.toArray() };\n  return g;\n}'],
      // bakeGeometry: tag the baked geometry with its model and fit (model space -> geometry space)
      ['export function bakeGeometry(gltf, opts) {', 'export function bakeGeometry(gltf, opts) { const r = __bake0(gltf, opts); globalThis.__slTagBake?.(gltf, opts, r); return r; }\nfunction __bake0(gltf, opts) {'],
    ],
  },
  {
    file: '/src/world/village.js',
    edits: [
      ['    const m = o.material.clone();\n    m.onBeforeCompile', '    const m = o.material.clone();\n    m.userData.slGlow = strength;\n    m.onBeforeCompile'],
      // the trail map on the notice board: its canvas replayed exactly (the relief's pixels, dashes, caps, its fonts),
      // and its face (a child of the fitted board) captured with it
      ["    const W = 2048, H = 1270; // (the panel's 1.61 : 1)\n    const c = document.createElement('canvas');\n    c.width = W; c.height = H;",
        "    const W = 2048, H = 1270; // (the panel's 1.61 : 1)\n    const c = document.createElement('canvas');\n    c.width = W; c.height = H; c.slExact = true;"],
      ['    board.add(face);', '    face.userData.slInFit = true;\n    board.add(face);'],
    ],
  },
  {
    file: '/src/world/gondolastation.js',
    edits: [
      ['export function buildGondolaStation(o) {', 'export function buildGondolaStation(o) { const r = __gst0(o); globalThis.__slStation?.("end", o, r); return r; }\nfunction __gst0(o) {'],
      ['export function buildGondolaMidStation(o) {', 'export function buildGondolaMidStation(o) { const r = __gmid0(o); globalThis.__slStation?.("mid", o, r); return r; }\nfunction __gmid0(o) {'],
    ],
  },
  {
    // (Dec 29 2026: the stations' houses, roofs and furniture are models: rail_station_kit.mjs; the built ones only say where)
    file: '/src/world/railstations.js',
    edits: [
      ["    const rec = { id: st.id, name: st.name, s: mid, alt: Math.round(ALT0 + railAt(mid, _f).y), side };",
        "    const rec = { id: st.id, name: st.name, s: mid, alt: Math.round(ALT0 + railAt(mid, _f).y), side };\n    globalThis.__slKit?.at({ st: st.id, name: st.name, alt: rec.alt, line: 'rail', track: 1, rows: departuresFor(st.id).rows });"],
      ['      rec.house = { x: c.x, z: c.z, r: Math.max(sz.x, sz.z) / 2 + 2 };\n', "      rec.house = { x: c.x, z: c.z, r: Math.max(sz.x, sz.z) / 2 + 2 };\n      globalThis.__slKit?.extras(group, colliders, m.clone().setPosition(bld.position), big ? 'valley' : 'halt', 0.11);\n"],
      ['      const tt = timetableBoard(st.name, st.id);', '      const tt = globalThis.__slKit ? globalThis.__slKit.info(timetableBoard(st.name, st.id), st.underground ? 0 : undefined) : timetableBoard(st.name, st.id);'],
      ['      const { bench, lamp } = platformProps(M.paint, M.wood, lampMat);', '      const { bench, lamp } = globalThis.__slKit ? globalThis.__slKit.props(...Object.values(platformProps(M.paint, M.wood, lampMat)), st.underground ? 0 : undefined) : platformProps(M.paint, M.wood, lampMat);'],
      ['      const LP = MESHY_STATIONS ? lampParts(models) : false,', '      const LP = MESHY_STATIONS && !globalThis.__slKit ? lampParts(models) : false,'],
      ['        const lp = besideLine(s + 12, side * 5.3);\n', '        const lp = besideLine(s + 12, side * 5.3);\n        if (globalThis.__slKit?.underRoof(st, s + 12 - mid)) continue;\n'],
      ['l.position.set(lp.x, lp.y + 0.06, lp.z); group.add(l); }', 'l.position.set(lp.x, lp.y + 0.06, lp.z); { const q = besideLine(s + 12, 0); l.lookAt(q.x, lp.y + 0.06, q.z); } group.add(l); }'],
      ['function nameSign(nb, wM, o, yaw, colliders, { bottom = 2.3 } = {}) {', 'function nameSign(nb, wM, o, yaw, colliders, q = {}) { const g = __ns0(nb, wM, o, yaw, colliders, q); return globalThis.__slKit ? globalThis.__slKit.board(g, wM, 0.05) : g; }\nfunction __ns0(nb, wM, o, yaw, colliders, { bottom = 2.3 } = {}) {'],
    ],
  },
  {
    file: '/src/world/expressstations.js',
    edits: [
      // (the platforms themselves: world/platforms.cpp)
      ['  add(conc, M.concrete, false);', '  { const c = add(conc, M.concrete, false); if (c && globalThis.__slKit) c.userData.slSkip = true; }'],
      ['const HOUSE_LAT = 10.3; ', 'const HOUSE_LAT = 9.9; '],
      ['const HOUSE_Y = -0.12;', 'const HOUSE_Y = 0.13;'],
      ['const CAN_LEN = 36, CAN_W = 4.4;', 'const CAN_LEN = 30, CAN_W = 4.4;'],
      // the roof's columns: at the big station on both platforms, at the races on the one over the way (the halt has its own)
      ['    for (let u = -CAN_LEN / 2; u <= CAN_LEN / 2 + 0.01; u += 6) colliders.push({ ...at(u, st.side * (HOUSE_LAT - 0.3)), r: 0.16 });',
        '    for (const sd of [-1, 1]) if (sd !== st.side || rec.lay.house?.kind === "valley") for (let u = -CAN_LEN / 2; u <= CAN_LEN / 2 + 0.01; u += 6) colliders.push({ ...at(u, sd * (HOUSE_LAT - 0.3)), r: 0.16 });\n    rec.cols = colliders;'],
      ['  const LG = lampGeo();', `  const K = globalThis.__slKit, here = { st: rec.id, name: rec.name, line: 'express', track: 1, rows: [...(layout.express?.stations || []).filter((o) => o.id !== rec.id).slice(0, 3).map((o) => [o.name, EXPRESS_NAME, '']), ['Next train', EXPRESS_NAME, '']] };
  K?.at(here);
  if (K) for (const l of rec.lay.lamps) { const o = K.put(grp, 'lamp', F.P(l.u, l.lat, PLAT_Y), faceLat(rec.heading, -l.sd)); if (l.c && !l.c.breakable) breakables.add(l.c, [o], { h: 4.2, loud: 0.7, lamp: true }); }
  const LG = K ? {} : lampGeo();`],
      ['    const can = stationCanopy(CAN_LEN, CAN_W);\n    const cp = F.P(0, side * (HOUSE_LAT - CAN_W), PLAT_Y);\n    can.position.set(cp[0], cp[1], cp[2]);\n    can.quaternion.setFromRotationMatrix(basis);\n    grp.add(can);',
        `    for (const sd of K ? [side, -side] : [side]) {
      if (K && sd === side && H?.kind !== 'valley') continue;
      K?.at({ ...here, track: sd === side ? 1 : 2 });
      const can = stationCanopy(CAN_LEN, CAN_W), cp = F.P(0, sd * (HOUSE_LAT - CAN_W), K ? HOUSE_Y : PLAT_Y);
      can.position.set(cp[0], cp[1], cp[2]);
      can.quaternion.setFromRotationMatrix(new THREE.Matrix4().makeBasis(new THREE.Vector3(F.dx * sd, 0, F.dz * sd), new THREE.Vector3(0, 1, 0), new THREE.Vector3(F.rx * sd, 0, F.rz * sd)));
      grp.add(can);
      if (K) {
        const M_ = new THREE.Matrix4().makeBasis(new THREE.Vector3(F.dx * sd, 0, F.dz * sd), new THREE.Vector3(0, 1, 0), new THREE.Vector3(F.rx * sd, 0, F.rz * sd)).setPosition(...F.P(0, sd * HOUSE_LAT, HOUSE_Y));
        grp.userData.colliders ??= [];
        K.extras(grp, grp.userData.colliders, M_, H?.kind || 'halt', 0.12, sd === side ? 1 : -1);
      }
    }
    if (K) {
      grp.userData.colliders ??= [];
      if (H?.kind !== 'valley') { K.at(here); K.extras(grp, grp.userData.colliders, basis.clone().setPosition(...F.P(0, side * HOUSE_LAT, HOUSE_Y)), 'halt', 0.12, 1); }
      for (const sd of [-1, 1]) for (const u of [-76, 76]) K.shelter(grp, grp.userData.colliders, F.P(u, sd * 7.85, PLAT_Y), faceLat(rec.heading, -sd));
      K.at(here);
    }`],
      ['function boardMesh(name, wM, mats, opts) { return signMesh(nameTex(name), wM, mats, opts); }', 'function boardMesh(name, wM, mats, opts) { const g = signMesh(nameTex(name), wM, mats, opts); return globalThis.__slKit ? globalThis.__slKit.board(g, wM) : g; }'],
      ['  if (P.bench) {', "  if (K) for (const b of rec.lay.benches) K.put(grp, 'bench', F.P(b.u, b.lat, PLAT_Y), faceLat(rec.heading, -b.sd));\n  else if (P.bench) {"],
    ],
  },
  {
    file: '/src/world/stationbuildings.js',
    edits: [
      // the day / night factors of the lit materials (windows, lamps, signs)
      ['function nightScaled(m, day, night, key) {', 'function nightScaled(m, day, night, key) {\n  m.userData.slNight = [day, night];'],
      // the buildings and canopies are captured (railway platforms and track are a later phase)
      ['export function stationBuilding(kind, { plinth = 5, apron = -1.2, departures = null, name = null } = {}) {',
        'export function stationBuilding(kind, o = {}) { const g = __sb0(kind, o); g.userData.slRail = true; return globalThis.__slKit ? globalThis.__slKit.house(g, kind) : g; }\nfunction __sb0(kind, { plinth = 5, apron = -1.2, departures = null, name = null } = {}) {'],
      ['export function stationCanopy(len, width, { platform = 1 } = {}) {',
        'export function stationCanopy(len, width, o = {}) { const g = __sc0(len, width, o); g.userData.slRail = true; return globalThis.__slKit ? globalThis.__slKit.roof(g, len, width) : g; }\nfunction __sc0(len, width, { platform = 1 } = {}) {'],
      ['export function stationPlan(kind, { apron = -1.2 } = {}) {', 'export function stationPlan(kind, { apron = -1.2 } = {}) {\n  { const q = globalThis.__slKit?.plan(kind, apron); if (q) return q; }'],
      // its colliders and walkable paving go to the exporter
      ['export function registerStation(plan, origin, az, colliders, { zOff = 0 } = {}) {',
        'export function registerStation(plan, origin, az, colliders, o = {}) { return globalThis.__slRegStation ? globalThis.__slRegStation(() => __rs0(plan, origin, az, globalThis.__slRailCols, o)) : __rs0(plan, origin, az, colliders, o); }\nfunction __rs0(plan, origin, az, colliders, { zOff = 0 } = {}) {'],
    ],
  },
  {
    // the helipad's deck (heli/pad.js padTexture) paints its concrete and the snow blown onto its rim pixel by pixel
    // (a noise canvas scaled up, getImageData / putImageData): the recorder has no pixels, so the same picture in
    // drawing commands: the concrete's mean grey under the grain it speckles on, the snow as rings thickening to the rim
    file: '/src/game/heli/pad.js',
    edits: [
      ['  g.imageSmoothingEnabled = true;\n  g.drawImage(n, 0, 0, S, S);', "  g.imageSmoothingEnabled = true;\n  g.fillStyle = 'rgb(112,117,123)'; g.fillRect(0, 0, S, S);"],
      ['  g.putImageData(snow, 0, 0);\n', "  for (let k = 0; k < 16; k++) { const rr = 0.83 + ((k + 0.5) * 0.17) / 16, cv = ((rr - 0.83) / 0.17) * 0.85; g.strokeStyle = 'rgba(240,245,252,' + (cv * cv * 0.87).toFixed(3) + ')'; g.lineWidth = (h * 0.17) / 16 + 1; g.beginPath(); g.arc(h, h, rr * h, 0, Math.PI * 2); g.stroke(); }\n"],
    ],
  },
  {
    // the ward's BESUCHSZEIT board (hospitalroom.js board): its cream paper is a gradient fill, which the recorded
    // canvas has no pixels for: the gradient's middle as a plain fill
    file: '/src/game/hospitalroom.js',
    edits: [
      ["      const bg = g.createLinearGradient(0, 0, w, h); bg.addColorStop(0, '#f8f6f0'); bg.addColorStop(1, '#ece8de');\n      g.fillStyle = bg; g.fillRect(0, 0, w, h);",
        "      g.fillStyle = '#f2efe7'; g.fillRect(0, 0, w, h);"],
    ],
  },
];

export async function load(url, context, nextLoad) {
  // (stylesheets the UI modules import: nothing in Node)
  if (/\.(css|svg|png|jpe?g|webp)(\?.*)?$/.test(url)) return { format: 'module', source: 'export default "";', shortCircuit: true };
  const r = await nextLoad(url, context);
  const p = PATCHES.find((q) => url.endsWith(q.file));
  if (!p) return r;
  let src = String(r.source).replace(/\r\n/g, "\n"); // (a Windows checkout has CRLF line endings: the anchors are written with \n)
  for (const [a, b] of p.edits) {
    if (!src.includes(a)) throw new Error(`resort_hooks: patch anchor not found in ${p.file}: ${a.slice(0, 60)}`);
    src = src.replace(a, b);
  }
  return { ...r, source: src, shortCircuit: true };
}

// The mountains round the resort and along the valley's far end: real ones (user, Dec 25 2026: "look up how real mountains
// look in the distance"). alps_dem.bin.gz holds the Karwendel's main chain and twelve summits of the Alps, set in the
// resort's own places (32 m grid, decimetres), made from the Copernicus DEM GLO-30:
//   (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018, provided under COPERNICUS by the European
//   Union and ESA; all rights reserved.
// Importing this file switches the C++ version's own terrain on for src/world/world.js (demHeight there and in world.cpp).
import fs from 'node:fs';
import zlib from 'node:zlib';
const b = zlib.gunzipSync(fs.readFileSync(new URL('./alps_dem.bin.gz', import.meta.url)));
const nx = b.readInt32LE(4), nz = b.readInt32LE(8), x0 = b.readFloatLE(16), z0 = b.readFloatLE(20), cell = b.readFloatLE(24);
const v = new Uint16Array(nx * nz);
for (let i = 0; i < v.length; i++) v[i] = b.readUInt16LE(28 + i * 2);
export const DEM = { nx, nz, x0, z0, cell, v };
globalThis.SL_ALPS = true;
globalThis.SL_DEM = DEM;

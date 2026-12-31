// The terrain: a line-by-line port of terrain.js createTerrainMaterial (its onBeforeCompile chunks: wind-sculpted
// snow relief picked by the pixel footprint, sastrugi, grain at several scales, groomer corduroy and lanes, scraped
// ice, km-scale variation, triplanar rock with strata / cracks / buttresses and snow held on its relief, couloirs,
// cliff-band ledges, far forests, the sky-blue shade, subsurface terminator, forward-scattering sheen and the ice
// glints, all gated by the same TERRAIN_DETAIL / TERRAIN_FX tiers), plus what the native renderer adds on top:
//  - high-resolution tiling snow and rock maps baked at start-up (2048 px, mip-mapped, maximum anisotropy): crisp
//    snow crystals and grain right under the skis, a rock surface with real height
//  - height-blended snow / rock edges (snow fills the rock's hollows first) and triplanar rock maps on cliffs
//  - the snow trail map (world/snowtrails): ski grooves, boot prints, snowmobile and tyre tracks pressed into the
//    snow (normals, parallax, compressed blue-grey snow in the grooves, their own shadow in low sun)
#pragma once

namespace sl::shaders {

inline const char* kTerrainVS = R"GLSL(
layout(location = 0) in vec3 aPos;      // local to the node
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aData;     // forest, groomed, piste dir xz (length 4 + lateral / 50)
layout(location = 3) in vec2 aMacro;    // large-scale slope without the cliff bands (terrain.js aMacro); y: a run or its bank (snow, however steep)
uniform vec3 uOrigin;                   // node origin relative to the camera
uniform vec3 uHi;                       // (the ground itself: its corners are places in the world. A round place near the camera, taken off them first: exact)
out vec3 vRel;
out vec3 vNormal;
out vec4 vData;
out float vMacro;
out float vMade;
void main() {
  vec3 rel = (aPos - uHi) + uOrigin;
  vRel = rel;
  vNormal = aNormal;
  vData = aData * vec4(1.0, 1.0, 8.0, 8.0);   // (engine/vertex_pack.h packGround)
  vMacro = aMacro.x; vMade = aMacro.y;
  gl_Position = uViewProj * vec4(rel, 1.0);
}
)GLSL";

inline const char* kTerrainFS = R"GLSL(
in vec3 vRel;
in vec3 vNormal;
in vec4 vData;
in float vMacro;
in float vMade;
out vec4 oColor;
uniform sampler2D uNoise;     // R fbm, GB its gradient, A a second fbm (terrain.js makeNoiseTexture), 8 units / tile
uniform sampler2D uSnowTex;   // baked snow detail: RG normal slope, B height, A crystal / grain mask (1.6 m tile)
uniform sampler2D uRockTex;   // baked rock: RG normal slope, B height, A albedo variation (4 m tile)
uniform sampler2D uTrailMap;  // world/snowtrails: R groove depth, G berm, B packed snow, A freshness
uniform sampler2D uTracks;    // the day's skiers on the runs (Renderer::bakeTracks): RG slope, B groove, A scraped snow; 32 m, u down the run
#ifndef TERRAIN_DETAIL
#define TERRAIN_DETAIL 1
#endif
#define TERRAIN_FX SL_FX
vec3 vWPos;
vec4 nTex(vec2 p) { return texture(uNoise, p * 0.125); }
vec4 nTexL(vec2 p, float lod) { return textureLod(uNoise, p * 0.125, lod); }
vec4 nTexG(vec2 p, vec2 gx, vec2 gy) { return textureGrad(uNoise, p * 0.125, gx * 0.125, gy * 0.125); }
vec3 tDx, tDy;
float fbm3(vec2 p) { return nTex(p).r; }
float fbmB(vec2 p) { return nTex(p).a; }
vec2 ngrad(vec2 p) { return (nTex(p).gb - 0.5) * 6.0; }
vec3 triW(vec3 n) { vec3 w = pow(abs(n), vec3(4.0)); return w / (w.x + w.y + w.z); }
float triFbm(vec3 p, vec3 w, float s) { return fbm3(p.zy * s) * w.x + fbm3(p.xz * s) * w.y + fbm3(p.xy * s) * w.z; }
float triFbmB(vec3 p, vec3 w, float s) { return fbmB(p.zy * s) * w.x + fbmB(p.xz * s) * w.y + fbmB(p.xy * s) * w.z; }
vec4 triTex(vec3 p, vec3 w, float s) { return nTex(p.zy * s) * w.x + nTex(p.xz * s) * w.y + nTex(p.xy * s) * w.z; }
vec3 triGrad(vec3 p, vec3 w, float s) {
  vec2 gx = ngrad(p.zy * s), gy = ngrad(p.xz * s), gz = ngrad(p.xy * s);
  return vec3(0.0, -gx.y, -gx.x) * w.x + vec3(-gy.x, 0.0, -gy.y) * w.y + vec3(-gz.x, -gz.y, 0.0) * w.z;
}
vec2 ngradL(vec2 p, float lod) { return (textureLod(uNoise, p * 0.125, lod).gb - 0.5) * 6.0; }
vec3 triGradL(vec3 p, vec3 w, float s, float lod) {
  vec2 gx = ngradL(p.zy * s, lod), gy = ngradL(p.xz * s, lod), gz = ngradL(p.xy * s, lod);
  return vec3(0.0, -gx.y, -gx.x) * w.x + vec3(-gy.x, 0.0, -gy.y) * w.y + vec3(-gz.x, -gz.y, 0.0) * w.z;
}
// (native) the baked rock map, triplanar: world-space normal offset, height (x) and albedo variation (y)
void rockTri(vec3 P, vec3 w, out vec3 nrm, out vec2 ha) {
  vec4 a = texture(uRockTex, P.zy, uMisc3.x), b = texture(uRockTex, P.xz, uMisc3.x), c = texture(uRockTex, P.xy, uMisc3.x);
  vec2 ga = a.rg - 0.5, gb = b.rg - 0.5, gc = c.rg - 0.5;
  nrm = vec3(0.0, ga.y, ga.x) * w.x + vec3(gb.x, 0.0, gb.y) * w.y + vec3(gc.x, gc.y, 0.0) * w.z;
  ha = a.ba * w.x + b.ba * w.y + c.ba * w.z;
}
float glint(vec2 p, float px, vec3 n, vec3 H) {
  if (px > 0.7) return 0.0;
  ivec2 c = ivec2(floor(p));
  float h1 = tHash(c), h2 = tHash(c + ivec2(7, 113)), h3 = tHash(c + ivec2(151, 29)), h4 = tHash(c + ivec2(37, 211));
  // (each crystal's own tilt, wide: as the eye moves others line up with the sun and the snow shimmers)
  vec3 facet = normalize(n + vec3(h1 - 0.5, 0.0, h2 - 0.5) * 1.5);
  float align = pow(max(dot(facet, H), 0.0), 520.0);
  float r = max(0.1, 0.75 * px);
  float pt = 1.0 - smoothstep(r * 0.4, r, length(fract(p) - 0.2 - 0.6 * vec2(h3, h4)));
  return align * pt * (0.12 + 2.4 * h3 * h3 * h4) * (1.0 - smoothstep(0.35, 0.7, px));
}
// ---- the snow trail map (toroidal, uTrail.xy its centre; heights in metres: berms up, grooves down)
float trailFade(vec2 xz) {
  vec2 d = abs(xz - uTrail.xy) * uTrail.z * 2.0;
  return 1.0 - smoothstep(0.82, 0.97, max(d.x, d.y));
}
float trailH(vec4 t) { return t.g * 0.05 - t.r * 0.12; }
uniform sampler2D uWoods;     // a wooded slope seen level: R snow on the tops, G light between them, B every tree's own number; 256 m
uniform sampler2D uRaceMap;   // (Renderer::RaceMap) what a race leaves on the snow: dye and wear, near (rg) and far (ba)
uniform vec4 uRace;     // xy its centre, z on
#ifndef SL_LOW
// (a second map a centimetre fine round you: the soles' tread, the crumbs of their rims; Renderer::trailFine)
uniform sampler2D uTrailFine;
uniform vec4 uTrailF;   // xy its centre, z 1 / size (0: none), w texel (m)
float trailFineK(vec2 xz) { vec2 d = abs(xz - uTrailF.xy) * uTrailF.z * 2.0; return uTrailF.z > 0.0 ? 1.0 - smoothstep(0.84, 0.97, max(d.x, d.y)) : 0.0; }
vec4 trailTex(vec2 xz) { return mix(texture(uTrailMap, xz * uTrail.z), texture(uTrailFine, (xz - uTrailF.xy) * uTrailF.z + 0.5), trailFineK(xz)); }
float trailHAt(vec2 xz) {
  float k = trailFineK(xz);
  if (k >= 1.0) return trailH(textureLod(uTrailFine, (xz - uTrailF.xy) * uTrailF.z + 0.5, 0.0));
  float c = trailH(textureLod(uTrailMap, xz * uTrail.z, 0.0));
  return k <= 0.0 ? c : mix(c, trailH(textureLod(uTrailFine, (xz - uTrailF.xy) * uTrailF.z + 0.5, 0.0)), k);
}
#else
vec4 trailTex(vec2 xz) { return texture(uTrailMap, xz * uTrail.z); }
float trailHAt(vec2 xz) { return trailH(textureLod(uTrailMap, xz * uTrail.z, 0.0)); }
float trailFineK(vec2 xz) { return 0.0; }
const vec4 uTrailF = vec4(0.0);
#endif

// the ski tracks of the run at P: the tile laid in one of eight fixed directions, the nearest to the run's own, the two
// neighbours cross-faded where it bends (turned smoothly with the run it would shear: P is kilometres from the origin)
vec4 pisteTracks(vec2 P, vec2 dir, vec2 dx, vec2 dy) {
  float a = atan(dir.y, dir.x) * 1.2732395, k = floor(a), f = smoothstep(0.38, 0.62, a - k);
  vec4 o = vec4(0.5, 0.5, 0.0, 0.0);
  o = vec4(0.0);
  for (int i = 0; i < 2; i++) {
    float w = i == 0 ? 1.0 - f : f;
    if (w < 0.004) continue;
    float q = (k + float(i)) * 0.78539816; vec2 e = vec2(cos(q), sin(q));
    mat2 M = mat2(e.x, -e.y, e.y, e.x) / 32.0;   // world -> (down the run, across it)
    vec4 t = textureGrad(uTracks, M * P + vec2(0.0, 0.37 * q), M * dx, M * dy);
    vec2 s = (t.rg - 0.5) * 2.0;
    o += vec4(e * s.x + vec2(-e.y, e.x) * s.y, t.ba) * w;
  }
  return o;
}

// lamps on snow (the owner, of the floodlit run: "the snow looks unrealistic"): the light sinks into the snow and comes out
// again beside it, and the cold air round the lamp glows, so a pool has no edge: it runs out softly into the blue night,
// and neighbouring pools melt into one another
vec3 snowLights(vec3 albedo, vec3 n, vec3 rel) {
  vec3 sum = vec3(0.0);
  uvec4 cell = slLamps(rel);
  for (int k = 0; k < SL_MAX_LIGHTS; k++) {
    int i = slLamp(cell, k);
    if (i > 127) break;
    vec4 a = uLight[i * 3], b = uLight[i * 3 + 1], c = uLight[i * 3 + 2];
    vec3 d = a.xyz - rel;
    float d2 = dot(d, d), R2 = a.w * a.w;
    if (d2 > R2) continue;
    float dist = sqrt(d2);
    vec3 l = d / max(dist, 1e-3);
    float win = 1.0 - d2 / R2; win *= win;
    float cone = 1.0;
    if (b.w > -1.5) {
      float x = saturate((dot(-l, c.xyz) - (b.w - 0.30)) / (c.w - b.w + 0.34));
      cone = x * x * (3.0 - 2.0 * x); cone = mix(cone * cone, cone, 0.35) + 0.035;
    }
    float nl = saturate((dot(n, l) + 0.25) / 1.25);
    vec3 far = mix(vec3(1.0), vec3(0.72, 0.88, 1.12), smoothstep(0.15, 0.7, dist / a.w));   // (the light that has come a long way through the cold air is bluer)
    sum += b.rgb * far * (win * cone * nl / (d2 + 1.0 + 0.0022 * R2));
  }
  return sum * albedo * RECIPROCAL_PI;
}

void main() {
  vWPos = vRel + uCamPos.xyz;
  float uSnowCover = uMisc.y, uIcy = uMisc.w, uSparkle = uMisc2.x;
  vec3 v = normalize(-vRel);
  float tRock, tGroomed, tDist, tFw; vec3 tTriW, tRockN;
  vec2 tRelG; float tRelV, tRelK, tRelA;
  float tIce = 0.0, tCav = 1.0, tCrust = 0.0; vec4 tTrk = vec4(0.0);
  float tTrod = 0.0;   // (packed by everybody's skis and boots: the place at a lift station)
  float tEdge = 0.0, tEdgeK = 0.0; vec2 tEdgeG = vec2(0.0);   // (the groomer's edge: metres outside it, how sharp it is drawn here, the slope of its lip)
  vec3 alb;
  // trail map (sampled outside every branch: derivatives)
  float trOn = 0.0; vec4 trT = vec4(0.0); vec2 trG = vec2(0.0); float trHc = 0.0;
  // ================= color_fragment
  {
    tDist = length(vRel);
    tDx = dFdx(vWPos); tDy = dFdy(vWPos);
    vec2 tDg = vec2(dFdx(vData.y), dFdy(vData.y)) * -6.0;
    tFw = length(abs(tDx) + abs(tDy));
    vec3 wn = normalize(vNormal);
    float slope = 1.0 - clamp(wn.y, 0.0, 1.0);
    float n1 = fbm3(vWPos.xz * 0.045);
    float n2 = fbmB(vWPos.xz * 0.006 + 7.0);
    tTriW = triW(wn);
    if (slope > 0.4) {
      float sx = nTexG(vWPos.zy * 0.045, tDx.zy * 0.045, tDy.zy * 0.045).r, sz = nTexG(vWPos.xy * 0.045, tDx.xy * 0.045, tDy.xy * 0.045).r;
      n1 = mix(n1, n1 * tTriW.y + sx * tTriW.x + sz * tTriW.z, smoothstep(0.4, 0.55, slope));
    }
    vec2 sw = abs(wn.xz) + 1e-3;
    sw /= sw.x + sw.y;
    float farK = smoothstep(400.0, 6000.0, tDist);
    float cliff = smoothstep(0.24, 0.38, vMacro);
    // (Dec 25 2026, the user's reference video: deep-winter ranges) the snow holds on far steeper ground, the more the
    // higher and the farther: rock only shows on the steepest ribs and walls
    float highK = smoothstep(500.0, 1500.0, vWPos.y);
    // (the owner's photo: a massif white up to 50-55 degrees, rock only in broken bands and ribs at its steepest places)
    float rockT = 0.425 + farK * 0.02 + highK * 0.03 + (n2 - 0.5) * 0.12 + uSnowCover * 0.05;
    // (native) crisp snow / rock edges at every distance (terrain.js widened them to 0.17 far away: the mountains read
    // as smeared watercolour)
    float edgeW = 0.016 + 0.019 * smoothstep(80.0, 400.0, tDist) + 0.025 * smoothstep(800.0, 4000.0, tDist);
    float slopeR = max(slope, vMacro * 0.94 * smoothstep(900.0, 2200.0, tDist));
    // (no rock on the flatter benches of a wall any more: on the broad snow faces it made rows of even grey spots, and on the owner's photo snow lies there)
    float streak = 0.0, edgeN = 0.5;
    if (slopeR + 0.085 > rockT) {
      const vec2 kS = vec2(0.028, 0.0075);
      streak = nTexG(vWPos.zy * kS, tDx.zy * kS, tDy.zy * kS).r * sw.x + nTexG(vWPos.xy * kS + vec2(3.7, 1.3), tDx.xy * kS, tDy.xy * kS).r * sw.y;
      edgeN = nTexG(vWPos.xz * 0.23, tDx.xz * 0.23, tDy.xz * 0.23).r;
      if (slope > 0.4) {
        float ex = nTexG(vWPos.zy * 0.23, tDx.zy * 0.23, tDy.zy * 0.23).r, ez = nTexG(vWPos.xy * 0.23, tDx.xy * 0.23, tDy.xy * 0.23).r;
        edgeN = mix(edgeN, edgeN * tTriW.y + ex * tTriW.x + ez * tTriW.z, smoothstep(0.4, 0.55, slope));
      }
    }
    streak = mix(0.45, streak, 1.0 - smoothstep(0.45, 0.6, slope) * step(0.001, streak));
    rockT += smoothstep(0.62, 0.78, streak) * 0.1 * smoothstep(300.0, 900.0, tDist);
    // snow flutes and gullies: bands that run down the wall (stretched along its height), 30 - 120 m apart
    float flute = 0.5;
    if (slopeR + 0.2 > rockT) {
      const vec2 kF = vec2(0.0125, 0.0022), kG = vec2(0.041, 0.006);
      float fa = nTexG(vWPos.zy * kF + 1.7, tDx.zy * kF, tDy.zy * kF).r * sw.x + nTexG(vWPos.xy * kF + 4.1, tDx.xy * kF, tDy.xy * kF).r * sw.y;
      float fb = nTexG(vWPos.zy * kG + 2.9, tDx.zy * kG, tDy.zy * kG).r * sw.x + nTexG(vWPos.xy * kG + 6.3, tDx.xy * kG, tDy.xy * kG).r * sw.y;
      flute = fa * 0.6 + fb * 0.4;
      rockT += ((flute - 0.47) * 0.62 + 0.022) * smoothstep(0.2, 0.4, slopeR) * smoothstep(300.0, 1500.0, tDist);   // (close by they smear: the rock's own relief holds the snow there)
    }
    // (native) height blend: near rock the baked rock height shifts the edge, so snow fills its hollows first
    float rockHgt = 0.5;
#if TERRAIN_DETAIL >= 2
    if (tDist < 160.0 && slopeR + 0.12 > rockT) {
      vec3 P = vWPos *
#ifdef SL_SCANS
        0.08;
#else
        0.25;
#endif
      rockHgt = texture(uRockTex, P.zy).b * tTriW.x + texture(uRockTex, P.xz).b * tTriW.y + texture(uRockTex, P.xy).b * tTriW.z;
      rockHgt = mix(rockHgt, 0.5, smoothstep(90.0, 160.0, tDist));
    }
#endif
    // (far off only the long ribs between the gullies decide: with the small noise an even slope got even round spots)
    tRock = smoothstep(rockT, rockT + edgeW, slopeR + (n1 - 0.5) * mix(0.1, 0.02, smoothstep(350.0, 1300.0, tDist)) + (edgeN - 0.5) * mix(0.06, 0.008, smoothstep(600.0, 1700.0, tDist)) + (rockHgt - 0.5) * 0.16);
    tRock *= 1.0 - smoothstep(0.6, 0.72, streak) * cliff * 0.85 * smoothstep(300.0, 900.0, tDist);
    tGroomed = vData.y;
    tRock *= (1.0 - tGroomed) * (1.0 - min(1.0, vMade * 2.0));
    tTrod = saturate(vMade * 2.0 - 1.0);
    if (tTrod > 0.004 && tTrod < 0.996) {   // (single tracks and patches at its rim, not a border)
      const vec2 kT = vec2(0.047);
      vec4 tn = nTexG(vWPos.xz * kT + 2.3, tDx.xz * kT, tDy.xz * kT);
      tTrod = saturate(tTrod + (tn.r * 0.6 + tn.a * 0.4 - 0.5) * 5.0 * tTrod * (1.0 - tTrod));
    }
    tTrod *= 1.0 - smoothstep(500.0, 1500.0, tDist) * 0.5;
    // (Dec 30 2026, the user: "it should be very clear where the piste is") the run ends in a line, as the groomer leaves it:
    // packed and combed up to it, then the lip of snow its tiller pushed aside, then the untouched snow
    if (vData.y > 0.002 && vData.y < 0.998 && tDist < 420.0) {
      const vec2 kE = vec2(0.55);
      vec4 en = nTexG(vWPos.xz * kE + 1.9, tDx.xz * kE, tDy.xz * kE);
      float det = tDx.x * tDy.z - tDx.z * tDy.x;
      if (abs(det) > 1e-9) {
        vec2 eg = vec2(tDg.x * tDy.z - tDg.y * tDx.z, tDg.y * tDx.x - tDg.x * tDy.x) / det;
        float el = length(eg);   // (1 along a run; a pad that runs out over tens of metres has far less, and keeps its soft end)
        tEdge = (0.5 - vData.y) * 6.0 / max(el, 0.4) + (en.r - 0.5) * 0.9 + (en.a - 0.5) * 0.35;
        tEdgeK = (1.0 - smoothstep(120.0, 420.0, tDist)) * smoothstep(0.35, 0.7, el);
        float ew = max(0.22, tFw * 0.9);
        tGroomed = mix(vData.y, 1.0 - smoothstep(-ew, ew, tEdge), tEdgeK);
        if (tEdgeK > 0.0) {
          // (the lip: 13 cm high, steep to the run, falling softly outward; band-limited)
          float ex = tEdge - 0.30, wi = max(0.16, tFw * 0.8), wo = max(0.52, tFw * 0.9), k = ex < 0.0 ? ex / wi : ex / wo;
          float lip = -2.0 * k * exp(-k * k) * 0.13 / (ex < 0.0 ? wi : wo);
          tEdgeG = eg / el * lip * tEdgeK * (1.0 - smoothstep(45.0, 170.0, tDist)) * (0.75 + 0.5 * en.a) * (1.0 - 0.6 * uSnowCover);
        }
      }
    }
    tRelG = vec2(0.0); tRelV = 0.5; tRelK = 0.0; tRelA = 0.5;
    float flatK = 1.0 - smoothstep(0.45, 0.62, slope);
#ifdef TDBG_NOREL
    flatK = 0.0;
#endif
    if (tRock < 0.98 && flatK > 0.0) {
      float lvl = clamp(log2(max(tFw, 1e-3) * 12.0), -1.0, 10.0);
      float l0 = floor(lvl), lf = lvl - l0;
      float e0 = exp2(-l0), f0 = 0.5 * e0;
      vec2 q = (mat2(0.8, 0.6, -0.6, 0.8) * vWPos.xz) * vec2(1.0, 1.8);
      mat2 R = mat2(0.8, 0.6, -0.6, 0.8);
      vec2 qx = (R * tDx.xz) * vec2(1.0, 1.8), qy = (R * tDy.xz) * vec2(1.0, 1.8);
      vec2 o0 = fract(vec2(0.618, 0.382) * l0) * 8.0, o1 = fract(vec2(0.618, 0.382) * (l0 + 1.0)) * 8.0;
      lf = smoothstep(0.35, 0.65, lf);
      vec4 r0 = vec4(0.5), r1 = vec4(0.5);
      if (lf < 0.999) r0 = nTexG(q * f0 + o0, qx * f0, qy * f0);
      if (lf > 0.001) r1 = nTexG(q * (f0 * 0.5) + o1, qx * (f0 * 0.5), qy * (f0 * 0.5));
      vec2 g0 = (r0.gb - 0.5) * 6.0 * f0, g1 = (r1.gb - 0.5) * 3.0 * f0;
      float w0 = max(abs(dot(g0, qx)) + abs(dot(g0, qy)), 0.012), w1 = max(abs(dot(g1, qx)) + abs(dot(g1, qy)), 0.012);
      float k0 = 0.4 - clamp((r0.r - 0.5) / w0, -1.0, 1.0);
      float k1 = 0.4 - clamp((r1.r - 0.5) / w1, -1.0, 1.0);
      float a0 = exp2(-0.3 * (l0 + 1.0)), a1 = a0 * 0.812;
      vec2 gr = ((r0.gb - 0.5) * (k0 * a0 * (1.0 - lf)) + (r1.gb - 0.5) * (k1 * a1 * lf)) * 6.0 * vec2(1.0, 1.8);
      tRelG = gr * mat2(0.8, 0.6, -0.6, 0.8);
      float h0 = 0.4 * r0.r + 0.5 * (1.0 - abs(2.0 * r0.r - 1.0)), h1 = 0.4 * r1.r + 0.5 * (1.0 - abs(2.0 * r1.r - 1.0));
      tRelV = mix(h0, h1, lf) * 1.1;
      tRelK = mix(a0, a1, lf);
      tRelA = mix(r0.a, r1.a, lf);
      tRelG *= flatK; tRelK *= flatK; tRelV = mix(0.5, tRelV, flatK); tRelA = mix(0.5, tRelA, flatK);
    }
    // (native) a near-neutral snow albedo: the wind relief's hollows only a touch cooler (terrain.js tinted the snow
    // itself blue on top of the blue sky light)
    vec3 snow = vec3(0.90, 0.886, 0.868) * (0.965 + 0.035 * n1);   // (a touch warm: neutral white under the blue sky's light)
    vec3 relA = mix(vec3(0.945, 0.96, 0.98), vec3(1.02), smoothstep(0.2, 0.8, tRelV));
    snow *= mix(vec3(1.0), relA, (0.45 + 0.55 * tRelK) * (1.0 - uSnowCover * 0.6) * (1.0 - 0.8 * tGroomed) * (1.0 - 0.6 * tTrod));
    snow *= 0.955 + 0.09 * smoothstep(0.25, 0.75, tRelA);
    snow = mix(snow, vec3(0.88, 0.878, 0.872), smoothstep(0.55, 0.8, n2) * 0.35);
    snow = mix(snow, vec3(0.885, 0.875, 0.862), tGroomed * 0.6);
    snow = mix(snow, vec3(0.845, 0.850, 0.856), tTrod * (1.0 - tGroomed) * 0.7 * (1.0 - 0.8 * uSnowCover));
    {
      float gpm = length(vData.zw);
      float lane = (gpm - 4.0) * 50.0 / 5.5;
      float lfw = fwidth(lane);
      float gOn = step(1.5, gpm) * tGroomed * (1.0 - smoothstep(0.25, 0.6, lfw)) * (1.0 - smoothstep(180.0, 520.0, tDist));
      float li = floor(lane), lf = fract(lane);
      float lh = fract(sin(li * 12.9898 + 4.1) * 43758.5453);
      float seam = 1.0 - smoothstep(0.0, 0.035 + lfw * 1.5, min(lf, 1.0 - lf));
      snow *= 1.0 + ((lh - 0.5) * 0.05 - seam * 0.03) * gOn;
    }
    // the runs: the day's tracks in the groomed snow
    if (max(tGroomed, tTrod) > 0.02 && tDist < 420.0) {
      tTrk = pisteTracks(vWPos.xz, normalize(vData.zw + 1e-4), tDx.xz, tDy.xz);
      float on = max(tGroomed, tTrod) * (1.0 - smoothstep(0.12, 0.80, uSnowCover)) * (1.0 - smoothstep(240.0, 420.0, tDist));
      tTrk *= on;
      snow *= mix(vec3(1.0), vec3(0.80, 0.845, 0.90), tTrk.b);
      snow *= 1.0 - tTrk.a * 0.09;
    }
    // the kinds of snow: each has its own colour. Untouched powder is the brightest; the packed run a shade greyer,
    // greyer still where everyone skis (its middle, the pitches), cream where the sun has softened it, blue-grey where
    // the wind has scoured it down to the crust
    if (uSnowCover < 0.95) {
      const vec2 k1 = vec2(0.0065), k2 = vec2(0.027);
      vec4 a1 = nTexG(vWPos.xz * k1 + 3.7, tDx.xz * k1, tDy.xz * k1), a2 = nTexG(vWPos.xz * k2 + 9.1, tDx.xz * k2, tDy.xz * k2);
      float worn = smoothstep(0.42, 0.68, a1.r * 0.65 + a2.r * 0.35), crust = smoothstep(0.56, 0.74, a1.a * 0.7 + a2.a * 0.3);
      // (the user: "all snow looks the exact same, not all is pure white": the kinds are told apart at a glance)
      vec3 packedC = mix(vec3(0.915, 0.93, 0.95), vec3(0.685, 0.735, 0.805), worn * (0.55 + 0.45 * smoothstep(0.03, 0.15, slope)));
      vec3 loose = mix(vec3(1.045, 1.04, 1.025), vec3(0.80, 0.85, 0.91), crust * 0.75);
      tCrust = crust * (1.0 - tGroomed);
      // last week's snow between the drifts of the new: greyer, in patches of a slope's size with soft borders
      const vec2 k0 = vec2(0.0017);
      vec4 a0 = nTexG(vWPos.xz * k0 + 6.4, tDx.xz * k0, tDy.xz * k0);
      float aged = smoothstep(0.44, 0.62, a0.r * 0.7 + a1.a * 0.3);
      loose = mix(loose, loose * vec3(0.865, 0.88, 0.905), aged * (1.0 - crust));
      packedC = mix(packedC, packedC * vec3(0.93, 0.945, 0.965), aged);
      // the slopes that lie in the sun (south, +z) have a cream-coloured melt crust, the shaded ones stay cold and blue
      vec2 fall = normalize(wn.xz + 1e-5);
      float tilt = smoothstep(0.10, 0.40, length(wn.xz)), south = fall.y * 0.9 + fall.x * 0.25;
      vec3 aspect = mix(vec3(1.0), south > 0.0 ? vec3(1.015, 0.965, 0.885) : vec3(0.915, 0.955, 1.01), tilt * smoothstep(0.1, 0.7, abs(south)) * (0.55 + 0.45 * a2.g));
      loose *= aspect; packedC *= mix(vec3(1.0), aspect, 0.6);
      loose = mix(loose, vec3(0.99, 0.945, 0.865), smoothstep(0.55, 0.75, a2.a) * (1.0 - crust) * 0.55);
      // under the trees: needles, bark and what falls from the branches; round the village: trodden, a little grey-brown
      float wood = smoothstep(0.25, 0.75, vData.x) * (1.0 - tGroomed);
      loose = mix(loose, vec3(0.80, 0.785, 0.745), wood * (0.35 + 0.45 * a2.r));
      float town = (1.0 - smoothstep(70.0, 210.0, length(vWPos.xz))) * smoothstep(0.42, 0.66, a2.r * 0.6 + a1.r * 0.4);
      loose = mix(loose, vec3(0.80, 0.785, 0.765), town * 0.75);
      // (kilometres off the patches run together into one bright cover)
      loose = mix(loose, vec3(0.985, 0.985, 0.98), 0.7 * smoothstep(700.0, 2600.0, tDist));
      snow *= mix(vec3(1.0), mix(loose, packedC, max(smoothstep(0.3, 0.8, tGroomed), tTrod * 0.85)), 1.0 - uSnowCover);
    }
    if (tEdgeK > 0.0 && vData.y > 0.002 && vData.y < 0.998) {
      float foot = exp(-pow((tEdge - 0.02) / max(0.17, tFw * 0.8), 2.0)), crest = smoothstep(0.1, 0.5, tEdge) * (1.0 - smoothstep(1.4, 3.2, tEdge));
      float ek = tEdgeK * (1.0 - uSnowCover * 0.7);
      snow *= mix(vec3(1.0), vec3(0.74, 0.80, 0.88), foot * 0.75 * ek);
      snow *= 1.0 + 0.045 * crest * ek;
      snow *= mix(vec3(1.0), vec3(0.93, 0.95, 0.975), smoothstep(-4.0, -1.0, tEdge) * (1.0 - smoothstep(-0.3, 0.1, tEdge)) * ek);
    }
    alb = snow;
    tRockN = vec3(0.0);
#ifdef TDBG_NOROCK
    if (false) {
#else
    if (tRock > 0.002) {
#endif
      // (native) the faces' relief carried much farther (facets to 2.5 km, a mid scale to 3.5 km): sunlit and shaded
      // facets, ribs and gullies on every cliff instead of a smooth grey slab
      float buttress = 1.0 - smoothstep(1500.0, 5000.0, tDist), facets = 1.0 - smoothstep(400.0, 2500.0, tDist);
      if (buttress > 0.0) tRockN = triGrad(vWPos, tTriW, 0.028) * 0.45 * buttress;
      if (facets > 0.0) tRockN += triGrad(vWPos, tTriW, 0.12) * 0.6 * facets;
#if TERRAIN_DETAIL >= 1
      float ribs = 1.0 - smoothstep(800.0, 3500.0, tDist);
      if (ribs > 0.0) tRockN += triGrad(vWPos + 17.0, tTriW, 0.055) * 0.5 * ribs;
#endif
      vec4 faceN = triTex(vWPos, tTriW, 0.03);
      float faces = faceN.r;
      float grain = 0.5;
      // (native) far away the grain comes from a coarser octave instead of fading to flat grey
      if (tDist < 900.0) grain = triFbmB(vWPos, tTriW, 0.22);
#if TERRAIN_DETAIL >= 1
      if (tDist > 500.0) grain = mix(grain, triFbmB(vWPos + 23.0, tTriW, 0.05), smoothstep(500.0, 900.0, tDist));
#else
      grain = mix(grain, 0.5, smoothstep(500.0, 900.0, tDist));
#endif
      float sy = vWPos.y * 0.085 + (fbm3(vWPos.xz * 0.0035) - 0.5) * 10.0 + (faces - 0.5) * 1.6;
      float strata = fbmB(vec2(sy * 0.5, 0.37));
      float closeR = 1.0 - smoothstep(25.0, 90.0, tDist);
      float cracks = 0.0;
      vec2 rockHa = vec2(0.5);
      float relH = 0.5, teeth = 0.5;
#if defined(SL_SCANS) || defined(SL_ROCKLITE)
      float scanK = 1.0 - smoothstep(500.0, 1600.0, tDist);   // (the scan carries the look close by; the painted beds and streaks only from afar)
#else
      const float scanK = 0.0;
#endif
#if TERRAIN_DETAIL >= 1
      if (closeR > 0.0) cracks = (1.0 - smoothstep(0.0, 0.035 + tFw * 0.25, abs(triFbm(vWPos, tTriW, 0.55) - 0.5))) * closeR;
#endif
      // (native) alpine gneiss / limestone instead of terrain.js's slate blue (navy in the shade): mid greys a
      // little lighter than before (weathered faces ~0.1 albedo), some strata and faces iron-stained warm, the
      // water streaks down the walls darker and cooler, the crevices darker still
      // (the owner's photo: warm grey-brown, never slate or purple)
      vec3 rock = mix(vec3(0.066, 0.063, 0.060), vec3(0.150, 0.143, 0.133), smoothstep(0.34, 0.66, faces * 0.75 + strata * 0.25));
      rock *= mix(vec3(1.0), vec3(1.05, 1.0, 0.94), saturate(smoothstep(0.56, 0.82, strata) * 0.75 + smoothstep(0.62, 0.86, faceN.a) * 0.45));
      rock = mix(rock, vec3(0.108, 0.103, 0.096), scanK * 0.6);
      rock *= mix((0.7 + 0.6 * grain) * (0.86 + 0.28 * smoothstep(0.4, 0.6, strata)), 1.0, scanK * 0.7);
      rock *= 1.0 + 0.55 * (1.0 - smoothstep(90.0, 420.0, tDist));   // (close by: grey stone, not black)
      tCav = smoothstep(0.25, 0.75, grain * 0.6 + faces * 0.4);
      rock *= 1.0 - cracks * 0.6;
      rock *= mix(vec3(1.0), vec3(0.76, 0.75, 0.74), (1.0 - smoothstep(0.2, 0.36, streak)) * (1.0 - scanK));
      rock *= mix(vec3(1.0), vec3(0.90, 0.99, 1.06), smoothstep(1200.0, 4500.0, tDist));   // (warm rock behind blue air turned lilac)
      {
        // (native) bedding: the rock is laid in beds that dip a few degrees, thick banks and thin layers between
        // them, lighter limestone and darker shaly bands; each bed's edge is a small step that catches or loses the
        // light (ledges), band-limited by the noise map's mips so the layering holds from the foot of the wall to
        // the far ranges instead of smearing
        float by = dot(vWPos, vec3(0.105, 0.99, 0.07)) + (fbm3(vWPos.xz * 0.0035) - 0.5) * 14.0 + (faces - 0.5) * 2.2;
        vec2 bdx = vec2(dot(tDx, vec3(0.105, 0.99, 0.07)), 0.0), bdy = vec2(dot(tDy, vec3(0.105, 0.99, 0.07)), 0.0);
        vec4 b1 = nTexG(vec2(by * 0.35, 0.61), bdx * 0.35, bdy * 0.35);    // banks: metres
        vec4 b2 = nTexG(vec2(by * 2.6, 0.23), bdx * 2.6, bdy * 2.6);       // thin beds: decimetres
        float steepB = smoothstep(0.3, 0.6, slope) * (1.0 - 0.8 * scanK);
        float beds = b1.r * 0.62 + b2.r * 0.38;
        float band = smoothstep(0.4, 0.6, beds);
        float bedK = 0.18 * (1.0 - scanK);   // (they read as horizontal brush strokes across every wall)
        rock *= mix(1.0, mix(0.7, 1.3, band), bedK * steepB);
        rock *= mix(vec3(1.0), vec3(1.06, 1.0, 0.92), smoothstep(0.55, 0.75, b1.a) * 0.5 * steepB);   // (ochre banks)
        // the beds' steps: the slope of the bedding profile tilts the normal up / down
        float bslope = (b1.g - 0.5) * 6.0 * 0.35 * 0.5 + (b2.g - 0.5) * 6.0 * 0.12;
        tRockN.y += bslope * 0.35 * steepB;
        tCav *= mix(1.0, 0.88 + 0.16 * band, steepB);
      }
#if TERRAIN_DETAIL >= 1
      {
        // (native) the baked rock map (fractured blocks, cracks, ridged grain, lichen) at the scale the pixel
        // footprint asks for: a tile always spans a few hundred pixels, two neighbouring scales cross-faded, so the
        // rock has crisp blocks and cracks at 10 m and at 3 km (it used to be sampled within 90 m only: beyond that
        // the faces were magnified 256 px noise, a watercolour smear)
        float rl = clamp(log2(max(tFw, 1e-4) * 22.0), 0.0, 8.0);   // (at 60 the cracks of the scan came out 80 m tall: brush strokes down every wall)
        float r0 = floor(rl), rf = smoothstep(0.25, 0.75, rl - r0);
#ifdef SL_SCANS
        float s0 = 0.08 * exp2(-r0);   // (a cliff scanned over 20 m: a tile never under 12 m)
#else
        float s0 = 0.25 * exp2(-r0);
#endif
        vec3 nA, nB; vec2 hA, hB;
        // (the scan's grain runs all one way: every other scale is laid mirrored, or the walls look like planed wood)
        vec3 mA = mod(r0, 2.0) < 0.5 ? vec3(1.0) : vec3(-1.0, 1.0, -1.0), mB = vec3(-mA.x, 1.0, -mA.z);
        rockTri(vWPos * mA * s0 + fract(vec3(0.618, 0.382, 0.236) * r0), tTriW, nA, hA);
        rockTri(vWPos * mB * (s0 * 0.5) + fract(vec3(0.618, 0.382, 0.236) * (r0 + 1.0)), tTriW, nB, hB);
        nA *= mA; nB *= mB;
        vec2 ha = mix(hA, hB, rf);
        vec3 nr = mix(nA, nB, rf);
#if TERRAIN_DETAIL >= 2 || defined(SL_SCANS)
        // (a hand's breadth away the same rock again, four times finer: edges and grain, not a smear)
        float fineK = 1.0 - smoothstep(12.0, 45.0, tDist);
        if (fineK > 0.0) {
          vec3 nC; vec2 hC;
          rockTri(vWPos * vec3(-1.0, 1.0, -1.0) * 0.37 + 0.41, tTriW, nC, hC);
          nr += nC * vec3(-1.0, 1.0, -1.0) * (0.7 * fineK);
          ha = mix(ha, clamp(ha + (hC - 0.5) * 0.8, 0.0, 1.0), fineK);
        }
#endif
        relH = ha.x;
#ifdef SL_SCANS
        rockHa = ha;
        rock *= mix((0.30 + 1.4 * ha.y) * (0.55 + 0.9 * ha.x), 0.92 * (0.78 + 0.44 * ha.y) * (0.62 + 0.76 * ha.x), smoothstep(60.0, 260.0, tDist));
        tCav *= 0.45 + 0.95 * ha.x;
        tRockN = tRockN * (1.0 - 0.4 * scanK) + nr * 3.2;
#else
        rock *= (0.6 + 0.8 * ha.y) * (0.72 + 0.56 * ha.x);
        tCav *= 0.55 + 0.75 * ha.x;
        tRockN += nr * 1.5;
#endif
      }
#endif
#ifdef SL_ROCKLITE
      {
        // the light presets: the same stone from a small picture, on the wall's own side only and never from above (rock is
        // steep), at the two scales the pixel asks for: 2 reads, 4 on the few faces that look between two sides
        float rl = clamp(log2(max(tFw, 1e-4) * 26.0), -2.0, 8.0);
        float r0 = floor(rl), rf = smoothstep(0.25, 0.75, rl - r0);
        float kA = 0.08 * exp2(-r0), kB = kA * 0.5;
        float mA = mod(r0, 2.0) < 0.5 ? 1.0 : -1.0;   // (every other scale mirrored, or its grain runs all one way)
        vec4 h = vec4(0.0); vec3 nr = vec3(0.0);
        vec2 oA = fract(vec2(0.618, 0.382) * r0), oB = fract(vec2(0.618, 0.382) * (r0 + 1.0));
        vec2 fA = vec2(mA, 1.0) * kA, fB = vec2(-mA, 1.0) * kB;
        // (four upright planes, 45 degrees apart, the wall's nearest one: with two, a wall that stands across them was drawn out into streaks)
        float q = atan(wn.z, wn.x) * (4.0 / 3.14159265), q0 = floor(q), side = smoothstep(0.36, 0.64, q - q0);
        for (int i = 0; i < 2; i++) {
          float w = i == 0 ? 1.0 - side : side;
          if (w < 0.001) continue;
          float an = mod(q0 + float(i), 4.0) * 0.78539816;
          vec2 u = vec2(-sin(an), cos(an));
          vec2 p = vec2(dot(vWPos.xz, u), vWPos.y), px = vec2(dot(tDx.xz, u), tDx.y), py = vec2(dot(tDy.xz, u), tDy.y);
          vec4 a = textureGrad(uRockTex, p * fA + oA, px * fA, py * fA), b = textureGrad(uRockTex, p * fB + oB, px * fB, py * fB);
          vec2 g = mix((a.rg - 0.5) * vec2(mA, 1.0), (b.rg - 0.5) * vec2(-mA, 1.0), rf);
          h += mix(a, b, rf) * w; nr += vec3(u.x * g.x, g.y, u.y * g.x) * w;
        }
        vec2 ha = h.ba;
        relH = ha.x; rockHa = ha;
        rock *= mix((0.30 + 1.4 * ha.y) * (0.55 + 0.9 * ha.x), 0.92 * (0.78 + 0.44 * ha.y) * (0.62 + 0.76 * ha.x), smoothstep(60.0, 260.0, tDist));
        tCav *= 0.45 + 0.95 * ha.x;
        tRockN = tRockN * (1.0 - 0.4 * scanK) + nr * 3.2;
      }
#endif
#if TERRAIN_DETAIL >= 1 || defined(SL_ROCKLITE)
      teeth = saturate((relH - 0.5) * 1.9 + 0.5);
#endif
      float upR = normalize(wn + tRockN).y;
      float onRelief = smoothstep(0.63, 0.72, upR + (grain - 0.5) * 0.12) * (1.0 - smoothstep(0.8, 0.97, slope));
      // the snow on the rock lies in its gullies, long and narrow down the fall line, and where the rock's own relief is flatter than
      // the wall (user, Dec 26 2026: round blobs of snow all over the faces, like camouflage paint)
      float patches;
      {
        const vec2 kP = vec2(0.040, 0.0145), kQ = vec2(0.15, 0.072);
        float pa = nTexG(vWPos.zy * kP + 8.3, tDx.zy * kP, tDy.zy * kP).r * sw.x + nTexG(vWPos.xy * kP + 2.2, tDx.xy * kP, tDy.xy * kP).r * sw.y;
        float pb = nTexG(vWPos.zy * kQ + 5.9, tDx.zy * kQ, tDy.zy * kQ).a * sw.x + nTexG(vWPos.xy * kQ + 1.4, tDx.xy * kQ, tDy.xy * kQ).a * sw.y;
        float gully = pa * 0.50 + pb * 0.26 + teeth * 0.24 + (upR - wn.y) * 0.55 + (rockHa.x - 0.5) * 0.3 * scanK + (highK - 0.4) * 0.05;
        patches = smoothstep(0.515, 0.60, gully) * (1.0 - smoothstep(0.46, 0.80, slope)) * (1.0 - cliff * 0.45);
      }
      // (native) the snow lines on the cliffs' ledges and the flecks in their cracks out to ~1.8 km (were gone by 420 m)
      float steepF = smoothstep(0.42, 0.7, slope) * (1.0 - smoothstep(1000.0, 1800.0, tDist));
      if (steepF > 0.0) {
        float wx = smoothstep(0.32, 0.68, tTriW.x / max(tTriW.x + tTriW.z, 1e-3));
        vec2 pz = vec2(vWPos.x, vWPos.y), px = vec2(vWPos.z, vWPos.y);
        const vec2 kL = vec2(0.09, 0.5);
        vec4 lz = vec4(0.0), lx = vec4(0.0);
        if (wx < 0.999) lz = nTexG(pz * kL + 5.3, tDx.xy * kL, tDy.xy * kL);
        if (wx > 0.001) lx = nTexG(px * kL + 5.3, tDx.zy * kL, tDy.zy * kL);
        float ledge = mix(lz.r, lx.r, wx), flecks = mix(lz.a, lx.a, wx);
        float fresh = uSnowCover * 0.08;
        float wl = tFw * 0.3 + 0.008, wf = tFw * 0.36 + 0.008;
        float stuck = max(smoothstep(0.63 - fresh - wl, 0.63 - fresh + wl, ledge), smoothstep(0.73 - fresh - wf, 0.73 - fresh + wf, flecks) * 0.75) * smoothstep(0.3, 0.6, grain + 0.1);
        patches = max(patches, stuck * steepF * (1.0 - scanK));
      }
      // a tall wall's own lines: a few long couloirs down it, filled with snow, and ledges running slantwise across it that
      // hold some (evenly speckled from its foot to its rim it stood there like a dark block)
      float wallK = smoothstep(0.40, 0.52, slope) * (1.0 - smoothstep(0.84, 0.95, slope)) * smoothstep(60.0, 260.0, tDist);
      if (wallK > 0.0) {
        // (nothing about them is even: they wind, bunch together, branch, widen towards the foot and leave wide faces bare)
        const vec2 kC = vec2(0.030, 0.0050), kE = vec2(0.062, 0.012), kD = vec2(0.0075, 0.062);
        vec2 hw = vec2(vWPos.x * 0.8 + vWPos.z * 0.6, vWPos.y), hx = vec2(tDx.x * 0.8 + tDx.z * 0.6, tDx.y), hy = vec2(tDy.x * 0.8 + tDy.z * 0.6, tDy.y);
        const vec2 kQ1 = vec2(0.0125, 0.0070), kQ2 = vec2(0.0110, 0.0060), kQ3 = vec2(0.0085, 0.0150);
        float some = nTexG(hw * kQ1 + vec2(4.7, 1.9), hx * kQ1, hy * kQ1).r, shelfs = nTexG(hw * kQ3 + vec2(7.3, 2.9), hx * kQ3, hy * kQ3).a;
        float wob = (nTexG(vec2(vWPos.y * 0.017, 0.37), vec2(tDx.y * 0.017, 0.0), vec2(tDy.y * 0.017, 0.0)).r - 0.5) * 34.0
                  + (nTexG(hw * kQ2 + vec2(2.2, 0.8), hx * kQ2, hy * kQ2).a - 0.5) * 110.0;
        vec2 az = vWPos.zy + vec2(wob, 0.0), ax = vWPos.xy + vec2(wob, 0.0);
        float cz = nTexG(az * kC + 0.31, tDx.zy * kC, tDy.zy * kC).r, cx = nTexG(ax * kC + 0.67, tDx.xy * kC, tDy.xy * kC).r;
        vec2 ez = vec2(vWPos.z - wob * 0.5 + vWPos.y * 0.30, vWPos.y), ex = vec2(vWPos.x - wob * 0.5 - vWPos.y * 0.30, vWPos.y);
        float fz = nTexG(ez * kE + vec2(5.1, 3.3), tDx.zy * kE, tDy.zy * kE).a, fx = nTexG(ex * kE + vec2(1.1, 6.3), tDx.xy * kE, tDy.xy * kE).a;
        vec2 dz = vec2(vWPos.z, vWPos.y + vWPos.z * 0.24 + wob * 0.22), dx = vec2(vWPos.x, vWPos.y - vWPos.x * 0.20 + wob * 0.22);
        float bz = nTexG(dz * kD + 0.13, tDx.zy * kD, tDy.zy * kD).r, bx = nTexG(dx * kD + 0.57, tDx.xy * kD, tDy.xy * kD).r;
        float rough = (teeth - 0.5) * 0.10 + (grain - 0.5) * 0.10;
        float couloir = smoothstep(0.0, 0.045, cz * sw.x + cx * sw.y + rough * 1.2 - 0.625 - (0.5 - some) * 0.42);
        float branch = smoothstep(0.0, 0.045, fz * sw.x + fx * sw.y + rough * 1.2 - 0.668 - (0.5 - some) * 0.30);
        float shelf = smoothstep(0.0, 0.040, bz * sw.x + bx * sw.y + rough * 0.9 - 0.668 - (0.5 - shelfs) * 0.45);
        patches = max(patches, max(max(couloir, branch * 0.92), shelf * 0.88) * wallK);
        rock *= 1.0 + 0.30 * wallK * (smoothstep(0.42, 0.60, bz * sw.x + bx * sw.y) - 0.35);   // (lighter and darker bands of rock)
      }
      // powder clings to every roughness of the wall: a dusting close by, and with distance snow and rock run together
      // (laid on the wall's own two sides: laid from above it ran into long slanting streaks on walls that face south-east)
      const vec2 kS = vec2(0.33, 0.27);
      float speck = nTexG(vWPos.zy * kS + 3.3, tDx.zy * kS, tDy.zy * kS).r * sw.x + nTexG(vWPos.xy * kS + 7.7, tDx.xy * kS, tDy.xy * kS).r * sw.y;
      float dust = 0.03 + 0.50 * smoothstep(0.50, 0.68, speck * 0.6 + grain * 0.25 + rockHa.x * 0.15) * (1.0 - smoothstep(0.6, 0.9, slope)) + 0.14 * smoothstep(900.0, 4000.0, tDist);
      rock = mix(rock, snow * 0.92, saturate(dust + uSnowCover * 0.2));
      // where snow and rock meet, the rock's own blocks and ribs stand out of the snow and the snow fills the cracks between
      // them, crisp at every distance (mixed evenly they made a tan smear)
      // (and it stands out in belts across the slope, not in specks spread evenly over it)
      const vec2 kB = vec2(0.0052, 0.017);
      float belt = nTexG(vec2(vWPos.x + vWPos.z * 0.6, vWPos.y) * kB + 2.6, vec2(tDx.x + tDx.z * 0.6, tDx.y) * kB, vec2(tDy.x + tDy.z * 0.6, tDy.y) * kB).r;
      float cov = tRock * (1.0 - max(patches, onRelief) * 0.88) * mix(smoothstep(0.46, 0.60, belt), 1.0, smoothstep(0.72, 1.0, tRock));
#if TERRAIN_DETAIL >= 1 || defined(SL_ROCKLITE)
      // (far off the small blocks no longer decide, or a whole mountainside is covered in even grey spots: there only the steep belts show)
      float farB = smoothstep(500.0, 1500.0, tDist);
      cov = smoothstep(-0.10, 0.10, cov - mix(0.10, 0.66, farB) - mix(0.72, 0.10, farB) * (1.0 - teeth));
#endif
      alb = mix(snow, rock, cov);
      tRock = mix(tRock, cov, 0.7);
    }
    float farF = smoothstep(1300.0, 3800.0, tDist) * tRock;
    if (farF > 0.001) {
      float lod = log2(max(tFw * 0.008 * 32.0, 1e-3));
      vec3 farN = triGradL(vWPos, tTriW, 0.008, lod) * 0.6 + triGradL(vWPos + 41.0, tTriW, 0.021, lod + 1.4) * 0.25;
      tRockN += farN * farF;
      float upF = normalize(wn + farN).y;
      float farSnow = smoothstep(0.5, 0.68, upF) * (1.0 - smoothstep(0.62, 0.9, slope));
      alb = mix(alb, snow, farF * farSnow);
    }
    // distant forests: where the real trees become impostors the ground takes their colour, past them the woods themselves
    float forestFar = max(vData.x, 0.0) * smoothstep(160.0, 420.0, tDist), massK = smoothstep(650.0, 1900.0, tDist);
    forestFar = mix(forestFar, smoothstep(0.0, 0.50, forestFar), smoothstep(700.0, 2400.0, tDist));   // (from kilometres away a thin wood closes to the eye: soft edges, no torn white patches)
    if (forestFar > 0.001) {
      // (stands 150 m across, groups of trees 48 m across, crowns 8 m across)
      float cr2 = nTexG(vWPos.xz * 0.0065 + 4.4, tDx.xz * 0.0065, tDy.xz * 0.0065).r, cr3 = nTexG(vWPos.xz * 0.021 + 9.1, tDx.xz * 0.021, tDy.xz * 0.021).r;
      float farS = 0.26 * smoothstep(900.0, 3000.0, tDist);   // (single trees melt together with the distance: the edge of a far wood is soft)
      float thin = (cr3 - 0.36) * 1.5 * (1.0 - smoothstep(0.38, 0.85, forestFar)), dens = saturate((forestFar * 1.15 - 0.10 - thin) * 1.25);
      float rank = 0.5; vec3 floorC = vec3(0.0), forestCol = vec3(0.0);
      if (massK < 1.0) {   // (the owner, of dark ground with pale trees on it: "a printed pattern": under the trees lies snow, in their shade)
        float crP = nTexG(vWPos.xz * 0.12, tDx.xz * 0.12, tDy.xz * 0.12).r;
        floorC = snow * mix(vec3(0.40, 0.46, 0.53), vec3(0.62, 0.68, 0.75), smoothstep(0.42, 0.62, crP)) * 0.9;
        rank = smoothstep(0.30, 0.66, cr3 * 0.35 + crP * 0.65);
      }
      if (massK > 0.0) {
        // A wooded slope as one sees it from across the valley: row behind row of tops (tools/ground/make_woods.py, made of
        // the trees that stand near by), laid on the side it faces (in eighths of a turn, the borders frayed), upright.
        float az = floor((atan(wn.z, wn.x) + (cr3 - 0.5) * 0.9) * 1.27324 + 0.5) * 0.785398;
        vec2 dn = vec2(cos(az), sin(az)), ac = vec2(-dn.y, dn.x);
        vec2 wp = vec2(dot(vWPos.xz, ac), 0.22 * dot(vWPos.xz, dn) - vWPos.y) / 256.0;
        vec2 wx = vec2(dot(tDx.xz, ac), 0.22 * dot(tDx.xz, dn) - tDx.y) / 256.0, wy = vec2(dot(tDy.xz, ac), 0.22 * dot(tDy.xz, dn) - tDy.y) / 256.0;
        // (from 2 km on a tree would be thinner than two pixels: the picture grows with the distance, it never turns to flat paint)
        float gl = clamp(log2(max(tFw, 1e-3) * 0.32), 0.0, 2.0), g0 = floor(gl), gf = smoothstep(0.25, 0.75, gl - g0), k0 = exp2(-g0);
        vec3 wd = textureGrad(uWoods, wp * k0 + 0.37 * g0, wx * k0, wy * k0).rgb;
        if (gf > 0.0) wd = mix(wd, textureGrad(uWoods, wp * k0 * 0.5 + 0.37 * (g0 + 1.0), wx * k0 * 0.5, wy * k0 * 0.5).rgb, gf);
        // (the owner's photo: the wooded foothill is one dark blue-green mass, the snow only a breath on its tops)
        forestCol = vec3(0.022, 0.036, 0.032) * (0.45 + 0.85 * wd.g) + vec3(0.36, 0.41, 0.46) * wd.r * mix(0.55, 1.35, smoothstep(0.35, 0.70, cr2));
        forestCol *= mix(1.0, mix(0.82, 1.22, smoothstep(0.36, 0.66, cr3)), smoothstep(800.0, 2200.0, tDist));
        rank = mix(rank, wd.b, massK);
      }
      // (a thin wood leaves out whole trees, the last ones stand alone)
      float T = 0.12 + farS, cover = smoothstep(-T, T, dens * (1.0 + 2.0 * T) - T - rank);
      alb = mix(alb, mix(floorC, forestCol, massK), cover * mix(0.9, 0.96, massK));
    }
#if TERRAIN_FX >= 1
    {
      const vec2 kM = vec2(0.0011);
      float mac = nTexG(vWPos.xz * kM + vec2(2.3, 5.1), tDx.xz * kM, tDy.xz * kM).a;
      alb *= mix(1.0, 0.95 + 0.085 * smoothstep(0.25, 0.75, mac), (1.0 - tRock) * (1.0 - uSnowCover * 0.7));
      if (tGroomed > 0.01 && tDist < 900.0) {
        vec2 pdI = normalize(vData.zw + 1e-4), acI = vec2(-pdI.y, pdI.x);
        const vec2 kI = vec2(0.018, 0.07);
        vec2 iq = vec2(dot(vWPos.xz, pdI), dot(vWPos.xz, acI)) * kI;
        vec2 iqx = vec2(dot(tDx.xz, pdI), dot(tDx.xz, acI)) * kI, iqy = vec2(dot(tDy.xz, pdI), dot(tDy.xz, acI)) * kI;
        vec4 ic = nTexG(iq + 11.7, iqx, iqy);
        float pitch = smoothstep(0.06, 0.24, slope);
        float th = 0.66 - uIcy * 0.12;
        tIce = smoothstep(th, th + 0.1, ic.r * 0.75 + ic.a * 0.25) * tGroomed * (0.3 + 0.7 * pitch) * (1.0 - uSnowCover)
          * (1.0 - smoothstep(500.0, 900.0, tDist));
        alb = mix(alb, vec3(0.56, 0.665, 0.77), tIce * 0.42);
      }
    }
#endif
    // ---- (races) the blue lines sprayed on the snow, the polished line past the gates, the trodden way to the start
    if (uRace.z > 0.5) {
      vec2 rd = vWPos.xz - uRace.xy;
      float rm = max(abs(rd.x), abs(rd.y));
      if (rm < 408.0) {
        float rw = max(length(tDx.xz), length(tDy.xz));
        float rf = max(smoothstep(90.0, 100.0, rm), smoothstep(0.7, 1.4, rw));
        vec2 rcN = textureLod(uRaceMap, rd / 204.8 + 0.5, 0.0).rg;
        float rcW = min(rw * 0.8, 0.3);   // (the line's edge: one pixel wide, never narrower than sprayed dye runs)
        rcN.x = smoothstep(0.50 - rcW, 0.72 + rcW, rcN.x);   // (0.6 m of distance from the line's middle: RaceCourses::paint)
        vec2 rc = mix(rcN, textureLod(uRaceMap, rd / 819.2 + 0.5, 0.0).ba, rf) * (1.0 - smoothstep(370.0, 408.0, rm)) * (1.0 - tRock);
        if (rc.x + rc.y > 0.004) {
          vec4 rn = nTexG(vWPos.xz * 0.62, tDx.xz * 0.62, tDy.xz * 0.62);
          float dye = saturate(rc.x * (0.70 + 0.75 * rn.r) + (rn.a - 0.5) * 0.35 * step(0.02, rc.x));
          alb = mix(alb, vec3(0.075, 0.20, 0.56), dye * 0.86);
          float trod = smoothstep(0.03, 0.30, rc.y) * (0.55 + 0.45 * rn.r), glaze = smoothstep(0.48, 0.92, rc.y + (rn.a - 0.5) * 0.35);
          alb *= mix(vec3(1.0), vec3(0.86, 0.895, 0.94), trod);
          alb = mix(alb, vec3(0.53, 0.645, 0.76), glaze * 0.34);
          tIce = max(tIce, glaze * 0.72);
        }
      }
    }
    // ---- (native) the snow trail map: grooves and prints darken to compressed blue-grey, berms catch the light
    if (uMisc2.w > 0.5) {
      trOn = trailFade(vWPos.xz) * (1.0 - smoothstep(70.0, 110.0, tDist)) * (1.0 - tRock);
      if (trOn > 0.001) {
#if SL_FX >= 3
        // parallax: march the view ray down into the grooves (a few steps close by, one offset further out)
        vec2 pxz = vWPos.xz;
        if (tDist < 25.0) {
          vec3 vv = -v;
          float dy = max(-vv.y, 0.25);
          float dPrev = 0.0, tPrev = 0.0;   // d = ray height - surface height (> 0: still above)
          for (int i = 1; i <= 6; i++) {
            float t = float(i) / 6.0 * 0.12 / dy;
            vec2 q = vWPos.xz + vv.xz * t;
            float d = -t * dy - trailHAt(q);
            if (d > 0.0) { pxz = q; } else {
              float a = dPrev / max(dPrev - d, 1e-5);
              pxz = mix(vWPos.xz + vv.xz * tPrev, q, saturate(a));
              break;
            }
            dPrev = d; tPrev = t;
          }
        }
        trT = trailTex(pxz);
#else
        vec2 pxz = vWPos.xz;
        trT = trailTex(pxz);
#endif
        trHc = trailH(trT);
        float fineK = trailFineK(pxz), e = mix(uTrail.w, max(uTrailF.w, tFw * 0.35), fineK);   // (as fine as the map, never finer than the pixel)
        trG = vec2(trailHAt(pxz + vec2(e, 0.0)) - trailHAt(pxz - vec2(e, 0.0)), trailHAt(pxz + vec2(0.0, e)) - trailHAt(pxz - vec2(0.0, e))) / (2.0 * e);
        float groove = saturate(trT.r * 3.0) * trOn, berm = saturate(trT.g * 2.0) * trOn, packedS = saturate(trT.b) * trOn;
        alb *= mix(vec3(1.0), vec3(0.84, 0.88, 0.93), groove * (0.55 + 0.45 * trT.a));
        alb *= 1.0 - packedS * 0.05;
        alb = mix(alb, vec3(0.93, 0.95, 0.98), berm * 0.4);
        tCav *= 1.0 - groove * 0.4;
        // (deep in a print the light has gone through the snow: blue)
        alb *= mix(vec3(1.0), vec3(0.80, 0.88, 0.985), smoothstep(0.18, 0.7, trT.r) * trOn * fineK * 0.8);
      }
    }
  }
  // ================= roughnessmap_fragment
  float rough = mix(0.58, 0.92, tRock);
  rough = mix(rough, 0.72, tGroomed);
#if TERRAIN_FX >= 1
  rough = mix(rough, 0.17, tIce);
#endif
  rough = mix(rough, 0.5, saturate(trT.b) * trOn);
  // ================= normal_fragment_maps
  vec3 pn;
  {
    vec3 wn = normalize(vNormal);
    float fade = 1.0 - smoothstep(30.0, 140.0, tDist);
    float fadeMid = 1.0 - smoothstep(60.0, 320.0, tDist);
    float onSnow = 1.0 - tRock;
    vec2 g = tRelG * (0.10 + 0.24 * smoothstep(60.0, 600.0, tDist)) * onSnow * (1.0 - 0.88 * tGroomed) * (1.0 - 0.55 * tTrod) * (1.0 - 0.35 * uSnowCover);   // (native: 0.42 -> 0.52, the wind relief reads)
#if TERRAIN_DETAIL >= 1
    if (fadeMid * onSnow > 0.0) {
      vec2 sq = ngrad((mat2(0.8, 0.6, -0.6, 0.8) * vWPos.xz) * vec2(0.04, 0.22)) * vec2(0.04, 0.22);
      g += (sq * mat2(0.8, 0.6, -0.6, 0.8)) * (0.12 + 0.3 * tCrust) * fadeMid * onSnow * (1.0 - tGroomed);
    }
    if (fade * onSnow > 0.0) g += ngrad(vWPos.xz * 3.5) * 0.04 * fade * onSnow;
#endif
#if TERRAIN_DETAIL >= 2
    {
      vec2 mp = vWPos.xz * 11.0;
      float mfw = length(fwidth(mp));
      float micro = (1.0 - smoothstep(6.0, 26.0, tDist)) * (1.0 - smoothstep(0.35, 0.8, mfw)) * onSnow;
      if (micro > 0.0) g += (ngrad(mp) * 0.6 + ngrad(mp * 2.7 + 3.1) * 0.4) * 0.03 * micro * (1.0 - 0.6 * tGroomed);
    }
#endif
#if TERRAIN_DETAIL >= 1
    // (native) the baked high-resolution snow map: crystals and grain at two rotated scales, crisp under the skis and
    // out to the mid ground (its mips + maximum anisotropy band-limit it, so it never shimmers; Balanced: 1024 px)
    {
#if TERRAIN_DETAIL >= 2
      float near = (1.0 - smoothstep(20.0, 80.0, tDist)) * onSnow;
#else
      float near = (1.0 - smoothstep(14.0, 50.0, tDist)) * onSnow;
#endif
#ifdef SL_SCANS
      // the scans of real snow: settled powder at two rotated scales, and the wind crust's ripples where it is scoured
      float mid = (1.0 - smoothstep(60.0, 200.0, tDist)) * onSnow;
      if (mid > 0.0) {
        const mat2 R1 = mat2(0.6, -0.8, 0.8, 0.6), R2 = mat2(0.94, 0.34, -0.34, 0.94);
        if (near > 0.0) {
          vec2 sa = vWPos.xz * (1.0 / 2.3), sb = (R1 * vWPos.xz) * (1.0 / 0.83) + 0.37;
          vec2 sg = (texture(uSnowTex, sa, uMisc3.x).rg - 0.5) * 0.85 + ((texture(uSnowTex, sb, uMisc3.x).rg - 0.5) * 0.45) * R1;
          g += sg * near * (1.0 - 0.72 * tGroomed) * (1.0 - 0.7 * tIce) * (1.0 - 0.4 * tCrust);
        }
        vec2 sw = (R2 * vWPos.xz) * (1.0 / 5.2) + 0.11, sv = (R2 * vWPos.xz) * (1.0 / 19.0) + 0.53;
        vec2 rg = (texture(uSnowTex, sw).ba - 0.5) * (0.09 + 0.42 * tCrust) + (texture(uSnowTex, sv).ba - 0.5) * (0.13 + 0.22 * tCrust);
        g += (rg * R2) * mid * (1.0 - 0.93 * tGroomed) * (1.0 - 0.5 * uSnowCover);
      }
#else
      if (near > 0.0) {
        vec2 sa = vWPos.xz * (1.0 / 1.6), sb = (mat2(0.6, -0.8, 0.8, 0.6) * vWPos.xz) * (1.0 / 0.55) + 0.37;
        vec4 ta = texture(uSnowTex, sa, uMisc3.x), tb = texture(uSnowTex, sb, uMisc3.x);
        vec2 sg = (ta.rg - 0.5) * 0.9 + ((tb.rg - 0.5) * 0.7) * mat2(0.6, -0.8, 0.8, 0.6);
        g += sg * 0.11 * near * (1.0 - 0.55 * tGroomed) * (1.0 - 0.7 * tIce);
      }
#endif
    }
#endif
    // (the tiller's grooves are 4.5 cm apart: seen underfoot and a few metres on, never as stripes down the hill; the
    // day's skiing has worn them away in patches)
    float cordKept = smoothstep(0.44, 0.68, nTexG(vWPos.xz * 0.045 + 2.2, tDx.xz * 0.045, tDy.xz * 0.045).r);
    float cordFade = (1.0 - smoothstep(14.0, 55.0, tDist)) * tGroomed * (1.0 - 0.9 * saturate(tTrk.a * 1.6 + tTrk.b)) * (1.0 - 0.85 * smoothstep(0.25, 0.95, uSnowCover)) * max(0.05 + 0.95 * cordKept, tEdgeK * smoothstep(-3.0, -1.4, tEdge) * step(0.002, vData.y) * step(vData.y, 0.998));
    if (cordFade > 0.004) {
      // (laid in one of 64 fixed directions, the two nearest to the run's own cross-faded, as the ski tracks are: turned
      // with the run point by point they shear, kilometres from the origin, and whole triangles of the ground lost them)
      vec2 pd = normalize(vData.zw + 1e-4);
      float qa = atan(pd.y, pd.x) * 10.1859164, qk = floor(qa), qf = smoothstep(0.40, 0.60, qa - qk);
      for (int i = 0; i < 2; i++) {
        float w = i == 0 ? 1.0 - qf : qf;
        if (w < 0.004) continue;
        float an = (qk + float(i)) / 10.1859164; vec2 pp = vec2(-sin(an), cos(an));
        float fw = (abs(dot(tDx.xz, pp)) + abs(dot(tDy.xz, pp))) / 0.045;
        g += pp * (cos(dot(vWPos.xz, pp) * 139.62634) * 0.22 * w * cordFade * (1.0 - smoothstep(0.15, 0.4, fw)));
      }
    }
#if TERRAIN_FX >= 1
    if (fade * onSnow > 0.0) {
      vec2 gq = mat2(0.6, -0.8, 0.8, 0.6) * vWPos.xz;
      vec2 gg = ngrad(gq * 1.37 + 5.3) * 0.032;
#if TERRAIN_FX >= 3
      gg += ngrad(gq * 7.9 + 1.1) * 0.016 * (1.0 - smoothstep(10.0, 40.0, tDist));
#endif
      g += gg * fade * onSnow * (1.0 - 0.5 * tGroomed);
    }
    g *= 1.0 - 0.8 * tIce;
#endif
    g += tTrk.xy * 1.9 + tEdgeG;
    // the trails: their slopes (and the snow inside them is smoother: the grain and corduroy are pressed flat)
    if (trOn > 0.001) {
      float flatT = saturate(trT.b * 1.5) * trOn;
      g *= 1.0 - flatT * 0.7;
      g += trG * trOn * 1.4;
    }
    vec3 rockN = tRockN;
#if TERRAIN_DETAIL >= 1
    if (tRock > 0.002 && tDist < 120.0) rockN += triGrad(vWPos, tTriW, 0.6) * 0.3 * (1.0 - smoothstep(30.0, 120.0, tDist));
#endif
    pn = normalize(wn + vec3(-g.x, 0.0, -g.y) + rockN * tRock);
#ifdef TDBG_NONRM
    pn = wn;
#endif
  }
  // ================= lighting (three's physical model) + terrain.js lights_fragment_end
  vec3 wn = normalize(vNormal);
#ifdef TDBG_NOSHADOW
  float sh = 1.0;
#else
  float sh = shadowAt(vRel, wn);
#endif
#if SL_FX >= 1 && SL_FX < 4 && !defined(SL_LOW)
  // (native) a boot's print close by lies in its own shadow: a march over the fine map toward the light, for the few
  // pixels inside a print only
  if (trOn > 0.01 && trT.r > 0.03 && tDist < 14.0 && uSunDir.y < 0.75) {
    float fk = trailFineK(vWPos.xz), lh = max(length(uSunDir.xz), 1e-3), occ = 0.0;
    if (fk > 0.01) {
      for (int i = 1; i <= 5; i++) {
        float t = float(i) * 0.026;
        occ = max(occ, saturate((trailHAt(vWPos.xz + uSunDir.xz / lh * t) - (trHc + uSunDir.y / lh * t)) * 60.0));
      }
      sh *= 1.0 - occ * 0.85 * trOn * fk;
    }
  }
#endif
#if SL_FX >= 4
  // (native) the grooves shade themselves in low sun: a short march over the trail heights toward the light
  if (trOn > 0.01 && tDist < 30.0 && uSunDir.y < 0.6) {
    vec3 l = uSunDir.xyz;
    float occ = 0.0;
    for (int i = 1; i <= 4; i++) {
      float t = float(i) * mix(0.05, 0.022, trailFineK(vWPos.xz));
      float h = trailHAt(vWPos.xz + l.xz * t / max(length(l.xz), 1e-3));
      occ = max(occ, saturate((h - (trHc + l.y / max(length(l.xz), 1e-3) * t)) * 40.0));
    }
    sh *= 1.0 - occ * 0.8 * trOn;
  }
#endif
  Lit L = lightSurface(alb, 0.0, rough, pn, v, sh, wn);
  float sunK = smoothstep(0.4, 2.8, dot(uSunColor.rgb / max(uHemiGround.w, 0.05), vec3(0.3333)) * uHemiGround.w);
  // (native) terrain.js's "cold sky-blue shade" tinted the (already blue) sky light again: (0.66, 0.8, 0.98) in the
  // sun. The same density, near neutral: the sky light itself gives the shade its cool
  // (Nov 14: a clearer sky blue in the shade again, on the snow only: the user missed the JS's blue shadows)
  L.iDiff *= mix(vec3(0.95, 0.96, 0.98), mix(vec3(0.76, 0.785, 0.81), vec3(0.7, 0.79, 0.94), 1.0 - tRock), sunK);
  float tTilt = pn.y - wn.y;
  // (close by a wall in the shade still shows its rock: the snow all round lights it up)
  float tNear = 1.0 - smoothstep(90.0, 420.0, tDist);
  L.iDiff *= mix(1.0, (mix(0.5, 0.74, tNear) + mix(0.65, 0.5, tNear) * tCav) * clamp(0.72 + 0.4 * pn.y + 1.4 * tTilt, mix(0.32, 0.78, tNear), 1.3) * (1.0 + 0.5 * tNear), tRock);
  L.iDiff *= mix(vec3(1.0), vec3(1.16, 1.22, 1.24), tRock * smoothstep(150.0, 900.0, tDist));   // (snow all round it lights it up)
  // the wind relief's hollows: lit by less of the sky, and what reaches them is its blue (not a grey stain)
  L.iDiff *= mix(vec3(1.0), mix(vec3(0.84, 0.88, 0.94), vec3(1.03), smoothstep(0.15, 0.85, tRelV)), (1.0 - tRock) * (0.35 + 0.65 * tRelK) * (1.0 - 0.8 * tGroomed));
  L.iDiff *= 1.0 - 0.22 * tTrk.b;
  float tSnowK = 1.0 - tRock;
  {
    float tNdl = saturate(dot(pn, uSunDir.xyz));
#if TERRAIN_FX >= 2
    vec3 tCool = mix(vec3(0.86, 0.93, 1.03), vec3(1.0), smoothstep(0.1, 1.0, tNdl));
#else
    vec3 tCool = mix(vec3(0.82, 0.91, 1.04), vec3(1.0), smoothstep(0.15, 1.0, tNdl));
#endif
    L.dDiff *= mix(vec3(1.0), tCool, sunK * tSnowK);
    // (sunlit snow exposed as a camera does, a step under white and a little warm: its tracks, ripples and rolls keep their tones)
    L.dDiff *= mix(vec3(1.0), vec3(0.90, 0.885, 0.86), sunK * tSnowK);
  }
  float tSpecK = tSnowK;
#if TERRAIN_FX >= 1
  tSpecK *= 1.0 - tIce;
#endif
  L.dSpec *= 1.0 - 0.65 * tSpecK;
  L.iSpec *= 1.0 - 0.45 * tSpecK;
  vec3 sunE = L.sunE;
#if TERRAIN_FX >= 1
  {
    float ndlS = dot(pn, uSunDir.xyz);
    float wrapE = saturate((ndlS + 0.4) / 1.4) - saturate(ndlS);
    L.dDiff += sunE * wrapE * vec3(0.66, 0.82, 1.0) * 0.5 * alb * RECIPROCAL_PI * tSnowK;
#if TERRAIN_FX >= 2
    float tBack = saturate(dot(-v, uSunDir.xyz));
    float tGrz = 1.0 - saturate(dot(pn, v));
    L.dSpec += sunE * (pow(tBack, 8.0) * tGrz * tGrz * saturate(ndlS + 0.2) * 0.05 * tSnowK * (1.0 - tIce) * (1.0 - 0.5 * uSnowCover));
#endif
  }
#endif
  // the trails: compressed snow scatters more light inside (bluer), the grooves see less of the sky
  if (trOn > 0.001) {
    float groove = saturate(trT.r * 3.0) * trOn;
    L.iDiff *= 1.0 - groove * 0.3;
    L.dDiff *= mix(vec3(1.0), vec3(0.9, 0.95, 1.0), groove);
  }
  // glints: sparse sun-facing ice facets, a few bright enough to bloom
#ifndef SL_LOW
  {
    vec2 gp1 = vWPos.xz * 16.0, gp2 = vWPos.xz * 4.5 + 0.5;
    float px1 = max(fwidth(gp1.x), fwidth(gp1.y)), px2 = max(fwidth(gp2.x), fwidth(gp2.y));
#if TERRAIN_DETAIL >= 2
    vec2 gp3 = vWPos.xz * 34.0 + 0.25;
    float px3 = max(fwidth(gp3.x), fwidth(gp3.y));
#endif
#if TERRAIN_FX >= 3
    vec2 gp4 = vWPos.xz * 1.6 + 0.75;
    float px4 = max(fwidth(gp4.x), fwidth(gp4.y));
#if TERRAIN_FX >= 4
    float sFade = (1.0 - tRock) * uSparkle * (1.0 - smoothstep(170.0, 260.0, tDist));
#else
    float sFade = (1.0 - tRock) * uSparkle * (1.0 - smoothstep(120.0, 200.0, tDist));
#endif
#else
    float sFade = (1.0 - tRock) * uSparkle * (1.0 - smoothstep(70.0, 120.0, tDist));
#endif
    sFade *= 1.0 - saturate(trT.b * 1.5) * trOn * 0.8;   // (packed snow in the tracks: few crystals left)
#ifdef TDBG_NOGLINT
    sFade = 0.0;
#endif
    if (sFade > 0.0 && uSunColor.w > 0.5) {
      vec3 gn = wn;
      vec3 H = normalize(uSunDir.xyz + v);
#if TERRAIN_DETAIL >= 1
      float spark = glint(gp1, px1, gn, H) + glint(gp2, px2, gn, H) * 0.8;
#else
      float spark = glint(gp2, px2, gn, H) * 1.3;
#endif
#if TERRAIN_DETAIL >= 2
      float graze = 1.0 - clamp(dot(gn, v), 0.0, 1.0);
      if (tDist < 28.0 && graze > 0.35) {
        vec3 gt = normalize(gn + vec3(tHash(ivec2(floor(gp3)) + ivec2(91, 7)) - 0.5, 0.0, tHash(ivec2(floor(gp3)) + ivec2(13, 57)) - 0.5) * 1.6);
        spark += glint(gp3, px3, gt, H) * 0.9 * smoothstep(0.35, 0.85, graze) * (1.0 - smoothstep(16.0, 28.0, tDist));
      }
#endif
#if TERRAIN_FX >= 3
      spark += glint(gp4, px4, gn, H) * 0.75 * smoothstep(45.0, 95.0, tDist);
#endif
      vec3 sunLit = L.dDiff / max(alb, vec3(0.05));
#if TERRAIN_FX >= 2
      vec3 gTint = 0.72 + 0.28 * cos(6.2832 * (tHash(ivec2(floor(gp1)) + ivec2(3, 71)) + vec3(0.0, 0.33, 0.67)));
      gTint = mix(vec3(1.0), gTint, 0.6 * (1.0 - smoothstep(4.0, 15.0, tDist)));
      L.dSpec += spark * sFade * 22.0 * sunLit * gTint;
#else
      L.dSpec += spark * sFade * 22.0 * sunLit;
#endif
    }
  }
#endif
#ifdef TDBG_NOLOCAL
  vec3 col = sumLit(L, 1.0);
#else
  vec3 col = sumLit(L, 1.0) + snowLights(alb, normalize(mix(pn, wn, 0.35 * tSnowK)), vRel);
#endif
  oColor = vec4(applyFog(col, vRel), 1.0);
#ifdef TDBG_FLAT
  oColor = vec4(alb, 1.0);
#endif
#ifdef TDBG_CONST
  oColor = vec4(0.5);
#endif
}
)GLSL";

} // namespace sl::shaders

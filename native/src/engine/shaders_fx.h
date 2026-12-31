// Effects programs: the snow trail stamps (world/snowtrails), soft lit particles (snow spray), the far forest's
// impostors, and the procedural texture bakes run once at start-up (the 2048 px snow and rock detail maps).
#pragma once

namespace sl::shaders {

// ---- trail stamps: instanced quads into the trail map (uv space of the toroidal map, [0,1] + wrap copies)
inline const char* kStampVS = R"GLSL(
layout(location = 0) in vec2 aCorner;     // -1..1
layout(location = 1) in vec4 aA;          // xy centre (map uv), zw half extent along / across (uv)
layout(location = 2) in vec4 aB;          // xy direction (unit, along), z kind, w strength
layout(location = 3) in vec4 aC;          // x along offset (m, tread phase), y metres per uv, z extra, w seed
out vec2 vLocal;                          // -1..1 across (x), along (y)
flat out vec4 vB;
flat out vec4 vC;
flat out vec2 vHalfM;                     // half extents in metres (along, across)
void main() {
  vec2 dir = aB.xy, side = vec2(-dir.y, dir.x);
  vec2 p = aA.xy + dir * aCorner.y * aA.z + side * aCorner.x * aA.w;
  vLocal = aCorner;
  vB = aB; vC = aC;
  vHalfM = aA.zw * aC.y;
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
inline const char* kStampFS = R"GLSL(
in vec2 vLocal;
flat in vec4 vB;
flat in vec4 vC;
flat in vec2 vHalfM;
out vec4 oColor;   // R groove depth, G berm, B packed, A freshness (max-blended)
uniform float uTexel;   // metres a texel of the map covers
float h1(float n) { return fract(sin(n * 127.1) * 43758.5453); }
float h2(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float vn2(vec2 p) { vec2 i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f); return mix(mix(h2(i), h2(i + vec2(1.0, 0.0)), f.x), mix(h2(i + vec2(0.0, 1.0)), h2(i + vec2(1.0, 1.0)), f.x), f.y); }
float smin2(float a, float b, float k) { float h = max(k - abs(a - b), 0.0) / k; return min(a, b) - h * h * k * 0.25; }
float box2(vec2 p, vec2 b, float r) { vec2 q = abs(p) - b + r; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r; }
void main() {
  int kind = int(vB.z + 0.5);
  float s = vB.w;
  float x = vLocal.x, y = vLocal.y;
  float am = y * vHalfM.x + vC.x;       // metres along (continuous along a track)
  float xm = x * vHalfM.y;              // metres across from the centre line
  vec4 o = vec4(0.0);
  if (kind == 0) {
    // ski groove: a rounded trough ~ the ski's width (the quad is 2x wider: the berm the edge throws up beside it)
    float w = vC.z;                      // half width of the ski (m)
    float u = abs(xm) / w;
    float trough = 1.0 - smoothstep(0.55, 1.0, u);
    float edgeCut = smoothstep(0.75, 1.0, u) * (1.0 - smoothstep(1.0, 1.15, u)) * 0.4;   // crisp edge wall
    float berm = smoothstep(1.0, 1.25, u) * (1.0 - smoothstep(1.35, 2.0, u));
    float endFade = 1.0 - smoothstep(0.85, 1.0, abs(y));
    o.r = (trough * 0.8 + edgeCut) * s;
    o.g = berm * s * 0.55 * (0.7 + 0.3 * h1(floor(am * 7.0) + vC.w));
    o.b = trough * s;
    o.a = max(trough, berm) * s;
    o *= endFade;
  } else if (kind == 9) {
    // a ski's whole length gone over the snow (world/snowtrails skiSweep), extra: its angle to the way it went. Along itself
    // it cuts a groove; the more it lies across, the wider and shallower it scrapes, in fine ridges along the ski
    // (W: the groove's half width, never less than the map can show, or it falls apart into beads; shallower for it)
    float sa = sin(vC.z), ca = cos(vC.z), as = abs(sa), HL = 0.16 + 0.64 * smoothstep(0.06, 0.32, as), W = max(0.048, uTexel * 1.2);
    float hh = max(vHalfM.x - HL * ca - 0.12, 0.0);   // (en: one mark runs well into the next, or a coarse map shows a dash for each)
    vec2 q = vec2(y * vHalfM.x, xm);
    float n = -q.x * sa + q.y * ca, u = q.x * ca + q.y * sa;
    float eb = abs(q.y) - (HL * as + W * ca), en = abs(n) - (hh * as + 1.5 * W), eu = abs(u) - (hh * ca + HL);
    float U = 1.0 + max(max(eb, en), eu) / W, B = 1.0 + eb / W;
    float in2 = 1.0 - smoothstep(-0.03, 0.03, max(en, eu)), slide = smoothstep(0.05, 0.40, as);
    float trough = 1.0 - smoothstep(0.55, 1.0, U);
    float edgeCut = smoothstep(0.75, 1.0, B) * (1.0 - smoothstep(1.0, 1.15, B)) * 0.4 * in2;
    float bw = 1.0 + 0.6 * slide;
    s *= mix(pow(0.048 / W, 0.7), 1.0, slide);
    float lumps = vn2(vec2(q.x * ca + vC.x * 3.0, n - vC.x) * 9.0 + vC.w);
    float berm = smoothstep(1.0, 1.0 + 0.25 * bw, B) * (1.0 - smoothstep(1.0 + 0.35 * bw, 1.0 + 1.0 * bw, B)) * in2 * mix(1.0, 0.45 + lumps, slide);
    float ph = n - vC.x, sharp = 1.0 - smoothstep(0.012, 0.045, uTexel);
    float ridge = mix(0.5, vn2(vec2(ph * 46.0, u * 1.7) + vC.w), sharp) * 0.6 + vn2(vec2(ph * 13.0, u * 1.1) + vC.w * 3.0) * 0.4;
    o.r = (trough * mix(0.8, 0.05 + 0.20 * ridge, slide) + edgeCut * (1.0 - 0.7 * slide)) * s;
    o.g = (berm * mix(0.52, 0.62, slide) + trough * slide * smoothstep(0.55, 0.85, ridge) * 0.12) * s;
    o.b = trough * mix(1.0, 0.42, slide) * s;
    o.a = max(trough, berm) * s;
  } else if (kind == 1) {
    // boot print: sole + heel, tread lugs across, a lip of snow round it
    vec2 q = vec2(xm, y * vHalfM.x);   // metres: across, along (toe at +y)
    float L = vHalfM.x;
    float t = q.y / L;                 // -1 heel .. 1 toe
    float wid = mix(0.045, 0.058, smoothstep(-0.6, 0.5, t)) * (1.0 - smoothstep(0.75, 1.0, t) * 0.55);
    float waist = 1.0 - 0.18 * exp(-pow((t + 0.25) * 4.0, 2.0));
    float dx = abs(q.x) / (wid * waist);
    float inside = (1.0 - smoothstep(0.85, 1.0, dx)) * (1.0 - smoothstep(0.9, 1.0, abs(t)));
    float lugs = 0.75 + 0.25 * step(0.5, fract(q.y * 38.0 + step(0.0, q.x) * 0.5));
    float lip = (1.0 - smoothstep(1.0, 1.45, max(dx, abs(t) * 0.96))) * (1.0 - inside);
    o.r = inside * lugs * s;
    o.g = lip * s * 0.5;
    o.b = inside * s;
    o.a = max(inside, lip) * s;
  } else if (kind == 2) {
    // snowmobile track: a wide band with cleats across, packed hard
    float u = abs(x);
    float band = 1.0 - smoothstep(0.8, 1.0, u);
    float cleat = 0.7 + 0.3 * smoothstep(0.35, 0.55, abs(fract(am * 1.4) - 0.5) * 2.0);
    float berm = smoothstep(0.95, 1.15, u) * (1.0 - smoothstep(1.2, 1.6, u));
    float endFade = 1.0 - smoothstep(0.85, 1.0, abs(y));
    o.r = band * cleat * s * 0.7;
    o.g = berm * s * 0.6;
    o.b = band * s;
    o.a = max(band, berm) * s;
    o *= endFade;
  } else if (kind == 3) {
    // tyre: a band with block tread (offset rows), shallow
    float u = abs(x);
    float band = 1.0 - smoothstep(0.82, 1.0, u);
    vec2 tq = vec2(xm * 14.0, am * 9.0);
    tq.x += step(0.5, fract(tq.y * 0.5)) * 0.5;
    float block = step(0.25, fract(tq.x)) * step(0.3, fract(tq.y));
    float berm = smoothstep(0.98, 1.15, u) * (1.0 - smoothstep(1.2, 1.7, u));
    float endFade = 1.0 - smoothstep(0.85, 1.0, abs(y));
    o.r = band * (0.45 + 0.55 * block) * s * 0.5;
    o.g = berm * s * 0.35;
    o.b = band * s;
    o.a = max(band, berm) * s;
    o *= endFade;
  } else if (kind == 4) {
    // a pile of thrown snow (hockey stop, the spray landing): a soft mound
    float r = length(vLocal);
    float m = 1.0 - smoothstep(0.2, 1.0, r);
    float lumps = 0.7 + 0.3 * h1(floor(xm * 18.0) * 17.0 + floor(am * 18.0) + vC.w);
    o.g = m * m * s * lumps;
    o.a = m * s;
  } else if (kind == 8) {
    // where a body landed or slid to a stop: an uneven hollow, the snow thrown up round it in lumps, no two alike
    vec2 m = vec2(xm, y * vHalfM.x) + vC.w * 7.3;
    float n1 = vn2(m * 2.4), n2 = vn2(m * 6.5 + 19.0), n3 = mix(0.5, vn2(m * 17.0 + 5.0), 1.0 - smoothstep(0.03, 0.09, uTexel));
    float l = length(vLocal), r = l * (0.74 + 0.66 * n1 + 0.26 * n2);
    float hollow = 1.0 - smoothstep(0.22, 0.70, r), out1 = 1.0 - smoothstep(0.74, 1.0, l);
    float rim = smoothstep(0.46, 0.70, r) * (1.0 - smoothstep(0.72, 1.05, r)) * smoothstep(0.28, 0.66, vn2(m * 3.4 + 41.0));
    float crumbs = smoothstep(0.66, 0.84, n3) * smoothstep(0.50, 0.66, r);
    // (shallow and churned up: deep and even it would read as a dark stain, in the shade above all)
    float lump = smoothstep(0.30, 0.72, vn2(m * 5.0 + 61.0) * 0.65 + n3 * 0.35);
    o.r = hollow * (0.07 + 0.24 * (1.0 - lump) + 0.05 * n3) * s;
    o.g = (rim * (0.45 + 0.55 * n3) * 0.75 + crumbs * 0.35 + hollow * lump * (0.12 + 0.25 * n3)) * out1 * s;
    o.b = hollow * s * 0.4;
    o.a = max(hollow * 0.6, rim) * out1 * s;
    o *= out1;
  } else if (kind == 6 || kind == 7) {
    // a sole pressed into the snow (6: a winter boot, 7: a ski boot); strength: how deep (1: 12 cm), extra: how soft
    // the snow is (its rim, the crumbs, the drag of a foot lifted through deep snow), seed < 0: the left foot
    float soft = vC.z, sd0 = abs(vC.w), foot = vC.w < 0.0 ? -1.0 : 1.0;
    vec2 q = vec2(xm * foot, y * vHalfM.x);   // across (outer side +), along (toe +), metres
    vec2 w = q + (vec2(vn2(q * 34.0 + sd0), vn2(q * 34.0 + sd0 + 31.0)) - 0.5) * 0.010 * soft;
    float d, floorH = 1.0;
    if (kind == 6) {
      vec2 b = (w - vec2(0.006, 0.066)) / vec2(0.049, 0.090), h = (w - vec2(0.0, -0.104)) / vec2(0.036, 0.052);
      float db = (length(b) - 1.0) * 0.049, dh = (length(h) - 1.0) * 0.036, dw = box2(w - vec2(0.004, -0.030), vec2(0.028, 0.075), 0.015);
      d = smin2(smin2(db, dw, 0.030), dh, 0.026);
      floorH = 0.86 + 0.20 * smoothstep(-0.055, -0.095, w.y) + 0.16 * smoothstep(0.07, 0.14, w.y) - 0.13 * exp(-pow((w.y + 0.035) / 0.030, 2.0));
      // the tread: chevrons under the ball, bars under the heel, the gap before the heel
      float ch = abs(fract((w.y + abs(w.x) * 0.75) / 0.030) - 0.5) * 2.0, ba = abs(fract(w.y / 0.026) - 0.5) * 2.0;
      float lug = w.y > -0.050 ? smoothstep(0.42, 0.66, ch) * smoothstep(0.003, 0.007, abs(w.x)) : smoothstep(0.36, 0.60, ba);
      floorH *= 1.0 - (0.10 + 0.26 * min(1.0, 0.055 / max(vB.w * 0.12, 0.012) * 0.35)) * (1.0 - lug) * smoothstep(-0.004, -0.011, d);
      floorH *= 1.0 - 0.45 * exp(-pow((w.y + 0.054) / 0.0055, 2.0));
    } else {
      // (ISO sole: a round toe, a waist under the arch, a rounder heel; no straight box)
      float toe = box2(w - vec2(0.0, 0.130), vec2(0.0345, 0.036), 0.026), heel = box2(w - vec2(0.0, -0.130), vec2(0.0335, 0.036), 0.022);
      float mb = (length((w - vec2(0.003, 0.062)) / vec2(0.047, 0.078)) - 1.0) * 0.047, mh = (length((w - vec2(0.0, -0.078)) / vec2(0.041, 0.066)) - 1.0) * 0.041;
      float mid = smin2(mb, mh, 0.030);
      d = smin2(smin2(toe, heel, 0.001), mid, 0.016);
      // hard plastic: the two flat pads of the binding deepest, the middle hardly touching
      float pad = 1.0 - smoothstep(-0.004, 0.003, min(toe, heel));
      floorH = mix(0.70, 1.0, pad);
      floorH *= 1.0 - 0.22 * pad * smoothstep(0.55, 0.8, abs(fract(w.y / 0.024) - 0.5) * 2.0);
      // in soft snow the whole shell goes in, not only its sole: a round toe, the broad ball, the round heel
      float ball = (length((w - vec2(0.004, 0.072)) / vec2(0.057, 0.102)) - 1.0) * 0.057, back = (length((w - vec2(0.0, -0.088)) / vec2(0.047, 0.080)) - 1.0) * 0.047;
      float shell = smoothstep(0.15, 0.55, soft);
      d = mix(d, smin2(ball, back, 0.045), shell);
      floorH = mix(floorH, 0.80 + 0.20 * smoothstep(0.02, 0.12, abs(w.y + 0.01)) - 0.05 * pad, shell);
    }
    if (uTexel > 0.03) { d = (length(q / vec2(0.06, 0.16)) - 1.0) * 0.07; floorH = 0.55; }   // (the coarse map of the whole run: a dent)
    float edge = 0.004 + 0.010 * soft;
    float in0 = 1.0 - smoothstep(-edge, 0.004, d);
    // the walls crumble in a little, lumps lie on the floor
    float crumb = vn2(q * 95.0 + sd0 * 3.0), lump = vn2(q * 46.0 + sd0);
    float dep = in0 * floorH * (1.0 - soft * 0.22 * smoothstep(0.60, 0.85, crumb) - 0.10 * (lump - 0.5));
    // the rim: snow squeezed up all round, more behind the toe and on the outside, broken into crumbs further out
    float side = 0.30 + 0.75 * smoothstep(0.25, 0.75, vn2(q * 19.0 + sd0 * 1.7)) + 0.30 * smoothstep(0.02, 0.12, q.y) + 0.15 * smoothstep(0.0, 0.05, q.x);
    float rim = exp(-pow((d - 0.012 - 0.008 * soft) / (0.007 + 0.012 * soft), 2.0)) * side * (0.45 + 0.85 * crumb * lump * 1.6);
    float bits = smoothstep(0.66, 0.80, crumb) * smoothstep(0.075, 0.02, d) * step(0.0, d) * 0.8;
    // the foot drawn out through deep snow: the heel's groove behind, the toe's scuff ahead
    float drag = 0.0;
    if (soft > 0.35) {
      float dk = smoothstep(0.35, 0.8, soft);
      float back = smoothstep(-0.31, -0.17, q.y) * step(q.y, -0.10) * (1.0 - smoothstep(0.010, 0.032, abs(q.x + 0.004 + (vn2(vec2(q.y * 22.0, sd0)) - 0.5) * 0.014)));
      float fore = smoothstep(0.33, 0.15, q.y) * step(0.10, q.y) * (1.0 - smoothstep(0.012, 0.036, abs(q.x - 0.004)));
      drag = max(back * 0.42, fore * 0.55) * dk * (0.7 + 0.5 * lump);
    }
    dep = max(dep, drag);
    o.r = dep * s;
    o.g = max(rim * (0.30 + 0.24 * soft), bits * (0.16 + 0.20 * soft)) * (1.0 - in0) * min(1.0, s * 2.2) * (1.0 - smoothstep(0.0, 0.5, drag));
    o.b = max(in0, drag) * min(1.0, 0.35 + s);
    o.a = max(in0, rim * 0.5) * min(1.0, 0.3 + s * 1.5);
    o *= 1.0 - smoothstep(0.93, 1.0, max(abs(x), abs(y)));
  } else {
    o = vec4(0.0);   // (kind 5: a clear, drawn with blending off)
  }
  oColor = o;
}
)GLSL";
inline const char* kTrailFadeFS = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform vec4 uFade;   // multiplied in (Blend::Multiply)
void main() { oColor = uFade; }
)GLSL";

// ---- soft, lit particles (snow spray, powder clouds): camera-facing quads, premultiplied alpha
inline const char* kParticleVS = R"GLSL(
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 aPos;    // xyz camera-relative, w size (m)
layout(location = 2) in vec4 aCol;    // rgb albedo, a opacity
layout(location = 3) in vec4 aMisc;   // x rotation, y softness, z kind (0 powder puff, 1 a clump of snow), w seed
out vec2 vUV;
out vec4 vCol;
out vec3 vRel;
out vec3 vCenter;
out vec4 vMisc;
void main() {
  float c = cos(aMisc.x), s = sin(aMisc.x);
  vec2 q = aCorner;
  if (aMisc.z > 4.5) q *= aMisc.z < 5.5 ? vec2(1.0, aMisc.w) : vec2(0.18 + 0.82 * abs(cos(aMisc.y)), 1.0);   // (a spark's streak: seed = its length / width; a shard turning over)
  vec2 k = mat2(c, s, -s, c) * q;
  vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]), up = vec3(uView[0][1], uView[1][1], uView[2][1]);
  if (aMisc.z > 2.5 && aMisc.z < 3.5) k.y *= aMisc.w;   // (a lamp's halo: seed = its height / width)
  if (aMisc.z < 0.5) k *= vec2(1.12, 0.72 + 0.34 * fract(aMisc.w * 5.7));   // (a wisp of dust is longer than it is high)
  vec3 p = aPos.xyz + (right * k.x + up * k.y) * aPos.w;
  vUV = aCorner;
  vCol = aCol;
  vRel = p;
  vCenter = aPos.xyz;
  vMisc = vec4(aMisc.y, aMisc.z, aMisc.w, aPos.w);
  gl_Position = uViewProj * vec4(p, 1.0);
}
)GLSL";
// Powder puffs: every particle is a little cloud — a sphere of snow dust whose edge is eaten by drifting noise (no
// disc outlines; overlapping puffs read as one billowing plume), shaded as a volume: the sun wraps round it, its
// far side falls into sky-blue shade, back-lit it glows at the rim (forward scattering), the scene's shadows and
// the lamps light it, it fades into whatever it touches (soft against the depth) and before the lens.
inline const char* kParticleFS = R"GLSL(
in vec2 vUV;
in vec4 vCol;
in vec3 vRel;
in vec3 vCenter;
in vec4 vMisc;     // x softness, y kind, z seed, w size
out vec4 oColor;
uniform sampler2D uDepth;
uniform vec2 uNearFar;
void main() {
  float r = length(vUV);
  if (r > 1.0) discard;
  float a, grain = 0.0;
  float hgt = sqrt(max(1.0 - r * r, 0.0));
  if (vMisc.y > 4.5) {
    // what flies off a car that hits something (game/crash_fx)
    float d5 = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x, n5 = uNearFar.x, f5 = uNearFar.y;
    if (2.0 * n5 * f5 / (f5 + n5 - (d5 * 2.0 - 1.0) * (f5 - n5)) < dot(vRel, uCamFwd.xyz) - 0.02) discard;
    if (vMisc.y < 5.5) {
      // a spark: brightest at its head, thinning out behind it
      float tail = saturate(0.5 + 0.5 * vUV.y);
      oColor = vec4(vCol.rgb * (vCol.a * exp(-vUV.x * vUV.x * 5.0) * tail * tail), 0.0);
      return;
    }
    // a shard: three broken edges round its middle, flat, lit from the side it turns to us
    float s5 = fract(vMisc.z), t5 = vMisc.x, edge = 1.0;
    for (int i = 0; i < 3; i++) {
      float an = s5 * 6.2832 + float(i) * 2.0944 + 0.8 * sin(s5 * 40.0 + float(i) * 2.4);
      edge = min(edge, 0.3 + 0.32 * fract(s5 * (13.7 + float(i) * 5.3)) - dot(vUV, vec2(cos(an), sin(an))));
    }
    if (edge < 0.0) discard;
    vec3 n6 = normalize(vec3(sin(t5 * 1.3 + s5 * 9.0), 0.25 + abs(cos(t5)), cos(t5 * 0.7 + s5 * 17.0))), v6 = normalize(-vRel);
    float sh6 = shadowAt(vCenter, vec3(0.0, 1.0, 0.0));
    vec3 e6 = uSunColor.rgb * (sh6 * abs(dot(n6, uSunDir.xyz)) * RECIPROCAL_PI) + (envIrradiance(n6) + hemiIrradiance(n6)) * RECIPROCAL_PI;
    uvec4 cell6 = slLamps(vCenter);
    for (int k = 0; k < SL_MAX_LIGHTS; k++) {
      int i = slLamp(cell6, k);
      if (i > 127) break;
      vec4 la = uLight[i * 3], lb = uLight[i * 3 + 1], lc = uLight[i * 3 + 2];
      vec3 dl = la.xyz - vCenter;
      float d2 = dot(dl, dl);
      if (d2 > la.w * la.w) continue;
      vec3 l6 = dl / sqrt(max(d2, 1e-6));
      float win = 1.0 - d2 * d2 / (la.w * la.w * la.w * la.w), cone = lb.w < -1.5 ? 1.0 : smoothstep(lb.w, lc.w, dot(-l6, lc.xyz));
      e6 += lb.rgb * (win * win / (d2 + 1.0) * cone * abs(dot(n6, l6)) * RECIPROCAL_PI);
    }
    // (glass lets most of the light through and flashes when a face throws the sun at the eye)
    bool glass = vMisc.z >= 1.0;
    float flash = pow(saturate(abs(dot(n6, normalize(uSunDir.xyz + v6)))), glass ? 90.0 : 24.0) * sh6 * (glass ? 2.4 : 0.12);
    float a6 = vCol.a * (glass ? 0.5 + 0.4 * smoothstep(0.12, 0.0, edge) : 1.0);
    oColor = vec4(applyFog(vCol.rgb * e6 * (glass ? 1.3 : 1.0), vRel) * a6 + uSunColor.rgb * (flash * vCol.a), a6);
    return;
  }
  if (vMisc.y > 3.5) {
    // an ice crystal: turning over as it falls, it flashes when a face throws the sun at the eye; a small star
    float d1 = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x, n1 = uNearFar.x, f1 = uNearFar.y;
    if (2.0 * n1 * f1 / (f1 + n1 - (d1 * 2.0 - 1.0) * (f1 - n1)) < dot(vRel, uCamFwd.xyz)) discard;
    float tw = pow(abs(sin(uCamPos.w * (5.0 + 9.0 * vMisc.z) + vMisc.z * 61.0)), 14.0);
    float star = max(1.0 - r * 1.6, 0.0) + 0.55 * max(0.0, 1.0 - 9.0 * min(abs(vUV.x), abs(vUV.y))) * (1.0 - r);
    vec3 lit = uSunColor.rgb * (0.15 + 0.85 * shadowAt(vCenter, vec3(0.0, 1.0, 0.0))) * (0.05 + 1.1 * tw);
    uvec4 cell4 = slLamps(vCenter);
    for (int k = 0; k < SL_MAX_LIGHTS; k++) {
      int i = slLamp(cell4, k);
      if (i > 127) break;
      vec4 la = uLight[i * 3], lb = uLight[i * 3 + 1], lc = uLight[i * 3 + 2];
      vec3 dl = la.xyz - vCenter;
      float d2 = dot(dl, dl);
      if (d2 > la.w * la.w) continue;
      float win = 1.0 - d2 * d2 / (la.w * la.w * la.w * la.w);
      float cone = lb.w < -1.5 ? 1.0 : smoothstep(lb.w, lc.w, dot(-normalize(dl), lc.xyz));
      lit += lb.rgb * (win * win / (d2 + 1.0) * cone * (0.05 + 0.5 * tw));
    }
    oColor = vec4(lit * star * vCol.a, 0.0);
    return;
  }
  if (vMisc.y > 2.5) {
    // a lamp's glow (carlights.js's halo sprites): a hot core and a soft halo, added to the image; it sinks into the
    // bodywork it touches and never shows as a quad
    float d0 = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x;
    float nn = uNearFar.x, ff = uNearFar.y;
    float sz0 = 2.0 * nn * ff / (ff + nn - (d0 * 2.0 - 1.0) * (ff - nn));
    float pz0 = dot(vRel, uCamFwd.xyz);
    float k = saturate((sz0 - pz0) / max(vMisc.x, 0.02) + 0.35) * vCol.a;
    // (carlights.js haloTexture: a bright core falling off fast, then a long soft skirt)
    float glow = r < 0.1 ? mix(1.0, 0.7, r / 0.1) : r < 0.28 ? mix(0.7, 0.28, (r - 0.1) / 0.18) : r < 0.55 ? mix(0.28, 0.08, (r - 0.28) / 0.27) : mix(0.08, 0.0, (r - 0.55) / 0.45);
    oColor = vec4(vCol.rgb * glow * k, 0.0);
    return;
  }
  if (vMisc.y > 0.5 && vMisc.y < 1.5) {
    // a clump: a small body of snow with a crumbled edge (a clean disc when one flew past the lens); right before the
    // eye it is gone: nobody sees a snowball in focus there
    float cn = texture(uSkyNoise, vUV * 0.21 + vec2(vMisc.z * 3.7, vMisc.z * 9.1)).r * 0.6 + texture(uSkyNoise, vUV * 0.63 + vec2(vMisc.z * 5.3, vMisc.z * 2.9)).g * 0.4;
    // (crumbs of every shape: longer than wide, corners and bites, never a bead)
    float rc = length(vUV * vec2(1.0, 1.15 + 1.1 * fract(vMisc.z * 13.7)));
    float ce = 0.12 + 1.15 * cn;
    a = 1.0 - smoothstep(ce - 0.16, min(ce + 0.10, 1.0), rc);
    a *= 1.0 - smoothstep(0.045, 0.13, vMisc.w / max(dot(vRel, uCamFwd.xyz), 0.05));
  } else {
    // (the noise used to span one cell over the whole puff and the alpha ran into a plateau: every puff a round disc.
    // Now four cells and two finer octaves, warped, over a soft bell: torn wisps with no outline)
    vec2 q = vUV * (0.30 + 0.12 * fract(vMisc.z * 7.31)) + vec2(vMisc.z * 3.7, vMisc.z * 9.1) + uCamPos.w * vec2(0.013, 0.009);
    q += (vec2(texture(uSkyNoise, q * 0.7 + vec2(0.13, 0.0)).g, texture(uSkyNoise, q * 0.7 + vec2(0.0, 0.41)).r) - 0.5) * 0.22;
    float n = texture(uSkyNoise, q).r * 0.5 + texture(uSkyNoise, q * 2.7 + 0.31).g * 0.32 + texture(uSkyNoise, q * 6.3 + vec2(0.7, 0.2)).r * 0.18;
    // (Dec 26 2026: a puff on its own still showed as a round ball: its outline now bulges and sinks with the noise, and
    // it is torn from the edge inward)
    float lobe = saturate((texture(uSkyNoise, q * 0.8 + vec2(0.57, 0.23)).r - 0.5) * 2.8 + 0.5), rw = r * (0.68 + 0.95 * lobe);
    n = saturate((n - 0.5) * 2.5 + 0.5);
    float body = exp(-rw * rw * 3.0) * (1.0 - smoothstep(0.66, 0.98, r));
    a = min(max(0.0, body - 0.55 * (1.0 - n) * (1.0 - body * 0.6)) * 1.6, 1.0);
    // (close by, dust is grains in threads, not smoke: a fine structure of a few centimetres, gone with the distance)
    vec2 g2 = vUV * vMisc.w * vec2(3.4, 1.9) + vec2(vMisc.z * 1.7, vMisc.z * 4.3) - uCamPos.w * vec2(0.0, 0.07);
    float th = texture(uSkyNoise, g2).g * 0.55 + texture(uSkyNoise, g2 * 3.1 + 0.4).r * 0.45, close = smoothstep(14.0, 3.0, dot(vRel, uCamFwd.xyz));
    a = a * a * (1.6 - 0.6 * a) * mix(0.92, 0.45 + 1.0 * smoothstep(0.34, 0.66, th), 0.75 * close);
    a = min(a, 1.0);
    grain = (n - 0.5) * 0.16;
    if (vMisc.y > 1.5) a *= body;   // (the guns' fine mist: no outline at all)
  }
  a *= vCol.a;
  // soft against the scene depth, and no hard slab in front of the lens
  float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x;
  float n0 = uNearFar.x, f0 = uNearFar.y;
  float sz = 2.0 * n0 * f0 / (f0 + n0 - (d * 2.0 - 1.0) * (f0 - n0));
  float pz = dot(vRel, uCamFwd.xyz);
  a *= saturate((sz - pz) / max(vMisc.x, 0.02));
  a *= saturate((pz - 0.25) / max(0.5, vMisc.w * 0.8));
  if (vMisc.y < 0.5) a *= saturate((pz - 0.9) / 2.6);   // (dust right before the lens would be a grey veil over everything)
  if (a < 0.003) discard;
  // the puff as a small volume: a normal bulging toward the eye
  vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]), up = vec3(uView[0][1], uView[1][1], uView[2][1]);
  vec3 toEye = normalize(-vCenter);
  float bulge = vMisc.y < 0.5 ? 0.6 : 1.0;   // (dust: hardly a body, no ball's light and dark side)
  vec3 N = normalize((right * vUV.x + up * vUV.y) * bulge + toEye * (hgt + 0.25));
  vec3 v = normalize(-vRel);
  float ndl = dot(N, uSunDir.xyz);
  float wrap = saturate((ndl + 0.75) / 1.75);
  float back = pow(saturate(dot(-v, uSunDir.xyz)), 5.0);
  float sh = 0.45 + 0.55 * shadowAt(vCenter, vec3(0.0, 1.0, 0.0));
  vec3 sun = uSunColor.rgb * sh * (0.1 + 0.2 * wrap + 0.75 * back * (0.45 + 0.55 * r));
  // (dust lets the sky's light in from above on every side: lit by what stood behind the eye it was grey smoke before a
  // dark wood, darker than the snow it came from)
  vec3 aN = vMisc.y < 0.5 ? normalize(N * 0.35 + vec3(0.0, 1.0, 0.0)) : N;
  vec3 amb = (envIrradiance(aN) * 1.1 + hemiIrradiance(aN)) * RECIPROCAL_PI * (0.8 + 0.2 * hgt);
  // the lamps and floodlights round it: snow dust scatters their light through and through (no dark side: with a
  // surface's cosine the spray stood as black smoke before a floodlit run), and the lit snow under it shines up into it
  vec3 col = vCol.rgb * (sun + amb) * (1.0 + grain);
  uvec4 cell = slLamps(vRel);
  for (int k = 0; k < SL_MAX_LIGHTS; k++) {
    int i = slLamp(cell, k);
    if (i > 127) break;
    vec4 la = uLight[i * 3], lb = uLight[i * 3 + 1], lc = uLight[i * 3 + 2];
    vec3 dl = la.xyz - vRel;
    float dist = length(dl);
    if (dist > la.w) continue;
    vec3 l = dl / max(dist, 1e-3);
    float win = clamp(1.0 - pow(dist / la.w, 4.0), 0.0, 1.0);
    // (a floodlight's snow shines up into the spray from all round; the lamp on your helmet, a metre away, lights what is in its
    // beam: the dust behind you glowed like a lamp of its own at night)
    float cone = lb.w < -1.5 ? 1.0 : mix(0.22 * smoothstep(4.0, 12.0, dist), 1.0, smoothstep(lb.w, lc.w, dot(-l, lc.xyz)));
    vec3 add = vCol.rgb * lb.rgb * (win * win / (dist * dist + 1.0) * cone * (0.62 + 0.38 * dot(N, l)) * RECIPROCAL_PI * 1.6);
    col += add * min(1.0, 1.3 / max(max(add.r, max(add.g, add.b)), 1e-3));
  }
  if (vMisc.y > 1.5) col += vCol.rgb * (0.02 + 0.13 * uMisc.x);   // (a snow gun's plume: pale in its own floodlight / the moonlight, snowmaking.js)
  col = applyFog(col, vRel);
  oColor = vec4(col * a, a);
}
)GLSL";

// ---- snowfall (atmosphere.js makeSnow, on the GPU): flakes in a 46 m box that wraps round the camera, each with
// its own fall speed, flutter and tumble; drawn as quads with a size in metres (so the layers part with parallax),
// never under ~1.6 px (smaller ones keep the size and thin out instead: no sparkling noise in the distance), faded
// before the lens and toward the far side of the box, sheared a little along their motion (a blizzard's streaks,
// sleet's falling lines), lit by the sun, the sky and the lamps round them.
inline const char* kSnowVS = R"GLSL(
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 aSeed;   // xyz position in the unit box, w rank 0..1
uniform vec4 uSnowOff;    // xyz the air's drift (m, accumulated), w time (s)
uniform vec4 uSnowP;      // x snowfall 0..1, y rain 0..1, z box size (m), w -
uniform vec4 uSnowVel;    // xyz the air's velocity (m/s), w shutter (s)
uniform mat4 uSnowDry;    // the cabin the camera is in, as a box -1 .. 1 (all 0: none)
out vec2 vC;
out vec4 vP;              // x alpha, y rotation, z lens blur, w small (soft dot)
out vec3 vCol;
out float vRain;
out float vSeed;
void main() {
  float B = uSnowP.z, t = uSnowOff.w;
  float seed = fract(aSeed.w * 97.13);
  float fall = 0.7 + seed * 0.7;                         // heavier flakes fall faster
  vec3 drift = vec3(uSnowOff.x, -fall * uSnowOff.y, uSnowOff.z);
  vec2 fl = vec2(sin(t * (0.6 + seed) + aSeed.y * 40.0), cos(t * (0.5 + seed * 0.7) + aSeed.x * 40.0));
  drift.xz += fl * 0.8;                                  // flutter
  float crystal = step(0.5, uSnowP.w), nearK = (1.0 - crystal) * step(fract(aSeed.w * 613.7), 0.45);
  B *= mix(1.0, 0.5, nearK);                             // (close to two in five fall in the 23 m round you: there a snowfall looks dense)
  vec3 cell = aSeed.xyz * B;
  float rank = aSeed.w * max(uSnowP.w, 1.0);
  float rot = t * (seed - 0.5) * 3.0 + seed * 40.0;
  if (crystal > 0.5) {
    // atmosphere.js updateCrystals: the flakes closest to the camera, wet clumps tumbling in a 7 m box
    // (fall 0.7 .. 1.3, a slow sway of 0.35 m, 3.5 .. 8 cm across)
    float ph = fract(aSeed.w * 517.3) * 6.28;
    fall = 0.7 + fract(aSeed.w * 211.7) * 0.6;
    drift = vec3(uSnowOff.x + sin(t * 0.9 + ph) * 0.35, -fall * uSnowOff.y, uSnowOff.z + cos(t * 0.7 + ph) * 0.35);
    rot = t * (fract(aSeed.w * 97.13) - 0.5) * 3.0 + ph;
  }
  vec3 wp = mod(cell + drift - uCamPos.xyz + B * 0.5, B) - B * 0.5;   // camera-relative
  float d = max(dot(wp, uCamFwd.xyz), 0.0);                            // (-mv.z)
  float pxPerM = uRes.y * 0.5 / (uCamFwd.w * max(d, 0.02));
  float size, alpha, px;
  if (crystal > 0.5) {
    size = 0.010 + 0.012 * pow(fract(aSeed.w * 431.9), 2.0);   // metres (3.5 .. 8 cm lumps until Dec 31 2026)
    px = size * pxPerM;
    alpha = step(rank + 1e-4, uSnowP.x) * step(uSnowP.y, 0.5) * 0.9 * smoothstep(0.1, 0.3, d);
  } else {
    // flake diameter (big wet flakes; heavy snow falls in bigger, wetter ones; a rain streak is longer), drawn as the
    // web game's points: gl_PointSize = clamp(size * projectionMatrix[1][1] * 1500 / d, 2, 96) px
    // (Dec 31 2026, the user: "way too much, more realistic and a lot less": they were 3 to 6 cm across. Mostly fine ones now, few big)
    size = (0.0065 + 0.0135 * pow(fract(aSeed.w * 431.9), 2.2)) * (0.85 + 0.35 * uSnowP.x) * (1.0 + 3.5 * uSnowP.y);
    // (the web game's 1500 / d made the near flakes up to 96 px: the user found them huge. Here a flake keeps its real
    // projected size, a little enlarged so it reads, capped by the screen's height)
    float kRes = uRes.y / 1080.0;
    float px0 = size * pxPerM * 1.4;
    px = clamp(px0, 1.4 * kRes, 15.0 * kRes);
    size = px / pxPerM;
    float thin = clamp(px0 / (1.4 * kRes), 0.30, 1.0);   // (too small to draw: it keeps its size and thins out)
    // strictly rank < snow: nothing at all falls when it does not snow
    alpha = step(rank + 1e-4, uSnowP.x) * smoothstep(0.12, 0.5, d) * (1.0 - smoothstep(18.0, 23.0, d / mix(1.0, 0.5, nearK))) * thin;
  }
  if (slClipped(wp)) alpha = 0.0;   // (a window's view: no snow falls inside the house you look out of)
  vec4 dry = uSnowDry * vec4(wp, 1.0);
  if (dry.w > 0.5 && max(abs(dry.x), max(abs(dry.y), abs(dry.z))) < 1.0) alpha = 0.0;   // (nor inside the bus, train or car you sit in)
  float cr = cos(rot), sr = sin(rot);
  vec2 k = mat2(cr, sr, -sr, cr) * aCorner;
  // (a crystal is a flattened clump, y x 0.55, tumbling in 3D: seen flat or edge-on in turn)
  if (crystal > 0.5) k.y *= 0.55 + 0.45 * abs(cos(t * (1.3 + seed * 2.2) + seed * 17.0));
  vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]), up = vec3(uView[0][1], uView[1][1], uView[2][1]);
  // (what it moves past you while the shutter is open: skiing fast the flakes are short strokes)
  vec3 rel = uSnowVel.xyz + vec3(0.0, uSnowVel.y * (fall - 1.0), 0.0);
  vec2 st = vec2(dot(rel, right), dot(rel, up)) * uSnowVel.w;
  float sl = length(st), str = clamp(sl / max(size, 1e-4), 0.0, 5.0) * (1.0 - step(0.5, uSnowP.y));
  if (str > 0.25) { vec2 a = st / sl; k += a * (dot(k, a) * str); alpha /= 1.0 + 0.55 * str; }
  vec3 p = wp + (right * k.x + up * k.y) * (size * 0.5);
  vC = aCorner;
  vSeed = fract(aSeed.w * 731.3);
  vRain = uSnowP.y;
  vP = vec4(alpha, rot, crystal > 0.5 ? 0.0 : 1.0 - smoothstep(0.25, 1.6, d), crystal > 0.5 ? 0.5 : 1.0 - smoothstep(5.0, 12.0, px));   // (a crystal: a soft-edged clump)
  // light: the sun through the flake (brighter against the sun), the sky, and the lamps near it
  vec3 v = normalize(-wp);
  float back = pow(max(dot(-v, uSunDir.xyz), 0.0), 4.0);
  // (the sky's irradiance from above: the SH of the lighting chunk for n = +y, and the hemisphere light's sky colour)
  vec3 skyE = max(uSH[0].rgb * 0.886227 + uSH[1].rgb * 1.023328 - uSH[6].rgb * 0.247708 - uSH[8].rgb * 0.429043, vec3(0.0)) * uHemiSky.w;
  // atmosphere.js: col = uAmbient * 1.25 + uLight * 0.55, uLight = the sun's colour x intensity / 3.4, uAmbient = the
  // hemisphere light's colour x lerp(0.12, 0.9, day): the same white for every flake, whatever is behind it
  vec3 hemiC = uHemiSky.rgb / max(max(uHemiSky.r, uHemiSky.g), max(uHemiSky.b, 1e-4));
  vec3 col = hemiC * (mix(0.12, 0.9, uTrueSun.w) * 1.25) + uSunColor.rgb * (uSunColor.w * 0.55 / 3.4) + skyE * 0.0 * back;
  uvec4 lmp4 = slLamps(wp);
  for (int k = 0; k < SL_MAX_LIGHTS; k++) {
    int i = slLamp(lmp4, k);
    if (i > 127) break;
    vec4 la = uLight[i * 3], lb = uLight[i * 3 + 1], lc = uLight[i * 3 + 2];
    vec3 dl = la.xyz - wp;
    float ld = length(dl);
    if (ld > la.w) continue;
    float win = clamp(1.0 - pow(ld / la.w, 4.0), 0.0, 1.0);
    float spot = lb.w < -1.5 ? 1.0 : smoothstep(lb.w, lc.w, dot(-dl / max(ld, 1e-3), lc.xyz));
    vec3 add = lb.rgb * (win * win / (ld * ld + 1.0) * spot * 0.22);
    col += add * min(1.0, 1.1 / max(max(add.r, max(add.g, add.b)), 1e-3));   // (right before a lamp a flake is lit white, no more: your helmet's would blind you)
  }
  // (against a bright overcast sky a flake is a grey speck, not a light: its own shade grows with the snowfall)
  // (by day a flake is the brightest thing in the grey air: at least half again as bright as the haze behind it, so
  // the snowfall reads against the sky, the far slopes and the trees; against sunlit snow its soft blue-grey edge does)
  // (the web game writes this colour straight to the canvas, past its tone mapping: there it is white by day. Here the
  // flakes go through the exposure and the tone map with the scene: lifted so they come out the same white)
  col = mix(col, vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.98, 1.0, 1.03), 0.75 * uSnowP.x);   // (under a grey sky they are white, not the sun's yellow)
  vCol = col * (crystal > 0.5 ? 1.7 : 3.0);   // (a crystal is a lit white clump, shaded: not blown out)
  gl_Position = uViewProj * vec4(p, 1.0);
}
)GLSL";
inline const char* kSnowFS = R"GLSL(
in vec2 vC;
in vec4 vP;
in vec3 vCol;
in float vRain;
in float vSeed;
out vec4 oColor;
void main() {
  vec2 c = vC * 0.5;
  float lc = length(c);
  if (lc > 0.5) discard;
  if (vRain > 0.5) {   // sleet: a thin, faint falling streak
    float st = (1.0 - smoothstep(0.015, 0.06, abs(c.x))) * (1.0 - smoothstep(0.2, 0.5, abs(c.y))) * vP.x;
    if (st < 0.02) discard;
    oColor = vec4(vCol * 0.9 * st * 0.5, st * 0.5);
    return;
  }
  // an irregular soft speck (a clump of crystals, never a star: up close that reads as an icon), its outline
  // wobbling with its own spin; a soft disc when it is only a few pixels; an out-of-focus disc before the lens
  // (a few crystals caught in each other: three soft lobes, other ones in every flake. One lobed circle for all of them read
  // as rows of little hearts)
  float a1 = vSeed * 6.2832, a2 = a1 + 1.7 + 1.6 * fract(vSeed * 7.3), a3 = a2 + 1.5 + 1.8 * fract(vSeed * 13.1);
  float s1 = 0.17 + 0.09 * fract(vSeed * 3.7), s2 = 0.13 + 0.10 * fract(vSeed * 5.9), s3 = 0.10 + 0.09 * fract(vSeed * 11.7);
  float f1 = length(c - vec2(cos(a1), sin(a1)) * 0.10) / s1, f2 = length(c - vec2(cos(a2), sin(a2)) * 0.17) / s2, f3 = length(c - vec2(cos(a3), sin(a3)) * 0.21) / s3;
  float shape = 1.0 - (1.0 - exp(-f1 * f1 * 1.2)) * (1.0 - 0.9 * exp(-f2 * f2 * 1.3)) * (1.0 - 0.8 * exp(-f3 * f3 * 1.4));
  shape = smoothstep(0.10, 0.75, shape) * (1.0 - smoothstep(0.40, 0.5, lc));
  float disc = 1.0 - smoothstep(0.0, 0.5, lc);                // soft bokeh disc for very close flakes
  float a = mix(mix(shape, disc, vP.w), disc * 0.55, vP.z) * vP.x;
  if (a < 0.02) discard;
  // lit on its face, shaded toward its rim: white against dark trees, and its greyer rim still shows against
  // bright snow and an overcast sky
  // (two tones: a light core that shows against trees and the grey air, and a darker blue-grey rim that shows
  // against sunlit snow and a bright sky: by day the snowfall reads everywhere without glowing)
  float rim = smoothstep(0.12, 0.48, lc) * (1.0 - vP.z);
  vec3 col = vCol * mix(1.10, 0.86, rim);   // (a darker rim made grey specks of them in front of bright snow)
  a *= 0.9;
  // (a flake lets the light behind it through: before the bright patch of your lamp the unlit ones were grey dirt)
  oColor = vec4(col * a, a * mix(0.40, 0.75, uTrueSun.w));
}
)GLSL";

// ---- valley mist (native; atmosphere.js makeMist / placeMist are camera-facing cards in the valleys): a ray-marched
// layer of mist that hugs the ground, thicker in the floors that lie below their surroundings (the ground map's fine
// level against its ~1 km mean), broken into slowly drifting banks; lit by the sun with a forward-scattering lobe
// (the air glows toward the sun), shadowed by the terrain / trees / clouds near the camera (shafts through the
// mist), and by the sky. Drawn at half resolution after the resolve, upsampled depth-aware (kMistUpFS).
inline const char* kMistFS = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform mat4 uInvViewProj;
uniform sampler2D uDepth;
uniform sampler2D uGround;   // R: ground height (m; its higher mips: the regional mean), G: the valley floor's level round about
uniform vec2 uNearFar;
uniform vec4 uGroundMap;     // xy the map's centre (world xz), z 1 / span, w texels across
uniform vec4 uMist;          // x amount 0..1, y layer scale height (m), zw drift (noise uv)
uniform vec4 uMist2;         // x fair weather 0..1 (the village and the air round the camera stay clear), y steps, z extinction (1/m), w the mist sea's depth over the valley floors (m)
float groundAt(vec2 xz, float lod) { return textureLod(uGround, (xz - uGroundMap.xy) * uGroundMap.z + 0.5, lod).r; }
float mistDensity(vec3 p, float camD) {
  vec2 uv = (p.xz - uGroundMap.xy) * uGroundMap.z;
  float edge = 1.0 - smoothstep(0.4, 0.49, max(abs(uv.x), abs(uv.y)));
  if (edge <= 0.0) return 0.0;
  vec2 gf = textureLod(uGround, uv + 0.5, 0.0).rg;
  float hag = p.y - gf.x, hv = p.y - gf.y;
  float H = uMist.y;
  if (hag > H * 5.0 && hv > uMist2.w + 120.0) return 0.0;
  float G = textureLod(uGround, uv + 0.5, 3.6).r;
  float valley = smoothstep(-12.0, 70.0, G - gf.x);
  H *= 0.5 + valley;
  vec2 q = p.xz * 0.0011 + uMist.zw + vec2(p.y * 0.0021, -p.y * 0.0013);
  float n = textureLod(uSkyNoise, q, 0.0).r * 0.62 + textureLod(uSkyNoise, q * 3.3 + 0.37, 0.0).g * 0.38;
  // fair weather: wisps that hug the floors lying below their surroundings
  float covF = mix(0.66, 0.34, uMist.x);
  float wisps = smoothstep(covF, covF + 0.22, n * (0.6 + 0.62 * valley)) * exp(-max(hag, 0.0) / H);
  // misty weather: a sea of mist that fills the valleys to its ceiling (billowing, thinner toward the top, denser
  // banks drifting through it); above it the air is clear and the peaks stand out
  float top = uMist2.w + (n - 0.5) * 170.0;
  float sea = (1.0 - smoothstep(-90.0, 20.0, hv - top)) * (0.45 + 0.55 * smoothstep(0.3, 0.62, n)) * (0.55 + 0.45 * exp(-max(hag, 0.0) / 120.0));
  float bank = mix(sea, wisps, uMist2.x);
  // fair weather: wisps in the valleys round about, the village and the air you stand in stay clear
  float clearK = mix(1.0, smoothstep(380.0, 950.0, length(p.xz - vec2(0.0, -6.0))) * smoothstep(50.0, 320.0, camD), uMist2.x);
  return bank * edge * clearK * (1.0 - smoothstep(4200.0, 6500.0, camD));
}
void main() {
  if (uMist.x < 0.01 || uGroundMap.w < 1.0) { oColor = vec4(0.0); return; }
  vec2 uv = vNdc * 0.5 + 0.5;
  vec4 w = uInvViewProj * vec4(vNdc, 1.0, 1.0);
  vec3 rd = normalize(w.xyz / w.w);
  float z = texelFetch(uDepth, ivec2(gl_FragCoord.xy) * 2, 0).x;   // (drawn at half the size)
  float tMax = 6500.0;
  if (z < 0.99999) {
    float n = uNearFar.x, f = uNearFar.y;
    float vz = 2.0 * n * f / (f + n - (z * 2.0 - 1.0) * (f - n));
    tMax = min(tMax, vz / max(dot(rd, uCamFwd.xyz), 1e-3));
  }
  int N = int(uMist2.y);
  float jit = ign(gl_FragCoord.xy);
  vec3 sunL = uSunDir.xyz;
  float cs = dot(rd, sunL);
  // forward scattering: a broad lobe and a tight one round the sun
  float fwd = 0.5 * pow(max(cs, 0.0), 4.0) + 1.6 * pow(max(cs, 0.0), 24.0);
  vec3 sunC = uSunColor.rgb * (0.115 + 0.3 * fwd);
  vec3 amb = envIrradiance(vec3(0.0, 1.0, 0.0)) * RECIPROCAL_PI * 0.8 + hemiIrradiance(vec3(0.0, 1.0, 0.0)) * RECIPROCAL_PI;
  amb = max(amb, uFogColor.rgb * 0.5);   // (never darker than the air's own haze: no black mist at night)
  float T = 1.0;
  vec3 L = vec3(0.0);
  float tPrev = 0.0;
  for (int i = 0; i < N; i++) {
    float t1 = tMax * pow(float(i + 1) / float(N), 1.8);
    float tt = mix(tPrev, t1, jit), dt = t1 - tPrev;
    tPrev = t1;
    vec3 rel = rd * tt;
    float d = mistDensity(rel + uCamPos.xyz, tt) * uMist.x;
    if (d > 0.0015) {
      float vis = 1.0;
#if SL_FX >= 2
      vis = shadowAt(rel, vec3(0.0, 1.0, 0.0));
#endif
      // the layer shades itself: deep in a bank less sun arrives than on its top
      vec2 gf = textureLod(uGround, (rel.xz + uCamPos.xz - uGroundMap.xy) * uGroundMap.z + 0.5, 0.0).rg;
      float depthIn = mix(saturate((gf.y + uMist2.w - rel.y - uCamPos.y) / 160.0), 1.0 - saturate((rel.y + uCamPos.y - gf.x) / (uMist.y * 1.5)), uMist2.x);
      float self = mix(1.0, 0.5, depthIn);
      vec3 S = sunC * vis * self + amb * (0.55 + 0.45 * self);
      float a = exp(-d * uMist2.z * dt);
      L += T * S * (1.0 - a);
      T *= a;
      if (T < 0.015) break;
    }
  }
  oColor = vec4(L, 1.0 - T);
}
)GLSL";
// ---- a snow gun's plume (the real thing is a jet of fine crystals from a fan: dense and narrow at the mouth, it widens
// as it slows, tears into billows, drifts off with the wind and sinks to the run). Marched as one body of mist: the
// plume's axis comes as 16 stations worked out on the CPU (drag, wind, settling), its structure travels with the snow
// (noise in the time a parcel left the gun, the billows growing with the width), the strongest light round it (the sun,
// a floodlight) is shaded through it, the others light it as a whole. Half resolution, then the mist's blur and upsample.
inline const char* kPlumeFS = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform sampler2D uSrc;      // white noise, G = R moved by (37, 17), BA a second pair: value noise in space with one tap
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;
uniform vec2 uNearFar;
uniform mat4 uPl[8];         // 0..3 the stations: centre (from the gun), radius; 4..7: the ground there, strength, age (s), speed (m/s)
uniform vec4 uPlO;           // the gun, camera-relative; w the clock (s, wraps at 1024)
uniform vec4 uPlH;           // xy the plume's level direction (x, z), z 1 / its length, w steps
uniform vec4 uPlA, uPlB;     // its box, camera-relative (w of A: a seed)
uniform vec4 uPlW;           // its flanks: how far to the side it reaches at most, a + b * u: right (x, y), left (z, w)
uniform vec2 uPlT;           // ... and up
uniform vec4 uPlKey;         // the light it is shaded from: xyz a lamp's place (w 1) or the direction to the sun (w 0)
vec2 vn(vec3 x) {
  vec3 i = floor(x), f = x - i;
  f = f * f * (3.0 - 2.0 * f);
  vec2 uv = mod(i.xy + vec2(37.0, 17.0) * i.z, 256.0) + f.xy;
  vec4 t = textureLod(uSrc, (uv + 0.5) / 256.0, 0.0);
  return mix(t.rb, t.ga, f.z);
}
void station(float u, out vec4 A, out vec4 B) {
  float q = sqrt(clamp(u, 0.0, 1.0)) * 15.0;
  int i = min(int(q), 14), j = i + 1;
  float f = q - float(i);
  // (even in the level distance between the two, which grows with the square of the station)
  f = clamp((u * 225.0 - float(i * i)) / float(j * j - i * i), 0.0, 1.0);
  A = mix(uPl[i >> 2][i & 3], uPl[j >> 2][j & 3], f);
  B = mix(uPl[4 + (i >> 2)][i & 3], uPl[4 + (j >> 2)][j & 3], f);
}
// extinction (1/m) at p (from the gun); lod 0: the smooth body, 1: with its billows, 2: and the fine tears
float plume(vec3 p, int lod) {
  float u = dot(p.xz, uPlH.xy) * uPlH.z;
  if (u <= 0.0 || u >= 1.0) return 0.0;
  vec4 A, B;
  station(u, A, B);
  float r = A.w, side = (p.z - A.z) * uPlH.x - (p.x - A.x) * uPlH.y, y = p.y - A.y;
  float hag = p.y - B.x, lim = 2.4 * r;
  if (abs(side) > lim || y > lim || hag < -0.4) return 0.0;
  float age = B.z, em = uPlO.w - age, k = B.w / r;   // (the billows are as long as the plume is wide: k of them leave the gun in a second)
  float l = clamp(log2(k), -2.0, 6.0), o = floor(l), w = l - o;
  w = smoothstep(0.15, 0.85, w);
  float loose = smoothstep(0.03, 1.5, age);
  vec3 c = vec3(0.0, side / r, y / r) * 1.25 + vec3(0.0, uPlA.w + 5.0, uPlA.w * 3.0 + 9.0);
  float n = 0.5;
  if (lod > 0) {
    vec2 a = vn(vec3(em * exp2(o), c.yz + o * 3.7)), b = vn(vec3(em * exp2(o + 1.0), c.yz + (o + 1.0) * 3.7));
    vec2 m = mix(a, b, w);
    n = m.x;
    // the billows push the whole jet about
    side += (m.y - 0.5) * r * 1.2 * loose;
    y += (m.x - 0.5) * r * 0.75 * loose;
  }
  float core = exp(-(side * side + y * y) / (r * r) * 1.7);
  // what has grown heavy falls out of it: thin curtains down to the snow, in streaks
  float fall = 0.35 + 1.15 * age, drop = saturate(1.0 + (y + 0.1 * r) / fall), veil = 0.0;
  if (y < 0.3 * r && drop > 0.0) veil = exp(-side * side / (r * r) * 0.9) * pow(drop, 1.6) * smoothstep(0.3 * r, -0.4 * r, y) * loose;
  if (max(core, veil) < 0.015) return 0.0;
  float streak = 0.6;
  if (lod > 1) {
    vec3 cf = c * 2.4 + 11.0;
    vec2 a = vn(vec3(em * exp2(o + 1.0) + 31.0, cf.yz + o * 1.9)), b = vn(vec3(em * exp2(o + 2.0) + 31.0, cf.yz + (o + 1.0) * 1.9));
    vec2 f1 = mix(a, b, w);
    vec3 cg = c * 5.6 + 23.0 + vec3(0.0, f1.yx) * 0.9;
    a = vn(vec3(em * exp2(o + 2.0) + 77.0, cg.yz + o * 2.3)); b = vn(vec3(em * exp2(o + 3.0) + 77.0, cg.yz + (o + 1.0) * 2.3));
    vec2 f2 = mix(a, b, w);
    vec3 ch = c * 12.5 + 41.0 + vec3(0.0, f2.yx) * 0.7;
    a = vn(vec3(em * exp2(o + 3.0) + 13.0, ch.yz + o * 1.3)); b = vn(vec3(em * exp2(o + 4.0) + 13.0, ch.yz + (o + 1.0) * 1.3));
    float f3 = mix(a.x, b.x, w);
    n = n * 0.42 + f1.x * 0.28 + f2.x * 0.18 + f3 * 0.12;
    if (veil > 0.01) { vec2 q = vn(vec3(em * exp2(o + 1.0) * 1.3 + 5.0, c.y * 3.0, y * 0.22 + em * 0.3)); streak = smoothstep(0.25, 0.80, q.x * 0.65 + q.y * 0.15 + f2.y * 0.20); }
  }
  // torn from the edge inward, the more the older it is; the jet itself whole
  float er = (mix(0.30, 1.05, loose) + 0.45 * smoothstep(2.0, 8.0, age)) * (1.0 - smoothstep(0.24, 0.76, n));
  float dens = max(0.0, core - er * 0.80) / max(0.22, 1.0 - er * 0.80);
  dens = dens * (0.55 + 0.9 * n) + veil * (0.42 + 0.45 * smoothstep(1.0, 5.0, age)) * streak * (1.0 - min(1.0, dens));
  dens *= smoothstep(-0.25, 0.35, hag) * smoothstep(0.0, 0.004, u) * pow(1.0 - smoothstep(0.22, 1.0, u), 1.35);
  return dens * B.y;
}
// the part of the ray where a + b t >= 0
void clipTo(float a, float b, inout float tA, inout float tB) {
  if (b > 1e-6) tA = max(tA, -a / b); else if (b < -1e-6) tB = min(tB, -a / b); else if (a < 0.0) tB = -1.0;
}
void main() {
  vec2 uv = vNdc * 0.5 + 0.5;
  vec4 wp = uInvViewProj * vec4(vNdc, 1.0, 1.0);
  vec3 rd = normalize(wp.xyz / wp.w);
  vec3 inv = 1.0 / (rd + vec3(1e-6)), t0 = uPlA.xyz * inv, t1 = uPlB.xyz * inv, lo = min(t0, t1), hi = max(t0, t1);
  float tA = max(max(lo.x, lo.y), max(lo.z, 0.05)), tB = min(hi.x, min(hi.y, hi.z));
  float z = texelFetch(uDepth, ivec2(gl_FragCoord.xy) * 2, 0).x, nn = uNearFar.x, ff = uNearFar.y;
  float vz = 2.0 * nn * ff / (ff + nn - (z * 2.0 - 1.0) * (ff - nn));
  tB = min(tB, vz / max(dot(rd, uCamFwd.xyz), 1e-3));
  {
    float u0 = dot(-uPlO.xz, uPlH.xy) * uPlH.z, u1 = dot(rd.xz, uPlH.xy) * uPlH.z;   // (along it, to its side and up it, along the ray)
    float s0 = -uPlO.z * uPlH.x + uPlO.x * uPlH.y, s1 = rd.z * uPlH.x - rd.x * uPlH.y;
    clipTo(uPlW.x + uPlW.y * u0 - s0, uPlW.y * u1 - s1, tA, tB); clipTo(uPlW.z + uPlW.w * u0 + s0, uPlW.w * u1 + s1, tA, tB);
    clipTo(uPlT.x + uPlT.y * u0 + uPlO.y, uPlT.y * u1 - rd.y, tA, tB);
  }
  if (tB <= tA) discard;
  int N = int(uPlH.w);
  float jit = ign(gl_FragCoord.xy), dt = 0.0, near = smoothstep(5.0, 0.5, tA);   // (finer steps right in front of the eye)
  float T = 1.0, W = 0.0, C = 0.0, K = 0.0, AO = 0.0;
  for (int i = 0; i < N; i++) {
    float q = (float(i) + jit) / float(N), t = tA + (tB - tA) * mix(q, q * q, near);
    dt = (tB - tA) * mix(1.0, 2.0 * q, near) / float(N);
    vec3 rel = rd * t, p = rel - uPlO.xyz;
#ifdef SL_LOW
    float d = plume(p, 1);
#else
    float d = plume(p, 2);
#endif
    if (d < 0.002) continue;
    float a = exp(-d * dt), g = T * (1.0 - a);
    // shaded through the plume itself: from the light (one step into it with its billows), from the sky (its depth)
    vec3 L = uPlKey.w > 0.5 ? normalize(uPlKey.xyz - rel) : uPlKey.xyz;
    float reach = 0.35 + 0.05 * length(p.xz);
    float tau = plume(p + L * reach, 1) * reach * 2.6;
    K += g * (0.70 * exp(-tau) + 0.30 * exp(-0.25 * tau));
    AO += g * (0.55 + 0.45 * exp(-d * reach * 1.6));
    W += g; C += g * t;
    T *= a;
    if (T < 0.02) break;
  }
  if (W < 0.003) discard;
  vec3 ce = rd * (C / W), v = -rd;
  K /= W; AO /= W;
  vec3 up = vec3(0.0, 1.0, 0.0);
  // the snow lit: the key light shaded, the sky, the other lamps as a whole
  vec3 col = (envIrradiance(up) * 0.8 + hemiIrradiance(up)) * RECIPROCAL_PI * AO;
  vec3 sunL = uSunDir.xyz;
  float cs = max(dot(rd, sunL), 0.0);
  float sunSh = 1.0;
#ifndef SL_LOW
  if (dot(uSunColor.rgb, vec3(1.0)) > 0.01) sunSh = shadowAt(ce, up);
#endif
  col += uSunColor.rgb * sunSh * (uPlKey.w < 0.5 ? K : 0.75) * (0.25 + 0.30 * pow(cs, 4.0) + 0.9 * pow(cs, 24.0));
  uvec4 cell = slLamps(ce);
  for (int k = 0; k < SL_MAX_LIGHTS; k++) {
    int i = slLamp(cell, k);
    if (i > 127) break;
    vec4 la = uLight[i * 3], lb = uLight[i * 3 + 1], lc = uLight[i * 3 + 2];
    vec3 dl = la.xyz - ce;
    float dist = length(dl);
    if (dist > la.w) continue;
    vec3 l = dl / max(dist, 1e-3);
    float win = clamp(1.0 - pow(dist / la.w, 4.0), 0.0, 1.0);
    float cone = lb.w < -1.5 ? 1.0 : mix(0.22, 1.0, smoothstep(lb.w, lc.w, dot(-l, lc.xyz)));
    float c = max(dot(rd, l), 0.0);
    bool key = uPlKey.w > 0.5 && distance(la.xyz, uPlKey.xyz) < 0.6;
    col += lb.rgb * (win * win / (dist * dist + 14.0) * cone * RECIPROCAL_PI) * (key ? K * 1.25 : 0.72) * (0.8 + 0.8 * pow(c, 5.0));
  }
  col += 0.02 * uMisc.x;
  col = applyFog(col * vec3(0.93, 0.955, 0.985), ce);
  float al = (1.0 - T) * smoothstep(0.0, 1.0, (C / W) * 1.2);
  oColor = vec4(col * al, al);
}
)GLSL";
// a depth-aware 5 x 5 tent blur of the half-resolution mist (the march's per-pixel jitter averaged out)
inline const char* kMistBlurFS = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform sampler2D uSrc;
uniform sampler2D uDepth;
uniform vec2 uNearFar;
uniform vec2 uUsed;   // (the mist's size: it may fill only a part of its buffer)
float lin(float z) { float n = uNearFar.x, f = uNearFar.y; return 2.0 * n * f / (f + n - (z * 2.0 - 1.0) * (f - n)); }
void main() {
  ivec2 c = ivec2(gl_FragCoord.xy), hs = ivec2(uUsed + 0.5);
  float z = lin(texelFetch(uDepth, c * 2, 0).x);
  vec4 acc = vec4(0.0);
  float ws = 0.0;
  for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) {
    ivec2 q = clamp(c + ivec2(i, j), ivec2(0), hs - 1);
    float zc = lin(texelFetch(uDepth, q * 2, 0).x);
    float wgt = (3.0 - abs(float(i))) * (3.0 - abs(float(j))) / (0.02 + abs(zc - z) / max(min(zc, z), 0.5));
    acc += texelFetch(uSrc, q, 0) * wgt;
    ws += wgt;
  }
  oColor = acc / ws;
}
)GLSL";
// the mist's upsample to the full resolution: the four half-resolution texels weighted by how close their depth is
// to this pixel's (no halo of mist round a skier or a tree in front of a far bank)
inline const char* kMistUpFS = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform sampler2D uSrc;
uniform sampler2D uDepth;
uniform vec2 uNearFar;
uniform vec2 uUsed;
float lin(float z) { float n = uNearFar.x, f = uNearFar.y; return 2.0 * n * f / (f + n - (z * 2.0 - 1.0) * (f - n)); }
void main() {
  vec2 uv = vNdc * 0.5 + 0.5;
  float z = lin(texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x);
  ivec2 hs = ivec2(uUsed + 0.5);
  vec2 hp = uv * vec2(hs) - 0.5;
  ivec2 b = ivec2(floor(hp));
  vec2 f = hp - vec2(b);
  vec4 acc = vec4(0.0);
  float ws = 0.0;
  for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
    ivec2 c = clamp(b + ivec2(i, j), ivec2(0), hs - 1);
    float zc = lin(texelFetch(uDepth, c * 2, 0).x);
    float wgt = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y) + 1e-3;
    wgt /= 0.02 + abs(zc - z) / max(min(zc, z), 0.5);
    acc += texelFetch(uSrc, c, 0) * wgt;
    ws += wgt;
  }
  vec4 m = acc / ws;
  if (m.a < 0.002) discard;
  // a little dither against banding in the smooth gradients
  m.rgb *= 1.0 + (ign(gl_FragCoord.xy) - 0.5) * 0.02;
  oColor = m;
}
)GLSL";

// ---- far forest impostors: upright cards with pictures of the game's own trees (public/textures/ground/far_trees.webp,
// tools/ground/make_far_trees.py: 6 columns: five trees and clumps of them, 4 rows: turns), fading in from the 3D trees.
// (Until Dec 31 2026 striped cones worked out here: nothing like the trees near by.)
inline const char* kImpostorVS = R"GLSL(
layout(location = 0) in vec2 aCorner;   // x -1..1, y 0..1
layout(location = 1) in vec4 aInst0;    // xyz world, w height (m)
layout(location = 2) in vec4 aInst1;    // x column + seed, y half width / height, z fade-in start (m), w fade length
out vec2 vUV;
out vec2 vTile;
out vec3 vRel;
flat out vec2 vI;
out float vFade;
void main() {
  vec3 base = aInst0.xyz - uCamPos.xyz;
  vec3 toCam = -base; toCam.y = 0.0;
  float tl = length(toCam);
  vec3 side = tl > 1e-3 ? vec3(toCam.z, 0.0, -toCam.x) / tl : vec3(1.0, 0.0, 0.0);
  float H = aInst0.w, col = floor(aInst1.x), seed = fract(aInst1.x), turn = floor(seed * 7.999);
  vec3 p = base + side * aCorner.x * H * aInst1.y + vec3(0.0, (aCorner.y * 1.06 - 0.03) * H, 0.0);
  vUV = aCorner;
  float u = turn >= 4.0 ? -aCorner.x : aCorner.x;   // (and each turn mirrored)
  vTile = vec2((col + 0.5 + 0.496 * u) / 6.0, (mod(turn, 4.0) + 1.0 - aCorner.y * 0.996 - 0.002) / 4.0);
  vRel = p;
  vI = vec2(seed, H);
  float d = length(base);
  vFade = saturate((d - aInst1.z) / max(aInst1.w, 1.0));
  gl_Position = vFade > 0.0 ? uViewProj * vec4(p, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);   // (not come in yet: nowhere)
}
)GLSL";
inline const char* kImpostorFS = R"GLSL(
in vec2 vUV;
in vec2 vTile;
in vec3 vRel;
flat in vec2 vI;
in float vFade;
out vec4 oColor;
uniform sampler2D uTrees;
void main() {
  float y = vUV.y, x = vUV.x, seed = vI.x, dist = length(vRel);
  vec4 t = texture(uTrees, vTile, -0.6);   // (a little crisper: the 3D trees next to them are)
  // dither in over the hand-over band (no pop against the 3D trees)
  if (vFade < ign(gl_FragCoord.xy + seed * 97.0)) discard;
  float a = (t.a - 0.42) / max(fwidth(t.a), 1e-3) + 0.5;
#ifdef SL_A2C
  if (a < 0.02) discard;
#else
  if (a < 0.5) discard;
#endif
  // a cylinder-ish normal across the card, leaning up (boughs)
  vec3 toCam = normalize(vec3(-vRel.x, 0.0, -vRel.z));
  vec3 side = vec3(toCam.z, 0.0, -toCam.x);
  float nx = clamp(x / max((1.0 - y) * 0.9 + 0.1, 0.1), -0.95, 0.95);
  vec3 n = normalize(side * nx + toCam * sqrt(1.0 - nx * nx) + vec3(0.0, 0.55, 0.0));
  float own = fract(seed * 57.31), snowy = smoothstep(0.10, 0.55, t.g);
  // (further off the snow on the boughs and the shade under them run together: a dark blue-green wood; every tree its own)
  float farT = smoothstep(500.0, 1700.0, dist);
  vec3 alb = mix(t.rgb, vec3(0.82, 0.845, 0.875), 0.30 * uMisc.y * snowy) * mix(0.80, 0.58 + 0.40 * own, 0.5);
  alb = mix(alb, vec3(0.030, 0.046, 0.045) * (0.75 + 0.5 * own) + alb * 0.18, farT * 0.75);
  float sh = shadowAt(vRel, n);
  Lit L = lightSurface(alb, 0.0, 0.85, n, normalize(-vRel), sh, n);
  // (as shaders.h lights the 3D trees at this distance: the crown's own shade, no common shine)
  float shine = 0.12 + 0.88 * snowy;
  L.dDiff *= 0.55; L.dSpec *= 0.42 * shine; L.iSpec *= shine;
  L.iDiff *= mix(0.62, 1.0, y);
  vec3 col = sumLit(L, 1.0);
  oColor = vec4(applyFog(col, vRel), clamp(a, 0.0, 1.0));
}
)GLSL";

// ---- sun glare (sunglare.js): a blinding HDR core, cyan-white halo and wide glow, a starburst of 32 tapering
// spikes; added into the HDR image (so it blooms) only as far as the sun is really in clear view (the scene depth
// round the sun, sampled in the vertex shader)
inline const char* kGlareVS = R"GLSL(
layout(location = 0) in vec2 aCorner;
uniform sampler2D uDepth;
uniform float uSize;        // half size in half-screen-heights
out vec2 vP;
flat out float vVis;
void main() {
  vec4 sc = uViewProj * vec4(uTrueSun.xyz, 0.0);
  vec2 sun = sc.xy / max(sc.w, 1e-4);
  float aspect = uProj[1][1] / uProj[0][0];
  vec2 off = aCorner * uSize;
  vP = off;
  float v = 0.0;
  vec2 suv = sun * 0.5 + 0.5;
  for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) {
    vec2 q = suv + vec2(float(x) / aspect, float(y)) * 0.0045;
    v += (q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0 && texelFetch(uDepth, ivec2(q * uRes.xy), 0).x > 0.99999) ? 1.0 : 0.0;
  }
  vVis = v / 25.0;
  gl_Position = vec4(sun.x + off.x / aspect, sun.y + off.y, 0.0, 1.0);
  if (sc.w <= 0.0 || vVis <= 0.0) gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
}
)GLSL";
inline const char* kGlareFS = R"GLSL(
in vec2 vP;
flat in float vVis;
out vec4 oColor;
uniform vec4 uRays[32];
uniform float uRayI[32];
uniform vec3 uCore;
uniform vec3 uHaloTint;
uniform float uRot;
uniform float uSize;
void main() {
  vec2 p = vP;
  float r = length(p);
  float core = (1.0 - smoothstep(0.016, 0.034, r)) * 34.0 + exp(-r * r / (0.055 * 0.055)) * 8.0;
  vec3 inner = exp(-r / (vec3(0.82, 0.95, 1.12) * 0.07)) * 2.4;
  vec3 halo = exp(-r / (vec3(0.86, 1.0, 1.18) * 0.24));
  float wide = exp(-r / 0.45) * 0.3;
  float s = 0.0;
  if (r > 0.002) {
    float cr = cos(uRot), sr = sin(uRot);
    vec2 q = vec2(cr * p.x + sr * p.y, -sr * p.x + cr * p.y);
    const float SP = 6.2831853 / 32.0;
    float k = floor((atan(q.y, q.x) - 0.3) / SP + 0.5);
    for (int j = -2; j <= 2; j++) {
      int idx = int(mod(k + float(j) + 32.0, 32.0));
      vec4 R = uRays[idx];
      float along = dot(q, R.xy);
      float perp = q.x * R.y - q.y * R.x;
      float w = R.w * (0.15 + 0.85 * exp(-along / (0.6 * R.z)));
      float x2 = perp * perp / (w * w);
      float flicker = 0.92 + 0.08 * sin(uCamPos.w * 0.7 + float(idx) * 1.9);
      s += uRayI[idx] * flicker * (exp(-x2) + exp(-x2 * 0.25) * 0.4) * exp(-max(along, 0.0) / R.z) * step(0.0, along);
    }
    s *= smoothstep(0.004, 0.025, r);
  }
  vec3 col = uCore * (core + s * 2.2) + uHaloTint * (inner + halo + wide) * dot(uCore, vec3(0.333));
  col *= 1.0 - smoothstep(uSize * 0.6, uSize, r);
  col *= 1.0 + (ign(gl_FragCoord.xy) - 0.5) * 0.03;
  oColor = vec4(col * vVis, 0.0);
}
)GLSL";

// ---- procedural texture bakes (periodic gradient noise; run once into mip-mapped render targets)
inline const char* kBakeCommon = R"GLSL(
in vec2 vNdc;
out vec4 oColor;
uniform float uSize;   // texels
vec2 hash22(vec2 p) {
  vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  q += dot(q, q.yzx + 33.33);
  return fract((q.xx + q.yz) * q.zy) * 2.0 - 1.0;
}
// gradient noise with period P (integer lattice wraps): tiles seamlessly
float pnoise(vec2 p, float P) {
  vec2 i = floor(p), f = fract(p);
  vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  vec2 a = mod(i, P), b = mod(i + vec2(1, 0), P), c = mod(i + vec2(0, 1), P), d = mod(i + vec2(1, 1), P);
  float va = dot(hash22(a), f), vb = dot(hash22(b), f - vec2(1, 0)), vc = dot(hash22(c), f - vec2(0, 1)), vd = dot(hash22(d), f - vec2(1, 1));
  return mix(mix(va, vb, u.x), mix(vc, vd, u.x), u.y) * 1.4;
}
// periodic cellular noise: (F1, F2) distances
vec2 pcell(vec2 p, float P) {
  vec2 i = floor(p), f = fract(p);
  float d1 = 9.0, d2 = 9.0;
  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
    vec2 g = vec2(x, y);
    vec2 o = hash22(mod(i + g, P)) * 0.5 + 0.5;
    float d = length(g + o - f);
    if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
  }
  return vec2(d1, d2);
}
)GLSL";
// snow: RG slope (0.5 flat), B height, A crystal / grain mask. One tile = 1.6 m of snow (the shader's scale).
inline const char* kBakeSnowFS = R"GLSL(
float snowH(vec2 uv) {
  // wind-packed undulation, sintered grains (rounded cells), pits and a fine crust
  float h = 0.0;
  h += pnoise(uv * 4.0, 4.0) * 0.30 + pnoise(uv * 9.0 + 3.1, 9.0) * 0.18;
  vec2 c = pcell(uv * 48.0, 48.0);
  h += (1.0 - smoothstep(0.0, 0.9, c.x)) * 0.16;          // grains
  vec2 c2 = pcell(uv * 130.0 + 0.5, 130.0);
  h += (1.0 - smoothstep(0.0, 0.8, c2.x)) * 0.07;         // fine grains
  h -= smoothstep(0.62, 0.95, pnoise(uv * 22.0 + 7.7, 22.0) * 0.5 + 0.5) * 0.12;  // little pits
  h += pnoise(uv * 64.0 + 1.3, 64.0) * 0.05 + pnoise(uv * 180.0, 180.0) * 0.025;
  return h;
}
void main() {
  vec2 uv = (gl_FragCoord.xy) / uSize;
  float e = 1.0 / uSize;
  float h = snowH(uv);
  float hx = snowH(uv + vec2(e, 0.0)) - snowH(uv - vec2(e, 0.0));
  float hy = snowH(uv + vec2(0.0, e)) - snowH(uv - vec2(0.0, e));
  vec2 g = vec2(hx, hy) / (2.0 * e) * 0.0016;   // slope per metre-ish (1.6 m tile, height in ~cm)
  vec2 cr = pcell(uv * 260.0 + 0.25, 260.0);
  float crystal = (1.0 - smoothstep(0.0, 0.25, cr.x)) * step(0.55, hash22(floor(uv * 260.0)).x * 0.5 + 0.5);
  oColor = vec4(clamp(0.5 + g * 0.5, 0.0, 1.0), clamp(h * 0.9 + 0.5, 0.0, 1.0), crystal);
}
)GLSL";
// rock: RG slope, B height, A albedo variation (lichen, mineral bands). One tile = 4 m.
inline const char* kBakeRockFS = R"GLSL(
float rockH(vec2 uv) {
  float h = 0.0, a = 0.5, f = 3.0;
  for (int i = 0; i < 6; i++) {
    float n = 1.0 - abs(pnoise(uv * f + float(i) * 1.7, f));
    h += n * n * a;
    a *= 0.5; f *= 2.0;
  }
  vec2 c = pcell(uv * 7.0, 7.0);
  h -= (1.0 - smoothstep(0.0, 0.08, c.y - c.x)) * 0.35;   // cracks between the blocks
  vec2 c2 = pcell(uv * 19.0 + 0.3, 19.0);
  h -= (1.0 - smoothstep(0.0, 0.05, c2.y - c2.x)) * 0.12;
  h += c.x * 0.15;
  return h;
}
void main() {
  vec2 uv = gl_FragCoord.xy / uSize;
  float e = 1.0 / uSize;
  float h = rockH(uv);
  float hx = rockH(uv + vec2(e, 0.0)) - rockH(uv - vec2(e, 0.0));
  float hy = rockH(uv + vec2(0.0, e)) - rockH(uv - vec2(0.0, e));
  vec2 g = vec2(hx, hy) / (2.0 * e) * 0.012;
  float lich = smoothstep(0.35, 0.7, pnoise(uv * 11.0 + 4.0, 11.0) * 0.5 + 0.5) * smoothstep(0.3, 0.6, pnoise(uv * 37.0, 37.0) * 0.5 + 0.5);
  float var = 0.5 + pnoise(uv * 5.0 + 9.0, 5.0) * 0.3 + lich * 0.35 - (1.0 - smoothstep(0.0, 0.08, pcell(uv * 7.0, 7.0).y - pcell(uv * 7.0, 7.0).x)) * 0.25;
  oColor = vec4(clamp(0.5 + g * 0.5, 0.0, 1.0), clamp(h * 0.6 + 0.2, 0.0, 1.0), clamp(var, 0.0, 1.0));
}
)GLSL";

} // namespace sl::shaders

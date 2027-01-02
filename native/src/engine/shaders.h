// GLSL 410 sources of the renderer (OpenGL backend). An NVN / Vulkan backend compiles the same programs offline
// (glslc / the NVN shader compiler) from these sources with its own header.
//
// Split by topic: this file has the shared frame block, the lighting model (three.js MeshStandardMaterial's
// physically based BRDF, so the look matches the web game: sun + hemisphere + image-based sky light, cascaded
// shadows, local lights, height fog / aerial perspective) and the mesh programs; the terrain is in
// shaders_terrain.h, the sky / environment / clouds in shaders_sky.h, the post chain in shaders_post.h, the
// snow trails, particles, impostors and the procedural texture bakes in shaders_fx.h.
//
// Variants (defines): SL_LOW (the switch preset: one shadow cascade, single-tap PCF, no far normal maps, no glints),
// SL_FX 0..4 (the web game's quality.fx realism tier), SL_CASCADES 1..4, SKINNED / INSTANCED / INSTMAT.
#pragma once

namespace sl::shaders {

// Shared by every program: the frame uniform block (std140; must match Renderer's FrameBlock) and the lights.
inline const char* kCommon = R"GLSL(
layout(std140) uniform Frame {
  mat4 uViewProj;       // camera-relative (the camera sits at the origin; world = rel + uCamPos)
  mat4 uView;           // rotation only
  mat4 uProj;
  mat4 uShadowMat[4];   // camera-relative world -> cascade uv (atlas) / depth
  vec4 uCascadeEnd;     // view distance where each cascade ends
  vec4 uCascadeTexel;   // world size of a shadow texel per cascade
  vec4 uCascadeRect[4]; // atlas rect of each cascade (x, y, w, h in uv)
  vec4 uCamPos;         // xyz world position of the camera, w time (s)
  vec4 uCamFwd;         // xyz camera forward, w tan(fovY / 2)
  vec4 uSunDir;         // xyz toward the key light (sun or moon), w shadows on (0/1)
  vec4 uSunColor;       // rgb * intensity (after weather), w 1 = sun, 0 = moon
  vec4 uHemiSky;        // three HemisphereLight sky colour * intensity, w env (IBL) intensity
  vec4 uHemiGround;     // ... ground colour, w sun visibility (cloud / haze)
  vec4 uFogColor;       // rgb, w valley haze scale
  vec4 uFogParams;      // x density at sea level, y height falloff (1/m), z shadow atlas texel, w exposure
  vec4 uSkyZenith;      // w dusk
  vec4 uSkyMid;         // w horizon haze sharpness (16 clear .. 4.5 overcast)
  vec4 uSkyHorizon;     // w cirrus amount
  vec4 uSkyGlow;        // w overcast
  vec4 uSkyHalo;        // w twilight
  vec4 uSkyHaloBroad;   // w rayleigh strength
  vec4 uSkyDisc;        // HDR sun disc colour, w sun size
  vec4 uSkyBelt;        // Belt of Venus colour, w star visibility
  vec4 uMoonGlow;       // w moon disc visibility
  vec4 uSkyWisp;        // cirrus colour, w cloud layer cover (0..1)
  vec4 uMoonDir;        // xyz, w night factor (stars)
  vec4 uTrueSun;        // xyz the sun's direction (even at night), w day factor
  vec4 uSH[9];          // irradiance of the environment (L2 spherical harmonics, rgb)
  vec4 uMisc;           // x night (lamps / windows), y fresh snow cover, z quality fx tier, w icy pistes
  vec4 uMisc2;          // x sparkle, y wind phase, z snowfall, w trail map on
  vec4 uTrail;          // xy trail map origin (world xz, toroidal), z 1 / size (m), w texel (m)
  vec4 uRes;            // xy render size (its buffer may be bigger: read those by whole texels), zw 1 / size
  vec4 uEnvGround;      // env: ground colour (sunlit snow bounce), w mist
  vec4 uCloud;          // x layer bottom (world y), y top, z wind x, w wind z
  vec4 uClipA;          // (a room's window view) the house left out: xyz its box's centre (camera-relative), w cos(heading)
  vec4 uClipB;          // xyz the box's half extents (x <= 0: none), w sin(heading)
  mat4 uPortalVP;       // (a room's window) the camera its picture was drawn for (camera-relative view-projection)
  vec4 uPortalEye;      // xyz: how far the eye moved since
  mat4 uMirrorVP;       // (a wall mirror) the camera its picture was drawn from, behind the glass
  vec4 uMirrorEye;      // xyz: from that camera to this one
  vec4 uMisc3;          // x: the pictures' mip bias (a 3D drawn below the screen's size: finer ones)
  vec4 uMouth[4];       // the two nearest tunnel mouths: xyz camera-relative, w the opening's half width; xz out of it, y its rise, w 0 none, 1 the eye outside, 2 in the tunnel
  vec4 uCave;           // rgb what light there is deep in a tunnel (x albedo)
};
// how much of the day reaches a place: all of it outside, none some twenty metres into a railway tunnel
// (lining: a tunnel's own wall, round every bend of it, and of the tunnels further off as well)
float slDay(vec3 rel, bool lining) {
  float mode = uMouth[1].w;
  if (mode < 0.5) return 1.0;
  float day = mode > 1.5 || lining ? 0.0 : 1.0;
  for (int i = 0; i < 4; i += 2) {
    if (uMouth[i + 1].w < 0.5) break;
    vec3 d = rel - uMouth[i].xyz, o = uMouth[i + 1].xyz;
    float deep = -(d.x * o.x + d.z * o.z), falls = 1.0 - smoothstep(0.4, 17.0, deep);
    if (mode > 1.5) { day = max(day, falls * falls); continue; }
    if (lining) { falls = 1.0 - smoothstep(0.4, 17.0, max(deep, length(d) - uMouth[i].w - 3.0)); day = max(day, falls * falls); continue; }
    if (deep <= 0.4 || deep > 320.0) continue;
    float y = d.y + deep * o.y, crown = 7.4 + min(deep * 0.04, 5.0);
    if (fract(uMouth[i + 1].w) > 0.1) crown = min(crown, 5.3 + 0.1 * deep);   // (a gallery with snow on its roof)
    if (abs(d.x * o.z - d.z * o.x) < uMouth[i].w + 0.3 + min(deep * 0.35, 20.0) && y > -1.2 - min(deep * 0.04, 5.0) && y < crown) day = min(day, falls * falls);
  }
  return day;
}
// inside the box a window's view leaves out (the house you look out of)?
bool slClipped(vec3 rel) {
  if (uClipB.x <= 0.0) return false;
  vec3 q = rel - uClipA.xyz;
  vec2 h = vec2(q.x * uClipA.w - q.z * uClipB.w, q.x * uClipB.w + q.z * uClipA.w);
  return abs(h.x) < uClipB.x && abs(q.y) < uClipB.y && abs(h.y) < uClipB.z;
}
#ifndef SL_MAX_LIGHTS
#define SL_MAX_LIGHTS 16
#endif
#ifndef SL_FX
#define SL_FX 2
#endif
#ifndef SL_CASCADES
#define SL_CASCADES 1
#endif
#ifndef SL_CROWN0
#define SL_CROWN0 85.0
#define SL_CROWN1 115.0
#endif
// point and spot lights (lamps, headlights): per light three vec4s: position (camera-relative) + range,
// colour x intensity + cos of the outer cone (< -1.5: a point light), direction + cos of the inner cone
layout(std140) uniform Lights {
  vec4 uLightCount;
  vec4 uLight[384];
};
// which of them shine into a place: a grid round the camera, 7 m fine beside you and coarse far off, each cell with the up
// to 16 lamps that reach it (a byte each, 255 = no more). Before, the 16 strongest of the whole view were all there was:
// the floodlit run and the cars took them, and the village's lamps stood dark
layout(std140) uniform LightCells {
  uvec4 uLightCell[1024];
};
uvec4 slLamps(vec3 rel) {
  if (uLightCount.x < 0.5) return uvec4(0xffffffffu);
  ivec2 c = clamp(ivec2(rel.xz / (abs(rel.xz) + 110.0) * 16.0 + 16.0), ivec2(0), ivec2(31));
  return uLightCell[c.y * 32 + c.x];
}
int slLamp(uvec4 cell, int k) { return int((cell[k >> 2] >> uint((k & 3) * 8)) & 255u); }
const float PI = 3.14159265;
const float RECIPROCAL_PI = 0.31830989;
float saturate(float x) { return clamp(x, 0.0, 1.0); }
vec3 saturate(vec3 x) { return clamp(x, 0.0, 1.0); }
float pow2(float x) { return x * x; }
// integer hash, exact for any cell index (terrain.js tHash)
float tHash(ivec2 c) {
  uvec2 q = uvec2(c + ivec2(16777216)) * uvec2(1597334673u, 3812015801u);
  uint n = (q.x ^ q.y) * 1597334673u;
  return float(n >> 8u) * (1.0 / 16777216.0);
}
// interleaved gradient noise (per-pixel dither / rotation)
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
// boughs right at the lens come apart in tufts, sprig by sprig, on the bough itself (uv: the spray's texture): a dither
// over the picture's pixels stood there as a checkerboard
float slTuft(vec2 p) {
  vec2 i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f);
  ivec2 c = ivec2(i);
  return mix(mix(tHash(c), tHash(c + ivec2(1, 0)), f.x), mix(tHash(c + ivec2(0, 1)), tHash(c + ivec2(1, 1)), f.x), f.y);
}
// two levels of detail of one tree, one taking over from the other: tuft by tuft from the top down, both the same way, so
// every place in the crown has exactly one of them
bool slLodGone(vec2 fade, vec2 how, vec3 o, float a) {   // a: the pixel's own threshold
  if (fade.x >= 1.0 && fade.y <= 0.0) return false;
  float b = a;
  if (how.x + how.y > 0.5) {
    float n = slTuft(vec2(o.x * 13.0 + o.z * 5.0, o.y * 17.0)) * 0.6 + slTuft(vec2(o.z * 13.0 - o.x * 5.0, o.y * 17.0 + 7.0)) * 0.4;
    b = clamp(0.55 * (1.0 - o.y) + 0.45 * smoothstep(0.2, 0.8, n), 0.0, 0.999);
  }
  return (how.x > 0.5 ? b : a) >= fade.x || (how.y > 0.5 ? b : a) < fade.y;
}
// (Dec 30 2026, the user: trees "horrible from like 5m": every bough within 3.2 m of the eye was torn into scraps the
// size of a hand. Only what is right at the lens goes now, needle by needle)
// (how near the eye it ends: from needle to needle a little further or nearer, the light ones first, so it ends in needles.
// Faded out it was a grid of dots on the presets with two samples a pixel)
float slBoughEnd(vec2 uv, vec3 tex) {
  if (uv.x > 0.5 && uv.x < 0.75 && uv.y > 0.75) return 0.0;   // (never the stem: the bark's corner of the trees' texture)
  return 0.5 + 0.35 * clamp(dot(tex, vec3(0.2126, 0.7152, 0.0722)) * 6.0, 0.0, 1.0);
}
)GLSL";

inline const char* kLighting = R"GLSL(
uniform sampler2DShadow uShadowMap;   // the cascades in one atlas (hardware PCF)
uniform sampler2D uEnvMap;            // the sky's radiance, equirectangular, mip-mapped by roughness
uniform sampler2D uSkyNoise;          // sky.js makeSkyNoise (cloud coverage: the cloud shadows on the ground)
#if SL_FX >= 3 && !defined(SL_LOW) && !defined(SL_NO_PCSS) && !defined(SL_PCSS)
#define SL_PCSS 1
uniform sampler2D uShadowRaw;         // (Ultra and up) the same atlas read as depths: PCSS's blocker search
#endif

// ---- shadows: cascaded, texel-snapped, filtered (bilinear PCF over a disc that keeps its width in metres)
// (Dec 31 2026, the user: "why is there shade of building during the night ... next to the gondola the snow is darker making an ugly
// outline") Under the moon the snow throws so much light about that a house's shade has no edge and is hardly darker than the snow
// round it: read from the next coarser cascade, over a wide disc, and faint
bool moonlit() { return uSunColor.w < 0.5; }
const float MOON_SHADE = 0.30;
float shadowTap(vec3 p) { return texture(uShadowMap, p); }
float shadowCascade(int c, vec3 rel, vec3 n, float rot) {
  float tx = uCascadeTexel[c];
  vec3 off = n * tx * 1.6 + uSunDir.xyz * tx * 0.6;   // normal + light offset bias, scaled by the texel
  vec4 s = uShadowMat[c] * vec4(rel + off, 1.0);
  vec3 p = s.xyz / s.w;
  vec4 r = uCascadeRect[c];
  vec2 lo = r.xy + uFogParams.z * 2.0, hi = r.xy + r.zw - uFogParams.z * 2.0;
  if (p.z >= 1.0 || p.x < r.x || p.y < r.y || p.x > r.x + r.z || p.y > r.y + r.w) return 1.0;
#ifdef SL_LOW
  return shadowTap(vec3(clamp(p.xy, lo, hi), p.z));
#else
  // 12 taps on a rotated Poisson disc of ~1.5 texels (hardware 2x2 PCF each): soft, no blocks, no banding
  const vec2 D[12] = vec2[](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621),
                            vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767), vec2(0.185, -0.893),
                            vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));
#ifdef SL_PCSS
  float cs = cos(rot), sn = sin(rot);
  mat2 R = mat2(cs, sn, -sn, cs);
#else
  // (Dec 23) the narrow filter is not turned per pixel: its bilinear taps already overlap, and the turning drew a
  // woven dither along every shadow edge on walls
  const mat2 R = mat2(1.0);
#endif
#ifdef SL_PCSS
  // (Ultra and up) contact-hardening soft shadows, as the sun casts them: the penumbra widens with the distance
  // from the caster to the ground (the sun's disc is half a degree; the air's forward scattering widens it a
  // little more), so a trunk's shadow is crisp where it stands and its crown's shadow on the snow soft; a pole's
  // shadow sharp at the foot. The blocker search reads the atlas's depths; the cascade's depth range is linear
  // (orthographic: 2 R + 2800 m, R = half the cascade's width)
  float S = r.z / uFogParams.z;
  float Rc = tx * S * 0.5;
  float range = 2.0 * Rc + 2799.5;
  float tanSun = moonlit() ? 0.09 : 0.0093 * 1.6;   // (penumbra width per metre of caster height)
#if SL_FX >= 4
  const int NB = 12;
#else
  const int NB = 8;
#endif
  float search = clamp(30.0 * tanSun / (2.0 * Rc) * r.z, uFogParams.z * 2.0, uFogParams.z * 40.0);
  float zb = 0.0, nb = 0.0;
  float zBias = tx * 2.0 / range;
  for (int i = 0; i < NB; i++) {
    float d = texture(uShadowRaw, clamp(p.xy + R * D[i] * search, lo, hi)).r;
    if (d < p.z - zBias) { zb += d; nb += 1.0; }
  }
  if (nb < 0.5) return 1.0;
  zb /= nb;
  float pen = (p.z - zb) * range * tanSun;   // (metres)
  float rad = clamp(pen / (2.0 * Rc) * r.z * 0.5, uFogParams.z * 1.2, search);
  const int N = 12;
#elif SL_FX >= 3
  float rad = uFogParams.z * (moonlit() ? 4.5 : 2.2);
  const int N = 12;
#else
  float rad = uFogParams.z * (moonlit() ? 3.6 : 1.7);
  const int N = 8;
#endif
  float sum = 0.0;
  for (int i = 0; i < N; i++) sum += shadowTap(vec3(clamp(p.xy + R * D[i] * rad, lo, hi), p.z));
  return sum / float(N);
#endif
}
// moving cloud shadows from the cloud layer (the same coverage the sky draws)
float cloudShadow(vec3 wp) {
  float cover = uSkyWisp.w;
  if (cover < 0.01) return 1.0;
  vec3 l = normalize(uTrueSun.xyz + vec3(0.0, 0.05, 0.0));
  float t = (uCloud.x + 300.0 - wp.y) / max(l.y, 0.05);
  vec2 q = (wp.xz + l.xz * t) + uCloud.zw * uCamPos.w;
  float d = texture(uSkyNoise, q * 0.00009).r * 0.65 + texture(uSkyNoise, q * 0.00031 + 0.3).g * 0.35;
  float c = smoothstep(1.0 - cover - 0.12, 1.0 - cover + 0.2, d);
  return 1.0 - c * 0.72 * uTrueSun.w;
}
float shadowAt(vec3 rel, vec3 n) {
  float cs = 1.0;
#if SL_FX >= 2 && !defined(SL_LOW)
  cs = cloudShadow(rel + uCamPos.xyz);
#endif
  if (uSunDir.w < 0.5) return cs;
  float z = dot(rel, uCamFwd.xyz);
  float rot = ign(gl_FragCoord.xy) * 6.2831853;
  // the cascade this pixel falls in (one filtered lookup; a second one only in the blend band into the next)
  int c = 0;
  for (int i = 0; i < SL_CASCADES - 1; i++) if (z >= uCascadeEnd[i]) c = i + 1;
  bool moon = moonlit();
  if (moon) c = min(c + 1, SL_CASCADES - 1);
  float e = uCascadeEnd[c];
  if (z >= e) return cs;
  float b = (z - e * 0.88) / (e * 0.12);
#ifdef SL_LOW
  // dithered hand-over into the next cascade over the last 12 % (one lookup per pixel: smaller shaders, no seams)
  if (b > fract(rot * 0.618 + 0.31)) { c++; if (c >= SL_CASCADES) return cs; }
  return mix(1.0, shadowCascade(c, rel, n, rot), moon ? MOON_SHADE : 1.0) * cs;
#else
  // (Dec 23) blended hand-over into the next cascade over the last 12 %: a second lookup in that band only (a dither
  // there drew a weave on a wall facing you, all of it in the band at once). A loop, so the filter is compiled once
  float s = 0.0;
  for (int k = 0; k < 2; k++) {
    float w = k == 0 ? 1.0 - saturate(b) : saturate(b);
    if (w <= 0.0) continue;
    s += w * (c + k < SL_CASCADES ? shadowCascade(c + k, rel, n, rot) : 1.0);
  }
  return mix(1.0, s, moon ? MOON_SHADE : 1.0) * cs;
#endif
}

// ---- environment (image-based sky light), as three's PMREM IBL: irradiance from spherical harmonics, radiance
// from the mip-mapped equirectangular sky
vec3 envIrradiance(vec3 n) {
  vec3 r = uSH[0].rgb * 0.886227
    + uSH[1].rgb * (1.023328 * n.y) + uSH[2].rgb * (1.023328 * n.z) + uSH[3].rgb * (1.023328 * n.x)
    + uSH[4].rgb * (0.858086 * n.x * n.y) + uSH[5].rgb * (0.858086 * n.y * n.z)
    + uSH[6].rgb * (0.247708 * (3.0 * n.z * n.z - 1.0)) + uSH[7].rgb * (0.858086 * n.x * n.z)
    + uSH[8].rgb * (0.429043 * (n.x * n.x - n.y * n.y));
  return max(r, vec3(0.0)) * uHemiSky.w;   // irradiance (W / m^2 style: x albedo / pi = outgoing)
}
vec2 equirect(vec3 d) { return vec2(atan(d.x, -d.z) * (0.5 * RECIPROCAL_PI) + 0.5, acos(clamp(d.y, -1.0, 1.0)) * RECIPROCAL_PI); }
vec3 envRadiance(vec3 r, float rough) {
  float lod = sqrt(rough) * 6.5;
  return textureLod(uEnvMap, equirect(r), lod).rgb * uHemiSky.w;
}
vec3 hemiIrradiance(vec3 n) { return mix(uHemiGround.rgb, uHemiSky.rgb, n.y * 0.5 + 0.5); }

// ---- three.js physical BRDF
float D_GGX(float alpha, float nh) { float a2 = alpha * alpha; float d = nh * nh * (a2 - 1.0) + 1.0; return RECIPROCAL_PI * a2 / (d * d); }
float V_SmithCorrelated(float alpha, float nl, float nv) {
  float a2 = alpha * alpha;
  float gv = nl * sqrt(a2 + (1.0 - a2) * nv * nv), gl = nv * sqrt(a2 + (1.0 - a2) * nl * nl);
  return 0.5 / max(gv + gl, 1e-6);
}
vec3 F_Schlick(vec3 f0, float vh) { float f = exp2((-5.55473 * vh - 6.98316) * vh); return f0 * (1.0 - f) + f; }
vec3 BRDF_GGX(vec3 l, vec3 v, vec3 n, vec3 f0, float rough) {
  float alpha = rough * rough;
  vec3 h = normalize(l + v);
  float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)), nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
  return F_Schlick(f0, vh) * (V_SmithCorrelated(alpha, nl, nv) * D_GGX(alpha, nh));
}
vec2 DFGApprox(float nv, float rough) {
  const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022), c1 = vec4(1.0, 0.0425, 1.04, -0.04);
  vec4 r = rough * c0 + c1;
  float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
  return vec2(-1.04, 1.04) * a004 + r.zw;
}

struct Lit { vec3 dDiff, dSpec, iDiff, iSpec; vec3 sunE; float ndl; };
// The sun / moon (shadowed), the hemisphere light and the sky's IBL for a surface: the terms kept apart so the
// terrain can shape them as terrain.js does. sunE = the key light's colour after its shadow (three's directLight).
Lit lightSurface(vec3 albedo, float metal, float rough, vec3 n, vec3 v, float shadow, vec3 geoN) {
  Lit o;
  rough = clamp(rough, 0.03, 1.0);
  vec3 diffC = albedo * (1.0 - metal);
  vec3 f0 = mix(vec3(0.04), albedo, metal);
  vec3 l = uSunDir.xyz;
  o.ndl = saturate(dot(n, l));
  o.sunE = uSunColor.rgb * shadow;
  vec3 irr = o.sunE * o.ndl;
  o.dDiff = irr * diffC * RECIPROCAL_PI;
  o.dSpec = irr * BRDF_GGX(l, v, n, f0, rough);
  // indirect: hemisphere (three RE_IndirectDiffuse) + IBL with multiple scattering (RE_IndirectSpecular_Physical)
  float nv = saturate(dot(n, v));
  vec3 iblIrr = envIrradiance(n);
  vec3 rad = envRadiance(reflect(-v, n), rough);
  // horizon occlusion: a reflection under the geometric surface sees the ground, not the sky
  vec3 rv = reflect(-v, n);
  rad *= saturate(1.0 + 1.3 * dot(rv, geoN));
  vec2 fab = DFGApprox(nv, rough);
  vec3 FssEss = f0 * fab.x + fab.y;
  float Ess = fab.x + fab.y, Ems = 1.0 - Ess;
  vec3 Favg = f0 + (1.0 - f0) * 0.047619;
  vec3 Fms = FssEss * Favg / (1.0 - Ems * Favg);
  vec3 cosW = iblIrr * RECIPROCAL_PI;
  vec3 total = FssEss + Fms * Ems;
  o.iSpec = rad * FssEss + Fms * Ems * cosW;
  o.iDiff = diffC * (1.0 - max(total.r, max(total.g, total.b))) * cosW + hemiIrradiance(n) * diffC * RECIPROCAL_PI;
  return o;
}
vec3 sumLit(Lit o, float ao) { return o.dDiff + o.dSpec + (o.iDiff + o.iSpec) * ao; }

// lamps' and headlights' light pools: diffuse + a GGX highlight, smooth range falloff (inverse square, windowed)
vec3 localLights(vec3 albedo, vec3 n, vec3 rel, vec3 v, float rough, vec3 f0) {
  vec3 sum = vec3(0.0);
  uvec4 cell = slLamps(rel);
  for (int k = 0; k < SL_MAX_LIGHTS; k++) {
    int i = slLamp(cell, k);
    if (i > 127) break;
    vec4 a = uLight[i * 3], b = uLight[i * 3 + 1], c = uLight[i * 3 + 2];
    vec3 d = a.xyz - rel;
    float dist = length(d);
    if (dist > a.w) continue;
    vec3 l = d / max(dist, 1e-3);
    float win = clamp(1.0 - pow(dist / a.w, 4.0), 0.0, 1.0);
    float att = win * win / (dist * dist + 1.0);
    float spot = b.w < -1.5 ? 1.0 : smoothstep(b.w, c.w, dot(-l, c.xyz));
    float nl = max(dot(n, l), 0.0);
    vec3 e = b.rgb * (att * spot * nl);
#ifdef SL_LOW
    sum += e * albedo * RECIPROCAL_PI;
#else
    sum += e * (albedo * RECIPROCAL_PI + BRDF_GGX(l, v, n, f0, max(rough, c.w < -3.0 ? 0.75 : 0.15)));   // (-4: a frosted lamp, PointLight::soft)
#endif
  }
  return sum;
}
vec3 localLights(vec3 albedo, vec3 n, vec3 rel) { return localLights(albedo, n, rel, normalize(-rel), 1.0, vec3(0.04)); }

// fog.js: exponential height fog integrated along the view ray + valley haze + aerial perspective; (High and up)
// sunlit haze: the air toward the sun glows (Mie forward scattering)
vec3 applyFog(vec3 col, vec3 rel) {
  float dist = length(rel);
  float camY = max(uCamPos.y, 0.0);
  float x = rel.y * uFogParams.y;
  float k = abs(x) > 1e-4 ? (1.0 - exp(-x)) / x : 1.0;
  float amount = uFogParams.x * exp(-camY * uFogParams.y) * dist * k;
  float xv = rel.y * (1.0 / 380.0);
  float kv = abs(xv) > 1e-4 ? (1.0 - exp(-xv)) / xv : 1.0;
  amount += uFogParams.x * 0.3 * dist * min(kv, 7.0);
  // (the reference video) kilometres of cold air: each range behind stands paler than the one before it
  // (and the thinner the higher up they are: the wooded feet of a range lie in the blue, its snow stands white over them,
  // as in the user's own picture of the Alps)
  float thin = 1.0 - 0.72 * smoothstep(240.0, 1050.0, rel.y + uCamPos.y);
  amount += (0.34 * smoothstep(700.0, 9000.0, dist) + 0.000022 * max(dist - 500.0, 0.0) + 0.045 * smoothstep(500.0, 2400.0, dist)) * thin;
  float f = clamp(1.0 - exp(-amount), 0.0, 1.0);
  float farK = smoothstep(6000.0, 14000.0, dist);
  if (farK > 0.0) {
    float hb = 1.0 - exp(-uFogParams.x * exp(-camY * uFogParams.y) * (7000.0 + dist * 1.05) * k * 0.4);
    f = mix(f, hb * mix(1.0, thin, 0.8), farK);
  }
  vec3 fc = uFogColor.rgb;
  // (native) aerial perspective: the haze near by is a light blue-grey (the fog colour arrives at 40 % saturation),
  // over the far ranges (several km of air) it turns a deeper atmospheric blue, as in a clear-day alpine panorama
  fc = max(mix(vec3(dot(fc, vec3(0.2126, 0.7152, 0.0722))), fc, 1.0 + 0.55 * smoothstep(2500.0, 9000.0, dist)), 0.0);
#if SL_FX >= 2 && !defined(SL_LOW)
  vec3 vd = rel / max(dist, 1e-3);
  float mie = pow(saturate(dot(vd, uTrueSun.xyz)), 8.0);
  vec3 glow = mix(vec3(dot(uSkyGlow.rgb, vec3(0.2126, 0.7152, 0.0722))), uSkyGlow.rgb, 0.5);   // (as the haze: half saturation)
  fc += glow * (mie * 0.12 * uTrueSun.w * uHemiGround.w);
#endif
  vec3 hue = mix(vec3(1.0), fc / max(max(fc.r, max(fc.g, fc.b)), 1e-4), 0.6);
  return mix(col * mix(vec3(1.0), hue, f * 0.45), fc, f);
}

// normal from a tangent-space map without stored tangents (screen-space derivatives: Schueler 2006)
vec3 perturbNormal(vec3 n, vec3 p, vec2 uv, vec3 mapN) {
  vec3 dp1 = dFdx(p), dp2 = dFdy(p);
  vec2 du1 = dFdx(uv), du2 = dFdy(uv);
  vec3 dp2perp = cross(dp2, n), dp1perp = cross(n, dp1);
  vec3 T = dp2perp * du1.x + dp1perp * du2.x;
  vec3 B = dp2perp * du1.y + dp1perp * du2.y;
  float invmax = inversesqrt(max(dot(T, T), dot(B, B)) + 1e-20);
  return normalize(mat3(T * invmax, B * invmax, n) * mapN);
}
)GLSL";

// ---------------------------------------------------------------- PBR meshes (static / skinned / instanced)
inline const char* kMeshVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
#ifdef SKINNED
layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
uniform mat4 uJoints[64];
out vec4 vCutEye;                      // (the eye itself, there); w: how much it hangs on an arm (over 0) or a leg (under 0)
uniform vec4 uCutArm, uCutLeg;         // (which joints those are: one bit each, sixteen to a number)
uniform vec4 uCutShL, uCutShR, uCutUpL, uCutUpR;   // (each arm's shoulder, and its way down to the elbow)
uniform float uCutArms;                // (1: no arms at all, folded away into the lid at the waist with the trunk)
float limbOf(float joint) {
  int j = int(joint), w = j / 16, b = 1 << (j - w * 16);
  if (w > 3) return 0.0;
  return (int(uCutArm[w]) & b) != 0 ? 1.0 : (int(uCutLeg[w]) & b) != 0 ? -1.0 : 0.0;
}
out vec4 vCut;                         // (your own eyes: engine/model.h Pose::cut) from the neck's foot; how much it hangs on neck and head
uniform vec4 uCutA, uCutB, uCutJ;
out vec4 vSnowOn;                      // the snow on the clothes (player/snow_coat.h): dust, clods, from the sky, the side lain on
out vec3 vSnowP;                       // where on them, the bind pose in metres
layout(location = 8) in float aFanMask;   // (fans.js crowd people) the jacket recolour mask
#endif
#ifdef INSTANCED
layout(location = 5) in vec4 aInst0;   // xyz world position, w uniform scale
layout(location = 6) in vec4 aInst1;   // x yaw, y roll (about the local z axis), z / w: the distances (m) at which this LOD
                                       // dithers in / out (0: no fade); the band is 16 % of the distance
#endif
#ifdef INSTMAT
layout(location = 9) in vec4 aRow0;    // rows of a 3x4 world matrix (translation relative to uInstOrigin)
layout(location = 10) in vec4 aRow1;
layout(location = 11) in vec4 aRow2;
layout(location = 12) in vec4 aTint;   // per instance: paint colour / livery (a = 0: the model's own)
uniform vec3 uInstOrigin;              // the batch's origin relative to the camera
#endif
layout(location = 7) in vec3 aColor;
#if defined(SKINNED) || defined(INSTANCED) || defined(INSTMAT)
uniform mat4 uModel;                   // camera-relative (or the per-model fit transform when instanced)
#else
uniform mat4 uModels[16];              // (camera-relative; the same part several times over in one draw: Renderer::drawOrder)
#define uModel uModels[gl_InstanceID]
#endif
uniform vec4 uFlags3;                  // x paint mode, y shading kind (1 pine), z model height (pine sway), w -
out vec3 vRel;
out vec3 vNormal;
out vec2 vUV;
out vec3 vColor;
out vec3 vObj;                         // model-space position (detail layer, pine crown), w-less
#ifdef SL_PINE
// (the forests' own program: only what the pine shading reads leaves the vertex stage; on a tiled GPU every varying
// of every vertex of the forest's millions of triangles is written out and read back)
float vFanMask; vec4 vTint; vec3 vObjN; float vScale; vec3 vOX, vOY, vOZ; float vRkHG;
#else
out float vFanMask;
out vec4 vTint;
out vec3 vObjN;
out float vScale;                      // world metres per model unit (detail layer)
out vec3 vOX, vOY, vOZ;                // model axes in world space (detail layer)
out float vRkHG;                       // (rocks, shading 4) height over the terrain plane under the instance
#endif
#ifdef SL_HURT
// (a tree somebody went through: game/treefx, world/scenery TreeHurt) per tree: two cuts through the crown (the angle of
// the way out of it, metres from the stem, half its width per metre out, its top; that under 0: only its snow gone), the
// stem bent (angle, metres at the tip), who is in its boughs (from its foot), how far they push them (under 0: whipping
// back), a seed, which way (+ 20: a vehicle, wider), up to where its snow was shaken off
uniform mat4 uHurt[24];
out vec4 vHq;                          // from the tree's foot, world axes, metres; w its height
flat out int vHi;
void slHurtBend(mat4 H, float S, inout vec3 q, inout vec3 n) {
  float up = clamp(q.y / S, 0.0, 1.2);
  // (Dec 31 2026, the user: below 50 "they kinda bend": the boughs round your body give way, aside and along with you,
  // hinged at the stem, not stretched; let go they whip back)
  if (abs(H[3].x) > 0.003) {
    float wide = step(10.0, H[3].z), dir = H[3].z - 20.0 * wide, r0 = length(q.xz);
    vec2 e = q.xz - H[2].zw, f = vec2(sin(dir), cos(dir));
    float l = length(e), w = clamp(1.0 - l / mix(1.5, 2.4, wide), 0.0, 1.0);
    w *= w * (3.0 - 2.0 * w);
    w *= smoothstep(0.08, 0.80, r0 - S * 0.02) * (1.0 - smoothstep(1.9, 3.0, q.y)) * H[3].x;
    vec2 m = q.xz + (e / max(l, 0.35) * 0.50 + f * 0.55) * w * mix(1.0, 1.6, wide);
    q.xz = m * mix(1.0, r0 / max(length(m), 0.05), 0.75);
    q.y -= 0.18 * w;
  }
  vec2 b = vec2(sin(H[2].x), cos(H[2].x)) * H[2].y * up * up;
  q.y -= dot(b, b) * 0.6 / max(S, 1.0);
  q.xz += b;
}
#endif
out vec2 vLodFade;                     // the LOD cross-fade: a pixel is kept while its dither is < x and >= y
flat out vec2 vLodHow;                 // 1: that hand-over goes tuft by tuft through the crown (near trees), 0: by the screen's dither
// (the foliage's depth prepass and its shading pass test for the same depth (GL_EQUAL): the same position, bit for bit)
invariant gl_Position;
void main() {
  vLodFade = vec2(1.0, 0.0); vLodHow = vec2(0.0);
  vec4 p = vec4(aPos, 1.0);
  vTint = vec4(0.0);
  vRkHG = 10.0;
  vec3 n = aNormal;
  vColor = aColor;
  vFanMask = 0.0;
  vObj = aPos;
  vObjN = aNormal;
#ifdef SKINNED
  mat4 sk = aWeights.x * uJoints[int(aJoints.x)] + aWeights.y * uJoints[int(aJoints.y)]
          + aWeights.z * uJoints[int(aJoints.z)] + aWeights.w * uJoints[int(aJoints.w)];
  vSnowOn = vec4(sk[0].w, sk[1].w, sk[2].w, sk[3].w);   // (the row that is 0 0 0 1 in a matrix nobody wrote snow into)
  vSnowP = aPos * length(uJoints[0][0].xyz);   // (one scale for the whole body: the hands' own would stretch the pattern)
  p = vec4((sk * p).xyz, 1.0);
  vCut = vec4(p.xyz - uCutA.xyz, dot(aWeights, vec4(greaterThan(max(1.0 - abs(aJoints - uCutJ.x), 1.0 - abs(aJoints - uCutJ.y)), vec4(0.5)))));
  n = mat3(sk) * n;
  vFanMask = aFanMask;
  vCutEye.w = 0.0;
  if (uCutA.w > 0.0) {
    vCutEye.w = dot(aWeights, vec4(limbOf(aJoints.x), limbOf(aJoints.y), limbOf(aJoints.z), limbOf(aJoints.w)));
    // (your head turned: chest, shoulders and collar are folded flat into a lid at the waist. You look at a closed jacket
    // with your legs before it, never into one)
    float k = vCutEye.w < -0.5 ? 0.0 : uCutArms > 0.5 ? 1.0 : 1.0 - smoothstep(0.39, 0.41, vCutEye.w), lid = mix(0.02, -0.46, uCutJ.z), c = dot(vCut.xyz, uCutB.xyz);
    if (uCutJ.z > 0.0 && k > 0.0 && c > lid) {
      float t = clamp((c - lid) / max(-0.04 - lid, 0.02), 0.0, 1.0);
      p.xyz = uCutA.xyz + mix(vCut.xyz, (vCut.xyz - uCutB.xyz * c) * (1.0 - t) * (1.0 - t) + uCutB.xyz * (lid + 0.05 * t), k);
      n = mix(n, uCutB.xyz, k * min(1.0, t * 3.0));
    }
    // (and each sleeve is closed at the shoulder)
    if (uCutArms > 0.5 && vCutEye.w > 0.1) { p.xyz = uCutA.xyz + uCutB.xyz * (lid - 0.02); vCutEye.w = 1.0; }
    else if (uCutJ.z > 0.0 && vCutEye.w > 0.39) {
      vec3 q = vCut.xyz + uCutA.xyz;
      bool r = distance(q, uCutShR.xyz) < distance(q, uCutShL.xyz);
      vec3 sh = r ? uCutShR.xyz : uCutShL.xyz, dn = r ? uCutUpR.xyz : uCutUpL.xyz;
      float a = dot(q - sh, dn), end = mix(-0.20, 0.13, uCutJ.z);
      if (a < end && distance(q, sh) < 0.24) {
        float t = clamp((end - a) / 0.075, 0.0, 1.0), kk = smoothstep(0.39, 0.41, vCutEye.w);
        vec3 lidded = sh + (q - sh - dn * a) * (1.0 - t * t) + dn * (end - 0.045 * t);
        p.xyz = mix(p.xyz, lidded, kk);
        n = mix(n, -dn, kk * t);
      }
    }
  }
#endif
  p = uModel * p;
  n = mat3(uModel) * n;
  vScale = length(uModel[0].xyz);
  mat3 OW = mat3(uModel);
#ifdef INSTANCED
  // vegetation.js pineMaterial: gentle wind sway (+ branch flutter on High and up), stronger toward the top
#ifdef SL_PINE
  {
#else
  if (uFlags3.y > 0.5 && uFlags3.y < 1.5) {
#endif
    // (all in the unit tree's own space, as the JS: the tree is 1 tall here and the instance scale follows below, so
    // the top of a 12 m spruce leans ~11 cm, slowly, and the trunk stands still. It used to be scaled by the instance twice
    // and to flutter in the raw model's units: whole trees wobbled by a metre)
    vec3 u0 = p.xyz / max(uFlags3.z, 1e-3);
    float hy = max(u0.y, 0.0);
    float sway = hy * hy * 0.009 * uFlags3.z;   // (the JS: 0.012; a touch calmer)
    float ph = uMisc2.y;
    // nothing moves at distance (sub-pixel there, and the far LODs must not shimmer)
    float wd = 1.0 - smoothstep(60.0, 140.0, length(aInst0.xyz - uCamPos.xyz));
    p.x += sin(ph * 1.3 + aInst0.x * 0.1 + aInst0.z * 0.07) * sway * wd;
    p.z += cos(ph * 1.1 + aInst0.z * 0.1) * sway * 0.6 * wd;
#if SL_FX >= 2
    float rr = length(u0.xz) * hy * uFlags3.z * wd;
    p.x += sin(ph * 3.7 + dot(u0, vec3(11.0, 7.0, 5.0)) * 9.0 + aInst0.x) * rr * 0.012;
    p.z += cos(ph * 3.1 + dot(u0, vec3(5.0, 9.0, 13.0)) * 9.0 + aInst0.z) * rr * 0.012;
#endif
    vObj = u0;   // (the needles' snow and shading stay put on the swaying tree, as the JS's vPineObj)
  }
#ifndef SL_HURT
  if (aInst1.y != 0.0) {
    float cr = cos(aInst1.y), sr = sin(aInst1.y);
    p.xy = vec2(cr * p.x - sr * p.y, sr * p.x + cr * p.y);
    n.xy = vec2(cr * n.x - sr * n.y, sr * n.x + cr * n.y);
  }
#endif
  float c = cos(aInst1.x), s = sin(aInst1.x);
  {
    // the dithered hand-over between two LODs (vegetation.js's fade bands): the outgoing one keeps the pixels the
    // incoming one drops, by the same dither, so nothing pops and nothing is drawn twice
    float dI = length(aInst0.xyz - uCamPos.xyz);
    if (aInst1.z > 0.0) vLodFade.x = clamp((dI - aInst1.z) / max(aInst1.z * 0.16, 4.0), 0.0, 1.0);
    if (aInst1.w > 0.0) vLodFade.y = clamp((dI - aInst1.w) / max(aInst1.w * 0.16, 4.0), 0.0, 1.0);
    // (Dec 30 2026: close by the dither was a grid of dots over the whole tree; past 118 m, and to the far forest's
    // pictures, it is finer than you can see)
    vLodHow = vec2(aInst1.z > 0.0 && aInst1.z < 118.0, aInst1.w > 0.0 && aInst1.w < 118.0);
  }
#ifdef SL_HURT
  {
    vec3 q = vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z) * aInst0.w;
    n = vec3(c * n.x + s * n.z, n.y, -s * n.x + c * n.z);
    vHi = clamp(int(aInst1.y + 0.5) - 1, 0, 23);
    vHq = vec4(q, aInst0.w);
    slHurtBend(uHurt[vHi], aInst0.w, q, n);
    p.xyz = q + (aInst0.xyz - uCamPos.xyz);
  }
#else
  p.xyz = vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z) * aInst0.w + (aInst0.xyz - uCamPos.xyz);
  n = vec3(c * n.x + s * n.z, n.y, -s * n.x + c * n.z);
#endif
  vScale *= aInst0.w;
  OW = mat3(vec3(c, 0.0, -s), vec3(0.0, 1.0, 0.0), vec3(s, 0.0, c)) * OW;
#endif
#ifdef INSTMAT
  mat3 R = mat3(aRow0.x, aRow1.x, aRow2.x, aRow0.y, aRow1.y, aRow2.y, aRow0.z, aRow1.z, aRow2.z);
  p.xyz = R * p.xyz + vec3(aRow0.w, aRow1.w, aRow2.w) + uInstOrigin;
  n = R * n;
  vTint = aTint;
  if (uFlags3.y > 3.5 && uFlags3.y < 4.5) {   // (rocks: aTint = the terrain plane's gradient x, z and height over the origin)
    vec3 rkT = vec3(aRow0.w, aRow1.w, aRow2.w) + uInstOrigin;
    vRkHG = p.y - (rkT.y + aTint.z + aTint.x * (p.x - rkT.x) + aTint.y * (p.z - rkT.z));
  }
  vScale *= length(vec3(aRow0.x, aRow1.x, aRow2.x));
  OW = R * OW;
#endif
  vOX = OW[0]; vOY = OW[1]; vOZ = OW[2];
  vRel = p.xyz;
#ifdef SKINNED
  vCutEye.xyz = vCut.xyz - transpose(mat3(uModel)) * vRel / max(dot(uModel[0].xyz, uModel[0].xyz), 1e-6);
#endif
  vNormal = n;
  vUV = aUV;
#ifndef SL_PINE
  // (the village's streets lie on the finest ground: from afar, where the ground is drawn coarser, they come towards the
  // eye along the line of sight, by 40 cm at 100 m, and stay in the same place on the screen)
  if (uFlags3.y > 12.5 && uFlags3.y < 13.5) { float far = length(p.xyz); p.xyz *= 1.0 - max(0.0, far - 12.0) * 0.0045 / max(far, 1.0); }
#endif
  gl_Position = uViewProj * vec4(p.xyz, 1.0);
}
)GLSL";

// (the boughs broken out of a tree somebody went through: SL_HURT, in the lit and the shadow program)
inline const char* kHurtFS = R"GLSL(
in vec4 vHq;
flat in int vHi;
uniform mat4 uHurt[24];
bool slHurtGone() {
  mat4 H = uHurt[vHi];
  vec3 q = vHq.xyz;
  if (length(q.xz) < max(0.06, vHq.w * 0.022) + 0.10 * exp(-q.y * 2.2)) return false;   // (the stem)
  float az = atan(q.z, q.x);
  float n1 = slTuft(vec2(az * 3.4 + H[3].y * 13.0, q.y * 3.3)), n2 = slTuft(vec2(az * 15.0, q.y * 14.0) + 5.0), n3 = slTuft(q.xz * 34.0 + q.y * 21.0);
  // (Dec 31 2026, the user: they break "too much": a whole side of the tree was gone at once. Bough by bough now: some only
  // bend out of your way and are still there behind you)
  float kept = slTuft(vec2(az * 1.7 + H[3].y * 29.0, q.y * 2.5 + H[3].y * 7.0)) + (n3 - 0.5) * 0.10;
  if (kept > 0.56) return false;
  for (int k = 0; k < 2; k++) {
    vec4 s = H[k];
    if (s.w <= 0.0) continue;
    vec2 d = vec2(sin(s.x), cos(s.x));
    float dn = dot(q.xz, d), dl = abs(q.x * d.y - q.z * d.x);
    if (abs(s.z) > 100.0) {   // (through the crown: the boughs go one after the other as you come to them)
      if ((q.x * d.y - q.z * d.x) * sign(s.z) > abs(s.z) - 200.0 + (n1 - 0.5) * 0.9) continue;
      s.z = 50.0;
    }
    // (each bough broken where it was weakest; its needles fray out over the last hand's breadth)
    float cut = s.y + (n1 - 0.42) * 0.55 + (n2 - 0.5) * 0.16 + (n3 - 0.5) * 0.12;
    float n4 = slTuft(q.xz * 4.1 + q.y * 2.7), over = q.y - s.w - (n1 - 0.5) * 0.7 - (n2 - 0.5) * 0.3;
    // (its sides torn too: one noise by the angle alone left them dead straight)
    if (dn > cut && dl < dn * (s.z + (n1 - 0.5) * 0.30) + (n4 - 0.5) * 0.9 + (n3 - 0.5) * 0.25 && over < 0.0) return true;
    // (the boughs left beside the gap: stripped, light between their twigs; under their snow they were solid boards)
    if (dn > cut - 0.7 && over < 0.4 && dl < dn * s.z + 0.5 && n3 * 0.55 + slTuft(q.zx * 57.0 - q.y * 39.0) * 0.45 < 0.34 - 0.14 * smoothstep(0.2, 0.7, cut - dn)) return true;
  }
  return false;
}
)GLSL";
inline const char* kMeshFS = R"GLSL(
in vec3 vRel;
in vec3 vNormal;
in vec2 vUV;
in vec3 vColor;
in vec3 vObj;
in vec2 vLodFade;
flat in vec2 vLodHow;
#ifdef SL_PINE
// (the forests' program: the shading kind is the pine's, the other kinds' inputs are their defaults for an instance)
#define SHK 1.0
const float vFanMask = 0.0; const vec4 vTint = vec4(0.0); const vec3 vObjN = vec3(0.0, 1.0, 0.0); const float vScale = 1.0;
const vec3 vOX = vec3(1.0, 0.0, 0.0), vOY = vec3(0.0, 1.0, 0.0), vOZ = vec3(0.0, 0.0, 1.0); const float vRkHG = 10.0;
#else
#define SHK uFlags3.y
in float vFanMask;
in vec4 vTint;
in vec3 vObjN;
in float vScale;
in vec3 vOX, vOY, vOZ;
in float vRkHG;
#endif
#ifdef SKINNED
in vec4 vCut;
in vec4 vCutEye;
uniform vec4 uCutA, uCutB, uCutJ;
uniform vec4 uCutCoat;                 // (on skis, through your own eyes: x where the jacket ends on the body, yz a spot of its picture that is trousers)
in vec4 vSnowOn;
in vec3 vSnowP;
#endif
out vec4 oColor;
uniform sampler2D uBase;
uniform sampler2D uMR;
uniform sampler2D uNormalMap;
uniform sampler2D uEmissiveMap;
uniform sampler2D uNoise;      // terrain.js noise (pine snow dusting)
uniform sampler2D uDetail;     // meshylook.js detail layer: RG slope, B roughness variation
uniform vec4 uBaseColor;
uniform vec4 uMat;        // metallic, roughness, normal scale, alpha cutoff (<0: opaque)
uniform vec4 uFlags;      // has base tex, has mr tex, has normal tex, double sided
uniform vec4 uFlags2;     // vertex colour, has emissive map, night glow strength, vertex colour stored as sqrt
uniform vec3 uEmissive;   // already scaled for the time of day
uniform vec4 uFlags3;     // x paint mode (1 car paint, 2 livery), y shading (0 standard, 1 pine, 2 meshy detail, 3 glass, 4 rock), z model height, w lum norm (pine)
uniform vec4 uFlags4;     // x clearcoat, y detail strength, z detail fade distance, w sheen (fabric)
uniform vec4 uFanBase;   // (fans.js) the crowd people's jacket recolour key: I, Q, luma, cos threshold (z = 0: none)
uniform vec4 uFanCol;    // rgb the person's jacket colour (r < 0: the model's own), a the screen-door fade (1 solid)

#ifndef SL_PINE
// ---- a car's inside, seen from its seats (kind 14; game/cabin.cpp). The light comes in through the windows only: where
// a ray from P leaves the cabin tells what it meets (the open, or the dark trim), softly. The sun's patches, the light
// of the sky and what chrome and gloss mirror all come from that one shape, so nothing shows the shadow map's texels
// or the sky through the roof.
uniform vec4 uCabA;      // half the width at the windows, the belt line, the roof, the light's strength
uniform vec4 uCabB;      // z of the windscreen at the belt / roof, of the rear window at the roof / belt
uniform vec4 uCabC;      // the headlining's colour, z of the pillar behind the front doors
uniform vec4 uCabD;      // the steering wheel's middle, w: a glass roof
uniform vec4 uCabE;      // class, grain repeats per m, grain strength, 1: the steering wheel
#ifndef SL_PREZ
// ---- the snow on a windscreen (kind 20; game/wipers.cpp). vUV: metres across and up the pane. uCabA, uCabB: the two
// wipers (where they turn, the blade from .. to), uCabC: their angle lying, their sweep, s since this stroke began and
// since the one before; uCabD: how long these take, the flakes' clock, how many; uCabE.x: the snow pushed to the side.
// Every flake lands, melts to a drop and dries, unless a blade has passed since it landed
vec4 paneHash(vec2 p) {
  vec4 q = fract(vec4(p.xyxy) * vec4(0.1031, 0.1030, 0.0973, 0.1099));
  q += dot(q, q.wzxy + 33.33);
  return fract((q.xxyz + q.yzzw) * q.zywx);
}
vec4 snowyScreen(vec3 nOut, vec3 v) {
  vec2 p = vUV;
  float T = uCabD.z, amt = uCabD.w, fw = max(length(dFdx(p)), length(dFdy(p)));
  float since = 1e3, away = 1e3, film = 0.0;
  for (int i = 0; i < 2; i++) {
    vec4 arm = i == 0 ? uCabA : uCabB;
    vec2 q = p - arm.xy;
    float r = length(q), f = (atan(q.y, -q.x) - uCabC.x) / uCabC.y;
    float d = max(max(arm.z - r, r - arm.w), max(-f, f - 1.0) * uCabC.y * r);
    away = min(away, d);
    if (d < 0.0) {
      float up = acos(1.0 - 2.0 * clamp(f, 0.0, 1.0)) / 6.2831853, s = uCabC.z, D = uCabD.x;
      float t = s >= D * (1.0 - up) ? s - D * (1.0 - up) : s >= D * up ? s - D * up : uCabC.w - uCabD.y * (1.0 - up);
      if (t < since) { since = max(t, 0.0); film = exp(-since * 7.0) * (0.25 + 0.75 * texture(uNoise, vec2(r * 9.0, f * 0.15 + float(i) * 0.4)).r); }
    }
  }
  float white = 0.0, drop = 0.0, low = 0.0;
  for (int k = 0; k < 3; k++) {
    float cell = k == 0 ? 0.021 : k == 1 ? 0.0135 : 0.0085;
    vec2 g = p / cell + vec2(13.7, 41.3) * float(k + 1), c = floor(g), l = fract(g) - 0.5;
    vec4 h = paneHash(c + 71.0 * float(k));
    float P = 4.5 + 4.5 * h.x, at = T / P + h.y, age = fract(at) * P;
    vec4 w = paneHash(c + 17.0 * mod(floor(at), 61.0) + 7.0 * float(k));
    float e = fw / cell, far = smoothstep(0.30, 0.80, e), here = step(w.z, amt * 0.80) * step(age, since);
    vec2 d = l - (w.xy - 0.5) * 0.46;
    float th = atan(d.y, d.x), R = 0.13 + 0.15 * w.w;
    float rim = R * (1.0 + 0.20 * sin(th * 3.0 + w.x * 40.0) + 0.13 * sin(th * 7.0 + w.y * 60.0) + 0.10 * sin(th * 13.0 + w.x * 90.0));
    float melt = smoothstep(0.30, 1.0, age / (1.5 + 2.4 * w.w)), rr = mix(rim, R * 0.40, melt), len = length(d);
    float m = (1.0 - smoothstep(rr - max(0.05, e), rr + max(0.02, e), len)) * here;
    white += mix(m * (1.0 - melt) * (0.62 + 0.38 * smoothstep(rr, rr * 0.3, len)), amt * 0.055 * step(0.6, since), far);
    float wet = mix(m * melt, 0.0, far);
    if (wet > drop) { drop = wet; low = d.y / max(rr, 1e-3); }
  }
  // beside the wiped part it lies where the blades pushed it, thickest along their edge and at the foot
  vec2 nq = p * vec2(2.3, 2.9);
  float nz = texture(uNoise, nq).r * 0.6 + texture(uNoise, nq * 4.3).a * 0.4;
  float lay = uCabE.x * (0.62 * exp(-away * away / 0.0011) + 0.52 * smoothstep(0.0, 0.14, away) * mix(1.0, 0.35, smoothstep(0.10, 0.60, p.y))) * step(0.0, away);
  float side = smoothstep(0.0, 0.30, lay - nz * 0.62);
  // lit by the sky and the sun from outside; from the seat you see it from behind, the light coming through
  vec3 n = normalize(nOut);
  bool seat = dot(n, v) < 0.0;
  vec3 E = envIrradiance(n) + uSunColor.rgb * saturate(dot(n, uSunDir.xyz)) * shadowAt(vRel + n * 0.05, n);
  vec3 lit = E * RECIPROCAL_PI * vec3(0.84, 0.88, 0.93) + localLights(vec3(0.75), seat ? -n : n, vRel, v, 0.9, vec3(0.02)) * 0.6;
  vec3 snow = lit * (seat ? 0.60 : 1.0), pile = lit * (seat ? 0.34 + 0.16 * nz : 0.95);
  vec3 water = lit * mix(1.05, 0.22, smoothstep(-0.9, 0.9, low));   // (a drop shows the world upside down: the ground's dark above, the sky below)
  float aw = saturate(white) * 0.90, ad = drop * 0.34, af = film * 0.10, as = side * 0.93;
  vec3 c = mix(lit * 0.55 * af, water, ad);
  float a = 1.0 - (1.0 - af) * (1.0 - ad);
  c = mix(c, snow, aw); a = 1.0 - (1.0 - a) * (1.0 - aw);
  c = mix(c, pile, as); a = 1.0 - (1.0 - a) * (1.0 - as);
  return vec4(c / max(a, 1e-3), a);
}
#endif
float cabOpen(vec3 P, vec3 d, float s) {
  float hy = uCabA.z - uCabA.y;
  float kf = (uCabB.x - uCabB.y) / hy, kr = (uCabB.z - uCabB.w) / hy;
  float ts = (d.x > 0.0 ? uCabA.x - P.x : uCabA.x + P.x) / max(abs(d.x), 1e-3);
  float nf = d.z + kf * d.y, nr = -d.z + kr * d.y;
  float tf = nf > 1e-3 ? (uCabB.x + kf * (uCabA.y - P.y) - P.z) / nf : 1e3;
  float tr = nr > 1e-3 ? (P.z - uCabB.w - kr * (P.y - uCabA.y)) / nr : 1e3;
  ts = max(ts, 0.0); tf = max(tf, 0.0); tr = max(tr, 0.0);
  float tz = min(tf, tr), t = min(ts, tz);
  vec3 X = P + d * t;
  float o = smoothstep(uCabA.y - s, uCabA.y + s, X.y) * (1.0 - smoothstep(uCabA.z - 0.07 - s, uCabA.z - 0.07 + s, X.y));
  // the pillars: where the sides and the screens meet, and behind the front doors
  float corner = abs((d.x > 0.0 ? uCabA.x - P.x : uCabA.x + P.x) - tz * abs(d.x));
  o *= smoothstep(0.05 - s * 0.5, 0.09 + s, corner);
  float side = smoothstep(-0.05, 0.05, tz - ts);
  o *= 1.0 - side * (1.0 - smoothstep(0.05, 0.07 + s, abs(X.z - uCabC.w))) * (1.0 - 0.6 * saturate(s * 3.0));
  o = max(o, uCabD.w * smoothstep(uCabA.z - 0.07 - s, uCabA.z - 0.07 + s, X.y) * 0.25);
  return o;
}
// what a car's mirror shows: the sky, the mountains and the wood along the horizon, the snowy road running away behind
// the car (it moves with the world), the flank of the car in the outer ones, the rear window's frame in the inner one.
// P: the place on the mirror in the car's frame, r: the mirrored ray in the world
vec3 mirrorView(vec3 P, vec3 r, vec3 aX, vec3 aY, vec3 aZ) {
  vec3 rc = vec3(dot(r, aX), dot(r, aY), dot(r, aZ));
  vec3 hor = envIrradiance(normalize(vec3(r.x, 0.15, r.z))) * RECIPROCAL_PI, snow = uEnvGround.rgb * uHemiSky.w;
  vec3 col = envRadiance(vec3(r.x, max(r.y, 0.004), r.z), 0.02);
  vec2 az = normalize(r.xz);
  float n1 = texture(uNoise, az * 0.21 + 0.37).r, n2 = texture(uNoise, az * 0.9 + 0.61).r, n3 = texture(uNoise, az * 5.5 + 0.13).r;
  float hM = 0.035 + 0.16 * n1 + 0.035 * (n2 - 0.5), hT = 0.012 + 0.030 * n2 + 0.010 * n3;
  float slope = texture(uNoise, az * 1.6 + vec2(0.0, r.y * 2.4)).r;
  vec3 mount = mix(hor * vec3(0.42, 0.50, 0.66), snow * 0.72, smoothstep(0.38, 0.62, slope + (hM - r.y) * 0.4));
  mount = mix(mount, hor, 0.38);
  col = mix(col, mount, smoothstep(0.004, -0.004, r.y - hM));
  col = mix(col, hor * mix(vec3(0.035, 0.050, 0.045), vec3(0.11, 0.13, 0.14), n3), smoothstep(0.003, -0.003, r.y - hT));
  if (r.y < 0.0) {
    float t = (P.y + 0.02) / max(-r.y, 1e-3);
    vec2 w = uCamPos.xz + r.xz * t;
    float lx = P.x + rc.x * t, fd = exp(-t * 0.02), fine = exp(-t * 0.12);
    float g1 = texture(uNoise, w * 0.031).r, g2 = texture(uNoise, w * 0.23).r;
    vec3 grd = snow * (0.80 + 0.20 * mix(0.5, g1, fd) + 0.12 * (g2 - 0.5) * fine);
    float road = smoothstep(5.5, 5.1, lx + (g1 - 0.5) * 0.7) * smoothstep(-2.1, -1.7, lx + (g1 - 0.5) * 0.7);
    float lane = abs(mod(lx + 1.75, 3.4) - 1.7);
    float track = smoothstep(0.34, 0.12, abs(lane - 0.78) + (g2 - 0.5) * 0.18 * fine) * smoothstep(0.30, 0.52, g1 + 0.18);
    vec3 rd = mix(snow * 0.60, hor * 0.17, track * 0.62);
    grd = mix(grd, rd, road);
    float bank = smoothstep(0.35, 0.0, abs(lx - 5.7) - 0.15) + smoothstep(0.35, 0.0, abs(lx + 2.3) - 0.15);
    grd = mix(grd, snow * (0.98 + 0.1 * (g2 - 0.5)), saturate(bank) * 0.6);
    col = mix(mix(col, hor * 0.9, 0.25), grd, smoothstep(0.0, -0.012, r.y));
  }
  float W = uCabA.x;
  if (abs(P.x) < 0.32) {
    // through the cabin and out of the rear window
    float o = cabOpen(P, rc, 0.012);
    float zh = max(uCabB.z - 0.05, -1.35), th = (zh - P.z) / min(rc.z, -1e-3);
    vec2 h = P.xy + rc.xy * th;
    float hr = length(max(abs(vec2(abs(h.x) - 0.37, h.y - (uCabA.y + 0.02))) - vec2(0.09, 0.05), 0.0));
    if (uCabB.w < -1.3) o *= smoothstep(0.045, 0.060, hr);
    vec3 dark = hor * uCabA.w * mix(0.018, 0.10, smoothstep(uCabA.z - 0.12, uCabA.z, P.y + rc.y * 1.6)) * mix(vec3(1.0), uCabC.rgb * 2.2, 0.7);
    col = mix(dark, col * 0.72, o);
  } else {
    float sg = sign(P.x), F = W + 0.13;
    float tb = (sg * F - P.x) / (rc.x * sg < 0.0 ? rc.x : -sg * 1e-3);
    float zb = P.z + rc.z * tb, yb = P.y + rc.y * tb;
    float flank = step(0.0, tb) * smoothstep(-2.35, -2.25, zb) * smoothstep(uCabA.y + 0.02, uCabA.y - 0.02, yb);
    vec3 paint = (vTint.a > 0.0 ? vTint.rgb : vec3(0.12)) * hor * (0.55 + 0.5 * smoothstep(0.4, uCabA.y, yb));
    col = mix(col, paint + hor * 0.05, flank);
    float glassy = step(0.0, tb) * smoothstep(-2.0, -1.8, zb) * smoothstep(uCabA.y - 0.02, uCabA.y + 0.02, yb) * smoothstep(uCabA.z, uCabA.z - 0.06, yb);
    col = mix(col, hor * 0.14, glassy * 0.9);
  }
  return col * vec3(0.90, 0.94, 0.95);
}
#endif

// ---- boulders.js rockMaterial: the Meshy rocks' snow (the same value noise as the web game's ROCK_COMMON)
const vec3 ROCK_SNOW = vec3(0.86, 0.875, 0.895);   // (the terrain's snow albedo)
float rkHash(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float rkNoise(vec3 x) {
  vec3 i = floor(x), f = fract(x);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mix(rkHash(i), rkHash(i + vec3(1.0, 0.0, 0.0)), f.x), mix(rkHash(i + vec3(0.0, 1.0, 0.0)), rkHash(i + vec3(1.0, 1.0, 0.0)), f.x), f.y),
             mix(mix(rkHash(i + vec3(0.0, 0.0, 1.0)), rkHash(i + vec3(1.0, 0.0, 1.0)), f.x), mix(rkHash(i + vec3(0.0, 1.0, 1.0)), rkHash(i + vec3(1.0, 1.0, 1.0)), f.x), f.y), f.z);
}
float rkN(vec3 p) { return rkNoise(mat3(0.80, 0.36, -0.48, -0.60, 0.48, -0.64, 0.0, 0.80, 0.60) * p); }

// ---- vegetation.js pine shading
// (native) spruce / fir green-black needles (vegetation.js's logo navy read as blue trees once lit) and near-white snow
const vec3 PINE_SNOW = vec3(0.82, 0.845, 0.875);
vec3 pineNeedle(vec3 tex);
float pineTexSnow(vec3 tex);
// (what is under the snow of a bough that lost it: needles, taken from beside it on the same branch where none lies; it
// was one flat dark colour, a shaken crown looked like cut cardboard)
vec3 pineBare(vec2 uv, float nh) {
  vec3 nd = vec3(0.062, 0.098, 0.047) * (0.55 + 0.9 * slTuft(vec2(uv.x + uv.y, uv.x - uv.y) * vec2(420.0, 90.0))); float got = 0.0;
  vec2 o[4] = vec2[4](vec2(0.071, 0.043), vec2(-0.093, 0.061), vec2(0.037, -0.117), vec2(-0.141, -0.083));
  for (int i = 0; i < 4; i++) {
    vec4 t = texture(uBase, uv + o[i]);
    float w = (1.0 - got) * step(0.55, t.a) * step(pineTexSnow(t.rgb), 0.25) * step(t.r, t.g * 1.04);
    nd = mix(nd, pineNeedle(t.rgb) * 1.4, w); got = max(got, w);
  }
  nd.r = min(nd.r, nd.g * 0.74);   // (Dec 30 2026, the user: broken boughs looked gold: spruce green, also in a low sun)
  return nd * (0.72 + 0.56 * nh);
}
vec3 pineNeedle(vec3 tex) {
  if (tex.r > tex.g * (vUV.x > 0.5 && vUV.x < 0.75 && vUV.y > 0.75 ? 0.97 : 1.08)) return tex * 0.62;   // (the bark: its corner of the trees' picture)
  // (Dec 25 2026: the needles' own colours, from the modelled branches' photographs; the old two greens only as a tint)
  float k = clamp(dot(tex, vec3(0.2126, 0.7152, 0.0722)) * uFlags3.w, 0.15, 2.2);
  vec3 c = mix(tex * 1.45, mix(vec3(0.011, 0.021, 0.014), vec3(0.040, 0.060, 0.032), smoothstep(0.4, 1.8, k)) * (0.6 + 0.4 * k), 0.3);
  // (Dec 30 2026: their olive came out khaki in the warm sun; spruce stays green in it)
  // (not where hoar frost lies on them: grey, it came out turquoise)
  float hoar = smoothstep(0.6, 0.85, min(min(tex.r, tex.g), tex.b) / max(max(max(tex.r, tex.g), tex.b), 1e-4));
  c.r = mix(min(c.r, c.g * 0.66), c.r, hoar);
  return mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, 0.80);   // (a sunlit bough was grass green)
}
float pineTexSnow(vec3 tex) {
  float hi = max(max(tex.r, tex.g), tex.b);
  return smoothstep(0.6, 0.82, min(min(tex.r, tex.g), tex.b) / max(hi, 1e-4)) * smoothstep(0.12, 0.3, hi);
}
float pineSnowMask(vec3 tex, vec3 wn, vec3 op, float veil) {
  float n = texture(uNoise, op.xz * 2.6 + vec2(op.y * 1.9, -op.y * 1.4)).r;
  return max(pineTexSnow(tex), smoothstep(0.45, 0.85, wn.y) * smoothstep(0.5, 0.66, n) * 0.35 * veil);
}

// bus.js SNOW_GLSL: the road snow's value noise
float rdH(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float rdN(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(rdH(i), rdH(i + vec2(1.0, 0.0)), f.x), mix(rdH(i + vec2(0.0, 1.0)), rdH(i + vec2(1.0, 1.0)), f.x), f.y); }
#ifndef SL_LOW
// what a car's polished paint mirrors, sharp as in a mirror: the sky, a range of snowy mountains, the dark woods at their feet,
// the snow lying round about and the darker road the car stands on
vec3 coatWorld(vec3 r) {
  float hl = max(length(r.xz), 1e-3), e = r.y / hl, a = atan(r.x / hl, -r.z / hl) * (0.5 * RECIPROCAL_PI) + 0.5, px = max(fwidth(e), 0.004);
  vec3 snow = uEnvGround.rgb * uHemiSky.w;
  vec3 sky = envRadiance(vec3(r.x, abs(r.y) + 0.02 * hl, r.z), 0.03) * 1.15 + uFogColor.rgb * (exp(-abs(e) * 4.0) * 0.55 * uHemiSky.w);
  float m1 = 0.10 + 0.34 * textureLod(uNoise, vec2(a * 2.0, 0.13), 0.0).r + 0.08 * textureLod(uNoise, vec2(a * 9.0, 0.41), 0.0).r;
  float m2 = 0.05 + 0.16 * textureLod(uNoise, vec2(a * 3.0, 0.63), 0.0).r + 0.035 * textureLod(uNoise, vec2(a * 31.0, 0.87), 0.0).r;
  float rock = smoothstep(0.48, 0.62, textureLod(uNoise, vec2(a * 17.0 + e * 2.3, e * 1.9 + 0.2), 0.0).r) * 0.6;
  vec3 c = mix(sky, mix(mix(snow * vec3(0.78, 0.84, 0.95), snow * vec3(0.26, 0.30, 0.38), rock), uFogColor.rgb * uHemiSky.w, 0.25), smoothstep(m1 + px, m1 - px, e));
  c = mix(c, snow * vec3(0.055, 0.075, 0.075), smoothstep(m2 + px, m2 - px, e));
  return mix(c, snow * mix(0.80, 0.20, smoothstep(-0.10, -0.75, e)), smoothstep(px, -px, e));
}
#endif
// what a piece of ice mirrors and lets through: the sky's gradient above, the snowfields below
vec3 iceWorld(vec3 r) {
  vec3 up = envRadiance(vec3(r.x, abs(r.y), r.z), 0.03) * 1.25 + uFogColor.rgb * (exp(-abs(r.y) * 5.0) * 0.5 * uHemiSky.w);
  return mix(up, uEnvGround.rgb * uHemiSky.w * 0.8, smoothstep(0.05, -0.14, r.y));
}
float rdF(vec2 p) { return rdN(p) * 0.5 + rdN(p * 2.03 + 7.1) * 0.25 + rdN(p * 4.01 + 3.3) * 0.125 + rdN(p * 8.1 + 1.7) * 0.0625; }
// a cleared road (roads, junctions, car parks, the asphalt of the village's forecourts): grey tarmac, darker where it is wet;
// the snow lies ragged along its edge (e metres inside it), in worn patches as the place has them and thin between the
// lanes, c metres from the middle, s along (el: as e, for the painted edge line, which runs on past a forecourt); where
// wheels go it is gone sooner, never as an even stripe. lane, line: how much of the lanes' and of the edge line's marks there is; keep: of the snow. Gives how much of what you see is snow
float roadLook(vec2 Wp, float e, float el, float c, float s, float lane, float line, float keep, float dist, out vec3 col, out float wet, out vec2 tilt) {
  float px = max(length(dFdx(Wp)), length(dFdy(Wp)));
  vec4 a = texture(uNoise, Wp * 0.0123 + 0.31), b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Wp * 0.061 + 0.4);
  vec4 g = texture(uNoise, Wp * 0.43 + 0.7), f = texture(uNoise, mat2(0.6, -0.8, 0.8, 0.6) * Wp * 1.9 + 0.1), sp = texture(uNoise, Wp.yx * 1.57 + 0.57);
  vec4 l = texture(uNoise, vec2(s * 0.013 + 0.2, c * 0.085 + 0.13));
  float wan = (texture(uNoise, vec2(s * 0.0031, 0.17)).r - 0.515) * 1.7 + (texture(uNoise, vec2(s * 0.0137, 0.61)).a - 0.5) * 0.8;
  float t = abs(c - wan), wid = 0.26 + 0.16 * l.a, u1 = (t - 0.95) / wid, u2 = (t - 2.4) / (wid * 1.1), u3 = t / 0.5;
  float wheel = max(exp(-u1 * u1), 0.85 * exp(-u2 * u2)) * lane, mid = exp(-u3 * u3) * lane, along = mix(b.a, l.r * 0.55 + b.a * 0.45, lane);
  float broken = smoothstep(0.36, 0.60, along), stay = smoothstep(0.42, 0.66, a.r * 0.62 + b.r * 0.38);
  float h = -0.34 + 0.96 * stay + 0.34 * mid * smoothstep(0.42, 0.62, a.a * 0.5 + b.a * 0.5) + 0.7 * uMisc.y;
  h += -wheel * 0.75 * (0.25 + 0.75 * broken) + (along - 0.5) * 0.9;
  float side = clamp(0.95 - max(e - 0.80 * smoothstep(0.46, 0.76, a.a * 0.45 + b.a * 0.55), -0.3) / 0.36, 0.0, 1.6);
  h = max(h, side);
  float k = h + (g.r - 0.515) * 1.15 * clamp(1.0 - px * 3.0, 0.0, 1.0) + (b.r - 0.515) * 1.0 + (f.r - 0.515) * 0.35 * clamp(1.0 - px * 8.0, 0.0, 1.0);
  float soft = 0.12 + min(max(px * 1.2 - 0.04, 0.0), 0.22), cover = smoothstep(0.5 - soft, 0.5 + soft, k) * keep;
  float slush = smoothstep(0.02, 0.42, k) * (1.0 - cover) * keep;
  wet = clamp(smoothstep(0.40, 0.62, a.a * 0.5 + b.a * 0.5) * 0.8 + 0.45 * wheel * broken, 0.0, 1.0) * (1.0 - cover) * keep;
  float grain = 0.515 + ((sp.r - 0.515) * 0.7 + (f.a - 0.5) * 0.7) * (1.0 - clamp(px * 14.0, 0.0, 1.0));
  col = vec3(0.116, 0.118, 0.123) * (0.62 + 0.75 * grain);
  col = mix(col, vec3(0.205, 0.204, 0.203) * (0.82 + 0.35 * f.a), 0.55 * (1.0 - wet) * smoothstep(0.30, 0.70, b.r * 0.5 + along * 0.5));
  col *= 1.0 - 0.42 * wet;
  // (each line as wide as it is across, however flat you look along it: sharp far down the road)
  float ae = max(fwidth(el), 0.004), ac = max(fwidth(c), 0.004), al = max(fwidth(s), 0.02), ph = mod(s, 6.75);
  float mark = clamp((0.075 - abs(el - 0.381)) / ae + 0.5, 0.0, 1.0) * min(1.0, 0.15 / ae) * line;
  mark = max(mark, clamp((0.055 - abs(c)) / ac + 0.5, 0.0, 1.0) * min(1.0, 0.11 / ac) * mix(clamp(min(ph - 1.1, 5.15 - ph) / al + 0.5, 0.0, 1.0), 0.6, smoothstep(2.0, 6.0, al)) * lane);
  col = mix(col, vec3(0.60, 0.605, 0.59) * (0.9 + 0.2 * f.r), mark * (0.86 - 0.5 * smoothstep(0.50, 0.72, g.r * 0.5 + b.a * 0.5)));
  col = mix(col, vec3(0.20, 0.186, 0.172) * (0.75 + 0.5 * g.r), slush * 0.7);
  // (the ground's own snow at the sides, worn and grey between the wheels)
  vec3 lay = mix(vec3(0.785, 0.775, 0.76), vec3(0.87, 0.86, 0.85), smoothstep(70.0, 210.0, length(Wp)));
  lay = mix(lay, vec3(0.63, 0.615, 0.595), clamp(1.0 - side * 0.9, 0.0, 1.0) * (0.35 + 0.65 * smoothstep(0.40, 0.65, b.a))) * (0.90 + 0.2 * g.r);
  col = mix(col, lay * mix(0.80, 1.0, smoothstep(0.45, 1.0, k)), cover);
  float near1 = 1.0 - smoothstep(18.0, 60.0, dist), near2 = 1.0 - smoothstep(6.0, 20.0, dist);
  tilt = -((b.gb - 0.5) * 0.25 + ((g.gb - 0.5) * 0.55 + (f.gb - 0.5) * 0.40 * near2) * near1) * cover - (sp.gb - 0.5) * 0.35 * near2 * (1.0 - cover) * (1.0 - wet);
  return cover;
}
void main() {
#ifdef SKINNED
  float inJacket = 0.0; bool inNeck = false, capped = false;
  if (uCutA.w > 0.0) {
    // (Dec 31 2026, the user, a picture from a seat of the train: "fix this everywhere but still keep it so you see your
    // body": neck and head were folded into one point under the eye, and the collar and shoulders were drawn out to it in
    // long streaks. Cut off cleanly now, and where you look down into the jacket there is its dark inside)
    float ch = dot(vCut.xyz, uCutB.xyz), cr = length(vCut.xyz - uCutB.xyz * ch);
    if ((uCutJ.z < 0.2 && ch > uCutB.w && cr < uCutA.w) || (vCut.w > 0.5 && ch > uCutB.w - 0.05) || (length(vRel) < 0.16 && cr < 0.34)) discard;
    // (Dec 31 2026, the user, from a seat: "MAKE IT SO EVEYWHERE YOU DONT SEE YOUR JACKET WHEN YOU LOOK DOWN JUST YOUR BODY
    // AND LEGS and hands": with your head turned to the side you looked past your own shoulder into the neck of the jacket.
    // Back and shoulders give way as you turn; the front, legs and hands stay)
    vec3 cutSide = normalize(cross(uCutB.xyz, vec3(0.0, 0.0, 1.0)));
    if (uCutJ.z > 0.0) {   // (between arm and trunk nothing is stretched across: what became much longer than it was made)
      vec3 a = dFdx(vRel), b = dFdy(vRel), a0 = dFdx(vCut.xyz) * vScale, b0 = dFdy(vCut.xyz) * vScale;
      float g11 = dot(a0, a0), g12 = dot(a0, b0), g22 = dot(b0, b0);
      if (dot(a, a) * g22 - 2.0 * dot(a, b) * g12 + dot(b, b) * g11 > 9.0 * max(g11 * g22 - g12 * g12, 1e-14)) discard;
    }
    if (!gl_FrontFacing) inJacket = 1.0 - 0.75 * exp(-max(uCutB.w - ch, 0.0) * 22.0);
    // (what you see through the opening the cut leaves lies inside you: arms, neck, seams. Dark, all of it)
    float eh = dot(vCutEye.xyz, uCutB.xyz);
    if (eh > uCutB.w && ch < uCutB.w) {
      vec3 q = mix(vCutEye.xyz, vCut.xyz, (eh - uCutB.w) / (eh - ch)) - uCutB.xyz * uCutB.w;
      inNeck = length(vec2(dot(q, cutSide) / 0.165, (dot(q, cross(cutSide, uCutB.xyz)) - 0.015) / 0.105)) < 1.0;
      if (inNeck) inJacket = 1.0;
    }
    // (turned: no hole anywhere: what a cut opens is closed again, seen as cloth lying across it)
    if (uCutJ.z > 0.2) { capped = !gl_FrontFacing; inNeck = false; inJacket = 0.0; }
    // (an arm folded into its shoulder lies there inside out: that is the cloth over the armhole, not the jacket's dark)
    if (uCutJ.w > 0.5 && vCutEye.w > 0.002) { capped = !gl_FrontFacing; inNeck = false; inJacket = 0.0; }
  }
#endif
  if (uFanBase.w < -0.5) {   // fans.js blobMaterial: the soft contact shade under a crowd person (multiplied onto the snow)
    float r = min(1.0, length(vUV * 2.0 - 1.0));
    float a = pow(1.0 - r * r, 2.2) * (0.45 + 0.55 * (1.0 - smoothstep(0.0, 0.4, r)));   // dark core under the boots
    a *= uFanCol.x * (1.0 - smoothstep(45.0, 90.0, 1.0 / gl_FragCoord.w));
    oColor = vec4(mix(vec3(1.0), uFanBase.xyz, a), 1.0);
    return;
  }
#ifndef SL_PREZ
  // (SL_PREZ: the alpha-tested foliage after its depth prepass: what the prepass kept is what passes the depth test,
  // so this variant has no discard and the GPU shades each pixel of the forest once)
  if (slLodGone(vLodFade, vLodHow, vObj, ign(gl_FragCoord.xy))) discard;
#endif
  if (SHK > 8.5 && SHK < 9.5 && uMat.x > 0.5) {
    // a room's misty window (below High): grey frosted glass seen from inside, the hour's soft light (uEmissive)
    // coming through, brighter toward the top, a mottled mist and frost creeping in from the frame (vColor.xy: the
    // pane's size in metres)
    vec2 m = vUV * vColor.xy;
    float edge = min(min(m.x, vColor.x - m.x), min(m.y, vColor.y - m.y));
    float n1 = texture(uNoise, m * 0.23 + vec2(0.31, 0.17)).r, n2 = texture(uNoise, m * 1.1 + vec2(0.7, 0.4)).r;
    float glow = 0.72 + 0.45 * smoothstep(0.0, 1.0, vUV.y) + 0.10 * (1.0 - abs(vUV.x * 2.0 - 1.0));
    vec3 c = uEmissive * glow * (0.96 + 0.08 * n1);
    if (uBaseColor.w > 0.5) {
      // what lies outside, sharp behind the glass: the village all round, photographed in the game
      // (textures/window_village.webp: above by day, below at night), by the direction you look in. uBaseColor: x night,
      // y the room's gain, z 1 = the mirror image in a polished floor
      vec3 V = vRel; if (uBaseColor.z > 0.5) V.y = -V.y;
      vec2 pv = vec2(atan(V.x, V.z) * 0.15915494 + 0.5, clamp(0.5 - atan(V.y, length(V.xz)) * 0.71619724, 0.01, 0.99) * 0.5);
      vec3 day = textureLod(uEmissiveMap, pv, 0.0).rgb * uEmissive / vec3(0.46, 0.50, 0.56), night = textureLod(uEmissiveMap, pv + vec2(0.0, 0.5), 0.0).rgb * uBaseColor.y;
      c = mix(mix(day, night, uBaseColor.x) * 1.12, c, 0.05);
    }
    float frost = 1.0 - smoothstep(0.03, 0.12 + 0.20 * n2, edge + 0.06 * (n1 - 0.5));
    if (uBaseColor.w > 0.5) frost = (1.0 - smoothstep(0.0, 0.05 + 0.09 * n2, edge + 0.04 * (n1 - 0.5))) * 0.8;   // (only a rim of it, along the frame)
    c = mix(c, uEmissive * vec3(1.45, 1.5, 1.6) + vec3(0.015), frost * 0.7);
    oColor = vec4(c, 1.0);
    return;
  }
  if (SHK > 8.5 && SHK < 9.5 && uMat.x < -0.5) {
    // a wall mirror (game/shop_mirror): the room as drawn from behind the glass. Every point of the glass lies where it lay
    // for that camera, so its own projection finds the picture; four taps smooth the larger picture down to the screen
    // (vColor.xy: the glass's size in metres, for the bevel along its edge)
    vec2 m = vUV * vColor.xy;
    float edge = min(min(m.x, vColor.x - m.x), min(m.y, vColor.y - m.y));
    vec4 pc = uMirrorVP * vec4(vRel + uMirrorEye.xyz, 1.0);
    vec2 suv = pc.xy / max(pc.w, 1e-4) * 0.5 + 0.5;
    float bevel = 1.0 - smoothstep(0.014, 0.017, edge);
    suv += bevel * 0.006 * vec2(sign(m.x - vColor.x * 0.5), 0.0);   // (the cut edge bends what it shows a little aside)
    vec2 px = 0.25 * (abs(dFdx(suv)) + abs(dFdy(suv)));
    vec3 c = texture(uEmissiveMap, suv + vec2(px.x, px.y)).rgb + texture(uEmissiveMap, suv + vec2(-px.x, px.y)).rgb
           + texture(uEmissiveMap, suv + vec2(px.x, -px.y)).rgb + texture(uEmissiveMap, suv - vec2(px.x, px.y)).rgb;
    oColor = vec4(c * 0.25 * uEmissive * (1.0 + 0.16 * bevel), 1.0);
    return;
  }
  if (SHK > 8.5 && SHK < 9.5) {
    // a room's window (liveportal.js): the world as the portal pass drew it, by the pixel's place on the screen
    // (on the screen of the frame it was drawn in: it is drawn every other frame)
    vec4 pc = uPortalVP * vec4(vRel + uPortalEye.xyz, 1.0);
    vec2 suv = pc.xy / max(pc.w, 1e-4) * 0.5 + 0.5;
    if (uMat.z < 0.0) suv.y = 1.0 - suv.y;   // (its mirror image in a polished floor)
    oColor = vec4(texture(uEmissiveMap, suv).rgb * uEmissive, 1.0);
    return;
  }
#ifndef SL_PREZ
  if (slClipped(vRel)) discard;
  if (SHK > 0.5 && SHK < 1.5) {   // (boughs right at the lens dissolve, as in the prepass)
    float nd = length(vRel);
    if (vTint.a >= 0.0 && nd < 0.86 && nd < slBoughEnd(vUV, textureLod(uBase, vUV, 1.0).rgb)) discard;
  }
#ifdef SL_HURT
  if (slHurtGone()) discard;
#endif
#endif
  if (SHK > 4.5 && SHK < 5.5) {
    // a lamp's lit graphics (carlights.js lampsOn: the material's emissive x its map): only the emission, added
    vec3 e = vTint.a > 0.0 ? vTint.rgb : uEmissive;
    if (uFlags2.y > 0.5) e *= texture(uEmissiveMap, vUV).rgb;
    float fogT = 1.0 - saturate(1.0 - exp(-uFogParams.x * exp(-max(uCamPos.y, 0.0) * uFogParams.y) * length(vRel)));
    oColor = vec4(e * fogT, 1.0);
    return;
  }
  vec4 base = uBaseColor;
  if (vTint.a > 0.0 && uFlags3.x > 0.5 && uFlags3.x < 1.5) base.rgb = vTint.rgb;
  vec3 texel = vec3(1.0);
  if (uFlags.x > 0.5) { vec4 t = texture(uBase, vUV, uMisc3.x); texel = t.rgb; base *= t; }
#ifdef SKINNED
  // (Jan 1 2027, the user: "when you turn while skiing you still kinda see your jacket in 1st person mode": its lower edge lay
  // over the boots as a bright strip. What is left of it there is the trousers' colour)
  if (uCutCoat.x > 0.0 && vObj.y > uCutCoat.x) { texel = textureLod(uBase, uCutCoat.yz, 4.0).rgb; base.rgb = uBaseColor.rgb * texel; }
#endif
  if (vTint.a > 0.0 && uFlags3.x > 2.5) base.rgb *= vTint.rgb;   // (3: a wheel's metal, the rim colour multiplied over it)
  else if (vTint.a > 0.0 && uFlags3.x > 1.5) {
    float red = smoothstep(0.04, 0.2, base.r - max(base.g, base.b) * 1.1);
    base.rgb = mix(base.rgb, vTint.rgb * (0.35 + 2.4 * dot(base.rgb, vec3(0.5, 0.35, 0.15))), red * vTint.a);
  }
  if (uFlags2.x > 0.5 && uFlags2.x < 1.5) base.rgb *= uFlags2.w > 0.5 ? vColor * vColor : vColor;
  // (a car's own shade, worked out beforehand for every corner: 1 in the open, 0 deep in the gap beside a door)
  float ownA = uFlags2.x > 1.5 ? vColor.x * vColor.x : 1.0, ownS = smoothstep(0.03, 0.42, ownA);
#ifndef SL_PREZ
  if (uFanCol.a < 1.0) {   // fans.js: the screen-door cross-fade (LOD switches, people coming on / off stage)
    float dth = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    if (uFanCol.a < -1.5) { if (dth < -uFanCol.a - 2.0) discard; } else if (dth >= uFanCol.a) discard;
  }
#endif
  if (uFanCol.r >= 0.0 && uFanBase.z > 0.0) {
    // fans.js jacket recolour: texels near the jacket's own hue take the person's colour, folds / shading kept
    vec3 c = base.rgb;
    float Y = dot(c, vec3(0.299, 0.587, 0.114));
    vec2 iq = vec2(dot(c, vec3(0.596, -0.274, -0.322)), dot(c, vec3(0.211, -0.523, 0.312)));
    float bc = length(uFanBase.xy), ch = length(iq);
    float cs = dot(iq, uFanBase.xy) / max(ch * bc, 1e-6);
    float sat = (ch / max(Y, 0.004)) / (bc / uFanBase.z);
    float k = vFanMask * smoothstep(uFanBase.w - 0.2, uFanBase.w - 0.04, cs) * smoothstep(0.28, 0.5, sat) * smoothstep(0.004, 0.012, ch);
    base.rgb = mix(c, uFanCol.rgb * clamp(Y / uFanBase.z, 0.0, 2.2), k);
  }
  if (uMat.w >= 0.0) {
    // alpha test with a sharpened, mip-stable edge (alpha to coverage under MSAA smooths it)
    float a = (base.a - uMat.w) / max(fwidth(base.a), 1e-4) + 0.5;
#ifdef SL_A2C
#ifndef SL_PREZ
    if (a < 0.02) discard;
#endif
    base.a = clamp(a, 0.0, 1.0);
#else
#ifndef SL_PREZ
    if (a < 0.5) discard;
#endif
    base.a = 1.0;
#endif
  }
  float metallic = uMat.x, rough = uMat.y;
  if (uFlags.y > 0.5) { vec4 mr = texture(uMR, vUV, uMisc3.x); rough *= mr.g; metallic *= mr.b; }
  // (shading 6: the gondola cabin, whose windows become tinted, reflecting glass)
  float pane = 0.0;
  if (SHK > 5.5 && SHK < 6.5) {
    // (the cabin's windows are painted into its colour map — pale lilac panes with the seats behind them — on the
    // upright sides between the sills and the roof: the texels that are not the red paint there are glass)
    float redSat = texel.r - max(texel.g, texel.b);
    pane = (1.0 - smoothstep(0.1, 0.28, redSat)) * smoothstep(0.06, 0.18, max(texel.r, max(texel.g, texel.b)))
         * smoothstep(-0.4, -0.31, vObj.y) * (1.0 - smoothstep(0.3, 0.39, vObj.y)) * (1.0 - smoothstep(0.45, 0.7, abs(normalize(vNormal).y)));
    base.rgb = mix(base.rgb, base.rgb * 0.42, pane);   // tinted glass: what is behind it shows dimly
    rough = mix(rough, 0.06, pane); metallic = mix(metallic, 0.0, pane);
  }
  vec3 gn = normalize(vNormal);
  vec3 v = normalize(-vRel);
  float dist = length(vRel);
#ifdef SKINNED
  if (capped) { if (uFlags.x > 0.5) base.rgb *= textureLod(uBase, vUV, 5.0).rgb / max(texel, vec3(0.02)); gn = vec3(0.0, 1.0, 0.0); rough = 0.9; metallic = 0.0; }
  else if (uCutA.w > 0.0 && (inNeck || !gl_FrontFacing)) { base.rgb = vec3(dot(base.rgb, vec3(0.3333))) * 0.35 * (1.0 - 0.97 * inJacket); gn = -gn; rough = 1.0; metallic = 0.0; }
#endif
  if (uFlags.w > 0.5 && (SHK < 0.5 || SHK > 1.5)) {   // (the spruces' boughs keep their own normals: the crown is lit as one body)
    // double sided: the side of the triangle you see (its own plane from the derivatives, as gl_FrontFacing in the
    // JS), not the interpolated normal against the view: that flipped on smooth-shaded silhouettes (dark rims)
    vec3 fn = cross(dFdx(vRel), dFdy(vRel));
    if (dot(fn, v) < 0.0) fn = -fn;
    if (dot(gn, fn) < 0.0) gn = -gn;
  }
  vec3 n = gn;
  int kind = int(SHK + 0.5);
#if !defined(SL_PINE) && !defined(SL_PREZ)
  if (kind == 20) { oColor = snowyScreen(normalize(vNormal), v); return; }
#endif
#ifdef SL_LOW
  if (uFlags.z > 0.5 && dist < 30.0) {   // (simplified shaders: no normal maps past 30 m)
#else
  if (uFlags.z > 0.5) {
#endif
    // (x and y from the map, z rebuilt: the normal maps are two-channel BC5 where the device takes it)
    vec3 tn = vec3(texture(uNormalMap, vUV, uMisc3.x).xy * 2.0 - 1.0, 0.0);
    tn.z = sqrt(max(1.0 - dot(tn.xy, tn.xy), 0.0));
    tn.xy *= uMat.z;
#ifndef SL_LOW
    // (the jacket's weave, 8 texels to a thread: gone before its threads are finer than the picture's own dots, or the two beat in rings)
    vec2 wt = fwidth(vUV) * 128.0;
    if (textureSize(uNormalMap, 0).x == 128) tn.xy *= 1.0 - smoothstep(1.1, 2.4, max(wt.x, wt.y));
#endif
    n = perturbNormal(n, vRel, vUV, normalize(tn));
  }
  float snowA = 0.0, lying = 0.0;   // (lying, kinds 8 and 13: how much of what you see is snow)
  if (kind == 8) {
    // a road, a car park, a junction: one surface (world/road_surface.cpp). vUV: x across the strip, y metres / 13.5 along it;
    // vColor: r the lines and lanes (0 none, 0.5 the edge line, 1 all), g how much snow it keeps (none in a road tunnel) or, on
    // a junction's sheet, how much of that there is, b metres inside the edge of it all. uFlags4.w: 1 a road, 2 a car park,
    // 3 a junction's sheet, which runs out under the snow beside it
    vec2 Wp = vRel.xz + uCamPos.xz;
    bool strip = uFlags4.w < 1.5, sheet = uFlags4.w > 2.5;
    float e = vColor.b * 5.1 - 1.5, wet = 0.0;
    vec4 b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Wp * 0.31 + 0.4);
    if (sheet) base.a = vColor.g * smoothstep(-1.15, -0.45, e + (b.r - 0.5) * 1.3 + (b.a - 0.5) * 0.7);
    else base.a = 1.0;
    vec2 tilt = vec2(0.0);
    lying = roadLook(Wp, e, e, (vUV.x - 0.5) * 6.8, vUV.y * 13.5, clamp(vColor.r * 2.0 - 1.0, 0.0, 1.0), min(vColor.r * 2.0, 1.0), strip ? vColor.g : 1.0, dist, base.rgb, wet, tilt);
    n = normalize(gn + vec3(tilt.x, 0.0, tilt.y));
    rough = mix(mix(0.88, 0.42, wet), 0.86, lying); metallic = 0.0;
  }
  if (kind == 11) {
    // the streets' granite setts: trodden snow in patches by the place in the world (the painted ones came back every 3 m),
    // more towards the sides, its thin edge broken up by the stones' crowns
    vec2 Wp = vRel.xz + uCamPos.xz;
    float side = abs(vUV.x - 0.5) * 2.0, crown = dot(base.rgb, vec3(0.33));
    float lie = rdF(Wp * 0.13 + 7.0) * 0.72 + rdF(Wp * 0.55 + 31.0) * 0.28, fine = rdF(Wp * 3.1);
    float cover = (lie - 0.50 + 0.30 * max(0.0, side - 0.35)) * 4.2 + (fine - 0.5) * 1.1;
    float snow = smoothstep(0.05, 0.75, cover) * 0.94, damp = smoothstep(0.62, 0.40, lie) * 0.30;
    base.rgb *= 1.0 - damp;                                    // (wet stone where people keep it clear)
    base.rgb = mix(base.rgb, vec3(0.70, 0.73, 0.77) * (0.86 + 0.20 * fine) * (0.90 + 0.22 * smoothstep(0.5, 1.6, cover)), snow);
    rough = mix(rough * (1.0 - damp), 0.86, snow);
  }
  if (kind == 10) {
    // heaped snow (a wall's drift, the plough's bank): the ground's own snow, grain and crumbs (shaders_terrain.h)
    vec3 wp = vRel + uCamPos.xyz;
    float ns = 1.0 - smoothstep(18.0, 70.0, dist), nf = 1.0 - smoothstep(6.0, 22.0, dist);
    // (its steep sides take the grain from the side: from above it ran down them in streaks)
    vec3 sw = pow(abs(gn), vec3(3.0)); sw /= sw.x + sw.y + sw.z;
    vec4 tone = vec4(0.0); vec3 dn = vec3(0.0);
    for (int ax = 0; ax < 3; ax++) {
      float w = ax == 0 ? sw.x : ax == 1 ? sw.y : sw.z;
      vec2 P = ax == 0 ? wp.zy : ax == 1 ? wp.xz : wp.xy;
      vec4 a = texture(uNoise, P * 0.21), b = texture(uNoise, mat2(0.6, -0.8, 0.8, 0.6) * P * 0.62 + 0.37), c = texture(uNoise, P.yx * 2.1 + 0.11);
      vec2 g = (a.gb - 0.5) * 0.85 + ((b.gb - 0.5) * 0.65 + (c.gb - 0.5) * 0.32 * nf) * ns;
      tone += vec4(a.a, b.r, 0.0, 0.0) * w;
      dn += (ax == 0 ? vec3(0.0, g.y, g.x) : ax == 1 ? vec3(g.x, 0.0, g.y) : vec3(g.x, g.y, 0.0)) * w;
    }
    n = normalize(n - dn);
    base.rgb *= mix(vec3(0.93, 0.955, 0.985), vec3(1.05, 1.035, 1.01), smoothstep(0.3, 0.7, tone.x)) * (0.96 + 0.08 * tone.y);
    rough = 0.86;
  }
#ifndef SL_PINE
  if (kind == 16) {
    // the railways' ballast (world/track_near.cpp): crushed stone, the snow in its gaps first, then over all of it.
    // vUV: metres across and along the track; vColor: x how much snow, y rust from the rails, z how wet and swept
    vec2 Wp = vRel.xz + uCamPos.xz;
    float px = max(length(dFdx(vUV)), length(dFdy(vUV))), seen = 1.0 - smoothstep(0.010, 0.045, px);
    vec4 a = texture(uNoise, Wp * 0.041 + 0.13), b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Wp * 0.19 + 0.4), c = texture(uNoise, Wp * 0.87), f = texture(uNoise, Wp.yx * 3.1 + 0.3);
    // (two lays of the same stones, turned: where the one lies higher it shows, so no tile comes back)
    const mat2 TURN = mat2(0.7547, 0.656, -0.656, 0.7547);
    vec2 s1 = vUV * 0.5, s2 = TURN * vUV * 0.5 + 0.37;
    vec4 t1 = texture(uBase, s1, uMisc3.x), t2 = texture(uBase, s2, uMisc3.x);
    float pick = smoothstep(-0.12, 0.12, t2.a - t1.a + (b.r - 0.5) * 2.4);
    vec4 st = mix(t1, t2, pick);
    vec4 u1 = texture(uMR, s1), u2 = texture(uMR, s2);
    vec2 nx = mix(u1.xy * 2.0 - 1.0, (u2.xy * 2.0 - 1.0) * TURN, pick);
    vec3 stone = st.rgb * mix(0.78, 1.22, smoothstep(0.34, 0.66, a.r * 0.6 + b.b * 0.4)) * mix(vec3(1.05, 1.0, 0.94), vec3(0.95, 0.99, 1.04), smoothstep(0.4, 0.6, a.b));
    stone = mix(stone, dot(stone, vec3(0.35, 0.5, 0.15)) * vec3(1.42, 0.92, 0.66), 0.62 * vColor.y * smoothstep(0.30, 0.62, c.r * 0.5 + b.a * 0.5 + 0.12));
    float damp = clamp(0.25 + 0.6 * vColor.z * smoothstep(0.35, 0.62, b.g * 0.6 + a.a * 0.4), 0.0, 1.0);
    stone *= mix(1.0, 0.62, damp);
    float high = mix(0.5, st.a, seen), soft = mix(0.30, 0.13, seen);
    float lie = vColor.x * 1.5 - 0.22 + (c.g - 0.5) * 0.55 + (f.r - 0.5) * 0.30 * seen + 0.45 * uMisc.y;
    lying = smoothstep(high - soft, high + soft, lie) * smoothstep(0.02, 0.10, vColor.x + uMisc.y);
    vec3 snowC = mix(vec3(0.80, 0.80, 0.80), vec3(0.88, 0.875, 0.865), smoothstep(0.35, 0.95, vColor.x)) * (0.93 + 0.14 * c.a) * mix(0.90, 1.0, smoothstep(0.2, 0.9, lying));
    snowC = mix(snowC, snowC * vec3(0.86, 0.79, 0.72), 0.5 * vColor.y * smoothstep(0.42, 0.62, b.a));
    base = vec4(mix(stone, snowC, lying), 1.0);
    metallic = 0.0;
    rough = mix(mix(0.92, 0.55, damp), 0.80, lying);
    vec3 tn = vec3(nx * (1.0 - 0.93 * lying) * seen * 1.15, 0.0);
    float ns = 1.0 - smoothstep(18.0, 60.0, dist);
    tn.xy -= ((b.gb - 0.5) * 0.30 + ((c.gb - 0.5) * 0.45 + (f.gb - 0.5) * 0.35) * ns) * lying;
    tn.z = sqrt(max(1.0 - dot(tn.xy, tn.xy), 0.05));
    n = perturbNormal(n, vRel, vUV, normalize(tn));
  }
  if (kind == 17) {
    // the stations' paving (world/platforms.cpp): slabs swept by hand. The snow stays in the joints, lies in thin trodden
    // films that fade out over the stone, and closes towards the heap along the back. vColor.x: how much of it lies here
    vec2 Wp = vRel.xz + uCamPos.xz;
    float px = max(length(dFdx(Wp)), length(dFdy(Wp))), seen = 1.0 - smoothstep(0.012, 0.05, px);
    vec4 a = texture(uNoise, Wp * 0.053 + 0.31), b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Wp * 0.23 + 0.4), c = texture(uNoise, Wp * 0.91 + 0.2), f = texture(uNoise, Wp.yx * 3.7 + 0.3);
    vec3 st = texture(uBase, vUV).rgb;
    float joint = (1.0 - smoothstep(0.05, 0.13, dot(st, vec3(0.3333)))) * seen;
    float lie = vColor.x * 1.45 - 0.24 + ((b.r - 0.5) * 0.55 + (c.g - 0.5) * 0.45 + (f.r - 0.5) * 0.35 * seen) * (1.0 - 0.7 * smoothstep(0.75, 1.0, vColor.x)) + 0.30 * uMisc.y;
    float has = smoothstep(0.02, 0.12, vColor.x);
    lying = smoothstep(0.26, 0.86, lie + 0.34 * joint) * has;
    float damp = smoothstep(0.02, 0.42, lie + 0.12 * (a.a - 0.5)) * has * (1.0 - lying);
    st *= mix(vec3(1.0), vec3(0.60, 0.61, 0.64), 0.8 * damp) * mix(0.92, 1.07, smoothstep(0.36, 0.64, a.r * 0.6 + b.b * 0.4));
    vec3 snowC = mix(vec3(0.74, 0.735, 0.725), vec3(0.88, 0.875, 0.865), smoothstep(0.35, 1.0, vColor.x)) * (0.94 + 0.12 * c.a);
    base = vec4(mix(st, snowC, lying), 1.0);
    metallic = 0.0;
    rough = mix(mix(0.86, 0.42, damp), 0.80, lying);
    float ns = 1.0 - smoothstep(14.0, 50.0, dist);
    vec3 sn = normalize(gn + vec3((c.g - 0.5) * 0.28 + (f.g - 0.5) * 0.26 * seen, 0.0, (c.b - 0.5) * 0.28 + (f.b - 0.5) * 0.26 * seen) * ns);
    n = normalize(mix(n, sn, 0.94 * lying));
  }
  if (kind == 19) {
    // the railways' tunnels (world/rail_sweep.cpp, the pack's own): concrete cast in lengths of 8 m against formwork.
    // vUV: metres round the tube and along it; vColor: how far from the floor and the crown (dark: near them)
    vec2 Q = vUV;
    float px = max(length(dFdx(Q)), length(dFdy(Q))), seen = 1.0 - smoothstep(0.006, 0.030, px), mid = 1.0 - smoothstep(0.03, 0.16, px);
    vec4 a = texture(uNoise, Q * 0.037 + 0.2), b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Q * 0.17 + 0.4), c = texture(uNoise, Q * 0.83), f = texture(uNoise, Q.yx * 3.3 + 0.3);
    float ring = floor(Q.y / 8.0 + 0.5), h1 = fract(sin(ring * 12.9898) * 43758.5453), h2 = fract(sin(ring * 78.233) * 12543.137);
    float dj = (fract(Q.y / 8.0 + 0.5) - 0.5) * 8.0, ds = (fract(Q.y / 2.0 + 0.5) - 0.5) * 2.0, dr = (fract(Q.x / 1.25 + 0.5) - 0.5) * 1.25;
    float low = 1.0 - smoothstep(0.24, 0.80, vColor.r), w = max(px, 0.003);
    float tone = 0.90 + 0.62 * (a.r - 0.5) + 0.42 * (b.r - 0.5) + 0.26 * (c.r - 0.5) * mid + 0.20 * (f.r - 0.5) * seen;
    // (each length a little other in shade, each board of the formwork too)
    tone *= 0.90 + 0.17 * h1 + 0.05 * (fract(sin(dot(floor(vec2(Q.x / 1.25 + 0.5, Q.y / 2.0 + 0.5)), vec2(41.3, 17.7))) * 4375.85) - 0.5) * mid;
    vec3 col = vec3(0.335, 0.328, 0.312) * tone;
    float nearJ = 1.0 - smoothstep(0.0, 1.5, abs(dj)), joint = (1.0 - smoothstep(0.011, 0.011 + 1.6 * w, abs(dj))) * min(1.0, 0.030 / w);
    float seam = max((1.0 - smoothstep(0.003, 0.003 + 1.6 * w, abs(ds))) * min(1.0, 0.010 / w), (1.0 - smoothstep(0.003, 0.003 + 1.6 * w, abs(dr))) * min(1.0, 0.010 / w));
    float tie = (1.0 - smoothstep(0.013, 0.017 + px, length(abs(vec2(dr, ds)) - vec2(0.33, 0.62)))) * seen;
    // water: it finds the joints and runs down from them, dark where it is wet, white with lime where it has dried
    float s1 = texture(uNoise, vec2(Q.y * 0.55, Q.x * 0.030) + 0.6).r, s2 = texture(uNoise, vec2(Q.y * 2.3, Q.x * 0.075) + 0.1).g;
    float run = smoothstep(0.56, 0.72, s1 * 0.62 + s2 * 0.38 + 0.10 * nearJ * step(0.45, h2));
    float lime = smoothstep(0.55, 0.70, texture(uNoise, vec2(Q.y * 1.3, Q.x * 0.055) + 0.23).b + 0.08 * nearJ) * nearJ * step(0.55, h1);
    float damp = clamp(run * 0.75 + low * smoothstep(0.42, 0.62, b.g) * 0.8, 0.0, 1.0);
    col *= mix(vec3(1.0), vec3(0.50, 0.485, 0.46), run * 0.8);
    col = mix(col, vec3(0.56, 0.55, 0.52) * (0.8 + 0.4 * c.g), lime * 0.6 * (1.0 - 0.6 * run));
    col *= 1.0 - 0.24 * smoothstep(0.35, 1.0, -gn.y) * (0.6 + 0.8 * a.g);                            // (soot under the crown)
    col *= mix(vec3(1.0), vec3(0.50, 0.465, 0.42), low * (0.65 + 0.35 * smoothstep(0.4, 0.6, b.b)));   // (brake dust and dirt along the feet)
    col *= 1.0 - 0.72 * joint; col *= 1.0 - 0.30 * seam; col *= 1.0 - 0.55 * tie;
    base = vec4(col, 1.0);
    metallic = 0.0;
    rough = mix(0.90, 0.38, damp);
    vec3 tn = vec3((b.gb - 0.5) * 0.12 + (c.gb - 0.5) * 0.30 * mid * (1.0 - 0.6 * damp) + (f.gb - 0.5) * 0.34 * seen * (1.0 - 0.6 * damp), 0.0);
    tn.y += clamp(dj / 0.03, -1.0, 1.0) * (1.0 - smoothstep(0.02, 0.05, abs(dj))) * 0.5 * seen;
    tn.z = sqrt(max(1.0 - dot(tn.xy, tn.xy), 0.05));
    n = perturbNormal(n, vRel, vUV, normalize(tn));
  }
  if (kind == 13) {
    // the village's streets (world/village_paving.h): granite setts under what the day has left of the snow. It fills the
    // joints first, lies in trodden patches and is gone soonest along the middle, where everybody walks: there the stone is
    // wet. From the sides the ground's own snow grows in over it, through a rim of slush (nothing of the street is drawn
    // there: what you see is the ground). Where a street meets a road, a row of long setts lies flush along the asphalt and
    // the asphalt goes on as the road has it, over the road's own snowy edge and line.
    // vUV: x metres inside the paving's edge, y half the way's width; vColor: x how much of it is kept clear, y metres to
    // the road's edge (< 0 on it), z metres along that edge (1000: a road's free end, no row there).
    // A forecourt (vUV.y 100: only the snow on it; 120: its asphalt too); vColor: x metres to the road's edge, y across, z towards the road. A car
    // park (vUV.y 200 + where its bays begin, out from the middle): all of it, its lines too, a bay every 2.6 m of z
    vec2 Wp = vRel.xz + uCamPos.xz;
    float px = max(length(dFdx(Wp)), length(dFdy(Wp))), inside = vUV.x, broad = clamp(vUV.y, 0.6, 3.2);
    bool yard = vUV.y > 50.0, fore = yard && vUV.y > 110.0 && vUV.y < 150.0, open = !yard && vColor.z > 500.0;
    float rd = yard ? vColor.x : vColor.y;
    vec4 a = texture(uNoise, Wp * 0.029 + 0.21), b = texture(uNoise, mat2(0.8, -0.6, 0.6, 0.8) * Wp * 0.113 + 0.4);
    vec4 c = texture(uNoise, Wp * 0.67), f = texture(uNoise, mat2(0.6, -0.8, 0.8, 0.6) * Wp * 2.3 + 0.1), e = texture(uNoise, Wp.yx * 6.3 + 0.57);
    float wob = (b.r - 0.5) * 1.5 + (c.r - 0.5) * 0.6, core = yard ? 0.0 : smoothstep(0.32, 0.58, inside / broad);
    // the asphalt, its snow and slush where the road beside has them (kind 8), swept thinner where people come out on it
    vec3 tar = vec3(0.0);
    float tarred = 0.0, wetTar = 0.0, tarSnow = 0.0;
    if (yard || rd < 0.5) {
      vec2 tl;
      tarSnow = roadLook(Wp, yard ? inside + 0.3 : 3.0, -rd, 9.0, 0.0, 0.0, open ? 0.0 : 1.0, 1.0 - 0.6 * core * smoothstep(-2.4, -0.3, rd), dist, tar, wetTar, tl);
      tarred = fore ? 1.0 : yard ? 1.0 - smoothstep(0.1, 1.5, rd + wob) : open ? 1.0 - smoothstep(-1.7, -0.3, rd + wob * 0.6) : 1.0 - smoothstep(-0.175 - px, -0.165, rd);
    }
    float onto = smoothstep(-2.6, -1.4, rd + wob * 0.5);
    // (trodden snow: a little dirty, grey where it is only a film; the ground's tone comes through it)
    vec3 packedS = mix(mix(vec3(0.785, 0.775, 0.76), vec3(0.87, 0.86, 0.85), smoothstep(70.0, 210.0, length(Wp))), vec3(0.655, 0.645, 0.63), 0.55 * smoothstep(0.38, 0.66, b.r * 0.55 + a.a * 0.45)) * (0.93 + 0.14 * c.a);
    float near1 = 1.0 - smoothstep(18.0, 60.0, dist), near2 = 1.0 - smoothstep(6.0, 20.0, dist);
    vec2 tiltS = vec2(0.0);
    metallic = 0.0;
    if (vUV.y > 150.0) {
      // (the drive between the bays kept open, and the bays that had a car in them while it snowed)
      float bay = abs(vColor.y) - (vUV.y - 200.0), k = vColor.z / 2.6, bx = abs(fract(k) - 0.5) * 2.6;
      float n1 = rdF(vColor.yz * vec2(0.42, 0.11) + 3.0), n2 = rdF(vColor.yz * vec2(1.1, 0.5) + 9.0);
      float drive = max(1.0 - smoothstep(-0.6, 0.7, bay + (n2 - 0.47) * 2.8), 1.0 - smoothstep(1.2, 2.8, rd + wob * 0.5));
      float stood = step(0.45, tHash(ivec2(int(floor(k)), vColor.y > 0.0 ? 5 : 11))) * (1.0 - smoothstep(0.72, 1.10, bx + (c.r - 0.5) * 0.6)) * (1.0 - smoothstep(4.4, 5.2, bay + (c.a - 0.5) * 0.9));
      float left = smoothstep(0.50, 0.70, n1 * 0.76 + n2 * 0.34 + (c.r - 0.5) * 0.18 + 0.12 * uMisc.y);
      lying = max(left * 0.75, smoothstep(0.15, 0.85, 1.0 - max(drive, stood) + (c.r - 0.5) * 0.5)) * (1.0 - tarred);
      float line = (1.0 - smoothstep(0.05, 0.06 + px, 1.3 - bx)) * step(0.0, bay) * step(bay, 5.7);
      packedS *= mix(vec3(0.70, 0.705, 0.72), vec3(1.0), smoothstep(0.1, 0.85, lying));
      base = vec4(mix(mix(tar, vec3(0.60, 0.605, 0.59), 0.75 * line), packedS, lying), smoothstep(0.0, 0.9, inside + wob * 0.35) * onto);
      rough = 0.74;
    } else if (yard) {
      // (the plough went to and fro towards the road: what it left lies in long streaks that way)
      float n1 = rdF(vColor.yz * vec2(0.42, 0.10) + 3.0), n2 = rdF(vColor.yz * vec2(1.6, 0.55) + 9.0);
      float side = 1.0 - smoothstep(0.0, 1.5, inside + (n2 - 0.47) * 2.4), left = smoothstep(0.50, 0.70, n1 * 0.76 + n2 * 0.34 + (c.r - 0.5) * 0.18 + 0.12 * uMisc.y);
      lying = max(left * 0.80, smoothstep(0.20, 0.80, side + (c.r - 0.5) * 0.7));
      packedS *= mix(vec3(0.70, 0.705, 0.72), vec3(1.0), smoothstep(0.1, 0.85, lying));
      tarred *= smoothstep(0.1, 1.7, inside + wob * 0.6);
      base = vec4(mix(packedS, tar, tarred), (fore ? smoothstep(0.0, 0.9, inside + wob * 0.35) : mix(lying * 0.92, 1.0, tarred)) * onto);
      rough = 0.74;
      lying = mix(lying, tarSnow, tarred);
    } else {
      // the middle half of a way, however narrow, never closes: the snow eats into its sides alone
      float in1 = inside + ((b.r - 0.5) * 1.1 + (c.r - 0.5) * 0.5) * (0.10 + 0.18 * broad);
      float walk = smoothstep(0.20, 0.85, inside / broad + (a.a - 0.5) * 1.1 + (b.a - 0.5) * 0.4);
      float side = (1.0 - smoothstep(0.0, 0.24 + 0.26 * broad, in1)) * (1.0 - core);
      float lie = 0.33 + 0.30 * smoothstep(0.46, 0.68, a.r * 0.55 + b.a * 0.45) - 0.15 * walk + 0.35 * side + 0.45 * (1.0 - vColor.x)
                + 0.34 * uMisc.y * (1.0 - 0.6 * walk) + (c.a - 0.5) * 0.25;
      lie = min(lie, mix(2.0, 0.46 + 0.16 * smoothstep(1.7, 3.0, broad) + 0.34 * uMisc.y, core));
      // the setts, their rows bending slowly and never twice alike; each stone its own shade, and every few metres another load
      // of them, warmer, darker or more worn: no tile comes back
      const mat2 TURN = mat2(0.891, 0.454, -0.454, 0.891);
      vec2 q = TURN * Wp;
      q += vec2(sin(q.y * 0.43 + 1.3) + 0.6 * sin(q.y * 0.19 + q.x * 0.11), sin(q.x * 0.37 + 0.7) + 0.7 * sin(q.x * 0.16 - q.y * 0.13 + 2.0)) * vec2(0.12, 0.30);
      vec2 st = q / 1.3;
      vec4 sett = texture(uBase, st, uMisc3.x), surf = texture(uMR, st, uMisc3.x);
      float seen = 1.0 - smoothstep(0.012, 0.05, px), own = (1.0 - smoothstep(0.008, 0.02, px)) * step(0.003, surf.a);
      float shade = fract(surf.a * 255.0 * 0.61803 + tHash(ivec2(floor(st))) * 7.0);
      vec3 stone = sett.rgb * mix(1.0, 0.70 + 0.60 * shade, own);
      stone *= mix(vec3(0.88, 0.95, 1.06), vec3(1.07, 0.99, 0.91), smoothstep(0.40, 0.60, a.g * 0.45 + b.b * 0.55)) * mix(0.80, 1.16, smoothstep(0.36, 0.64, b.g * 0.6 + a.b * 0.4));
      // (from where the single setts no longer show, the patches keep ragged borders instead of running out like mist)
      float ragged = 0.5 + ((c.r - 0.5) * 1.7 + (f.r - 0.5) * 1.3) * (1.0 - smoothstep(0.15, 0.6, px));
      float high = mix(ragged, sett.a, seen), soft = 0.13 + 0.2 * smoothstep(0.15, 0.6, px);
      float row = open || rd > 0.5 ? 0.0 : 1.0 - smoothstep(0.155, 0.165 + px, abs(rd));
      if (row > 0.0) {
        float r2 = step(0.0, rd), u = vColor.z / 0.24 + r2 * 0.5;
        vec2 w = (0.5 - abs(vec2(fract(u), fract(rd / 0.16)) - 0.5)) * vec2(0.24, 0.16);
        float whole = mix(0.8, smoothstep(0.002, 0.016, min(w.x, w.y)), 1.0 - smoothstep(0.01, 0.04, px)), id = tHash(ivec2(int(floor(u)), int(r2) * 7 + 3));
        stone = mix(stone, vec3(0.30, 0.292, 0.28) * (0.76 + 0.48 * id) * (0.86 + 0.28 * e.r) * mix(0.35, 1.0, whole), row);
        high = mix(high, 0.12 + 0.62 * whole + 0.16 * (e.g - 0.5), row);
      }
      // the snow from the sides: first in the joints, then over part of a stone, then over all of it; wet slush before it
      float bury = mix(ragged, sett.a * 0.42 + 0.29 + (f.r - 0.5) * 0.85 + (e.r - 0.5) * 0.5, seen), softB = mix(0.18, 0.16, seen) + 0.2 * smoothstep(0.15, 0.6, px);
      float ground = max(smoothstep(bury - softB, bury + softB, side * 1.45 - 0.20), 1.0 - smoothstep(-0.10, 0.10, inside + (c.r - 0.5) * 0.3));
      // (at both ends of a mouth the row of setts and the asphalt run out softly into the road's own edge)
      ground = mix(ground, 1.0 - smoothstep(0.1, 1.7, inside + wob * 0.6), 1.0 - smoothstep(0.0, 0.35, rd));
      float slush = smoothstep(0.05, 0.40, side) * (1.0 - ground);
      lying = smoothstep(high - soft, high + soft, lie + slush * (e.a - 0.35) * 0.5);
      float damp = clamp(0.30 + 0.60 * walk * smoothstep(0.32, 0.64, a.g * 0.4 + b.r * 0.6) + 0.45 * slush, 0.0, 1.0);
      stone = mix(stone, vec3(0.33, 0.325, 0.32), 0.16 * (1.0 - damp)) * mix(1.06, 0.58, damp);
      packedS *= mix(vec3(0.72, 0.725, 0.74), vec3(1.0), smoothstep(0.1, 0.85, lying));
      packedS = mix(packedS, vec3(0.50, 0.475, 0.445) * (0.80 + 0.40 * e.a), 0.60 * slush * (1.0 - smoothstep(0.55, 0.95, side)));
      base.rgb = mix(mix(stone, packedS, lying), tar, tarred);
      base.a = mix(mix(1.0, 0.82, lying), 1.0, tarred) * (1.0 - ground) * onto;
      rough = mix(mix(mix(surf.b * 0.95, 0.46, damp), 0.74, lying), 0.72 * (1.0 - 0.4 * wetTar), tarred);
      tiltS = ((surf.rg * 2.0 - 1.0) * TURN) * 0.85 * (1.0 - lying) * seen * (1.0 - row) * (1.0 - tarred);
      lying = mix(lying, tarSnow, tarred);
    }
    tiltS -= ((b.gb - 0.5) * 0.30 + ((c.gb - 0.5) * 0.55 + (f.gb - 0.5) * 0.40 * near2) * near1) * lying;
    n = normalize(gn + vec3(tiltS.x, 0.0, tiltS.y));
  }
#endif
  if (kind == 1) {
    // pine: dark green needles, snow on needles facing the sky
    vec3 pineTex = base.rgb;
    base.rgb = pineNeedle(pineTex) * mix(1.4, 1.0, smoothstep(18.0, 80.0, dist));   // (close by a crown in the shade was black: snow all round it throws light back in, you see its green)
    // (the fine frosting only from afar, or while it snows: close by it lay over the needles as a flat grey film)
    snowA = clamp(pineSnowMask(pineTex, n, vObj, max(smoothstep(35.0, 120.0, dist), uMisc.y)) * (1.0 + uMisc.y) * (1.0 - 0.25 * smoothstep(60.0, 450.0, dist)), 0.0, 1.0);
#ifdef SL_HURT
    {   // (its snow shaken off: bare needles, a rest of it here and there)
      mat4 H = uHurt[vHi];
      float nh = slTuft(vHq.xz * 2.3 + vHq.y * 1.7 + H[3].y) * 0.6 + slTuft(vHq.xz * 7.1 - vHq.y * 5.3) * 0.4;
      float left = mix(1.0, smoothstep(0.62, 0.74, nh), 1.0 - smoothstep(H[3].w - 0.8, H[3].w + 0.6, vHq.y + (nh - 0.5) * 1.6));
      // (only where you went through: brushing its tips does not empty the whole crown)
      float open = 0.0;
      for (int k = 0; k < 2; k++) {
        vec4 s = H[k];
        if (s.w == 0.0) continue;
        if (abs(s.z) <= 100.0) { open = 1.0; continue; }
        vec2 d = vec2(sin(s.x), cos(s.x));
        float ahead = (vHq.x * d.y - vHq.z * d.x) * sign(s.z) - (abs(s.z) - 200.0);
        open = max(open, smoothstep(s.y - 1.7, s.y - 0.6, dot(vHq.xz, d) + (nh - 0.5) * 1.4) * (1.0 - smoothstep(0.2, 1.0, ahead)));
      }
      left = max(left, 1.0 - open);
      // (needles wherever the photograph shows snow or its bluish rim: the rim stayed as a thin white line)
      base.rgb = mix(pineBare(vUV, nh), base.rgb, max(left, 1.0 - smoothstep(0.02, 0.22, pineTexSnow(pineTex))));
      snowA *= left;
    }
#else
    if (vTint.a < 0.0) {   // (a bough broken off, game/treefx: it lost its snow as it snapped)
      float nh = slTuft(vUV * 31.0 + vTint.rg * 9.0) * 0.6 + slTuft(vUV * 83.0) * 0.4, left = smoothstep(0.70, 0.80, nh);
      base.rgb = mix(pineBare(vUV, nh), base.rgb, max(left, 1.0 - smoothstep(0.02, 0.22, pineTexSnow(pineTex))));
      if (pineTex.r <= pineTex.g * 1.08) base.r = min(base.r, base.g * 0.78);
      snowA *= left;
    }
#endif
    // (Dec 30 2026, the user: "horrible from like 5m": the snow was one flat white wherever the picture had any. Now as
    // bright as in the picture: thin and grey where it ends in the needles; from afar as before)
    vec3 pSnow = PINE_SNOW * mix(clamp(dot(pineTex, vec3(0.3333)) * 1.17, 0.16, 1.08), 1.0, smoothstep(45.0, 130.0, dist));
#ifndef SL_LOW
    float pNr = snowA * (1.0 - smoothstep(14.0, 45.0, dist));
    if (pNr > 0.01) {
      // the snow pads close by: a crumbly surface that catches the light. (Their rims are the photographed branch's own;
      // the twigs painted through them here drew a thin dark line round every pad)
      vec4 c1 = textureLod(uNoise, vUV * 7.0, 0.0), c2 = textureLod(uNoise, vUV * 19.0 + 0.37, 0.0);
      vec2 cr = (c1.rg - 0.5) + (c2.rg - 0.5) * 0.8;
      float g1 = smoothstep(0.28, 0.72, c1.r), g2 = smoothstep(0.28, 0.72, c2.r);
      pSnow *= mix(1.0, 0.84 + 0.16 * g2 + 0.08 * g1, pNr);
      n = normalize(n + vec3(cr.x, 0.0, cr.y) * 1.2 * pNr);
    }
#endif
    base.rgb = mix(base.rgb, pSnow, snowA);
    rough = mix(max(rough, 0.82), 0.7, snowA);
    metallic = 0.0;
  }
  if (kind == 4) {
    // rocks: a settled cap on the faces open to the sky (its edge broken by the relief and noise), a dusting on the
    // ledges, a drift banked against the foot, damp darker rock just above it; more while it snows (uMisc.y)
    vec3 wp = vRel + uCamPos.xyz;
    float sn = rkN(wp * 0.9 + 9.0) * 0.6 + rkN(wp * 3.1) * 0.4;
    float cap = smoothstep(0.68 - uMisc.y * 0.2, 0.86 - uMisc.y * 0.2, gn.y + (sn - 0.5) * 0.35 + (n.y - gn.y) * 0.6);
    float dust = smoothstep(0.86 - uMisc.y * 0.3, 0.95 - uMisc.y * 0.3, n.y + (sn - 0.5) * 0.2) * 0.85;
    float driftH = 0.05 + 0.25 * rkN(vec3(wp.x, 0.0, wp.z) * 0.9 + 3.0) * rkN(vec3(wp.x, 0.0, wp.z) * 0.35 + 8.0) * 2.0;
    float drift = 1.0 - smoothstep(driftH - 0.03, driftH + 0.03, vRkHG + (sn - 0.5) * 0.12);
    snowA = clamp(max(max(cap, dust), drift), 0.0, 1.0);
    base.rgb *= mix(0.7, 1.0, smoothstep(0.0, 0.4, vRkHG));
    base.rgb = mix(base.rgb, ROCK_SNOW, snowA);
    rough = mix(rough, 0.75, snowA);
    metallic = 0.0;
    n = normalize(mix(mix(n, gn, snowA * 0.8), vec3(0.0, 1.0, 0.0), drift * 0.5));
  }
#ifndef SL_LOW
  if (kind == 2 && uFlags4.w > 0.0 && uFlags.x > 0.5 && dist < 14.0) {
    // a room's planks: relief from the colour map's own shading (the dark gaps between the boards sink in, the grain
    // and knots stand out a little), its slope per texel; gone where the map is minified (its mips are smooth) and
    // faded out by 14 m
    vec2 ts = 1.0 / vec2(textureSize(uBase, 0));
    const vec3 LW = vec3(0.299, 0.587, 0.114);
    float h0 = sqrt(dot(texture(uBase, vUV).rgb, LW));
    float hx = sqrt(dot(texture(uBase, vUV + vec2(ts.x, 0.0)).rgb, LW)), hy = sqrt(dot(texture(uBase, vUV + vec2(0.0, ts.y)).rgb, LW));
    float bk = uFlags4.w * (1.0 - smoothstep(6.0, 14.0, dist));
    vec3 bn = normalize(vec3((h0 - hx) * bk, (h0 - hy) * bk, 1.0));
    n = perturbNormal(n, vRel, vUV, bn);
    rough = clamp(rough + (0.5 - h0) * 0.15, 0.0, 1.0);   // (the worn tops of the boards a little glossier than the gaps)
  }
  if (kind == 2 && uFlags4.y > 0.0) {
    // meshylook.js detail layer: triplanar grain at half a metre per repeat in the model's own space
    float dF = uFlags4.y * (1.0 - smoothstep(uFlags4.z * 0.3, uFlags4.z, dist));
    if (dF > 0.001) {
      vec3 P = vObj * (vScale / 0.5);
      vec3 dW = abs(normalize(vObjN)); dW *= dW; dW *= dW; dW /= dot(dW, vec3(1.0));
      vec4 dA = texture(uDetail, P.yz), dB = texture(uDetail, P.zx), dC = texture(uDetail, P.xy);
      vec2 gA = dA.rg * 2.0 - 1.0, gB = dB.rg * 2.0 - 1.0, gC = dC.rg * 2.0 - 1.0;
      vec3 dO = dW.x * vec3(0.0, gA.x, gA.y) + dW.y * vec3(gB.y, 0.0, gB.x) + dW.z * vec3(gC.x, gC.y, 0.0);
      vec3 dV = normalize(vOX) * dO.x + normalize(vOY) * dO.y + normalize(vOZ) * dO.z;
      dV -= n * dot(dV, n);
      n = normalize(n + dV * dF);
      rough += (dW.x * dA.b + dW.y * dB.b + dW.z * dC.b - 0.5) * dF * 0.25;
    }
    metallic = smoothstep(0.2, 0.8, metallic);
    rough *= 0.92;
  }
#endif
#if defined(SKINNED) && !defined(SL_LOW)
  if (max(vSnowOn.x, max(vSnowOn.y, vSnowOn.z)) > 0.012 && dist < 70.0) {
    // snow on the clothes: in the garment's own space, so it stays where it stuck. Fine dust in torn patches and single
    // grains; what the sky dropped on the shoulders; clods and caked snow on the side you fell on
    vec3 q = vSnowP, bn = normalize(vObjN);
    float fw = dist * 0.0011, fine = 1.0 - smoothstep(0.004, 0.014, fw);   // (metres a pixel covers: no grain finer than that)
    float n1 = rkN(q * 9.0), n2 = rkN(q * 31.0 + 3.0), n3 = mix(0.5, rkN(q * 97.0 + 7.0), 1.0 - smoothstep(0.010, 0.030, fw)), n4 = mix(0.5, rkN(q * 310.0), fine);
    float patchN = n1 * 0.42 + n2 * 0.30 + n3 * 0.17 + n4 * 0.11, d = vSnowOn.x;
    // the dust: settled where the cloth faces up and in its hollows, thinning out into single grains
    float dt = mix(0.80, 0.45, d) - 0.09 * bn.y;
    float dustA = smoothstep(dt - 0.05, dt + 0.17, patchN) * mix(0.45, 1.0, smoothstep(0.34, 0.66, n3 * 0.45 + n4 * 0.55)) * 0.94;
    float grain = 0.0;
    if (fine > 0.0 && d > 0.02) {
      vec3 pg = q * 170.0, ig = floor(pg);
      float hg = rkHash(ig), rg = 0.07 + 0.20 * rkHash(ig + 12.3) * rkHash(ig + 15.9);
      if (hg < 0.42 * d * smoothstep(dt - 0.24, dt + 0.02, patchN + 0.10 * (n2 - 0.5))) grain = (1.0 - smoothstep(rg, rg + 0.16 + fw * 170.0, length(pg - ig - 0.30 - 0.4 * vec3(rkHash(ig + 3.1), rkHash(ig + 6.3), rkHash(ig + 9.7))))) * fine * 0.85;
    }
    // the side you lay on: snow pressed into the cloth in torn patches, crumbs and clods sticking to it
    // (vSnowOn.w: the side, and in whole turns which crash it was x 4 + how far round it rolled: player/snow_coat.h. Every
    // crash has its clumps in other places, some as big as a hand, and bare cloth between them)
    float crash = floor(vSnowOn.w / 6.2831853 + 0.5), rolled = mod(crash, 4.0);
    vec3 off = (crash - rolled) * vec3(0.3425, 0.5275, 0.1825);
    vec2 sd = vec2(sin(vSnowOn.w), cos(vSnowOn.w));
    float nl = length(bn.xz), onSide = smoothstep(0.42, 0.88, mix(0.50, dot(bn.xz, sd) / max(nl, 0.02) * 0.5 + 0.5, nl));
    float C = vSnowOn.y * mix(onSide, 1.0, 0.06 + 0.26 * rolled), lump = 0.0;
    float cakeN = patchN;
    if (C > 0.02) {
      vec3 qo = q + off;
      cakeN = rkN(qo * 9.0) * 0.42 + rkN(qo * 31.0 + 3.0) * 0.30 + n3 * 0.17 + n4 * 0.11;
      C *= 0.30 + 0.95 * smoothstep(0.36, 0.62, rkN(qo * 4.6 + 1.7) * 0.7 + rkN(qo * 11.0) * 0.3);
    }
    if (C > 0.04)
      for (int o = 0; o < 2; o++) {   // (crumbs of 1 .. 4 cm, thrown about)
        vec3 pc = (q + off) * (o == 0 ? 24.0 : 58.0) + float(o) * 5.0 + (vec3(n2, n3, n4) - 0.5) * 0.9, ic = floor(pc - 0.5);
        for (int k = 0; k < 8; k++) {
          vec3 c = ic + vec3(k & 1, (k >> 1) & 1, k >> 2);
          float h = rkHash(c + 0.31), h2 = rkHash(c + 11.7);
          if (h > C * (o == 0 ? 0.20 : 0.34)) continue;
          vec3 at = c + 0.25 + 0.5 * vec3(h2, rkHash(c + 4.4), rkHash(c + 8.1));
          lump = max(lump, (1.0 - length(pc - at) / (0.22 + 0.42 * h2 * h2)) * (o == 0 ? 1.0 : 0.45));
        }
      }
    float ct = mix(0.92, 0.47, C), caked = smoothstep(ct - 0.02, ct + 0.09, cakeN + 0.02) * step(0.02, C);
    float T = vSnowOn.z, topA = T <= 0.01 ? 0.0 : smoothstep(0.30, 0.72, bn.y + (patchN - 0.5) * 1.5) * smoothstep(-0.03, 0.10, patchN - mix(0.80, 0.40, T));
    float lumpA = smoothstep(0.02, 0.20, lump), sA = clamp(max(max(dustA, grain), max(max(caked * (0.80 + 0.20 * n4), lumpA), topA)), 0.0, 1.0);
    // (its own relief: it lies on the cloth, a few millimetres to a clod's height)
    float hh = sqrt(max(lump, 0.0)) * 0.010 + caked * (0.0030 + 0.0060 * n3 + 0.004 * n2) + topA * (0.0040 + 0.0050 * n3) + dustA * 0.0008 * (0.5 + n3);
    vec3 dpx = dFdx(vRel), dpy = dFdy(vRel), r1 = cross(dpy, gn), r2 = cross(gn, dpx);
    float det = dot(dpx, r1);
    vec3 sn = normalize(abs(det) * normalize(mix(n, gn, 0.6)) - sign(det) * (dFdx(hh) * r1 + dFdy(hh) * r2) + gn * 1e-9);
    base.rgb *= 1.0 - 0.25 * smoothstep(0.0, 0.4, sA) * (1.0 - sA);   // (the cloth damp round it)
    base.rgb = mix(base.rgb, vec3(0.80, 0.835, 0.885) * (0.84 + 0.22 * n3), sA);
    n = normalize(mix(n, sn, max(sA, 0.0)));
    rough = mix(rough, 0.78, sA); metallic *= 1.0 - sA;
    vec3 gc = floor(q * 420.0);
    float gl = rkHash(gc + 2.2);
    if (gl > 0.94 && sA > 0.5 && fine > 0.3) { n = normalize(n + (vec3(rkHash(gc + 1.0), rkHash(gc + 5.0), rkHash(gc + 9.0)) - 0.5) * 1.3); rough = 0.26; }   // (a crystal's face catching the light)
  }
#endif
  float sh = shadowAt(vRel, gn);
  vec3 em = uEmissive;
  if (uFlags2.y > 0.5) em *= texture(uEmissiveMap, vUV).rgb;
  // village.js addNightGlow: lit windows / lanterns (warm bright texels) glow at night
  if (uFlags2.z > 0.0) {
    float warm = smoothstep(0.35, 0.8, texel.r - texel.b * 0.8) * smoothstep(0.25, 0.6, texel.r);
    em += vec3(1.0, 0.62, 0.28) * warm * uMisc.x * uFlags2.z;
  }
  if (kind == 12) {
    // the modelled houses' windows at night (tools/props/lit_panes.py: u the window's own number, v 0 sill .. 1 head):
    // about six in ten lit, each room a little warmer or dimmer than the next, brightest up by the lamp
    float r = fract(vUV.x * 61.7), lit = step(vUV.x, 0.64) * smoothstep(0.02 + 0.5 * vUV.x, 0.35 + 0.8 * vUV.x, uMisc.x);
    em += mix(vec3(1.0, 0.55, 0.21), vec3(1.0, 0.72, 0.43), r) * mix(0.34, 0.95, smoothstep(0.0, 1.0, vUV.y)) * (0.6 + 0.5 * fract(vUV.x * 23.1)) * lit;
    base.a = mix(base.a, 0.80, lit);
  }
  if (uFlags3.x > 2.5 && vTint.a > 0.0 && vTint.a < 0.75) rough = min(rough, 0.3);   // (carconfig.js: gloss black rims)
  rough = clamp(rough, 0.04, 1.0);
#ifndef SL_PINE
  if (kind == 14) {
    // (uCabE.w: 1 the steering wheel, 2 the driver's body, 3 the driver's gloves)
    bool wheel = uCabE.w > 0.5, own = uCabE.w > 1.5;
    // the car's axes in the world (the steering wheel turns: its forward one comes with the instance; the gloves' and a wheel drawn on its own: fanBase)
    bool ax = wheel && !(uCabE.w > 1.5 && uCabE.w < 2.5);
    vec3 aZ = ax ? normalize(own || dot(vTint.xyz, vTint.xyz) < 0.25 ? uFanBase.xyz : vTint.xyz) : normalize(vOZ), aX = ax ? normalize(cross(vec3(0.0, 1.0, 0.0), aZ)) : normalize(vOX), aY = cross(aZ, aX);
    vec3 P = ax ? uCabD.xyz + (own ? vec3(0.0, 0.25, 0.3) : vec3(0.0)) : wheel ? vObj + uCabD.xyz : vObj;
    float selfAo = uCabE.w > 1.5 && uCabE.w < 2.5 ? mix(0.62, 1.0, clamp(length(vNormal), 0.0, 1.0)) : mix(0.42, 1.0, smoothstep(0.0, 0.30, ownA));   // (the body's folds: tools/gear/driver_body.py)
    // what lies outside the cabin (the bonnet through the windscreen, the mirrors' housings) is lit by the open sky
    float zf = uCabB.x + (uCabB.x - uCabB.y) / (uCabA.z - uCabA.y) * (uCabA.y - P.y);
    float zfc = P.y > uCabA.y ? zf : uCabB.x;
    bool within = wheel || (abs(P.x) < uCabA.x + 0.10 && P.z < zfc + mix(0.03, 0.35, smoothstep(uCabA.y + 0.08, uCabA.y + 0.25, P.y)) && P.z > uCabB.w - 0.1 && P.y < uCabA.z + 0.12);
    int cls = int(uCabE.x + 0.5);
    if (cls == 8) cls = metallic > 0.6 && rough < 0.45 && (wheel || P.y < uCabA.z - 0.30) ? 4 : 0;   // (no chrome under the roof)
    if (cls == 9 && within) { cls = 0; base.rgb = mix(vec3(0.028, 0.0285, 0.030), uCabC.rgb, smoothstep(uCabA.y, uCabA.y + 0.12, P.y)); rough = 0.7; }
    if (within && cls < 6) {
      float metal = cls == 4 ? 1.0 : 0.0;
      vec3 alb = base.rgb;
      vec3 no = wheel ? n : vec3(dot(n, aX), dot(n, aY), dot(n, aZ));   // (in the car's frame)
      vec3 gno = vec3(dot(gn, aX), dot(gn, aY), dot(gn, aZ));
      // the headlining and the pillars' upper trim: one soft knitted cloth
      float head = wheel || cls == 4 ? 0.0 : smoothstep(uCabA.z - 0.24, uCabA.z - 0.17, P.y) * smoothstep(0.25, 0.6, -gno.y);
      if (uCabD.w > 0.5) head *= 1.0 - smoothstep(uCabB.y + 0.02, uCabB.y + 0.05, P.z) * (1.0 - smoothstep(0.34, 0.42, abs(P.x)));   // (the glass-roofed car: its headlining ends at the windscreen, the camera housing and the mirror's foot there keep their own black)
      if (cls != 4 && !own) { float lb = dot(alb, vec3(0.2126, 0.7152, 0.0722)); alb += vec3(0.052, 0.053, 0.0545) * (1.0 - smoothstep(0.0, 0.13, lb)); }   // (nothing in a car is blacker than soft black leather in daylight: dark grey, its shapes readable)
      alb = mix(alb, uCabC.rgb, head);
      rough = cls == 4 ? clamp(rough, 0.16, 0.5) : cls == 5 ? clamp(rough, 0.10, 0.35) : clamp(rough, cls == 1 ? 0.42 : 0.5, 1.0);
      rough = mix(rough, 0.95, head);
      if (uCabE.w > 2.5) rough = max(rough, 0.55);
#ifndef SL_LOW
      if (uCabE.z > 0.0) {
        vec3 Q = (wheel ? vObj : P) * uCabE.y;
        vec3 dW = abs(normalize(vObjN)); dW *= dW; dW *= dW; dW /= dot(dW, vec3(1.0));
        vec4 gA = texture(uEmissiveMap, Q.yz) * 2.0 - 1.0, gB = texture(uEmissiveMap, Q.zx) * 2.0 - 1.0, gC = texture(uEmissiveMap, Q.xy) * 2.0 - 1.0;
        vec2 a = mix(gA.rg, gA.ba, head), b = mix(gB.rg, gB.ba, head), c = mix(gC.rg, gC.ba, head);
        vec3 dO = dW.x * vec3(0.0, a.x, a.y) + dW.y * vec3(b.y, 0.0, b.x) + dW.z * vec3(c.x, c.y, 0.0);
        vec3 dV = normalize(vOX) * dO.x + normalize(vOY) * dO.y + normalize(vOZ) * dO.z;
        dV -= n * dot(dV, n);
        vec3 fw = fwidth(Q);   // (no finer than the picture can show: else its rows beat with the pixels')
        float gs = mix(uCabE.z, 0.5, head) * (cls == 4 ? 0.0 : 1.0) * (1.0 - smoothstep(1.2, 3.0, dist)) * (1.0 - smoothstep(0.10, 0.30, max(fw.x, max(fw.y, fw.z)) * 60.0));
        n = normalize(n + dV * gs);
        alb *= 1.0 - 0.35 * gs * saturate(length(dO) * 1.2 - 0.15);   // (the grain's valleys a little darker)
      }
#endif
      // the light of the windows: ahead, left, right, behind, each by how near it is and which way the surface looks
      vec3 Ef = envIrradiance(normalize(aZ + aY * 0.25)), El = envIrradiance(normalize(aX + aY * 0.2)), Er = envIrradiance(normalize(aY * 0.2 - aX)), Eb = envIrradiance(normalize(aY * 0.2 - aZ));
      // (from the floor the windows stand above, from the headlining below: the snow outside lights it)
      float wy = clamp((mix(uCabA.y, uCabA.z, 0.4) - P.y) * 1.4, -0.5, 0.35), wx = sqrt(1.0 - wy * wy);
      vec4 k = vec4(no.z * wx, no.x * wx, -no.x * wx, -no.z * wx) * 0.5 + 0.5 + no.y * wy * 0.5;
      k *= k;
      float hi = mix(0.58, 1.0, smoothstep(0.12, uCabA.y + 0.05, P.y));
      k *= vec4(0.62 / (1.0 + max(zf - P.z, 0.0) * 0.55), 0.50 / (1.0 + max(uCabA.x - P.x, 0.0) * 1.3), 0.50 / (1.0 + max(uCabA.x + P.x, 0.0) * 1.3), 0.30 / (1.0 + max(P.z - uCabB.w, 0.0) * 0.5));
      vec3 E = (Ef * k.x + El * k.y + Er * k.z + Eb * k.w) * hi;
      vec3 Em = (Ef + El + Er + Eb) * 0.25;
      E += Em * (0.26 + 0.045 * uCabD.w * saturate(no.y));   // (0.15: "a bit more light inside the car", Jan 2 2027)
      E *= uCabA.w * selfAo * 1.18;
      // the sun through the windows, its edge soft; what stands between the car and the sun from the shadow map above the car
      vec3 sl3 = vec3(dot(uSunDir.xyz, aX), dot(uSunDir.xyz, aY), dot(uSunDir.xyz, aZ));
      float sunIn = saturate(dot(n, uSunDir.xyz)) * smoothstep(-0.02, 0.12, dot(gn, uSunDir.xyz));
      if (sunIn > 0.0) sunIn *= cabOpen(P + sl3 * 0.02, sl3, 0.035) * shadowAt(vRel + uSunDir.xyz * 2.6, uSunDir.xyz);
      vec3 Es = uSunColor.rgb * sunIn * 0.55;   // (tinted glass)
      // what the surfaces mirror: the bright windows and the dark cabin between them, as sharp as they are smooth
      vec3 rw = reflect(-v, n), rc = vec3(dot(rw, aX), dot(rw, aY), dot(rw, aZ));
      float op = cabOpen(P, rc, 0.05 + rough * 0.45);
      vec3 dark = Em * min(uCabA.w, 1.3) * RECIPROCAL_PI * mix(0.05, 0.30, smoothstep(-0.2, 0.7, rc.y)) * mix(vec3(1.0), uCabC.rgb * 2.0, 0.6);
      vec3 rad = mix(dark, envRadiance(rw, max(rough, 0.22)) * 0.62, op);
      float nv = saturate(dot(n, v));
      vec3 f0 = mix(vec3(0.04), max(alb, vec3(0.42)), metal);
      vec2 fab = DFGApprox(nv, rough);
      vec3 spec = rad * (f0 * fab.x + fab.y * mix(0.6, 1.0, metal)) * (1.0 - 0.85 * head);
      vec3 col14 = alb * (1.0 - metal) * (E + Es) * RECIPROCAL_PI + spec * mix(0.55, 1.0, metal);
      if (sunIn > 0.0) col14 += uSunColor.rgb * sunIn * 0.55 * min(BRDF_GGX(uSunDir.xyz, v, n, f0, max(rough, 0.3)), vec3(2.0)) * (1.0 - head);
      if (cls == 2 || head > 0.5) col14 += alb * E * RECIPROCAL_PI * 0.5 * pow(1.0 - nv, 3.0);   // (cloth: a soft bloom at a glance)
      col14 += (uFlags2.y > 0.5 ? em : uEmissive) + localLights(alb * (1.0 - metal), n, vRel, v, rough, f0);
      oColor = vec4(max(col14, vec3(0.0)), 1.0);
      return;
    }
    if (cls == 7) {
      vec3 nm = normalize(aX * uCabD.x + aY * uCabD.y + aZ * uCabD.z);
      oColor = vec4(max(mirrorView(P, reflect(-v, nm), aX, aY, aZ), vec3(0.0)), 1.0);
      return;
    }
    if (cls == 6) {   // the panes from inside: a clear pane that keeps a little of the light, no sky mirrored on it
      float nvg = saturate(dot(n, v));
      vec3 rg = reflect(-v, n);
      vec3 hz = envIrradiance(vec3(rg.x, abs(rg.y), rg.z)) * RECIPROCAL_PI * 0.05;
      float ag = clamp(base.a * 0.45 + 0.25 * pow(1.0 - nvg, 4.0), 0.0, 0.7);
      oColor = vec4(base.rgb * hz + hz * 0.4, ag);
      return;
    }
  }
#endif
#ifndef SL_PINE
  if (kind == 15) {
    // icicles (tools/buildings/icicles.py). vUV: x a number for each of them, y metres below the root (the ledge they hang
    // on: just above it). A clear rod turns what lies behind it round: the sky low down, the snow on top, in thin bright and
    // dark streaks; ripples a centimetre apart run round it, air makes its middle milky, most of all up at the root
    float down = vUV.y, id = vUV.x, fw = fwidth(down);
    vec4 nz = texture(uNoise, vec2(id * 3.7 + down * 0.11, down * 1.35 + id * 5.0)), nb = texture(uNoise, vec2(id * 9.1, down * 3.1 + id * 2.0));
    float rip = sin(down * 560.0 + id * 40.0 + 2.6 * sin(down * 83.0 + id * 17.0)) * (1.0 - smoothstep(0.0022, 0.0065, fw)) * (0.4 + 0.9 * nz.r);
    vec3 ni = normalize(n + vec3((nz.a - 0.5) * 0.5, rip * 0.30 + (nb.r - 0.5) * 0.45, (nb.a - 0.5) * 0.5));
    float nv = saturate(dot(ni, v)), F = 0.02 + 0.98 * pow(1.0 - nv, 5.0);
    vec3 t1 = refract(-v, ni, 1.0 / 1.31);
    vec2 hn = normalize(ni.xz + vec2(1e-5)), q2 = hn - t1.xz * (2.0 * dot(hn, t1.xz) / max(dot(t1.xz, t1.xz), 1e-4));
    vec3 n2 = normalize(vec3(q2.x, 0.0, q2.y)), t2 = refract(t1, -n2, 1.31);
    if (dot(t2, t2) < 0.5) t2 = reflect(t1, -n2);
    float root = down < 0.0 ? 1.0 : exp(-down * 16.0), air = smoothstep(0.42, 0.72, nb.r);
    float milk = saturate((0.10 + 0.42 * root + 0.30 * air) * (0.35 + 0.65 * smoothstep(0.25, 0.9, nv)));
    vec3 l = uSunDir.xyz, sunE = uSunColor.rgb * sh;
    vec3 white = (sunE * (0.25 + 0.75 * saturate(dot(n, l) * 0.6 + 0.4)) + hemiIrradiance(n) + envIrradiance(n)) * RECIPROCAL_PI * vec3(0.70, 0.79, 0.86);
    vec3 ice = mix(iceWorld(t2) * vec3(0.84, 0.93, 0.97), white, milk);
    ice = mix(ice, iceWorld(reflect(-v, ni)), F);
    float a = clamp(0.30 + 0.62 * pow(1.0 - nv, 1.6) + milk * 0.62, 0.0, 0.96);
    ice += (sunE * saturate(dot(ni, l)) * BRDF_GGX(l, v, ni, vec3(0.03), 0.14) + sunE * pow(saturate(dot(-v, l)), 8.0) * 0.12) / a;
    ice += localLights(vec3(0.55, 0.62, 0.68), n, vRel, v, 0.2, vec3(0.04)) * 0.7;
    oColor = vec4(max(applyFog(ice, vRel), vec3(0.0)), a);
    return;
  }
#endif
  Lit L = lightSurface(base.rgb, metallic, rough, n, v, sh, gn);
  if (kind == 10) {
    // lit as the ground's snow is (shaders_terrain.h): blue sky light in its shade, light wrapping round the lumps
    float sunK = smoothstep(0.4, 2.8, dot(uSunColor.rgb / max(uHemiGround.w, 0.05), vec3(0.3333)) * uHemiGround.w);
    float ndl = dot(n, uSunDir.xyz);
    L.iDiff *= mix(vec3(0.95, 0.96, 0.98), vec3(0.7, 0.79, 0.94), sunK);
    L.dDiff *= mix(vec3(1.0), mix(vec3(0.82, 0.91, 1.04), vec3(1.0), smoothstep(0.15, 1.0, ndl)) * vec3(0.90, 0.885, 0.86), sunK);
    L.dSpec *= 0.35; L.iSpec *= 0.55;
    L.dDiff += L.sunE * (saturate((ndl + 0.4) / 1.4) - saturate(ndl)) * vec3(0.66, 0.82, 1.0) * 0.5 * base.rgb * RECIPROCAL_PI;
  }
  if (kind == 13 || kind == 8 || kind == 16 || kind == 17) {
    // (the snow on the streets and roads: lit as the ground's, shaders_terrain.h)
    float sunK = smoothstep(0.4, 2.8, dot(uSunColor.rgb / max(uHemiGround.w, 0.05), vec3(0.3333)) * uHemiGround.w), ndl = dot(n, uSunDir.xyz);
    L.iDiff *= mix(vec3(1.0), mix(vec3(0.95, 0.96, 0.98), vec3(0.7, 0.79, 0.94), sunK) * vec3(0.94, 0.955, 0.985), lying);
    L.dDiff *= mix(vec3(1.0), mix(vec3(1.0), mix(vec3(0.84, 0.92, 1.035), vec3(1.0), smoothstep(0.12, 1.0, ndl)) * vec3(0.90, 0.885, 0.86), sunK), lying);
    L.dSpec *= 1.0 - 0.65 * lying; L.iSpec *= 1.0 - 0.45 * lying;
    L.dDiff += L.sunE * (saturate((ndl + 0.4) / 1.4) - saturate(ndl)) * vec3(0.66, 0.82, 1.0) * 0.5 * base.rgb * RECIPROCAL_PI * lying;
  }
  if (kind == 1) {
    // crown self-shadow, the sky hardly reaching into the crown, translucent needles against the sun
    float hy = clamp(vObj.y, 0.0, 1.0);
    // the crown's averaged self-shadow takes over where the trees stop casting into the shadow map
    float crown = mix(1.0, 0.42, smoothstep(SL_CROWN0, SL_CROWN1, dist));
    // (a bough's needles stand every way: no common shine. Against the sun it lay as a beige film over whole boughs)
    float shine = 0.12 + 0.88 * snowA;
    L.dDiff *= crown; L.dSpec *= crown * shine; L.iSpec *= shine;
    // (close by, the snow all round throws light up into the needles: in the shade they were black, not green)
    L.iDiff *= mix(0.62, 1.0, hy) * (1.0 + 1.1 * (1.0 - snowA) * (1.0 - smoothstep(20.0, 70.0, dist)));
#if SL_FX >= 2
    float pNear = 1.0 - smoothstep(60.0, 110.0, dist);
    float cr = 0.3 * (1.0 - hy) + 0.03;
    float inner = smoothstep(0.15, 0.9, length(vObj.xz) / cr);
    L.iDiff *= mix(1.0, 0.55 + 0.45 * inner, pNear);
    float pBack = saturate(dot(-v, uSunDir.xyz));
    float pAlb = max(base.r, max(base.g, base.b));
    float pTr = pow(pBack, 5.0) * (0.3 + 0.7 * inner) * pNear * (1.0 - smoothstep(0.12, 0.4, pAlb));
#if SL_FX >= 3
    pTr *= 1.25;
#endif
    if (vTint.a < 0.0) pTr *= 0.25;   // (a broken bough tumbles through the light: no golden glow)
    L.dDiff += L.sunE * base.rgb * vec3(0.9, 1.25, 0.65) * pTr * 0.45;
#endif
  }
  if (ownA < 1.0) { L.iDiff *= ownA; L.dDiff *= ownS; L.dSpec *= ownS; L.iSpec *= saturate(pow(saturate(dot(n, v)) + ownA, exp2(-16.0 * rough - 1.0)) - 1.0 + ownA) * ownS; }
#ifndef SL_LOW
  // (a car's rims and trim: polished metal shows the snow, the woods and the sky apart, not one even grey)
  if (uFlags2.x > 1.5 && metallic > 0.5 && rough < 0.45 && uFlags4.x <= 0.0) L.iSpec = mix(L.iSpec, coatWorld(reflect(-v, n)) * base.rgb * ownS * ownS, 1.0 - smoothstep(0.12, 0.45, rough));
#endif
#ifdef SL_MDBG
  oColor = vec4(SL_MDBG == 1 ? n * 0.5 + 0.5 : SL_MDBG == 2 ? vec3(sh, L.ndl, 0.0) : SL_MDBG == 3 ? vec3(rough, metallic, 0.0) : SL_MDBG == 4 ? L.iSpec : SL_MDBG == 5 ? L.iDiff : L.dDiff + L.dSpec, 1.0);
  return;
#endif
  vec3 col = sumLit(L, 1.0);
#ifndef SL_LOW
  if (uFlags4.x > 0.0) {
    // car paint: a clear coat over the base (three's clearcoat: its own GGX lobe and sky reflection, Fresnel
    // taken off the layer below), metallic flake sparkle
    float nv = saturate(dot(gn, v));
    float Fc = 0.05 + 0.95 * pow(1.0 - nv, 5.0);
    vec3 ccSpec = uSunColor.rgb * sh * ownS * saturate(dot(gn, uSunDir.xyz)) * BRDF_GGX(uSunDir.xyz, v, gn, vec3(0.05), 0.06);
    vec3 ccEnv = coatWorld(reflect(-v, gn)) * ownS * ownS;
    if (base.a < 0.999) {
      // glass: what it mirrors stands before what is behind it, however clear the glass is
      float a1 = base.a + (1.0 - base.a) * Fc;
      col = (col * base.a * (1.0 - Fc) + (ccSpec + ccEnv * Fc) * uFlags4.x) / max(a1, 1e-3);
      base.a = a1;
    } else {
      col = col * (1.0 - Fc * uFlags4.x) + (ccSpec + ccEnv * Fc) * uFlags4.x;
      // (the flakes are a millimetre: seen from close by only, from further off they were single white dots)
      vec2 fq = vObj.xz * 900.0;
      float fl = tHash(ivec2(floor(fq))), fw = max(fwidth(fq.x), fwidth(fq.y));
      if (fw < 2.0) col += L.sunE * ownS * pow(saturate(dot(reflect(-uSunDir.xyz, n), v)), 60.0) * step(0.93, fl) * 0.35 * metallic * (1.0 - smoothstep(0.7, 2.0, fw));
    }
  }
#endif
  if (pane > 0.0) {
    // the panes mirror the landscape as glass does (the JS's panes mirror its bright environment): the sky's
    // gradient above, a band of snowy ridges along the horizon, the sunlit snowfield below; stronger at a glance
    float nvp = saturate(dot(n, v));
    float Fp = 0.3 + 0.7 * pow(1.0 - nvp, 3.0);
    vec3 rp = reflect(-v, n);
    vec3 skyR = envRadiance(vec3(rp.x, abs(rp.y), rp.z), 0.03) * 1.5 + uFogColor.rgb * (exp(-abs(rp.y) * 5.0) * 0.7 * uHemiSky.w);
    float ridge = 0.05 + 0.16 * texture(uNoise, vec2(atan(rp.z, rp.x) * 0.35, 0.37)).r;
    vec3 snowR = uEnvGround.rgb * uHemiSky.w;
    vec3 land = mix(snowR * 0.55, snowR, smoothstep(0.0, -0.25, rp.y));
    vec3 refl = mix(skyR, land, smoothstep(ridge + 0.015, ridge - 0.015, rp.y));
    col = mix(col, col * (1.0 - Fp) + refl * Fp * saturate(1.0 + 1.5 * dot(rp, gn)), pane);
  }
  if (kind == 3) {
    // glass: the sky's reflection with Fresnel, the panes' own tint kept
    float nv = saturate(dot(n, v));
    float F = 0.04 + 0.96 * pow(1.0 - nv, 5.0);
    vec3 r = reflect(-v, n);
    col += envRadiance(r, 0.03) * F * saturate(1.0 + 1.5 * dot(r, gn)) * 1.2;
    base.a = mix(base.a, 1.0, F);
  }
  float day = slDay(vRel, kind == 19);
  if (day < 1.0) col = col * day + base.rgb * uCave.rgb * (1.0 - day);
  col += em + localLights(base.rgb * (1.0 - metallic), n, vRel, v, rough, mix(vec3(0.04), base.rgb, metallic)) * ownS;
  vec3 aired = applyFog(col, vRel);
  if (uMouth[1].w > 1.5) aired = mix(col, aired, day);   // (no weather in the tunnel you ride through)
  oColor = vec4(max(aired, vec3(0.0)), base.a);
}
)GLSL";
// ---- the windows of the village's houses (shading 18; world/house_windows): a program of their own, so that nothing else
// drawn with the general shader pays for them
inline const char* kHouseFS = R"GLSL(
in vec3 vRel;
in vec3 vNormal;
in vec2 vUV;
in vec2 vLodFade;
in vec3 vOX, vOY, vOZ;
out vec4 oColor;
uniform sampler2D uBase;       // what stands in a shop's display window
uniform sampler2D uNoise;
uniform vec4 uFlags4;          // w: a display's picture may be mirrored
// what a window pane mirrors: the sky, the snowy mountains round the village, their woods, the houses across the street.
// r: the mirrored ray, wp: where on the front (the near things move along with it)
float winN(float a, float b) { return textureLod(uNoise, vec2(a, b), 0.0).r; }
uniform sampler2D uMR;         // the village all round, photographed from three spots, by day and by night
uniform vec4 uStreet0, uStreet1, uStreet2;   // where from, w: how far off the houses stand
// (Dec 31 2026, the user: "why is the reflection in these mirrors so bad the houses look so much worse ... but only show
// reflection from closeby so it doesnt impact lag or fps": it was a painted street of cardboard gables. Now the real one)
vec3 acrossStreet(vec3 r, vec3 wp, float warmth) {
  float hl = max(length(r.xz), 1e-3), e = r.y / hl;          // (the tangent of its height over the horizon)
  vec2 q = r.xz / hl;
  vec3 up = vec3(r.x, abs(r.y) + 0.02 * hl, r.z), snow = uEnvGround.rgb * uHemiSky.w;
  vec3 sky = envRadiance(up, 0.03) * 1.15 + uFogColor.rgb * (exp(-abs(e) * 5.0) * 0.45 * uHemiSky.w);
  vec3 ground = snow * mix(0.95, 0.72, smoothstep(0.0, -0.5, e));
  if (uStreet0.w <= 0.0) return mix(sky, ground, smoothstep(0.02, -0.02, e));
  vec2 d0 = wp.xz - uStreet0.xz, d1 = wp.xz - uStreet1.xz, d2 = wp.xz - uStreet2.xz;
  vec3 l = vec3(dot(d0, d0), dot(d1, d1), dot(d2, d2));
  vec4 at = uStreet0; vec2 o = d0; float row = 0.0;
  if (l.y < min(l.x, l.z)) { at = uStreet1; o = d1; row = 2.0; } else if (l.z < l.x) { at = uStreet2; o = d2; row = 4.0; }
  // where the ray meets the ring of houses round that spot (far from the village: as if one stood on the spot)
  float ol = length(o), h0 = wp.y - at.y;
  if (ol > 70.0) { o = vec2(0.0); h0 = 0.0; ol = 0.0; }
  float R = max(at.w, ol + 7.0), b = dot(o, q), t = sqrt(max(b * b - ol * ol + R * R, 0.0)) - b;
  vec2 hp = o + q * t;
  float el = atan((h0 + e * t) / R), v = (el + 0.4538) * (1.0 / 0.9774);   // (26 degrees down, 30 up)
  float px = max(length(fwidth(r)), 1e-4) * (0.35 + 0.65 * t / R), lod = clamp(log2(px * 652.0), 0.0, 4.0);
  vec2 uv = vec2(atan(hp.x, hp.y) * (0.5 * RECIPROCAL_PI) + 0.5, (row + 1.0 - clamp(v, 0.012, 0.988)) / 6.0);
  float snowL = dot(snow, vec3(0.2126, 0.7152, 0.0722));
  vec3 c = textureLod(uMR, uv, lod).rgb * (mix(vec3(snowL), snow, 0.7) * 1.25);
  if (uMisc.x > 0.02) c = mix(c, textureLod(uMR, uv + vec2(0.0, 1.0 / 6.0), lod).rgb * 0.42, smoothstep(0.02, 0.85, uMisc.x));
  c = mix(c, sky, smoothstep(0.80, 0.98, v));
  return mix(c, ground, smoothstep(0.10, 0.0, v));
}
// folds of hanging cloth, 0..1, seen as smooth where they are finer than a pixel
float winFold(float x, float f, float ph, float aa) { float k = 1.0 - smoothstep(0.10, 0.35, aa * f); return 0.5 + (0.32 * sin(6.2832 * x * f + ph) + 0.18 * sin(6.2832 * x * f * 1.71 + ph * 2.3 + 1.3)) * k; }
float winBox(vec2 p, vec2 lo, vec2 hi, float aa) { vec2 q = smoothstep(lo - aa, lo + aa, p) * smoothstep(hi + aa, hi - aa, p); return q.x * q.y; }

// a house's window (kind 12): glass with the street in it and a room of its own behind, its furniture, curtains and lamp.
// uv (world/house_windows.cpp): x = 8 number + kind + how far from the left, y = 64 width + height (in 0.1 m) + how far up.
// base: the picture of a shop's display (kind 3)
float gClear = 1.0;            // (how solid the pane is: a shop's is clear, its real room stands behind it)
bool gInside = false;   // (seen from the room's side)
vec3 houseWindow(vec2 uv, vec3 n, vec3 v, vec3 wp, float sh) {
  float A = floor(uv.x), B = floor(uv.y), kind = mod(A, 8.0), num = floor(A / 8.0);
  vec2 S = vec2(floor(B / 64.0), mod(B, 64.0)) * 0.1, st = uv - vec2(A, B), P = st * S;      // m, from the window's lower left corner
  vec3 T = normalize(vec3(n.z, 0.0, -n.x));                                                  // (to the right as one looks at it from the street)
  vec2 M = vec2(dot(wp, T), wp.y); float aa = max(length(dFdx(M)), length(dFdy(M)));          // (m to a pixel)
  ivec2 id = ivec2(int(num) + 1, int(floor(vOZ.x / max(length(vOZ), 1e-3) * 64.0)) + 91 * int(floor(vOX.x / max(length(vOX), 1e-3) * 64.0)));
  float r1 = tHash(id), r2 = tHash(id + ivec2(311, 7)), r3 = tHash(id + ivec2(97, 53)), r4 = tHash(id + ivec2(13, 401)), r5 = tHash(id + ivec2(577, 29));
  float night = uMisc.x;
  // the light: the open sky falls in through the pane and fades into the room; the lamp, in about six rooms of ten once
  // it gets dark, each at a time of its own
  vec3 skyE = (hemiIrradiance(n) + envIrradiance(n)) * RECIPROCAL_PI, sunE = uSunColor.rgb * (sh * saturate(dot(n, uSunDir.xyz)) * RECIPROCAL_PI);
  float lit = step(r1, 0.64) * smoothstep(0.02 + 0.5 * r1, 0.35 + 0.8 * r1, night);
  vec3 lampC = mix(vec3(1.0, 0.50, 0.19), vec3(1.0, 0.66, 0.36), r2) * (0.75 + 0.5 * r3);
  vec3 d = -v; float dz = max(-dot(d, n), 0.03); vec2 k = vec2(dot(d, T), d.y) / dz;         // (the ray in the window's frame, per metre into the room)
  vec3 col;
  float cover = 0.0; vec3 cloth = vec3(0.0);
  if (kind > 4.5) {
    // a real room stands there (world/house_windows Room). From far off, where it isn't drawn any more: how such a lit shop
    // looks from across the square: a bright ceiling and back wall, the darker things standing in the window
    float up = P.y / 2.3, g = winN(M.x * 0.31 + r1, 0.37) * 0.6 + winN(M.x * 1.3, P.y * 0.9 + r2) * 0.4;
    col = mix(vec3(0.16, 0.10, 0.06), vec3(0.52, 0.38, 0.23), smoothstep(0.15, 0.75, up + (g - 0.5) * 0.9)) * (skyE * 0.05 + vec3(1.0, 0.90, 0.76) * (0.42 + 0.55 * smoothstep(0.05, 0.5, night)));
  } else if (kind > 1.5 && kind < 2.5) {
    // a hall behind big panes (the lift's ticket hall, the bus station): one room along the whole front, S.x its floor below this pane
    const float D = 7.5, CEIL = 3.4; float x0 = M.x, up = floor((S.x + 0.3) / CEIL), y0 = P.y + S.x - up * CEIL;
    float tb = D, tf = k.y < 0.0 ? y0 / -k.y : 1e3, tc = k.y > 0.0 ? max(CEIL - y0, 0.05) / k.y : 1e3, t = min(tb, min(tf, tc));
    vec2 h = vec2(x0, y0) + k * t; float fall = exp(-t * 0.16);
    float hall = 0.30 + 0.95 * smoothstep(0.1, 0.6, night), w = aa * (1.0 + t / max(length(vRel), 1.0));   // (a pixel's width t behind the pane)
    vec3 alb, em = vec3(0.0);
    if (t == tf) { vec2 g = abs(fract(vec2(h.x, t) / 0.6) - 0.5); alb = vec3(0.34, 0.33, 0.31) * (1.0 - 0.25 * step(0.485, max(g.x, g.y)) * (1.0 - smoothstep(0.01, 0.04, w))); }
    else if (t == tc) { vec2 g = abs(fract(vec2(h.x / 2.4, t / 1.9)) - 0.5) * vec2(2.4, 1.9); em = vec3(1.0, 0.93, 0.82) * 1.7 * winBox(g, vec2(-1.0), vec2(0.62, 0.075), w + 0.01); alb = vec3(0.52, 0.36, 0.21) * (0.82 + 0.18 * step(0.06, fract(h.x * 5.0) )); }
    else {
      alb = vec3(0.50, 0.34, 0.19) * (0.85 + 0.15 * winFold(h.x, 6.0, 0.0, w));
      float c = h.x / 3.1, ci = floor(c), cf = (c - ci) * 3.1;                                 // counters with a lit board over each
      float q = tHash(ivec2(int(ci), 17 + int(up)));
      vec3 board = q < 0.45 ? vec3(0.04, 0.12, 0.24) : q < 0.72 ? vec3(0.05, 0.20, 0.15) : q < 0.88 ? vec3(0.42, 0.42, 0.40) : vec3(0.50, 0.07, 0.05); float ln = step(0.45, fract(h.y * 9.0)) * step(0.35, winN(h.x * 0.9, floor(h.y * 9.0) * 0.137));
      em = (board + vec3(0.75) * ln * (1.0 - smoothstep(0.01, 0.05, w))) * 0.75 * winBox(vec2(cf, h.y), vec2(0.45, 2.05), vec2(2.65, 2.75), w + 0.01);
      alb = mix(alb, vec3(0.62, 0.60, 0.56), winBox(vec2(cf, h.y), vec2(0.25, 0.0), vec2(2.85, 1.05), w + 0.01));
      alb = mix(alb, vec3(0.10, 0.11, 0.12), winBox(vec2(cf, h.y), vec2(0.45, 1.05), vec2(2.65, 1.95), w + 0.01) * 0.7);
    }
    vec3 L = vec3(1.0, 0.90, 0.76) * hall * (0.55 + 0.45 * fall) + skyE * 0.35 * fall;
    col = alb * L + em * (0.45 + 0.55 * smoothstep(0.0, 0.5, night) + 0.2);
    // the people waiting in there, half way in: winter jackets, hats
    vec2 g = vec2(x0, y0) + k * 3.2; float pi = floor(g.x / 1.9), pr = tHash(ivec2(int(pi), 5 + int(up))), ps = tHash(ivec2(int(pi), 6)), px = (fract(g.x / 1.9) - 0.3 - 0.4 * ps) * 1.9, H = 1.60 + 0.22 * ps, pw = w + 0.055;   // (soft: they stand well behind the glass)
    if (pr > 0.70 && t > 3.2) {
      px += 0.03 * (ps - 0.5) * g.y; float ax = abs(px), sy = g.y - (H - 0.30);
      float torso = smoothstep(pw, -pw, max(ax - 0.215 + 0.045 * smoothstep(-0.05, -0.55, sy) + 0.10 * smoothstep(-0.10, 0.03, sy), max(sy - 0.01, 0.80 - g.y)));
      float arms = smoothstep(pw, -pw, max(abs(ax - 0.235 - 0.03 * smoothstep(-0.1, -0.5, sy)) - 0.045, max(sy + 0.07, H - 0.92 - g.y)));
      float legs = smoothstep(pw, -pw, max(abs(ax - 0.095) - 0.075, g.y - 0.85)), head = smoothstep(pw, -pw, length(vec2(px, (g.y - H + 0.12) * 0.84)) - 0.098), hat = smoothstep(pw, -pw, max(length(vec2(px, g.y - H + 0.09)) - 0.112, H - 0.08 - g.y));
      vec3 jk = pr < 0.77 ? vec3(0.27, 0.05, 0.05) : pr < 0.85 ? vec3(0.05, 0.09, 0.18) : pr < 0.92 ? vec3(0.30, 0.22, 0.09) : vec3(0.10, 0.13, 0.11);
      col = mix(col, vec3(0.05, 0.055, 0.07) * L, legs); col = mix(col, jk * L * (0.75 + 0.25 * step(ax, 0.2)), max(torso, arms)); col = mix(col, vec3(0.44, 0.28, 0.20) * L, head); col = mix(col, jk.bgr * L * 0.8, hat);
    }
  } else if (kind > 2.5 && kind < 3.5) {
    // a shop's display: what stands in it is a picture 0.45 m in, on a stage under small spotlights
    const float D = 0.45; vec2 h = P + k * D; float asp = S.x / max(S.y, 0.1) * 0.75;     // (the picture is 4 : 3; a narrow pane shows a part of it, a wide one its lower part)
    vec2 u = vec2(asp < 1.0 ? 0.5 + (h.x / S.x - 0.5) * asp + (r1 - 0.5) * (1.0 - asp) : h.x / S.x, asp < 1.0 ? h.y / S.y : h.y / S.y / asp); float in1 = step(0.0, u.x) * step(u.x, 1.0) * step(0.0, u.y) * step(u.y, 1.0);
    vec3 pic = texture(uBase, vec2(u.x, 1.0 - u.y)).rgb;
    col = mix(vec3(0.50, 0.40, 0.29) * (0.35 + 0.65 * st.y), pic, in1) * (skyE * 0.45 + vec3(1.0, 0.88, 0.70) * (0.42 + 0.75 * smoothstep(0.05, 0.5, night)));
  } else {
    // a room of its own: 3.4 m deep, a good metre wider than its window each side, floor and ceiling where they belong
    float office = step(3.5, kind), D = 3.4, sill = S.y > 1.9 ? 0.05 : 0.85, mL = 0.5 + 1.3 * r4, mR = 0.5 + 1.3 * r5, top = S.y + 0.3;
    float tx = k.x > 0.0 ? (S.x + mR - P.x) / k.x : k.x < 0.0 ? (P.x + mL) / -k.x : 1e3, ty = k.y > 0.0 ? (top - P.y) / k.y : k.y < 0.0 ? (P.y + sill) / -k.y : 1e3;
    float t = min(D, min(tx, ty)), w = aa * (1.0 + t / max(length(vRel), 1.0)); vec2 h = P + k * t;
    vec3 wallC = office > 0.5 ? vec3(0.66, 0.67, 0.66) : r3 < 0.45 ? vec3(0.70, 0.62, 0.50) : r3 < 0.75 ? vec3(0.46, 0.29, 0.15) : vec3(0.62, 0.50, 0.42);
    vec3 alb = wallC, em = vec3(0.0); float side = 1.0;
    if (t == ty) { alb = k.y > 0.0 ? mix(vec3(0.74, 0.70, 0.63), vec3(0.45, 0.29, 0.16), step(0.6, r3)) : vec3(0.30, 0.18, 0.09); side = k.y > 0.0 ? 0.9 : 0.7; }
    else if (t == tx) side = 0.85;
    else {
      // the back wall: a door, a cupboard, a picture
      float dx = S.x * (0.15 + 0.7 * r2);
      alb = mix(alb, vec3(0.27, 0.15, 0.07), winBox(h, vec2(dx - 0.45, -sill), vec2(dx + 0.45, 2.02 - sill), w + 0.004));
      float bx = S.x * (0.5 + 0.55 * (r4 - 0.5)) + (dx < S.x * 0.5 ? 0.9 : -0.9); vec2 pc = vec2(bx, 1.55 - sill);
      alb = mix(alb, vec3(0.16, 0.09, 0.04), winBox(h, pc - vec2(0.34, 0.27), pc + vec2(0.34, 0.27), w + 0.004));
      alb = mix(alb, mix(vec3(0.45, 0.55, 0.62), vec3(0.75, 0.76, 0.74), smoothstep(-0.1, 0.12, h.y - pc.y + 0.16 * sin(h.x * 9.0))), winBox(h, pc - vec2(0.28, 0.21), pc + vec2(0.28, 0.21), w + 0.004));
      alb = mix(alb, vec3(0.24, 0.14, 0.07), winBox(h, vec2(bx - 0.6, -sill), vec2(bx + 0.6, 0.85 - sill), w + 0.004));
    }
    // the pendant lamp over the table
    vec3 lp = vec3(S.x * 0.5 + (r5 - 0.5) * 0.5, top - 0.62, 1.55), hp = vec3(h, t); float ld = length(hp - lp);
    vec3 lampE = lampC * lit * (0.16 + 1.15 / (1.0 + ld * ld * 0.9)) * (office > 0.5 ? 1.15 : 1.0);
    col = alb * side * (skyE * (0.05 + 0.30 * exp(-t * 0.75)) + sunE * 0.03 + lampE);
    vec2 lq = P + k * lp.z - lp.xy; float shade = smoothstep(w + 0.005, -w - 0.005, max(abs(lq.x) - 0.17 + 0.10 * lq.y / 0.12, abs(lq.y) - 0.10)), cord = winBox(vec2(abs(lq.x), lq.y), vec2(-1.0, 0.1), vec2(0.004, 0.8), w);
    if (t > lp.z) { col = mix(col, vec3(0.02), cord * 0.7); col = mix(col, mix(vec3(0.42, 0.33, 0.22) * (skyE * 0.12), lampC * 1.9, lit), shade); }
    // ---- what hangs and stands in the window itself, a hand's breadth behind the glass
    vec2 c = P + k * 0.10; vec2 cs = c / S; float ca = aa * 1.1;
    float fam = office > 0.5 ? 4.0 : S.x > 2.4 ? 0.0 : floor(r2 * 5.0);                                          // drapes / cafe curtain / net / roller blind / bare with a plant
    vec3 dye = r4 < 0.42 ? vec3(0.78, 0.72, 0.60) : r4 < 0.58 ? vec3(0.52, 0.09, 0.07) : r4 < 0.72 ? vec3(0.14, 0.27, 0.17) : r4 < 0.86 ? vec3(0.24, 0.33, 0.46) : vec3(0.70, 0.52, 0.28);
    float back = 0.0;
    if (office > 0.5) {
      // Venetian blinds, half open, let down to a different height in each window
      float low = 1.0 - (0.25 + 0.75 * r2), sl = fract(c.y / 0.05), on = step(low, cs.y);
      cover = on * mix(step(0.42, sl), 0.58, smoothstep(0.006, 0.02, ca)); cloth = vec3(0.70, 0.71, 0.70) * (0.75 + 0.25 * sl); back = 0.35;
    } else if (fam < 1.0) {
      float u = min(c.x, S.x - c.x), open = mix(0.13, 0.34, smoothstep(0.30, 1.0, cs.y)) * S.x, tie = 0.10 * S.x;
      float edge = mix(mix(open * 0.95, tie, smoothstep(0.0, 0.36, cs.y)), S.x * 0.47, smoothstep(0.36, 1.0, cs.y));
      float wide = smoothstep(2.0, 2.8, S.x); edge = mix(edge, 0.32 + 0.03 * sin(c.y * 2.3 + r3 * 9.0), wide);
      float drape = smoothstep(edge + ca + 0.004, edge - ca - 0.004, u), val = (1.0 - wide) * smoothstep(S.y - 0.20 - ca + 0.02 * sin(c.x * 21.0), S.y - 0.20 + ca + 0.02 * sin(c.x * 21.0), c.y);
      cover = max(drape, val); cloth = dye * (0.62 + 0.55 * winFold(val > 0.5 ? c.x : u * (S.x * 0.40 / max(edge, 0.05)) + c.x * 0.02, val > 0.5 ? 11.0 : 13.0, r3 * 20.0, ca)); back = 0.45;
    } else if (fam < 2.0) {
      // half curtains on a rail (red and white check, or white with a hem), and a short frill above
      float ch = S.y * 0.50, lo2 = smoothstep(ch + ca, ch - ca, c.y), hi2 = smoothstep(S.y - 0.17 - ca, S.y - 0.17 + ca, c.y + 0.02 * abs(sin(c.x * 26.0)));
      cover = max(lo2, hi2); vec2 g = step(0.5, fract(c / 0.05)); float chk = mix((g.x + g.y) * 0.5, 0.5, smoothstep(0.008, 0.03, ca));
      cloth = (r4 < 0.45 ? mix(vec3(0.80, 0.78, 0.74), vec3(0.62, 0.08, 0.07), chk) : vec3(0.82, 0.81, 0.77)) * (0.70 + 0.42 * winFold(c.x, 12.0, r3 * 20.0, ca)); back = 0.6;
      cover = max(cover, winBox(c, vec2(0.0, ch - 0.004), vec2(S.x, ch + 0.012), ca));
    } else if (fam < 3.0) {
      cover = 0.62 + 0.25 * winFold(c.x, 9.0, r3 * 20.0, ca); cloth = vec3(0.84, 0.84, 0.82) * (0.72 + 0.36 * winFold(c.x, 9.0, r3 * 20.0, ca)); back = 0.75;
    } else if (fam < 4.0) {
      float low = 0.35 + 0.5 * r5; cover = smoothstep(low * S.y - ca, low * S.y + ca, c.y); cloth = mix(vec3(0.78, 0.74, 0.65), vec3(0.55, 0.56, 0.55), step(0.6, r3)) * (cs.y < low + 0.02 ? 0.8 : 1.0); back = 0.55;
    } else {
      // a plant on the sill, or the arch of candles of an alpine December
      vec2 g = vec2(c.x - S.x * (0.3 + 0.4 * r3), c.y);
      if (r4 < 0.5) {
        float pot = winBox(vec2(abs(g.x), g.y), vec2(-1.0, 0.0), vec2(0.070 + 0.15 * g.y, 0.12), ca), leaf, nz = winN(g.x * 2.3 + r5, g.y * 2.3) - 0.5;
        float hg = 0.34 + 0.16 * r5, fy = (g.y - 0.11) / hg;
        if (r5 < 0.55) leaf = smoothstep(0.012 + ca, -0.012, abs(g.x) - (0.155 * (1.0 - fy) * (0.80 + 0.20 * fract(-fy * 5.0)) + nz * 0.05)) * step(0.0, fy) * step(fy, 1.0);
        else leaf = smoothstep(0.02 + ca, -0.02, length(vec2(g.x, (g.y - 0.25) * 1.15)) - 0.145 - nz * 0.16);
        cover = max(pot, leaf); cloth = pot > leaf ? vec3(0.42, 0.17, 0.10) : vec3(0.050, 0.105, 0.055) * (0.55 + 0.9 * winN(g.x * 5.0, g.y * 5.0)); back = 0.05;
        if (r5 > 0.55) cloth = mix(cloth, vec3(0.62, 0.10, 0.12), smoothstep(0.60, 0.66, winN(g.x * 4.1 + 0.3, g.y * 4.1)) * leaf * (1.0 - pot));
        else { vec2 lg = fract(g * 13.0 + vec2(0.0, 0.5 * floor(g.x * 13.0))) - 0.5; float dot1 = exp(-dot(lg, lg) * 60.0) * leaf * (1.0 - smoothstep(0.01, 0.03, ca)); cloth += vec3(1.0, 0.62, 0.25) * dot1 * (0.2 + 2.2 * night); }
      } else if (S.x > 0.7) {
        g.x = c.x - S.x * 0.5; float R = min(0.30, S.x * 0.36), y = R * 0.62 * sqrt(max(0.0, 1.0 - g.x * g.x / (R * R))) + 0.05, ar = smoothstep(0.016 + ca, 0.004, abs(g.y - y)) * step(abs(g.x), R), ft = winBox(vec2(abs(g.x), g.y), vec2(-1.0, 0.0), vec2(R + 0.03, 0.05), ca);
        float cx = clamp(floor(g.x / (R * 0.32) + 0.5), -3.0, 3.0) * R * 0.32, cy = R * 0.62 * sqrt(max(0.0, 1.0 - cx * cx / (R * R))) + 0.07;
        float wax = winBox(vec2(abs(g.x - cx), g.y - cy), vec2(-1.0, 0.0), vec2(0.008, 0.055), ca), fl = exp(-dot(g - vec2(cx, cy + 0.075), g - vec2(cx, cy + 0.075)) * 2600.0);
        cover = max(max(ar, ft), wax); cloth = wax > 0.5 ? vec3(0.8, 0.76, 0.66) : vec3(0.36, 0.20, 0.09); back = 0.05;
        col += vec3(1.0, 0.60, 0.22) * fl * 3.0 * (0.25 + 0.75 * night);
      }
    }
    // (cloth: the day on its front, the lamp through it from behind)
    vec3 clothL = cloth * (skyE * 0.62 + sunE * 0.60 + lampC * lit * back * (0.55 + 0.45 * exp(-dot(cs - vec2(0.5, 0.75), cs - vec2(0.5, 0.75)) * 3.0)));
    col = mix(col, clothL, cover);
  }
  // the reveal's shadow along the frame, a breath of frost in the lower corners
  float ed = min(min(P.x, (kind > 1.5 && kind < 2.5 ? 1e3 : S.x) - P.x), S.y - P.y);
  if (!(kind > 1.5 && kind < 2.5) && kind < 4.5) col *= 0.50 + 0.50 * smoothstep(0.0, 0.11, ed);
#ifndef SL_LOW
  if (kind < 0.5) {
    float fr = length(vec2(min(P.x, S.x - P.x), P.y)) * (1.0 + 0.8 * winN(P.x * 1.7 + r1, P.y * 1.9)), fg = smoothstep(0.30 * r5 + 0.02, 0.02, fr) * (0.55 + 0.45 * winN(P.x * 7.0 + r2, P.y * 7.0));
    col = mix(col, (skyE + sunE * 0.7) * 0.85 + lampC * lit * 0.10, fg * 0.7);
  }
#endif
  // ---- the glass: two sheets, each window hung a hair's breadth out of true, so every one shows another piece of the street
  vec3 ng = normalize(n + T * (0.013 * (r3 - 0.5) + 0.006 * (winN(P.x * 0.23 + r1, P.y * 0.19) - 0.5)) + vec3(0.0, 0.012 * (r4 - 0.5) + 0.008 * (winN(P.y * 0.21 + r2, P.x * 0.17) - 0.5), 0.0));
  float nv = saturate(dot(ng, v)), F = 0.125 + 0.875 * pow(1.0 - nv, 5.0);
  if (kind > 4.5 && gInside) {   // (you stand in the shop and look out: the street through clear glass, a breath of the lamps on it)
    gClear = 0.045 + 0.35 * pow(1.0 - nv, 5.0);
    return vec3(1.0, 0.86, 0.68) * (0.10 + 0.10 * smoothstep(0.05, 0.5, night)) + skyE * 0.05;
  }
  if (kind > 4.5) {   // (one clear sheet: what it mirrors lies over the room, all of it solid beyond where the room is drawn)
    F = 0.055 + 0.945 * pow(1.0 - nv, 5.0);
    float far = smoothstep(46.0, 57.0, length(vRel));
    gClear = mix(F + 0.05 * (1.0 - F), 1.0, far);
    vec3 mir = acrossStreet(reflect(-v, ng), wp, 0.0) * F + uSunColor.rgb * sh * saturate(dot(ng, uSunDir.xyz)) * BRDF_GGX(uSunDir.xyz, v, ng, vec3(0.05), 0.05);
    return (mir + col * (1.0 - F) * far) / gClear;
  }
  col = col * vec3(0.90, 0.94, 0.92) * (1.0 - F) + acrossStreet(reflect(-v, ng), wp, 0.0) * F;
  col += uSunColor.rgb * sh * saturate(dot(ng, uSunDir.xyz)) * BRDF_GGX(uSunDir.xyz, v, ng, vec3(0.06), 0.05);
  return col;
}
void main() {
  if (slClipped(vRel)) discard;
  if (vLodFade.x < 1.0 || vLodFade.y > 0.0) {
    float ld = ign(gl_FragCoord.xy);
    if (ld >= vLodFade.x || ld < vLodFade.y) discard;
  }
  vec3 v = normalize(-vRel), n = normalize(vNormal);
  if (dot(n, v) < 0.0) { n = -n; gInside = true; }
  vec3 c = houseWindow(vUV, n, v, vRel + uCamPos.xyz, shadowAt(vRel, n));
  oColor = vec4(max(applyFog(c, vRel), vec3(0.0)), gClear);
}
)GLSL";


// ---------------------------------------------------------------- shadow depth (terrain, meshes, instanced, skinned)
inline const char* kDepthFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uBase;
uniform vec4 uMat;
uniform vec4 uFlags;
uniform vec4 uBaseColor;
out vec4 oColor;
void main() {
  #ifdef SL_HURT
  if (slHurtGone()) discard;
#endif
  // alpha-tested foliage casts its real shape (pines, fences)
  if (uMat.w >= 0.0 && uFlags.x > 0.5 && texture(uBase, vUV).a * uBaseColor.a < uMat.w) discard;
  oColor = vec4(1.0);
}
)GLSL";
// what is solid all over: its places alone
inline const char* kDepthSolidVS = R"GLSL(
layout(location = 0) in vec3 aPos;
#ifdef INSTMAT
layout(location = 9) in vec4 aRow0;
layout(location = 10) in vec4 aRow1;
layout(location = 11) in vec4 aRow2;
uniform vec3 uInstOrigin;
uniform mat4 uModel;
#else
uniform mat4 uModels[16];
#endif
void main() {
#ifdef INSTMAT
  vec4 p = vec4((uModel * vec4(aPos, 1.0)).xyz, 1.0);
  gl_Position = uViewProj * vec4(vec3(dot(aRow0, p), dot(aRow1, p), dot(aRow2, p)) + uInstOrigin, 1.0);
#else
  gl_Position = uViewProj * vec4((uModels[gl_InstanceID] * vec4(aPos, 1.0)).xyz, 1.0);
#endif
}
)GLSL";
inline const char* kDepthSolidFS = R"GLSL(
void main() {}
)GLSL";
// the alpha-tested foliage's depth prepass (main view): the same coverage the lit shader's alpha test and alpha to
// coverage give (the LOD dither, the sharpened alpha edge), depth only; the lit pass then runs with GL_EQUAL
inline const char* kPrepassFS = R"GLSL(
in vec2 vUV;
in vec3 vRel;
in vec2 vLodFade;
uniform sampler2D uBase;
uniform vec4 uMat;
uniform vec4 uFlags;
uniform vec4 uBaseColor;
in vec3 vObj;
flat in vec2 vLodHow;
out vec4 oColor;
void main() {
  if (slLodGone(vLodFade, vLodHow, vObj, ign(gl_FragCoord.xy))) discard;
  if (slClipped(vRel)) discard;
  // (boughs right at the lens dissolve: skiing through a tree they never fill the whole picture)
  float nd = length(vRel);
  vec4 bt = uFlags.x > 0.5 ? texture(uBase, vUV) : vec4(1.0);   // (one look-up for both)
  float over = nd - slBoughEnd(vUV, bt.rgb), left = over / max(fwidth(over), 1e-4) + 0.5;
#ifdef SL_A2C
  if (left < 0.02) discard;
#else
  if (left < 0.5) discard;
#endif
  float al = 1.0;
  if (uMat.w >= 0.0) {
    float ba = uBaseColor.a * bt.a;
    float a = (ba - uMat.w) / max(fwidth(ba), 1e-4) + 0.5;
#ifdef SL_A2C
    if (a < 0.02) discard;
    al = clamp(a, 0.0, 1.0);
#else
    if (a < 0.5) discard;
#endif
  }
#ifdef SL_A2C
  if (left < 1.0) { al *= left; if (al < 0.02) discard; }
#endif
  oColor = vec4(1.0, 1.0, 1.0, al);
}
)GLSL";
inline const char* kDepthTerrainFS = R"GLSL(
out vec4 oColor;
void main() { oColor = vec4(1.0); }
)GLSL";

// ---------------------------------------------------------------- HUD text / quads (pixel coordinates)
inline const char* kHudVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
uniform vec2 uScreen;
out vec4 vColor;
void main() {
  vColor = aColor;
  gl_Position = vec4(aPos / uScreen * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0);
}
)GLSL";
inline const char* kHudFS = R"GLSL(
in vec4 vColor;
out vec4 oColor;
void main() { oColor = vColor; }
)GLSL";

// full-screen triangle (post passes, sky)
inline const char* kFullscreenVS = R"GLSL(
out vec2 vNdc;
void main() {
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
  vNdc = p;
  gl_Position = vec4(p, 1.0, 1.0);
}
)GLSL";

} // namespace sl::shaders

#include "engine/shaders_terrain.h"
#include "engine/shaders_sky.h"
#include "engine/shaders_post.h"
#include "engine/shaders_fx.h"

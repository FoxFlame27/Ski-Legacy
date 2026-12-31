// Graphics presets (engine/quality.js: the web game's seven SETTINGS presets, one table for what every system may
// cost), plus 'switch': the Nintendo Switch budget.
//
// The 'switch' preset is modelled on the console: 1280x720 handheld / 1920x1080 docked, ~4 GB of unified RAM (about
// 3.2 GB for a game), a Maxwell GPU (256 CUDA cores, 307-384 MHz handheld / 768 MHz docked: ~0.2-0.4 TFLOPS FP32) and
// four A57 cores at ~1 GHz. Target 30 fps. So: textures capped at 512, one 1024 shadow map over a short range with
// single-tap PCF, shorter tree / prop / vehicle LOD distances and draw distance, half the townsfolk and traffic,
// simplified shaders (SL_LOW: no normal maps past 30 m, four point lights, no sun glints), no MSAA / AO / shafts,
// a small trail map, dynamic resolution between 60 % and 100 % of the output.
//
// The heavy look lives in High / Ultra (quality.fx 2, 4; the web game's 3 is gone): cascaded shadows (3-4, up
// to 4096 px each), MSAA 4x / 8x with alpha to coverage (from Balanced up, with a contrast-adaptive sharpen instead
// of FXAA: no blur), GTAO, sun shafts, the 2048 px snow / rock detail maps, a 2048-3072 px snow trail map, PBR
// Neutral tone mapping on High and up, the ray-marched cloud layer at full steps, farther forests (impostors to
// 2-3 km), maximum anisotropic filtering.
#pragma once
#include "engine/gpu_class.h"
#include "engine/renderer.h"
#include <cmath>
#include <cstdlib>
#include <string>

namespace sl {
struct Quality {
  std::string name = "balanced";
  float terrainLodK = 1.6f;   // terrain node splits while closer than size * lodK (JS: 1.15 / 1.6 / 2.2 / 2.9 / 3.3 / 3.8)
  int shadowSize = 2048;      // per cascade
  float shadowRange = 80;     // m: where the sun's shadows end (one cascade: half extent of the box round the player)
  int cascades = 1;
  float treeNear = 40, treeMid = 150, treeFar = 600;  // full mesh / 20 % / 2 % LOD distances
  float treeLod3 = 0;         // the far trees' coarser clustering from here (m; 0: none)
  float treeCast = 174;       // the trees within this throw shadows (m)
  float renderScale = 1.0f;
  int maxTexture = 2048;      // texture size cap (box-downsampled at load)
  float lodScale = 1.0f;      // props / vehicles / people / course meshes: LOD and cull distances x this
  float farZ = 30000;         // camera far plane (m)
  float npcScale = 1.0f;      // townsfolk, skiers, traffic x this
  int maxLights = 16;         // point / spot lights per frame (lamps, headlights)
  bool lowShaders = false;    // SL_LOW shader variant
  bool dynamicRes = false;    // render scale follows the frame time (30 fps target)
  int maxPeople = 48;         // people drawn per frame
  bool compressTextures = false;   // BC1 / BC3 block compression at load (1/8 - 1/4 of the memory)
  int textureScale = 1;            // the models' colour-map size budgets x this (sharper base colour; needs the compression)
  int triangleBudget = 0;          // mesh LOD bias: a model over this many triangles is simplified to it (0: none)
  // quality.js npcs: the resort's skiers and walkers (npcs.js), the distance within which their rigs pose every frame
  int npcSkiers = 22, npcWalkers = 9;
  float animNear = 90;
  // the look (renderer)
  int fx = 1;                 // quality.fx realism tier 0..4
  int terrainDetail = 1;      // terrain.js TERRAIN_DETAIL
  int msaa = 1;
  int ao = 0, aoDirs = 2, aoSteps = 6;
  bool shafts = false, fxaa = false;   // (FXAA: off on every preset, its subpixel pass smears textures; SKI_LEGACY_GFX=fxaa turns it on)
  float sharpen = 0.15f;
  int toneMap = 0;            // 0 ACES filmic, 1 PBR Neutral
  int grade = 2;
  int detailTex = 1024;       // baked snow / rock detail maps (px, 0: none)
  int trailSize = 1024;       // snow trail map (px, 0: none)
  float trailRange = 96;      // m across
  int envSize = 256;
  float aniso = 8;            // anisotropic filtering of the models' textures (16: the GPU's maximum)
  float impostorR = 2600;     // far forest impostors out to (m): thinned with the distance to fit maxImpostors
  int maxImpostors = 30000;
  float sprayScale = 1;       // spray particles x this
  float rockR = 230;          // the mountains' rocks drawn within (m; crags and outcrops twice that): quality.js veg.rockR
  int clouds = 300;           // quality.js clouds: cumulus cards a frame (super 60, performance 150, balanced 300, high+ 420)
  bool liveWindows = false;   // the rooms' windows show the world live (High and up); below: a misty, frosted pane
  bool pcss = false;          // contact-hardening soft sun shadows (Ultra and up)

  /// the web game's names (quality.js QUALITY_ORDER) and the old native ones onto the presets here
  static std::string normalize(const std::string& n) {
    if (n == "low") return "performance";
    if (n == "medium") return "balanced";
    if (n == "switch" || n == "super" || n == "performance" || n == "balanced" || n == "high" || n == "ultra") return n;
    if (n == "superultra") return "ultra";   // (there was one above it until Dec 31 2026)
    return "auto";
  }
  /// first launch: Balanced (a fanless MacBook Air ran High at a crawl), Performance on the older chips inside the
  /// processor; the settings offer more. The resolution follows the machine on every preset (engine/dynres.h)
  static std::string platformDefault() { return start(); }
  static std::string& start() { static std::string s = "balanced"; return s; }
  static void forGpu(GpuClass g) { start() = g == GpuClass::Small ? "performance" : "balanced"; }
  /// the 3D's resolution: how small it may get when the chip can't follow (x the screen's size, each way) ...
  double leastScale() const { return name == "high" ? 0.55 : name == "ultra" ? 0.66 : 0.5; }   // (it is there for the seconds a view is hard: a change costs nothing)
  /// ... and the first guess for a screen of this many pixels, by the chip's class
  double firstScale(GpuClass g, double pixels) const {
    const double mp = g == GpuClass::Small ? 1.0 : g == GpuClass::Modest ? 2.6 : g == GpuClass::Good ? 4.6 : 1e9;
    const double k = name == "super" ? 1.7 : name == "performance" ? 1.4 : name == "balanced" ? 1.0 : name == "high" ? 0.75 : 0.55;
    return std::clamp(std::sqrt(mp * k * 1e6 / std::max(1.0, pixels)), leastScale(), 1.0);
  }
  static Quality preset(const std::string& web) {
    Quality q;
    std::string n = normalize(web);
    if (n == "auto") n = platformDefault();
    q.name = n;
    if (n == "super" || n == "performance") {
      q.terrainLodK = 1.15f; q.shadowSize = 1024; q.shadowRange = 60; q.treeNear = 25; q.treeMid = 85; q.treeFar = 210; q.renderScale = n == "super" ? 0.75f : 1.0f;   // (Performance: the full resolution: the user found 0.85 x the pixel budget blurry)
      q.maxTexture = 1024; q.lodScale = 0.75f; q.farZ = 20000; q.npcScale = 0.75f; q.maxLights = 12; q.maxPeople = 36;
      q.fx = 0; q.terrainDetail = 0; q.msaa = 2; q.sharpen = 0.25f; q.detailTex = 0; q.trailSize = 512; q.trailRange = 64; q.envSize = 128; q.aniso = n == "super" ? 4.f : 8.f;
      // (no FXAA: MSAA 2x for the edges; the reduced 3D resolution is upscaled with Catmull-Rom + a contrast-adaptive sharpen)
      q.impostorR = 1900; q.maxImpostors = 26000; q.sprayScale = 0.5f;
    } else if (n == "high") {
      // (Dec 31 2026: a race drew 11 - 15 million triangles a picture here, two thirds of them trees a hand high on the
      // screen and smaller. Every tree is still there as far out as before: from 280 m on as a picture of itself)
      q.terrainLodK = 2.3f; q.shadowSize = 2048; q.shadowRange = 320; q.cascades = 3; q.treeNear = 42; q.treeMid = 135; q.treeFar = 285; q.lodScale = 1.25f;
      q.fx = 2; q.terrainDetail = 2; q.msaa = 4; q.ao = 1; q.aoDirs = 2; q.aoSteps = 6; q.shafts = true; q.fxaa = false; q.sharpen = 0.3f;
      q.toneMap = 1;   // (PBR Neutral as Ultra: sunlit snow white with its detail, no ACES hue skew; costs the same)
      q.detailTex = 2048; q.trailSize = 2048; q.trailRange = 128; q.aniso = 16; q.impostorR = 3000; q.maxImpostors = 90000;
    } else if (n == "ultra") {
      // (Dec 31 2026, the user: "all graphics settings should be playable without a gpu, remove super ultra, and make sure ultra is
      // made for gpu": the top one, for a computer with a graphics card of its own; the best of the two there were)
      q.terrainLodK = 3.6f; q.shadowSize = 4096; q.shadowRange = 560; q.cascades = 4; q.treeNear = 110; q.treeMid = 380; q.treeFar = 1400; q.lodScale = 1.75f; q.maxPeople = 72;
      q.fx = 4; q.terrainDetail = 2; q.msaa = 8; q.ao = 2; q.aoDirs = 4; q.aoSteps = 10; q.shafts = true; q.fxaa = false; q.sharpen = 0.3f; q.toneMap = 2;   // (2: Neutral with a long shoulder: the snow keeps its relief)
      q.detailTex = 2048; q.trailSize = 3072; q.trailRange = 150; q.envSize = 512; q.aniso = 16; q.impostorR = 3800; q.maxImpostors = 90000; q.sprayScale = 1.5f;
    } else if (n == "switch") {
      q.terrainLodK = 1.05f; q.shadowSize = 1024; q.shadowRange = 50; q.treeNear = 22; q.treeMid = 85; q.treeFar = 320; q.renderScale = 1.0f;
      q.maxTexture = 512; q.lodScale = 0.6f; q.farZ = 14000; q.npcScale = 0.5f; q.maxLights = 8; q.lowShaders = true; q.dynamicRes = true; q.maxPeople = 24; q.compressTextures = true; q.triangleBudget = 90000;
      q.fx = 0; q.terrainDetail = 0; q.fxaa = false; q.sharpen = 0; q.grade = 1; q.detailTex = 0; q.trailSize = 512; q.trailRange = 48; q.envSize = 64; q.aniso = 4;
      // (Dec 30 2026, the user's picture of the slope left of the Legacy Gondola: at 1200 m / 6000 its wood was not drawn and
      // the dark, streaky ground under it lay bare; a far tree is two triangles, all of them in one draw)
      q.impostorR = 1900; q.maxImpostors = 15000; q.sprayScale = 0.35f;
    } else {
      q.name = "balanced";
      q.terrainLodK = 1.95f; q.shadowSize = 2048; q.shadowRange = 160; q.cascades = 2; q.treeNear = 32; q.treeMid = 110; q.treeFar = 240; q.maxImpostors = 55000;
      // (sharp: MSAA 4x + alpha to coverage and a light contrast-adaptive sharpen instead of FXAA, which smeared every
      // texture; the GPU's maximum anisotropy)
      q.fx = 1; q.terrainDetail = 1; q.msaa = 4; q.fxaa = false; q.sharpen = 0.25f; q.detailTex = 1024; q.trailSize = 1024; q.trailRange = 96; q.aniso = 16;
    }
    // textures: block-compressed colour / roughness maps on every preset (1/8 - 1/4 of the memory); Balanced and up
    // spend it on colour maps at twice the models' budgets (the 2048 px originals instead of 1024 / 512 px copies)
    if (n != "switch") { q.compressTextures = true; q.textureScale = (n == "super" || n == "performance") ? 1 : 2; }
    q.rockR = n == "super" || n == "switch" ? 80.f : n == "performance" ? 150.f : n == "high" ? 300.f : n == "ultra" ? 380.f : 230.f;
    q.liveWindows = n == "high" || n == "ultra";
    q.pcss = n == "ultra";   // (contact-hardening soft shadows)
    // the far trees' coarser LOD from 1.4 x the mid distance (a tree there is a few dozen pixels tall at 1440p: the
    // 2,180-triangle LOD's micro-triangles were most of the forest's cost; side by side the forests look the same)
    q.treeLod3 = q.treeMid * 1.4f;
    q.treeCast = q.fx >= 3 ? q.treeMid * 1.6f : q.fx >= 1 ? q.treeMid * 1.16f : 30.f;
    q.clouds = n == "super" ? 60 : n == "performance" || n == "switch" ? 150 : n == "balanced" ? 300 : 420;
    // (the six web presets' own npcs rows; switch: performance's)
    if (n == "super") { q.npcSkiers = 6; q.npcWalkers = 3; q.animNear = 25; }
    else if (n == "performance" || n == "switch") { q.npcSkiers = 14; q.npcWalkers = 6; q.animNear = 45; }
    else if (n == "high") { q.npcSkiers = 30; q.npcWalkers = 12; q.animNear = 140; }
    else if (n == "ultra") { q.npcSkiers = 40; q.npcWalkers = 16; q.animNear = 200; }
    // (dev: SKI_LEGACY_TEXCAP=512 caps the models' textures and block-compresses them: look tests on a busy machine)
    if (const char* tc = std::getenv("SKI_LEGACY_TEXCAP")) { int c = std::atoi(tc); if (c >= 64) { q.maxTexture = c; q.compressTextures = true; } }
    return q;
  }
  void renderSettings(RenderSettings& rs) const {
    rs.shadowSize = shadowSize; rs.shadowRange = shadowRange; rs.cascades = cascades; rs.renderScale = renderScale;
    rs.lowShaders = lowShaders; rs.maxLights = maxLights; rs.fx = fx; rs.terrainDetail = terrainDetail; rs.msaa = msaa;
    rs.ao = ao; rs.aoDirs = aoDirs; rs.aoSteps = aoSteps; rs.shafts = shafts; rs.fxaa = fxaa; rs.sharpen = sharpen;
    rs.toneMap = toneMap; rs.grade = grade; rs.detailTex = detailTex; rs.trailSize = trailSize; rs.trailRange = trailRange; rs.envSize = envSize;
    rs.pcss = pcss;
  }
};
} // namespace sl

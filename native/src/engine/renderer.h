// Scene renderer on top of gfx::Device.
//   trails       the snow trail map (a camera-following toroidal height map the skis, boots, tracks and tyres press
//                into; world/snowtrails feeds it), faded over minutes
//   environment  the sky's radiance (sky.js ENV_FRAG) into a mip-mapped equirectangular map + its irradiance as
//                spherical harmonics (image-based lighting, refreshed with the time of day and the weather)
//   shadows      1-4 cascades fitted to the view (stable: bounding spheres, texel-snapped), one atlas, soft PCF
//   main pass    HDR (MSAA on the high presets, alpha to coverage on foliage): terrain (terrain.js's snow / rock +
//                high-res detail + trails), PBR meshes (static, skinned, instanced; pines, car paint, glass, the
//                Meshy detail layer), far forest impostors, the sky (sky.js + stars, moon, a ray-marched cumulus
//                layer), sorted transparent meshes; resolved, then soft lit particles (snow spray)
//   post         GTAO + sun shafts (reduced resolution, depth-aware), mip-chain bloom, PBR Neutral / ACES and the
//                broadcast grade (post.js), FXAA + contrast-adaptive sharpening, dither
//   HUD          text (stb_easy_font) and rectangles in pixels
// Everything is drawn camera-relative (the camera sits at the origin), so far from the village nothing jitters.
#pragma once
#include "core/math.h"
#include "engine/cloud_shapes.h"
#include "engine/model.h"
#include "gfx/gfx.h"
#include <string>
#include <array>
#include <vector>

namespace sl {

struct Camera {
  dvec3 pos{0};
  float yaw = 0, pitch = 0, roll = 0;   // yaw 0 looks toward +Z ... set via lookAt()
  mat3 basis{1};                        // columns: right, up, back (camera space)
  float fovY = 65, nearZ = 0.1f, farZ = 30000, aspect = 16.f / 9.f;
  void lookAt(const dvec3& eye, const dvec3& target, const vec3& up = vec3(0, 1, 0));
  mat4 view() const;                    // rotation only (camera-relative)
  mat4 proj() const;
  vec3 forward() const { return -basis[2]; }
};

struct Lighting {
  vec3 sunDir = glm::normalize(vec3(-0.35f, 0.42f, 0.84f));   // the key light: the sun, or the moon at night
  vec3 sunColor{1.0f, 0.93f, 0.82f};
  float sunIntensity = 6.0f;
  vec3 sky{0.26f, 0.42f, 0.78f}, ground{0.42f, 0.44f, 0.50f};   // (interiors: their ambient; outdoors the sky model's)
  vec3 fog{0.1633f, 0.4992f, 1.6117f};
  vec3 zenith{0.0313f, 0.0583f, 0.2011f}, mid{0.0417f, 0.3990f, 1.4235f}, horizon{0.3156f, 1.5195f, 5.2906f}, glow{0.4458f, 2.1394f, 6.6786f};
  float fogDensity = 0.000034f, fogFalloff = 0.00045f;
  float exposure = 0.72f;
  int toneMap = -1; // -1 the preset's, 0 ACES, 1 Neutral
  float night = 0;  // village.js nightUniform: 0 by day .. 1 at night (lamps, lit windows, signs)
  // the sky model (sky.js Environment.update) needs the sun itself and the weather; the defaults: a clear day
  vec3 trueSun{0};          // the sun's direction even at night (0: = sunDir)
  vec3 moonDir{0, -1, 0};
  float overcast = 0, snow = 0, mist = 0.1f, cloud = 0, snowCover = 0, wind = 0, icy = 0, frost = 0, clearAir = 0;
  float ambientScale = 1;   // tunnels: the sky light fades (railway.js)
  bool interior = false;    // inside a building: sky / ground above are the room's ambient, no sky IBL
  // (an interior) the web room's scene.environment, three's RoomEnvironment (a neutral grey studio) at its
  // environmentIntensity: the room's reflections and part of its diffuse light this neutral radiance (0: the room's
  // own warm light round you, ROOM_ENV of the ambient)
  float roomEnv = 0;
};

struct RenderSettings {
  int shadowSize = 2048;    // per cascade
  float shadowRange = 90;   // shadows end here (m; one cascade: half extent of the box round the focus)
  int cascades = 1;         // 1-4
  float renderScale = 1.0f; // 3D resolution scale (dynamic resolution on console)
  bool lowShaders = false;  // SL_LOW: single-tap shadows, no far normal maps, no glints
  int maxLights = 16;       // point / spot lights a frame (<= 16)
  int fx = 1;               // the web game's quality.fx realism tier (0..4)
  int terrainDetail = 1;    // terrain.js TERRAIN_DETAIL (0..2)
  int msaa = 1;             // samples
  int ao = 0;               // 0 off, 1 half resolution, 2 full
  int aoDirs = 2, aoSteps = 6;
  bool shafts = false;
  bool fxaa = true;
  float sharpen = 0.2f;
  int toneMap = 0;          // the preset's: 0 ACES, 1 PBR Neutral
  int grade = 2;
  int detailTex = 2048;     // the baked snow / rock maps (0: none)
  int trailSize = 1024;     // trail map texels (0: no trails)
  float trailRange = 96;    // m across
  int envSize = 256;
  float bloomRadius = 1.0f;
  bool pcss = false;        // contact-hardening soft sun shadows (needs fx >= 3)
};

/// a lamp's or a headlight's light: point (cosOuter < -1.5) or spot (dir, cones)
struct PointLight {
  dvec3 pos{0};
  vec3 color{1};            // linear rgb x intensity
  float range = 15;
  vec3 dir{0, -1, 0};
  float cosOuter = -2, cosInner = -2;
  /// light without a bright spot of it on a screen or a polished edge (the lamps in a car's headlining)
  void soft() { cosOuter = -2; cosInner = -4; }
  float first = 1;   // (> 1: before the others where only a few lamps are lit: those of the bus or train you sit in)
};
/// (SETTINGS: screen effects) the post pass's extras
struct ScreenFx { float vignette = 0, streaks = 0, flash = 0, hit = 0; };

/// A snow gun's plume (game/scenefx): the axis of the jet as 16 stations, the i-th at (i / 15)^2 of its level length:
/// centre, radius; the ground's height there, strength (1/m), age of the snow (s), speed (m/s). Marched as mist.
struct SnowPlume {
  dvec3 gun{0};
  vec2 dir{0, 1};        // level direction (x, z)
  float length = 30, seed = 0;
  double time = 0;       // the clock its structure runs on
  vec4 at[16], st[16];   // at: xyz from the gun, w radius; st: x the ground from the gun, y strength, z age, w speed
};

/// A depression pressed into the snow (world/snowtrails): kind 0 ski groove, 1 boot print, 6 a winter boot's sole, 7 a ski boot's (extra: the snow's softness, seed < 0: left), 2 snowmobile track,
/// 3 tyre, 4 a mound of thrown snow. Sizes in metres; along = distance along the track (keeps tread continuous).
struct TrailStamp {
  dvec2 pos{0};
  vec2 dir{0, 1};
  float halfAlong = 0.5f, halfAcross = 0.1f;
  uint8_t kind = 0;
  float strength = 1, along = 0, extra = 0.05f, seed = 0;
};
/// A soft lit particle (snow spray, powder): world position, size (m), albedo + opacity.
struct Particle { dvec3 pos{0}; float size = 0.2f; vec4 color{1}; float rot = 0, soft = 0.3f; float kind = 0, seed = 0; };   // kind 0: a powder puff, 1: a clump, 2: a snow gun's mist, 5: a spark, 6: a shard (game/crash_fx), 3: a lamp's glow (additive; color = radiance, a = strength)
/// the snowfall (the renderer's GPU flakes): amount 0..1, the air's accumulated drift and velocity, rain 0..1 (sleet), time
struct Snowfall { float amount = 0, rain = 0, time = 0; vec3 drift{0}, vel{0, -1, 0}; };

/// A batch of instances of one model (trees): per instance vec4(x, y, z, scale) + vec4(yaw, 0, 0, 0).
class InstanceBatch {
public:
  struct Inst { vec4 posScale; vec4 rot; };
  void init(gfx::Device& d, const Model& m, uint32_t capacity);
  void upload(gfx::Device& d, const std::vector<Inst>& inst);
  uint32_t count() const { return count_; }
  const Model* model() const { return model_; }
  const std::vector<gfx::VertexInput>& inputs() const { return inputs_; }
private:
  const Model* model_ = nullptr;
  gfx::Buffer buf_;
  std::vector<gfx::VertexInput> inputs_;  // per primitive (mesh order)
  uint32_t count_ = 0, capacity_ = 0;
};

/// Far forest impostors: per instance vec4(x, y, z, height) + vec4(column + seed, half width / height, fade start, fade length).
class ImpostorBatch {
public:
  struct Inst { vec4 a, b; };
  void init(gfx::Device& d, uint32_t capacity);
  void upload(gfx::Device& d, const std::vector<Inst>& inst);
  uint32_t count() const { return count_; }
  gfx::VertexInput input() const { return vi_; }
private:
  gfx::Buffer quad_, idx_, buf_;
  gfx::VertexInput vi_;
  uint32_t count_ = 0, capacity_ = 0;
};

/// Instances of one model with full 3x4 world matrices (props, lift towers, cabins): per instance three rows, the
/// translation relative to the batch origin (double precision on the CPU, camera-relative on the GPU).
class MatrixInstanceBatch {
public:
  struct Inst { vec4 r0, r1, r2, tint{1, 1, 1, 0}; };   // tint: paint / livery colour, a = 0: none
  void init(gfx::Device& d, const Model& m, uint32_t capacity);
  void upload(gfx::Device& d, const std::vector<Inst>& inst);
  /// frees its buffer and vertex inputs (init again to reuse it)
  void release(gfx::Device& d);
  uint32_t count() const { return count_; }
  const Model* model() const { return model_; }
  /// how many parts its model has, and the vertex input of part k (p: that part), made the first time it is drawn: a
  /// house in four levels and two shadow areas is a hundred and sixty of them, most never needed
  size_t parts() const { return inputs_.size(); }
  gfx::VertexInput input(gfx::Device& d, size_t k, const Primitive& p) const;
  /// (set by whoever fills it) how far off its nearest instance is; < 0: not known
  float off = -1;
  static Inst pack(const glm::dmat4& world, const dvec3& origin, const vec4& tint = vec4(1, 1, 1, 0));
  /// the biggest size : distance of its instances from a camera at -o (o: the batch's origin seen from the camera): Renderer::Item::span
  float nearness(const vec3& o) const;
  /// the same instances of its model's shadow shape (Model::shell)
  gfx::VertexInput shellInput(gfx::Device& d, const ShadowShell& s) const;
private:
  mutable gfx::VertexInput shell_;
  std::vector<vec4> at_;   // (the instances' places and sizes, for nearness; empty: none of its pictures comes and goes)
  float reach_ = 1;
  const Model* model_ = nullptr;
  gfx::Buffer buf_;
  mutable std::vector<gfx::VertexInput> inputs_;
  uint32_t count_ = 0, capacity_ = 0;
};

class Renderer {
public:
  /// What a race leaves on the snow round the camera (game/race_course): 1024 x 1024, R / G the sprayed blue lines and
  /// the worn snow at 0.2 m a texel, B / A the same at 0.8 m; centred on `at` (world x, z).
  struct RaceMap { gfx::Texture tex; dvec2 at{0}; bool on = false; } raceMap;
  /// (engine/tex_stream) told of every picture drawn and from how near; nullptr: none
  class TexStream* stream = nullptr;
  /// the game's own time (s; it stands still in a pause): the marks in the snow fill in by it
  double gameTime = 0;
  /// The scanned surfaces of the snow (RG powder's slope, BA wind crust's slope) and the cliffs (RG slope, B hollows,
  /// A brightness); set before init, freed by it. Without them the renderer bakes its own from noise.
  struct Surface { int w = 0, h = 0; std::vector<uint8_t> px; };
  Surface snowScan, cliffScan, woodsScan, treesScan;
  bool init(gfx::Device& dev, const RenderSettings& s);
  void resize(int w, int h);
  /// (SETTINGS) 3D resolution scale and the sun's shadows, live
  /// the 3D's size (x the screen's); free to change every frame up to topScale (beyond it the buffers are made anew)
  void setRenderScale(float s) { set_.renderScale = s; resize(w_, h_); }
  /// the largest it may take: its buffers are made for that
  void setTopScale(float s) { topScale_ = s; if (hdr_) resize(w_, h_); }
  float renderScale() const { return set_.renderScale; }
  bool shadowsOn = true;
  // SETTINGS: bloom; the screen effects; lights for this frame (call between beginFrame and endFrame)
  bool bloomOn = true;
  float bloomStrength = 0.13f, bloomThreshold = 3.0f;
  ScreenFx fx;
  void addLight(const PointLight& l) { lights_.push_back(l); }
  int lightsUsed() const { return lightsUsed_; }
  uint64_t triangles() const { return lastTris_; }
  int width() const { return w_; }
  int height() const { return h_; }
  gfx::Texture noiseTexture() const { return noise_; }
  gfx::Device& device() { return *dev_; }
  const RenderSettings& settings() const { return set_; }

  void beginFrame(const Camera& cam, const Lighting& light, const dvec3& shadowFocus);
  /// A model at world transform (origin + local matrix). pose: skinning (nullptr = rest).
  void submitModel(const Model& m, const dvec3& origin, const mat4& local, const Pose* pose, bool castShadow, int lod = 0, bool visible = true);
  /// visible: drawn in the main pass; cascade >= 0: casts into that shadow cascade only (a list culled to it)
  /// solid: no instance is in a LOD fade band this frame (the forests split them): drawn without the dither's discard,
  /// so the GPU's hidden-surface removal works for them
  void submitInstances(const InstanceBatch& b, const mat4& fit, int lod, bool castShadow, bool visible = true, int cascade = -1, bool solid = false);
  /// (world/scenery TreeHurt) trees somebody broke through: rot.y of each instance = 1 + its place in the list given to setHurt
  void submitHurt(const InstanceBatch& b, const mat4& fit, int lod, bool castShadow, bool visible, int cascade);
  void setHurt(const std::vector<mat4>& h) { hurt_ = h; hurt_.resize(24, mat4(0)); }
  /// Matrix instances (origin: the batch's origin the instance translations are relative to). matOverride: draw
  /// every primitive with this material instead (a prop's night glow).
  void submitInstances(const MatrixInstanceBatch& b, const dvec3& origin, int lod, bool castShadow, const Material* matOverride = nullptr, bool visible = true, int cascade = -1);
  void submitTerrain(gfx::VertexInput vi, uint32_t indexCount, const dvec3& origin, bool castShadow, bool visible = true,
                     const dvec3& bmin = dvec3(0), const dvec3& bmax = dvec3(0), uint32_t firstIndex = 0);
  /// the ground: `n` tiles of one buffer in one draw, their corners places in the world, `hi` a round place near the
  /// camera; cascade < 0: the lit picture, else cast into this shadow area
  /// the tunnel mouths near the camera, the nearest first (two count): behind them the day goes down (shaders.h slDay).
  /// `in`: the eye is in the tunnel they belong to; `light`: what is left deep inside. For every frame until set anew.
  struct Cave { dvec3 p; vec3 out; float half; bool low = false; };   // (out: x, z out of the tunnel, y its rise; low: under a flat roof with snow on it)
  /// what the houses' windows mirror: our own village photographed all round from up to three spots, a row by day and a row by
  /// night each (textures/street_mirror.webp, tools/street_mirror.py). spot: where it was taken, w: how far off the houses stand
  void setStreetMirror(gfx::Texture t, const std::array<vec4, 3>& spots) { street_ = t; streetAt_ = spots; }
  void setCaves(const std::vector<Cave>& c, bool in, const vec3& light) { caves_ = c; caveIn_ = in; caveLight_ = light; }
  /// push: (a shadow cascade's) moved this far (m) away from the light: a coarser grid than the one you see shades nothing beside it
  void submitLand(gfx::VertexInput vi, const gfx::Device::MultiDraw* d, uint32_t n, const dvec3& hi, int cascade, float push = 0);
  void submitImpostors(const ImpostorBatch& b, bool castShadow);
  /// the snow trails (world/snowtrails): stamps drawn into the trail map this frame, the map's centre
  void trailStamp(const TrailStamp& s) { if (set_.trailSize > 0) stamps_.push_back(s); }
  void trailFocus(const dvec3& p) { trailFocus_ = p; }
  /// (the valley mist) the ground's height round the camera: n x n samples (row z, column x) over `span` metres
  /// centred on `center` (world xz). world/groundmap keeps it up to date.
  void setGroundMap(const std::vector<float>& heights, int n, const dvec2& center, double span);
  bool wantsGroundMap() const { return bool(mist_); }
  bool trailsOn() const { return set_.trailSize > 0; }
  void addParticle(const Particle& p) { particles_.push_back(p); }
  void addPlume(const SnowPlume& p) { plumes_.push_back(p); }
  void setSnowfall(const Snowfall& s) { snowfall_ = s; }
  /// (Dec 31 2026: it snowed inside the bus) the cabin the camera is in: no snow falls within lo .. hi of its frame; off without
  void setDry() { dryOn_ = false; }
  void setDry(const glm::dmat4& frame, const vec3& lo, const vec3& hi) { dryOn_ = true; dryM_ = frame; dryLo_ = lo; dryHi_ = hi; }
  /// atmosphere.js's cloud scenery for this frame (world/clouds): the cumulus cards, the overcast deck, the height map
  void setClouds(const CloudFrame& f);
  int snowFlakes() const { return snowN_; }
  /// Frustum test of a world-space box (for the caller's culling).
  bool visible(const dvec3& bmin, const dvec3& bmax) const;
  /// Whether a world-space box can cast into the shadow map (overlaps one of the cascades).
  bool castsShadow(const dvec3& bmin, const dvec3& bmax) const;
  /// per-instance culling of the forests' lists (camera-relative sphere): in the view frustum; in shadow cascade c's box
  bool sphereVisible(const vec3& c, float r) const {
    for (const vec4& p : planes_) if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -r) return false;
    return true;
  }
  bool sphereInCascade(const vec3& c, float r, int k) const {
    if (k >= nCasc_) return false;
    const mat4& V = casc_[k].view;
    const float lx = V[0][0] * c.x + V[1][0] * c.y + V[2][0] * c.z + V[3][0], ly = V[0][1] * c.x + V[1][1] * c.y + V[2][1] * c.z + V[3][1];
    const float R = casc_[k].radius + r;
    return std::fabs(lx) <= R && std::fabs(ly) <= R;
  }
  /// can the shadow of what stands r round c (camera-relative) and h high fall on what cascade k shows? Its shape swept
  /// along the light, against the part of the view the cascade is for (its box reaches far beyond: under a low sun most
  /// of the forest behind it stood in there, and none of it threw a shadow you could see)
  bool shadeInCascade(const vec3& c, float r, float h, int k) const {
    if (!sphereInCascade(c, r, k)) return false;
    const vec3 e = shadeDir_ * std::min(400.f, h * shadeK_);
    for (int p = 0; p < 4; p++) {
      const vec4& q = planes_[p];
      if (q.x * c.x + q.y * c.y + q.z * c.z + q.w + std::max(0.f, q.x * e.x + q.y * e.y + q.z * e.z) < -r) return false;
    }
    const float z = glm::dot(shadeFwd_, c), dz = glm::dot(shadeFwd_, e);
    return z + std::min(0.f, dz) - r <= casc_[k].end * 1.03f && z + std::max(0.f, dz) + r >= 0;
  }
  /// (the same for a tile of the ground: a ridge may shade a valley far below it)
  bool groundInCascade(const dvec3& bmin, const dvec3& bmax, int k) const;
  /// (engine/lighten) how far a copy may stray for each metre it stands away: about a pixel of the 3D picture; lodPixels:
  /// how many (the preset's say: a little more on the light ones, less on the fine ones)
  float lodPixels = 1;
  float strayPerMetre() const { return lodTol_; }
  /// the size of a shadow cascade's texel (m)
  float cascadeTexel(int k) const { return casc_[std::clamp(k, 0, 3)].texel; }
  int shadowCascades() const { return inPortal_ ? std::min(nCasc_, 1) : nCasc_; }

  // HUD (pixels, origin top-left)
  void hudText(float x, float y, float scale, const vec4& color, const std::string& text);
  void hudRect(float x, float y, float w, float h, const vec4& color);
  static float hudTextWidth(const std::string& text, float scale);

  /// after the first whole picture (its lights and matrices are in place): every program made ready, `seconds` at a time, before
  /// the first picture is shown (gfx::Device::warm). warming(): not through yet
  bool warming() const { return warmDue_ && dev_ && dev_->frame > 0; }
  void warmUp(double seconds);
  double partMs[7] = {};   // (dev: hitchtest) lamps, trail map, sky light, shadows, scene, sky + clouds + snow, pictures brought in: ms of the last frame
  void endFrame();
  /// A second view in the same frame (the rooms' windows: game/window_view, the web game's liveportal.js): what was
  /// submitted since beginFrame is drawn as the world seen from that camera into the portal target (HDR, at
  /// portalScale of the 3D resolution, with its own depth and mist targets: between setPortalRect and endPortal the
  /// renderer works at that size; no AO, bloom or tone map: the frame it is shown in does those, once). The frame then
  /// starts over with beginFrame. A material of shading 9 shows the target by the pixel's place on the screen.
  void endPortal();
  gfx::Texture portalTexture() const { return portal_ ? dev_->renderTargetColor(portal_) : gfx::Texture{}; }
  /// what is submitted while this is on is drawn last in the main pass under an occlusion query (a room's windows):
  /// windowsSeen() says whether any pixel of it was on the screen a few frames ago (-1: no answer yet)
  bool occlusionTag = false;
  int windowsSeen() const { return occSeen_; }
  /// the portal picture's size against the 3D resolution (liveportal.js: 0.4 in the chalets and the ward;
  /// here 0.84 of a view 1.12 times as wide, WindowView, so 0.75 on the glass: at half the mountains' ridges and the
  /// roofs stair-stepped through it, and the pass is not bound by its pixels)
  float portalScale = 0.84f;
  /// the see-through models submitted while this is set are drawn in this order first (low to high), then by their
  /// distance: a polished floor over what stands mirrored under it, both before the glass above it
  int blendLayer = 0;
  /// the portal view leaves out what stands inside this box (the house you are in, seen from within): its centre, half
  /// extents and heading; until the next endPortal
  void setClipBox(const dvec3& centre, const vec3& half, double yaw) { clipC_ = centre; clipH_ = half; clipYaw_ = yaw; }
  /// the part of the screen the windows cover (NDC x0, y0, x1, y1), set before the portal's beginFrame: only what is
  /// seen through it is submitted and drawn; until the next endPortal
  void setPortalRect(const vec4& ndc) { portalRect_ = ndc; portalNext_ = true; }
  /// the camera the portal picture was drawn for (its view-projection, camera-relative, in the frame the windows are
  /// drawn in) and how far the eye has moved since: the glass shows the picture by direction (set before beginFrame)
  void setPortalView(const mat4& vp, const vec3& moved) { portalVP_ = vp; portalEye_ = moved; }
  /// A wall mirror (game/shop_mirror): a second view like a window's, with a picture of its own beside the windows' (both
  /// can be on the screen at once), `scale` of the 3D resolution. rect: the part of the picture the glass covers (NDC); then
  /// beginFrame with the camera behind the glass, what is to be seen in it, endPortal. A material of shading 9 and
  /// metallic -1 shows it (setMirrorView: that camera's view-projection, and from it to the frame's own camera)
  void beginMirror(const vec4& ndc, float scale);
  void setMirrorView(const mat4& vp, const vec3& toHere) { mirrorVP_ = vp; mirrorEye_ = toHere; }
  gfx::Texture mirrorTexture() const { return mirror_.pic ? dev_->renderTargetColor(mirror_.pic) : gfx::Texture{}; }
  /// shows the last frame again instead of drawing the scene (a screen transition covering a move: transition.js
  /// awaits the move behind its cover; here the old place stays on screen until it is covered)
  bool holdFrame = false;
  void readPixels(std::vector<uint8_t>& rgba) { dev_->readPixels(w_, h_, rgba); }
  uint32_t drawCalls() const { return lastDraws_; }
  const Camera& camera() const { return cam_; }
  const Lighting& lighting() const { return light_; }

private:
  struct Item {
    enum class Kind : uint8_t { Mesh, Instanced, InstMat, Terrain, Impostor } kind;
    gfx::VertexInput vi;
    uint32_t first = 0, count = 0, instances = 1;
    uint32_t sFirst = 0, sCount = 0;   // the shadow pass's (coarser) LOD
    const Material* mat = nullptr;
    const Model* src = nullptr;   // (the triangle log's: which model)
    const std::vector<mat4>* joints = nullptr;
    const vec4* cut = nullptr;   // (Pose::cut)
    bool skinned = false, shadow = false, main = true, occl = false;
    bool solid = false;         // (instanced trees) none of the instances is in a LOD fade band: no discard needed
    mat4 model{1};
    vec3 origin{0};
    vec4 sphere{0, 0, 0, -1};   // camera-relative bounds (w < 0: unknown) for the per-cascade culling
    int8_t cascade = -1;        // >= 0: cast into this cascade only (its instances were culled to it)
    int8_t layer = 0;           // (blendLayer)
    float height = 1;           // (pines) model height for the sway
    bool hurt = false;   // (submitHurt)
    float dist = 0;      // (roughly how far off: what is near is drawn first)
    uint32_t multi = 0, multiN = 0;   // (submitLand) its tiles in multi_
    vec3 hi{0};
    float span = -1;     // (Material::streamed) the metres its pictures' whole width covers : its distance; < 0: not known
  };
  void wantPictures(const Item& it, float share);
  void askPictures();
  float pxPerRad_ = 1000;     // (the screen's pixels a metre covers, a metre away)
  float lodTol_ = 0.001f;     // (strayPerMetre)
  struct Cascade { mat4 viewProj{1}, view{1}; float radius = 1, end = 1, texel = 1; vec4 rect{0, 0, 1, 1}; };
  vec3 shadeDir_{0, -1, 0}, shadeFwd_{0, 0, -1};   // (fitCascades) which way the shadows fall, where the view looks
  float shadeK_ = 1;                               // metres along the light a shadow may run for every metre of height
  bool boxInCascade(const vec3& mn, const vec3& mx, int k) const;
  bool boxShades(const vec3& mn, const vec3& mx, float len, float end) const;
  void drawItems(bool shadowPass, int cascade);
  /// one item, or `n` of the same part and material (Kind::Mesh, run[0] == &it) in one draw
  void drawItem(const Item& it, bool shadowPass, gfx::PipelineState& ps, gfx::Program& cur, const Item* const* run = nullptr, int n = 1);
  gfx::Program programOf(const Item& it, bool shadowPass) const;
  void drawShadows(int cascade);
  void drawOrder(bool shadowPass, gfx::PipelineState& ps, gfx::Program& cur);
  /// the order the frame's parts are drawn in: by program, then material (the nearest first), then part: what is the same
  /// follows each other, its settings are sent once, and the same part several times is one draw (DRAW_RUN)
  struct Order { uint64_t a, b; const Item* it; };
  static constexpr int DRAW_RUN = 16;
  std::vector<gfx::Device::MultiDraw> multi_;   // (submitLand)
  std::vector<Order> order_;
  struct MatSlot { const Material* m = nullptr; uint32_t seen = 0, no = 0; float dist = 0; };
  std::vector<MatSlot> matSlots_;
  uint32_t matSeen_ = 0;
  Material solidMat_;   // (what a shadow's shape carries: nothing of it is read)
  /// the alpha-tested instanced foliage (the forests): depth first, then lit with GL_EQUAL (prezFoliage)
  bool prezItem(const Item& it) const;
  void drawPrepass(const Item& it, gfx::PipelineState& ps, gfx::Program& cur);
  void setMaterial(const Material& m, bool pine, float height);
  void makeNoiseTexture();
  void makeSkyNoise();
  void makeDetailTexture();
  void bakeTextures();
  void computeSky(const Lighting& L, struct FrameBlock& fb);
  void fitCascades(const dvec3& focus);
  void envPass();
  void trailPass();
  void particlePass();
  void glarePass();
  // atmosphere.js's clouds: the baked noise and impostor atlas (two RGBA8 maps), the toroidal terrain map, the cards
  // and the overcast deck, drawn at the end of the main pass
  void bakeClouds();
  void cloudPass();
  bool noClouds_ = false;
  int dbgW_ = 0, dbgH_ = 0;   // (dev: SKI_LEGACY_GFX=res=2560x1440: the 3D drawn at this size whatever the window: profiling a display not attached)
  bool oldUp_ = false;   // (dev: SKI_LEGACY_GFX=oldup: the former upscale, to compare)
  bool dbgAoView_ = false;   // (dev: SKI_LEGACY_GFX=aoview: the AO term alone, grey)
  bool dbgNoRoomAo_ = false, dbgNoGrain_ = false, dbgNoPlank_ = false;   // (dev: SKI_LEGACY_GFX=noroomao,nograin,noplank)
  // the forests' depth prepass: their alpha-tested crowns (discard / alpha to coverage) defeated the GPU's hidden-
  // surface removal, every overlapping crown was shaded in full; SKI_LEGACY_GFX=noprez for A/B runs
  bool prez_ = true, dbgNoPine_ = false;
  bool terrainLast_ = false, dbgNoSolid_ = false;
  bool abOn_ = false, abB_ = false, abNoSolid_ = false, abTlast_ = false;   // (dev: SKI_LEGACY_GFX=ab=...)
  int abFrame_ = 0, abAniso_ = 0;
  std::string abDefs_;
  gfx::Program terrainB_{};          // (main pass: the terrain after the opaque meshes: the trees in front of it hide its pixels)
  std::string dbgMeshDefs_;          // (dev: SKI_LEGACY_GFX=mdbg=1: normals, 2: shadow, sun on it, mirror, 3: roughness, metal)
  std::string dbgTerrainDefs_;       // (dev: SKI_LEGACY_GFX=tdbg=A+B)
  gfx::Program cardP_, deckP_;
  gfx::RenderTarget cloudNoiseRT_, atlasRT_[2];
  gfx::Texture cloudTerrain_;
  gfx::Buffer cloudQuad_, cloudIdx_, cardBuf_;
  gfx::VertexInput cardVi_, deckVi_;
  std::vector<CloudCard> cards_;
  std::vector<vec4> cardData_;
  float deckCover_ = 0, deckH_ = 620, deckAbove_ = 1;
  bool deckLean_ = false;
  dvec2 deckDrift_{0};
  vec3 cSun_{0}, cSky_{0}, cGnd_{0};
  vec4 rays_[32]; float rayI_[32];
  vec3 glareCore_{0};
  void aoPass();
  // the ambient occlusion's level this frame: the preset's, or in a room (below High: no AO outdoors) a half-resolution
  // pass of its own: the corners, the floor under the racks and shelves, the gaps between the planks
  int aoLevel() const { return set_.ao > 0 ? set_.ao : light_.interior && !set_.lowShaders && !dbgNoRoomAo_ ? 1 : 0; }
  void ensureAo();
  size_t warmAt_ = 0; bool warmDue_ = true; double warmMs_ = 0;
  gfx::Program build(const char* name, const char* defines, const char* vs, const char* fs, bool lit, const char* extra = nullptr);
  bool inCascade(const Item& it, int c) const;

  gfx::Device* dev_ = nullptr;
  RenderSettings set_;
  int w_ = 1, h_ = 1, rw_ = 1, rh_ = 1;
  int tw_ = 1, th_ = 1, mtw_ = 1, mth_ = 1, atw_ = 1, ath_ = 1;   // the sizes of the 3D's buffers (rw_, mw_, aw_: the part in use)
  float topScale_ = 0;
  void fitPart();
  bool frameDrawn_ = false;   // the targets hold a finished frame (holdFrame)
  gfx::RenderTarget hdr_, msaa_, depthCopy_, shadow_, ldr_, small_, env_, envRoom_, aoRaw_, aoTex_, trail_, portal_;
  int pw_ = 0, ph_ = 0, portalIdle_ = 0;
  // (the portal's own small targets, swapped in for hdr_ / depthCopy_ / the mist's while its view is drawn)
  gfx::RenderTarget pDepth_, pMist_, pMist2_;
  int pBaseW_ = 0, pBaseH_ = 0, pmw_ = 0, pmh_ = 0, pScreenW_ = 0, pScreenH_ = 0, ptw_ = 1, pth_ = 1;
  bool portalNext_ = false, inPortal_ = false;
  // (the windows' occlusion queries: a ring of 4 frames; state 0 none drawn, 1 waiting for the GPU)
  int occFrame_ = 0, occSeen_ = -1, occState_[4] = {0, 0, 0, 0};
  void readOcclusion();
  void swapPortalTargets();
  // (the mirror's picture and its targets: in the windows' place while its view is drawn)
  struct PortalSet { gfx::RenderTarget pic, depth, mist, mist2; int w = 0, h = 0, bw = 0, bh = 0, mw = 0, mh = 0, idle = 0; float scale = 1; } mirror_;
  bool inMirror_ = false;
  mat4 mirrorVP_{1};
  vec3 mirrorEye_{0};
  void swapMirrorSet();
  void freePortal();
  vec4 portalRect_{-1, -1, 1, 1};
  mat4 portalVP_{1};
  vec3 portalEye_{0};
  dvec3 clipC_{0}; vec3 clipH_{0}; double clipYaw_ = 0;
  void scenePasses(bool portal);
  std::vector<gfx::RenderTarget> bloom_;
  std::vector<std::pair<int, int>> bloomSize_, bloomFull_;   // (in use; of the buffers)
  int aw_ = 1, ah_ = 1, atlasW_ = 1, atlasH_ = 1;
  gfx::Texture street_{};
  std::array<vec4, 3> streetAt_{};
  std::vector<Cave> caves_;
  bool caveIn_ = false;
  vec3 caveLight_{0};
  gfx::Buffer frameUbo_, shadowUbo_[4], hudVbo_, lightsUbo_, cellsUbo_, stampVbo_, stampQuad_, stampIdx_, partVbo_;
  gfx::VertexInput stampVi_, partVi_;
  gfx::Program glare_, bloomDown_, bloomUp_, ao_, aoBlur_, final_, fxaa_, upscale_, crisp_, env_p_, stamp_, trailFade_, particle_, impostor_, depthImp_;
  std::vector<PointLight> lights_;
  std::vector<TrailStamp> stamps_;
  // the trail map's centimetre-fine twin round you: rebuilt from the list of marks when it moves on, so they stay
  struct FineMark { TrailStamp s; double t; };
  gfx::RenderTarget fine_;
  int fineN_ = 0; double fineRange_ = 12;
  std::vector<FineMark> marks_; size_t markAt_ = 0;
  dvec2 fineCenter_{1e18}; double fineBuilt_ = -1e9, fadeClock_ = 0, fadeWas_ = -1;
  void trailFine();
  std::vector<Particle> particles_;
  dvec3 trailFocus_{0};
  dvec2 trailCenter_{1e18};
  double trailFadeT_ = 0;
  int lightsUsed_ = 0;
  uint64_t lastTris_ = 0;
  void uploadLights();
  void bloomPass();
  gfx::VertexInput hudVi_, emptyVi_;
  gfx::Program mesh_, meshOpq_, meshSkin_, meshInst_, meshPine_, meshInstEq_, preInst_, meshInstMOpq_, meshInstM_, meshHouse_, terrain_, depthMesh_, depthSkin_, depthInst_, depthInstM_, depthSolid_, depthSolidM_, depthPineOpq_, depthTerrain_, sky_, hud_;
  bool snowScan_ = false;
  bool rockLite_ = false;   // (no detail maps, but the small cliff picture: rock faces with real stone on the light presets)
  gfx::Texture noise_, white_, flatN_, skyNoise_, detail_, snowTex_, rockTex_, blackTex_, tracksTex_, woodsTex_, treesTex_;
  void bakeTracks();
  gfx::RenderTarget snowRT_, rockRT_;
  // the valley mist: half-resolution target, the ground height map (R16F, mip-mapped)
  gfx::Program mist_, mistUp_, mistBlur_, plume_, pineHurt_, depthHurt_;
  std::vector<mat4> hurt_;
  gfx::Texture volNoise_;             // (white noise for value noise in space: kPlumeFS)
  std::vector<SnowPlume> plumes_;
  void plumePass();
  gfx::RenderTarget mistRT_, mistRT2_;
  gfx::Texture groundTex_;
  vec4 groundMap_{0}, mistP_{0}, mistP2_{0};
  int mw_ = 0, mh_ = 0;
  void mistPass();
  // the snowfall: one instanced draw of seeded quads
  gfx::Program snow_;
  gfx::Buffer snowSeeds_;
  gfx::VertexInput snowVi_;
  int snowN_ = 0, crystalN_ = 0;
  Snowfall snowfall_;
  bool dryOn_ = false;
  glm::dmat4 dryM_{1};
  vec3 dryLo_{0}, dryHi_{0};
  void snowPass();
  std::vector<Item> items_;
  std::vector<const Item*> blend_;
  std::vector<float> hudVerts_;
  Camera cam_;
  Lighting light_;
  mat4 viewProj_{1};
  Cascade casc_[4];
  int nCasc_ = 1;
  vec4 planes_[6];
  uint32_t lastDraws_ = 0;
  const Material* lastMat_ = nullptr;   // (drawItem: the material the draw before set, skipped when the next one's is the same)
  bool lastPine_ = false;
  float lastHeight_ = 0;
  double time_ = 0, lastClock_ = -1, windPhase_ = 0, frameClockDt_ = 0;
  dvec2 mistDrift_{0};
  bool noMist_ = false;
  vec3 envZenith_{0}, envHorizon_{0}, envSun_{0}, envGlow_{0}, roomEnvZ_{0}, roomEnvH_{0};   // (roomEnv: an interior's own reflection)
  vec2 sunUV_{0};
  float shaftsK_ = 0;
  vec3 sunCol_{0};
};

} // namespace sl

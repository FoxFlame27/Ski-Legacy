#include "world/scenery.h"
#include <cstdlib>
#include <cstring>
#include "core/assets_path.h"
#include "core/jobs.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "platform/platform.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <thread>
#include <chrono>
#include <algorithm>

namespace sl {

// the mountain's trees, grown by tools/trees/make_trees.py: the crown's radius / height, how far out its boughs stop you
// (reach: how far out the drawn boughs hang from the foot to 0.3 of the height, measured on the models)
struct TreeKind { const char* model; double r, crown, reach; };
static const TreeKind TREES[Scenery::TREE_KINDS] = {
  {"trees/spruce_a", 0.185, 0.115, 0.275}, {"trees/spruce_b", 0.140, 0.09, 0.182}, {"trees/fir", 0.225, 0.135, 0.335}, {"trees/laden", 0.165, 0.10, 0.228}, {"trees/young", 0.33, 0.18, 0.325}};

// (far_trees.webp: half the width of each column's picture, of the tree's height; the sixth: a clump of three or four)
static const float FAR_HALF[Scenery::TREE_KINDS + 1] = {0.385f, 0.340f, 0.521f, 0.358f, 0.548f, 0.520f};

// ---- the rocks (boulders.js ROCKS, vegetation.js rockSpot / placeRock)
// the models' proportions (unit width = the longest horizontal side, base at y = 0): h height / width, d depth / width,
// sy the placement's vertical scale, albedo the texture's brightness evened out
struct RockKind { const char* model; double h, d, sy; float albedo; };
static const RockKind ROCKS[5] = {
  // (scanned stones, CC0 from Poly Haven, fitted by tools/rocks: all evened to the same grey)
  {"rocks/granite_boulder", 0.754, 0.990, 1, 1.15f}, {"rocks/limestone_block", 0.481, 0.783, 1.15, 1.15f},
  {"rocks/gneiss_slab", 0.349, 0.489, 1, 1.15f}, {"rocks/crag_spire", 1.067, 0.805, 1.25, 1.15f}, {"rocks/scree_pile", 0.338, 0.880, 1, 1.15f},
};
enum { R_GRANITE = 0, R_LIMESTONE, R_SLAB, R_CRAG, R_SCREE };
static const double VILLAGE_CLEAR = 160, BIG_ROCK = 2.6, LOW_ROCK = 0.55, BIG_FAR = 4;
static const double PI_D = 3.14159265358979323846;

Scenery::Scenery(gfx::Device& dev, World& world, JobSystem& jobs, AssetManager& assets, const VegetationSettings& vs)
  : dev_(dev), world_(world), jobs_(jobs), assets_(assets), vs_(vs), alive_(std::make_shared<int>(1)) {
  ModelLoadOptions o;
  // (the models bring their four levels: ~6,500 triangles, ~2,000, ~700 and 200)
  o.maxTextureSize = 2048;
  for (int t = 0; t < TREE_KINDS; t++) {
    treeModel_[t] = assets_.model(TREES[t].model, o);
    if (!treeModel_[t]) continue;
    treeFit_[t] = mat4(1);   // (1 tall, the snow's surface at 0, the trunk a little below it)
    // vegetation.js pineMaterial: needle colour from the texture's luminance (NEEDLE_LUM), snow, sway, translucency
    for (auto* mats : {&treeModel_[t]->materials, &treeModel_[t]->lodMaterials})
      for (Material& m : *mats) {
        m.shading = 1;
        m.lumNorm = 1.f / 0.08f;
        m.emissive = vec3(0); m.emissiveTex = {};
        m.metallic = 0;
      }
    for (int l = 0; l < TREE_LODS; l++) {
      batches_[t][l].init(dev_, *treeModel_[t], l >= 2 ? 24000 : l == 1 ? 16000 : 4000);
      fadeBatch_[t][l].init(dev_, *treeModel_[t], l >= 2 ? 12000 : l == 1 ? 6000 : 2000);
      for (int k = 0; k < std::clamp(vs_.treeCascades, 1, 4); k++) shadowBatch_[t][l][k].init(dev_, *treeModel_[t], l >= 2 ? 24000 : l == 1 ? 16000 : 4000);
    }
  }
  if (vs_.impostorR > vs_.farR) for (ImpostorBatch& b : impostors_) b.init(dev_, uint32_t(std::max(1000, vs_.maxImpostors)));
  // the rocks: scanned stones with meshoptimizer LODs, snow-on-top rock shading (renderer: shading 4)
  ModelLoadOptions ro;
  ro.lodRatios = {0.25f, 0.08f};
  ro.maxTextureSize = 1024;
  for (int v = 0; v < ROCK_KINDS; v++) {
    rockModel_[v] = assets_.model(ROCKS[v].model, ro);
    if (!rockModel_[v]) continue;
    const Model& m = *rockModel_[v];
    vec3 dim = m.bmax - m.bmin;
    // boulders.js rockGeometry: unit width, centred, base at 0, the long side along x
    rockFit_[v] = (dim.z > dim.x ? glm::rotate(mat4(1), float(PI_D / 2), vec3(0, 1, 0)) : mat4(1)) * m.fitTransform(1.f, 3);
    for (Material& mt : rockModel_[v]->materials) {
      mt.shading = 4;
      mt.metallic = 0;
      mt.baseColor = vec4(vec3(mt.baseColor) * ROCKS[v].albedo, mt.baseColor.w);
      mt.emissive = vec3(0); mt.emissiveTex = {};
    }
    for (int l = 0; l < 3; l++) {
      rockBatch_[v][l].init(dev_, *rockModel_[v], l == 0 ? 300 : 1500);
      rockVis_[v][l].init(dev_, *rockModel_[v], l == 0 ? 300 : 1500);
      for (int k = 0; k < 2; k++) rockSh_[v][l][k].init(dev_, *rockModel_[v], l == 0 ? 300 : 1500);
    }
  }
}

Scenery::~Scenery() {
  *alive_ = 0;
  while (jobs_.pending() > 0) std::this_thread::yield();
}

static void rockSpot(const World& world_, const Scenery::RailBedFn& railBed, int gx, int gz, double x, double z, double h,
                     double hx, double hz, double slope, double f, double rr, std::vector<Rock>& out);

// vegetation.js genCell (trees and rocks; `rocks` false: the trees only, for the far forest's impostors)
void Scenery::genCell(const World& wd, const RailBedFn& rb, int64_t cx, int64_t cz, Cell& out, bool rocks) {
  double x0 = double(cx) * CELL, z0 = double(cz) * CELL;
  int gx0 = int(std::floor(x0 / SPACING)), gx1 = int(std::floor((x0 + CELL) / SPACING));
  int gz0 = int(std::floor(z0 / SPACING)), gz1 = int(std::floor((z0 + CELL) / SPACING));
  for (int gz = gz0; gz < gz1; gz++)
    for (int gx = gx0; gx < gx1; gx++) {
      double r1 = hash2(gx, gz, 1), r2 = hash2(gx, gz, 2), r3 = hash2(gx, gz, 3);
      double x = (gx + r1) * SPACING, z = (gz + r2) * SPACING;
      double h = wd.height(x, z);
      if (wd.inTunnel && wd.inTunnel(x, z, h)) continue;
      double hx = wd.height(x + 1, z) - h, hz = wd.height(x, z + 1) - h;
      double slope = std::hypot(hx, hz);
      double f = wd.forest(x, z, h, slope);
      double rr = hash2(gx, gz, 5);
      const double r6 = hash2(gx, gz, 6);
      // (the free forest; along the runs, where it is thin, the belts the pistes are cut through)
      bool tree = r3 < f * 0.85;
      CorridorHit c;
      if (tree || r3 < 0.82) c = wd.corridorAt(x, z);
      if (!tree && r3 < 0.82) { const double g = wd.groves(x, z, h, slope, c); if (r3 < g * 0.85) { tree = !wd.groveFree || wd.groveFree(x, z); f = std::max(f, g * 0.6); } }
      if (tree) {
        double tallest = 1e9;
        const double room = !wd.ownLayers || c.kind != CorridorKind::Lift || !c.any || c.d >= 4 ? std::nan("") : wd.underLift ? wd.underLift(x, z) : c.d < 0.6 + r1 * 2 ? 0 : 1e9;
        if (!std::isnan(room)) {   // (under the cabins: as tall as they leave room for)
          tallest = room;
          if (tallest < 1.6) continue;
        } else if (c.d < 2.4 + r1 * 3) continue;   // (the wood stands right at the run's edge; a road, a car park, a plot: clear)
        if (wd.nearPad(x, z) || (wd.ownLayers && ((wd.groveFree && !wd.groveFree(x, z)) || wd.laneAt(x, z) < 2.4 + r1 * 3))) continue;
        const double lane = c.any && c.kind == CorridorKind::Piste && c.w > 8 && c.w < 14 && c.d < 14 ? 1.18 : 1;   // (tall ones beside a lane)
        const double s = std::min((7 + r1 * 9 + f * 5) * (0.78 + 0.34 * r6) * lane, tallest * (0.72 + 0.28 * r6)), k = hash2(gx, gz, 8) + (h > 520 ? 0.14 : 0);
        if (s < 3.6) {   // (a young one: its own shape)
          out.trees.push_back({float(x), float(h - 0.06 * s), float(z), float(s), float(r2 * 6.283), 0.06f, float(s * TREES[4].crown), 4});
          continue;
        }
        const uint8_t type = k < 0.32 ? 0 : k < 0.56 ? 1 : k < 0.80 ? 2 : 3;
        out.trees.push_back({float(x), float(h - 0.05), float(z), float(s), float(r2 * 6.283), float(0.13 + s * 0.011), float(std::max(0.6, s * TREES[type].crown)), type});
      } else if (wd.ownLayers && r6 > 0.52 && c.any && c.kind != CorridorKind::Lift && c.d > 2 && c.d < 34 && r3 < 0.82 && slope < 1) {
        // (the young ones at the wood's edge, half in the snow)
        const double g = std::max(f, wd.groves(x, z, h, slope, c));
        if (r6 > 1 - 0.48 * g && !wd.nearPad(x, z) && wd.laneAt(x, z) > 2 && (!wd.groveFree || wd.groveFree(x, z))) {
          const double s = 1.3 + 2.6 * hash2(gx, gz, 9);
          out.trees.push_back({float(x), float(h - 0.06 * s), float(z), float(s), float(r2 * 6.283), 0.06f, float(s * TREES[4].crown), 4});
        }
      } else if (wd.ownLayers && c.any && c.kind == CorridorKind::Lift && c.w > 6 && c.d > -c.w && c.d < 9 && r6 > 0.60 && slope < 1.1 && h < 1250) {
        // (under a lift the wood is kept short, not bare: knee- to man-high spruces, in clumps)
        const double clump = hash2(int(std::floor(x / 17)), int(std::floor(z / 17)), 21);
        if (r6 > 1.12 - 0.42 * clump && !(wd.underLift && std::isnan(wd.underLift(x, z))) && !wd.nearPad(x, z) && std::hypot(x, z) > VILLAGE_CLEAR && wd.laneAt(x, z) > 2 && (!wd.groveFree || wd.groveFree(x, z))) {
          const double s = 0.7 + (c.w > 8 ? 1.7 : 0.9) * hash2(gx, gz, 9);   // (lower under chairs: skis hang down there)
          out.trees.push_back({float(x), float(h - 0.06 * s), float(z), float(s), float(r2 * 6.283), 0.06f, float(s * TREES[4].crown), 4});
        }
      } else if (rr < 0.055 && rocks) {
        rockSpot(wd, rb, gx, gz, x, z, h, hx, hz, slope, f, rr, out.rocks);
      }
    }
}

// vegetation.js rockSpot's clear(): off the runs / lifts / roads (corridors), the pads, the village, the railways
static bool rockClearAt(const World& world_, const Scenery::RailBedFn& railBed, double x, double z, double size) {
  CorridorHit c = world_.corridorAt(x, z);
  return !(c.d < 3 + size * 0.6 || world_.laneAt(x, z) < 3 + size * 0.6 || world_.nearPad(x, z) || x * x + z * z < VILLAGE_CLEAR * VILLAGE_CLEAR || (railBed && railBed(x, z, size)));
}

// vegetation.js rockSpot: the rocks at a grid point that holds no tree (crags, outcrops, boulders, scree)
static void placeRock(std::vector<Rock>& out, int v, double x, double z, double h, double hx, double hz, double s, double yaw,
                      double follow, double sink, int gx, int gz, int k0 = 10);

static void rockSpot(const World& world_, const Scenery::RailBedFn& railBed, int gx, int gz, double x, double z, double h,
                     double hx, double hz, double slope, double f, double rr, std::vector<Rock>& out) {
  auto rockClear = [&](double px, double pz, double size) { return rockClearAt(world_, railBed, px, pz, size); };
  auto H = [&](int k) { return hash2(gx, gz, k); };
  const double contour = std::atan2(-hx, -hz) + (H(9) - 0.5) * 0.6;
  if (slope > 0.9) {
    // the steep faces: a crag standing out of the rock, or a big slab of bedrock breaking out of it
    if (rr >= 0.012) return;
    bool crag = H(7) < 0.6;
    double s = crag ? 3 + H(8) * 2.5 : 5 + H(8) * 3;
    if (rockClear(x, z, s)) placeRock(out, crag ? R_CRAG : R_SLAB, x, z, h, hx, hz, s, crag ? H(9) * PI_D * 2 : contour, 0.3, crag ? 0.25 : 0.4, gx, gz);
    return;
  }
  if (rr < 0.02 && slope > 0.3) {
    // ridges and convex shoulders: a slab along the contour or the top of a big boulder
    const double k = 12;
    double curv = h - (world_.height(x + k, z) + world_.height(x - k, z) + world_.height(x, z + k) + world_.height(x, z - k)) / 4;
    if (curv > 1.5) {
      bool slab = H(7) < 0.6;
      double s = slab ? 5 + H(8) * 3 : 3.5 + H(8) * 2;
      if (rockClear(x, z, s)) placeRock(out, slab ? R_SLAB : R_GRANITE, x, z, h, hx, hz, s, slab ? contour : H(9) * PI_D * 2, 0.6, slab ? 0.35 : 0.4, gx, gz);
      return;
    }
  }
  if (rr < (f > 0.04 ? 0.01 : slope > 0.45 ? 0.006 : 0.002)) {
    bool slab = slope < 0.35 && H(7) < 0.35;
    int v = slab ? R_SLAB : H(7) < 0.68 ? R_GRANITE : R_LIMESTONE;
    double s = slab ? 2.5 + H(8) * 2.5 : 1 + H(8) * H(8) * 2.6;
    if (rockClear(x, z, s)) placeRock(out, v, x, z, h, hx, hz, s, slab ? contour : H(9) * PI_D * 2, 0.65, 0.2 + H(12) * 0.15, gx, gz);
    return;
  }
  if (rr >= 0.04 && slope > 0.12 && slope < 0.8) {
    double ux = hx / slope, uz = hz / slope, ax = x + ux * 15, az = z + uz * 15;
    double cliff = std::hypot(world_.height(ax + 2, az) - world_.height(ax - 2, az), world_.height(ax, az + 2) - world_.height(ax, az - 2)) / 4;
    if (cliff < 1.0) return;
    double s = 3 + H(8) * 2;
    if (!rockClear(x, z, s + 3)) return;
    placeRock(out, R_SCREE, x, z, h, hx, hz, s, H(9) * PI_D * 2, 0.85, 0.15, gx, gz);
    int n = 1 + int(std::floor(H(13) * 2));
    for (int i = 0; i < n; i++) {
      double ox = x + (H(20 + i) - 0.5) * 9, oz = z + (H(30 + i) - 0.5) * 9;
      double oh = world_.height(ox, oz), ohx = world_.height(ox + 1, oz) - oh, ohz = world_.height(ox, oz + 1) - oh;
      double os = 0.8 + H(40 + i) * 1.2;
      if (rockClear(ox, oz, os)) placeRock(out, H(50 + i) < 0.6 ? R_GRANITE : R_LIMESTONE, ox, oz, oh, ohx, ohz, os, H(60 + i) * PI_D * 2, 0.65, 0.25, gx, gz, 70 + i * 4);
    }
  }
}

// vegetation.js placeRock (three.js's Quaternion setFromUnitVectors / slerp / multiply and Matrix4.compose, in double)
static void placeRock(std::vector<Rock>& out, int v, double x, double z, double h, double hx, double hz, double s, double yaw,
                      double follow, double sink, int gx, int gz, int k0) {
  const RockKind& R = ROCKS[v];
  double nl = std::sqrt(hx * hx + 1 + hz * hz), nx = -hx / nl, ny = 1 / nl, nz = -hz / nl;
  // setFromUnitVectors((0, 1, 0), n): (cross, dot + 1), normalised
  double qx = nz, qy = 0, qz = -nx, qw = ny + 1;
  { double l = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw); qx /= l; qy /= l; qz /= l; qw /= l; }
  // slerp toward the identity by t = 1 - follow
  double t = 1 - follow;
  if (t == 1) { qx = qy = qz = 0; qw = 1; }
  else if (t != 0) {
    double cosHalf = qw;
    if (cosHalf < 0) { qx = -qx; qy = -qy; qz = -qz; qw = -qw; cosHalf = -cosHalf; }
    if (cosHalf < 1) {
      double sqrSin = 1 - cosHalf * cosHalf;
      if (sqrSin <= 2.220446049250313e-16) {
        double k = 1 - t;
        qw = k * qw + t; qx *= k; qy *= k; qz *= k;
        double l = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw); qx /= l; qy /= l; qz /= l; qw /= l;
      } else {
        double sinHalf = std::sqrt(sqrSin), half = std::atan2(sinHalf, cosHalf);
        double ra = std::sin((1 - t) * half) / sinHalf, rb = std::sin(t * half) / sinHalf;
        qw = qw * ra + rb; qx *= ra; qy *= ra; qz *= ra;
      }
    }
  }
  // multiply by the yaw about y: q * (0, sin(yaw / 2), 0, cos(yaw / 2))
  {
    double by = std::sin(yaw / 2), bw = std::cos(yaw / 2);
    double ax = qx, ay = qy, az = qz, aw = qw;
    qx = ax * bw - az * by;
    qy = ay * bw + aw * by;
    qz = az * bw + ax * by;
    qw = aw * bw - ay * by;
  }
  double sx = s, sy = s * (0.85 + hash2(gx, gz, k0) * 0.3) * R.sy, sz = s * (0.9 + hash2(gx, gz, k0 + 1) * 0.2);
  double Hh = R.h * sy, slope = std::hypot(hx, hz);
  double base = h - sink * Hh - slope * s * 0.45 * (1 - follow);
  // Matrix4.compose: the rotation's columns times the scale
  double x2 = qx + qx, y2 = qy + qy, z2 = qz + qz;
  double xx = qx * x2, xy = qx * y2, xz = qx * z2, yy = qy * y2, yz = qy * z2, zz = qz * z2, wx = qw * x2, wy = qw * y2, wz = qw * z2;
  Rock r{};
  r.m[0] = float((1 - (yy + zz)) * sx); r.m[1] = float((xy + wz) * sx); r.m[2] = float((xz - wy) * sx);
  r.m[3] = float((xy - wz) * sy); r.m[4] = float((1 - (xx + zz)) * sy); r.m[5] = float((yz + wx) * sy);
  r.m[6] = float((xz + wy) * sz); r.m[7] = float((yz - wx) * sz); r.m[8] = float((1 - (xx + yy)) * sz);
  double top = base + Hh, above = Hh * (1 - sink);   // (skied over or not: from the rock alone, as the JS)
  double S = above < LOW_ROCK ? std::min(s, 2.0) : std::max(s, BIG_ROCK);
  double d = R.d * (sz / s), y = top - 0.75 * S;
  bool elongated = d < 0.6;
  r.x = x; r.z = z; r.y = float(y); r.s = float(S); r.v = int8_t(v); r.base = float(base); r.w = float(s);
  r.r = float(elongated ? 0.5 * s * d * 0.95 : 0.5 * s * std::sqrt(d) * 0.9);
  r.gx = float(hx); r.gz = float(hz); r.gh = float(h);
  out.push_back(r);
  if (elongated) {
    double ax = std::cos(yaw), az = -std::sin(yaw), o = (0.5 - 0.5 * d) * s * 0.8;
    for (int k = -1; k <= 1; k += 2) {
      Rock c = r;
      c.x = x + ax * o * k; c.z = z + az * o * k; c.v = -1; c.r = float(0.5 * s * d * 0.9);
      out.push_back(c);
    }
  }
}

void Scenery::update(const dvec3& cam, bool force) {
  // queue the missing cells in range, nearest first
  int R = int(std::ceil(vs_.farR / CELL));
  int64_t pcx = int64_t(std::floor(cam.x / CELL)), pcz = int64_t(std::floor(cam.z / CELL));
  std::vector<std::pair<int, int64_t>> want;
  const bool moved = force || pcx != atX_ || pcz != atZ_;
  atX_ = pcx; atZ_ = pcz;
  if (moved || (more_ && int(queued_.size()) < jobs_.threads() * 4)) {
  more_ = false;
  for (int i = -R; i <= R; i++)
    for (int j = -R; j <= R; j++) {
      if ((i * i + j * j) * CELL * CELL > (vs_.farR + CELL) * (vs_.farR + CELL)) continue;
      int64_t k = key(pcx + i, pcz + j);
      if (cells_.count(k) || queued_.count(k)) continue;
      want.push_back({i * i + j * j, k});
    }
  std::sort(want.begin(), want.end());
  for (auto& [d, k] : want) {
    if (int(queued_.size()) >= jobs_.threads() * 8) { more_ = true; break; }
    queued_.insert(k);
    int64_t kx = k >> 32, kz = int64_t(int32_t(k & 0xffffffff));
    std::weak_ptr<int> alive = alive_;
    jobs_.push([this, k = k, kx, kz, alive] {
      if (alive.expired()) return;
      auto c = std::make_unique<Cell>();
      genCell(world_, railBed, kx, kz, *c, true);
      std::lock_guard<std::mutex> l(m_);
      done_.push_back({k, std::move(c)});
    });
  }
  }
  {
    std::lock_guard<std::mutex> l(m_);
    for (auto& [k, c] : done_) { cells_[k] = std::shared_ptr<const Cell>(std::move(c)); queued_.erase(k); dirty_ = true; }
    done_.clear();
  }
  // drop far cells
  if (moved) for (auto it = cells_.begin(); it != cells_.end();) {
    int64_t kx = it->first >> 32, kz = int64_t(int32_t(it->first & 0xffffffff));
    double dx = (kx + 0.5) * CELL - cam.x, dz = (kz + 0.5) * CELL - cam.z;
    if (dx * dx + dz * dz > (vs_.farR + 3 * CELL) * (vs_.farR + 3 * CELL)) it = cells_.erase(it);
    else ++it;
  }
  const auto now = std::chrono::steady_clock::now();
  if (nearWork_.valid() && nearWork_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { spare_ = nearWork_.get(); takeNear(*spare_); }
  const double gone = std::hypot(cam.x - lastBuild_.x, cam.z - lastBuild_.z);
  if (force || gone > 60) { builtAt_ = now; rebuildInstances(cam, true); }   // (somewhere else altogether: at once)
  else if (!nearWork_.valid() && ((dirty_ && (queued_.empty() || std::chrono::duration<double>(now - builtAt_).count() > 0.12)) || gone > 8)) { builtAt_ = now; rebuildInstances(cam, false); }
  if (vs_.impostorR > vs_.farR) updateFar(cam);
}

// the far forest: the same placement (genCell) out to impostorR, kept as positions only, drawn as impostors
void Scenery::updateFar(const dvec3& cam) {
  const double R = vs_.impostorR, R0 = std::max(0.0, double(vs_.farR) - 2 * CELL);
  int n = int(std::ceil(R / CELL));
  int64_t pcx = int64_t(std::floor(cam.x / CELL)), pcz = int64_t(std::floor(cam.z / CELL));
  std::vector<std::pair<int, int64_t>> want;
  const bool moved = pcx != farX_ || pcz != farZ_;
  farX_ = pcx; farZ_ = pcz;
  if (moved || (farMore_ && int(farQueued_.size()) < jobs_.threads() * 8)) {
  farMore_ = false;
  for (int i = -n; i <= n; i++)
    for (int j = -n; j <= n; j++) {
      double d2 = double(i * i + j * j) * CELL * CELL;
      if (d2 > (R + CELL) * (R + CELL) || d2 < R0 * R0) continue;
      int64_t k = key(pcx + i, pcz + j);
      if (far_.count(k) || farQueued_.count(k)) continue;
      want.push_back({i * i + j * j, k});
    }
  std::sort(want.begin(), want.end());
  for (auto& [d, k] : want) {
    if (int(farQueued_.size()) >= jobs_.threads() * 16) { farMore_ = true; break; }
    farQueued_.insert(k);
    int64_t kx = k >> 32, kz = int64_t(int32_t(k & 0xffffffff));
    std::weak_ptr<int> alive = alive_;
    jobs_.push([this, k = k, kx, kz, alive] {
      if (alive.expired()) return;
      Cell c;
      genCell(world_, railBed, kx, kz, c, false);
      auto f = std::make_unique<FarCell>();
      f->trees.reserve(c.trees.size());
      for (const Tree& t : c.trees) f->trees.push_back({t.x, t.y, t.z, t.s, t.type, float(hash2(int(t.x * 3), int(t.z * 3), 9))});
      std::lock_guard<std::mutex> l(m_);
      farDone_.push_back({k, std::move(f)});
    });
  }
  }
  {
    std::lock_guard<std::mutex> l(m_);
    for (auto& [k, c] : farDone_) { far_[k] = std::shared_ptr<const FarCell>(std::move(c)); farQueued_.erase(k); farDirty_ = true; }
    farDone_.clear();
  }
  if (moved) for (auto it = far_.begin(); it != far_.end();) {
    int64_t kx = it->first >> 32, kz = int64_t(int32_t(it->first & 0xffffffff));
    double dx = (kx + 0.5) * CELL - cam.x, dz = (kz + 0.5) * CELL - cam.z;
    if (dx * dx + dz * dz > (R + 3 * CELL) * (R + 3 * CELL)) it = far_.erase(it);
    else ++it;
  }
  const auto now = std::chrono::steady_clock::now();
  if ((farDirty_ && (farQueued_.empty() || std::chrono::duration<double>(now - farBuiltAt_).count() > 0.4)) || std::hypot(cam.x - lastImp_.x, cam.z - lastImp_.z) > 24) {
    // (one at a time; what comes in meanwhile waits for the next)
    if (!farWork_.valid()) { farBuiltAt_ = now; rebuildImpostors(cam); }
  }
  if (farWork_.valid() && farWork_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) takeFar(*farWork_.get());
}

/// Lays the far forest out round `cam`: beside the game (15-23 ms of work several times a minute held up the picture), or at once
void Scenery::rebuildImpostors(const dvec3& cam, bool now) {
  lastImp_ = cam;
  farDirty_ = false;
  std::vector<std::shared_ptr<const FarCell>> cells;
  cells.reserve(far_.size());
  for (const auto& kv : far_) cells.push_back(kv.second);
  const double farR = vs_.farR, impR = vs_.impostorR;
  const int most = vs_.maxImpostors;
  if (now) { if (farWork_.valid()) farWork_.get(); takeFar(*layImpostors(cells, cam, farR, impR, most)); return; }
  farWork_ = std::async(std::launch::async, [cells = std::move(cells), cam, farR, impR, most] { return layImpostors(cells, cam, farR, impR, most); });
}

std::unique_ptr<Scenery::FarLaid> Scenery::layImpostors(const std::vector<std::shared_ptr<const FarCell>>& cells, const dvec3& cam, double farR, double impostorR, int most) {
  const float f0 = float(farR) * 0.86f, fl = float(farR) * 0.14f;
  // (some nearer than where they begin to show: you go on while the next ones are laid out)
  const double rn = std::max(0.0, double(f0) - 60), r0 = rn * rn, R2 = impostorR * impostorR;
  // The whole forest out to impostorR within the budget: every tree up to some distance d1, past it ever fewer (d1 / d)^2,
  // each standing for its neighbours (wider, a little taller), so the slopes look as dense all the way to the horizon
  // (cut off at the nearest maxImpostors, the woods ended about 1 km away and the mountains behind stood bare).
  struct C { float d2, u; const FarTree* t; };
  std::vector<C> list;
  list.reserve(size_t(most) * 3);
  for (const auto& c : cells)
    for (const FarTree& t : c->trees) {
      double dx = t.x - cam.x, dz = t.z - cam.z, d2 = dx * dx + dz * dz;
      if (d2 < r0 || d2 > R2) continue;
      const double u = t.seed * 977.0;
      list.push_back({float(d2), float(u - std::floor(u)), &t});
    }
  double d1 = R2;   // (squared)
  if (list.size() > size_t(most)) {
    // (counted in rings: a quarter of a million trees, a few times a second at full speed)
    constexpr int BINS = 256;
    double n[BINS] = {}, sum[BINS] = {};
    for (const C& c : list) { const int b = std::min(BINS - 1, int((double(c.d2) - r0) / (R2 - r0) * BINS)); n[b]++; sum[b] += 1.0 / double(c.d2); }
    // (d1 may lie nearer than the first of them: over wide valleys even one in (r0 / d)^2 was more than the budget, and the
    // cells that came last got none at all: whole slopes stood bare, one of them right behind the Legacy Village)
    double lo = r0 * 0.02, hi = R2;
    for (int it = 0; it < 20; it++) {
      const double m = (lo + hi) / 2;
      double all = 0;
      for (int b = 0; b < BINS; b++) all += std::min(n[b], m * sum[b]);
      (all > most * 0.985 ? hi : lo) = m;
    }
    d1 = lo;
  }
  auto out = std::make_unique<FarLaid>();
  out->at = cam;
  const double RING = std::max(900.0, double(farR) * 1.6);
  struct P { float d2; ImpostorBatch::Inst i; };
  std::vector<P> part[FAR_PARTS];
  size_t n = 0;
  for (const C& c : list) {
    const float p = float(std::min(1.0, d1 / double(c.d2)));
    if (c.u >= p || n >= size_t(most)) continue;
    n++;
    const float q = 1 / p, seed = c.t->seed * 0.999f;   // (it stands for q trees)
    const int az = std::clamp(int((std::atan2(double(c.t->x) - cam.x, double(c.t->z) - cam.z) / (2 * PI_D) + 0.5) * (FAR_PARTS / 2)), 0, FAR_PARTS / 2 - 1);
    std::vector<P>& to = part[az + (double(c.d2) > RING * RING ? FAR_PARTS / 2 : 0)];
    if (q < 2) {
      const float wide = std::min(1.30f, std::sqrt(q)), tall = std::min(1.15f, std::sqrt(std::sqrt(q)));
      to.push_back({c.d2, {vec4(c.t->x, c.t->y, c.t->z, c.t->s * tall), vec4(float(c.t->type) + seed, FAR_HALF[c.t->type] * wide / tall, f0, fl)}});
    } else {
      const float tall = std::clamp(std::sqrt(std::sqrt(q / 3)), 1.f, 1.3f), wide = std::clamp(std::sqrt(q / 3), 0.85f, 1.6f);
      to.push_back({c.d2, {vec4(c.t->x, c.t->y, c.t->z, std::max(c.t->s, 9.f) * tall), vec4(float(TREE_KINDS) + seed, FAR_HALF[TREE_KINDS] * wide / tall, f0, fl)}});
    }
  }
  for (int k = 0; k < FAR_PARTS; k++) {
    std::sort(part[k].begin(), part[k].end(), [](const P& a, const P& b) { return a.d2 < b.d2; });   // (the near ones hide what stands behind)
    vec3 lo(1e30f), hi(-1e30f);
    out->inst[k].reserve(part[k].size());
    for (const P& p : part[k]) {
      out->inst[k].push_back(p.i);
      const vec3 o(p.i.a), w(p.i.a.w * p.i.b.y, 0, p.i.a.w * p.i.b.y);
      lo = glm::min(lo, o - w - vec3(0, 1, 0)); hi = glm::max(hi, o + w + vec3(0, p.i.a.w * 1.05f, 0));
    }
    out->lo[k] = lo; out->hi[k] = hi;
  }
  return out;
}

void Scenery::takeFar(FarLaid& f) {
  for (int k = 0; k < FAR_PARTS; k++) { impostors_[k].upload(dev_, f.inst[k]); impLo_[k] = dvec3(f.lo[k]); impHi_[k] = dvec3(f.hi[k]); }
}

void Scenery::finish(const dvec3& cam, double farWait) {
  // (the far forest too, for at most a few seconds: the loading screen shows complete slopes)
  auto t0 = std::chrono::steady_clock::now();
  for (;;) {
    update(cam);
    bool busy, farBusy;
    { std::lock_guard<std::mutex> l(m_); busy = more_ || !queued_.empty() || !done_.empty(); farBusy = farMore_ || !farQueued_.empty() || !farDone_.empty(); }
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (!busy && (!farBusy || el > farWait)) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  update(cam, true);
  if (vs_.impostorR > vs_.farR) rebuildImpostors(cam, true);
  uint32_t all = 0;
  for (const ImpostorBatch& b : impostors_) all += b.count();
  SL_INFO("scenery: %zu far forest cells, %u impostors", far_.size(), all);
}

void Scenery::rebuildInstances(const dvec3& cam, bool now) {
  if (now && nearWork_.valid()) takeNear(*nearWork_.get());
  lastBuild_ = cam;
  dirty_ = false;
  std::vector<std::shared_ptr<const Cell>> cells;
  cells.reserve(cells_.size());
  for (const auto& kv : cells_) cells.push_back(kv.second);
  std::shared_ptr<Near> n = spare_ ? std::move(spare_) : std::make_shared<Near>();
  spare_.reset();
  n->cam = cam;
  for (int v = 0; v < ROCK_KINDS; v++) { n->rockModel[v] = rockModel_[v]; n->rockFit[v] = rockFit_[v]; }
  auto lay = [cells = std::move(cells), vs = vs_](Near& q) { layTrees(q, cells, vs); layRocks(q, cells, vs); };
  if (now) { lay(*n); takeNear(*n); spare_ = std::move(n); return; }
  nearWork_ = std::async(std::launch::async, [n = std::move(n), lay = std::move(lay)] { lay(*n); return n; });
}

void Scenery::takeNear(Near& n) {
  for (int t = 0; t < TREE_KINDS; t++) for (int l = 0; l < TREE_LODS; l++) treeList_[t][l].swap(n.tree[t][l]);
  for (int v = 0; v < ROCK_KINDS; v++) for (int l = 0; l < 3; l++) rockList_[v][l].swap(n.rock[v][l]);
  rockOrigin_ = n.origin; drawn_ = n.trees; rocksDrawn_ = n.rocks;
}

void Scenery::layTrees(Near& n, const std::vector<std::shared_ptr<const Cell>>& cells, const VegetationSettings& vs) {
  const dvec3 cam = n.cam;
  auto& lists = n.tree;   // (kept: no reallocation each rebuild; a window's view culls them)
  for (auto& lv : lists) for (auto& l : lv) l.clear();
  // (the LODs hand over in dithered bands, shaders.h vLodFade: a tree within a band is in both lists, each with the
  // distances it fades in / out at; SLACK covers the camera's travel until the next lists are there; submitForest leaves
  // out the one of the two you would not see)
  const double r2 = vs.farR * vs.farR, SLACK = 18;
  const double n0 = vs.nearR, n1 = vs.midR, nf = vs.farR * 0.86, n2 = vs.lod3R > n1 * 1.2 && vs.lod3R < nf ? vs.lod3R : 0;
  auto band = [](double r) { return std::max(r * 0.16, 4.0); };
  n.trees = 0;
  for (const auto& c : cells)
    for (const Tree& t : c->trees) {
      double dx = t.x - cam.x, dz = t.z - cam.z, d2 = dx * dx + dz * dz;
      if (d2 > r2) continue;
      double dy = t.y - cam.y, d = std::sqrt(d2 + dy * dy);
      if (d < n0 + band(n0) + SLACK) lists[t.type][0].push_back({vec4(t.x, t.y, t.z, t.s), vec4(t.rot, 0, 0, float(n0))});
      if (d > n0 - SLACK && d < n1 + band(n1) + SLACK) lists[t.type][1].push_back({vec4(t.x, t.y, t.z, t.s), vec4(t.rot, 0, float(n0), float(n1))});
      if (d > n1 - SLACK && (n2 <= 0 || d < n2 + band(n2) + SLACK)) lists[t.type][2].push_back({vec4(t.x, t.y, t.z, t.s), vec4(t.rot, 0, float(n1), float(n2 > 0 ? n2 : nf))});
      if (n2 > 0 && d > n2 - SLACK) lists[t.type][3].push_back({vec4(t.x, t.y, t.z, t.s), vec4(t.rot, 0, float(n2), float(nf))});
      n.trees++;
    }
  // (nearest first: the near crowns fill the depth buffer before the ones they hide are shaded; the alpha-tested
  // foliage defeats the GPU's own hidden-surface removal, so in a forest the order alone saves much of the shading)
  for (auto& lv : lists)
    for (auto& l : lv)
      std::sort(l.begin(), l.end(), [&](const InstanceBatch::Inst& a, const InstanceBatch::Inst& b) {
        const float ax = a.posScale.x - float(cam.x), az = a.posScale.z - float(cam.z), bx = b.posScale.x - float(cam.x), bz = b.posScale.z - float(cam.z);
        return ax * ax + az * az < bx * bx + bz * bz;
      });
}

// vegetation.js rebuildRocks: the rocks within the preset's reach (crags and outcrops BIG_FAR wide and up to twice it),
// the full mesh close by, meshoptimizer's 25 % to the reach, 8 % beyond. Instance tint = the terrain plane under the
// rock (gradient x, z; its height over the model's base) for the snow banked at its foot (shaders: kind 4).
void Scenery::layRocks(Near& n, const std::vector<std::shared_ptr<const Cell>>& cells, const VegetationSettings& vs) {
  const dvec3 cam = n.cam;
  n.origin = dvec3(std::floor(cam.x), std::floor(cam.y), std::floor(cam.z));
  const double rockR = vs.rockR, bigR = std::min(rockR * 2, double(vs.farR)), closeR = std::max(45.0, double(vs.nearR) * 0.6);
  const double rR2 = rockR * rockR, bR2 = bigR * bigR, cR2 = closeR * closeR;
  for (auto& lv : n.rock) for (auto& l : lv) l.clear();
  n.rocks = 0;
  for (const auto& c : cells)
    for (const Rock& r : c->rocks) {
      if (r.v < 0 || !n.rockModel[size_t(r.v)]) continue;
      double dx = r.x - cam.x, dz = r.z - cam.z, d2 = dx * dx + dz * dz;
      bool big = r.w >= BIG_FAR;
      if (d2 > (big ? bR2 : rR2)) continue;
      int lod = d2 < cR2 ? 0 : d2 < rR2 ? 1 : 2;
      glm::dmat4 M(1);
      for (int col = 0; col < 3; col++)
        for (int row = 0; row < 3; row++) M[col][row] = r.m[col * 3 + row];
      M[3] = glm::dvec4(r.x, r.base, r.z, 1);
      M = M * glm::dmat4(n.rockFit[size_t(r.v)]);
      // (with its bounding sphere)
      const Model& rm = *n.rockModel[size_t(r.v)];
      const glm::dvec3 ce = glm::dvec3(M * glm::dvec4(glm::dvec3((rm.bmin + rm.bmax) * 0.5f), 1)) - n.origin;
      const double sc = std::max({glm::length(glm::dvec3(M[0])), glm::length(glm::dvec3(M[1])), glm::length(glm::dvec3(M[2]))});
      n.rock[size_t(r.v)][lod].push_back({MatrixInstanceBatch::pack(M, n.origin, vec4(r.gx, r.gz, r.gh - r.base, 0)), vec3(ce), float(glm::length(glm::dvec3(rm.bmax - rm.bmin)) * 0.5 * sc)});
      n.rocks++;
    }
}

// a window's view: the trees and rocks of the lists that stand in the renderer's frustum (narrowed to the windows' part
// of the screen) or cast a shadow into it (their box stretched away from the sun to where the shadow of their top falls)
void Scenery::submitView(Renderer& r) {
  if (!viewInit_) {
    viewInit_ = true;
    for (int t = 0; t < TREE_KINDS; t++) if (treeModel_[t]) for (int l = 0; l < TREE_LODS; l++) viewBatch_[t][l].init(dev_, *treeModel_[t], l >= 2 ? 24000 : l == 1 ? 16000 : 4000);
    for (int v = 0; v < ROCK_KINDS; v++) if (rockModel_[v]) for (int l = 0; l < 3; l++) viewRock_[v][l].init(dev_, *rockModel_[v], l == 0 ? 300 : 1500);
    viewImp_.init(dev_, 40000);
  }
  // (through the glass, at a fraction of the screen's resolution, the trees past R are the far forest's impostors: the
  // 3D firs fade out over the band past R as the impostors fade in; the LOD meshes cost ~2-9k triangles a tree)
  const dvec3 eye = r.camera().pos;
  const double R = std::max(120.0, double(vs_.midR) * 0.6), RB = std::max(R * 0.16, 4.0);
  static std::vector<ImpostorBatch::Inst> imp;
  imp.clear();
  const vec3 L = r.lighting().sunDir;
  const vec3 sh = L.y > 0.05f ? -L / std::max(0.25f, L.y) : vec3(0);   // (the shadow of a point 1 m up: this far off)
  auto seen = [&](const dvec3& lo, const dvec3& hi, float h) {
    if (r.visible(lo, hi)) return true;
    if (sh == vec3(0)) return false;
    const dvec3 d = dvec3(sh * h);
    return r.visible(glm::min(lo, lo + d), glm::max(hi, hi + d));
  };
  static std::vector<InstanceBatch::Inst> keep;
  for (int t = 0; t < TREE_KINDS; t++) {
    if (!treeModel_[t]) continue;
    for (int l = 0; l < TREE_LODS; l++) {
      keep.clear();
      for (const InstanceBatch::Inst& i : treeList_[t][l]) {
        const double s = i.posScale.w, w = s * 0.45;   // (unit height: the crown well inside 0.45 x its height round the trunk)
        const dvec3 b(i.posScale.x, i.posScale.y, i.posScale.z);
        if (!seen(b - dvec3(w, 0.5, w), b + dvec3(w, s, w), float(s))) continue;
        const double d = glm::length(b - eye);
        if (d > R && (l == 3 || (l == 2 && treeList_[t][3].empty()) || i.rot.w <= 0 || d < i.rot.w)) {   // (once per tree: from the list it is drawn in out there)
          const float seed = float(hash2(int(b.x * 3), int(b.z * 3), 9));
          imp.push_back({vec4(i.posScale), vec4(float(t) + seed * 0.999f, FAR_HALF[t], float(R), float(RB))});
        }
        if (d > R + RB + 2 || i.rot.z > R + RB) continue;
        InstanceBatch::Inst q = i;
        q.rot.w = q.rot.w > 0 ? std::min(q.rot.w, float(R)) : float(R);
        keep.push_back(q);
      }
      viewBatch_[t][l].upload(dev_, keep);
      r.submitInstances(viewBatch_[t][l], treeFit_[t], l, l < vs_.shadowLods);
    }
  }
  viewImp_.upload(dev_, imp);
  r.submitImpostors(viewImp_, false);
  static std::vector<MatrixInstanceBatch::Inst> rk;
  for (int v = 0; v < ROCK_KINDS; v++) {
    if (!rockModel_[v]) continue;
    for (int l = 0; l < 3; l++) {
      rk.clear();
      for (const RockInst& q : rockList_[v][l]) {
        const dvec3 c = rockOrigin_ + dvec3(q.c), e(q.r);
        if (seen(c - e, c + e, q.r * 2)) rk.push_back(q.i);
      }
      viewRock_[v][l].upload(dev_, rk);
      r.submitInstances(viewRock_[v][l], rockOrigin_, l, l < 2 || vs_.shadowLods >= 2);
    }
  }
}

// the forest round the camera, each frame: only the trees in the view frustum are drawn in the main pass, and into the
// first two shadow cascades only the trees inside each one's box (the whole circle of trees out to the far LOD went to
// the GPU every frame, behind the camera too, and every casting tree into both cascades: on High ~20 million of the
// frame's ~26 million triangles while skiing). The same trees in the same LODs: the picture does not change.
TreeHurt& Scenery::hurt(const Tree& t) {
  for (TreeHurt& h : hurts_) if (std::fabs(h.tree.x - t.x) < 0.02f && std::fabs(h.tree.z - t.z) < 0.02f) return h;
  if (hurts_.size() >= 160) {   // (one that was only brushed goes before one that is broken)
    auto it = std::find_if(hurts_.begin(), hurts_.end(), [](const TreeHurt& h) { return h.cut[0].w <= 0 && h.cut[1].w <= 0 && h.touch > 5 && h.lean <= 0; });
    hurts_.erase(it == hurts_.end() ? hurts_.begin() : it);
  }
  TreeHurt h;
  h.tree = t; h.seed = float(hash2(int(t.x * 7), int(t.z * 7), 5));
  h.freq = std::clamp(5.0f / std::sqrt(std::max(1.f, t.s)), 1.1f, 2.6f);
  hurts_.push_back(std::move(h));
  return hurts_.back();
}

void Scenery::pressBoughs(const Tree& t, const dvec3& at, const dvec3& v, bool wide) {
  TreeHurt& h = hurt(t);
  const vec2 b(float(at.x - t.x), float(at.z - t.z));
  const double sp = std::hypot(v.x, v.z), r = std::max(0.05f, glm::length(b));
  // (hardly moving they are only pushed in towards the stem)
  const double to = sp > 0.6 ? std::atan2(v.x, v.z) : std::atan2(-double(b.x) / r, -double(b.y) / r);
  if (h.touch > 0.3f && std::fabs(h.press) < 0.1f) h.pushDir = float(to);
  else h.pushDir = float(double(h.pushDir) + wrapPi(to - double(h.pushDir)) * 0.25);
  h.body = b; h.touch = 0; h.wide = wide;
}

bool Scenery::openAt(const Tree& t, double x, double z) const {
  for (const TreeHurt& h : hurts_) {
    if (std::fabs(h.tree.x - t.x) > 0.02f || std::fabs(h.tree.z - t.z) > 0.02f) continue;
    const double qx = x - t.x, qz = z - t.z;
    for (const vec4& c : h.cut) {
      if (c.w <= 0) continue;
      const double dx = std::sin(double(c.x)), dz = std::cos(double(c.x)), dn = qx * dx + qz * dz, dl = std::fabs(qx * dz - qz * dx);
      if (dn > double(c.y) - 0.1 && (c.z > 10 || dl < dn * double(c.z) + 0.3)) return true;
    }
    return false;
  }
  return false;
}

void Scenery::updateHurt(double dt) {
  for (TreeHurt& h : hurts_) {
    h.bendT = std::min(99.f, h.bendT + float(dt));
    for (int k = 0; k < 2; k++) if (h.front[k] < 90) { h.front[k] += h.frontV[k] * float(dt); if (h.front[k] > float(boughReach(h.tree)) + 1.5f) h.front[k] = 99; }
    // (the boughs somebody is in: they give way at once and spring back when let go, past their place and back again)
    const bool in = h.touch < 0.04f;
    h.touch = std::min(99.f, h.touch + float(dt));
    if (in || h.press != 0 || h.pressV != 0) {
      const float w = 6.2832f * (in ? 4.5f : 1.25f * h.freq), z = in ? 0.95f : 0.13f;
      const int n = std::max(1, int(std::ceil(dt / 0.008)));
      for (int i = 0; i < n; i++) { const float s = float(dt) / float(n); h.pressV += s * (w * w * ((in ? 1.f : 0.f) - h.press) - 2 * z * w * h.pressV); h.press += s * h.pressV; }
      if (!in && std::fabs(h.press) < 0.004f && std::fabs(h.pressV) < 0.05f) h.press = h.pressV = 0;
    }
  }
}

void Scenery::submitForest(Renderer& r) {
  const dvec3 eye = r.camera().pos;
  // the broken ones round here
  hurtNear_.clear();
  {
    std::vector<std::pair<double, int>> n;
    for (size_t i = 0; i < hurts_.size(); i++) { const double d = std::hypot(hurts_[i].tree.x - eye.x, hurts_[i].tree.z - eye.z); if (d < 170) n.push_back({d, int(i)}); }
    std::sort(n.begin(), n.end());
    std::vector<mat4> H;
    for (size_t i = 0; i < n.size() && i < 24; i++) {
      const TreeHurt& h = hurts_[size_t(n[i].second)];
      hurtNear_.push_back(n[i].second);
      const float swing = h.bend * std::exp(-1.5f * h.bendT) * std::sin(6.2832f * h.freq * h.bendT + 0.35f) + h.lean * std::min(1.f, h.bendT * 4.f);
      mat4 m(0);
      m[0] = h.cut[0]; m[1] = h.cut[1];
      // (all of a side: 200 + how far along it is open, the sign the way it is opening)
      for (int k = 0; k < 2; k++) if (m[k].z > 10) m[k].z = h.frontS[k] * (200.f + std::clamp(h.front[k], -60.f, 60.f));
      m[2] = vec4(h.bendDir, swing, h.body.x, h.body.y);
      m[3] = vec4(h.press, h.seed, float(wrapPi(double(h.pushDir))) + (h.wide ? 20.f : 0.f), h.shaken);
      H.push_back(m);
    }
    if (!H.empty()) r.setHurt(H);
  }
  static std::vector<InstanceBatch::Inst> hv, hs[4];
  auto slot = [&](const InstanceBatch::Inst& i) {
    for (size_t k = 0; k < hurtNear_.size(); k++) { const Tree& t = hurts_[size_t(hurtNear_[k])].tree; if (std::fabs(t.x - i.posScale.x) < 0.02f && std::fabs(t.z - i.posScale.z) < 0.02f) return int(k); }
    return -1;
  };
  const int nc = std::min(std::clamp(vs_.treeCascades, 1, 4), r.shadowCascades());
  // (what casts: by its distance the boughs' cards, the closed skirts, a few skirts: a shadow from a tree far up the
  // slope is soft in real life too. Each into the maps whose part of the picture it can fall on, once)
  static std::vector<InstanceBatch::Inst> vis, fade, sh[TREE_LODS][4];
  const float cast1 = std::max(vs_.nearR, vs_.midR * 0.46f), cast2 = std::max(cast1 * 1.6f, vs_.nearR * 2.f);
  // (dev: SKI_LEGACY_GFX=nocull: the old way, every tree of the lists to the main pass and both cascades: A/B timings)
  static const bool noCull = [] { const char* g = std::getenv("SKI_LEGACY_GFX"); return g && std::strstr(g, "nocull"); }();
  for (int t = 0; t < TREE_KINDS; t++) {
    if (!treeModel_[t]) continue;
    for (auto& w : sh) for (auto& v : w) v.clear();
    for (int l = 0; l < TREE_LODS; l++) {
      if (noCull) { batches_[t][l].upload(dev_, treeList_[t][l]); r.submitInstances(batches_[t][l], treeFit_[t], l, l < vs_.shadowLods); continue; }
      vis.clear(); fade.clear(); hv.clear();
      for (auto& v : hs) v.clear();
      const bool anyHurt = !hurtNear_.empty();
      for (const InstanceBatch::Inst& i : treeList_[t][l]) {
        // (unit height, base at y: the crown within 0.45 x its height round the trunk; +1 m for the sway)
        const float s = i.posScale.w, rad = s * 0.82f + 1.f;
        const vec3 c(float(double(i.posScale.x) - eye.x), float(double(i.posScale.y) - eye.y) + s * 0.5f, float(double(i.posScale.z) - eye.z));
        // (in the lists' overlap a tree stands in two of them. The vertex shader's vLodFade there: not come in yet, or gone
        // out altogether, every pixel thrown away: on the lowest setting that was as many full trees again as you saw)
        const float d = std::sqrt(c.x * c.x + (c.y - s * 0.5f) * (c.y - s * 0.5f) + c.z * c.z);
        if (i.rot.z > 0 && d < i.rot.z - 0.05f) continue;
        const float in = i.rot.z > 0 ? i.rot.z + std::max(i.rot.z * 0.16f, 4.f) : 0.f;   // (come in altogether from here)
        const bool over = i.rot.w > 0 && d > i.rot.w + std::max(i.rot.w * 0.16f, 4.f) + 0.05f;
        if (over) continue;   // (the next list has it)
        const bool cast = d < vs_.castR && d >= in;   // (in a band: by the list it fades out of)
        if (anyHurt && c.x * c.x + c.z * c.z < 175.f * 175.f) {
          if (const int k = slot(i); k >= 0) {
            InstanceBatch::Inst q = i;
            q.rot.y = float(k + 1);
            if (r.sphereVisible(c, rad * 1.3f)) hv.push_back(q);
            if (cast) for (int w = 0; w < nc; w++) if (r.shadeInCascade(c, rad * 1.3f, s, w)) hs[w].push_back(q);
            continue;
          }
        }
        if (r.sphereVisible(c, rad)) {
          // (in a fade band, as the vertex shader's vLodFade: with the dither's discard; past them: solid)
          const bool fading = (i.rot.z > 0 && d < in + 0.5f) || (i.rot.w > 0 && d > i.rot.w - 0.5f);
          (fading ? fade : vis).push_back(i);
        }
        if (cast) {
          const int q = d < cast1 ? 1 : d < cast2 ? 2 : 3;
          InstanceBatch::Inst p = i;
          p.rot.z = p.rot.w = 0;   // (a shadow does not fade)
          for (int k = 0; k < nc; k++) if (r.shadeInCascade(c, rad, s, k)) sh[q][k].push_back(p);
        }
      }
      batches_[t][l].upload(dev_, vis);
      r.submitInstances(batches_[t][l], treeFit_[t], l, false, true, -1, true);
      fadeBatch_[t][l].upload(dev_, fade);
      r.submitInstances(fadeBatch_[t][l], treeFit_[t], l, false, true);
      if (!hv.empty()) {
        if (!hurtBatch_[t][l].model()) hurtBatch_[t][l].init(dev_, *treeModel_[t], 24);
        hurtBatch_[t][l].upload(dev_, hv);
        r.submitHurt(hurtBatch_[t][l], treeFit_[t], l, false, true, -1);
      }
      for (int k = 0; k < nc; k++) if (!hs[k].empty()) {
        if (!hurtShadow_[t][l][k].model()) hurtShadow_[t][l][k].init(dev_, *treeModel_[t], 24);
        hurtShadow_[t][l][k].upload(dev_, hs[k]);
        r.submitHurt(hurtShadow_[t][l][k], treeFit_[t], l, true, false, k);
      }
    }
    if (!noCull)
      for (int q = 1; q < TREE_LODS; q++) for (int k = 0; k < nc; k++) {
        shadowBatch_[t][q][k].upload(dev_, sh[q][k]);
        r.submitInstances(shadowBatch_[t][q][k], treeFit_[t], q - 1, true, false, k);   // (a level casts as the next one)
      }
  }
}

// the rocks, each frame: into the main pass only those in the view frustum, into the shadow cascades they cast into
// (the first; the second too with three or more cascades, as before) only those inside each one's box. The same rocks
// in the same LODs: the picture does not change (all of them went to every pass, behind the camera too)
void Scenery::submitRocks(Renderer& r) {
  const dvec3 eye = r.camera().pos;
  const int nc = r.shadowCascades() >= 3 ? 2 : std::min(1, r.shadowCascades());
  static std::vector<MatrixInstanceBatch::Inst> vis, sh[2];
  static const bool noCull = [] { const char* g = std::getenv("SKI_LEGACY_GFX"); return g && std::strstr(g, "nocull"); }();
  for (int v = 0; v < ROCK_KINDS; v++) {
    if (!rockModel_[v]) continue;
    for (int l = 0; l < 3; l++) {
      const bool cast = l < 2 || vs_.shadowLods >= 2;
      if (noCull) { vis.clear(); for (const RockInst& q : rockList_[v][l]) vis.push_back(q.i); rockBatch_[v][l].upload(dev_, vis); r.submitInstances(rockBatch_[v][l], rockOrigin_, l, cast); continue; }
      vis.clear(); sh[0].clear(); sh[1].clear();
      for (const RockInst& q : rockList_[v][l]) {
        const vec3 c = vec3(rockOrigin_ - eye) + q.c;
        if (r.sphereVisible(c, q.r)) vis.push_back(q.i);
        if (cast) for (int k = 0; k < nc; k++) if (r.sphereInCascade(c, q.r, k)) sh[k].push_back(q.i);
      }
      rockVis_[v][l].upload(dev_, vis);
      r.submitInstances(rockVis_[v][l], rockOrigin_, l, false, nullptr, true);
      if (cast) for (int k = 0; k < nc; k++) {
        rockSh_[v][l][k].upload(dev_, sh[k]);
        r.submitInstances(rockSh_[v][l][k], rockOrigin_, l, true, nullptr, false, k);
      }
    }
  }
}

void Scenery::submit(Renderer& r, bool trees, bool buildings, bool view) {
  if (trees && view) submitView(r);
  if (trees && !view) submitForest(r);
  if (trees) for (int k = 0; k < FAR_PARTS; k++) if (impostors_[k].count() && r.visible(impLo_[k], impHi_[k])) r.submitImpostors(impostors_[k], false);
  if (trees && !view) submitRocks(r);
  const dvec3 cam = r.camera().pos;
  if (buildings) for (const Placed& p : placed_) {
    double d = glm::length(p.pos - cam);
    if (d > 2500) continue;
    dvec3 ext(p.radius);
    bool vis = r.visible(p.pos - ext, p.pos + ext), cast = r.castsShadow(p.pos - ext, p.pos + ext);
    if (!vis && !cast) continue;
    r.submitModel(*p.model, p.pos, p.local, nullptr, cast, d > 400 ? 1 : 0, vis);
  }
}

double Scenery::boughReach(const Tree& t) { return std::max(double(t.crown), double(t.s) * TREES[std::clamp(int(t.type), 0, TREE_KINDS - 1)].reach); }

void Scenery::boughsAt(double x, double z, double r, std::vector<Tree>& out) const {
  out.clear();
  if (noTrees) return;
  const double REACH = 9;
  const int64_t cx0 = int64_t(std::floor((x - r - REACH) / CELL)), cx1 = int64_t(std::floor((x + r + REACH + SPACING) / CELL));
  const int64_t cz0 = int64_t(std::floor((z - r - REACH) / CELL)), cz1 = int64_t(std::floor((z + r + REACH + SPACING) / CELL));
  for (int64_t cx = cx0; cx <= cx1; cx++)
    for (int64_t cz = cz0; cz <= cz1; cz++) {
      const auto it = cells_.find(key(cx, cz));
      if (it == cells_.end()) continue;
      for (const Tree& t : it->second->trees) {
        const double dx = x - t.x, dz = z - t.z, tr = r + boughReach(t);
        if (dx * dx + dz * dz < tr * tr) out.push_back(t);
      }
    }
}

const Tree* Scenery::treeAt(double x, double z, double r, bool crown) const {
  if (noTrees) return nullptr;
  const double REACH = 6;
  int64_t cx0 = int64_t(std::floor((x - r - REACH) / CELL)), cx1 = int64_t(std::floor((x + r + REACH + SPACING) / CELL));
  int64_t cz0 = int64_t(std::floor((z - r - REACH) / CELL)), cz1 = int64_t(std::floor((z + r + REACH + SPACING) / CELL));
  for (int64_t cx = cx0; cx <= cx1; cx++)
    for (int64_t cz = cz0; cz <= cz1; cz++) {
      auto it = cells_.find(key(cx, cz));
      if (it == cells_.end()) continue;
      for (const Tree& t : it->second->trees) {
        double dx = x - t.x, dz = z - t.z, tr = crown ? t.crown : t.trunk;
        if (dx * dx + dz * dz < (r + tr) * (r + tr)) return &t;
      }
    }
  return nullptr;
}

void Scenery::cellRocks(const World& wd, const RailBedFn& rb, int64_t cx, int64_t cz, std::vector<Rock>& out) {
  Cell c;
  genCell(wd, rb, cx, cz, c, true);
  out = std::move(c.rocks);
}

void Scenery::cellTrees(const World& wd, int64_t cx, int64_t cz, std::vector<Tree>& out) {
  Cell c;
  genCell(wd, RailBedFn{}, cx, cz, c, false);
  out = std::move(c.trees);
}

const Rock* Scenery::rockAt(double x, double z, double r, double minSize) const {
  if (noTrees) return nullptr;
  const double REACH = 6;   // (a rock's collider reaches at most ~5 m from its grid point's cell)
  int64_t cx0 = int64_t(std::floor((x - r - REACH) / CELL)), cx1 = int64_t(std::floor((x + r + REACH + SPACING) / CELL));
  int64_t cz0 = int64_t(std::floor((z - r - REACH) / CELL)), cz1 = int64_t(std::floor((z + r + REACH + SPACING) / CELL));
  for (int64_t cx = cx0; cx <= cx1; cx++)
    for (int64_t cz = cz0; cz <= cz1; cz++) {
      auto it = cells_.find(key(cx, cz));
      if (it == cells_.end()) continue;
      for (const Rock& k : it->second->rocks) {
        if (k.s < minSize) continue;
        double dx = x - k.x, dz = z - k.z;
        if (dx * dx + dz * dz < (r + k.r) * (r + k.r)) return &k;
      }
    }
  return nullptr;
}

void Scenery::setColliders(std::vector<Collider> c) {
  colliders_ = std::move(c);
  colliderGrid_.clear();
  const double G = 32;
  for (size_t i = 0; i < colliders_.size(); i++) {
    const Collider& k = colliders_[i];
    double reach = (k.r >= 0 ? k.r : std::hypot(k.hw, k.hd)) + 1.0;
    for (int64_t cx = int64_t(std::floor((k.x - reach) / G)); cx <= int64_t(std::floor((k.x + reach) / G)); cx++)
      for (int64_t cz = int64_t(std::floor((k.z - reach) / G)); cz <= int64_t(std::floor((k.z + reach) / G)); cz++)
        colliderGrid_[key(cx, cz)].push_back(int(i));
  }
}

const std::vector<int>* Scenery::collidersNear(double x, double z) const {
  auto it = colliderGrid_.find(key(int64_t(std::floor(x / 32)), int64_t(std::floor(z / 32))));
  return it == colliderGrid_.end() ? nullptr : &it->second;
}

bool Scenery::loadVillage(platform::Platform& p, const AssetPaths& paths) {
  std::vector<uint8_t> bytes;
  if (!paths.readData(p, "world.json", bytes)) return false;
  nlohmann::json j = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
  if (j.is_discarded()) return false;
  ModelLoadOptions o;
  o.maxTextureSize = 1024;
  o.lodRatios = {0.08f};   // a light copy for buildings seen from the slopes
  for (auto& pl : j["placements"]) {
    std::string name = pl["model"];
    auto m = assets_.model(name, o);
    if (!m) continue;
    int axis = pl["axis"] == "y" ? 1 : pl["axis"] == "z" ? 2 : 0;
    float size = pl["size"];
    double x = pl["x"], z = pl["z"], yaw = pl["yaw"], sink = pl["sink"];
    mat4 fit = m->fitTransform(size, axis);
    vec3 dim = m->bmax - m->bmin;
    float s = size / std::max(1e-6f, axis == 1 ? dim.y : axis == 2 ? dim.z : dim.x);
    vec3 fitted = dim * s;
    Placed pc;
    pc.model = m;
    pc.pos = dvec3(x, world_.height(x, z) - sink, z);
    pc.local = glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)) * fit;
    pc.radius = glm::length(fitted) * 0.5f + 1;
    placed_.push_back(pc);
    Collider c;
    c.x = x; c.z = z;
    if (pl.contains("radius")) c.r = pl["radius"];
    else { double k = pl.value("box", 0.42); c.hw = fitted.x * k; c.hd = fitted.z * k; c.rot = -yaw; }
    colliders_.push_back(c);
  }
  SL_INFO("village: %zu buildings / props placed", placed_.size());
  return true;
}

} // namespace sl

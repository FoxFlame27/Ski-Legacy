#include "game/interiors.h"
#include "engine/beside.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "game/people.h"
#include "game/play_data.h"
#include "game/room_decor.h"
#include "game/room_kit.h"
#include "game/shapes.h"
#include "player/player.h"
#include "world/world.h"
#include <cmath>

namespace sl {

namespace {
const vec4 PLASTER(0.78f, 0.74f, 0.66f, 1), LARCH(0.42f, 0.24f, 0.11f, 1), STONE(0.33f, 0.32f, 0.30f, 1), STEEL(0.30f, 0.32f, 0.35f, 1);
// an exported room's lights (three.js units) in the renderer's: the key light, the hemisphere light, the lamps
constexpr float ROOM_SUN = 1.0f, ROOM_SKY = 1.4f, ROOM_LAMP = 2.6f;
// (the ski shop, matched to the web game's shots from the same spots: its lanterns, its hemisphere light, its
// RoomEnvironment's radiance (three's studio averages ~3 at intensity 1))
constexpr float HALL_LAMP = 0.55f;
// (Dec 26 2026: brighter than those: its brown walls swallowed the light)
constexpr float SHOP_LAMP = 1.35f, SHOP_SKY = 1.05f, SHOP_ENV = 5.0f;
const vec4 BLOCK(0.55f, 0.56f, 0.55f, 1), OAK(0.50f, 0.33f, 0.17f, 1), LINO(0.62f, 0.66f, 0.63f, 1), WHITE(0.86f, 0.87f, 0.86f, 1), CEIL(0.80f, 0.78f, 0.72f, 1);
} // namespace

Interiors::Interiors(PlayCtx& c) : c_(c) { RoomKit::prepare(); }

std::shared_ptr<Model> Interiors::model(const std::string& file, float, int) {
  for (auto& [n, m] : cache_) if (n == file) return m;
  ModelLoadOptions o;
  o.maxTextureSize = 512;
  auto m = c_.assets ? c_.assets->model(file, o) : nullptr;
  cache_.push_back({file, m});
  return m;
}

double Interiors::deck(double x, double z) const {
  if (room_ == Room::None) return std::nan("");
  double lx = x - origin_.x, lz = z - origin_.z;
  if (std::fabs(lx) > halfX.x + 2 || std::fabs(lz) > halfZ.x + 2) return std::nan("");
  if (ch_) return chaletDeck(lx, lz);
  // (the showroom: the mezzanine's floor upstairs, the stair's slope on it; carrentalshell.js stairY)
  if (def_ && def_->hasStair && level_ == 2) return floorY_ + def_->FL;
  if (def_ && def_->hasStair && level_ == 1) return floorY_ + def_->FL * clamp((def_->stair[3] - lz) / (def_->stair[3] - def_->stair[2]), 0, 1);
  if (def_ && room_ == Room::Shop && made_) {   // (the podium in front of the mirror: up its edge as you step on)
    const double r = std::hypot(lx - def_->podium.x, lz - def_->podium.z), k = clamp((0.80 - r) / 0.16, 0, 1);
    return floorY_ + def_->podium.y * k * k * (3 - 2 * k);
  }
  return floorY_;
}

double Interiors::lowerDeck(double x, double z) const {
  if (room_ == Room::None || !(ch_ || (def_ && def_->hasStair))) return std::nan("");
  return std::fabs(x - origin_.x) > halfX.x + 2 || std::fabs(z - origin_.z) > halfZ.x + 2 ? std::nan("") : floorY_;
}

double Interiors::upperDeck(double x, double z) const {
  if (room_ == Room::None || !(ch_ || (def_ && def_->hasStair))) return std::nan("");
  const double lx = x - origin_.x, lz = z - origin_.z;
  if (std::fabs(lx) > halfX.x + 2 || std::fabs(lz) > halfZ.x + 2) return std::nan("");
  if (ch_) {
    const double* q = ch_->stair;
    if (lx > q[0] && lx < q[1] && lz > q[2] && lz < q[3]) return floorY_ + ch_->rise * clamp(std::ceil((lz - q[2]) / ch_->run - 1e-6), 0.0, double(ch_->steps));
    return floorY_ + ch_->FL - ch_->G;
  }
  const double* s = def_->stair;
  if (lx > s[0] && lx < s[1] && lz > s[2] && lz < s[3]) return floorY_ + def_->FL * (s[3] - lz) / (s[3] - s[2]);
  return floorY_ + def_->FL;
}

void Interiors::wallSeg(double ax, double az, double bx, double bz, double t, double y0, double y1, const vec4& col) {
  double L = std::hypot(bx - ax, bz - az);
  if (L < 0.01 || y1 - y0 < 0.01) return;
  Box b;
  b.c = vec3(float((ax + bx) / 2), float((y0 + y1) / 2), float((az + bz) / 2));
  b.h = vec3(float(t / 2), float((y1 - y0) / 2), float(L / 2));
  b.yaw = float(std::atan2(bx - ax, bz - az));
  b.col = col; b.solid = true; b.emissive = false;
  boxes.push_back(b);
}

void Interiors::buildPrison() {
  // prison.js ROOM / FRONT: the cell block (x -5.4 .. 9: three cells behind the bars at z -0.4) and the front office
  // (x 9 .. 17, to z 5.6), the barred gate between them, the front door at its far end (EXIT)
  halfX = vec2(11.3f); halfZ = vec2(4.8f);
  const double ox = 5.8, oz = 0.8;   // (local frame centred on the whole: the JS frame shifted)
  auto W = [&](double ax, double az, double bx, double bz, double t, double y1, const vec4& c) { wallSeg(ax - ox, az - oz, bx - ox, bz - oz, t, 0, y1, c); };
  ceiling = 3.4;
  W(-5.4, -4.0, 17.0, -4.0, 0.3, 3.6, BLOCK);
  W(-5.4, 3.6, 9.0, 3.6, 0.3, 3.3, BLOCK);
  W(9.0, 5.6, 17.0, 5.6, 0.3, 3.6, PLASTER);
  W(-5.4, -4.0, -5.4, 3.6, 0.3, 3.3, BLOCK);
  W(17.0, -4.0, 17.0, 1.9, 0.3, 3.6, PLASTER);
  W(17.0, 3.3, 17.0, 5.6, 0.3, 3.6, PLASTER);
  W(9.0, 3.6, 9.0, 5.6, 0.3, 3.6, PLASTER);
  W(9.0, -4.0, 9.0, 0.4, 0.3, 3.6, BLOCK);       // the cell block's end wall, the gate at z 0.4 .. 2.6
  for (double x : {-1.8, 1.8, 5.4}) W(x, -4.0, x, -0.4, 0.2, 3.3, BLOCK);
  // the bars: steel rods every 0.12 m along z -0.4 (the cell doors shut)
  for (double x = -5.3; x < 5.35; x += 0.12) {
    Box b; b.c = vec3(float(x - ox), 1.65f, float(-0.4 - oz)); b.h = vec3(0.012f, 1.65f, 0.012f); b.yaw = 0; b.col = STEEL; b.solid = false; b.emissive = false;
    boxes.push_back(b);
  }
  W(-5.4, -0.4, 5.4, -0.4, 0.06, 3.3, vec4(0, 0, 0, 0));   // (their collider: invisible)
  boxes.back().col = vec4(0);
  for (double z = 0.45; z < 2.6; z += 0.14) { Box b; b.c = vec3(float(9.0 - ox), 1.1f, float(z - oz)); b.h = vec3(0.012f, 1.1f, 0.012f); b.yaw = 0; b.col = STEEL; b.solid = false; b.emissive = false; boxes.push_back(b); }
  // the reception counter of stone and oak, benches, the fluorescent tubes
  { Box b; b.c = vec3(float(13 - ox), 0.55f, float(-0.55 - oz)); b.h = vec3(3.2f, 0.55f, 0.35f); b.yaw = 0; b.col = OAK; b.solid = true; b.emissive = false; boxes.push_back(b); }
  { Box b; b.c = vec3(float(13 - ox), 0.25f, float(4.9 - oz)); b.h = vec3(1.5f, 0.25f, 0.3f); b.yaw = 0; b.col = LARCH; b.solid = true; b.emissive = false; boxes.push_back(b); }
  for (double x : {-3.6, 0.0, 3.6, 13.0}) { Box b; b.c = vec3(float(x - ox), 3.15f, float(-2.0 - oz)); b.h = vec3(0.6f, 0.03f, 0.08f); b.yaw = 0; b.col = vec4(1, 1, 0.95f, 1); b.solid = false; b.emissive = true; boxes.push_back(b); }
  // floor and ceiling
  { Box b; b.c = vec3(float(5.8 - ox), -0.05f, float(0.8 - oz)); b.h = vec3(11.4f, 0.05f, 4.9f); b.yaw = 0; b.col = STONE; b.solid = false; b.emissive = false; boxes.push_back(b); }
  { Box b; b.c = vec3(float(5.8 - ox), 3.45f, float(0.8 - oz)); b.h = vec3(11.4f, 0.05f, 4.9f); b.yaw = 0; b.col = CEIL; b.solid = false; b.emissive = false; boxes.push_back(b); }
  // the cells' furniture: a bunk, a steel toilet (prisoncell.js), the guard's desk, the visiting desk
  for (double x : {-3.6, 0.0, 3.6}) {
    if (auto m = model("prison/bunk_bed", 0, 0)) props.push_back({m, m->fitTransform(2.0f, 3), dvec3(x - 0.9 - ox, 0, -3.3 - oz), PI / 2, true, vec2(1.0f, 0.45f)});
    if (auto m = model("prison/cell_toilet", 0, 0)) props.push_back({m, m->fitTransform(0.7f, 1), dvec3(x + 1.2 - ox, 0, -3.5 - oz), 0, true, vec2(0.3f)});
  }
  if (auto m = model("prison/guard_desk", 0, 0)) props.push_back({m, m->fitTransform(1.6f, 3), dvec3(7.4 - ox, 0, 2.8 - oz), PI, true, vec2(0.8f, 0.4f)});
  if (auto m = model("prison/visit_desk", 0, 0)) props.push_back({m, m->fitTransform(1.6f, 3), dvec3(-3.6 - ox, 0, 1.2 - oz), 0, true, vec2(0.8f, 0.35f)});
  exitLocal = dvec3(16.6 - ox, 0, 2.6 - oz);
  spawnLocal = dvec3(15.6 - ox, 0, 2.6 - oz);
  spawnYaw = -PI / 2;
  lightTint = vec3(0.92f, 0.96f, 1.0f);
}

void Interiors::buildHospital() {
  // hospitalroom.js: the WARD behind (z -5.8 .. 1.7) through a wide opening, the LOBBY at the front (z 1.9 .. 5.8)
  halfX = vec2(7.2f); halfZ = vec2(6.0f);
  ceiling = 3.0;
  wallSeg(-7, -5.9, 7, -5.9, 0.2, 0, 3, PLASTER);
  wallSeg(-7, 5.9, -1.2, 5.9, 0.2, 0, 3, PLASTER);
  wallSeg(1.2, 5.9, 7, 5.9, 0.2, 0, 3, PLASTER);
  wallSeg(-7.1, -5.9, -7.1, 5.9, 0.2, 0, 3, PLASTER);
  wallSeg(7.1, -5.9, 7.1, 5.9, 0.2, 0, 3, PLASTER);
  wallSeg(-7, 1.8, -2.5, 1.8, 0.15, 0, 3, LARCH);
  wallSeg(2.5, 1.8, 7, 1.8, 0.15, 0, 3, LARCH);
  { Box b; b.c = vec3(0, -0.05f, 0); b.h = vec3(7.2f, 0.05f, 6.0f); b.yaw = 0; b.col = LINO; b.solid = false; b.emissive = false; boxes.push_back(b); }
  { Box b; b.c = vec3(0, 3.05f, 0); b.h = vec3(7.2f, 0.05f, 6.0f); b.yaw = 0; b.col = WHITE; b.solid = false; b.emissive = false; boxes.push_back(b); }
  for (double x : {-5.1, -1.7, 1.7, 5.1}) {
    if (auto m = model("hospital/hospital_bed", 0, 0)) props.push_back({m, m->fitTransform(2.1f, 3), dvec3(x, 0, -4.6), PI, true, vec2(0.5f, 1.05f)});
    else { Box b; b.c = vec3(float(x), 0.3f, -4.6f); b.h = vec3(0.5f, 0.3f, 1.05f); b.yaw = 0; b.col = WHITE; b.solid = true; b.emissive = false; boxes.push_back(b); }
    if (auto m = model("hospital/bedside_cabinet", 0, 0)) props.push_back({m, m->fitTransform(0.8f, 1), dvec3(x + 0.95, 0, -5.4), PI, true, vec2(0.25f)});
    if (auto m = model("hospital/iv_stand", 0, 0)) props.push_back({m, m->fitTransform(1.9f, 1), dvec3(x - 0.9, 0, -5.2), 0, false, vec2(0.2f)});
    { Box b; b.c = vec3(float(x), 2.95f, -4.6f); b.h = vec3(0.5f, 0.03f, 0.12f); b.yaw = 0; b.col = vec4(1, 0.96f, 0.88f, 1); b.solid = false; b.emissive = true; boxes.push_back(b); }
  }
  if (auto m = model("hospital/reception_desk", 0, 0)) props.push_back({m, m->fitTransform(2.4f, 3), dvec3(-4.0, 0, 3.6), PI / 2, true, vec2(0.5f, 1.2f)});
  if (auto m = model("hospital/waiting_bench", 0, 0)) props.push_back({m, m->fitTransform(1.8f, 3), dvec3(4.5, 0, 5.2), PI, true, vec2(0.9f, 0.3f)});
  if (auto m = model("hospital/medicine_cabinet", 0, 0)) props.push_back({m, m->fitTransform(1.9f, 1), dvec3(6.6, 0, -1.0), -PI / 2, true, vec2(0.3f, 0.5f)});
  exitLocal = dvec3(0, 0, 5.5);
  spawnLocal = dvec3(-1.7 + 0.9, 0, -3.6);
  spawnYaw = 0;
  lightTint = vec3(1.0f, 0.96f, 0.9f);
}

void Interiors::buildChalet() {
  // chaletroom.js on chaletplan.js: the ground floor's walls (split at the windows and doors), oak floor, larch ceiling
  const PlayData& D = *c_.data;
  const auto& M = D.chaletModel;
  double G = D.chaletPlan.floorY;
  halfX = vec2(float(M.IX)); halfZ = vec2(float(M.IZ));
  ceiling = D.chaletPlan.ceilingY - G;
  for (const ChaletWall& w : D.chaletPlan.walls) wallSeg(w.ax, w.az, w.bx, w.bz, w.t, w.y0 - G, w.y1 - G, w.t > 0.2 ? PLASTER : vec4(0.86f, 0.80f, 0.70f, 1));
  { Box b; b.c = vec3(0, -0.05f, 0); b.h = vec3(float(M.HX), 0.05f, float(M.HZ)); b.yaw = 0; b.col = OAK; b.solid = false; b.emissive = false; boxes.push_back(b); }
  { Box b; b.c = vec3(0, float(ceiling + 0.05), 0); b.h = vec3(float(M.HX), 0.05f, float(M.HZ)); b.yaw = 0; b.col = LARCH; b.solid = false; b.emissive = false; boxes.push_back(b); }
  // the stair's run (chaletplan.js STAIR) as a block
  for (const Rect2& r : D.chaletPlan.blocks) {
    if (r.z1 - r.z0 < 2) continue;   // (the door's swing is not solid)
    Box b; b.c = vec3(float((r.x0 + r.x1) / 2), 0.8f, float((r.z0 + r.z1) / 2)); b.h = vec3(float((r.x1 - r.x0) / 2), 0.8f, float((r.z1 - r.z0) / 2)); b.yaw = 0; b.col = LARCH; b.solid = true; b.emissive = false; boxes.push_back(b);
  }
  exitLocal = dvec3(M.IX - 0.35, 0, M.doorZ);
  spawnLocal = dvec3(M.IX - 1.1, 0, M.doorZ);
  spawnYaw = -PI / 2;
  lightTint = vec3(1.0f, 0.84f, 0.62f);
}

// A room exported from the web game (export_rooms.mjs: the scene the JS module builds, as one model): its own collision
// as interior.js walks it (the room's bounds, the furniture's circles, the counter), where you come in, the door.
std::shared_ptr<ShopModels> Interiors::made(bool skiShop) {
  std::shared_ptr<ShopModels>& m = madeOf_[skiShop ? 0 : 1];
  if (!m && c_.assets && c_.data) {
    const RoomDef& d = skiShop ? c_.data->shop : c_.data->autohaus;
    if (d.ok) m = shopModels(*c_.assets, d, skiShop);
  }
  return m;
}

void Interiors::buildExported(const RoomDef& d, const std::string& id) {
  def_ = &d;
  halfX = vec2(float(d.W / 2)); halfZ = vec2(float(d.D / 2));
  ceiling = d.H;
  made_ = made(id == "shop");
  if (c_.roomModel) { mesh_ = c_.roomModel(made_ ? id + "_skis" : id); meshLit_ = c_.roomModel(made_ ? id + "_skis:noshadow" : id + ":noshadow"); }
  auto wall = [&](double x, double z, double hw, double hd) { Collider c; c.x = x; c.z = z; c.hw = hw; c.hd = hd; c.rot = 0; walls_.push_back(c); };
  const double x0 = d.bounds[0] - 0.3, x1 = d.bounds[1] + 0.3, z0 = d.bounds[2] - 0.3, z1 = d.bounds[3] + 0.3;   // (the player's own radius: 0.3)
  wall(x0 - 1, 0, 1, d.D); wall(x1 + 1, 0, 1, d.D); wall(0, z0 - 1, d.W, 1); wall(0, z1 + 1, d.W, 1);
  level_ = 0;
  // (the counter: nobody gets behind it; interior.js stops you 0.35 m short of its front along its whole length)
  if (d.hasCounter) wall((d.counter[0] + x1) / 2, (d.counter[2] + d.counter[3]) / 2, (x1 - d.counter[0]) / 2 + 0.05, (d.counter[3] - d.counter[2]) / 2);
  spawnLocal = dvec3(d.spawnX, 0, d.spawnZ);
  spawnYaw = d.spawnYaw;
  exitLocal = dvec3(0, 0, d.D / 2 - 0.5);
  for (const RoomDef::Hit& h : d.hits) if (h.kind == "door") exitLocal = dvec3((h.bmin.x + h.bmax.x) / 2, 0, (h.bmin.z + h.bmax.z) / 2);
  // the room's own lamps: their colours and strengths together make its light (the web game lights it with them)
  vec3 sum(0);
  float wsum = 0;
  for (const RoomDef::Light& l : d.lights) if (l.type == 0 || l.type == 1) { sum += l.color * l.intensity; wsum += l.intensity; }
  lightTint = wsum > 0 ? sum / wsum : vec3(1.0f, 0.82f, 0.6f);
  lightTint /= std::max(0.05f, std::max(lightTint.x, std::max(lightTint.y, lightTint.z)));
  lightLevel = 1;
}

const RoomDef::Hit* Interiors::aim(const dvec3& eye, const vec3& dir, double reach) const {
  if (!def_) return nullptr;
  const dvec3 o = toLocal(eye), d(dir);
  const RoomDef::Hit* best = nullptr;
  double bt = reach;
  for (const RoomDef::Hit& h : def_->hits) {
    if (h.up && level_ != 2) continue;   // (the cars upstairs: from up there)
    if (made_ && h.kind == "outfits" && h.bmin.z > 3) continue;   // (the old wardrobe by the window: gone)
    double t0 = 0, t1 = bt;
    bool ok = true;
    for (int k = 0; k < 3 && ok; k++) {
      if (std::fabs(d[k]) < 1e-9) { ok = o[k] >= h.bmin[k] && o[k] <= h.bmax[k]; continue; }
      double a = (h.bmin[k] - o[k]) / d[k], b = (h.bmax[k] - o[k]) / d[k];
      if (a > b) std::swap(a, b);
      t0 = std::max(t0, a); t1 = std::min(t1, b);
      ok = t0 <= t1;
    }
    if (ok && t0 > 1e-6 && t0 < bt) { bt = t0; best = &h; }   // (from inside a box its faces look away: no hit, as three's ray)
  }
  return best;
}

bool Interiors::aimSpot(const std::string& kind, const std::string& id, dvec3& stand, double& yaw) const {
  if (!def_) return false;
  for (const RoomDef::Hit& h : def_->hits) {
    if (h.kind != kind || (!id.empty() && h.id != id)) continue;
    const dvec3 c = (h.bmin + h.bmax) * 0.5;
    // toward the middle of the room from it, kept inside the bounds
    dvec3 p(c.x, 0, c.z);
    const double dx = h.bmax.x - h.bmin.x, dz = h.bmax.z - h.bmin.z;
    if (dz < dx) p.z += (c.z > 0 ? -1 : 1) * (dz / 2 + 1.7); else p.x += (c.x > 0 ? -1 : 1) * (dx / 2 + 1.7);
    p.x = clamp(p.x, def_->bounds[0] + 0.1, def_->bounds[1] - 0.1); p.z = clamp(p.z, def_->bounds[2] + 0.1, def_->bounds[3] - 0.1);
    stand = toWorld(p.x, 0, p.z);
    yaw = std::atan2(c.x - p.x, c.z - p.z);
    return true;
  }
  return false;
}

void Interiors::addPeople(People& people) const {
  if (!def_ || !def_->hasClerk) return;
  // (somebody with a face behind the counter, no helmet and goggles: the old hand of the ski shop, the car salesman)
  int k = people.kind(c_.data && def_ == &c_.data->shop ? "fan_elder" : c_.data && def_ == &c_.data->autohaus && people.kind("seller") >= 0 ? "seller" : def_->clerkChar);
  if (k < 0) k = people.kind(def_->clerkChar);
  if (k < 0 && !people.skierKinds.empty()) k = people.skierKinds[0];
  if (k < 0) return;
  Person q;
  q.kind = k; q.pos = toWorld(def_->clerkX, 0, def_->clerkZ); q.yaw = std::isfinite(clerkYaw) ? clerkYaw : def_->clerkYaw; q.anim = PAnim::Idle; q.speed = 0;
  people.add(q);
}

void Interiors::crosshair(Ui& ui) {
  // (style.css #crosshair: 6 px, white 95 %, a 1.5 px ring of black 35 %)
  const float d = ui.dpr(), cx = float(ui.width()) / 2, cy = float(ui.height()) / 2;
  ui.circle(cx, cy, 4.5f * d, vec4(0, 0, 0, 0.35f));
  ui.circle(cx, cy, 3 * d, vec4(1, 1, 1, 0.95f));
}

// interior.js updateLight: the daylight through the windows follows the sun outside (soft at dawn and dusk, off at
// night, dimmer under cloud), the sky light with it, the lanterns glow a little brighter after dark, the stove flickers
float Interiors::roleScale(const RoomDef::Light& l) const {
  switch (l.role) {
    case 1: return day_ * (1 - cloud_ * 0.55f);
    case 2: return (0.4f + 0.25f * day_) / 0.55f;
    case 3: return (5 + (1 - day_) * 1.5f) / 5;
    case 4: { const double t = c_.now; return float(0.85 + std::sin(t * 7.3) * 0.08 + std::sin(t * 13.1 + 1.7) * 0.05 + std::sin(t * 2.1) * 0.04); }
    default: return 1;
  }
}

void Interiors::rebuild() {
  std::vector<std::pair<Geo, Material>> parts;
  Geo all, glow;
  for (const Box& b : boxes) {
    if (b.col.w <= 0) continue;
    Geo g = boxGeo(2 * b.h.x, 2 * b.h.y, 2 * b.h.z);
    g.col.assign(g.pos.size(), vec3(b.col));
    g.transform(glm::translate(mat4(1), b.c) * glm::rotate(mat4(1), b.yaw, vec3(0, 1, 0)));
    (b.emissive ? glow : all).append(g);
  }
  Material m; m.metallic = 0; m.roughness = 0.85f; m.vertexColor = true;
  if (!all.empty()) parts.push_back({std::move(all), m});
  Material e = m; e.emissive = vec3(3.0f);
  if (!glow.empty()) parts.push_back({std::move(glow), e});
  if (def_) return;   // (an exported room: its model is the room)
  mesh_.reset();
  if (!parts.empty() && c_.dev) mesh_ = buildModel(*c_.dev, parts, "interior");
}

void Interiors::prepare(Beside& b) {
  // (Dec 30 2026, the user: "main important thing is no stutters": the first step into the Autohaus stood still for 0.35 s)
  beside_ = &b;
  if (!c_.dev || !c_.data) return;
  auto make = [&](int k, const char* name, std::function<std::shared_ptr<RoomDecor>(gfx::Device&)> f) {
    if (decors_[k]) return;
    auto got = std::make_shared<std::shared_ptr<RoomDecor>>();
    b.add(name, [got, f](gfx::DeferDevice& d) { *got = f(d); }, [this, k, got] { decors_[k] = *got; });
  };
  const PlayData* pd = c_.data;
  const FontSet* fonts = c_.fonts;
  if (pd->autohaus.ok) make(1, "showroom decor", [=](gfx::Device& d) { return decorShowroom(d, fonts, pd->autohaus); });
  if (pd->shop.ok) make(0, "shop decor", [=](gfx::Device& d) { return decorShop(d, fonts, pd->shop); });
  if (pd->chaletRoom.ok) make(2, "chalet decor", [=](gfx::Device& d) { return decorChalet(d, fonts, pd->chaletRoom); });
}

void Interiors::enter(Room r, std::function<void()> onLeave) {
  room_ = r;
  onLeave_ = std::move(onLeave);
  boxes.clear(); props.clear(); walls_.clear();
  dbg_ = false;
  def_ = nullptr; made_.reset(); mesh_.reset(); meshLit_.reset(); ch_ = nullptr; pr_ = nullptr; chDoors_.clear(); furnitureLamps.clear();
  clerkYaw = std::nan(""); decor.reset(); level_ = 0;
  origin_ = dvec3(r == Room::Prison ? -21000 : r == Room::Hospital ? -21100 : r == Room::Shop ? -21300 : r == Room::Autohaus ? -21400 : -21200, 0, -21000);
  floorY_ = c_.world->height(origin_.x, origin_.z) + 80;
  look_ = nullptr; shell_.reset();
  if (r == Room::Prison && c_.data && c_.data->prisonDef.ok && c_.data->prisonRoom.ok && c_.roomModel && c_.roomModel("prison")) buildPrisonExported();   // (prison.js's room, walked as it is there)
  else if (r == Room::Prison) {
    buildPrison();
    // (the police station as prison.js builds it, exported: drawn in place of the boxes, which stay as the walls)
    if (c_.data && c_.data->prisonRoom.ok && c_.data->prisonRoom.hasShell && c_.roomModel) { shell_ = c_.roomModel("prison"); if (shell_) look_ = &c_.data->prisonRoom; }
  }
  else if (r == Room::Hospital) buildHospital();
  else if (r == Room::Shop && c_.data && c_.data->shop.ok) buildExported(c_.data->shop, "shop");
  else if (r == Room::Autohaus && c_.data && c_.data->autohaus.ok) buildExported(c_.data->autohaus, "autohaus");
  else if (c_.data && c_.data->chaletRoom.ok && c_.roomModel && c_.roomModel("chalet")) buildChaletExported();   // (chaletroom.js's house)
  else buildChalet();
  if (!ch_ && !pr_) rebuild();
  if (c_.dev && (def_ || ch_)) {
    std::shared_ptr<RoomDecor>& d = decors_[ch_ ? 2 : r == Room::Shop ? 0 : 1];
    if (!d && beside_) beside_->finish(ch_ ? "chalet decor" : r == Room::Shop ? "shop decor" : "showroom decor");
    if (!d && !made_) d = ch_ ? decorChalet(*c_.dev, c_.fonts, *ch_) : r == Room::Shop ? decorShop(*c_.dev, c_.fonts, *def_) : decorShowroom(*c_.dev, c_.fonts, *def_);
    decor = d;
  }
  if (made_) decor.reset();
  c_.scenery->noTrees = true;
  Player& pl = *c_.player;
  prevView_ = int(pl.view);
  pl.setSkisOn(false);
  dvec3 sp = toWorld(spawnLocal.x, 0, spawnLocal.z);
  if (pl.mode == PlayerMode::Sit) pl.standUp(sp.x, sp.z, spawnYaw);
  pl.teleport(sp.x, sp.z, spawnYaw);
  pl.pos.y = floorY_; pl.prevPos = pl.renderPos = pl.pos;
  pl.view = Player::View::First;
}

void Interiors::leave() {
  if (room_ == Room::None) return;
  room_ = Room::None;
  def_ = nullptr; look_ = nullptr; shell_.reset(); walls_.clear(); ch_ = nullptr; pr_ = nullptr; chDoors_.clear();
  c_.scenery->noTrees = false;
  c_.player->view = Player::View(prevView_);
  made_.reset(); mesh_.reset(); meshLit_.reset(); decor.reset();
  auto f = std::move(onLeave_);
  onLeave_ = nullptr;
  if (f) f();
}

bool Interiors::atExit(const dvec3& p) const {
  if (room_ == Room::None) return false;
  dvec3 l = toLocal(p);
  return std::hypot(l.x - exitLocal.x, l.z - exitLocal.z) < 1.4;
}

void Interiors::fillColliders(std::vector<Collider>& out) const {
  if (room_ == Room::None) return;
  if (pr_) { prisonColliders(out); return; }
  if (ch_) {
    chaletColliders(out);
    if (chLevel_ == 1) return;
    // (your furniture: on the floor it stands on)
    for (const Prop& p : props) {
      if (!p.solid || (p.local.y > (ch_->FL - ch_->G) / 2) != (chLevel_ == 2)) continue;
      Collider c;
      c.x = origin_.x + p.local.x; c.z = origin_.z + p.local.z; c.hw = p.half.x; c.hd = p.half.y; c.rot = -p.yaw;
      out.push_back(c);
    }
    return;
  }
  for (Collider c : walls_) { c.x += origin_.x; c.z += origin_.z; out.push_back(c); }
  if (def_) {
    // an exported room's furniture, by the floor you are on; the showroom's stair (carrentalroom.js walk): in at its
    // foot from the front, up to the mezzanine at its head, the balustrade along the mezzanine's edge
    const RoomDef& d = *def_;
    auto circle = [&](const RoomDef::Circle& o) { Collider c; c.x = origin_.x + o.x; c.z = origin_.z + o.z; c.r = o.r; out.push_back(c); };
    auto wall = [&](double x0, double x1, double z0, double z1) { Collider c; c.x = origin_.x + (x0 + x1) / 2; c.z = origin_.z + (z0 + z1) / 2; c.hw = (x1 - x0) / 2; c.hd = (z1 - z0) / 2; c.rot = 0; out.push_back(c); };
    if (d.hasStair) {
      const dvec3 p = toLocal(c_.player->pos);
      const double x0 = d.stair[0], x1 = d.stair[1], z0 = d.stair[2], z1 = d.stair[3];
      const bool inX = p.x < x1 - 0.1 && p.x > x0 + 0.1;
      if (level_ == 0 && inX && p.z < z1 + 0.05 && p.z > z1 - 0.6) level_ = 1;
      else if (level_ == 1 && p.z > z1 + 0.1) level_ = 0;
      else if (level_ == 1 && p.z < z0 - 0.05) level_ = 2;
      else if (level_ == 2 && inX && p.z > z0 + 0.05) level_ = 1;
      constexpr double SIDE = 0.35;   // (its stone sides)
      if (level_ == 0) {
        for (const auto& o : made_ ? made_->round : d.obstacles) circle(o);
        wall(x0 - SIDE, x0, z0 - 0.3, z1 + 0.1); wall(x1, x1 + SIDE, z0 - 0.3, z1 + 0.1);
        wall(x0 - SIDE, x1 + SIDE, z0 - 0.5, z0 - 0.3);   // (its back, under its head)
      } else {
        if (level_ == 2) {
          for (const auto& o : made_ ? made_->roundUp : d.obstaclesUp) circle(o);
          if (made_) for (const auto& q : made_->solidsUp) wall(q[0], q[1], q[2], q[3]);
        }
        // the flight's sides, the balustrade to both walls
        wall(x0 - SIDE, x0, z0 - 0.1, z1 + 0.3); wall(x1, x1 + SIDE, z0 - 0.1, z1 + 0.3);
        wall(-d.W / 2, x0, d.MZ, d.MZ + 0.1); wall(x1, d.W / 2, d.MZ, d.MZ + 0.1);
      }
    } else for (const auto& o : made_ ? made_->round : d.obstacles) circle(o);
    if (made_ && level_ == 0) for (const auto& q : made_->solids) wall(q[0], q[1], q[2], q[3]);
  }
  if (decor && level_ == 0)
    for (const auto& q : decor->solids) { Collider c; c.x = origin_.x + (q[0] + q[1]) / 2; c.z = origin_.z + (q[2] + q[3]) / 2; c.hw = (q[1] - q[0]) / 2; c.hd = (q[3] - q[2]) / 2; c.rot = 0; out.push_back(c); }
  for (const Box& b : boxes) {
    if (!b.solid) continue;
    Collider c;
    c.x = origin_.x + b.c.x; c.z = origin_.z + b.c.z;
    c.hw = b.h.x; c.hd = b.h.z; c.rot = -b.yaw;
    c.top = floorY_ + b.c.y + b.h.y;
    if (b.c.y + b.h.y < 0.25) continue;   // (floor slabs)
    if (b.c.y - b.h.y > 1.6) continue;    // (lintels over doors and windows)
    out.push_back(c);
  }
  for (const Prop& p : props) {
    if (!p.solid) continue;
    Collider c;
    c.x = origin_.x + p.local.x; c.z = origin_.z + p.local.z;
    c.hw = p.half.x; c.hd = p.half.y; c.rot = -p.yaw;
    c.top = floorY_ + 0.6;
    out.push_back(c);
  }
}

void Interiors::drawDecor(Renderer& r, const dvec3& o) {
  if (!decor) return;
  if (decor->model) r.submitModel(*decor->model, o, mat4(1), nullptr, true);
  if (decor->small) r.submitModel(*decor->small, o, mat4(1), nullptr, false);
  size_t lamps = decor->lamps.size();
  if (def_) for (const RoomDef::Light& l : def_->lights) lamps += l.type == 0 || l.type == 1;
  lampK_ = lamps ? std::min(1.f, float(r.settings().maxLights) / float(lamps)) : 1.f;
  for (const RoomDecor::Lamp& l : decor->lamps) {
    PointLight q;
    q.pos = o + dvec3(l.pos); q.color = l.color; q.range = l.range; q.dir = l.dir; q.cosOuter = l.cosOuter; q.cosInner = l.cosInner;
    r.addLight(q);
  }
}

void Interiors::draw(Renderer& r) {
  if (room_ == Room::None) return;
  if (ch_) { chaletDraw(r); return; }
  dvec3 o = toWorld(0, 0, 0);
  if (shell_ && look_) {
    r.submitModel(*shell_, toWorld(look_->shell.x, look_->shell.y, look_->shell.z), mat4(1), nullptr, true);
    if (pr_) for (const auto& m : office_) r.submitModel(*m, toWorld(0, 0, 0), mat4(1), nullptr, true);
    for (const RoomDef::Light& l : look_->lights) {
      if (l.type != 0 && l.type != 1) continue;
      const float reach = l.type == 1 ? float(std::max(1.0, l.p.y * l.p.y / 4.0)) : 1.f;
      PointLight q;
      q.pos = toWorld(l.p.x + look_->shell.x, l.p.y + look_->shell.y, l.p.z + look_->shell.z); q.color = l.color * std::min(6.f, l.intensity / reach) * ROOM_LAMP; q.range = l.distance > 0 ? l.distance : 12;
      r.addLight(q);
    }
    return;
  }
  if (made_) for (size_t i = 0; i < made_->parts.size(); i++) r.submitModel(*made_->parts[i], o, mat4(1), nullptr, i >= made_->house);   // (the house itself casts none: the lamps stand under its ceiling)
  if (mesh_) r.submitModel(*mesh_, o, mat4(1), nullptr, true);
  if (meshLit_) r.submitModel(*meshLit_, o, mat4(1), nullptr, false);
  drawDecor(r, o);
  const bool shop = def_ && c_.data && def_ == &c_.data->shop, hall = def_ && c_.data && def_ == &c_.data->autohaus;
  if (def_)
    for (const RoomDef::Light& l : def_->lights) {
      if (l.type != 0 && l.type != 1) continue;
      PointLight q;
      // (three.js lamps are in candela: a spot high under a hall's roof is much stronger than a lantern at head height
      // for the same light on the floor: its strength at the floor counts here)
      const float reach = l.type == 1 ? float(std::max(1.0, l.p.y * l.p.y / 4.0)) : 1.f;
      q.pos = toWorld(l.p.x, l.p.y, l.p.z); q.color = l.color * std::min(6.f, l.intensity * roleScale(l) / reach) * ROOM_LAMP; q.range = l.distance > 0 ? l.distance : 12;
      if (shop) {
        // (the ski shop: its lamps as three lights them, I / d^decay, here I / (d^2 + 1): the same at 2.5 m, the
        // distance from a lantern to the floor, the counter, the wall; its spots as three's: the cone toward the
        // target, the soft edge the penumbra: the picture lights wash the ski wall, the sconce the podium, and no
        // longer the ceiling and the counter round them)
        q.color = l.color * (l.intensity * roleScale(l) * 7.25f / std::pow(2.5f, l.decay) * SHOP_LAMP);
        if (l.type == 1 && l.angle > 0) { q.dir = l.dir; q.cosOuter = std::cos(l.angle); q.cosInner = std::cos(l.angle * (1 - l.penumbra)); }
      }
      if (hall && l.type == 1 && l.angle > 0) {
        // (the Autohaus: its spots under the roof as three's cones too, as bright on the floor and the cars as there
        // (I / d^decay at the floor's distance), a little less for this renderer's exposure. Before, they shone all
        // round and at a tenth of it: a dim, even brown with no pools of light on the cars)
        const float d = float(std::max(1.5, l.p.y - (l.p.z < def_->MZ && l.p.y > def_->FL ? def_->FL : 0)));
        q.color = l.color * (l.intensity * roleScale(l) * (d * d + 1) / std::pow(d, l.decay) * HALL_LAMP);
        q.range = std::max(q.range, d * 2.2f);
        q.dir = l.dir; q.cosOuter = std::cos(std::min(1.3f, l.angle * 1.25f)); q.cosInner = std::cos(l.angle * (1 - l.penumbra));
      }
      r.addLight(q);
    }
  if (def_ && !def_->panes.empty() && c_.shapes) {
    // (the web room is its own scene on a dark background: here the quiet spot's sky would show through the door's
    // gaps and past the glass: the room's background colour behind its walls)
    const float W = float(def_->W) + 1.6f, D = float(def_->D) + 1.6f, H = float(def_->H) + 1.0f;
    const vec4 bgc(def_->background, 1);
    auto quad = [&](const vec3& c, float yaw, float w, float h) { c_.shapes->oriented(r, Shapes::Kind::Quad, o, glm::translate(mat4(1), c) * glm::rotate(mat4(1), yaw, vec3(0, 1, 0)) * glm::scale(mat4(1), vec3(w, h, 1)), bgc, 0, false); };
    quad(vec3(0, H / 2 - 0.5f, D / 2), float(PI), W, H);
    quad(vec3(0, H / 2 - 0.5f, made_ && made_->front < 99 ? -13.2f : -D / 2), 0, W, H);   // (past the workshop behind its window)
    quad(vec3(W / 2, H / 2 - 0.5f, 0), float(-PI / 2), D, H);
    quad(vec3(-W / 2, H / 2 - 0.5f, 0), float(PI / 2), D, H);
  }
  auto hands = [&](const mat4& clock) {
    // (interior.js wallClock / updateLight: the hour hand 0.008 x 0.12 x 0.016, the minute hand 0.006 x 0.18 x 0.01,
    // both from just below the middle, dark iron; the game's time)
    const double h = c_.hour;
    const float ah = float(-(std::fmod(h, 12.0) / 12) * 2 * PI), am = float(-(h - std::floor(h)) * 2 * PI);
    const vec4 ink(hexColor("#1a120b"), 1);
    c_.shapes->oriented(r, Shapes::Kind::Box, o, clock * glm::rotate(mat4(1), ah, vec3(0, 0, 1)) * glm::translate(mat4(1), vec3(0, -0.01f, 0)) * glm::scale(mat4(1), vec3(0.008f, 0.12f, 0.016f)), ink, 0, false);
    c_.shapes->oriented(r, Shapes::Kind::Box, o, clock * glm::rotate(mat4(1), am, vec3(0, 0, 1)) * glm::translate(mat4(1), vec3(0, -0.01f, -0.004f)) * glm::scale(mat4(1), vec3(0.006f, 0.18f, 0.01f)), ink, 0, false);
  };
  if (c_.shapes) {
    if (def_ && def_->hasClock) hands(def_->clock);
    if (decor) for (const mat4& clock : decor->clocks) hands(clock);
  }
  for (const Prop& p : props) {
    if (!p.model) continue;
    dvec3 w = toWorld(p.local.x, p.local.y, p.local.z);
    r.submitModel(*p.model, w, glm::rotate(mat4(1), float(p.yaw), vec3(0, 1, 0)) * p.fit, nullptr, true);
  }
}

void Interiors::camera(Camera& cam) const {
  if (!ch_ && !pr_) return;
  const dvec3& p = c_.player->renderPos;
  // (prison.js update: 1.62 m, a bob with your steps)
  cam.pos = ch_ ? dvec3(p.x, chEye_, p.z) : dvec3(p.x, floorY_ + pr_->eye + std::sin(prT_ * 9) * std::min(1.0, c_.player->speed() / 2.2) * 0.025, p.z);
  cam.fovY = 70; cam.nearZ = 0.05f;
  if (dbg_) cam.lookAt(cam.pos, cam.pos + dvec3(std::sin(dbgYaw_) * std::cos(dbgPitch_), std::sin(dbgPitch_), std::cos(dbgYaw_) * std::cos(dbgPitch_)));
}

void Interiors::debugLook(double x, double z, double yaw, double pitch, int level) {
  if (!ch_ && !pr_) return;
  dbg_ = true; dbgYaw_ = yaw; dbgPitch_ = pitch;
  if (ch_ && level >= 0) chLevel_ = level;
  chPrev_ = dvec3(x, 0, z);
  Player& pl = *c_.player;
  const dvec3 w = toWorld(x, 0, z);
  pl.teleport(w.x, w.z, yaw);
  pl.pos.y = deck(w.x, w.z); pl.prevPos = pl.renderPos = pl.pos;
  if (ch_) chEye_ = pl.pos.y + ch_->eye;
}

Lighting Interiors::lighting(const Lighting& outside) const {
  if (ch_) return chaletLighting(outside);
  Lighting L = outside;
  if (const RoomDef* D = def_ ? def_ : look_) {
    // an exported room: the web game's own lights: its hemisphere light as the sky / ground, its directional light (the
    // daylight through the windows) as the key light; the lanterns and spots are point lights (draw())
    L.sunDir = glm::normalize(vec3(0.3f, 0.9f, 0.2f));
    L.sunColor = lightTint; L.sunIntensity = 0;
    L.sky = lightTint * 0.5f; L.ground = lightTint * 0.3f;
    day_ = 1 - clamp(outside.night, 0.f, 1.f); cloud_ = clamp(outside.cloud, 0.f, 1.f);
    for (const RoomDef::Light& l : D->lights) {
      const float k = roleScale(l);
      // (the made shops: that light from the ceiling, nearly straight down: everything stands in its own soft shadow and
      // no lamp, cord or rail draws a streak across the walls)
      if (l.type == 2) { L.sunDir = made_ ? glm::normalize(vec3(0.07f, 1, 0.05f)) : glm::normalize(vec3(l.p)); L.sunColor = l.color; L.sunIntensity = l.intensity * k * ROOM_SUN; }
      // (the shop: the hemisphere's ground colour as the web room sets it, a dark brown, so the walls get half the
      // sky's light and the lanterns make the pools, and its strength as three's (x SHOP_SKY): with its RoomEnvironment
      // below the room is as bright as the web game's; before, the ground was the sky's own colour at 55 %: lit flat)
      else if (l.type == 3) {
        const bool shop = D == &c_.data->shop;
        const float s = l.intensity * k * ROOM_SKY * (shop ? SHOP_SKY : 1.f);
        L.sky = l.color * s; L.ground = (shop && l.ground.x >= 0 ? l.ground : l.color * 0.55f) * s;
      }
    }
    L.fogDensity = 0;
    L.night = 1;
    L.interior = true;
    // (the ski shop: interior.js scene.environment = RoomEnvironment at environmentIntensity 0.22: a neutral light
    // beside the lanterns' warm one, the wood brown rather than orange, the jackets' and skis' colours true)
    if (D == &c_.data->shop) L.roomEnv = 0.22f * SHOP_ENV;
    // (the Autohaus: the light lines and the glass front in the paint and the polished floor; by night the lamps alone)
    if (D == &c_.data->autohaus) L.roomEnv = 0.16f + 0.20f * day_ * (1 - 0.3f * cloud_);
    // (the Autohaus on the lower presets: not all of its spots are lit at once, a brighter fill in their place)
    if (D == &c_.data->autohaus || D == &c_.data->shop) { const float k = 1 + 0.8f * (1 - lampK_); L.sky *= k; L.ground *= k; }
    return L;
  }
  if (decor && decor->sun) {
    // the medical centre: closed but for its windows, so the sun out there (turned into the room's frame) comes in through
    // them, their bars on the floor; the ceiling's lamps make the rest, over a soft fill that follows the day
    const vec3 s = glm::normalize(outside.sunDir);
    const float cy = float(std::cos(decor->yaw)), sy = float(std::sin(decor->yaw)), day = 1 - clamp(outside.night, 0.f, 1.f);
    L.sunDir = vec3(s.x * cy - s.z * sy, s.y, s.x * sy + s.z * cy);
    L.sunIntensity = outside.sunIntensity * 0.8f;   // (through the glass)
    const vec3 fill = lightTint * (0.24f + 0.42f * (1 - lampK_)) + vec3(0.86f, 0.95f, 1.06f) * (0.11f * day);   // (lamps left out: more of it)
    L.sky = fill; L.ground = fill * 0.78f;
    L.fogDensity = 0;
    L.night = 1;
    L.interior = true;
    return L;
  }
  L.sunDir = glm::normalize(vec3(0.3f, 0.9f, 0.2f));
  L.sunColor = lightTint;
  L.sunIntensity = 1.2f * lightLevel;
  L.sky = lightTint * 0.55f * lightLevel;
  L.ground = lightTint * 0.38f * lightLevel;
  L.fogDensity = 0;
  L.night = 1;   // (lit windows / lamps glow)
  L.interior = true;
  return L;
}

} // namespace sl

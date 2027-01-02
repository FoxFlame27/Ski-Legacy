#include "game/shop_walk.h"
#include "game/kit_look.h"
#include "world/screen_spot.h"
#include "core/log.h"
#include "engine/beside.h"
#include "engine/beside_assets.h"
#include "engine/mesh_kit.h"
#include "game/people.h"
#include "player/player.h"
#include "world/resort.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace sl {

struct ShopWalk::Plan {
  std::string what;
  float x0, y0;
  int W, H;
  float height;
  struct Door { float x, y; int side; float sx, sy; };
  struct Lamp { float x, y, z, watt, r, g, b; };
  std::vector<Door> doors;
  std::vector<Lamp> lamps;
  std::vector<uint16_t> runs;
  mutable std::vector<float> gap;   // per square: how far the nearest solid one is (m); made when first walked in
};

namespace {
constexpr double CELL = 0.05, BODY = 0.27;

// who is in there: where (plan), which way they face, sitting; staff first
struct Who { float x, y, fx, fy; bool sit; bool staff; };
const std::vector<Who>& whoIn(const std::string& w) {
  static const std::vector<std::pair<std::string, std::vector<Who>>> ALL = {
    {"bakery", {{0.90f, 1.21f, 0, -1, false, true}, {0.30f, -0.72f, 0, 1, false, false}, {1.75f, -0.95f, -0.35f, 1, false, false}}},
    {"cafe", {{0.25f, 4.33f, 0, -1, false, true}, {-0.70f, 2.55f, 0, 1, false, false}, {-3.62f, -1.56f, -1, 0, true, false}, {3.62f, 0.57f, 1, 0, true, false}, {-1.96f, -1.60f, 0, 1, true, false}, {-1.96f, -0.23f, 0, -1, true, false}}},
    {"shop_pastel", {{-3.95f, 0.85f, 0, -1, false, true}, {-0.30f, 1.05f, 0, -1, false, true}, {0.35f, -0.62f, 0, 1, false, false}, {6.55f, -0.75f, -1, -0.3f, false, true}, {-6.70f, 0.55f, -1, 0.2f, false, false}}},
    {"shop_townhouse", {{-0.95f, 1.75f, 0.25f, -1, false, true}, {-1.55f, -0.55f, -1, 0.1f, false, false}}},
    {"shop_timber", {{-3.40f, 2.55f, 0, -1, false, true}, {-2.55f, 0.55f, 0, 1, false, false}, {1.90f, -3.30f, 1, 0.5f, false, false}}},
    {"restaurant_stube", {{-3.60f, 4.10f, 0, -1, false, true}, {0.45f, 1.70f, 0.6f, -1, false, true}, {-5.03f, -1.91f, 0, 1, true, false}, {-5.03f, -0.64f, 0, -1, true, false}, {2.46f, 0.55f, 0, 1, true, false}, {2.46f, 1.82f, 0, -1, true, false}, {-2.46f, 1.82f, 0, -1, true, false}}},
    {"lift_hall", {{-0.45f, 5.45f, 0, -1, false, true}, {2.85f, 5.45f, 0, -1, false, true}, {-0.55f, 2.95f, 0, 1, false, false}, {0.35f, 2.55f, -0.2f, 1, false, false}, {5.60f, -4.90f, 1, 0.2f, false, false}}},
    {"bus_terminal", {{5.10f, 5.12f, 0, -1, false, true}, {4.65f, 3.35f, 0, 1, false, false}, {-6.72f, 1.95f, 1, 0, true, false}, {-4.68f, 1.88f, -1, 0, true, false}, {1.60f, -3.10f, 0.2f, -1, false, false}}},
  };
  static const std::vector<Who> NONE;
  for (const auto& [n, v] : ALL) if (n == w) return v;
  return NONE;
}

// the whole rooms, in pieces with a sheet each (tools/buildings/bake_lit_room.py FULL)
const std::vector<std::string>& piecesOf(const std::string& w) {
  static const std::vector<std::vector<std::string>> ALL = {
    {"village/bakery_in0", "village/bakery_in1"},
    {"village/cafe_in0", "village/cafe_in1"},
    {"village/shop_pastel_in0", "village/shop_pastel_in1", "village/shop_pastel_in2"},
    {"village/shop_townhouse_in0", "village/shop_townhouse_in1"},
    {"village/shop_timber_in0", "village/shop_timber_in1"},
    {"village/restaurant_stube_in0", "village/restaurant_stube_in1"},
    {"village/lift_hall_in0", "village/lift_hall_in1", "village/lift_hall_in2"},
    {"village/bus_terminal_in0", "village/bus_terminal_in1", "village/bus_terminal_in2"},
  };
  static const std::vector<std::string> NONE;
  for (const auto& v : ALL) if (v[0].compare(8, v[0].size() - 12, w) == 0) return v;
  return NONE;
}

// squared distances to the nearest 0 along one line (Felzenszwalb, Huttenlocher)
void nearestAlong(std::vector<float>& f, std::vector<int>& v, std::vector<float>& z, std::vector<float>& out, int n) {
  int k = 0;
  v[0] = 0; z[0] = -1e20f; z[1] = 1e20f;
  for (int q = 1; q < n; q++) {
    float s = 0;
    for (;;) {
      const int p = v[size_t(k)];
      s = ((f[size_t(q)] + float(q) * float(q)) - (f[size_t(p)] + float(p) * float(p))) / float(2 * q - 2 * p);
      if (s > z[size_t(k)] || k == 0) break;
      k--;
    }
    if (s <= z[size_t(k)]) { v[0] = q; z[0] = -1e20f; z[1] = 1e20f; k = 0; continue; }
    k++;
    v[size_t(k)] = q; z[size_t(k)] = s; z[size_t(k) + 1] = 1e20f;
  }
  k = 0;
  for (int q = 0; q < n; q++) {
    while (z[size_t(k) + 1] < float(q)) k++;
    const float d = float(q - v[size_t(k)]);
    out[size_t(q)] = d * d + f[size_t(v[size_t(k)])];
  }
}
} // namespace

const std::vector<ShopWalk::Plan>& ShopWalk::plans() {
  static const std::vector<Plan> P = {
#include "game/shop_plans.inc"
  };
  return P;
}

double ShopWalk::room(const Plan& p, double x, double y, dvec2* away) const {
  if (p.gap.empty()) {
    const int W = p.W + 2, H = p.H + 2;   // (a solid border: nobody walks out of the plan)
    std::vector<float> g(size_t(W) * size_t(H), 0.f);
    size_t i = 0; bool solid = true;
    for (uint16_t n : p.runs) { if (!solid) for (size_t k = i; k < i + n && k < size_t(p.W) * size_t(p.H); k++) g[(k / size_t(p.W) + 1) * size_t(W) + k % size_t(p.W) + 1] = 1e12f; i += n; solid = !solid; }
    const int N = std::max(W, H) + 2;
    std::vector<float> f(static_cast<size_t>(N)), z(static_cast<size_t>(N) + 1), o(static_cast<size_t>(N)); std::vector<int> v(static_cast<size_t>(N));
    for (int c = 0; c < W; c++) { for (int r = 0; r < H; r++) f[size_t(r)] = g[size_t(r) * size_t(W) + size_t(c)]; nearestAlong(f, v, z, o, H); for (int r = 0; r < H; r++) g[size_t(r) * size_t(W) + size_t(c)] = o[size_t(r)]; }
    for (int r = 0; r < H; r++) { for (int c = 0; c < W; c++) f[size_t(c)] = g[size_t(r) * size_t(W) + size_t(c)]; nearestAlong(f, v, z, o, W); for (int c = 0; c < W; c++) g[size_t(r) * size_t(W) + size_t(c)] = float(std::sqrt(double(o[size_t(c)])) * CELL); }
    p.gap = std::move(g);
  }
  const int W = p.W + 2, H = p.H + 2;
  auto at = [&](double u, double w) {
    u = std::clamp(u, 0.0, double(W) - 1.001); w = std::clamp(w, 0.0, double(H) - 1.001);
    const int i = int(u), j = int(w); const double a = u - i, b = w - j;
    auto g = [&](int c, int r) { return double(p.gap[size_t(r) * size_t(W) + size_t(c)]); };
    return (g(i, j) * (1 - a) + g(i + 1, j) * a) * (1 - b) + (g(i, j + 1) * (1 - a) + g(i + 1, j + 1) * a) * b;
  };
  const double u = (x - p.x0) / CELL + 0.5, w = (y - p.y0) / CELL + 0.5;
  if (away) *away = dvec2(at(u + 1.5, w) - at(u - 1.5, w), at(u, w + 1.5) - at(u, w - 1.5));
  return at(u, w);
}

void ShopWalk::open() {
  sites_.clear();
  const Village& v = c_.world->village();
  for (const Village::ShopRoom& r : v.shopRooms()) {
    Site s;
    s.what = r.what.substr(8, r.what.size() - 12);   // ("village/<shop>_lit")
    for (const Plan& p : plans()) if (p.what == s.what) s.plan = &p;
    if (!s.plan) continue;
    s.M = r.M; s.inv = glm::inverse(r.M); s.floor = r.M[3].y;
    double best = 14;
    for (const VillageBuilding& b : v.buildings()) if (const double d = std::hypot(b.x - r.M[3].x, b.z - r.M[3].z); d < best) { best = d; s.name = b.name; }
    if (s.name.empty()) s.name = "Shop";
    // (their screens: tools/buildings' rooms, x and y of the plan, the corners of each)
    auto screen = [&](const char* what, dvec2 a, dvec2 b, double z0, double z1, double lean, float from) {   // (a: its left end, b: its right, as you look at it)
      const dvec3 A(a.x, 0, -a.y), BB(b.x, 0, -b.y);
      const dvec3 r = glm::normalize(BB - A), out = glm::normalize(glm::cross(r, dvec3(0, 1, 0))), n = glm::normalize(out * std::cos(lean) + dvec3(0, std::sin(lean), 0)), u = glm::cross(n, r);
      const dvec3 mid = (A + BB) * 0.5 + dvec3(0, (z0 + z1) / 2, 0) + n * 0.005;
      const glm::dmat4 F(glm::dvec4(r, 0), glm::dvec4(u, 0), glm::dvec4(n, 0), glm::dvec4(mid, 1));
      ScreenSpot q; q.what = what; q.at = s.M * F; q.from = from;
      const double k = glm::length(dvec3(q.at[0]));
      for (int i = 0; i < 3; i++) q.at[i] = q.at[i] / k;
      q.w = float(glm::length(BB - A) * k); q.h = float((z1 - z0) / std::max(0.2, std::cos(lean)) * k);
      screenSpots().push_back(std::move(q));
    };
    if (s.what == "lift_hall") {
      screen("lifts", {2.797, 0.182}, {3.487, -0.111}, 0.62, 1.92, 0, 26);
      screen("snow", {3.563, 0.07}, {2.873, 0.363}, 0.62, 1.92, 0, 26);
      screen("staff:0:0", {-2.463, 4.418}, {-1.971, 4.364}, 1.33, 1.601, 0.157, 14);
      screen("staff:3:0", {-0.668, 4.146}, {-0.173, 4.161}, 1.33, 1.601, 0.157, 14);
      screen("staff:5:0", {1.031, 4.197}, {1.523, 4.256}, 1.33, 1.601, 0.157, 14);
      screen("staff:17:0", {7.087, 3.614}, {7.579, 3.555}, 1.033, 1.304, 0.157, 14);
    } else if (s.what == "bus_terminal") {
      screen("board", {-1.6, 3.30}, {1.6, 3.30}, 2.68, 3.62, -0.139, 40);
      screen("trans", {2.809, 3.916}, {3.451, 3.814}, 0.903, 2.053, 0, 26);
    } else if (s.what == "shop_timber") screen("mount", {-5.495, 1.16}, {-4.845, 1.16}, 0.805, 1.955, 0, 26);
    sites_.push_back(std::move(s));
  }
  // (one floor: that of the shop you are in)
  c_.world->addDeck([this](double x, double z) {
    if (in_ < 0) return std::numeric_limits<double>::quiet_NaN();
    const Site& s = sites_[size_t(in_)];
    const dvec3 l(s.inv * glm::dvec4(x, s.floor, z, 1));
    const Plan& p = *s.plan;
    return l.x > p.x0 && -l.z > p.y0 && l.x < p.x0 + p.W * CELL && -l.z < p.y0 + p.H * CELL ? s.floor : std::numeric_limits<double>::quiet_NaN();
  }, 1.2);
  SL_INFO("shops to walk into: %zu", sites_.size());
}

const std::string& ShopWalk::name() const { static const std::string none; return in_ >= 0 ? sites_[size_t(in_)].name : none; }

const ShopWalk::Kit* ShopWalk::kit(const std::string& what) const { for (const Kit& k : kits_) if (k.what == what) return &k; return nullptr; }

// ---------------------------------------------------------------- in and out
/// where you stand before a door, facing away from the shop: the first free place in front of it
bool ShopWalk::outAt(const Site& s, size_t door, dvec3& p, double& yaw) const {
  const Plan::Door& d = s.plan->doors[door];
  const dvec3 at(s.M * glm::dvec4(d.x, 0, -d.y, 1)), o = glm::normalize(dvec3(s.M * glm::dvec4(0, 0, -d.side, 0)));
  yaw = std::atan2(o.x, o.z);
  for (double k = 0.9; k < 5; k += 0.15) {
    const double x = at.x + o.x * k, z = at.z + o.z * k;
    bool free = true;
    for (const Collider& c : c_.scenery->colliders()) {
      const double reach = (c.r >= 0 ? c.r : std::max(c.hw, c.hd) * 1.5) + 0.45;
      if (std::fabs(x - c.x) > reach || std::fabs(z - c.z) > reach) continue;
      if (c.r >= 0) { if (std::hypot(x - c.x, z - c.z) < c.r + 0.42) { free = false; break; } continue; }
      const double cs = std::cos(c.rot), sn = std::sin(c.rot), dx = x - c.x, dz = z - c.z;   // (Player::collide's own turn)
      const double lx = dx * cs + dz * sn, lz = -dx * sn + dz * cs;
      if (std::fabs(lx) < c.hw + 0.42 && std::fabs(lz) < c.hd + 0.42) { free = false; break; }
    }
    if (free) { p = dvec3(x, 0, z); return true; }
  }
  p = at + o * 2.2;
  return false;
}

/// you walk that way: the stick or the keys push you along `way`, for a moment already (not just past it)
bool ShopWalk::pushes(const dvec3& way, double straight) {
  const Player& pl = *c_.player;
  const dvec2 w = pl.walkWish();
  const double k = w.x * way.x + w.y * way.z;
  if (c_.now - pushAt_ > 0.25) pushT_ = 0;
  pushT_ = k > straight && c_.now - moved_ > 0.9 ? pushT_ + std::min(0.1, c_.now - pushAt_) : 0;
  pushAt_ = c_.now;
  return pushT_ > 0.16;
}

bool ShopWalk::interact(std::string& prompt, bool pressed) {
  const Player& pl = *c_.player;
  if (in_ >= 0) {
    const Site& s = sites_[size_t(in_)];
    const dvec3 l(s.inv * glm::dvec4(pl.pos, 1));
    for (size_t k = 0; k < s.plan->doors.size(); k++) {
      const Plan::Door& d = s.plan->doors[k];
      const double r = std::hypot(l.x - d.x, -l.z - d.y);
      if (r > 1.9) continue;
      prompt = "Leave";
      // (walked into the door: out you go, as through any door. Only really into it, Jan 2 2027: passing it at a slant, or
      // going up to the window beside it, put you out on the street)
      const dvec3 out = glm::normalize(dvec3(s.M * glm::dvec4(0, 0, -d.side, 0)));
      const double size = glm::length(dvec3(s.M[0])), aside = std::fabs(l.x - d.x) * size, before = std::fabs(-l.z - d.y) * size;
      if (!pressed && !(aside < 0.55 && before < 1.05 && pushes(out, 0.82))) return false;
      door_ = int(k);
      leave(true);
      return true;
    }
    return false;
  }
  if (pl.mode != PlayerMode::Walk && pl.mode != PlayerMode::Ski) return false;
  // (the door you are nearest to: two of a shop's doors can lie less than two metres apart)
  size_t site = 0, door = 0; double best = 2.8; dvec3 p(0), at(0);
  for (size_t i = 0; i < sites_.size(); i++) {
    const Site& s = sites_[i];
    if (std::hypot(pl.pos.x - s.M[3].x, pl.pos.z - s.M[3].z) > 18) continue;
    for (size_t k = 0; k < s.plan->doors.size(); k++) {
      const Plan::Door& d = s.plan->doors[k];
      const dvec3 a(s.M * glm::dvec4(d.x, 0, -d.y, 1));
      if (std::hypot(pl.pos.x - a.x, pl.pos.z - a.z) > 6) continue;
      dvec3 q; double yaw;
      outAt(s, k, q, yaw);
      const double r = std::hypot(pl.pos.x - q.x, pl.pos.z - q.z);
      if (r < best) { best = r; site = i; door = k; p = q; at = a; }
    }
  }
  if (best >= 2.8) return false;
  const Site& s = sites_[site];
  const Plan::Door& d = s.plan->doors[door];
  prompt = "Go into " + s.name;
  // (Jan 1 2027, the user: "you can't walk inside the new buildings": there was only the shop's name to press a key at, a step
  // and a half from the door. You walk against the door now and are in)
  const dvec3 in = glm::normalize(dvec3(s.M * glm::dvec4(0, 0, d.side, 0))), rel = pl.pos - at;
  const double before = -(rel.x * in.x + rel.z * in.z), aside = std::fabs(rel.x * in.z - rel.z * in.x), first = -((p.x - at.x) * in.x + (p.z - at.z) * in.z);
  if (!pressed && !(pl.mode == PlayerMode::Walk && aside < 1.0 && before < std::max(1.15, first + 0.3) && pushes(in))) return false;
  enterNow(site, door);
  return true;
}

void ShopWalk::enterNow(size_t site, size_t door) {
  Player& pl = *c_.player;
  if (c_.fade) c_.fade();
  moved_ = c_.now; pushT_ = 0;
  bring(sites_[site].what);
  if (in_ < 0) prevView_ = int(pl.view);
  in_ = int(site); door_ = int(door);
  const Site& s = sites_[site];
  const Plan::Door& d = s.plan->doors[door];
  const dvec3 at(s.M * glm::dvec4(d.sx, 0, -d.sy, 1)), f(s.M * glm::dvec4(0, 0, d.side, 0));   // (away from the door, into the room)
  pl.setSkisOn(false);
  pl.teleport(at.x, at.z, std::atan2(f.x, f.z), s.floor + 0.5);
  pl.pos.y = s.floor; pl.prevPos = pl.renderPos = pl.pos;
  pl.noWalls = true;
  pl.view = Player::View::First;
}

void ShopWalk::leave(bool walked) {
  if (in_ < 0) return;
  const Site& s = sites_[size_t(in_)];
  Player& pl = *c_.player;
  if (hidden_ >= 0) { resort_.showAgain(hidden_); hidden_ = -1; }
  in_ = -1;
  pl.noWalls = false;
  pl.view = Player::View(prevView_);
  moved_ = c_.now; pushT_ = 0;
  if (!walked) return;
  if (c_.fade) c_.fade();
  dvec3 p; double yaw;
  outAt(s, size_t(door_), p, yaw);
  pl.teleport(p.x, p.z, yaw, s.floor + 1.0);
}

void ShopWalk::step() {
  if (in_ < 0) return;
  const Site& s = sites_[size_t(in_)];
  Player& pl = *c_.player;
  if (pl.mode != PlayerMode::Walk) return;
  dvec3 l(s.inv * glm::dvec4(pl.pos, 1));
  const double k = glm::length(dvec3(s.M[0]));
  bool moved = false;
  for (int i = 0; i < 4; i++) {
    dvec2 a;
    const double g = room(*s.plan, l.x, -l.z, &a) * k;
    if (g >= BODY) break;
    const double n = glm::length(a);
    if (n < 1e-6) {   // (right inside something: back to the door)
      const Plan::Door& d = s.plan->doors[size_t(door_)];
      l.x = d.sx; l.z = -d.sy; moved = true; break;
    }
    a /= n;
    l.x += a.x * (BODY - g + 1e-4) / k; l.z -= a.y * (BODY - g + 1e-4) / k;
    const dvec3 w = glm::normalize(dvec3(s.M * glm::dvec4(a.x, 0, -a.y, 0)));
    if (const double v = pl.vel.x * w.x + pl.vel.z * w.z; v < 0) { pl.vel.x -= w.x * v; pl.vel.z -= w.z * v; }
    moved = true;
  }
  if (moved) { const dvec3 p(s.M * glm::dvec4(l, 1)); pl.pos.x = p.x; pl.pos.z = p.z; }
  if (!pl.air || pl.pos.y < s.floor) { pl.pos.y = s.floor; if (pl.vel.y < 0) pl.vel.y = 0; }
}

// ---------------------------------------------------------------- the rooms brought and let go
void ShopWalk::bring(const std::string& what) {
  for (Kit& k : kits_) if (k.what == what) { k.used = c_.now; return; }
  const std::vector<std::string>& files = piecesOf(what);
  if (files.empty() || !c_.assets) return;
  kits_.push_back({});
  Kit& k = kits_.back();
  k.what = what; k.due = files.size(); k.used = k.came = c_.now;
  for (const std::string& f : files) {
    ModelLoadOptions o;
    o.maxTextureSize = o.colorTextureSize = 4096; o.capFloor = 2048;
    auto got = std::make_shared<std::shared_ptr<Model>>();
    auto done = [this, what, got] {
      for (Kit& q : kits_) if (q.what == what) {
        q.came = c_.now;
        if (q.due > 0) q.due--;
        if (!*got) continue;
        kitLook(**got);
        q.parts.push_back(*got);
      }
    };
    if (beside_) beside_->add(f, [game = c_.assets, f, o, got](gfx::DeferDevice& dev) { *got = assetsBeside(*game, dev)->model(f, o); }, done);
    else { *got = c_.assets->model(f, o); done(); }
  }
}

void ShopWalk::letGo(Kit& k) {
  if (!c_.dev || !beside_) return;
  for (auto& m : k.parts) {
    for (auto& mesh : m->meshes) for (Primitive& p : mesh.primitives) { c_.dev->destroy(p.input); c_.dev->destroy(p.vbo); c_.dev->destroy(p.ibo); }
    std::vector<uint32_t> gone;
    for (Material& q : m->materials) if (q.baseTex && std::find(gone.begin(), gone.end(), q.baseTex.id) == gone.end()) { gone.push_back(q.baseTex.id); c_.dev->destroy(q.baseTex); }
  }
  k.parts.clear();
}

void ShopWalk::update() {
  const Player& pl = *c_.player;
  if (in_ >= 0) {
    const Site& s = sites_[size_t(in_)];
    const dvec3 l(s.inv * glm::dvec4(pl.pos, 1));
    const Plan& p = *s.plan;
    // (whatever took you away: the map, a ride, the server)
    if (pl.mode == PlayerMode::Sit || pl.mode == PlayerMode::Ski || l.x < p.x0 - 1 || -l.z < p.y0 - 1 || l.x > p.x0 + p.W * CELL + 1 || -l.z > p.y0 + p.H * CELL + 1 || std::fabs(l.y) > 4) leave(false);
    else {
      bring(s.what);
      if (const Kit* k = kit(s.what); k && k->due == 0 && !k->parts.empty() && hidden_ < 0) hidden_ = resort_.hideAt("village/" + s.what + "_lit", dvec3(s.M[3]));
    }
  } else if (pl.mode != PlayerMode::Sit) {
    // (a few steps from a door: its room comes)
    const Site* near = nullptr; double best = 9;
    for (const Site& s : sites_) {
      if (std::hypot(pl.pos.x - s.M[3].x, pl.pos.z - s.M[3].z) > 24) continue;
      for (const Plan::Door& d : s.plan->doors) {
        const dvec3 at(s.M * glm::dvec4(d.x, 0, -d.y, 1));
        if (const double r = std::hypot(pl.pos.x - at.x, pl.pos.z - at.z); r < best) { best = r; near = &s; }
      }
    }
    if (near) bring(near->what);
  }
  // (three of them stay, the ones you were at last)
  while (kits_.size() > 3) {
    size_t old = kits_.size();
    for (size_t i = 0; i < kits_.size(); i++) if (kits_[i].due == 0 && c_.now - kits_[i].came > 20 && (in_ < 0 || kits_[i].what != sites_[size_t(in_)].what) && (old == kits_.size() || kits_[i].used < kits_[old].used)) old = i;
    if (old == kits_.size()) break;
    letGo(kits_[old]);
    kits_.erase(kits_.begin() + long(old));
  }
}

// ---------------------------------------------------------------- what is seen
void ShopWalk::submit(Renderer& r) const {
  if (in_ < 0 || hidden_ < 0) return;
  const Site& s = sites_[size_t(in_)];
  const Kit* k = kit(s.what);
  if (!k) return;
  glm::dmat4 L = s.M; const dvec3 o(L[3]); L[3] = glm::dvec4(0, 0, 0, 1);
  for (const auto& m : k->parts) r.submitModel(*m, o, mat4(L), nullptr, false);
}

void ShopWalk::addPeople(People& people, const dvec3& cam) const {
  if (people.fanKinds.empty()) return;
  static const int MAN = people.kind("fan_man"), LADY = people.kind("fan_lady");
  for (size_t i = 0; i < sites_.size(); i++) {
    const Site& s = sites_[i];
    if (in_ >= 0 ? int(i) != in_ : std::hypot(cam.x - s.M[3].x, cam.z - s.M[3].z) > 30) continue;
    const std::vector<Who>& W = whoIn(s.what);
    const std::vector<int> cast = people.riders(uint32_t(i) * 2654435761u + 131u, false);
    for (size_t k = 0; k < W.size(); k++) {
      const Who& w = W[k];
      Person p;
      const dvec3 f(s.M * glm::dvec4(w.fx, 0, -w.fy, 0));
      p.kind = w.staff && MAN >= 0 && LADY >= 0 ? ((i + k) % 2 ? MAN : LADY) : cast[k % cast.size()];
      p.pos = dvec3(s.M * glm::dvec4(w.x, 0, -w.y, 1)); p.yaw = std::atan2(f.x, f.z);
      p.anim = w.sit ? PAnim::Sit : PAnim::Idle; p.speed = 0;
      if (w.sit) {   // (on a chair or bench 0.46 m high, as the bus's and trains' passengers: a small person's legs must not go through the seat)
        p.pos.y += 0.46;
        p.car.how = CarSeatRef::Bench; p.car.look = int((i + k * 3) % 4); p.car.x = (int((i * 3 + k * 5) % 7) - 3) * 0.14; p.car.vary = ((i * 7 + k * 3) % 10) / 10.0; p.car.wall = 0;
        p.car.car = glm::translate(glm::dmat4(1), p.pos) * glm::rotate(glm::dmat4(1), p.yaw, dvec3(0, 1, 0));
      }
      people.add(p);
    }
  }
}

bool ShopWalk::debugWho(size_t i, const dvec3& near, dvec3& at) const {
  const Site& s = sites_[i];
  double best = 1e9;
  for (const Who& w : whoIn(s.what)) {
    const dvec3 p(s.M * glm::dvec4(w.x, 0, -w.y, 1));
    if (const double d = std::hypot(p.x - near.x, p.z - near.z); d < best) { best = d; at = p; }
  }
  return best < 1e8;
}

void ShopWalk::lights(Renderer& r, const dvec3& cam) const {
  for (size_t i = 0; i < sites_.size(); i++) {
    const Site& s = sites_[i];
    const bool here = int(i) == in_;
    if (in_ >= 0 ? !here : std::hypot(cam.x - s.M[3].x, cam.z - s.M[3].z) > 22) continue;
    // (its lamps in a few groups: they light who is in there, the room has its light in its pictures)
    struct G { dvec3 at{0}; vec3 c{0}; double w = 0; };
    std::vector<G> gs;
    for (const Plan::Lamp& l : s.plan->lamps) {
      if (l.z < 1.5f) continue;
      G* g = nullptr;
      for (G& q : gs) if (std::hypot(q.at.x / q.w - l.x, q.at.y / q.w - l.y) < 1.8) { g = &q; break; }
      if (!g) { gs.push_back({}); g = &gs.back(); }
      g->at += dvec3(l.x, l.y, l.z) * double(l.watt); g->c += vec3(l.r, l.g, l.b) * l.watt; g->w += l.watt;
    }
    std::sort(gs.begin(), gs.end(), [](const G& a, const G& b) { return a.w > b.w; });
    double sum = 0;
    for (const G& g : gs) sum += g.w;
    const size_t n = std::min<size_t>(gs.size(), here ? 7 : 2);
    for (size_t k = 0; k < n; k++) {
      const G& g = gs[k];
      PointLight l;
      l.pos = dvec3(s.M * glm::dvec4(g.at.x / g.w, std::min(g.at.z / g.w, 2.6), -g.at.y / g.w, 1));
      l.color = glm::mix(vec3(1.0f, 0.86f, 0.70f), g.c / float(g.w), 0.35f) * float(clamp(g.w / sum * double(gs.size()), 0.5, 1.6)) * (here ? 3.4f : 1.9f);
      l.range = 6.5f; l.first = here ? 1e4f : 1.f;
      r.addLight(l);
    }
    // (the light walls and the counter throw the lamps' light back: faces and jackets turned to you aren't black against
    // the bright room; Jan 2 2027)
    if (here) { PointLight l; l.pos = cam + dvec3(0, 0.45, 0); l.color = vec3(1.0f, 0.90f, 0.78f) * 1.5f; l.range = 6.0f; l.first = 1e4f; r.addLight(l); }
  }
}

bool ShopWalk::within(double x, double z, double pad) const {
  for (const Site& s : sites_) {
    if (std::hypot(x - s.M[3].x, z - s.M[3].z) > 25) continue;
    const dvec3 l(s.inv * glm::dvec4(x, s.floor, z, 1));
    const Plan& p = *s.plan;
    if (l.x > p.x0 - pad && -l.z > p.y0 - pad && l.x < p.x0 + p.W * CELL + pad && -l.z < p.y0 + p.H * CELL + pad) return true;
  }
  return false;
}

bool ShopWalk::dry(glm::dmat4& M, vec3& lo, vec3& hi) const {
  if (in_ < 0) return false;
  const Site& s = sites_[size_t(in_)];
  const Plan& p = *s.plan;
  M = s.M;
  lo = vec3(p.x0, -0.3f, -(p.y0 + float(p.H * CELL))); hi = vec3(p.x0 + float(p.W * CELL), p.height + 0.4f, -p.y0);
  return true;
}

// ---------------------------------------------------------------- tests
bool ShopWalk::debugDoor(size_t i, size_t door, dvec3& p, double& yaw) const { return door < sites_[i].plan->doors.size() && outAt(sites_[i], door, p, yaw); }

void ShopWalk::debugEnter(size_t i, size_t door) { if (in_ >= 0) leave(false); enterNow(i, std::min(door, sites_[i].plan->doors.size() - 1)); }
bool ShopWalk::debugReady() const { if (in_ < 0) return false; const Kit* k = kit(sites_[size_t(in_)].what); return k && k->due == 0; }

// how far every square is on foot from `a` (plan coordinates), and the square before it on the way; round people where it can
void ShopWalk::flood(const Site& s, const dvec2& a, std::vector<float>& d, std::vector<int>& from) const {
  const Plan& p = *s.plan;
  const int W = p.W, H = p.H;
  d.assign(size_t(W) * size_t(H), 1e9f); from.assign(d.size(), -1);
  auto mid = [&](int c, int r) { return dvec2(p.x0 + (c + 0.5) * CELL, p.y0 + (r + 0.5) * CELL); };
  const int c0 = std::clamp(int((a.x - p.x0) / CELL), 0, W - 1), r0 = std::clamp(int((a.y - p.y0) / CELL), 0, H - 1);
  using Q = std::pair<float, int>;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
  d[size_t(r0 * W + c0)] = 0; q.push({0.f, r0 * W + c0});
  while (!q.empty()) {
    const auto [g, k] = q.top(); q.pop();
    if (g > d[size_t(k)]) continue;
    const int c = k % W, r = k / W;
    for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
      const int c1 = c + dc, r1 = r + dr;
      if ((!dr && !dc) || c1 < 0 || r1 < 0 || c1 >= W || r1 >= H) continue;
      const dvec2 m = mid(c1, r1);
      const double free = room(p, m.x, m.y, nullptr);
      if (free < BODY + 0.02) continue;
      double cost = (dr && dc ? 1.41421 : 1.0) * CELL * (free < BODY + 0.10 ? 1.6 : 1.0);
      for (const Who& w : whoIn(s.what)) if (std::hypot(w.x - m.x, w.y - m.y) < 0.55) cost *= 8;
      const float n = g + float(cost);
      if (n < d[size_t(r1 * W + c1)]) { d[size_t(r1 * W + c1)] = n; from[size_t(r1 * W + c1)] = k; q.push({n, r1 * W + c1}); }
    }
  }
}

std::vector<dvec3> ShopWalk::debugFar(size_t i, size_t door, int n) const {
  const Site& s = sites_[i]; const Plan& p = *s.plan; const Plan::Door& e = p.doors[door];
  std::vector<float> d; std::vector<int> from;
  flood(s, dvec2(e.sx, e.sy), d, from);
  std::vector<dvec2> got{dvec2(e.sx, e.sy)};
  while (int(got.size()) <= n) {
    double best = 0.9; dvec2 at(0); bool any = false;
    for (size_t k = 0; k < d.size(); k++) {
      if (d[k] > 1e8f) continue;
      const dvec2 m(p.x0 + (double(k % size_t(p.W)) + 0.5) * CELL, p.y0 + (double(k / size_t(p.W)) + 0.5) * CELL);
      double r = 1e9;
      for (const dvec2& g : got) r = std::min(r, glm::length(g - m));
      if (r <= best) continue;
      bool ok = true;
      for (const Who& w : whoIn(s.what)) ok = ok && std::hypot(w.x - m.x, w.y - m.y) > 0.6;
      for (const Plan::Door& o : p.doors) ok = ok && std::hypot(o.x - m.x, o.y - m.y) > 1.6;
      if (ok) { best = r; at = m; any = true; }
    }
    if (!any) break;
    got.push_back(at);
  }
  std::vector<dvec3> out;
  for (size_t k = 1; k < got.size(); k++) out.push_back(dvec3(s.M * glm::dvec4(got[k].x, 0, -got[k].y, 1)));
  return out;
}

std::vector<dvec3> ShopWalk::debugWay(size_t i, const dvec3& from, const dvec3& to) const {
  const Site& s = sites_[i]; const Plan& p = *s.plan;
  const dvec3 a(s.inv * glm::dvec4(from, 1)), b(s.inv * glm::dvec4(to, 1));
  std::vector<float> d; std::vector<int> back;
  flood(s, dvec2(a.x, -a.z), d, back);
  std::vector<dvec3> way;
  int k = std::clamp(int((-b.z - p.y0) / CELL), 0, p.H - 1) * p.W + std::clamp(int((b.x - p.x0) / CELL), 0, p.W - 1);
  if (d[size_t(k)] > 1e8f) return way;
  for (; k >= 0; k = back[size_t(k)]) way.push_back(dvec3(s.M * glm::dvec4(p.x0 + (k % p.W + 0.5) * CELL, 0, -(p.y0 + (k / p.W + 0.5) * CELL), 1)));
  std::reverse(way.begin(), way.end());
  return way;
}

double ShopWalk::debugRoom(size_t i, const dvec3& w) const { const dvec3 l(sites_[i].inv * glm::dvec4(w, 1)); return room(*sites_[i].plan, l.x, -l.z, nullptr); }

double ShopWalk::debugAhead(size_t i, const dvec3& from, double yaw, double most) const {
  const Site& s = sites_[i];
  double l = 0;
  for (; l < most; l += 0.05) {
    const dvec3 w = from + dvec3(std::sin(yaw), 0, std::cos(yaw)) * l;
    if (debugRoom(i, w) < BODY) break;
    const dvec3 q(s.inv * glm::dvec4(w, 1));
    bool who = false;
    for (const Who& o : whoIn(s.what)) who = who || std::hypot(o.x - q.x, o.y + q.z) < 0.5;
    if (who) break;
  }
  return l;
}

int ShopWalk::debugWalk(size_t i, double seconds, double* worst) {
  debugEnter(i, 0);
  Player& pl = *c_.player;
  const Site& s = sites_[i];
  std::vector<uint8_t> seen(size_t(s.plan->W) * size_t(s.plan->H));
  uint32_t rnd = 12345u + uint32_t(i);
  double low = 1e9, yaw = 0;
  for (int n = 0; n < int(seconds * 120); n++) {
    if (n % 70 == 0) { rnd = rnd * 1664525u + 1013904223u; yaw = double(rnd >> 8) / double(1 << 24) * TAU; }
    PlayerControls c;
    c.moveX = float(std::sin(yaw)); c.moveY = float(std::cos(yaw));
    pl.fixedUpdate(1.0 / 120, c);
    step();
    const dvec3 l(s.inv * glm::dvec4(pl.pos, 1));
    low = std::min(low, room(*s.plan, l.x, -l.z, nullptr));
    const int cx = int((l.x - s.plan->x0) / CELL), cy = int((-l.z - s.plan->y0) / CELL);
    if (cx >= 0 && cy >= 0 && cx < s.plan->W && cy < s.plan->H) seen[size_t(cy) * size_t(s.plan->W) + size_t(cx)] = 1;
  }
  if (worst) *worst = low;
  return int(std::count(seen.begin(), seen.end(), uint8_t(1)));
}

} // namespace sl

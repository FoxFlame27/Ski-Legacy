#include "world/drag_lifts.h"
#include "world/chair_station.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "player/player.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <nlohmann/json.hpp>

namespace sl {
namespace {
double wrap(double a, double m) { a = std::fmod(a, m); return a < 0 ? a + m : a; }
double ease(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
constexpr double HIP = 0.70;   // (the plate over the snow where nobody's body says better)

// stand-ins for the modelled parts (public/models/lift/drag_*.glb)
std::shared_ptr<Model> own(gfx::Device& dev, int what) {
  MeshKit K(1);
  const vec3 galv = hexColor("#9aa1a5"), dark = hexColor("#26282b"), green = hexColor("#2f5d46"), wood = hexColor("#7a5636"), snow = hexColor("#f2f6fa");
  if (what == 0) {
    K.bar(0, vec3(0, -1, 0), vec3(0, 5.4f, 0), 0.26f, galv, true); K.bar(0, vec3(-1.3f, 4.85f, 0), vec3(1.3f, 4.85f, 0), 0.14f, galv);
    for (float x : {-1.2f, 1.2f}) for (float z : {-0.2f, 0.2f}) K.bar(0, vec3(x - 0.03f, 5.07f, z), vec3(x + 0.03f, 5.07f, z), 0.26f, dark, true);
    K.bar(0, vec3(0, 0, 0), vec3(0, 1.8f, 0), 0.52f, hexColor("#1f4fa3"), true);
  } else if (what == 1 || what == 2) {
    for (float z : {-1.6f, 1.6f}) K.bar(0, vec3(what == 1 ? -0.0f : 0.f, -0.6f, what == 1 ? z : 0.f), vec3(0, 5.6f, 0), 0.3f, what == 1 ? green : galv, true);
    K.arcTube(0, 1.2f, 0.07f, 5.2f, dark, 8);
    for (int k = 0; k < 4; k++) { const float a = float(k) * float(PI) / 4; K.bar(0, vec3(std::cos(a) * 1.2f, 5.2f, std::sin(a) * 1.2f), vec3(-std::cos(a) * 1.2f, 5.2f, -std::sin(a) * 1.2f), 0.06f, galv); }
    if (what == 1) { K.box(0, -0.45f, 0.45f, 5.5f, 6.2f, -0.6f, 0.6f, green, &snow); K.box(0, 2.45f, 4.35f, -0.2f, 2.3f, 0.05f, 1.95f, wood); K.box(0, 2.2f, 4.6f, 2.3f, 2.6f, -0.2f, 2.2f, wood, &snow); }
  } else if (what == 3) { K.bar(0, vec3(0, 0, 0), vec3(0, -0.35f, 0), 0.05f, galv); K.bar(0, vec3(-0.08f, -0.47f, 0), vec3(0.08f, -0.47f, 0), 0.3f, dark, true); }
  else if (what == 4) { K.bar(0, vec3(0, 0, 0), vec3(0, -1.08f, 0), 0.026f, dark, true); K.bar(0, vec3(0, -1.08f, 0), vec3(0, -1.2445f, -0.1237f), 0.026f, dark, true); K.bar(0, vec3(0, -1.238f, -0.119f), vec3(0, -1.251f, -0.128f), 0.33f, hexColor("#c4281c"), true); }
  else K.bar(0, vec3(0, 0, 0), vec3(0, -1, 0), 0.009f, hexColor("#8e1f1a"), true);   // (the cable, 1 m: drawn as long as it is pulled out)
  Material m; m.name = "drag"; m.roughness = 0.6f; m.metallic = what == 5 ? 0.6f : 0.15f; m.baseColor = vec4(1); m.vertexColor = true;
  return buildModel(dev, {{K.merge(0, false), m}}, "drag_lift");
}
} // namespace

double DragLifts::Line::ropeY(double u) const {
  u = std::clamp(u, 0.0, L);
  size_t i = 1;
  while (i + 1 < rope.size() && rope[i].x < u) i++;
  const dvec2 a = rope[i - 1], c = rope[i];
  const double t = (u - a.x) / std::max(1e-6, c.x - a.x), span = c.x - a.x;
  return a.y + (c.y - a.y) * t - 4 * t * (1 - t) * span * span * 0.00022;   // (sag)
}

bool DragLifts::load(gfx::Device& dev, const nlohmann::json& J, World& world, AssetManager& assets, const FontSet& fonts) {
  world_ = &world;
  auto part = [&](const char* n, std::vector<float> lods, int k) {
    ModelLoadOptions o; o.lodRatios = std::move(lods); o.maxTextureSize = o.colorTextureSize = k == 1 ? 2048 : 1024;
    auto m = k == 5 ? nullptr : assets.model(std::string("lift/drag_") + n, o);
    return m ? m : own(dev, k);
  };
  tower_ = part("tower", {0.3f, 0.08f}, 0); drive_ = part("drive", {0.25f, 0.06f}, 1); return_ = part("return", {0.3f, 0.08f}, 2);
  box_ = part("headbox", {0.3f}, 3); plate_ = part("seat", {0.3f}, 4); string_ = own(dev, 5);
  const auto gate = boardingPart(assets, "db_gate", true), lane = boardingPart(assets, "db_lane", true), spot = boardingPart(assets, "db_place", true), boards = boardingPart(assets, "db_signs", true);
  for (const auto& j : J) {
    Line l;
    l.name = j.value("name", std::string("Button lift")); l.run = j.value("run", -1);
    l.b = dvec2(j["b"][0].get<double>(), j["b"][1].get<double>()); l.t = dvec2(j["t"][0].get<double>(), j["t"][1].get<double>());
    l.L = glm::length(l.t - l.b); l.dir = (l.t - l.b) / l.L; l.yaw = std::atan2(l.dir.x, l.dir.y);
    l.side = dvec2(-l.dir.y, l.dir.x);   // (the way up is on the right, the models' -x)
    l.by = world.height(l.b.x, l.b.y);
    world.addStationFloor(l.b.x, l.b.y, l.yaw, l.by, glm::dvec4(-2.6, 5.4, -5.0, 2.6));   // (the machine, its hut and the loading place stand on level snow)
    l.ty = world.height(l.t.x, l.t.y);
    // the poles: about every 28 m, and where the ground bulges up toward the rope one more
    l.rope.push_back(dvec2(0, l.by + ROPE));
    const int n = std::max(3, int(std::lround(l.L / 28)));
    for (int k = 1; k < n; k++) { const double u = l.L * k / n; const dvec2 p = l.b + l.dir * u; const double g = world.height(p.x, p.y); l.towers.push_back({u, g}); l.rope.push_back(dvec2(u, g + ROPE)); }
    l.rope.push_back(dvec2(l.L, l.ty + ROPE));
    const int N = int(l.loop() / GAP);
    for (int k = 0; k < N; k++) { Hanger h; h.s = l.loop() * k / N; l.h.push_back(h); }
    // the rope, up one side and down the other
    MeshKit K(1);
    const vec3 steel = hexColor("#3a3d40");
    const vec3 X(float(l.side.x), 0, float(l.side.y)), D(float(l.dir.x), 0, float(l.dir.y));
    for (float s : {-1.f, 1.f}) {
      vec3 was(0);
      for (int k = 0; k <= 60; k++) { const double u = l.L * k / 60; const vec3 p = X * (s * float(R)) + D * float(u) + vec3(0, float(l.ropeY(u) - l.by), 0); if (k) K.bar(0, was, p, 0.018f, steel, true); was = p; }
    }
    Material m; m.name = "rope"; m.roughness = 0.5f; m.metallic = 0.7f; m.baseColor = vec4(1); m.vertexColor = true;
    l.cables = buildModel(dev, {{K.merge(0, false), m}}, "drag_rope");
    for (const Tower& t : l.towers) { const dvec2 p = l.b + l.dir * t.u; poles_.push_back(glm::dvec4(p.x, p.y, 0.32, t.ground + 5.4)); }
    { const dvec2 p = l.b + l.side * -3.4 + l.dir * 1.0; poles_.push_back(glm::dvec4(p.x, p.y, 1.25, l.by + 2.6)); }
    // (the machine's own two legs: you walked through them)
    { const dvec2 p = l.b + l.dir * 1.1, q = l.b - l.dir * 1.4 - l.side * 0.1; poles_.push_back(glm::dvec4(p.x, p.y, 0.26, l.by + 5.4)); poles_.push_back(glm::dvec4(q.x, q.y, 0.36, l.by + 5.4)); }
    poles_.push_back(glm::dvec4(l.t.x, l.t.y, 0.35, l.ty + 5.4));
    if (gate && lane && spot) {
      const double c = std::cos(l.yaw), q = std::sin(l.yaw);
      auto at = [&](double x, double z) { return dvec2(l.b.x + x * c + z * q, l.b.y - x * q + z * c); };
      auto rise = [&](double x, double z) { const dvec2 p = at(x, z); return float(world.groundHeight(p.x, p.y) - l.by); };
      const float mid = rise(-1.2, -7.5);   // (the gate stands upright on the snow of its middle)
      l.place = {drape(dev, gate, [&](float, float) { return mid; }), drape(dev, lane, [&](float x, float z) { return rise(x, z); }), drape(dev, spot, [&](float x, float z) { return rise(x, z); })};
      if (boards) l.place.push_back(drape(dev, boards, [&](float x, float z) { return rise(x, z); }));
      l.place.push_back(buildNameBoard(dev, fonts, 20 + int(lines_.size()), l.name, "", vec3(-1.2f, 3.147f + mid, -7.74f), vec3(0, 0, -1), 2.7f, 0.42f));
      auto post = [&](double x, double z, double r, double h) { const dvec2 p = at(x, z); poles_.push_back(glm::dvec4(p.x, p.y, r, l.by + rise(x, z) + h)); };
      for (double x : {0.35, -2.75}) post(x, -7.5, 0.16, 3.4);
      for (double x : {-2.3, -0.1}) post(x, -7.5, 0.14, 1.2);
      for (double z = -15; z < -8.2; z += 0.6) { const double k = (z + 8) / -7; post(0.0 + 0.9 * k, z, 0.12, 1.3); post(-2.4 - 0.9 * k, z, 0.12, 1.3); }
      for (double z = -7; z < -2.4; z += 0.55) { post(-2.4, z, 0.1, 1.0); if (z < -3) post(0.0, z, 0.1, 1.0); }
      post(-2.55, -0.4, 0.14, 2.2);
      for (double x : {2.9, 3.6, 4.3}) post(x, -6.0, 0.25, 2.2);
      for (double x : {2.2, 2.9, 3.6}) post(x, -3.4, 0.3, 1.2);
      for (double x : {5.2, 5.8}) post(x, -6.0, 0.3, 0.6);
    }
    lines_.push_back(std::move(l));
  }
  if (!lines_.empty()) SL_INFO("button lifts: %zu", lines_.size());
  return !lines_.empty();
}

/// a drum's place on the rope and which way it travels
dvec3 DragLifts::drum(const Line& l, double s, dvec2& way) const {
  const double a = PI * R;
  s = wrap(s, l.loop());
  if (s < l.L) { way = l.dir; const dvec2 p = l.b + l.dir * s + l.side * R; return dvec3(p.x, l.ropeY(s), p.y); }
  if (s < l.L + a) { const double q = (s - l.L) / R; way = l.dir * std::cos(q) - l.side * std::sin(q); const dvec2 p = l.t + l.side * (R * std::cos(q)) + l.dir * (R * std::sin(q)); return dvec3(p.x, l.ty + ROPE, p.y); }
  s -= l.L + a;
  if (s < l.L) { way = -l.dir; const dvec2 p = l.t - l.dir * s - l.side * R; return dvec3(p.x, l.ropeY(l.L - s), p.y); }
  const double q = (s - l.L) / R; way = -l.dir * std::cos(q) + l.side * std::sin(q);
  const dvec2 p = l.b - l.side * (R * std::cos(q)) - l.dir * (R * std::sin(q));
  return dvec3(p.x, l.by + ROPE, p.y);
}

void DragLifts::update(double dt, const dvec3& viewer) {
  for (size_t i = 0; i < lines_.size(); i++) {
    Line& l = lines_[i];
    const dvec2 m = (l.b + l.t) * 0.5;
    l.near = std::hypot(viewer.x - m.x, viewer.z - m.y) < 900 || mine_ == int(i);
    if (!l.near) continue;
    const bool taking = mine_ == int(i) && hang_ >= 0 && pull_ < 1;
    l.pace += std::clamp((!taking ? 1.0 : pull_ > 0.4 ? 0.62 : 0.36) - l.pace, -1.1 * dt, 0.6 * dt);
    l.rush += std::clamp((mine_ == int(i) && fast && !taking ? 2.0 : 1.0) - l.rush, -1.5 * dt, 1.2 * dt);
    for (Hanger& h : l.h) {
      h.s = wrap(h.s + SPEED * l.pace * l.rush * dt, l.loop());
      const double want = h.who == Free || h.who == Kept || (h.who == You && pull_ < 0.6) ? 0 : 1;
      const double was = h.ext;
      h.ext += std::clamp(want - h.ext, -1.1 * dt, 1.6 * dt);   // (pulled out when you set off, sprung back when let go)
      if (was > 0.02 && want == 0) h.swing = std::min(1.0, h.swing + dt * 2); else h.swing *= std::exp(-dt * 0.5);
    }
  }
}

int DragLifts::nextFree(size_t li) const {
  const Line& l = lines_[li];
  for (size_t i = 0; i < l.h.size(); i++) { const double d = wrap(l.h[i].s - (Line::LOAD + 0.4), l.loop()); if (l.h[i].who == Free && d < 0.5) return int(i); }
  return -1;
}
double DragLifts::wait(size_t li) const {
  const Line& l = lines_[li];
  double best = l.loop();
  for (const Hanger& h : l.h) if (h.who == Free) best = std::min(best, wrap(Line::LOAD + 0.4 - h.s, l.loop()));
  return best / (SPEED * l.rush);
}
int DragLifts::freeOnTheWay(size_t li, const dvec3& eye, double r) const {
  const Line& l = lines_[li];
  for (size_t i = 0; i < l.h.size(); i++) {
    const Hanger& h = l.h[i];
    if (h.who != Free || h.s < 20 || h.s > l.L - 25) continue;
    const dvec2 p = l.track(h.s);
    if (std::hypot(p.x - eye.x, p.y - eye.z) > r) return int(i);
  }
  return -1;
}
DragLifts::Tow DragLifts::tow(size_t li, int i) const {
  const Line& l = lines_[li];
  const Hanger& h = l.h[size_t(i)];
  Tow t;
  // (a drum loops on past the top: whoever still holds on there is let go)
  const double s = h.s > l.L + 1 ? l.L : h.s, u = std::max(Line::LOAD, s - BACK * ease(0, 1, h.ext));
  const dvec2 p = l.track(u, 0.05 * std::sin(u * 0.35 + i));
  t.pos = dvec3(p.x, world_->groundHeight(p.x, p.y), p.y);
  t.heading = l.yaw; t.k = u / l.L; t.top = u >= l.L - Line::OFF || h.s > l.L + 1;
  return t;
}

// ------------------------------------------------------------------ the player
int DragLifts::nearest(const dvec3& p, double r) const {
  int best = -1;
  for (size_t i = 0; i < lines_.size(); i++) { const dvec2 q = lines_[i].load(); const double d = std::hypot(p.x - q.x, p.z - q.y); if (d < r && std::fabs(p.y - lines_[i].by) < 4) { r = d; best = int(i); } }
  return best;
}
bool DragLifts::atQueue(size_t li, const dvec3& p) const {
  const Line& l = lines_[li];
  const dvec2 q = dvec2(p.x, p.z) - l.load();
  const double u = glm::dot(q, l.dir), v = glm::dot(q, l.side);
  return u < 0.9 && u > (l.place.empty() ? -9 : -20) && std::fabs(v) < (!l.place.empty() && u > -9.2 ? 1.25 : 2.4);   // (in the lane between the nets, or at its mouth)
}
bool DragLifts::closeBy(size_t li, const dvec3& p, double heading, bool onFoot, dvec2& way) const {
  const Line& l = lines_[li];
  if (std::fabs(p.y - l.by) > 4) return false;
  const dvec2 me(p.x, p.z), q = me - l.load(), f(std::sin(heading), std::cos(heading));
  const double mouth = l.place.empty() ? -9.0 : -16.2, u = glm::dot(q, l.dir), v = glm::dot(q, l.side), c = std::clamp(u, mouth, 0.0);
  if (std::hypot(v, u - c) > (onFoot ? 3.6 : 7.5)) return false;
  double best = -2;
  for (const dvec2& t : {l.load(), l.load() + l.dir * c, l.load() + l.dir * mouth}) {
    dvec2 w = t - me;
    if (glm::length(w) < 0.8) w = l.dir;
    if (const double k = glm::dot(glm::normalize(w), f); k > best) { best = k; way = w; }
  }
  return true;
}
// From wherever you stand beside the lift to its loading place: over a grid of squares round everything that stands there (the
// nets, the gate, the boards, the machine and its hut), pulled straight and rounded off. You glide round them, never through
void DragLifts::findWay(const Line& l, const dvec3& from, const dvec3& vel) {
  way_.clear(); wayS_.clear(); wayAt_ = 0;
  constexpr double C = 0.3, BODY = 0.42;
  constexpr int N = 110;
  const dvec2 goal = l.load(), me(from.x, from.z);
  const dvec2 o = goal - l.dir * 6.0 - dvec2(N * C * 0.5);
  std::vector<glm::dvec4> near;
  for (const glm::dvec4& q : poles_) if (q.x > o.x - 2 && q.y > o.y - 2 && q.x < o.x + N * C + 2 && q.y < o.y + N * C + 2) near.push_back(q);
  auto clear = [&](const dvec2& p, double body) { for (const glm::dvec4& q : near) if (std::hypot(p.x - q.x, p.y - q.y) < q.z + body) return false; return true; };
  auto open = [&](const dvec2& a, const dvec2& b, double body) { const int n = 1 + int(glm::length(b - a) / 0.12); for (int i = 0; i <= n; i++) if (!clear(glm::mix(a, b, double(i) / n), body)) return false; return true; };
  // (in full swing you first glide out the way you go)
  std::vector<dvec2> pts{me};
  if (const double v = std::hypot(vel.x, vel.z); v > 2.2) {
    dvec2 out = me + dvec2(vel.x, vel.z) / v * std::min(4.5, v * v / 13.0);
    if (glm::length(goal - me) > 1.5 && open(me, out, BODY)) pts.push_back(out);
  }
  const dvec2 begin = pts.back();
  if (open(begin, goal, BODY + 0.1)) pts.push_back(goal);
  else {
    std::vector<uint8_t> wall(size_t(N * N), 0);   // (2: something stands there, 1: close beside it)
    for (const glm::dvec4& q : near) {
      const double R = q.z + BODY + 0.5;
      for (int j = std::max(0, int((q.y - R - o.y) / C)); j <= std::min(N - 1, int((q.y + R - o.y) / C)); j++)
        for (int i = std::max(0, int((q.x - R - o.x) / C)); i <= std::min(N - 1, int((q.x + R - o.x) / C)); i++) {
          const double d = std::hypot(o.x + (i + 0.5) * C - q.x, o.y + (j + 0.5) * C - q.y);
          uint8_t& w = wall[size_t(j * N + i)];
          w = std::max(w, uint8_t(d < q.z + BODY ? 2 : d < R ? 1 : 0));
        }
    }
    auto cell = [&](const dvec2& p) { return std::clamp(int((p.y - o.y) / C), 0, N - 1) * N + std::clamp(int((p.x - o.x) / C), 0, N - 1); };
    const int a = cell(goal), z = cell(begin);
    std::vector<float> cost(size_t(N * N), 1e9f);
    std::vector<int> next(size_t(N * N), -1);
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> Q;
    cost[size_t(a)] = 0; Q.push({0.f, a});
    while (!Q.empty()) {   // (from the loading place outwards: `next` then leads there)
      const auto [k, at] = Q.top(); Q.pop();
      if (at == z) break;
      if (k > cost[size_t(at)]) continue;
      const int x = at % N, y = at / N;
      for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        const int i = x + dx, j = y + dy;
        if ((!dx && !dy) || i < 0 || j < 0 || i >= N || j >= N) continue;
        const uint8_t w = wall[size_t(j * N + i)];
        const float c = k + (dx && dy ? 1.414f : 1.f) * (w == 2 ? 60.f : w == 1 ? 1.7f : 1.f);
        if (c < cost[size_t(j * N + i)]) { cost[size_t(j * N + i)] = c; next[size_t(j * N + i)] = at; Q.push({c, j * N + i}); }
      }
    }
    std::vector<dvec2> raw;
    for (int c = z; c >= 0 && raw.size() < 4000; c = next[size_t(c)]) raw.push_back(o + dvec2((c % N) + 0.5, (c / N) + 0.5) * C);
    raw.push_back(goal);
    auto seen = [&](const dvec2& p, const dvec2& q) { const int n = 1 + int(glm::length(q - p) / 0.15); for (int i = 0; i <= n; i++) if (wall[size_t(cell(glm::mix(p, q, double(i) / n)))] == 2) return false; return true; };
    for (size_t i = 0; i + 1 < raw.size();) {   // (as far straight on as one can see)
      size_t k = i + 1;
      for (size_t t = raw.size() - 1; t > i + 1; t--) if (seen(pts.back(), raw[t])) { k = t; break; }
      pts.push_back(raw[k]);
      i = k;
    }
  }
  // rounded off: every point drawn to the middle of its neighbours, and kept clear of what stands there
  for (size_t i = 0; i + 1 < pts.size(); i++) { const int n = std::max(1, int(glm::length(pts[i + 1] - pts[i]) / 0.15)); for (int k = 0; k < n; k++) way_.push_back(glm::mix(pts[i], pts[i + 1], double(k) / n)); }
  way_.push_back(goal);
  for (int it = 0; it < 90; it++)
    for (size_t i = 1; i + 1 < way_.size(); i++) {
      dvec2 p = way_[i] + ((way_[i - 1] + way_[i + 1]) * 0.5 - way_[i]) * 0.8;
      for (const glm::dvec4& q : near) {
        const dvec2 d = p - dvec2(q.x, q.y);
        const double r = q.z + BODY - 0.04;
        if (std::fabs(d.x) >= r || std::fabs(d.y) >= r) continue;
        if (const double e = glm::length(d); e < r && e > 1e-6) p += d / e * (r - e);
      }
      way_[i] = p;
    }
  for (size_t i = 0; i < way_.size(); i++) wayS_.push_back(i ? wayS_.back() + glm::length(way_[i] - way_[i - 1]) : 0);
}
void DragLifts::start(size_t l, Player& p) {
  mine_ = int(l); hang_ = -1; speed_ = std::min(8.0, p.speed()); from_ = me_ = p.pos; joined_ = reach_ = pull_ = 0; sceneT_ = 9;
  findWay(lines_[l], p.pos, p.vel);
}
// (Dec 31 2026) the ride skipped: you stand where one lets go, on your skis, and glide off
void DragLifts::skip(Player& p) {
  if (mine_ < 0) return;
  Line& l = lines_[size_t(mine_)];
  if (hang_ >= 0) { Hanger& h = l.h[size_t(hang_)]; release(size_t(mine_), hang_); h.ext = 0; h.swing = 0.3; }
  double u = l.L - Line::OFF;
  for (Hanger& h : l.h) {
    const double d = std::fabs(h.s - (l.L - Line::OFF + BACK));
    if (h.who == Skier && d < 3.2) u = l.L - Line::OFF + 3.6;   // (somebody is just letting go there: past them)
    else if (h.who == Free && d < GAP * 0.5) { h.ext = 0.9; h.sat = false; }   // (the one you had: springing back up)
  }
  mine_ = hang_ = -1;
  const dvec2 at = l.track(u);
  p.teleport(at.x, at.y, l.yaw, l.ty + 2.0);
  p.standInPlace(); p.release(SPEED);
}
void DragLifts::step(double dt, Player& p) {
  if (mine_ < 0) return;
  Line& l = lines_[size_t(mine_)];
  const double turn = std::atan2(std::sin(l.yaw - p.heading), std::cos(l.yaw - p.heading));
  const double head = p.heading + std::clamp(turn, -2.4 * dt, 2.4 * dt);
  if (hang_ < 0) {   // to the loading spot, skis up the track, and there the next free plate
    if (way_.empty()) findWay(l, p.pos, dvec3(0));
    const double L = wayS_.back(), dist = L - wayAt_;
    size_t i = 1;
    while (i + 1 < way_.size() && wayS_[i] < wayAt_) i++;
    const dvec2 t = way_.size() > 1 && glm::length(way_[i] - way_[i - 1]) > 1e-6 ? glm::normalize(way_[i] - way_[i - 1]) : l.dir;
    const double w = std::atan2(t.x, t.y), a = dist > 1.0 ? std::atan2(std::sin(w - p.heading), std::cos(w - p.heading)) : turn;
    // (briskly round the nets, slower into the loading place, and no faster than you can turn your skis)
    const double want = std::min(dist > 5 ? 3.4 : 2.4, dist * 1.6) * (fast ? 1.7 : 1.0) * std::clamp(std::cos(a) * 1.25, 0.2, 1.0);
    speed_ += std::clamp(want - speed_, -6 * dt, 3 * dt);
    wayAt_ = std::min(L, wayAt_ + std::max(0.0, speed_) * dt);
    while (i + 1 < way_.size() && wayS_[i] < wayAt_) i++;
    const double seg = way_.size() > 1 ? wayS_[i] - wayS_[i - 1] : 0;
    const dvec2 at = way_.size() > 1 ? glm::mix(way_[i - 1], way_[i], seg > 1e-9 ? std::clamp((wayAt_ - wayS_[i - 1]) / seg, 0.0, 1.0) : 1.0) : l.load();
    const double h = dist > 1.0 ? p.heading + std::clamp(a, -3.0 * dt, 3.0 * dt) : head;
    p.scriptTo(dvec3(at.x, world_->groundHeight(at.x, at.y), at.y), h, speed_, true);
    if (dist < 0.25 && std::fabs(turn) < 0.12) {
      // (the next free stick, as it comes round the wheel behind you)
      for (size_t i = 0; i < l.h.size() && hang_ < 0; i++) if (l.h[i].who == Free) { const double c = wrap(Line::LOAD - l.h[i].s, l.loop()); if (c > 2.2 && c < 4.6) hang_ = int(i); }
      if (hang_ >= 0) { take(size_t(mine_), hang_, You); l.h[size_t(hang_)].sat = false; joined_ = reach_ = pull_ = 0; from_ = p.pos; speed_ = 0; sceneT_ = 0; }
    }
    me_ = p.pos;
    return;
  }
  if (pull_ < 1) {   // standing there: the look back, the hand on the stick, the plate drawn in between the legs
    const double c = wrap(Line::LOAD - l.h[size_t(hang_)].s + l.loop() * 0.5, l.loop()) - l.loop() * 0.5;   // (m still to come)
    if (c < 1.5) reach_ = std::min(1.0, reach_ + dt / 0.75);
    if (c < 0.45 && reach_ > 0.95) pull_ = std::min(1.0, pull_ + dt / 2.1);
    p.scriptTo(from_, head, 0, true);
    me_ = p.pos; speed_ = 0; joined_ = 0;
    return;
  }
  reach_ = 1;
  const Tow t = tow(size_t(mine_), hang_);
  joined_ += dt; speed_ += std::clamp(SPEED * l.rush - speed_, -4 * dt, 2.2 * dt);
  const double k = ease(0, 1.7, joined_);
  const dvec2 at = dvec2(from_.x, from_.z) * (1 - k) + dvec2(t.pos.x, t.pos.z) * k;
  p.scriptTo(dvec3(at.x, world_->groundHeight(at.x, at.y), at.y), head, speed_, true);
  me_ = p.pos;
  if (t.top) letGo(p);
}
bool DragLifts::scene(dvec3& eye, dvec3& at, double dt) {
  if (mine_ < 0 || hang_ < 0 || sceneT_ > 30) return false;
  sceneT_ = pull_ < 1 ? 0 : sceneT_ + dt;
  if (sceneT_ > 1.9) { sceneT_ = 99; return false; }
  const Line& l = lines_[size_t(mine_)];
  const dvec2 q = l.track(Line::LOAD + 3.7, 2.1);
  const dvec3 d(l.dir.x, 0, l.dir.y);
  eye = dvec3(q.x, world_->groundHeight(q.x, q.y) + 1.45, q.y);
  at = me_ + dvec3(0, 1.15, 0) - d * (0.55 * (1 - ease(0, 1, pull_)));
  return true;
}
void DragLifts::letGo(Player& p) {
  if (mine_ >= 0 && hang_ >= 0) release(size_t(mine_), hang_);
  const double v = speed_;
  mine_ = hang_ = -1;
  p.standInPlace(); p.release(v);
}
void DragLifts::stop() { if (mine_ >= 0 && hang_ >= 0) release(size_t(mine_), hang_); mine_ = hang_ = -1; }

// ------------------------------------------------------------------ the stick
DragLifts::Stick DragLifts::stick(const Line& l, int i) const {
  const Hanger& h = l.h[size_t(i)];
  const bool mine = mine_ >= 0 && &lines_[size_t(mine_)] == &l && hang_ == i;
  Stick st;
  dvec2& w = st.way;
  st.out = drum(l, h.s, w) - dvec3(0, OUTLET, 0);
  const dvec3& out = st.out;
  const double sway = std::sin(h.s * 0.9 + double(i) * 2.1) * (0.05 + 0.28 * h.swing);
  dvec3 end = out + dvec3(w.x * sway, -(0.35 + STICK), w.y * sway);
  if (mine) {
    // as one really takes it: it comes low past your left shoulder, you have it above the plate, draw it down in front of
    // you, and the plate goes in between your legs and back under your bum
    const dvec3 f(l.dir.x, 0, l.dir.y), left(l.dir.y, 0, -l.dir.x);
    const double to = wrap(Line::LOAD - h.s + l.loop() * 0.5, l.loop()) - l.loop() * 0.5, low = 1 - ease(0.7, 2.4, to);
    end = glm::mix(end, dvec3(out.x, me_.y + 1.40, out.z) + left * 0.36, pull_ > 0 ? 1.0 : low);
    end = glm::mix(end, me_ + f * 0.46 + left * 0.27 + dvec3(0, 0.98, 0), ease(0.0, 0.42, pull_));
    end = glm::mix(end, me_ + f * 0.40 + left * 0.03 + dvec3(0, 0.62, 0), ease(0.32, 0.68, pull_));
    end = glm::mix(end, me_ + (h.sat ? h.seat : f * -0.17 + dvec3(0, HIP, 0)), ease(0.62, 1.0, pull_));
  } else if (h.ext > 0.001 || h.who == You) {
    const Tow t = tow(size_t(&l - lines_.data()), i);
    end = glm::mix(end, t.pos + (h.sat ? h.seat : dvec3(l.dir.x * -0.17, HIP, l.dir.y * -0.17)), ease(0, 1, h.ext));
  }
  // (the stick's line passes HOOK in front of its plate: turned forward by that much, so that the disc is where it is
  // held and the straight part runs up to the drum)
  const dvec3 v = end - out;
  const double D = std::max(STICK + 0.05, glm::length(v)), ph = std::asin(std::min(0.9, HOOK / D));
  const dvec3 vn = v / glm::length(v), wy(w.x, 0, w.y);
  dvec3 F = wy - vn * glm::dot(wy, vn);
  F = glm::length(F) > 1e-6 ? glm::normalize(F) : dvec3(0, 1, 0);
  st.a = vn * std::cos(ph) + F * std::sin(ph);
  st.len = std::max(STICK + 0.02, D * std::cos(ph));
  return st;
}
dvec3 DragLifts::stickHand(dvec3& down) const {
  if (!waiting()) { down = dvec3(0, -1, 0); return me_; }
  const Stick st = stick(lines_[size_t(mine_)], hang_);
  down = st.a;
  // (taken just above the plate; as that goes down the hand slides up to where one holds on)
  return st.out + st.a * (st.len - (0.36 + (draggear::HOLD - 0.36) * ease(0.50, 1.0, pull_)));
}
double DragLifts::holding() const { return !waiting() ? 0 : pull_ < 1 ? reach_ : 1 - ease(2.6, 4.2, joined_); }   // (on the real stick until it runs as steadily as the riding pose takes it to)

// ------------------------------------------------------------------ drawing
void DragLifts::submit(Renderer& r, const dvec3& cam) {
  for (Line& l : lines_) {
    if (!l.near && std::hypot(cam.x - (l.b.x + l.t.x) * 0.5, cam.z - (l.b.y + l.t.y) * 0.5) > 900) continue;
    const mat4 Y = glm::rotate(mat4(1), float(l.yaw), vec3(0, 1, 0));
    auto put = [&](const std::shared_ptr<Model>& m, const dvec3& p, const mat4& at, double rad, double far, double sh) {
      const double d = glm::length(p - cam);
      if (d > far) return;
      const dvec3 e(rad);
      const bool vis = r.visible(p - e, p + e), cast = d < sh && r.castsShadow(p - e, p + e);
      if (vis || cast) r.submitModel(*m, p, at, nullptr, cast, d < 26 + rad ? 0 : d < 90 ? 1 : 2, vis);
    };
    const dvec3 o(l.b.x, l.by, l.b.y);
    put(l.cables, o, mat4(1), l.L, 900, 0);
    put(drive_, o, Y, 7, 900, 220);
    for (const auto& m : l.place) if (m) put(m, o, Y, 17, 420, 120);
    put(return_, dvec3(l.t.x, l.ty, l.t.y), Y, 7, 900, 220);
    for (const Tower& t : l.towers) { const dvec2 p = l.b + l.dir * t.u; put(tower_, dvec3(p.x, t.ground, p.y), Y, 6, 800, 160); }
    for (size_t i = 0; i < l.h.size(); i++) {
      const Hanger& h = l.h[i];
      dvec2 w;
      const dvec3 p = drum(l, h.s, w);
      const double d = glm::length(p - cam);
      // (Jan 2 2027, the user: "bots can ski up them ontitan": somebody on the lift was drawn twice as far off as the rope that pulls him)
      const double see = h.who != Free ? 560 : 260;
      if (d > see) continue;
      const mat4 B = glm::rotate(mat4(1), float(std::atan2(w.x, w.y)), vec3(0, 1, 0));
      put(box_, p, B, 1.2, see, 40);
      // the stick: hanging under the drum, or pulled out to the plate between your legs
      const Stick st = stick(l, int(i));
      const dvec3 &out = st.out, &a = st.a;
      const double len = st.len;
      // (a frame whose -y runs along the stick, its z the way of travel)
      const vec3 yy = -vec3(a), xx = glm::normalize(glm::cross(yy, vec3(float(w.x), 0.0001f, float(w.y)))), zz = glm::cross(xx, yy);
      mat4 S(vec4(xx, 0), vec4(yy, 0), vec4(zz, 0), vec4(0, 0, 0, 1));
      if (d < (h.who != Free ? see : 140)) put(string_, out, glm::scale(S, vec3(1, float(len - STICK), 1)), 6, see, 0);
      put(plate_, out + a * (len - STICK), S, 2, h.who != Free ? see : 200, 40);
    }
  }
}

} // namespace sl

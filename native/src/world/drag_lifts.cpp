#include "world/drag_lifts.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "player/player.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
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

bool DragLifts::load(gfx::Device& dev, const nlohmann::json& J, World& world, AssetManager& assets) {
  world_ = &world;
  auto part = [&](const char* n, std::vector<float> lods, int k) {
    ModelLoadOptions o; o.lodRatios = std::move(lods); o.maxTextureSize = o.colorTextureSize = k == 1 ? 2048 : 1024;
    auto m = k == 5 ? nullptr : assets.model(std::string("lift/drag_") + n, o);
    return m ? m : own(dev, k);
  };
  tower_ = part("tower", {0.3f, 0.08f}, 0); drive_ = part("drive", {0.25f, 0.06f}, 1); return_ = part("return", {0.3f, 0.08f}, 2);
  box_ = part("headbox", {0.3f}, 3); plate_ = part("seat", {0.3f}, 4); string_ = own(dev, 5);
  for (const auto& j : J) {
    Line l;
    l.name = j.value("name", std::string("Button lift")); l.run = j.value("run", -1);
    l.b = dvec2(j["b"][0].get<double>(), j["b"][1].get<double>()); l.t = dvec2(j["t"][0].get<double>(), j["t"][1].get<double>());
    l.L = glm::length(l.t - l.b); l.dir = (l.t - l.b) / l.L; l.yaw = std::atan2(l.dir.x, l.dir.y);
    l.side = dvec2(-l.dir.y, l.dir.x);   // (the way up is on the right, the models' -x)
    l.by = world.height(l.b.x, l.b.y); l.ty = world.height(l.t.x, l.t.y);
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
    poles_.push_back(glm::dvec4(l.t.x, l.t.y, 0.35, l.ty + 5.4));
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
    for (Hanger& h : l.h) {
      h.s = wrap(h.s + SPEED * dt, l.loop());
      const double want = h.who == Free || h.who == Kept ? 0 : 1;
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
  return best / SPEED;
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
void DragLifts::start(size_t l, Player& p) { mine_ = int(l); hang_ = -1; speed_ = std::min(3.0, p.speed()); from_ = p.pos; joined_ = 0; }
void DragLifts::step(double dt, Player& p) {
  if (mine_ < 0) return;
  Line& l = lines_[size_t(mine_)];
  const double turn = std::atan2(std::sin(l.yaw - p.heading), std::cos(l.yaw - p.heading));
  const double head = p.heading + std::clamp(turn, -2.4 * dt, 2.4 * dt);
  if (hang_ < 0) {   // to the loading spot, skis up the track, and there the next free plate
    const dvec2 q = l.load(), d(q.x - p.pos.x, q.y - p.pos.z);
    const double dist = glm::length(d);
    const double want = std::min(2.4, dist * 1.6);
    speed_ += std::clamp(want - speed_, -5 * dt, 3 * dt);
    const dvec2 n = dist > 1e-3 ? d / dist : l.dir;
    const dvec2 at = dvec2(p.pos.x, p.pos.z) + n * std::min(dist, speed_ * dt);
    double h = head;
    if (dist > 1.6) { const double w = std::atan2(n.x, n.y), a = std::atan2(std::sin(w - p.heading), std::cos(w - p.heading)); h = p.heading + std::clamp(a, -2.6 * dt, 2.6 * dt); }
    p.scriptTo(dvec3(at.x, world_->groundHeight(at.x, at.y), at.y), h, speed_, true);
    if (dist < 0.25 && std::fabs(turn) < 0.12) { const int i = nextFree(size_t(mine_)); if (i >= 0) { hang_ = i; take(size_t(mine_), i, You); joined_ = 0; from_ = p.pos; speed_ = 0; } }
    return;
  }
  const Tow t = tow(size_t(mine_), hang_);
  joined_ += dt; speed_ += std::clamp(SPEED - speed_, -4 * dt, 2.2 * dt);
  const double k = ease(0, 1.4, joined_);
  const dvec2 at = dvec2(from_.x, from_.z) * (1 - k) + dvec2(t.pos.x, t.pos.z) * k;
  p.scriptTo(dvec3(at.x, world_->groundHeight(at.x, at.y), at.y), head, speed_, true);
  if (t.top) letGo(p);
}
void DragLifts::letGo(Player& p) {
  if (mine_ >= 0 && hang_ >= 0) release(size_t(mine_), hang_);
  const double v = speed_;
  mine_ = hang_ = -1;
  p.standInPlace(); p.release(v);
}
void DragLifts::stop() { if (mine_ >= 0 && hang_ >= 0) release(size_t(mine_), hang_); mine_ = hang_ = -1; }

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
    put(return_, dvec3(l.t.x, l.ty, l.t.y), Y, 7, 900, 220);
    for (const Tower& t : l.towers) { const dvec2 p = l.b + l.dir * t.u; put(tower_, dvec3(p.x, t.ground, p.y), Y, 6, 800, 160); }
    for (size_t i = 0; i < l.h.size(); i++) {
      const Hanger& h = l.h[i];
      dvec2 w;
      const dvec3 p = drum(l, h.s, w);
      const double d = glm::length(p - cam);
      if (d > 260) continue;
      const mat4 B = glm::rotate(mat4(1), float(std::atan2(w.x, w.y)), vec3(0, 1, 0));
      put(box_, p, B, 1.2, 260, 40);
      // the stick: hanging under the drum, or pulled out to the plate between your legs
      const dvec3 out = p - dvec3(0, OUTLET, 0);
      const double sway = std::sin(h.s * 0.9 + double(i) * 2.1) * (0.05 + 0.28 * h.swing);
      dvec3 end = out + dvec3(w.x * sway, -(0.35 + STICK), w.y * sway);
      if (h.ext > 0.001) {
        const Tow t = tow(size_t(&l - lines_.data()), int(i));
        const double k = ease(0, 1, h.ext);
        end = glm::mix(end, t.pos + (h.sat ? h.seat : dvec3(l.dir.x * -0.17, HIP, l.dir.y * -0.17)), k);
      }
      // (the stick's line passes HOOK in front of its plate: turned forward by that much, so that the disc is where it is
      // held and the straight part runs up to the drum)
      const dvec3 v = end - out;
      const double D = std::max(STICK + 0.05, glm::length(v)), ph = std::asin(std::min(0.9, HOOK / D));
      const dvec3 vn = v / glm::length(v), wy(w.x, 0, w.y);
      dvec3 F = wy - vn * glm::dot(wy, vn);
      F = glm::length(F) > 1e-6 ? glm::normalize(F) : dvec3(0, 1, 0);
      const dvec3 a = vn * std::cos(ph) + F * std::sin(ph);
      const double len = std::max(STICK + 0.02, D * std::cos(ph));
      // (a frame whose -y runs along the stick, its z the way of travel)
      const vec3 yy = -vec3(a), xx = glm::normalize(glm::cross(yy, vec3(float(w.x), 0.0001f, float(w.y)))), zz = glm::cross(xx, yy);
      mat4 S(vec4(xx, 0), vec4(yy, 0), vec4(zz, 0), vec4(0, 0, 0, 1));
      if (d < 140) put(string_, out, glm::scale(S, vec3(1, float(len - STICK), 1)), 6, 140, 0);
      put(plate_, out + a * (len - STICK), S, 2, 200, 40);
    }
  }
}

} // namespace sl

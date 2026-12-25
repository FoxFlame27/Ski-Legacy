#include "game/officer.h"
#include "game/people.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
struct Box { double x, z, c, s, hw, hd; };   // (axes: (c, -s) across, (s, c) along: a yaw's cos and sin)
Box boxOf(const Collider& k) { const double y = -k.rot; return {k.x, k.z, std::cos(y), std::sin(y), k.hw, k.hd}; }
dvec2 local(const Box& b, double x, double z) { const double dx = x - b.x, dz = z - b.z; return dvec2(dx * b.c - dz * b.s, dx * b.s + dz * b.c); }
dvec2 worldOf(const Box& b, double lx, double lz) { return dvec2(b.x + lx * b.c + lz * b.s, b.z - lx * b.s + lz * b.c); }
/// does the way from a to b cross the box, made bigger by g?
bool crosses(const Box& b, const dvec2& a, const dvec2& e, double g) {
  const dvec2 p = local(b, a.x, a.y), q = local(b, e.x, e.y), d = q - p;
  double t0 = 0, t1 = 1;
  const double h[2] = {b.hw + g, b.hd + g};
  for (int k = 0; k < 2; k++) {
    if (std::fabs(d[k]) < 1e-9) { if (std::fabs(p[k]) >= h[k]) return false; continue; }
    double u = (-h[k] - p[k]) / d[k], w = (h[k] - p[k]) / d[k];
    if (u > w) std::swap(u, w);
    t0 = std::max(t0, u); t1 = std::min(t1, w);
    if (t0 >= t1) return false;
  }
  return true;
}
constexpr double BODY_R = 0.27;
} // namespace

// ------------------------------------------------------------------- what he carries
void OfficerProps::build(gfx::Device& dev) {
  auto mat = [](float rough, float metal) { Material m; m.roughness = rough; m.metallic = metal; m.vertexColor = true; m.shading = 7; m.doubleSided = true; return m; };
  auto tint = [](Geo g, const char* hex) { g.col.assign(g.pos.size(), hexColor(hex)); return g; };
  {
    // the pad: a black leather cover with a steel clip, a stack of slips printed with a head, lines and boxes
    Geo cover = tint(boxGeo(0.108f, 0.172f, 0.006f), "#1a1b1e");
    Geo back = tint(boxGeo(0.112f, 0.012f, 0.014f).translate(0, 0.086f, 0.002f), "#141517");
    cover.append(back);
    Geo paper = tint(boxGeo(0.096f, 0.150f, 0.007f).translate(0, -0.004f, 0.0062f), "#ece9df");
    auto ink = [&](float x, float y, float w, float h, const char* c) { paper.append(tint(boxGeo(w, h, 0.0004f).translate(x, y, 0.0099f), c)); };
    ink(0, 0.057f, 0.084f, 0.013f, "#24508f");
    ink(-0.026f, 0.040f, 0.032f, 0.0022f, "#4a4d55"); ink(0.022f, 0.040f, 0.040f, 0.0022f, "#4a4d55");
    for (int i = 0; i < 6; i++) ink(0, 0.028f - 0.014f * float(i), 0.082f, 0.0007f, "#8c929c");
    ink(0.024f, -0.066f, 0.034f, 0.0007f, "#4a4d55"); ink(-0.031f, -0.066f, 0.018f, 0.010f, "#cfd6e2");
    Geo clip = tint(boxGeo(0.052f, 0.011f, 0.0035f).translate(0, 0.074f, 0.0115f), "#c4c8cd");
    pad = buildModel(dev, {{cover, mat(0.55f, 0)}, {paper, mat(0.9f, 0)}, {clip, mat(0.28f, 0.9f)}}, "officer_pad");
  }
  {
    Geo barrel = tint(cylinderGeo(0.0042f, 0.0042f, 0.118f, 12).translate(0, 0.075f, 0), "#16233f");
    Geo tip = tint(cylinderGeo(0.0036f, 0.0008f, 0.016f, 12).translate(0, 0.008f, 0), "#b9bdc4");
    tip.append(tint(cylinderGeo(0.0046f, 0.0046f, 0.004f, 12).translate(0, 0.092f, 0), "#b9bdc4"));
    tip.append(tint(boxGeo(0.0022f, 0.034f, 0.0016f).translate(0, 0.114f, 0.0054f), "#b9bdc4"));
    pen = buildModel(dev, {{barrel, mat(0.35f, 0)}, {tip, mat(0.25f, 0.9f)}}, "officer_pen");
  }
  {
    // the slip, torn off: a little curled
    Geo g;
    const int N = 8;
    for (int i = 0; i <= N; i++) {
      const float y = 0.15f * float(i) / N, z = 0.010f * std::sin(float(PI) * float(i) / N * 0.9f);
      for (int s = 0; s < 2; s++) { g.pos.push_back(vec3(s ? 0.047f : -0.047f, y, z)); g.nor.push_back(vec3(0, 0, 1)); g.uv.push_back(vec2(float(s), float(i) / N)); g.col.push_back(hexColor(i == N - 1 ? "#24508f" : "#ece9df")); }
      if (i < N) { const uint32_t k = uint32_t(i) * 2; for (uint32_t q : {k, k + 1, k + 3, k, k + 3, k + 2}) g.idx.push_back(q); }
    }
    g.smoothNormals();
    slip = buildModel(dev, {{g, mat(0.9f, 0)}}, "officer_slip");
  }
  {
    // the handcuffs: two rings with their locks, the links between them
    Geo g;
    for (int s = -1; s <= 1; s += 2) {
      Geo ring = torusArcGeo(0.031f, 0.0042f, 8, 26, float(TAU));
      ring.translate(0.056f * float(s), 0, 0);
      g.append(ring);
      g.append(boxGeo(0.020f, 0.030f, 0.010f).translate(0.030f * float(s), 0, 0));
    }
    for (int i = 0; i < 3; i++) { Geo l = torusArcGeo(0.0062f, 0.0016f, 6, 12, float(TAU)); if (i % 2) l.rotateX(float(PI) / 2); l.translate(-0.011f + 0.011f * float(i), 0, 0); g.append(l); }
    cuffs = buildModel(dev, {{tint(g, "#c9ccd1"), mat(0.22f, 0.95f)}}, "officer_cuffs");
  }
}

void Officer::init(World& world, const Scenery& scenery, const PeopleKind& kind) {
  world_ = &world; scenery_ = &scenery; kind_ = &kind;
  if (!kind.rig) return;
  body_ = std::make_unique<OfficerPose>();
  body_->init(kind.rig, [w = &world](double x, double z, double y) { return w->groundHeight(x, z, y); });
}

// ------------------------------------------------------------------- the car
void Officer::sit() {
  at_ = At::Car; t_ = 0; door_ = 0; v = yawV_ = 0; walk_ = false; hands_ = OfficerHands::Free; bend_ = 0; speakT_ = 0; slip = cuffs = false;
  hasFace_ = hasLook_ = false;
  if (body_) body_->snap();
}
void Officer::getOut(bool hurry) {
  hurry_ = hurry;
  if (at_ != At::Car) { if (at_ == At::ToDoor || at_ == At::Open) at_ = At::Foot; return; }
  at_ = At::Out; t_ = 0; walk_ = false; v = yawV_ = 0; bend_ = 0; hands_ = OfficerHands::Free;
}
void Officer::getIn(bool hurry) {
  hurry_ = hurry;
  if (at_ == At::Foot || at_ == At::Shut) { at_ = At::ToDoor; t_ = 0; walk_ = false; hands_ = OfficerHands::Free; hasFace_ = hasLook_ = false; bend_ = 0; speakT_ = 0; slip = cuffs = false; }
}

// ------------------------------------------------------------------- walking
void Officer::turnTo(double h, double to, double rate) {
  const double err = wrapPi(to - yaw);
  yawV_ += (std::clamp(err * 5.5, -rate, rate) - yawV_) * (1 - std::exp(-h * 11));
  yaw = wrapPi(yaw + yawV_ * h);
}

// the way round what stands between him and the goal: the corners of the boxes near him, the shortest line past them
dvec3 Officer::way(const dvec3& goal, double& left) {
  const dvec2 a(pos.x, pos.z), e(goal.x, goal.z);
  left = glm::length(e - a);
  Box bx[10];
  int nb = 0;
  auto take = [&](const Collider& k) {
    if (nb >= 10 || k.r >= 0 || k.hw <= 0 || k.top < pos.y + 0.45 || k.downUntil > 0) return;
    if (std::hypot(k.x - a.x, k.z - a.y) > 14 + k.hw + k.hd) return;
    const Box b = boxOf(k);
    if (crosses(b, e, e, 0.02)) return;   // (the goal lies in it: no way round)
    bx[nb++] = b;
  };
  if (hasYours_) take(yours_);
  for (const Collider& k : scenery_->dynamic) take(k);
  if (const auto* near = scenery_->collidersNear(pos.x, pos.z)) for (int i : *near) take(scenery_->colliders()[size_t(i)]);
  constexpr double G = 0.34;
  auto open = [&](const dvec2& p, const dvec2& q, bool fromHim) {
    for (int i = 0; i < nb; i++) {
      // (he stands close to it already, or the way ends close to it, at his own car's door: only not through it)
      const double in = (fromHim && crosses(bx[i], p, p, G)) || crosses(bx[i], q, q, G) ? 0.0 : G;
      if (crosses(bx[i], p, q, in)) return false;
    }
    return true;
  };
  if (!nb || open(a, e, true)) return goal;
  dvec2 P[42];
  double D[42];
  int from[42];
  bool done[42];
  int n = 0;
  P[n++] = a; P[n++] = e;
  for (int i = 0; i < nb; i++) for (int s = 0; s < 4; s++) {
    const dvec2 c = worldOf(bx[i], (s & 1 ? 1 : -1) * (bx[i].hw + 0.48), (s & 2 ? 1 : -1) * (bx[i].hd + 0.48));
    bool ok = true;
    for (int j = 0; j < nb; j++) ok = ok && !crosses(bx[j], c, c, G);
    if (ok && n < 42) P[n++] = c;
  }
  for (int i = 0; i < n; i++) { D[i] = 1e18; from[i] = -1; done[i] = false; }
  D[0] = 0;
  for (;;) {
    int k = -1;
    for (int i = 0; i < n; i++) if (!done[i] && D[i] < 1e17 && (k < 0 || D[i] < D[k])) k = i;
    if (k < 0 || k == 1) break;
    done[k] = true;
    for (int i = 1; i < n; i++) if (!done[i]) {
      const double d = D[k] + glm::length(P[i] - P[k]);
      if (d < D[i] && open(P[k], P[i], k == 0)) { D[i] = d; from[i] = k; }
    }
  }
  if (from[1] < 0) return goal;
  left = D[1];
  int k = 1;
  while (from[k] > 0) k = from[k];
  return dvec3(P[k].x, pos.y, P[k].y);
}

void Officer::walk(double h, const dvec3& goal, double vmax, double stop, bool hurry) {
  const double direct = std::hypot(goal.x - pos.x, goal.z - pos.z);
  arrived_ = direct < stop + (arrived_ ? 0.22 : 0.0);
  double want = 0;
  if (!arrived_) {
    planT_ -= h;
    if (planT_ <= 0 || glm::length(planGoal_ - goal) > 0.6 || std::hypot(corner_.x - pos.x, corner_.z - pos.z) < 0.35) { planT_ = 0.3; planGoal_ = goal; corner_ = way(goal, planLeft_); }
    double dir = std::atan2(corner_.x - pos.x, corner_.z - pos.z);
    // (a tree or a post straight ahead: past it on the freer side)
    dodge_ -= h;
    if (dodge_ > 0) dir = std::atan2(goal.x - pos.x, goal.z - pos.z) + dodgeS_ * 1.35;
    else if (v > 0.6) {
      const double far = 0.7 + 0.45 * v, sx = std::sin(yaw), sz = std::cos(yaw);
      if (const Tree* t = scenery_->treeAt(pos.x + sx * far * 0.6, pos.z + sz * far * 0.6, 0.35 + far * 0.35, false)) {
        const double side = (double(t->x) - pos.x) * sz - (double(t->z) - pos.z) * sx;
        dir = std::atan2(goal.x - pos.x, goal.z - pos.z) + (side >= 0 ? -0.75 : 0.75);
      }
    }
    const double err = std::fabs(wrapPi(dir - yaw));
    want = std::min(vmax, std::sqrt(2 * (hurry ? 3.2 : 1.35) * std::max(0.0, std::max(direct, planLeft_ - 0.3) - stop * 0.8)) + 0.18);
    if (err > 1.1) want = v > 1.2 ? 0.9 : 0; else want *= std::max(0.3, std::cos(err));
    // uphill is hard work
    const double gx = world_->height(pos.x + 1, pos.z) - world_->height(pos.x - 1, pos.z), gz = world_->height(pos.x, pos.z + 1) - world_->height(pos.x, pos.z - 1);
    want *= std::clamp(1.2 - std::hypot(gx, gz) * 0.9, 0.35, 1.0);
    turnTo(h, dir, v < 0.4 ? 3.3 : 3.9 - 0.25 * v);
    turning_ = false;
  } else if (hasFace_ && at_ == At::Foot) {
    // (standing: his eyes go first, he only turns himself when you are well round the side)
    const double to = std::atan2(face_.x - pos.x, face_.z - pos.z), err = std::fabs(wrapPi(to - yaw));
    if (err > 0.42) turning_ = true; else if (err < 0.06) turning_ = false;
    if (turning_ && v < 0.6) turnTo(h, to, 2.7); else yawV_ *= std::exp(-h * 10);
  } else yawV_ *= std::exp(-h * 10);
  const double up = 1.7 + 0.55 * vmax, down = hurry ? 5.5 : 3.2;
  v += std::clamp(want - v, -down * h, up * h);
  if (v < 0.02 && want <= 0) v = 0;
  pos.x += std::sin(yaw) * v * h; pos.z += std::cos(yaw) * v * h;
}

void Officer::pushOut() {
  auto one = [&](const Collider& k) {
    if (k.top < pos.y + 0.45 || k.downUntil > 0) return;
    // (his own car he may stand right up to)
    const double R = std::hypot(k.x - car_[3].x, k.z - car_[3].z) < 0.6 ? 0.13 : BODY_R;
    if (k.r >= 0) {
      const double dx = pos.x - k.x, dz = pos.z - k.z, d = std::hypot(dx, dz), m = k.r + BODY_R;
      if (d < m && d > 1e-6) { pos.x = k.x + dx / d * m; pos.z = k.z + dz / d * m; }
      return;
    }
    if (k.hw <= 0) return;
    const Box b = boxOf(k);
    dvec2 l = local(b, pos.x, pos.z);
    const double px = b.hw + R - std::fabs(l.x), pz = b.hd + R - std::fabs(l.y);
    if (px <= 0 || pz <= 0) return;
    if (std::max(px, pz) > 6) return;   // (deep inside a big box: a roof he walks under)
    if (px < pz) l.x += (l.x >= 0 ? px : -px); else l.y += (l.y >= 0 ? pz : -pz);
    const dvec2 w = worldOf(b, l.x, l.y);
    pos.x = w.x; pos.z = w.y;
  };
  if (hasYours_) one(yours_);
  for (const Collider& k : scenery_->dynamic) one(k);
  if (const auto* near = scenery_->collidersNear(pos.x, pos.z)) for (int i : *near) one(scenery_->colliders()[size_t(i)]);
  if (const Tree* t = scenery_->treeAt(pos.x, pos.z, BODY_R, false)) {
    const double dx = pos.x - t->x, dz = pos.z - t->z, d = std::hypot(dx, dz), m = double(t->trunk) + BODY_R;
    if (d < m && d > 1e-6) { pos.x = t->x + dx / d * m; pos.z = t->z + dz / d * m; }
  }
}

void Officer::step(double h) {
  t_ += h;
  const double fast = hurry_ ? 1.35 : 1.0;
  switch (at_) {
    case At::Car: door_ = 0; pos = spot(three::V3(0.39, 0, 0.12)); yaw = carYaw_; v = 0; return;
    case At::Out: {
      t_ += h * (fast - 1);
      door_ = OfficerPose::doorOut(t_);
      const three::V3 o = OfficerPose::outAt();
      pos = spot(o); yaw = wrapPi(carYaw_ + PI / 2); v = 0; yawV_ = 0;
      if (t_ >= OfficerPose::OUT_S) { at_ = hurry_ ? At::Foot : At::Shut; t_ = 0; arrived_ = false; planT_ = 0; }
      return;
    }
    case At::Shut: {
      // a step back out of the door's way, and a push
      const dvec3 b = spot(OfficerPose::besideDoor());
      if (door_ > 0.98) { walk(h, b, 1.1, 0.16, false); if (!arrived_ && t_ < 3) break; }
      turnTo(h, carYaw_ + 0.15, 3.2); v = std::max(0.0, v - 3 * h);
      if (std::fabs(wrapPi(carYaw_ + 0.15 - yaw)) < 0.7 || door_ < 0.98) door_ = std::max(0.0, door_ - h / 0.55 * (0.35 + 1.1 * (1 - door_)));
      if (door_ <= 0) { at_ = At::Foot; t_ = 0; arrived_ = false; planT_ = 0; }
      break;
    }
    case At::Foot: {
      if (walk_) walk(h, goal_, vmax_, stop_, vmax_ > 2.4);
      else { arrived_ = true; const dvec3 here = pos; walk(h, here, 0.5, 0.5, vmax_ > 2.4); }
      break;
    }
    case At::ToDoor: {
      const dvec3 b = spot(door_ > 0.5 ? OfficerPose::inAt() : OfficerPose::besideDoor());
      walk(h, b, hurry_ ? 3.4 : 1.55, 0.2, false);
      if (arrived_ || t_ > 40) { at_ = door_ > 0.5 ? At::StepIn : At::Open; t_ = 0; arrived_ = false; planT_ = 0; }
      break;
    }
    case At::Open: {
      const double to = carYaw_ - 0.55;
      turnTo(h, to, 3.4); v = std::max(0.0, v - 3 * h);
      if (t_ > 0.45 || std::fabs(wrapPi(to - yaw)) < 0.4) door_ = std::min(1.0, door_ + h / 0.6 * (0.5 + door_));
      if (door_ >= 1 && t_ > 0.6) { at_ = At::StepIn; t_ = 0; arrived_ = false; planT_ = 0; }
      break;
    }
    case At::StepIn: {
      // up to the sill, turned the way the car stands (measured to the point: the seat is where it is)
      const dvec3 b = spot(OfficerPose::inAt());
      const double d = std::hypot(b.x - pos.x, b.z - pos.z);
      if (d > 0.10 && t_ < 2.5) walk(h, b, 1.0, 0.08, false);
      else {
        turnTo(h, carYaw_, 3.4); v = 0;
        const double k = 1 - std::exp(-h * 7);
        pos.x += (b.x - pos.x) * k; pos.z += (b.z - pos.z) * k;
        if (std::fabs(wrapPi(carYaw_ - yaw)) < 0.10 && d < 0.05) { at_ = At::In; t_ = 0; }
        else if (t_ > 4.5) { at_ = At::In; t_ = 0; }
      }
      pos.y = world_->groundHeight(pos.x, pos.z, pos.y + 1);
      return;   // (between his own car and its door: no pushing out)
    }
    case At::In: {
      t_ += h * (fast - 1);
      door_ = OfficerPose::doorIn(t_);
      pos = spot(OfficerPose::inAt()); yaw = carYaw_; v = 0;
      if (t_ >= OfficerPose::IN_S) { at_ = At::Car; t_ = 0; door_ = 0; }
      return;
    }
  }
  pushOut();
  pos.y = world_->groundHeight(pos.x, pos.z, pos.y + 1);
}

void Officer::update(double dt, const dvec3& cam) {
  if (!world_ || dt <= 0) return;
  dt = std::min(dt, 0.25);
  speakT_ = std::max(0.0, speakT_ - dt);
  const dvec3 was = pos;
  const int n = std::max(1, int(std::ceil(dt * 40)));
  for (int i = 0; i < n; i++) step(dt / n);
  // (against a wall he does not go on striding: slower, and after a moment round it the other way)
  if (at_ == At::Foot && walk_ && !arrived_ && v > 0.5) {
    const double got = std::hypot(pos.x - was.x, pos.z - was.z) / dt;
    if (got < 0.5 * v) { v = std::max(0.45, got + 0.2); stuck_ += dt; } else stuck_ = std::max(0.0, stuck_ - dt);
    if (stuck_ > 0.9) { stuck_ = 0; dodge_ = 1.1; dodgeS_ = -dodgeS_; }
  } else stuck_ = 0;
  if (!ready()) return;
  // posed where it can be seen: every frame near by, less often far off, not at all beyond
  const double d = glm::length(pos - cam);
  if (d > 170) { posed_ = false; return; }
  poseAcc_ += dt;
  if (d > 70 && poseAcc_ < 0.05) return;
  const double pt = poseAcc_;
  poseAcc_ = 0;
  OfficerDo D;
  D.pos = pos; D.heading = yaw; D.speed = v;
  D.speak = speakT_ > 0 ? 1 : 0;
  D.bend = bend_;
  D.car = car_; D.steer = steer_; D.carT = t_;
  D.hasLook = hasLook_; D.look = look_;
  switch (at_) {
    case At::Car: D.carMode = OfficerDo::Sit; break;
    case At::Out: D.carMode = OfficerDo::Out; if (t_ < 0.9) D.hasLook = false; break;
    case At::In: D.carMode = OfficerDo::In; D.hasLook = false; break;
    case At::Shut: case At::Open: case At::StepIn: {
      // his hand goes with the door's edge
      const double a = door_ * OfficerPose::DOOR_OPEN;
      D.hands = OfficerHands::Door; D.hasAt = true;
      D.at = spot(three::V3(0.86 + 1.16 * std::sin(a), 0.98, 1.03 - 1.16 * std::cos(a)));
      if (at_ == At::StepIn || (at_ == At::Shut && door_ > 0.98 && v > 0.3)) { D.hands = OfficerHands::Free; D.hasAt = false; }
      else { D.hasLook = true; D.look = D.at; }
      break;
    }
    default:
      D.hands = hands_; D.hasAt = hasHandAt_; D.at = handAt_;
      // (a run is for the arms to run with)
      if (v > 2.6 && hands_ != OfficerHands::Reach) D.hands = OfficerHands::Free;
      break;
  }
  if (!posed_ || glm::length(pos - was) > 2.5) body_->snap();
  body_->update(pt, D);
  posed_ = true;
}

void Officer::draw(Renderer& r, const OfficerProps& P, const dvec3& cam) const {
  if (!posed_ || !kind_ || !kind_->draw) return;
  const double d = glm::length(pos - cam);
  if (d > (at_ == At::Car ? 45 : 170) || !r.visible(pos - dvec3(1.2, 0.5, 1.2), pos + dvec3(1.2, 2.2, 1.2))) return;
  const three::Q q = body_->rootQuat();
  r.submitModel(*kind_->draw, body_->rootPos(), glm::mat4_cast(quat(float(q.w), float(q.x), float(q.y), float(q.z))), &body_->pose(), d < 45);
  if (d > 40 || at_ == At::Car) return;
  auto put = [&](const std::shared_ptr<Model>& m, const glm::dmat4& M) {
    if (!m) return;
    const dvec3 o(M[3]);
    glm::dmat4 L = M;
    L[3] = glm::dvec4(0, 0, 0, 1);
    r.submitModel(*m, o, mat4(L), nullptr, false);
  };
  const bool writing = hands_ == OfficerHands::Write, giving = hands_ == OfficerHands::Give;
  if (body_->writing() > 0.35) put(P.pad, body_->pad() * glm::translate(glm::dmat4(1), dvec3(0, 0, 0.004)));
  const glm::dmat4 R = body_->hand(1);
  // (the pen between thumb and fingers, its point past the fingertips; the slip and the handcuffs in the fingers)
  if (writing && body_->writing() > 0.5)
    put(P.pen, R * glm::translate(glm::dmat4(1), dvec3(0, 0.050, 0.012)) * glm::rotate(glm::dmat4(1), 0.75 - PI, dvec3(1, 0, 0)));
  if (giving && slip) put(P.slip, R * glm::translate(glm::dmat4(1), dvec3(0, 0.045, 0.006)));
  if (cuffs && P.cuffs) {
    // (once they are on they stay on your wrists)
    if (hands_ == OfficerHands::Cuff || hands_ == OfficerHands::Hold) put(P.cuffs, glm::translate(glm::dmat4(1), cuffAt_) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)));
    else put(P.cuffs, R * glm::translate(glm::dmat4(1), dvec3(0, 0.03, 0.02)) * glm::rotate(glm::dmat4(1), PI / 2, dvec3(0, 0, 1)));
  }
}

} // namespace sl

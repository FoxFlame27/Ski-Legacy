#include "game/race_crash.h"
#include <algorithm>
#include <cmath>

namespace sl::racebots {
namespace {
using three::V3;
constexpr double PI = 3.14159265358979323846, G = 9.81, STEP = 1 / 120.0;
constexpr int MAX_BODIES = 4;
constexpr double UP_TIME = 1.5, WALK = 1.7, FETCH_MAX = 14;
double cl(double x, double a, double b) { return std::min(b, std::max(a, x)); }
double turn(double a) { return std::atan2(std::sin(a), std::cos(a)); }
}

int Crash::bodies_ = 0;

Crash::Crash(const CrashPlace& at, SkierRig* rig, const dvec3& p, const dvec3& dv, double h, double sd, double patience, unsigned seed)
    : pos(p), vel(dv), heading(h), v(std::hypot(dv.x, dv.z)), side(sd >= 0 ? 1 : -1), at_(at), patience_(patience), spin_(side * 2.5) {
  if (v > 0.3) heading = std::atan2(dv.x, dv.z);
  if (!rig || bodies_ >= MAX_BODIES) return;
  DollPose q;
  rig->readDoll(q);
  if (!(glm::length(q.pelvis - V3(p)) < 2.5)) return;   // (not posed here yet)
  doll_ = std::make_unique<Doll>();
  bodies_++;
  doll_->b.world = at.world; doll_->b.scenery = at.scenery; doll_->b.solids = at.solids;
  doll_->b.bind(doll_->d);
  doll_->d.solid = [this](V3& q, double r, V3& n) {
    if (doll_->b.push(q, r, n)) return true;
    return net && net(q, r, n);
  };
  const double sp = glm::length(dv);
  const V3 up(0, 1, 0), d = sp > 0.3 ? V3(dv / sp) : V3(std::sin(h), 0, std::cos(h)), right = glm::cross(d, up);
  const V3 spin = glm::cross(up, right * side) * cl(1.2 + sp * 0.2, 1.2, 4.5) + glm::cross(up, d) * cl(sp * 0.15, 0, 3);
  doll_->d.start(q, V3(dv), spin, 0.7, seed);
  doll_->b.look(doll_->d.centre());
}

Crash::~Crash() { if (doll_) bodies_--; }

void Crash::update(double dt) {
  dt = std::min(dt, 0.1);
  t += dt;
  if (doll_) body(dt); else slide(dt);
}

// far off: down on its side, the snow brakes it and the slope pulls
void Crash::slide(double dt) {
  if (stage == Stage::Tumble) {
    const double hx = std::sin(heading), hz = std::cos(heading), dir = heading;
    const double fall = (floorAt(pos.x - hx, pos.z - hz) - floorAt(pos.x + hx, pos.z + hz)) / 2;
    v = std::max(0.0, v + (G * cl(fall, -0.6, 0.6) - 0.6 * G) * dt);
    heading = dir + spin_ * std::exp(-t * 1.6) * dt * std::min(1.0, v / 4);
    pos.x += hx * v * dt; pos.z += hz * v * dt;
    V3 q(pos), n;
    if (net && net(q, 0.4, n)) { pos.x = q.x; pos.z = q.z; v *= 0.4; }   // (caught by the net)
    if ((v < 0.25 && t > 0.7) || t > 9) { v = 0; next(Stage::Lie); }
  } else if (stage == Stage::Lie) { if (t > 0.6 + patience_ * 1.4) next(Stage::GetUp); }
  else if (t > UP_TIME) next(Stage::Done);
  pos.y = floorAt(pos.x, pos.z);
  vel = dvec3(std::sin(heading) * v, 0, std::cos(heading) * v);
}

void Crash::body(double dt) {
  Ragdoll& d = doll_->d;
  if (stage == Stage::GetUp || stage == Stage::Fetch) d.follow(V3(pos.x, pos.y + 0.6, pos.z));
  for (acc_ = std::min(acc_ + dt, 0.1); acc_ >= STEP; acc_ -= STEP) {
    if (!d.on()) continue;
    if (d.body()) doll_->b.look(d.centre());
    d.step(STEP);
  }
  if (lying()) {
    const DollPose p = d.pose(1);
    const V3 c = p.pelvis;
    pos = dvec3(c.x, std::max(floorAt(c.x, c.z), c.y - 0.95), c.z);
    vel = dvec3(d.velocity()); v = glm::length(vel);
    if (stage == Stage::Tumble) { if (d.quiet() > 0.2 || t > 12) next(Stage::Lie); return; }
    if (t < 0.5 + patience_ * 1.3) return;
    // up: getting up starts from one side, the head to `side`
    V3 h = p.chest - p.pelvis;
    const V3 U = three::normalize(h), R = (p.hip[1] - p.hip[0]) + (p.sh[1] - p.sh[0]);
    h.y = 0;
    if (glm::length(h) > 0.12) {
      const V3 f = glm::cross(V3(0, 1, 0), three::normalize(h));
      side = glm::dot(f, glm::cross(U, R)) >= 0 ? 1 : -1;
      heading = std::atan2(f.x * side, f.z * side);
    }
    v = 0; vel = dvec3(0);
    d.letGo();
    next(Stage::GetUp);
    return;
  }
  pos.y = floorAt(pos.x, pos.z);
  if (stage == Stage::GetUp) {
    if (t > UP_TIME) next(d.lost[0] || d.lost[1] ? Stage::Fetch : Stage::Done);
    return;
  }
  // on foot to the ski, into it, the next one
  int k = -1;
  double best = 1e9;
  V3 to(0);
  for (int i = 0; i < 2; i++) if (d.lost[i]) {
    const V3 q = d.skiAt(i);
    const double l = std::hypot(q.x - pos.x, q.z - pos.z);
    if (l < best) { best = l; k = i; to = q; }
  }
  if (k < 0 || t > FETCH_MAX) { v = 0; vel = dvec3(0); next(Stage::Done); return; }
  if (best < 0.7) { d.lost[k] = false; v = 0; return; }
  const double dh = turn(std::atan2(to.x - pos.x, to.z - pos.z) - heading);
  heading += cl(dh * std::min(1.0, dt * 6), -4 * dt, 4 * dt);
  v += (WALK * std::max(0.2, std::cos(dh)) - v) * std::min(1.0, dt * 4);
  vel = dvec3(std::sin(heading) * v, 0, std::cos(heading) * v);
  pos.x += vel.x * dt; pos.z += vel.z * dt;
  if (V3 q(pos), n; net && net(q, 0.3, n)) { pos.x = q.x; pos.z = q.z; }
  pos.y = floorAt(pos.x, pos.z);
}

void Crash::pose(RigState& st, SkierRig& rig) const {
  st = RigState{};
  st.heading = heading; st.speed = v;
  const bool fetch = stage == Stage::Fetch;
  rig.setCarry(fetch);
  if (fetch) { st.mode = v > 0.1 ? RigMode::Walk : RigMode::Idle; st.carry = true; }
  else {
    const double up = stage == Stage::GetUp ? cl(t / UP_TIME, 0, 1) : stage == Stage::Done ? 1 : 0;
    st.mode = RigMode::Fall; st.hasFall = true; st.fallSide = side > 0 ? 1 : -1;
    st.fallT = doll_ || stage != Stage::Tumble ? 3 : t;
    st.fall.getUp = up;
    st.fall.roll = side * PI / 2 * (!doll_ && stage == Stage::Tumble ? cl(t / 0.35, 0, 1) : 1) * (1 - three::smoothT(up, 0, 0.62));
    if (!doll_ && stage == Stage::Tumble) st.flail = cl(v / 9, 0, 1);
    st.hasFallHeading = true; st.fallHeading = heading;
  }
  if (!doll_) return;
  const DollPose p = doll_->d.pose(cl(acc_ / STEP, 0, 1));
  if (doll_->d.body()) { st.doll = true; st.dollPose = p; }
  for (int i = 0; i < 2; i++) if (doll_->d.lost[i]) {
    st.skiLies[i] = true; st.skiLiesP[i] = (p.tip[i] + p.tail[i]) * 0.5; st.skiLiesF[i] = p.tip[i] - p.tail[i]; st.skiLiesU[i] = p.skiUp[i];
  }
}

} // namespace sl::racebots

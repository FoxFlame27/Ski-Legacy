// see tow_truck.h
#include "game/tow_truck.h"
#include "core/log.h"
#include "engine/model.h"
#include "engine/renderer.h"
#include "game/shapes.h"
#include "world/scenery.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
constexpr float ROOF_Y = 2.85f, ROOF_Z = 2.05f;   // (the cab roof, found on the model)
constexpr double LANE = 1.6, V_ROAD = 15, AWAY = 280, RAMP = 3.1, GAP = RAMP + 0.5, SHIFT = 26, BACK = 13, PULL_OUT = 11;
double ease(double k) { k = std::clamp(k, 0.0, 1.0); return k * k * (3 - 2 * k); }
}

void TowTruck::at(double s, dvec3& p, dvec2& d) const {
  const size_t n = way_.size();
  size_t i = size_t(std::clamp(s / 2, 0.0, double(n - 2)));
  while (i + 2 < n && way_[i + 1].s < s) i++;
  while (i > 0 && way_[i].s > s) i--;
  const P &a = way_[i], &b = way_[i + 1];
  const double L = std::max(1e-6, b.s - a.s), t = (s - a.s) / L;
  p = dvec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
  const P &e = way_[i ? i - 1 : 0], &f = way_[std::min(n - 1, i + 2)];   // (the heading over ~6 m: no kink at a point)
  d = glm::normalize(dvec2(f.x - e.x, f.z - e.z));
}

bool TowTruck::start(const glm::dmat4& car, double len, double wid, const dvec3& eye, const vec3& look) {
  stop();
  if (!world || !transport) return false;
  if (!tried_) { tried_ = true; if (model) truck_ = model(); if (!truck_) SL_WARN("[tow] no tow truck model in the play pack"); }
  const dvec3 c(car[3]);
  const Transport::RoadHit h = transport->nearestRoad(c.x, c.z, 16);
  if (h.road < 0 || !truck_) return false;
  // the road both ways from the car, on over its ends into the roads that go on from there
  auto run = [&](int dir) {
    std::vector<dvec3> o;
    int ri = h.road, dr = dir;
    double s = h.s, got = 0;
    std::vector<int> been;
    while (got < AWAY + 120) {
      const Road& r = transport->roads[size_t(ri)];
      const double end = dr > 0 ? r.length : 0;
      for (; (end - s) * dr > 0 && got < AWAY + 120; s += 2 * dr, got += 2) { const RoadPoint q = roadAt(r, s); o.push_back({q.x, q.y, q.z}); }
      if (got >= AWAY + 120 || o.empty()) break;
      been.push_back(ri);
      int best = -1, bd = 1; double bs = 0, bl = 40;
      const dvec3 e = o.back();
      for (size_t k = 0; k < transport->roads.size(); k++) {
        if (std::find(been.begin(), been.end(), int(k)) != been.end()) continue;
        const Road& w = transport->roads[k];
        for (int i = 0; i < w.n; i++) {
          if (std::hypot(w.X[size_t(i)] - e.x, w.Z[size_t(i)] - e.z) > 7 || std::fabs(w.Y[size_t(i)] - e.y) > 3) continue;
          const double at = w.S[size_t(i)];
          for (int g : {1, -1}) if (const double left = g > 0 ? w.length - at : at; left > bl) { bl = left; best = int(k); bd = g; bs = at; }
        }
      }
      if (best < 0) break;
      ri = best; dr = bd; s = bs;
    }
    return o;
  };
  const std::vector<dvec3> a = run(1), b = run(-1);
  // it comes from the side you don't see (or the one further off), and drives on the other way; above all so that the car lies in its
  // own lane: those who wait stand behind the car then, never between it and the truck
  auto own = [&](const std::vector<dvec3>& w) {
    if (w.size() < 6) return 0.0;
    const dvec2 d = glm::normalize(dvec2(w[0].x - w[4].x, w[0].z - w[4].z));   // (the way it would come)
    return (c.x - w[0].x) * -d.y + (c.z - w[0].z) * d.x < -0.5 ? 400.0 : 0.0;
  };
  auto seen = [&](const std::vector<dvec3>& w) {
    if (w.size() < 35) return 1e9;   // (under 70 m of road: not from there)
    const dvec3 e = w[std::min(w.size() - 1, size_t(AWAY / 2))] - eye;
    const double d = std::hypot(e.x, e.z);
    return (e.x * look.x + e.z * look.z) / std::max(1.0, d) * 100 - std::min(d, 300.0) + own(w);
  };
  const double sa = seen(a), sb = seen(b);
  if (std::min(sa, sb) > 1e8) return false;
  const bool fromA = sa <= sb;
  const std::vector<dvec3>&in = fromA ? a : b, &out = fromA ? b : a;
  way_.clear();
  auto add = [&](const dvec3& p) {
    if (!way_.empty() && std::hypot(p.x - way_.back().x, p.z - way_.back().z) < 0.5) return;
    way_.push_back({p.x, p.y, p.z, way_.empty() ? 0 : way_.back().s + std::hypot(p.x - way_.back().x, p.z - way_.back().z)});
  };
  for (size_t i = std::min(in.size(), size_t(AWAY / 2)); i-- > 1;) add(in[i]);
  for (const dvec3& p : out) add(p);
  if (way_.size() < 40) return false;
  carHalf_ = len / 2; carWide_ = wid / 2; out_ = 1e9; lined_ = go_ = false; gateT_ = held_ = 0;
  const double cl = plan(car);
  s_ = HALF_L; lat_ = LANE; v = V_ROAD; age_ = t_ = stuck_ = ramp_ = u_ = 0; empty_ = done_ = false;
  phase = Phase::Coming;
  place(0);
  SL_INFO("[tow] the truck sets out %.0f m before the car (%.1f m off the road's middle%s), %.0f m of road after it", sCar_ - s_, cl, to_[3][3] > 0 ? ", across it" : "", way_.back().s - sCar_);
  return true;
}

double TowTruck::plan(const glm::dmat4& car) {
  const dvec3 c(car[3]);
  // where the car lies on it, and across it
  double bd = 1e18;
  for (const P& p : way_) if (const double d = std::hypot(p.x - c.x, p.z - c.z); d < bd) { bd = d; sCar_ = p.s; }
  dvec3 p; dvec2 d;
  at(sCar_, p, d);
  const dvec2 R(-d.y, d.x);
  const double cl = (c.x - p.x) * R.x + (c.z - p.z) * R.y;
  sCar_ += (c.x - p.x) * d.x + (c.z - p.z) * d.y;
  car_ = car; at0_ = c;
  const double cy = std::atan2(car[2][0], car[2][2]), rel = wrapPi(cy - std::atan2(d.x, d.y));
  flip_ = std::fabs(rel) > PI / 2;   // (it goes up tail first then: no need to turn it round)
  const double ext = std::fabs(std::sin(rel)) * carHalf_ + std::fabs(std::cos(rel)) * carWide_, room = HALF_W + 0.45;
  passLat_ = LANE;
  to_ = glm::dmat4(0);
  if (cl >= 0) passLat_ = std::min(LANE, cl - ext - room); else if (cl + ext + room > LANE) passLat_ = cl + ext + room;
  if (std::fabs(passLat_) > 2.5) {   // (it lies across the road: first straight and to the edge with it)
    const double side = cl >= 0 ? 1 : -1;
    passLat_ = -side * 1.75;
    to_ = standing(p.x + R.x * side * 2.3, p.z + R.y * side * 2.3, std::atan2(d.x, d.y) + (flip_ ? PI : 0), c.y);
  }
  // (round the car, back over in front of it until it stands straight, then straight back to it)
  endLat_ = std::clamp(to_[3][3] > 0 ? (cl >= 0 ? 2.3 : -2.3) : cl, -2.1, 2.1);
  stand_ = sCar_ + carHalf_ + GAP + HALF_L;
  on_ = std::min(way_.back().s - HALF_L - 1, sCar_ + carHalf_ + HALF_L + 1 + BACK + 1.5);
  return cl;
}

void TowTruck::carStands(const glm::dmat4& car) {
  if (phase == Phase::Pass || phase == Phase::Back || phase == Phase::Ramps) { car_ = car; return; }
  if (phase != Phase::Coming || std::hypot(car[3][0] - at0_.x, car[3][2] - at0_.z) < 0.3 || s_ > sCar_ - carHalf_ - HALF_L - 3) return;
  const double was = lateral(s_);
  plan(car);
  if (out_ < 1e8 && std::fabs(lateral(s_) - was) > 0.4) out_ = s_ - PULL_OUT;   // (out in the other lane already: it stays there)
}

// how far right of the road's middle it drives at s
double TowTruck::lateral(double s) const {
  const double a = sCar_ - carHalf_ - HALF_L - 2.5, b = sCar_ + carHalf_ + HALF_L + 1;
  double l = lined_ ? endLat_ : s > b ? passLat_ + (endLat_ - passLat_) * ease((s - b) / BACK)
           : out_ < a - SHIFT ? LANE + (passLat_ - LANE) * ease((s - out_) / PULL_OUT) : LANE + (passLat_ - LANE) * ease((s - (a - SHIFT)) / SHIFT);
  if (phase == Phase::Leave) l += (LANE - l) * ease((s - stand_ - 1) / SHIFT);
  return l;
}

void TowTruck::along(double px, double pz, double& s, double& l) const {
  size_t k = 0; double bd = 1e18;
  for (size_t i = 0; i < way_.size(); i++) if (const double d = (way_[i].x - px) * (way_[i].x - px) + (way_[i].z - pz) * (way_[i].z - pz); d < bd) { bd = d; k = i; }
  dvec3 p; dvec2 d;
  at(way_[k].s, p, d);
  s = way_[k].s + (px - p.x) * d.x + (pz - p.z) * d.y;
  l = (px - p.x) * -d.y + (pz - p.z) * d.x;
}

double TowTruck::line() const { return sCar_ - carHalf_ - HALF_L - 2.5 - SHIFT - 1; }

bool TowTruck::closing() const {
  if (passLat_ > 0.3) return false;
  return phase == Phase::Clear || phase == Phase::Pass || (phase == Phase::Coming && (go_ || out_ < 1e8 || s_ > line() - 95 || (v < 0.4 && age_ > 3)));
}

void TowTruck::look(const std::vector<Obb>& others, bool& queue, bool& clear) const {
  queue = false; clear = true;
  for (const Obb& o : others) {
    double s, l;
    if (std::hypot(o.x - x, o.z - z) < 1 || std::hypot(o.x - x, o.z - z) > 130 || std::hypot(o.x - at0_.x, o.z - at0_.z) < 1) continue;
    along(o.x, o.z, s, l);
    if (std::fabs(l) > 4.5 || s < s_ + HALF_L || s > on_ + HALF_L + 10) continue;
    if (l <= 0.3) clear = false; else if (s < sCar_) queue = true;
  }
}

bool TowTruck::gate(Obb& o) const {
  if (!closing()) return false;
  const double g = on_ + HALF_L + 12;
  if (g > way_.back().s - 4) return false;
  dvec3 p; dvec2 d;
  at(g, p, d);
  o = {p.x + d.y * LANE, p.z - d.x * LANE, std::atan2(d.x, d.y), 1.2, 1.5};
  return true;
}

void TowTruck::place(double ds) {
  dvec3 p; dvec2 d;
  at(s_, p, d);
  const dvec2 R(-d.y, d.x);
  lat_ = lateral(s_);
  x = p.x + R.x * lat_; z = p.z + R.y * lat_;
  const double slope = (lateral(s_ + 0.5) - lateral(s_ - 0.5)) / 1.0, want = std::atan2(d.x + R.x * slope, d.y + R.y * slope);
  yaw = ds == 0 && age_ > 0 ? yaw : age_ > 0 ? yaw + wrapPi(want - yaw) * std::min(1.0, std::fabs(ds) / 1.2) : want;
  const double fx = std::sin(yaw), fz = std::cos(yaw), hint = p.y + 2;
  const double f = world->groundHeight(x + fx * 2.3, z + fz * 2.3, hint), b = world->groundHeight(x - fx * 2.3, z - fz * 2.3, hint);
  const double l = world->groundHeight(x + fz * 1.0, z - fx * 1.0, hint), r = world->groundHeight(x - fz * 1.0, z + fx * 1.0, hint);
  y = std::max((f + b) / 2, (l + r) / 2) + 0.01;
  pitch_ = std::atan2(b - f, 4.6); roll_ = std::atan2(l - r, 2.0);
}

glm::dmat4 TowTruck::truckM() const {
  return glm::translate(glm::dmat4(1), dvec3(x, y, z)) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), pitch_, dvec3(1, 0, 0)) * glm::rotate(glm::dmat4(1), roll_, dvec3(0, 0, 1));
}

glm::dmat4 TowTruck::standing(double px, double pz, double yw, double hint) const {
  const double fx = std::sin(yw), fz = std::cos(yw);
  const double f = world->groundHeight(px + fx * 1.4, pz + fz * 1.4, hint + 1.5), b = world->groundHeight(px - fx * 1.4, pz - fz * 1.4, hint + 1.5);
  const double l = world->groundHeight(px + fz * 0.8, pz - fx * 0.8, hint + 1.5), r = world->groundHeight(px - fz * 0.8, pz + fx * 0.8, hint + 1.5);
  return glm::translate(glm::dmat4(1), dvec3(px, std::max((f + b) / 2, (l + r) / 2) + 0.03, pz)) * glm::rotate(glm::dmat4(1), yw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), std::atan2(b - f, 2.8), dvec3(1, 0, 0)) * glm::rotate(glm::dmat4(1), std::atan2(l - r, 1.6), dvec3(0, 0, 1));
}

glm::dmat4 TowTruck::carAt(double zc) const {
  const double tail = -HALF_L, axle = carHalf_ * 0.6;
  auto h = [&](double q) { return q > tail ? DECK : q < tail - RAMP ? 0.0 : DECK * (q - tail + RAMP) / RAMP; };
  const double f = h(zc + axle), b = h(zc - axle);
  return truckM() * glm::translate(glm::dmat4(1), dvec3(0, (f + b) / 2, zc)) * glm::rotate(glm::dmat4(1), std::atan2(b - f, 2 * axle), dvec3(1, 0, 0)) * glm::rotate(glm::dmat4(1), flip_ ? PI : 0.0, dvec3(0, 1, 0));
}

// the car on its way from where it was (from_) to where it goes (to_): dragged, and set on its wheels if it lay over
void TowTruck::mix(double k) {
  const double e = ease(k);
  const glm::dquat q = glm::slerp(glm::normalize(glm::quat_cast(glm::dmat3(from_))), glm::normalize(glm::quat_cast(glm::dmat3(to_))), e);
  const double over = 1 - std::clamp(from_[1][1], -1.0, 1.0);   // (0: on its wheels, 1: on its side, 2: on its roof)
  dvec3 p = glm::mix(dvec3(from_[3]), dvec3(to_[3]), e);
  p.y += std::sin(PI * std::min(1.0, k)) * std::min(1.0, over) * 0.9;
  car_ = glm::translate(glm::dmat4(1), p) * glm::mat4_cast(q);
}

// the winch pulls it over behind the truck: a curve from where it lies (from_) to the ramps' foot (to_), its nose along it
void TowTruck::haul(double k) {
  k = std::clamp(k, 0.0, 1.0);
  const glm::dmat4 M = truckM();
  const dvec3 a(glm::inverse(M) * from_[3]);
  const double along = std::max(0.5, u_ - a.z), last = ease((k - 0.75) * 4), over = 1 - std::clamp(from_[1][1], -1.0, 1.0);
  const dvec3 q(M * glm::dvec4(a.x * (1 - ease(k)), 0, a.z + (u_ - a.z) * k, 1));
  const glm::dmat4 S = standing(q.x, q.z, yaw + std::atan2(-a.x * 6 * k * (1 - k), along) + (flip_ ? PI : 0), q.y);
  auto turn = [](const glm::dmat4& m) { return glm::normalize(glm::quat_cast(glm::dmat3(m))); };
  const glm::dquat r = glm::slerp(glm::slerp(turn(from_), turn(S), ease(k * 3)), turn(to_), last);
  dvec3 p = glm::mix(dvec3(S[3]), dvec3(to_[3]), last);
  p.y += (from_[3].y - S[3].y) * (1 - ease(k * 5)) + std::sin(PI * std::min(1.0, k * 3)) * std::min(1.0, over) * 0.9;
  car_ = glm::translate(glm::dmat4(1), p) * glm::mat4_cast(r);
}

void TowTruck::sendOff() {
  if (phase == Phase::Off) return;
  empty_ = true; phase = Phase::Leave; t_ = 0;
}

void TowTruck::step(double dt, const dvec3& eye, const std::vector<Obb>& others) {
  if (phase == Phase::Off || done_ || !(dt > 0)) return;
  dt = std::min(dt, 0.1);
  age_ += dt; t_ += dt;
  // drive to `goal` metres along the way, `top` the most it does
  auto drive = [&](double goal, double top) {
    const double left = goal - s_;
    double want = std::min(top, std::sqrt(2 * 2.6 * std::max(0.0, std::fabs(left) - 0.05)));
    dvec3 p; dvec2 a, b;   // (round the bends at 3.2 m/s2)
    at(s_ + 4, p, a); at(s_ + 16, p, b);
    if (const double w = std::acos(std::clamp(glm::dot(a, b), -1.0, 1.0)); w > 0.04) want = std::min(want, std::sqrt(3.2 * 12 / w) + 1);
    const double keep = phase == Phase::Coming && s_ < out_ && s_ < sCar_ - 20 ? 7 : 2;   // (room to pull out)
    if (left > 0) for (const Obb& o : others) {   // (behind whatever drives or stands in its lane)
      const double ox = o.x - x, oz = o.z - z, al = ox * std::sin(yaw) + oz * std::cos(yaw), ac = ox * -std::cos(yaw) + oz * std::sin(yaw);
      const double e = std::fabs(std::cos(o.yaw - yaw)), g = std::sqrt(std::max(0.0, 1 - e * e));
      if (al > 0 && al < 40 && std::fabs(ac) < HALF_W + o.hw * e + o.hd * g + 0.15) want = std::min(want, std::sqrt(2 * 3 * std::max(0.0, al - HALF_L - o.hd * e - o.hw * g - keep)));
    }
    v += std::clamp(want - v, -5 * dt, 2.0 * dt);
    const double ds = std::min(v * dt, std::fabs(left)) * (left < 0 ? -1 : 1);
    s_ += ds;
    place(ds);
    stuck_ = v < 0.2 && std::fabs(left) > 0.4 ? stuck_ + dt : 0;
    return std::fabs(goal - s_) < 0.08 && v < 0.5;
  };
  auto next = [&](Phase p, double T = 1) { phase = p; t_ = 0; T_ = T; v = std::min(v, V_ROAD); };
  // it pulls out once the other lane is empty as far as the others are held back, and those who could not stop any more are
  // through: round whoever waits behind the car as well, from where it stands
  gateT_ = closing() ? gateT_ + dt : 0;
  bool queue = false, clear = true;
  if ((phase == Phase::Coming && !go_ && out_ > 1e8) || phase == Phase::Clear) look(others, queue, clear);
  const bool free = passLat_ > 0.3 || (clear && gateT_ > 3);
  switch (phase) {
    case Phase::Coming: {
      const bool pull = to_[3][3] > 0;
      if (!pull && !go_ && out_ > 1e8 && free) {
        if (passLat_ > 0.3 || (!queue && s_ > line() - 45)) go_ = true;
        else if (queue && v < 0.4) out_ = s_;
      }
      const bool wait = !pull && !go_ && out_ > 1e8;
      held_ = wait && v < 0.2 ? held_ + dt : 0;
      if (drive(pull ? sCar_ - carHalf_ - HALF_L - 6 : wait ? std::max(line(), s_) : on_, out_ < 1e8 ? 7 : V_ROAD) && !wait) {
        if (pull) { from_ = car_; next(Phase::Clear, std::max(2.5, glm::length(dvec3(to_[3]) - dvec3(from_[3])) / 1.1)); }
        else { lined_ = true; next(Phase::Back); }
      }
      break;
    }
    case Phase::Clear:
      mix(t_ / T_);
      if (t_ >= T_) { held_ += dt; if (free) next(Phase::Pass); }
      break;
    case Phase::Pass: if (drive(on_, 6)) { lined_ = true; next(Phase::Back); } break;
    case Phase::Back: if (drive(stand_, 1.6)) { v = 0; next(Phase::Ramps, 1.8); } break;
    case Phase::Ramps:
      ramp_ = ease(t_ / T_);
      if (t_ >= T_) {
        u_ = -(HALF_L + GAP + carHalf_); from_ = car_; to_ = carAt(u_);
        next(Phase::Line, std::max({0.6, glm::length(dvec3(to_[3]) - dvec3(from_[3])) / 1.1, (1 - from_[1][1]) * 4.5}));
      }
      break;
    case Phase::Line: haul(t_ / T_); if (t_ >= T_) next(Phase::Winch); break;
    case Phase::Winch: {
      const double end = BED_Z, go = std::min({1.15, 0.25 + t_ * 0.9, 0.12 + (end - u_) * 1.2});
      u_ = std::min(end, u_ + go * dt);
      car_ = carAt(u_);
      if (end - u_ < 0.01) next(Phase::Fold, 1.6);
      break;
    }
    case Phase::Fold: ramp_ = 1 - ease(t_ / T_); car_ = carAt(u_); if (t_ >= T_) next(Phase::Leave); break;
    case Phase::Leave: {
      ramp_ = std::max(0.0, ramp_ - dt);
      const bool end = drive(way_.back().s - HALF_L, V_ROAD);
      if (!empty_) car_ = carAt(u_);
      const double far = std::hypot(x - eye.x, z - eye.z);
      if (end || far > 260 || (t_ > 14 && far > 190) || t_ > 75) done_ = true;
      break;
    }
    default: break;
  }
  if (std::max(stuck_, held_) > 70 && phase != Phase::Leave) { SL_INFO("[tow] held up for 70 s"); done_ = true; }   // (the road blocked: the job is done without being seen)
}

void TowTruck::fillColliders(std::vector<Collider>& out) const {
  if (!on()) return;
  Collider c;
  c.x = x; c.z = z; c.hw = HALF_W; c.hd = HALF_L; c.rot = -yaw; c.top = y + 2.8;
  out.push_back(c);
}

void TowTruck::draw(Renderer& r, const dvec3& cam, double time, double night) {
  if (!on() || !truck_ || glm::length(dvec3(x, y, z) - cam) > 900) return;
  const glm::dmat4 M = truckM();
  const dvec3 o(x, y, z);
  const mat4 R = mat4(glm::translate(glm::dmat4(1), -o) * M);
  r.submitModel(*truck_, o, R, nullptr, true);
  if (!shapes) return;
  // the two amber lamps on the cab's roof: two quick flashes each, by turns
  const double ph = std::fmod(time * 1.9, 1.0);
  for (int i = 0; i < 2; i++) {
    const double q = std::fmod(ph + i * 0.5, 1.0);
    const bool lit = q < 0.11 || (q > 0.19 && q < 0.30);
    const mat4 B = R * glm::translate(mat4(1), vec3(i ? 0.62f : -0.62f, ROOF_Y, ROOF_Z));
    shapes->oriented(r, Shapes::Kind::Cylinder, o, B * glm::scale(mat4(1), vec3(0.11f, 0.04f, 0.11f)), vec4(0.02f, 0.02f, 0.022f, 1), 0, false);
    shapes->oriented(r, Shapes::Kind::Cylinder, o, B * glm::translate(mat4(1), vec3(0, 0.04f, 0)) * glm::scale(mat4(1), vec3(0.088f, 0.15f, 0.088f)), vec4(1.0f, 0.34f, 0.02f, 1), lit ? float(6 + 5 * night) : 0.15f, false);
  }
  // its two ramps, slid out of the bed's tail
  if (ramp_ > 0.01) {
    const float len = float(std::hypot(RAMP, DECK)), a = float(std::atan2(DECK, RAMP));
    for (float sx : {-0.78f, 0.78f}) {
      const mat4 B = R * glm::translate(mat4(1), vec3(sx, float(DECK) - 0.05f, float(-HALF_L) + 0.02f)) * glm::rotate(mat4(1), -a * float(std::min(1.0, ramp_ * 1.4)), vec3(1, 0, 0));
      shapes->oriented(r, Shapes::Kind::Box, o, B * glm::translate(mat4(1), vec3(0, 0, -len * float(ramp_) / 2)) * glm::scale(mat4(1), vec3(0.42f, 0.055f, len * float(ramp_))), vec4(0.23f, 0.235f, 0.245f, 1), 0, true);
    }
  }
  // the winch's rope to the car
  if (phase == Phase::Line || phase == Phase::Winch || phase == Phase::Clear) {
    const dvec3 a = phase == Phase::Clear ? dvec3(M * glm::dvec4(0, 0.62, HALF_L, 1)) : dvec3(M * glm::dvec4(0, DECK + 0.28, 1.55, 1));
    dvec3 e(0), f(0);
    for (int k : {1, -1}) { const dvec3 q(car_ * glm::dvec4(0, 0.42, k * carHalf_ * 0.96, 1)); if (k == 1 || glm::length(q - a) < glm::length(e - a)) e = q; }
    const dvec3 d = e - a; const double L = glm::length(d);
    if (L > 0.1) {
      const vec3 w(d / L), s = glm::normalize(glm::cross(w, std::fabs(w.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), u = glm::cross(s, w);
      mat4 B(1); B[0] = vec4(s * 0.011f, 0); B[1] = vec4(w * float(L), 0); B[2] = vec4(u * 0.011f, 0); B[3] = vec4(vec3(a - o), 1);
      shapes->oriented(r, Shapes::Kind::Cylinder, o, B, vec4(0.10f, 0.10f, 0.11f, 1), 0, false);
    }
  }
}
}

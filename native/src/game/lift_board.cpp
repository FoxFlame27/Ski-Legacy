#include "game/lift_board.h"
#include "player/player.h"
#include "world/chair_station.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace { double pm(double a, double m) { return std::fmod(std::fmod(a, m) + m, m); } }

dvec3 LiftBoarding::local(double x, double z) const {
  const double c = std::cos(yaw_), s = std::sin(yaw_);
  const double X = ox_ + x * c + z * s, Z = oz_ - x * s + z * c;
  return dvec3(X, floor_ > -1e29 ? floor_ : world_.groundHeight(X, Z), Z);
}

void LiftBoarding::path(LiftLine& line, bool up) {
  line_ = &line; up_ = up;
  const dvec3 o = up ? line.bottom : line.top;
  ox_ = o.x; oy_ = o.y; oz_ = o.z; yaw_ = line.yaw + (up ? 0 : PI);
  way_.clear(); at_ = 0; t_ = 0; speed_ = std::min(4.0, player_.mode == PlayerMode::Sit ? 0.0 : player_.speed());
  using namespace liftgeo;
  // (where you sit: the seat's own place across the chair)
  const double lat = line.gondola ? 0 : (line.preferredSeat() - (line.seatCount() - 1) / 2.0) * 0.62;
  if (line.gondola) {
    floor_ = oy_ + 4.35;   // (the hall's deck: gondola_station.cpp)
    wait_ = local(-line.cfg.side - 2.25, 2.0); load_ = local(-line.cfg.side - 0.2, 2.0);
    player_.teleport(wait_.x, wait_.z, yaw_ + PI / 2);
    player_.scriptTo(wait_, yaw_ + PI / 2, 0, false); player_.scriptTo(wait_, yaw_ + PI / 2, 0, false);
    phase_ = Phase::Wait;
    return;
  }
  floor_ = -1e30;
  load_ = local(-line.cfg.side - lat, LOAD_Z + 0.32); wait_ = local(WAIT_X, WAIT_Z);
  const double dx = player_.pos.x - ox_, dz = player_.pos.z - oz_, c = std::cos(yaw_), s = std::sin(yaw_);
  const double lx = dx * c - dz * s, lz = dx * s + dz * c;
  auto add = [&](double x, double z, double v) { const dvec3 p = local(x, z); way_.push_back(dvec3(p.x, v, p.z)); };
  if (up && !(lx < -1.5 && lz < GATE_Z - 0.4)) {
    if (lx > -1 && lz < QUEUE_Z) { if (lz < 9) add(std::max(lx, 3.6), 10.5, 4.2); add(0.5, QUEUE_Z + 2.0, 4.2); }
    if (!(std::fabs(lx - WAIT_X) < 0.8 && lz < QUEUE_Z)) add(WAIT_X, QUEUE_Z + 0.8, 3.6);
    add(WAIT_X, GATE_Z + 0.6, 2.6);
  }
  way_.push_back(dvec3(wait_.x, 2.2, wait_.z));
  phase_ = Phase::Ski;
}

void LiftBoarding::start(LiftLine& line, bool up, std::function<void(int)> onSeat) {
  shared_ = false; car_ = -1; onSeat_ = std::move(onSeat);
  path(line, up);
}
void LiftBoarding::startShared(LiftLine& line, bool up, int car) { shared_ = true; car_ = car; onSeat_ = nullptr; path(line, up); }

void LiftBoarding::unload(const LiftExit& e, double lineYaw) {
  way_.clear(); at_ = 0; t_ = 0; floor_ = -1e30;
  const dvec3 f(std::sin(player_.heading), 0, std::cos(player_.heading));
  const dvec3 a = player_.pos + f * 5.0;
  speed_ = 1.8; offYaw_ = lineYaw;
  way_.push_back(dvec3(a.x, 3.6, a.z));
  way_.push_back(dvec3(e.x, 5.2, e.z));
  player_.standInPlace();
  phase_ = Phase::Off;
}

bool LiftBoarding::go(const dvec3& to, double speed, double dt) {
  const double dx = to.x - player_.pos.x, dz = to.z - player_.pos.z, d = std::hypot(dx, dz);
  speed_ += std::clamp(speed - speed_, -4.0 * dt, 2.6 * dt);
  if (d < std::max(0.06, speed_ * dt * 1.5)) return true;
  // (skis run where they point: the way bends in, slower while they are far off the line)
  const double want = std::atan2(dx, dz), off = wrapPi(want - player_.heading);
  const double turn = std::clamp(off, -2.6 * dt, 2.6 * dt), h = player_.heading + turn;
  const double k = std::max(0.12, std::cos(std::clamp(off, -1.5, 1.5)));
  const double move = std::min(d, speed_ * k * dt);
  const double mix = std::fabs(off) < 0.5 ? 1.0 : 0.35;   // (nearly on it: straight to the spot)
  const double mh = h + wrapPi(want - h) * mix;
  const double X = player_.pos.x + std::sin(mh) * move, Z = player_.pos.z + std::cos(mh) * move;
  player_.scriptTo(dvec3(X, floor_ > -1e29 ? floor_ : world_.groundHeight(X, Z), Z), h, speed_ * k, !line_ || !line_->gondola || phase_ == Phase::Off);
  return false;
}

void LiftBoarding::step(double dt) {
  t_ += dt;
  lastPos_ = player_.pos;
  auto stand = [&](double heading) {
    speed_ = 0;
    const double h = player_.heading + std::clamp(wrapPi(heading - player_.heading), -2.0 * dt, 2.0 * dt);
    player_.scriptTo(player_.pos, h, 0, !line_->gondola);
  };
  if (phase_ == Phase::Off) {
    const dvec3 w = way_[at_];
    if (go(dvec3(w.x, 0, w.z), w.y, dt) || t_ > 14) {
      if (++at_ >= way_.size() || t_ > 14) { phase_ = Phase::None; player_.release(speed_); }
    }
    return;
  }
  LiftLine& l = *line_;
  const double target = Lifts::boardTarget(l, up_, false), L2 = 2 * l.L;
  // how long the way onto the mat takes you, and the car that is at the line just after that
  const double walk = l.gondola ? 0 : std::hypot(load_.x - wait_.x, load_.z - wait_.z) / 1.7 + 0.9;
  if (phase_ == Phase::Ski) {
    const dvec3 w = way_[at_];
    if (go(dvec3(w.x, 0, w.z), w.y, dt) || t_ > 30) {
      if (t_ > 30) { player_.teleport(wait_.x, wait_.z, yaw_); at_ = way_.size(); } else at_++;
      if (at_ >= way_.size()) phase_ = Phase::Wait;
    }
    if (!shared_) eta_ = 0;
    return;
  }
  auto timeTo = [&](int i) { return l.travelTime(l.s[size_t(i)], pm(target - l.s[size_t(i)], L2)); };
  if (phase_ == Phase::Wait) {
    if (car_ < 0) {   // the next one there is time for
      double best = 1e18;
      for (size_t i = 0; i < l.s.size(); i++) { const double d = pm(target - l.s[i], L2); if (d > L2 * 0.5) continue; const double t = timeTo(int(i)); if (t > walk && t < best) { best = t; car_ = int(i); } }
    }
    stand(l.gondola ? yaw_ + PI / 2 : std::atan2(load_.x - wait_.x, load_.z - wait_.z));
    if (car_ < 0) return;
    eta_ = timeTo(car_);
    if (eta_ > L2 / 8) { car_ = -1; return; }   // (it went by)
    if (l.gondola ? eta_ < 0.8 : eta_ < walk) { phase_ = Phase::Load; t_ = 0; }
    return;
  }
  // onto the mat, facing up the line; the car comes from behind
  eta_ = timeTo(car_);
  if (std::hypot(load_.x - player_.pos.x, load_.z - player_.pos.z) > 0.12) { go(load_, l.gondola ? 1.3 : 1.8, dt); }
  else stand(l.gondola ? yaw_ + PI / 2 : yaw_);
  const double past = pm(l.s[size_t(car_)] - target, L2);
  const bool here = past < L2 * 0.5 && past < 6;
  if (here && (!l.gondola || t_ > 1.4)) {
    if (shared_) return;   // (the game seats you on the shared car)
    auto f = std::move(onSeat_);
    const int c = car_;
    seated();
    if (f) f(c);
  } else if (past < L2 * 0.5 && past >= 6 && !shared_) { car_ = -1; phase_ = l.gondola ? Phase::Wait : Phase::Ski; way_.assign(1, dvec3(wait_.x, 2.0, wait_.z)); at_ = 0; t_ = 0; }
}

dvec3 LiftBoarding::seat(const dvec3& s, double dt) {
  if (!blendSeat_) return s;
  sitT_ += dt / 0.55;
  if (sitT_ >= 1 || glm::length(from_ - s) > 4) { blendSeat_ = false; return s; }
  const double k = sitT_ * sitT_ * (3 - 2 * sitT_);
  return glm::mix(from_, s, k);
}

// the ride's cameras: each holds a while beside, behind or in front of you; looking round yourself takes over at once
bool LiftBoarding::camera(Camera& cam, double dt, bool looking) {
  LiftLine* l = lifts_.rideLine();
  if (!l) return false;
  rideT_ += dt;
  lookT_ = looking ? 0 : lookT_ + dt;
  if (lookT_ < 5) { camOn_ = false; return false; }
  const dvec3 S = player_.renderPos, f(std::sin(player_.heading), 0, std::cos(player_.heading));
  // (away from the line: the side the hanger is on)
  const dvec3 c = l->B + dvec3(l->dir.x, 0, l->dir.y) * glm::dot(dvec2(S.x - l->B.x, S.z - l->B.z), l->dir);
  dvec3 out(S.x - c.x, 0, S.z - c.z);
  out = glm::length(out) > 0.5 ? glm::normalize(out) : dvec3(f.z, 0, -f.x);
  const double g = l->gondola ? 1.55 : 1;
  int k;
  double u;
  if (rideT_ < 6.5) { k = 0; u = rideT_ / 6.5; }
  else { const double t = (rideT_ - 6.5) / 8.0; k = 1 + int(t) % 5; u = t - std::floor(t); }
  dvec3 p, q;
  const dvec3 up(0, 1, 0);
  switch (k) {
    case 0: p = S + out * (5.6 * g) + f * (3.4 * g - 2.0 * u) + up * (0.5 + 0.8 * u); q = S + up * 0.5; break;
    case 1: p = S - f * (6.2 * g) + out * (1.9 * g) + up * (1.9 + 0.7 * u); q = S + f * 8.0 + up * 0.2; break;
    case 2: p = S + f * (4.6 * g) - out * (1.2 * g - 1.6 * u) + up * 0.35; q = S + up * 0.35; break;
    case 3: p = S + out * (17 * g) - f * (5 - 10 * u) + up * 4.0; q = S + f * 2.0; break;
    case 4: p = S + out * (4.2 * g) - f * (3.0 * g) + up * 0.9; q = S + f * (3.0 + 2 * u) + up * 0.2 - out * 0.5; break;
    default: p = S + f * (9 * g) + out * (5.0 * g) + up * (4.6 - 1.2 * u); q = S + up * 0.1; break;
  }
  p.y = std::max(p.y, world_.groundHeight(p.x, p.z, p.y + 2) + 1.0);
  shot_ = k; camOn_ = true;
  cam.lookAt(p, q);
  cam.fovY = k == 3 ? 46 : 58;
  cam.nearZ = 0.1f;
  return true;
}

} // namespace sl

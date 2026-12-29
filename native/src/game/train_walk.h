// Getting on and off a train with your own eyes: from the platform up the steps, through the open door, along the aisle
// and down onto your seat (and the same way out). The way lies in the carriage's own frame, so it stays right however the
// train stands or moves.
#pragma once
#include "core/math.h"
#include "game/trains.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace sl {

struct TrainWalk {
  bool on = false, out = false;
  double t = 0;

  /// wait: seconds you stand and let the others in first (several get on at the same door)
  void in(const TrainRide& tr, const dvec3& eye, const dvec3& dir, double eyeUp, double wait = 0) {
    const glm::dmat4 I = glm::inverse(tr.car);
    const dvec3 a = dvec3(I * glm::dvec4(eye, 1));
    dir0_ = glm::normalize(dvec3(I * glm::dvec4(dir, 0)));
    const double s = a.x < 0 ? -1 : 1, dz = door(tr.seatLocal.z);
    dvec3 from(s * 4.4, 1.78, dz + std::clamp(a.z - dz, -2.6, 2.6));   // (from wherever you stood: at most a few steps along the platform)
    if (glm::length(a - from) < 3.5) from = a;
    from_ = from; s_ = s; dz_ = dz; quick_ = 1;
    plan(tr, eyeUp);
    // about to leave: at a jog, and closer behind the others, so that everybody is through the door before it shuts
    double thru = 0;
    for (size_t i = 0; i < P_.size(); i++) if (std::fabs(P_[i].x) < 1.1) { thru = T_[i]; break; }
    if (tr.left > 0 && wait + thru > tr.left - 1) { quick_ = std::clamp((tr.left - 1) / (wait + thru), 0.5, 1.0); wait *= quick_; plan(tr, eyeUp); }
    begin(false);
    t = -wait;
  }
  /// another seat than you set out for (online: the server gave it to a friend): the same way in, on to the new one
  void again(const TrainRide& tr, double eyeUp) { if (on && !out && glm::length(tr.seatLocal - for_) > 0.05) plan(tr, eyeUp); }
  /// the train rolls off: whoever still stands on the platform or the step is inside at once
  void rolling() { if (on && !out && outside()) for (size_t i = 0; i < P_.size(); i++) if (std::fabs(P_[i].x) < 1.1) { t = std::max(t, T_[i]); break; } }
  /// which of a car's two doors is yours from a seat at z
  static double door(double z) { return std::fabs(z - 4.10) < std::fabs(z + 7.05) ? 4.10 : -7.05; }
  /// wait: seconds you stay seated and let the one on the aisle beside you out first
  void leave(const TrainRide& tr, double side, double eyeUp, double wait = 0) {
    const double s = side < 0 ? -1 : 1, dz = door(tr.seatLocal.z);
    P_.clear(); T_.clear();
    add(dvec3(s * 1.05, 2.63, dz), 0);
    inside(tr, dz, eyeUp);
    std::reverse(P_.begin(), P_.end());
    std::vector<double> d;
    for (size_t i = 1; i < T_.size(); i++) d.push_back(T_[i] - T_[i - 1]);
    std::reverse(d.begin(), d.end());
    T_.assign(1, 0);
    for (double q : d) T_.push_back(T_.back() + q);
    add(dvec3(s * 1.72, 2.10, dz), WALK * 0.62);
    add(dvec3(s * 2.25, 1.76, dz), WALK * 0.62);
    add(dvec3(s * 3.6, 1.78, dz), WALK);
    dir0_ = seat_;
    begin(true);
    t = -wait;
  }
  /// one frame on; false: there
  bool step(double dt) { if (!on) return false; t += dt; if (t >= T_.back()) on = false; return on; }
  /// 0 while you walk, to 1 as you sit down (out: 1 to 0 as you stand up): how much of the view is the seat's own
  double settled() const { return out ? 1 - smooth(t / 0.5) : smooth((t - (T_.back() - 0.6)) / 0.55); }
  /// where you stand on your feet in it all, the way you face and go (for the others, online); false: you sit
  bool body(const TrainRide& tr, dvec3& foot, double& yaw, dvec3& vel) const {
    if (!on || settled() > 0.35) return false;
    const double e = T_.back(), k = std::clamp(t, 0.0, e);
    dvec3 p = at(k);
    const dvec3 v = t < 0 ? dvec3(0) : (at(std::min(e, k + 0.1)) - p) / 0.1;
    p.y = std::fabs(p.x) < 1.2 ? tr.seatLocal.y - TRAIN_SEAT : p.y - 1.66;
    foot = dvec3(tr.car * glm::dvec4(p, 1));
    const dvec3 d = dvec3(tr.car * glm::dvec4(last_, 0));
    yaw = std::atan2(d.x, d.z);
    vel = dvec3(tr.car * glm::dvec4(v.x, 0, v.z, 0));
    return true;
  }
  /// still (or again) outside the carriage
  bool outside() const { return on && std::fabs(at(std::clamp(t, 0.0, T_.back())).x) > 1.28; }
  void view(const TrainRide& tr, dvec3& eye, dvec3& dir) const {
    const double e = T_.back(), k = std::clamp(t, 0.0, e);
    dvec3 p = at(k), q = at(std::min(e, k + 0.5)) - at(std::max(0.0, k - 0.05));
    q.y = 0;
    dvec3 d = glm::length(q) > 0.08 ? glm::normalize(glm::normalize(q) + dvec3(0, -0.10, 0)) : out ? last_ : seat_;
    d = turn(dir0_, d, smooth(k / 0.7));
    if (!out) d = turn(d, seat_, smooth((k - (e - 2.2)) / 1.3));
    p.y -= 0.022 * std::fabs(std::sin(k * 1.9 * PI)) * smooth(k / 0.4) * smooth((e - k) / 1.0);   // (your steps)
    last_ = d;
    eye = dvec3(tr.car * glm::dvec4(p, 1));
    dir = glm::normalize(dvec3(tr.car * glm::dvec4(d, 0)));
  }

private:
  static constexpr double WALK = 1.65;   // m/s
  static double smooth(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }
  static dvec3 turn(const dvec3& a, const dvec3& b, double k) {   // (round, not through each other)
    const double ya = std::atan2(a.x, a.z), yb = std::atan2(b.x, b.z), pa = std::asin(std::clamp(a.y, -1.0, 1.0)), pb = std::asin(std::clamp(b.y, -1.0, 1.0));
    const double y = ya + std::remainder(yb - ya, 2 * PI) * k, p = pa + (pb - pa) * k;
    return dvec3(std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p));
  }
  void add(const dvec3& p, double speed) {
    if (P_.empty()) { P_.push_back(p); T_.push_back(0); return; }
    const double l = glm::length(p - P_.back());
    if (l < 0.02) return;
    P_.push_back(p); T_.push_back(T_.back() + l / speed);
  }
  void plan(const TrainRide& tr, double eyeUp) {
    P_.clear(); T_.clear();
    for_ = tr.seatLocal;
    add(from_, 0);
    add(dvec3(s_ * 2.25, 1.76, dz_), WALK);
    add(dvec3(s_ * 1.72, 2.10, dz_), WALK * 0.62);
    add(dvec3(s_ * 1.05, 2.63, dz_), WALK * 0.62);
    for (double& q : T_) q *= quick_;
    inside(tr, dz_, eyeUp);
  }
  void inside(const TrainRide& tr, double dz, double eyeUp) {
    const double sx = tr.seatLocal.x, sz = tr.seatLocal.z, f = std::cos(tr.seatYaw);
    seat_ = dvec3(std::sin(tr.seatYaw), -0.04, std::cos(tr.seatYaw));
    add(dvec3(0.12 * (sx < 0 ? -1 : 1), 2.64, dz), WALK * 0.8);
    const double row = sz + f * 0.42;   // (in front of the seat, where its legroom is)
    add(dvec3(0, 2.64, dz + (row - dz) * 0.9), WALK);
    add(dvec3(sx * 0.62, 2.58, row), WALK * 0.7);
    add(dvec3(sx, tr.seatLocal.y + eyeUp, sz + f * 0.19), 1.0);
  }
  void begin(bool o) { on = true; out = o; t = 0; last_ = dir0_; }
  dvec3 at(double k) const {   // (through the points at their times, without a corner)
    size_t i = 0;
    while (i + 2 < T_.size() && T_[i + 1] < k) i++;
    auto tan = [&](size_t j) { return j == 0 || j + 1 == P_.size() ? dvec3(0) : (P_[j + 1] - P_[j - 1]) / (T_[j + 1] - T_[j - 1]); };
    const double h = T_[i + 1] - T_[i], u = std::clamp((k - T_[i]) / h, 0.0, 1.0), u2 = u * u, u3 = u2 * u;
    return P_[i] * (2 * u3 - 3 * u2 + 1) + tan(i) * h * (u3 - 2 * u2 + u) + P_[i + 1] * (-2 * u3 + 3 * u2) + tan(i + 1) * h * (u3 - u2);
  }
  std::vector<dvec3> P_;
  std::vector<double> T_;
  dvec3 dir0_{0, 0, 1}, seat_{0, 0, 1}, from_{0}, for_{0};
  double s_ = 1, dz_ = 0, quick_ = 1;
  mutable dvec3 last_{0, 0, 1};
};

} // namespace sl

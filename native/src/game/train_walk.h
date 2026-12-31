// Getting on and off a train (and the ski bus) with your own eyes: from the platform up the steps, through the open door, along the aisle
// and down onto your seat (and the same way out). The way lies in the carriage's own frame, so it stays right however the
// train stands or moves.
#pragma once
#include "core/math.h"
#include "game/trains.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace sl {

struct TrainWalk {
  /// the way in of a kind of vehicle, in its own frame, measured from its centre line out: where you stand before the
  /// door and your eyes' height there, the steps (across, eyes' height), the heights in the aisle and beside the seat,
  /// how high your eyes are over your feet, how far in you are through the door, how far out you may stand on your way there
  struct Way {
    double stand, eyes; std::vector<dvec2> steps; double aisle, row, up, thru, edge, deck, far; bool train;
  };
  static const Way& trainWay() { static const Way w{2.25, 1.76, {{1.72, 2.10}, {1.05, 2.63}}, 2.64, 2.58, 1.66, 1.1, 2.6, 0.15, 4.4, true}; return w; }
  // (the ski bus: three steps up behind its front door, public/models/bus/front.glb; its floor is 1.01 m over the road)
  static const Way& busWay() { static const Way w{1.72, 1.64, {{0.95, 2.03}, {0.61, 2.23}, {0.27, 2.43}, {0.03, 2.62}}, 2.62, 2.34, 1.61, 0.95, 1.95, 0.0, 3.2, false}; return w; }
  Way way = trainWay();
  bool on = false, out = false;
  double t = 0;

  /// feet: where you stand; eye, dir: the camera as it is (it comes to your own eyes in the first steps); wait: seconds you
  /// stand and let the others in first (several get on at the same door); free: may you walk straight from a to b (world).
  /// false: you set out from right before the train's open door, not from where you stand: that is too far off, or on the
  /// side of the train where its doors are shut (the Express's other platform): not to be seen, a dip to dark goes over it
  bool in(const TrainRide& tr, const dvec3& feet, const dvec3& eye, const dvec3& dir, double eyeUp, double wait = 0,
          const std::function<bool(const dvec3&, const dvec3&)>& free = nullptr) {
    if (way.train) { way.eyes = way.up + tr.deck; way.deck = tr.deck; }
    const glm::dmat4 I = glm::inverse(tr.car);
    const dvec3 a = dvec3(I * glm::dvec4(feet + dvec3(0, 1.66, 0), 1));
    dir0_ = glm::normalize(dvec3(I * glm::dvec4(dir, 0)));
    const double s = tr.doorSide < 0 ? -1 : 1, dz = tr.doorZ < 1e8 ? tr.doorZ : door(tr.seatLocal.z);   // (Dec 31 2026: a train's too: it was the side you stood on, and through its shut doors)
    dvec3 from(s * way.far, way.eyes + 0.02, dz + std::clamp(a.z - dz, -2.6, 2.6));   // (the top station: its terrace lies far over the train)
    by_.clear();
    const bool here = std::hypot(a.x - s * 1.7, a.z - dz) < 16 && std::fabs(a.y - way.eyes) < 1.2 && (!way.train || a.x * s > 1.2);
    if (here) {
      from = a;
      // round whatever stands on the platform (posts, benches, people's bags): out to its edge first, then along it
      auto W = [&](const dvec3& p) { return dvec3(tr.car * glm::dvec4(p.x, way.deck, p.z, 1)); };
      const dvec3 front(s * way.edge, way.eyes + 0.02, dz);
      if (!way.train && a.x * s < 1.5) {   // (the bus stands between you and its door: round its nose, or its tail if that is nearer)
        const double nose = 5.5, tail = -5.5, side = a.x * s < -1.5 ? -1 : 0;
        const bool byNose = std::fabs(nose - a.z) + std::fabs(nose - dz) <= std::fabs(a.z - tail) + std::fabs(dz - tail);
        const double z = byNose ? nose : tail;
        if (side < 0 && std::fabs(a.z) < 5.2) by_.push_back(dvec3(-s * std::max(1.95, std::fabs(a.x) * 0.8), way.eyes, byNose ? 4.9 : -4.9));
        if (side < 0) by_.push_back(dvec3(-s * 0.9, way.eyes, z));
        by_.push_back(dvec3(s * 1.5, way.eyes, z));
        by_.push_back(dvec3(s * (way.edge + 0.15), way.eyes, byNose ? 4.3 : -4.3));
      } else if (free && !free(W(a), W(front))) {
        double best = 1e18;
        dvec3 b(0), c(0);
        for (double x : {way.edge + 0.1, way.edge + 0.7, way.edge + 1.3}) for (double o = -7; o <= 7.01; o += 0.5) {
          const dvec3 q(s * x, way.eyes + 0.02, a.z + o);
          const double l = glm::length(q - a) + glm::length(front - q);
          if (l < best && free(W(a), W(q)) && free(W(q), W(front))) { best = l; b = q; }
        }
        if (best < 1e17) by_.push_back(b);
      }
      if (std::fabs(a.z - dz) > 1.2 && std::fabs(a.x) < way.edge - 0.1 && by_.empty()) by_.push_back(dvec3(s * way.edge, way.eyes + 0.02, dz + (a.z < dz ? -0.9 : 0.9)));   // (right beside the train: not along its skin into the door)
    }
    from_ = from; s_ = s; dz_ = dz; quick_ = 1;
    look_ = dvec3(I * glm::dvec4(eye, 1)) - from;
    if (glm::length(look_) > 9 || (way.train && !here)) look_ = dvec3(0);
    if (way.train && !here) { dir0_ = dvec3(-s, 0, 0); wait = std::max(wait, 0.5); }   // (while it is dark)
    plan(tr, eyeUp);
    // about to leave: at a jog, and closer behind the others, so that everybody is through the door before it shuts
    const double thru = through(), room = way.train ? tr.stays : tr.left > 0 ? tr.left - 1 : 1e9;
    if (way.train) wait = std::max(wait, opening(tr) - thru);
    if (wait + thru > room) { quick_ = std::clamp(room / (wait + thru), 0.5, 1.0); wait *= quick_; plan(tr, eyeUp); }
    begin(false);
    t = -wait;
    again(tr, eyeUp);
    return here || !way.train;
  }
  /// (every frame on your way in) another seat than you set out for (online: the server gave it to a friend): the same way in,
  /// on to the new one; and through the door before it shuts, whatever holds you up: farther along the way at once if need be
  void again(const TrainRide& tr, double eyeUp) {
    if (!on || out) return;
    const bool round = way.train && s_ * tr.doorSide < 0;   // (that seat is in the next carriage, coupled the other way round: the platform is on its other side)
    if (round) { s_ = -s_; for (dvec3* p : {&from_, &look_, &dir0_, &last_}) *p = dvec3(-p->x, p->y, p == &from_ ? 2 * dz_ - p->z : -p->z); for (dvec3& p : by_) p = dvec3(-p.x, p.y, 2 * dz_ - p.z); }
    if (round || glm::length(tr.seatLocal - for_) > 0.05) plan(tr, eyeUp);
    if (way.train && t < through()) t = std::max(t, through() - tr.stays - 0.3);
  }
  /// the train rolls off: whoever still stands on the platform or the step is inside at once
  void rolling() { if (on && !out && outside()) t = std::max(t, through()); }
  /// which of a car's two doors is yours from a seat at z
  static double door(double z) { return std::fabs(z - 4.10) < std::fabs(z + 7.05) ? 4.10 : -7.05; }
  /// wait: seconds you stay seated and let the one on the aisle beside you out first
  void leave(const TrainRide& tr, double side, double eyeUp, double wait = 0) {
    if (way.train) way.eyes = way.up + tr.deck;
    const double s = side < 0 ? -1 : 1, dz = way.train || tr.doorZ > 1e8 ? door(tr.seatLocal.z) : tr.doorZ;
    P_.clear(); T_.clear(); look_ = dvec3(0); by_.clear();
    add(dvec3(s * way.steps.back().x, way.steps.back().y, dz), 0);
    inside(tr, dz, eyeUp);
    std::reverse(P_.begin(), P_.end());
    std::vector<double> d;
    for (size_t i = 1; i < T_.size(); i++) d.push_back(T_[i] - T_[i - 1]);
    std::reverse(d.begin(), d.end());
    T_.assign(1, 0);
    for (double q : d) T_.push_back(T_.back() + q);
    door_ = T_.back() + 0.4;   // (the leaves are a third of a metre farther out)
    for (size_t i = way.steps.size() - 1; i-- > 0;) add(dvec3(s * way.steps[i].x, way.steps[i].y, dz), WALK * 0.62);
    add(dvec3(s * way.stand, way.eyes, dz), WALK * 0.62);
    add(dvec3(s * (way.stand + 1.35), way.eyes + 0.02, dz), WALK);
    dir0_ = seat_;
    begin(true);
    if (way.train && door_ + wait > tr.stays) {   // (at a jog here too)
      const double q = std::clamp(tr.stays / (door_ + wait), 0.5, 1.0);
      for (double& u : T_) u *= q;
      door_ *= q; wait *= q;
    }
    t = -wait;
    if (way.train) hold_ = std::max(0.0, opening(tr) - (door_ - t));
  }
  /// (after leave) you are up and about in the carriage already: out from where you stand, eye and dir as the camera is now
  void from(const TrainRide& tr, const dvec3& eye, const dvec3& dir) {
    const glm::dmat4 I = glm::inverse(tr.car);
    const dvec3 p = dvec3(I * glm::dvec4(eye, 1));
    double best = 1e18;
    for (double k = 0.5; k < T_.back(); k += 0.05) { const dvec3 q = at(k); const double d = std::hypot(q.x - p.x, q.z - p.z); if (std::fabs(q.x) < 0.7 && d < best) { best = d; t0_ = k; } }
    t = t0_; dir0_ = last_ = glm::normalize(dvec3(I * glm::dvec4(dir, 0)));
    look_ = p - at(t0_);
    if (glm::length(look_) > 4) look_ = dvec3(0);
    hold_ = std::max(0.0, opening(tr) - (door_ - t));   // (you stand at the door already: until it has opened)
  }
  /// (on your way out) you do not get through the door before it shuts: not out that way then
  bool shut(const TrainRide& tr) const {
    return on && out && way.train && t < door_ && (hold_ + door_ - t > tr.stays + 0.4 || (tr.stays <= 0 && tr.doors < DOORS_WIDE));
  }
  /// one frame on; false: there
  bool step(double dt) { if (!on) return false; if (hold_ > 0) { hold_ -= dt; return true; } t += dt; if (t >= T_.back()) on = false; return on; }
  /// 0 while you walk, to 1 as you sit down (out: 1 to 0 as you stand up): how much of the view is the seat's own
  double settled() const { return out ? 1 - smooth(t / 0.5) : smooth((t - (T_.back() - 0.6)) / 0.55); }
  /// where you stand on your feet in it all, the way you face and go (for the others, online); false: you sit
  bool body(const TrainRide& tr, dvec3& foot, double& yaw, dvec3& vel) const {
    if (!on || settled() > 0.35) return false;
    const double e = T_.back(), k = std::clamp(t, 0.0, e);
    dvec3 p = at(k);
    const dvec3 v = t < 0 ? dvec3(0) : (at(std::min(e, k + 0.1)) - p) / 0.1;
    p.y = way.train && std::fabs(p.x) < 1.2 ? tr.seatLocal.y - TRAIN_SEAT : p.y - way.up;
    foot = dvec3(tr.car * glm::dvec4(p, 1));
    const dvec3 d = dvec3(tr.car * glm::dvec4(last_, 0));
    yaw = std::atan2(d.x, d.z);
    vel = dvec3(tr.car * glm::dvec4(v.x, 0, v.z, 0));
    return true;
  }
  /// (your own hands) how much of a walk it is right now, and how far through your stride you are: in time with the steps
  /// in view()
  double stepping() const {
    if (!on || t <= 0) return 0;
    const double k = std::clamp(t, 0.0, T_.back());
    const dvec3 v = (at(std::min(T_.back(), k + 0.06)) - at(std::max(0.0, k - 0.06))) / 0.12;
    return smooth(std::hypot(v.x, v.z) / 0.7) * (1 - settled());
  }
  double stride() const { return std::fmod(std::max(0.0, t) * 0.95 + 0.25, 1.0); }
  /// still (or again) outside the carriage
  bool outside() const { return on && std::fabs(at(std::clamp(t, 0.0, T_.back())).x) > 1.28; }
  void view(const TrainRide& tr, dvec3& eye, dvec3& dir) const {
    const double e = T_.back(), k = std::clamp(t, 0.0, e);
    dvec3 p = at(k), q = at(std::min(e, k + 0.5)) - at(std::max(0.0, k - 0.05));
    q.y = 0;
    dvec3 d = glm::length(q) > 0.08 ? glm::normalize(glm::normalize(q) + dvec3(0, -0.10, 0)) : out ? last_ : seat_;
    d = turn(dir0_, d, smooth((k - t0_) / 0.7));
    if (!out) d = turn(d, seat_, smooth((k - (e - 2.2)) / 1.3));
    if (!out && look_ != dvec3(0)) p += look_ * (1 - smooth((t + 0.05) / 0.75));   // (from the camera behind you into your own eyes)
    if (out && look_ != dvec3(0)) p += look_ * (1 - smooth((k - t0_) / 1.2));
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
    double l = 0;
    { dvec3 q = from_; for (const dvec3& b : by_) { l += glm::length(b - q); q = b; } l += glm::length(dvec3(s_ * way.stand, way.eyes, dz_) - q); }
    const double go = std::clamp(l / 2.6, WALK, 3.0);   // (from farther along the platform at a brisk pace)
    for (const dvec3& b : by_) add(b, go);
    add(dvec3(s_ * way.stand, way.eyes, dz_), go);
    for (const dvec2& q : way.steps) add(dvec3(s_ * q.x, q.y, dz_), WALK * 0.62);
    for (double& q : T_) q *= quick_;
    inside(tr, dz_, eyeUp);
  }
  void inside(const TrainRide& tr, double dz, double eyeUp) {
    const double sx = tr.seatLocal.x, sz = tr.seatLocal.z, f = std::cos(tr.seatYaw);
    seat_ = dvec3(std::sin(tr.seatYaw), -0.04, std::cos(tr.seatYaw));
    if (way.train) add(dvec3(0.12 * (sx < 0 ? -1 : 1), way.aisle, dz), WALK * 0.8);
    else add(dvec3(0.02, way.aisle, dz - 0.25), WALK * 0.8);
    const double row = sz + f * 0.42;   // (in front of the seat, where its legroom is)
    if (way.train) add(dvec3(0, way.aisle, dz + (row - dz) * 0.9), WALK);
    else {   // (the bus: you duck under the luggage rack over the seats)
      const double z1 = row + (dz > row ? 0.55 : -0.55);
      if ((dz - z1) * (dz > row ? 1 : -1) > 0.3) add(dvec3(0, way.aisle, z1), WALK);
      add(dvec3(0.04 * (sx < 0 ? -1 : 1), way.aisle - 0.20, row + (dz > row ? 0.08 : -0.08)), WALK * 0.7);
    }
    add(dvec3(sx * 0.62, way.row, row), WALK * 0.7);
    add(dvec3(sx, tr.seatLocal.y + eyeUp, sz + f * 0.19), 1.0);
  }
  void begin(bool o) { on = true; out = o; t = t0_ = hold_ = 0; last_ = dir0_; }
  /// when on your way in you are through the door
  double through() const { for (size_t i = 0; i < P_.size(); i++) if (std::fabs(P_[i].x) < way.thru) return T_[i]; return 0; }
  /// how long until the doors stand open wide (they begin a second after the train has stopped, and take 1.5 s)
  static double opening(const TrainRide& tr) { return tr.stays <= 0 || tr.doors > DOORS_WIDE ? 0 : (tr.doors > 0 ? 0 : 1) + (DOORS_WIDE + 0.05 - tr.doors) * 1.5; }
  dvec3 at(double k) const {   // (through the points at their times, without a corner)
    size_t i = 0;
    while (i + 2 < T_.size() && T_[i + 1] < k) i++;
    auto tan = [&](size_t j) { return j == 0 || j + 1 == P_.size() ? dvec3(0) : (P_[j + 1] - P_[j - 1]) / (T_[j + 1] - T_[j - 1]); };
    const double h = T_[i + 1] - T_[i], u = std::clamp((k - T_[i]) / h, 0.0, 1.0), u2 = u * u, u3 = u2 * u;
    return P_[i] * (2 * u3 - 3 * u2 + 1) + tan(i) * h * (u3 - 2 * u2 + u) + P_[i + 1] * (-2 * u3 + 3 * u2) + tan(i + 1) * h * (u3 - u2);
  }
  std::vector<dvec3> P_;
  std::vector<double> T_;
  std::vector<dvec3> by_;
  dvec3 dir0_{0, 0, 1}, seat_{0, 0, 1}, from_{0}, for_{0}, look_{0};
  double s_ = 1, dz_ = 0, quick_ = 1, t0_ = 0, door_ = 0, hold_ = 0;   // (door_: when on your way out you are in the doorway; hold_: s you still stand there)
  mutable dvec3 last_{0, 0, 1};
};

} // namespace sl

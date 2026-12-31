// You bump into people instead of walking through them (Dec 31 2026, the user: "make it so you can collide when walking
// with other people"): everybody standing or walking beside you, the game's people and other players. You slide round them;
// they lean out of your way (People::add); and nobody can shut you in: push on for a second and they let you squeeze past.
#pragma once
#include "core/math.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace sl {

class PeopleBump {
public:
  static constexpr double R = 0.46;   // (between the two of you, middle to middle)
  struct Out { bool on = false, fresh = false; dvec2 away{0}; double depth = 0; };
  void begin(const dvec3& me) { me_ = me; push_ = dvec2(0); touch_ = near_ = false; r_ = R * (1 - 0.8 * ease(held_, 0.7, 1.6)); }
  void add(const dvec3& p) {
    const double dx = me_.x - p.x, dz = me_.z - p.z;
    if (std::fabs(dx) > R || std::fabs(dz) > R || std::fabs(me_.y - p.y) > 1.5) return;
    const double l = std::hypot(dx, dz);
    if (l < R) near_ = true;
    if (l >= r_ || l < 1e-4) return;
    touch_ = true;
    push_ += dvec2(dx, dz) / l * (r_ - l);
  }
  Out step(double speed, bool wants, double dt) {
    if (near_ && wants && speed < 1.2) held_ = std::min(2.0, held_ + dt);
    else if (!near_) held_ = std::max(0.0, held_ - dt * 2);
    Out o;
    const double l = glm::length(push_);
    o.on = touch_ && l > 1e-5;
    if (o.on) { o.away = push_ / l; o.depth = std::min(l, 0.15); }
    o.fresh = o.on && since_ > 0.6;
    since_ = touch_ ? 0 : since_ + dt;
    return o;
  }

private:
  static double ease(double x, double a, double b) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
  dvec3 me_{0};
  dvec2 push_{0};
  double r_ = R, held_ = 0, since_ = 1;
  bool touch_ = false, near_ = false;
};

} // namespace sl

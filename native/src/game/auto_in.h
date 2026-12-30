// (Dec 30 2026, the user: "if you come close you don't automatically enter the lift or whatever the transport is")
// Right at the way in you get on by yourself, no key needed: the end of a lift's queue, an open train door, the bus stop.
// You have to be heading in (not passing by at speed, not standing with your back to it), and it does not take you again
// where you just got off, left the queue or closed the map: first go a few steps away.
#pragma once
#include "core/math.h"
#include <cmath>
#include <string>

namespace sl {

class AutoIn {
public:
  bool enabled = true;
  /// you stand at the way in `key` this frame. dir: the way in from here (level, any length), heading: the way you face,
  /// v: your speed, still: how long you stand facing it before it counts. True once: get on now
  bool here(const std::string& key, const dvec3& p, const dvec2& dir, double heading, double v, double dt, double still = 0.8) {
    if (!enabled) return false;
    if (key != key_) { key_ = key; t_ = 0; }
    seen_ = true;
    if (!off_.empty() && (off_ == key || off_ == "*")) return false;
    const double l = std::hypot(dir.x, dir.y), face = l < 0.6 ? 1.0 : (dir.x * std::sin(heading) + dir.y * std::cos(heading)) / l;
    if (v > 9.0 || face < 0.25) { t_ = 0; return false; }
    t_ += v > 0.35 ? dt / 0.14 : dt / still;
    if (t_ < 1) return false;
    done(key, p);
    return true;
  }
  /// not here again until you have gone away ("*": nowhere: you have just got off something)
  void done(const std::string& key, const dvec3& p) { off_ = key; offAt_ = p; t_ = 0; }
  void fresh() { off_.clear(); key_.clear(); t_ = 0; }
  /// once a frame, after the ways in were asked
  void frame(const dvec3& p) {
    if (!seen_) { key_.clear(); t_ = 0; }
    seen_ = false;
    if (!off_.empty() && std::hypot(p.x - offAt_.x, p.z - offAt_.z) > (off_ == "*" ? 9.0 : 5.5)) off_.clear();
  }
  const std::string& blocked() const { return off_; }

private:
  std::string key_, off_;
  dvec3 offAt_{0};
  double t_ = 0;
  bool seen_ = false;
};

} // namespace sl

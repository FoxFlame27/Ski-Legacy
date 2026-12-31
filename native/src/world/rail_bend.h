// The guard rails give (Dec 31 2026, the user: "the guardrails break too easily, make crashing more realistic"). Until
// then a rail stood like a wall up to 100 km/h, and over that everything within 6 m of the car was gone at a touch of
// 15 degrees. Now it is what it is in life: a steel beam on posts in the ground. The car that runs into it pushes it out
// of line, the beam takes the speed out of it over a few decimetres, springs back a hand's breadth and stays bent. Here:
// how far every 4 m section is out of line; game/car_crash.cpp pushes them, world/rail_sweep draws them so.
#pragma once
#include "core/math.h"
#include <cstdint>
#include <unordered_map>

namespace sl {
class Transport;

class RailBend {
public:
  static constexpr int N = 9;   // places along a section, half a metre apart
  struct Bent {
    float d[N] = {};            // metres out of line toward its outer side (-dz, dx of a -> b), - toward the other
    double until = 0;           // it is mended after this
    uint32_t rev = 1;           // (one more with every push: drawn anew)
    float worst = 0;
    bool off = false;           // broken off at the time: its stand-in is straight again
  };
  /// how far section `rail` is out of line at t (0..1 along it), metres
  double at(int rail, double t) const {
    auto it = bent_.find(rail);
    return it == bent_.end() ? 0 : sample(it->second.d, t);
  }
  /// the same between the places of one section, smooth; slope: how fast it changes along the section (per metre)
  static double sample(const float* d, double t, double len = 4, double* slope = nullptr);
  /// the beam round (x, z) pushed out along (nx, nz) until it stands at least `depth` m out there; a smooth bow on both sides
  bool push(const Transport& t, double x, double z, double nx, double nz, double depth, double now);
  /// broken off here (its neighbours stay bent beside the gap)
  void broke(int rail, double now);
  /// mended: those whose time is over, once nobody sees it
  void mend(const Transport& t, double now, const dvec3& eye, const dvec3& ahead);
  const std::unordered_map<int, Bent>& all() const { return bent_; }
  void clear() { bent_.clear(); }

private:
  std::unordered_map<int, Bent> bent_;
};

} // namespace sl

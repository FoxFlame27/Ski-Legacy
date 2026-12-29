// Into a creeping gondola cabin and out of it, step by step. Every foot has its places: on the platform they stay where they
// are, in the cabin they ride along with it. In: two or three steps alongside to the open doors, one foot up onto the cabin's
// floor (a hand on the door post), the other after it, round in front of the bench. Out: up, to the doors, one foot down
// onto the platform, the other after it.
// (Dec 29 2026, the user: "when they put the skis in the place for the gondola the skis kinda just float to their place" and
// back out of it) First to the tube on the door leaf, the skis lifted into it by hand, then to the doors; at the top along
// to the tube and the skis out of it, by hand again (SkierRig: RigState::rack).
#pragma once
#include "player/step_pose.h"
#include "world/lifts.h"
#include <algorithm>
#include <functional>
#include <vector>

namespace sl {
class CabinStep {
public:
  static constexpr double IN = 3.66, OUT = 3.06;
  /// a seat's tube on the door leaves, along the cabin (its own z); the seats 0-2 have the front leaf's, 3-5 the rear one's
  static double tubeZ(int seat) { const int n = std::clamp(seat, 0, 5); return n < 3 ? 1.10 - 0.145 * n : -1.10 + 0.145 * (n - 3); }
  /// where one stands to reach it as the cabin creeps by
  static double spotZ(int seat) { const double z = tubeZ(seat); return z > 0 ? z - 0.14 : z + 0.32; }
  using Ground = std::function<double(double x, double z, double yHint)>;
  void in(const LiftLine& l, size_t car, const dvec3& pos, double heading, int seat, double rate = 1);
  void out(const LiftLine& l, size_t car, int seat, double rate = 1);
  bool tick(const LiftLine& l, double dt, const Ground& ground);   // (true: done)
  void fade(double dt) { if (on) { pose.w = std::max(0.0, pose.w - dt / 0.25); if (pose.w <= 0) on = false; } }
  void stop() { on = false; pose = StepPose(); }
  /// the skis: 0.4 upright in the hand .. 1 in the tube; which hand has them (1 the right one)
  double rack() const { return out_ ? 1 - 0.6 * ease01(2.25, 3.00) : 0.4 + 0.6 * ease01(0.30, 1.30); }
  static int hand(int seat, bool out) { return (seat < 3) != out; }
  bool on = false;
  double t = 0;
  dvec3 root{0};
  double heading = 0, speed = 0;
  StepPose pose;

private:
  double ease01(double a, double b) const { const double x = std::clamp((t - a) / (b - a), 0.0, 1.0); return x * x * (3 - 2 * x); }
  struct Key { int foot; double t0, t1, x, z, turn; bool cabin; };
  struct Foot { bool cabin = false; dvec3 p{0}; double yaw = 0, level = 0; };   // (cabin: p and yaw in the cabin's frame)
  dvec3 world(const LiftLine& l, const Foot& f) const;
  std::vector<Key> keys_;
  Foot f_[2];
  size_t car_ = 0;
  bool out_ = false, mirror_ = false;
  double rate_ = 1;
  dvec3 last_{0}, vel_{0};
  dvec2 q_{0};
  bool fresh_ = true;
};
}  // namespace sl

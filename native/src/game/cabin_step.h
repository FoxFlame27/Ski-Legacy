// Into a creeping gondola cabin and out of it, step by step. Every foot has its places: on the platform they stay where they
// are, in the cabin they ride along with it. In: two or three steps alongside to the open doors, one foot up onto the cabin's
// floor (a hand on the door post), the other after it, round in front of the bench. Out: up, to the doors, one foot down
// onto the platform, the other after it.
#pragma once
#include "player/step_pose.h"
#include "world/lifts.h"
#include <functional>
#include <vector>

namespace sl {
class CabinStep {
public:
  static constexpr double IN = 2.82, OUT = 2.76;
  using Ground = std::function<double(double x, double z, double yHint)>;
  void in(const LiftLine& l, size_t car, const dvec3& pos, double heading, int seat, double rate = 1);
  void out(const LiftLine& l, size_t car, int seat, double rate = 1);
  bool tick(const LiftLine& l, double dt, const Ground& ground);   // (true: done)
  void fade(double dt) { if (on) { pose.w = std::max(0.0, pose.w - dt / 0.25); if (pose.w <= 0) on = false; } }
  void stop() { on = false; pose = StepPose(); }
  bool on = false;
  double t = 0;
  dvec3 root{0};
  double heading = 0, speed = 0;
  StepPose pose;

private:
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

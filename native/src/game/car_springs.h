// A car's body on its springs, over wheels that follow the road (Dec 31 2026, the user: "why does the car vibrate/shake
// so much when driving it should drive smooth and realistic"). Until then the body stood on the ground right under its
// middle: every facet of the snow and every seam of the road was a jolt of the whole car, and of the eyes in it.
#pragma once
#include "core/math.h"

namespace sl {

class CarSprings {
public:
  double y = 0, pitch = 0, roll = 0;             // the body: its height (over its middle, on level ground the ground's), nose down +, left side up +
  double vy = 0, vPitch = 0, vRoll = 0;
  double wheel[4] = {0, 0, 0, 0};                // how far each wheel stands from its place in the body (m, up +): front left, front right, rear left, rear right

  /// where the wheels stand (car frame: x left, z forward), the ground under each: the body at rest over them
  void rest(const dvec2 at[4], const double ground[4]);
  /// the line of the road along one side of the car, for its body: the ground at `n` places from z0 on, `gap` apart, laid
  /// straight over `reach` metres before and behind `z`. A road is made of flat pieces: at 150 km/h their joints are ten jolts a
  /// second, which no real road has
  static double line(const double* h, int n, double z0, double gap, double z, double reach);
  /// one step: the ground under each wheel, the road's smooth line there (what the body follows), how hard it brakes / turns (m/s2: along, and out of the bend to the right +);
  /// air: off the ground, falling with the height and speed given
  void step(double dt, const dvec2 at[4], const double ground[4], const double line[4], double middle, double along, double across, bool air, double airY, double airV);

private:
  double g_[4] = {0, 0, 0, 0}, rise_[4] = {0, 0, 0, 0}, off_[4] = {0, 0, 0, 0};   // the ground last step, how fast it rose, what a wheel has still to climb
  double y0_ = 0, p0_ = 0, r0_ = 0;              // the plane under the wheels last step
  bool set_ = false, wasAir_ = false;
  static void plane(const dvec2 at[4], const double h[4], double& y, double& pitch, double& roll);
  void wheels(double dt, const dvec2 at[4], const double h[4], bool air);
};

} // namespace sl

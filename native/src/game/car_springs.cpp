#include "game/car_springs.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double UP = 0.055, DOWN = 0.085;       // a wheel's way into its arch, and out of it
constexpr double STEP = 0.015;                   // what a wheel takes in one step; the rest of an edge it climbs over in a tenth of a second
}

void CarSprings::plane(const dvec2 at[4], const double h[4], double& y, double& pitch, double& roll) {
  const double zf = (at[0].y + at[1].y) / 2, zr = (at[2].y + at[3].y) / 2, xl = (at[0].x + at[2].x) / 2, xr = (at[1].x + at[3].x) / 2;
  const double up = ((h[0] + h[1]) - (h[2] + h[3])) / 2 / std::max(0.5, zf - zr), side = ((h[0] + h[2]) - (h[1] + h[3])) / 2 / std::max(0.5, xl - xr);
  pitch = -std::atan(up); roll = std::atan(side);
  y = (h[0] + h[1] + h[2] + h[3]) / 4 - up * (zf + zr) / 2 - side * (xl + xr) / 2;
}

double CarSprings::line(const double* h, int n, double z0, double gap, double z, double reach) {
  // (a straight line through the places round z, the near ones counting more: exact on any even slope)
  double w0 = 0, w1 = 0, w2 = 0, a = 0, b = 0;
  for (int i = 0; i < n; i++) {
    const double d = z0 + gap * i - z, q = d / reach;
    if (std::fabs(q) >= 1) continue;
    const double w = (1 - q * q) * (1 - q * q);
    w0 += w; w1 += w * d; w2 += w * d * d; a += w * h[i]; b += w * d * h[i];
  }
  const double det = w0 * w2 - w1 * w1;
  return det > 1e-9 ? (a * w2 - b * w1) / det : w0 > 0 ? a / w0 : h[0];
}

void CarSprings::rest(const dvec2 at[4], const double ground[4]) {
  plane(at, ground, y0_, p0_, r0_);
  y = y0_; pitch = p0_; roll = r0_;
  vy = vPitch = vRoll = 0;
  for (int i = 0; i < 4; i++) { g_[i] = ground[i]; rise_[i] = off_[i] = 0; }
  set_ = true; wasAir_ = false;
  wheels(1, at, ground, false);
}

void CarSprings::wheels(double dt, const dvec2 at[4], const double h[4], bool air) {
  const double sr = std::sin(roll) * std::cos(pitch), sp = std::sin(pitch), e = 1 - std::exp(-dt * (air ? 9.0 : 60.0));
  for (int i = 0; i < 4; i++) {
    const double want = air ? -DOWN : std::clamp(h[i] - (y + at[i].x * sr - at[i].y * sp), -DOWN, UP);
    wheel[i] += (want - wheel[i]) * e;
  }
}

void CarSprings::step(double dt, const dvec2 at[4], const double ground[4], const double line[4], double middle, double along, double across, bool air, double airY, double airV) {
  if (!set_) { rest(at, ground); return; }
  if (dt <= 0) return;
  if (air) {   // (off the ground: it falls as it is thrown, the wheels hang)
    vy += ((airY + 0.03 - y) * 90 + (airV - vy) * 13) * dt; y += vy * dt;
    const double k = std::exp(-dt * 0.8);
    vPitch *= k; vRoll *= k; pitch += vPitch * dt; roll += vRoll * dt;
    pitch = std::clamp(pitch, -0.7, 0.7); roll = std::clamp(roll, -0.7, 0.7);
    wasAir_ = true;
    wheels(dt, at, ground, true);
    return;
  }
  double h[4];
  for (int i = 0; i < 4; i++) {
    if (wasAir_) { rise_[i] = 0; off_[i] = 0; g_[i] = ground[i]; }
    // the road rises under a wheel as it did a moment ago, or nearly: an edge (a kerb, a seam) is climbed bit by bit
    const double d = ground[i] - g_[i], jump = d - rise_[i], take = std::clamp(jump, -STEP, STEP);
    rise_[i] += take;
    off_[i] = std::clamp(off_[i] + jump - take, -0.35, 0.35) * std::exp(-dt * 13);
    g_[i] = ground[i];
    h[i] = ground[i] - off_[i];
  }
  // (the wheels feel every edge, the body the line of the road)
  double y1, p1, r1, l[4];
  for (int i = 0; i < 4; i++) l[i] = line[i] - off_[i] * 0.5;
  plane(at, l, y1, p1, r1);
  y1 = std::max(y1, middle - 0.11);   // (a hump between the wheels: not through the floor)
  if (wasAir_) { y0_ = y1; p0_ = p1; r0_ = r1; wasAir_ = false; }
  const double vy1 = std::clamp((y1 - y0_) / dt, -12.0, 12.0), vp1 = std::clamp((p1 - p0_) / dt, -4.0, 4.0), vr1 = std::clamp((r1 - r0_) / dt, -4.0, 4.0);
  y0_ = y1; p0_ = p1; r0_ = r1;
  // springs and dampers between the body and its wheels: slow over the long waves of a road, still over the short ones
  auto spring = [dt](double& x, double& v, double to, double toV, double w, double z) { v += ((to - x) * w * w + (toV - v) * 2 * z * w) * dt; x += v * dt; };
  spring(y, vy, y1, vy1, 9.5, 0.62);
  spring(pitch, vPitch, std::clamp(p1 - std::clamp(along * 0.0065, -0.055, 0.045), -0.65, 0.65), vp1, 9.5, 0.68);
  spring(roll, vRoll, std::clamp(r1 + std::clamp(across * 0.0085, -0.055, 0.055), -0.65, 0.65), vr1, 9.0, 0.68);
  // (the stops of the springs)
  if (y < y1 - 0.085) { y = y1 - 0.085; vy = std::max(vy, vy1); }
  if (y > y1 + 0.10) { y = y1 + 0.10; vy = std::min(vy, vy1); }
  wheels(dt, at, h, false);
}

} // namespace sl

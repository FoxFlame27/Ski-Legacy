#include "game/cabin_step.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "core/log.h"

namespace sl {
static double ease(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * t * (t * (t * 6 - 15) + 10); }
static double hump(double a, double b, double c, double d, double x) { return ease(a, b, x) * (1 - ease(c, d, x)); }
static double carYaw(const LiftLine& l, size_t car) { return std::atan2(l.fwd[car].x, l.fwd[car].y); }

dvec3 CabinStep::world(const LiftLine& l, const Foot& f) const { return f.cabin ? l.cabinAt(car_, f.p.x, f.p.z) : f.p; }

void CabinStep::in(const LiftLine& l, size_t car, const dvec3& pos, double h, int seat, double rate) {
  on = true; t = 0; car_ = car; out_ = false; mirror_ = seat >= 3; rate_ = rate; fresh_ = true; vel_ = dvec3(0); pose = StepPose();
  root = pos; heading = h; speed = 0;
  const dvec3 r(-std::cos(h), 0, std::sin(h));
  for (int i = 0; i < 2; i++) { f_[i] = Foot(); f_[i].p = pos + r * (i ? 0.10 : -0.10); f_[i].yaw = h; f_[i].level = pos.y; }
  const double x0 = std::min(l.inCabin(car, pos).x, -1.75), EDGE = -1.62;
  auto X = [&](double f) { return x0 + (EDGE - x0) * f; };
  // (to the tube, there while the skis go in, on to the doors; mirrored for the rear leaf's)
  const double zs = std::fabs(spotZ(seat));
  keys_ = {{1, 0.00, 0.40, X(0.45), zs + 0.12, 0, false}, {0, 0.34, 0.76, std::min(X(0.80), -1.80), zs - 0.10, 0, false}, {1, 0.70, 1.02, -1.78, zs + 0.10, 0, false},
           {0, 1.22, 1.60, -1.74, 0.20, 0, false}, {1, 1.54, 1.88, EDGE, 0.42, 0, false},
           {0, 1.92, 2.48, -0.80, 0.08, 0.05, true}, {1, 2.42, 2.96, -0.38, 0.12, 0.45, true}, {0, 2.90, 3.28, -0.03, -0.36, 1, true}, {1, 3.22, 3.56, -0.25, -0.37, 1, true}};
  // (from the rear leaf the cabin runs ahead of you, a foot on the ground falls back from the doors by 0.7 m each second: one
  // step more, along with it, and the last one planted ahead of where you go in; it ended in the splits)
  if (mirror_) keys_ = {{0, 0.00, 0.40, X(0.45), zs + 0.12, 0, false}, {1, 0.34, 0.76, std::min(X(0.80), -1.80), zs - 0.10, 0, false}, {0, 0.70, 1.02, -1.78, zs + 0.10, 0, false},
           {1, 1.20, 1.50, -1.78, 0.62, 0, false}, {0, 1.47, 1.79, -1.72, 0.24, 0, false}, {1, 1.76, 2.08, EDGE + 0.04, -0.10, 0, false},
           {0, 2.08, 2.54, -0.90, 0.02, 0.05, true}, {1, 2.48, 2.98, -0.42, 0.12, 0.45, true}, {0, 2.94, 3.34, -0.03, -0.36, 1, true}, {1, 3.28, 3.62, -0.25, -0.37, 1, true}};
  if (mirror_) for (Key& k : keys_) { k.foot ^= 1; k.z = -k.z; }
}

void CabinStep::out(const LiftLine& l, size_t car, int seat, double rate) {
  on = true; t = 0; car_ = car; out_ = true; mirror_ = seat >= 3; rate_ = rate; fresh_ = true; vel_ = dvec3(0); pose = StepPose(); pose.w = 1;
  for (int i = 0; i < 2; i++) {
    Foot& f = f_[i ^ int(mirror_)]; f = Foot(); f.cabin = true;
    f.p = dvec3(i ? -0.11 : 0.11, 0, mirror_ ? 0.42 : -0.42); f.yaw = mirror_ ? PI : 0;
  }
  // (out of the doors, round to the leaf with your tube and along beside it)
  const double zo = std::fabs(tubeZ(seat)) - 0.42;
  keys_ = {{1, 0.55, 0.95, -0.40, -0.26, 0.55, true}, {0, 0.90, 1.36, -0.85, 0.10, 1, true}, {1, 1.32, 1.90, -1.80, -0.08, 0.8, false},
           {0, 1.84, 2.22, -1.78, 0.5 * zo + (mirror_ ? 0.12 : 0.0), 0.25, false}, {1, 2.16, 2.54, -2.00, zo - 0.04, 0, false}, {0, 2.48, 2.84, -1.80, zo + 0.02, 0, false}};
  if (mirror_) for (Key& k : keys_) { k.foot ^= 1; k.z = -k.z; }
  root = l.cabinAt(car, 0, mirror_ ? 0.42 : -0.42); heading = carYaw(l, car) + (mirror_ ? PI : 0); speed = 0;
}

bool CabinStep::tick(const LiftLine& l, double dt, const Ground& ground) {
  if (!on || car_ >= l.pos.size()) return true;
  const double cy = carYaw(l, car_), T = out_ ? OUT : IN;
  const dvec3 c = l.cabinAt(car_, 0, 0), was = root;
  if (!fresh_ && dt > 1e-6) { const dvec3 v = (c - last_) / dt; if (glm::length(v) < 6) vel_ = v; }
  last_ = c;
  const double before = t;
  t += dt * rate_;
  // the way the toes point: in, across the cabin (+x) and round to face the opposite bench; out, from there round to the doors (-x)
  auto toes = [&](double turn) { return out_ ? (mirror_ ? PI + turn * PI / 2 : -turn * PI / 2) : PI / 2 + (mirror_ ? turn : -turn) * PI / 2; };
  dvec3 at[2]; double yaw[2], level[2], heel[2]{0, 0}, carry[2]{0.5, 0.5};
  for (int i = 0; i < 2; i++) {
    // (landed since the last tick: there it stays, on the platform or on the cabin's floor)
    for (const Key& k : keys_) if (k.foot == i && k.t1 <= t && k.t1 > before) {
      Foot& f = f_[i]; f.cabin = k.cabin;
      if (k.cabin) { f.p = dvec3(k.x, 0, k.z); f.yaw = toes(k.turn); }
      else { f.p = l.cabinAt(car_, k.x, k.z); f.p.y = ground(f.p.x, f.p.z, f.p.y + 0.3); f.yaw = cy + toes(k.turn); }
    }
    const dvec3 from = world(l, f_[i]);
    const double y0 = f_[i].cabin ? cy + f_[i].yaw : f_[i].yaw;
    at[i] = from; yaw[i] = y0; level[i] = from.y;
    for (const Key& k : keys_) {
      if (k.foot != i || t >= k.t1) continue;
      if (t < k.t0) { heel[i] = 0.50 * ease(k.t0 - 0.22, k.t0 + 0.04, t); break; }   // (the heel comes up behind before it leaves)
      const double s = (t - k.t0) / (k.t1 - k.t0), e = ease(0, 1, s);
      dvec3 to = l.cabinAt(car_, k.x, k.z);
      if (!k.cabin) { to += vel_ * ((k.t1 - t) / rate_); to.y = ground(to.x, to.z, to.y + 0.3); }
      const double rise = to.y - from.y;
      level[i] = from.y + rise * (rise > 0.08 ? ease(0.0, 0.62, s) : rise < -0.08 ? ease(0.30, 1.0, s) : e);
      at[i] = from + (to - from) * e;
      at[i].y = level[i] + (std::fabs(rise) > 0.08 ? 0.13 : 0.075) * std::sin(PI * s);
      yaw[i] = y0 + wrapPi(cy + toes(k.turn) - y0) * ease(0.15, 0.9, s);
      heel[i] = 0.55 * (1 - ease(0.0, 0.45, s)) - 0.16 * hump(0.5, 0.8, 0.86, 1.0, s);
      carry[i] = 0.5 - 0.13 * std::sin(PI * s);
      break;
    }
  }
  const double sum = carry[0] + carry[1];
  const dvec3 mid = (at[0] * carry[0] + at[1] * carry[1]) / sum;
  // (evened out in the cabin's own frame: no stop and go)
  const dvec2 q = l.inCabin(car_, mid);
  if (fresh_) q_ = out_ ? q : l.inCabin(car_, root); else q_ += (q - q_) * (1 - std::exp(-dt * 11));
  const dvec3 r = l.cabinAt(car_, q_.x, q_.y);
  const double low = std::min(level[0], level[1]), high = std::max(level[0], level[1]);
  root = dvec3(r.x, low + 0.15 * (high - low), r.z);
  const double h = yaw[0] + wrapPi(yaw[1] - yaw[0]) * 0.5;
  heading += wrapPi(h - heading) * (fresh_ && out_ ? 1 : 1 - std::exp(-dt * 9));
  speed = fresh_ || dt < 1e-6 ? 0 : glm::length(dvec2(root.x - was.x - vel_.x * dt * (f_[0].cabin && f_[1].cabin), root.z - was.z - vel_.z * dt * (f_[0].cabin && f_[1].cabin))) / dt;
  fresh_ = false;
  for (int i = 0; i < 2; i++) { pose.foot[i] = at[i]; pose.yaw[i] = yaw[i]; pose.heel[i] = heel[i]; }
  pose.w = out_ ? 1 : ease(0, 0.2, t);
  const double pz = mirror_ ? -0.60 : 0.60;
  if (out_) {
    pose.lean = 0.10 * hump(1.1, 1.6, 1.9, 2.3, t) + 0.10 * hump(0.0, 0.3, 0.5, 0.9, t); pose.look = 0.42 * hump(0.9, 1.3, 1.8, 2.2, t);
    pose.hand = hump(0.78, 1.12, 1.45, 1.75, t); pose.side = mirror_ ? 1 : 0;
  } else {
    const double t = this->t - (mirror_ ? 0.14 : 0);
    pose.lean = 0.20 * hump(1.86, 2.31, 2.61, 3.01, t); pose.look = 0.40 * hump(1.45, 1.85, 2.21, 2.66, t);
    pose.hand = hump(1.76, 2.10, 2.66, 2.96, t); pose.side = mirror_ ? 0 : 1;
  }
  pose.handAt = l.cabinAt(car_, -1.06, pz) + dvec3(0, 1.12, 0);
  // (debug: SKI_LEGACY_STEPLOG: the way in the cabin's own frame, for the test page's recordings)
  static const bool dbg = std::getenv("SKI_LEGACY_STEPLOG") != nullptr;
  if (dbg && rate_ == 1) SL_INFO("[step] %d %.4f %.4f %.4f %.4f %.4f %.3f %.3f %.3f %.3f", int(out_), t, l.inCabin(car_, root).x, root.y - c.y, l.inCabin(car_, root).y, wrapPi(heading - cy), root.x, root.y, root.z, heading);
  return t >= T;
}
}  // namespace sl

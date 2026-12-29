#include "game/heli_cockpit.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "game/cabin.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double ALT0 = 1245;                        // the village above the sea (its signs)
const dvec3 ORIGIN(0, -0.80, 1.16);                  // the cabin's floor under the rotor's shaft, from the centre of mass
const dvec3 EYE(-0.36, 1.20, 0.02), HIP(-0.36, 0.46, -0.08);
const dvec3 STICK(-0.36, 0.02, 0.20), LEVER(-0.10, 0.12, -0.32), PEDAL[2] = {{-0.27, 0.05, 0.80}, {-0.45, 0.05, 0.80}};
glm::dmat4 T(const dvec3& p) { return glm::translate(glm::dmat4(1), p); }
glm::dmat4 R(double a, const dvec3& x) { return glm::rotate(glm::dmat4(1), a, x); }
dvec3 pt(const glm::dmat4& m, const dvec3& p) { return dvec3(m * glm::dvec4(p, 1)); }
dvec3 dir(const glm::dmat4& m, const dvec3& p) { return dvec3(m * glm::dvec4(p, 0)); }
} // namespace

bool HeliCockpit::load(AssetManager& assets) {
  if (tried_) return ok_;
  tried_ = true;
  shape_ = std::make_shared<CabinShape>();
  shape_->a = vec4(0.80f, 0.52f, 1.38f, 1); shape_->b = vec4(1.18f, 0.28f, -1.20f, -1.95f); shape_->c = vec4(0.42f, 0.41f, 0.38f, -0.42f); shape_->d = vec4(0, 0, 0, 1);
  ModelLoadOptions o;
  o.maxTextureSize = 4096; o.colorTextureSize = 4096; o.capFloor = 2048; o.keepShape = true;
  auto get = [&](const char* n) {
    auto src = assets.model(std::string("heli/") + n, o);
    if (!src) return src;
    auto m = std::make_shared<Model>(*src);
    for (Material& q : m->materials) {
      q.doubleSided = true;
      if (q.name.find("lamp") != std::string::npos) { q.shading = 7; q.emissiveNight = vec2(0.04f, 0.55f); continue; }
      const bool glass = q.name.find("glass") != std::string::npos;
      q.shading = 14; q.cabin = shape_; q.clearcoat = 0;
      q.cab = vec4(float(glass ? CabClass::Glass : CabClass::Auto), 1 / 0.06f, 0, 0);
    }
    return m;
  };
  shell_ = get("shell"); panel_ = get("panel"); seat_ = get("seat"); stick_ = get("cyclic"); lever_ = get("collective"); pedal_[0] = get("pedal_l"); pedal_[1] = get("pedal_r");
  ok_ = shell_ && panel_ && seat_ && stick_ && lever_ && pedal_[0] && pedal_[1];
  if (!ok_) SL_WARN("helicopter: the cockpit's models are missing");
  return ok_;
}

void HeliCockpit::look(double dx, double dy) {
  if (dx == 0 && dy == 0) return;
  idle_ = 0;
  yaw_ = clamp(yaw_ - dx, -2.3, 2.3); pitch_ = clamp(pitch_ - dy, -1.25, 1.0);
}

void HeliCockpit::update(double dt, const HeliFlight& f, const HeliCtl& c, double rpm, double hour, bool flying) {
  if (dt <= 0) return;
  t_ += dt; start_ += dt; idle_ += dt; rpm_ = rpm;
  auto ease = [&](double& v, double to, double tau) { v += (to - v) * (1 - std::exp(-dt / tau)); };
  ease(fwd_, c.fwd, 0.16); ease(side_, clamp(f.roll * 2.2, -1.0, 1.0), 0.16); ease(lift_, c.lift, 0.18); ease(turn_, c.turn, 0.14);
  // (let go of the mouse in flight: your head comes back to the front)
  if (idle_ > 3 && !f.landed) { ease(yaw_, 0, 0.7); ease(pitch_, LOOK, 0.7); }
  // the push and pull of the flight on your head, and the rotor's shiver
  const dvec3 acc = (f.vel - vel_) / std::max(dt, 1e-3);
  vel_ = f.vel;
  const dvec3 a = glm::inverse(f.quat) * acc;
  for (int i = 0; i < 3; i++) { double v = sway_[i]; ease(v, clamp(-a[i] * 0.0016, -0.03, 0.03), 0.22); sway_[i] = v; }
  if (flying && !f.landed) fuel_ = std::max(0.18, fuel_ - dt / 5400);
  Cockpit::State s;
  s.pos = f.pos; s.yaw = f.yaw; s.speed = f.speed(); s.hour = hour; s.start = start_;
  s.air.pitch = f.pitch; s.air.roll = f.roll; s.air.heading = std::fmod(PI - f.yaw + 2 * TAU, TAU);   // (north is -z on the map, clockwise from there)
  s.air.alt = std::max(0.0, f.pos.y + ALT0); s.air.agl = std::max(0.0, f.agl); s.air.climb = f.landed ? 0 : f.vel.y; s.air.rotor = rpm;
  s.air.power = clamp(0.30 * rpm + (f.landed ? 0 : 0.24) + 0.26 * std::max(0.0, lift_) + 0.10 * std::fabs(fwd_) - 0.18 * std::max(0.0, -lift_), 0.0, 1.0); s.air.fuel = fuel_; s.air.landed = f.landed;
  gauges_.update(dt, s);
}

glm::dmat4 HeliCockpit::frameAt(const HeliFlight& f) { return T(f.pos) * glm::mat4_cast(f.quat) * T(ORIGIN); }
dvec3 HeliCockpit::pilotHip() { return HIP; }
glm::dmat4 HeliCockpit::frame(const HeliFlight& f) const { return T(f.pos) * glm::mat4_cast(f.quat) * T(ORIGIN); }
glm::dmat4 HeliCockpit::stick() const { return T(STICK) * R(0.15 * fwd_, {1, 0, 0}) * R(0.14 * side_, {0, 0, 1}); }
glm::dmat4 HeliCockpit::lever() const { return T(LEVER) * R(-(0.05 + 0.10 * lift_), {1, 0, 0}); }
glm::dmat4 HeliCockpit::pedal(int i) const { return T(PEDAL[i]) * R((i ? -0.20 : 0.20) * turn_, {1, 0, 0}); }

void HeliCockpit::camera(const HeliFlight& f, dvec3& eye, dvec3& to, vec3& up) const {
  const double v = 0.0011 * rpm_ + 0.0016 * heli::smooth(35, 90, f.speed());
  const dvec3 shiver(std::sin(t_ * 61) * v * 0.6, std::sin(t_ * 53 + 1) * v, std::sin(t_ * 47 + 2) * v * 0.6);
  // (your neck keeps the head a little more level than the machine)
  const glm::dquat level = glm::angleAxis(f.yaw, dvec3(0, 1, 0)), q = glm::slerp(f.quat, level, 0.25);
  // turning to the side the eyes come round the spine; looking down the head goes forward a little
  const dvec3 at = EYE + sway_ + shiver + dvec3(std::sin(yaw_) * 0.075, -0.03 * std::max(0.0, -pitch_ - 0.4), (std::cos(yaw_) - 1) * 0.05 + 0.05 * std::max(0.0, -pitch_ - 0.4));
  eye = pt(frame(f), at);
  const double cp = std::cos(pitch_), sp = std::sin(pitch_);
  to = q * dvec3(std::sin(yaw_) * cp, sp, std::cos(yaw_) * cp);
  up = vec3(q * dvec3(-std::sin(yaw_) * sp, cp, -std::cos(yaw_) * sp));
}

void HeliCockpit::pilot(const HeliFlight& f, PlayerSkier::PilotSeat& p) const {
  p.g = frame(f); p.cabin = shape_; p.hip = HIP;
  const glm::dmat4 L = lever(), S = stick();
  p.at[0] = pt(L, {0.002, 0.236, 0.362}); p.along[0] = dir(L, {0, 0.54, 0.84}); p.ahead[0] = dir(L, {0, -0.84, 0.54});
  p.at[1] = pt(S, {0, 0.585, 0.066}); p.along[1] = dir(S, {0, 1, -0.10}); p.ahead[1] = dir(S, {0, 0.10, 1});
  for (int i = 0; i < 2; i++) p.ball[i] = pt(pedal(i), {0, 0.175, 0.040});
}

void HeliCockpit::draw(Renderer& r, const HeliFlight& f) {
  if (!ok_) return;
  const glm::dmat4 G = frame(f);
  auto put = [&](const Model& m, const glm::dmat4& M) { const dvec3 o(M[3]); r.submitModel(m, o, mat4(T(-o) * M), nullptr, false); };
  put(*shell_, G); put(*panel_, G); put(*seat_, G);
  put(*stick_, G * stick()); put(*lever_, G * lever());
  for (int i = 0; i < 2; i++) put(*pedal_[i], G * pedal(i));
  gauges_.draw(r, G, 0);
}

} // namespace sl

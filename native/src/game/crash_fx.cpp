#include "game/crash_fx.h"
#include "engine/renderer.h"
#include "world/snowtrails.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
double rnd() { static uint32_t s = 0x2F6E2B1u; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s / 4294967296.0; }
double rnd(double a, double b) { return a + (b - a) * rnd(); }
constexpr double G = 9.81;
const vec3 LENS(0.62f, 0.68f, 0.7f), RED(0.55f, 0.03f, 0.02f), PLASTIC(0.025f, 0.026f, 0.028f), WOOD(0.52f, 0.42f, 0.29f), BARK(0.09f, 0.065f, 0.045f);
} // namespace

dvec3 CrashFx::about(double r) { return {rnd(-r, r), rnd(-r, r), rnd(-r, r)}; }

void CrashFx::spark(const dvec3& at, const dvec3& vel) {
  Bit b{};
  b.kind = Spark; b.p = at; b.v = vel; b.size = float(rnd(0.0016, 0.0034)); b.life = float(0.12 + 0.55 * rnd() * rnd()); b.seed = float(rnd());
  add(b);
}

void CrashFx::shard(const dvec3& at, const dvec3& vel, Kind k, const vec3& col, float size) {
  Bit b{};
  b.kind = k; b.p = at; b.v = vel; b.col = col; b.size = size; b.life = float(rnd(2.5, 5)); b.seed = float(rnd());
  b.rot = float(rnd(0, 6.28)); b.turn = float(rnd(0, 6.28)); b.spin = float(rnd(6, 26) * (rnd() < 0.5 ? -1 : 1));
  add(b);
}

void CrashFx::hit(const Drive::Bits& b, const vec3& paint, SnowTrails& trails) {
  using On = VehicleEvent::On;
  const double k = clamp(b.hard, 0, 1), sp = glm::length(b.vel);
  const dvec3 side(-b.away.z, 0, b.away.x), up(0, 1, 0);
  // (what comes off keeps most of the car's speed; the blow throws it out along what was hit and up)
  auto fly = [&](double keep, double out, double wide, double rise) {
    return b.vel * keep * rnd(0.55, 1.05) + b.away * (out * rnd(0.2, 1)) + side * (wide * rnd(-1, 1)) + up * (rise * rnd(0.15, 1));
  };
  const auto spot = [&] { return b.at + side * rnd(-0.35, 0.35) + up * rnd(-0.12, 0.25) + about(0.04); };
  const bool stone = b.on == On::Wall || b.on == On::Rock, steel = b.on == On::Rail || b.on == On::Lamp, car = b.on == On::Car, tree = b.on == On::Tree;
  if (steel || stone || car) for (int i = int((steel ? 14 : 5) + (steel ? 46 : 26) * k); i > 0; i--) spark(spot(), fly(0.7, 2 + 3 * k, 2 + 5 * k, 1.5 + 3.5 * k));
  if (stone || steel || car || tree) {
    // the lamps are at its corners: their glass goes only where the nose or the tail was hit, and hard
    if (b.end && k > 0.22) for (int i = int(6 + 44 * k); i > 0; i--) shard(spot(), fly(0.75, 1.5 + 3 * k, 1.5 + 3 * k, 1 + 3 * k), Glass, b.end < 0 && rnd() < 0.75 ? RED : LENS, float(rnd(0.004, 0.014)));
    if (k > 0.14) for (int i = int(2 + 20 * k); i > 0; i--) shard(spot(), fly(0.7, 1 + 3 * k, 1 + 3 * k, 0.8 + 3 * k), Hard, PLASTIC, float(rnd(0.008, 0.018 + 0.035 * k)));
    if (k > 0.1) for (int i = int(3 + 18 * k); i > 0; i--) shard(spot(), fly(0.6, 1 + 2 * k, 1.5 + 2 * k, 0.8 + 2.4 * k), Hard, paint, float(rnd(0.003, 0.009)));
  }
  if (tree) for (int i = int(6 + 26 * k); i > 0; i--) shard(spot(), fly(0.25, 2 + 4 * k, 2 + 3 * k, 1 + 3 * k), Hard, rnd() < 0.6 ? WOOD : BARK, float(rnd(0.006, 0.026)));
  // the snow that lay against it, or that it is driven into
  const bool snow = b.on == On::Snow || b.on == On::Net;
  if (k > (snow ? 0.05 : 0.2)) trails.burst(b.at - up * 0.25, b.vel * 0.35, int((snow ? 10 : 4) + (snow ? 34 : 14) * k), float(0.07 + 0.09 * k), float(1.2 + 3.4 * k), float(0.8 + 2.6 * k), 0.5f);
  if (steel && sp > 6) { glow_ = std::max(glow_, 0.5 + 1.5 * k); glowAt_ = b.at; }
}

void CrashFx::scrape(const dvec3& at, const dvec3& away, const dvec3& vel, double v, double dt) {
  if (v < 2.5 || dt <= 0) return;
  // (steel on steel: hardly any at walking speed, a shower on the motorway)
  owed_ += dt * std::min(190.0, (v - 2.5) * 9);
  const dvec3 side(-away.z, 0, away.x);
  while (owed_ >= 1) {
    owed_ -= 1;
    spark(at - vel * (rnd() * dt) + side * rnd(-0.1, 0.1) + dvec3(0, rnd(-0.12, 0.12), 0), vel * rnd(0.35, 0.95) + away * rnd(0.1, 1.9) + dvec3(0, rnd(-0.6, 2.4), 0) + about(0.7));
  }
  glow_ = std::max(glow_, std::min(1.4, v / 22)); glowAt_ = at;
}

void CrashFx::update(double dt) {
  if (dt <= 0) return;
  glow_ *= std::exp(-dt * 9);
  for (size_t i = 0; i < bits_.size();) {
    Bit& b = bits_[i];
    b.age += float(dt);
    if (b.age > b.life) { b = bits_.back(); bits_.pop_back(); continue; }
    if (b.jumps < 3) {
      // (a flake of paint is stopped by the air, a lump of plastic is not)
      const double drag = b.kind == Spark ? 1.6 : 0.012 / std::max(0.003, double(b.size));
      b.v *= std::exp(-drag * dt);
      b.v.y -= G * dt;
      b.p += b.v * dt;
      b.turn += b.spin * float(dt);
      const double g = world_.groundHeight(b.p.x, b.p.z, b.p.y + 1) + 0.006;
      if (b.p.y < g) {
        b.p.y = g;
        b.jumps++;
        if (b.kind == Spark) { b.v.y = std::fabs(b.v.y) * 0.35; b.v.x *= 0.6; b.v.z *= 0.6; }
        else {
          b.v.y = std::fabs(b.v.y) * 0.3; b.v.x *= 0.45; b.v.z *= 0.45; b.spin *= 0.5f;
          if (b.v.y < 0.4) { b.jumps = 3; b.turn = 0.35f + 0.5f * b.seed; }   // (it lies there)
        }
      }
    }
    i++;
  }
}

void CrashFx::draw(Renderer& r, const Camera& cam) const {
  const dvec3 F(cam.forward());
  const vec3 f(F), right = glm::normalize(glm::cross(f, vec3(0, 1, 0))), up = glm::cross(right, f);
  for (const Bit& b : bits_) {
    const dvec3 d = b.p - cam.pos;
    const double far = glm::length(d);
    if (far > 90 || glm::dot(d, F) < 0.1) continue;
    Particle q;
    q.pos = b.p;
    // (thinner than a dot of the picture it would flicker: it stays a dot wide and gets fainter instead)
    const float thin = float(far * 0.0011), w = std::max(b.size, thin), dim = b.size / w;
    const float left = 1 - b.age / b.life;
    if (b.kind == Spark) {
      // a streak as long as the way it flies while the shutter is open, white hot at first, then orange, then red
      const vec3 v(b.v);
      const float x = glm::dot(v, right), y = glm::dot(v, up), l = std::sqrt(x * x + y * y);
      q.kind = 5; q.size = w; q.rot = std::atan2(-x, y); q.seed = std::clamp(l * 0.011f / w, 1.f, 60.f);
      const vec3 hot = glm::mix(vec3(1.f, 0.16f, 0.02f), vec3(1.f, 0.72f, 0.36f), left * left);
      q.color = vec4(hot * (14.f * left), dim * std::min(1.f, 1.4f / std::sqrt(q.seed * 0.12f + 1)));
    } else {
      q.kind = 6; q.size = w; q.rot = b.rot + b.turn * 0.4f; q.soft = b.turn; q.seed = b.seed * 0.999f + (b.kind == Glass ? 1.f : 0.f);
      q.color = vec4(b.col, dim * std::min(1.f, left * 5));
    }
    r.addParticle(q);
  }
  if (glow_ > 0.05) {
    PointLight l;
    l.pos = glowAt_ + dvec3(0, 0.15, 0); l.color = vec3(1.f, 0.55f, 0.22f) * float(glow_ * (0.7 + 0.5 * rnd())); l.range = 5;
    r.addLight(l);
  }
}

} // namespace sl

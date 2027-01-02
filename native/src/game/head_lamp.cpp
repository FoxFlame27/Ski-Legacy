#include "game/head_lamp.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
double soft(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }

// a shell of rings round z, closed at the front: (z, half width, half height, how round: 1 an ellipse, 0 a box)
Geo shell(const std::vector<vec4>& rings) {
  constexpr int N = 28;
  Geo g;
  for (const vec4& q : rings) for (int i = 0; i < N; i++) {
    const float a = float(i) * 6.2831853f / N, c = std::cos(a), s = std::sin(a), e = 0.35f + 0.65f * q.w;
    g.pos.push_back(vec3(q.y * std::copysign(std::pow(std::fabs(c), e), c), q.z * std::copysign(std::pow(std::fabs(s), e), s), q.x));
    g.nor.push_back(vec3(c, s, 0)); g.col.push_back(vec3(1)); g.uv.push_back(vec2(0.5f));
  }
  for (size_t k = 0; k + 1 < rings.size(); k++) for (uint32_t i = 0; i < N; i++) {
    const uint32_t a = uint32_t(k) * N + i, b = uint32_t(k) * N + (i + 1) % N;
    g.idx.insert(g.idx.end(), {a, b, b + N, a, b + N, a + N});
  }
  g.flatNormals();
  return g;
}
Geo disc(float z, float r) {
  constexpr int N = 24;
  Geo g;
  g.pos.push_back(vec3(0, 0, z + 0.0012f)); g.nor.push_back(vec3(0, 0, 1)); g.col.push_back(vec3(1)); g.uv.push_back(vec2(0.5f));
  for (int i = 0; i < N; i++) { const float a = float(i) * 6.2831853f / N; g.pos.push_back(vec3(std::cos(a) * r, std::sin(a) * r, z)); g.nor.push_back(vec3(0, 0, 1)); g.col.push_back(vec3(1)); g.uv.push_back(vec2(0.5f)); }
  for (uint32_t i = 0; i < N; i++) g.idx.insert(g.idx.end(), {0, 1 + i, 1 + (i + 1) % N});
  return g;
}
} // namespace

// Level eyes on a steep slope look far over the snow, and the beam would be lost in the night: it meets the snow a dozen and a half metres
// ahead (further on as you go faster); where you look down or up it follows.
vec3 HeadLamp::aim(World& world, const Shine& s) {
  const double flat = std::hypot(s.dir.x, s.dir.z);
  if (flat < 0.2) return s.dir;
  const double far = (s.own ? 17 : 12) + std::min(1.0, s.v / 25) * 12;
  const dvec3 q = s.at + dvec3(s.dir.x, 0, s.dir.z) / flat * far;
  const double y = world.groundHeight(q.x, q.z, s.at.y);
  vec3 to = glm::normalize(vec3(dvec3(q.x, std::clamp(y + 0.2, s.at.y - far * 1.2, s.at.y + far * 0.8), q.z) - s.at));
  // (how much you mean to look somewhere else than level ahead)
  const double own = soft(0.22, 0.6, std::fabs(std::asin(std::clamp(double(s.dir.y), -1.0, 1.0))));
  return glm::normalize(glm::mix(to, s.dir, float(s.eyes ? 0.25 + 0.75 * own : own)));
}

void HeadLamp::light(Renderer& r, World& world, const Shine& s) const {
  if (s.k < 0.01f) return;
  const vec3 to = aim(world, s), cool(0.84f, 0.93f, 1.0f);
  // (Jan 2 2027: looking down on a button lift, the beams made for the run 17 m ahead met the snow, the stick and the glove a
  // metre and a half before you, and burnt them white. Yours dims by itself, as the good ones do: by how far away the snow
  // is that it is pointed at)
  float beams = 1, flood = 1;
  if (s.own) {
    double d = 0.8, gap = 0, was = 0, hit = 16;
    for (double last = 0; d < 16; last = d, was = gap, d *= 1.22) {
      const dvec3 q = s.at + dvec3(to) * d;
      gap = q.y - world.groundHeight(q.x, q.z, s.at.y);
      if (gap <= 0) { hit = was > 0 ? last + (d - last) * was / (was - gap) : d; break; }
    }
    const double e = hit * hit + 1;
    beams = float(std::min(1.0, e / 170)); flood = float(std::min(1.0, e / 10));
  }
  // Snow lit from a head's height gets brighter by the third power the nearer it lies: one cone bright enough to ski by
  // bleaches the snow at your feet and leaves the run ahead dark. So the flood is weak and the beam looks over the near snow.
  PointLight wide;   // (the flood round your skis and the edges of the run)
  wide.pos = s.at + dvec3(s.dir) * 0.04; wide.dir = glm::normalize(to + vec3(0, -0.10f, 0));
  wide.color = cool * ((s.own ? 40.f : 62.f) * s.k * flood); wide.range = 30; wide.cosOuter = std::cos(0.86f); wide.cosInner = std::cos(0.12f);
  if (s.own) wide.first = 900;
  r.addLight(wide);
  PointLight spot;   // (the run in front of you)
  spot.pos = wide.pos; spot.dir = to;
  spot.color = cool * ((s.own ? 104.f : 260.f) * s.k * beams); spot.range = 68; spot.cosOuter = std::cos(s.own ? 0.46f : 0.33f); spot.cosInner = std::cos(0.05f);
  if (s.own) spot.first = 1000;
  r.addLight(spot);
  if (!s.own) return;
  PointLight beam;   // (and the narrow beam far ahead)
  beam.pos = wide.pos; beam.dir = glm::normalize(to + vec3(0, 0.032f, 0));
  beam.color = cool * ((s.own ? 640.f : 900.f) * s.k * beams); beam.range = 105; beam.cosOuter = std::cos(0.18f); beam.cosInner = std::cos(0.015f);
  beam.first = 950;
  r.addLight(beam);
}

void HeadLamp::draw(Renderer& r, const Camera& cam, const Shine& s) {
  const double d = glm::length(cam.pos - s.at);
  if (s.eyes || d > 220) return;
  if (!body_) {
    Material m;
    m.baseColor = vec4(0.028f, 0.030f, 0.034f, 1); m.roughness = 0.46f; m.metallic = 0.1f; m.shading = 7;
    Material rim = m;
    rim.baseColor = vec4(0.42f, 0.43f, 0.45f, 1); rim.metallic = 0.8f; rim.roughness = 0.3f;
    // (6 cm wide, a finger thick: the foot on the helmet, the housing, the bezel round the lens)
    Geo g = shell({{-0.012f, 0.017f, 0.012f, 0.3f}, {0.002f, 0.020f, 0.014f, 0.3f}, {0.004f, 0.027f, 0.0175f, 0.35f}, {0.022f, 0.0285f, 0.0185f, 0.45f}, {0.027f, 0.025f, 0.0165f, 0.6f}, {0.0272f, 0.0f, 0.0f, 1.f}});
    Geo b = shell({{0.026f, 0.0150f, 0.0150f, 1.f}, {0.0305f, 0.0145f, 0.0145f, 1.f}, {0.0305f, 0.0122f, 0.0122f, 1.f}, {0.0276f, 0.0118f, 0.0118f, 1.f}});
    body_ = buildModel(r.device(), {{g, m}, {b, rim}}, "helmet lamp");
    Material l;
    l.baseColor = vec4(0, 0, 0, 1); l.metallic = 0; l.roughness = 1; l.emissive = vec3(1); l.shading = 5; l.additive = true; l.alpha = Material::Alpha::Blend; l.doubleSided = true;
    l.emissive = vec3(7.0f, 7.4f, 7.8f);
    lit_ = buildModel(r.device(), {{disc(0.0284f, 0.0118f), l}}, "helmet lamp lit");
  }
  const vec3 f = glm::normalize(s.dir), x = glm::normalize(glm::cross(s.up, f)), y = glm::cross(f, x);
  const mat4 M(vec4(x, 0), vec4(y, 0), vec4(f, 0), vec4(0, 0, 0, 1));
  if (d < 40 && s.worn) r.submitModel(*body_, s.at, M, nullptr, false);
  if (s.k < 0.02f) return;
  if (d < 60) r.submitModel(*lit_, s.at, M, nullptr, false);
  const vec3 to = vec3((cam.pos - s.at) / std::max(d, 1e-3));
  const float face = float(soft(0.10, 0.75, glm::dot(f, to)));
  if (face < 0.01f) return;
  Particle q;
  q.pos = s.at + dvec3(f) * 0.04 + dvec3(to) * 0.05; q.size = float(0.12 + 0.10 * std::min(1.0, d / 60)); q.seed = 1; q.soft = 0.05f; q.kind = 3;
  q.color = vec4(0.88f, 0.94f, 1.0f, 0.55f * face * s.k);
  r.addParticle(q);
}

} // namespace sl

#include "game/bus_lamps.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/vehicles.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
double ramp(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }

// the lenses of ski_bus_micruss in the bus's own frame (m; +x its left, +z ahead): where, how big, which way they look
struct Lens { vec3 at; float r; float dir; };
const vec3 HEAD(0.88f, 0.80f, 4.492f), POSITION(0.90f, 1.14f, 4.466f), FRONT_TURN(1.00f, 1.22f, 4.436f), TAIL(0.96f, 1.13f, -4.573f), REAR_TURN(0.99f, 1.48f, -4.600f);
constexpr float HEAD_R = 0.090f, POSITION_R = 0.046f, FRONT_TURN_R = 0.030f, TAIL_R = 0.080f, REAR_TURN_R = 0.055f;

// a round lens, a little domed, 4 mm before the painted one
void lens(Geo& g, vec3 c, float r, float dir) {
  constexpr int N = 22, K = 3;
  const uint32_t first = uint32_t(g.pos.size());
  auto put = [&](float x, float y, float q) {
    g.pos.push_back(c + vec3(x * r, y * r, dir * (0.004f - 0.022f * q * q)));
    g.nor.push_back(vec3(0, 0, dir)); g.col.push_back(vec3(1)); g.uv.push_back(vec2(0.5f + x * 0.5f, 0.5f + y * 0.5f));
  };
  put(0, 0, 0);
  for (int k = 1; k <= K; k++) for (int i = 0; i < N; i++) { const float q = float(k) / K, a = float(i) * 6.2831853f / N; put(std::cos(a) * q, std::sin(a) * q, q); }
  for (int i = 0; i < N; i++) {
    const uint32_t a = first + 1 + uint32_t(i), b = first + 1 + uint32_t((i + 1) % N);
    g.idx.insert(g.idx.end(), {first, a, b});
    for (int k = 1; k < K; k++) { const uint32_t p = a + uint32_t((k - 1) * N), q = b + uint32_t((k - 1) * N); g.idx.insert(g.idx.end(), {p, p + N, q + N, p, q + N, q}); }
  }
}
// the small oblong repeater on the bus's flank
void repeater(Geo& g, float x, float y, float z) {
  const uint32_t a = uint32_t(g.pos.size());
  const float dir = x > 0 ? 1.f : -1.f, X = x + dir * 0.0105f;
  for (int i = 0; i < 4; i++) {
    g.pos.push_back(vec3(X, y + (i > 1 ? 0.024f : -0.024f), z + (i == 1 || i == 2 ? 0.054f : -0.054f)));
    g.nor.push_back(vec3(dir, 0, 0)); g.col.push_back(vec3(1)); g.uv.push_back(vec2(i == 1 || i == 2 ? 0.75f : 0.25f, i > 1 ? 0.75f : 0.25f));
  }
  g.idx.insert(g.idx.end(), {a, a + 1, a + 2, a, a + 2, a + 3});
}
} // namespace

void BusLamps::init(gfx::Device& dev) {
  // a lamp's face: the bulb bright in the middle, the ribs of the lens round it
  constexpr int S = 64;
  std::vector<uint8_t> px(size_t(S * S * 4));
  for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) {
    const float u = (float(x) + 0.5f) / S * 2 - 1, v = (float(y) + 0.5f) / S * 2 - 1, q = std::sqrt(u * u + v * v);
    const float k = (0.34f + 0.66f * std::exp(-q * q / 0.20f)) * (1 - 0.13f * float(0.5 + 0.5 * std::cos(double(q) * 44.0))) * (q > 0.93f ? std::max(0.f, (1.02f - q) / 0.09f) : 1.f);
    const uint8_t c = uint8_t(std::clamp(std::pow(std::min(k, 1.f), 1.f / 2.2f), 0.f, 1.f) * 255);
    uint8_t* p = &px[size_t((y * S + x) * 4)];
    p[0] = p[1] = p[2] = c; p[3] = 255;
  }
  gfx::TextureDesc d;
  d.width = S; d.height = S; d.format = gfx::TexFormat::SRGBA8; d.wrap = gfx::Wrap::Clamp;
  Material m;
  m.baseColor = vec4(0, 0, 0, 1); m.metallic = 0; m.roughness = 1; m.emissive = vec3(1);
  m.emissiveTex = dev.createTexture(d, px.data());
  m.shading = 5; m.additive = true; m.alpha = Material::Alpha::Blend; m.doubleSided = true;
  auto pair = [&](vec3 at, float r, float dir) { Geo g; lens(g, at, r, dir); lens(g, vec3(-at.x, at.y, at.z), r, dir); return g; };
  head_ = buildModel(dev, {{pair(HEAD, HEAD_R, 1), m}}, "bus lamp");
  side_ = buildModel(dev, {{pair(POSITION, POSITION_R, 1), m}}, "bus lamp");
  tail_ = buildModel(dev, {{pair(TAIL, TAIL_R, -1), m}}, "bus lamp");
  for (int k = 0; k < 2; k++) {
    const float s = k ? -1.f : 1.f;
    Geo g;
    lens(g, vec3(FRONT_TURN.x * s, FRONT_TURN.y, FRONT_TURN.z), FRONT_TURN_R, 1);
    lens(g, vec3(REAR_TURN.x * s, REAR_TURN.y, REAR_TURN.z), REAR_TURN_R, -1);
    repeater(g, 1.162f * s, 0.92f, 4.06f); repeater(g, 1.156f * s, 0.74f, -4.10f);
    turn_[k] = buildModel(dev, {{g, m}}, "bus lamp");
  }
}

void BusLamps::submit(Renderer& r, VehicleDraw& vd, const Camera& cam, const std::vector<BusLamp>& buses) {
  if (buses.empty()) return;
  if (!head_) init(r.device());
  const float night = r.lighting().night, dk = 0.3f + 0.7f * night;
  const vec3 WHITE(1, 0.93f, 0.82f), DAY(0.9f, 0.95f, 1), RED(1, 0.006f, 0), AMBER(1, 0.36f, 0.015f);
  for (const BusLamp& b : buses) {
    const double d = glm::length(dvec3(b.M[3]) - cam.pos);
    if (d > 700) continue;
    const dvec3 ahead = glm::normalize(dvec3(b.M[2]));
    // the light on the road (as the cars': game/scenefx)
    if (b.lights && (d < 150 || b.mine)) {
      PointLight l;
      l.pos = dvec3(b.M * glm::dvec4(0, HEAD.y + 0.05, HEAD.z + 0.3, 1));
      l.dir = glm::normalize(vec3(glm::dmat3(b.M) * dvec3(0, -0.115, 1)));
      l.color = vec3(1.0f, 0.95f, 0.85f) * (b.mine ? 360.f : 290.f);
      l.range = b.mine ? 60.f : 50.f;
      l.cosOuter = std::cos(0.66f); l.cosInner = std::cos(0.06f);   // (fading out from its middle: a hard rim made the light on the road look like a heap of snow)
      r.addLight(l);
      if (d < 70) {   // (the red it throws on the snow behind it)
        PointLight t;
        // (thrown away from it: shining all round, it made the bus's own back glow like an oven)
        t.pos = dvec3(b.M * glm::dvec4(0, 1.0, TAIL.z - 0.15, 1));
        t.dir = glm::normalize(vec3(glm::dmat3(b.M) * dvec3(0, -0.45, -1)));
        t.cosOuter = 0.16f; t.cosInner = 0.8f;
        t.color = vec3(1, 0.05f, 0.03f) * (b.brake ? 9.f : 2.6f); t.range = 8;
        r.addLight(t);
      }
    }
    if (d < 170) {
      auto lit = [&](const std::shared_ptr<Model>& m, const vec3& c, float k) { if (k > 0.004f && m) vd.add(m.get(), b.M, 0, vec4(c * k, 1)); };
      lit(head_, WHITE, b.lights ? 6.0f : 0.f);
      lit(side_, b.lights ? WHITE : DAY, b.lights ? 2.4f : b.on ? 1.9f : 0.f);
      lit(tail_, RED, (b.lights ? 1.1f : 0.f) + (b.brake ? 2.6f : 0.f));
      lit(turn_[0], AMBER, b.left ? 3.4f : 0.f);
      lit(turn_[1], AMBER, b.right ? 3.4f : 0.f);
    }
    // their glow in the air, from the side they shine to; from afar it is all one sees of them
    auto glow = [&](const vec3& at, float dir, const vec3& c, float size, float power) {
      const dvec3 p = dvec3(b.M * glm::dvec4(dvec3(at), 1)), to = cam.pos - p;
      const double q = glm::length(to);
      if (q < 0.4 || power <= 0.004f) return;
      const float f = float(ramp(0.12, 0.6, glm::dot(ahead * double(dir), to / q)));
      if (f < 0.01f) return;
      Particle s;
      s.pos = p + to / q * 0.12; s.size = size * float(1 + std::clamp((q - 60) / 240, 0.0, 1.6)); s.seed = 0.85f;
      s.color = vec4(c, std::min(1.f, power * f * f * float(1 - ramp(480, 700, d)))); s.soft = 0.1f; s.kind = 3;
      r.addParticle(s);
    };
    for (float s : {-1.f, 1.f}) {
      const bool turn = s > 0 ? b.left : b.right;
      if (b.lights) glow(vec3(HEAD.x * s, HEAD.y, HEAD.z), 1, vec3(1, 0.88f, 0.7f), 0.27f, 0.34f * dk);
      glow(vec3(TAIL.x * s, TAIL.y, TAIL.z), -1, vec3(1, 0.04f, 0.01f), 0.25f, ((b.lights ? 0.17f : 0.f) + (b.brake ? 0.5f : 0.f)) * dk);
      if (turn) {
        const float k = 0.62f * (0.45f + 0.55f * dk);
        glow(vec3(FRONT_TURN.x * s, FRONT_TURN.y, FRONT_TURN.z), 1, vec3(1, 0.42f, 0.04f), 0.17f, k);
        glow(vec3(REAR_TURN.x * s, REAR_TURN.y, REAR_TURN.z), -1, vec3(1, 0.42f, 0.04f), 0.20f, k);
      }
    }
  }
}

} // namespace sl

#include "game/heli_body.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
// (the model's frame: the cabin's floor under the rotor's shaft is 1.16 m behind its origin, game/heli_cockpit)
const vec3 ORIGIN(0, -0.80f, 1.16f), HUB(0, 2.92f, -1.16f), TAIL(-0.34f, 1.27f, -6.92f);
const float DISC_TAIL = -0.10f;
double smooth(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
mat4 T(const vec3& p) { return glm::translate(mat4(1), p); }
mat4 R(double a, const vec3& x) { return glm::rotate(mat4(1), float(a), x); }
} // namespace

dvec3 HeliBody::lamp(int i) {
  static const dvec3 P[LAMPS] = {{1.33, 1.19, -5.18}, {-1.33, 1.19, -5.18}, {0, 1.235, -7.29}, {0, 2.54, -7.24}, {0, -0.30, -0.40}, {1.34, 1.19, -5.28}, {-1.34, 1.19, -5.28}};
  return P[std::clamp(i, 0, LAMPS - 1)] + dvec3(ORIGIN);
}

bool HeliBody::load(AssetManager& assets, std::shared_ptr<Model> disc, std::shared_ptr<Model> tailDisc, double discScale) {
  auto get = [&](const char* n, int cap, std::vector<float> lods) {
    ModelLoadOptions o;
    o.maxTextureSize = o.colorTextureSize = cap; o.capFloor = std::min(cap, 2048); o.keepShape = true; o.lodRatios = std::move(lods);
    auto src = assets.model(std::string("heli/") + n, o);
    if (!src) return src;
    auto m = std::make_shared<Model>(*src);
    for (Material& q : m->materials) {
      if (q.name.find("glass") != std::string::npos) {   // (tinted a little, with the sky in it)
        q.baseColor = q.name.find("roof") != std::string::npos ? vec4(0.05f, 0.09f, 0.12f, 0.46f) : vec4(0.16f, 0.20f, 0.22f, 0.24f);
        q.roughness = 0.06f; q.metallic = 0; q.alpha = Material::Alpha::Blend; q.doubleSided = false; q.shading = 0;
      } else if (q.name.find("lamp") != std::string::npos) {
        const bool red = q.name.find("red") != std::string::npos, green = q.name.find("green") != std::string::npos;
        q.baseColor = red ? vec4(0.55f, 0.02f, 0.015f, 1) : green ? vec4(0.02f, 0.42f, 0.08f, 1) : vec4(0.80f, 0.80f, 0.78f, 1);
        q.emissive = vec3(q.baseColor) * 0.5f; q.emissiveNight = vec2(0.25f, 0.6f); q.roughness = 0.2f; q.shading = 7;
      } else { q.shading = 3; q.doubleSided = false; }
    }
    return m;
  };
  body_ = get("body", 4096, {0.30f, 0.08f}); inside_ = get("inside", 1024, {0.35f});
  hub_ = get("hub", 1024, {0.30f, 0.08f}); blade_ = get("blade", 1024, {0.4f});
  tailHub_ = get("tail_hub", 512, {0.3f}); tailBlades_ = get("tail_blades", 512, {0.4f});
  ok_ = body_ && hub_ && blade_ && tailHub_ && tailBlades_;
  if (!ok_) { SL_WARN("helicopter: the new body's models are missing"); return false; }
  if (inside_) for (Material& q : inside_->materials) { q.shading = 7; q.doubleSided = true; if (q.baseTex) { q.emissiveTex = q.baseTex; q.emissive = vec3(0.10f); q.emissiveNight = vec2(1, -0.85f); } }   // (the daylight that falls in)
  for (auto* m : {&blade_, &tailBlades_}) for (Material& q : (*m)->materials) { q.alpha = Material::Alpha::Blend; q.roughness = std::max(q.roughness, 0.62f); q.metallic = 0; q.doubleSided = true; }
  disc_ = std::move(disc); tailDisc_ = std::move(tailDisc); discScale_ = discScale;
  return true;
}

void HeliBody::draw(Renderer& r, const dvec3& pos, const glm::dquat& q, double rotor, double tail, double rpm, double dist, bool inside) {
  if (!ok_) return;
  const mat4 G = mat4(glm::mat4_cast(glm::quat(q))) * T(ORIGIN);
  // (parked or in the air over a race it was drawn in full from any distance)
  const int lod = dist < 16 ? 0 : dist < 55 ? 1 : 2;
  r.submitModel(*body_, pos, G, nullptr, true, inside ? 1 : lod, !inside);
  if (inside_ && !inside && dist < 130) r.submitModel(*inside_, pos, G, nullptr, false, std::min(lod, 1));
  // the main rotor: three blades, clockwise from above; they fade into the disc as it runs up
  const double blur = smooth(0.28, 0.9, rpm);
  const float droop = float(-0.045 + 0.07 * smooth(0.2, 1, rpm));
  const mat4 spin = G * T(HUB) * R(rotor, {0, 1, 0});
  r.submitModel(*hub_, pos, spin, nullptr, true, lod);
  for (Material& m : blade_->materials) m.baseColor.w = float(1 - 0.72 * blur);
  for (int i = 0; i < 3; i++) r.submitModel(*blade_, pos, spin * R(i * TAU / 3, {0, 1, 0}) * R(droop, {0, 0, 1}), nullptr, rpm < 0.45, std::min(lod, 1));   // (a spinning rotor casts no crisp shadows)
  if (disc_ && blur > 0.01) {
    for (Material& m : disc_->materials) { m.baseColor.w = float(0.78 * blur); m.doubleSided = true; }
    r.submitModel(*disc_, pos, spin * T({0, 0.02f, 0}) * glm::scale(mat4(1), vec3(float(discScale_))), nullptr, false);
  }
  // the tail rotor
  const mat4 tspin = G * T(TAIL) * R(tail, {1, 0, 0});
  r.submitModel(*tailHub_, pos, tspin, nullptr, true, std::min(lod, 1));
  const double tOp = 1 - smooth(0.2, 0.6, rpm);
  if (tOp > 0.02) {
    for (Material& m : tailBlades_->materials) m.baseColor.w = float(tOp);
    r.submitModel(*tailBlades_, pos, tspin, nullptr, rpm < 0.45, std::min(lod, 1));
  }
  if (tailDisc_ && rpm > 0.12) {
    for (Material& m : tailDisc_->materials) { m.baseColor.w = float(0.7 * smooth(0.15, 0.55, rpm)); m.doubleSided = true; }
    r.submitModel(*tailDisc_, pos, tspin * T({DISC_TAIL * 0.3f, 0, 0}) * glm::scale(mat4(1), vec3(float(discScale_))), nullptr, false);
  }
}

} // namespace sl

// Snow on the clothes (Dec 26 2026, "you should also have some snow on your clothes if you have gone skiing"): how much
// lies on each part of the body, carried in the free last row of the skin's joint matrices (engine/shaders.h SKINNED:
// vSnowOn) and drawn there in the garment's own space, so it moves with the body. Dust from skiing (the shins, the knees,
// the gloves; more in deep snow), what falls from the sky on the shoulders and the hat, clods on the side you fell on;
// it drops off and melts within a minute or two, indoors at once almost. (Dec 27, "a bit too much snow": a light dusting,
// a little more round the boots and knees)
// A fall (Dec 28 2026, "random places, random amounts, depending on what happens"): each part of the body picks up what it
// is really dragged through (metres in the snow, soft or hard), times this crash's own luck: most parts little, a few a
// lot, the clumps never in the same places; the more it rolls, the further round it goes.
#pragma once
#include "engine/model.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace sl {

struct SnowCoat {
  // (RigModel::B's order: hips, spine 0-2, neck, head, shoulders, arms (upper, fore, hand) left then right, legs (thigh, shin, foot) left then right)
  static constexpr int NB = 20;
  enum { hips, spine0, spine1, spine2, neck, head, lSh, rSh, lArm, lFore, lHand, rArm, rFore, rHand, lUp, lLeg, lFoot, rUp, rLeg, rFoot };
  float dust[NB] = {}, clod[NB] = {}, top = 0;
  float sx = 0, sz = 1;              // the side you lay on (bind space: x left, z ahead)
  // ---- this crash
  float press[NB] = {}, luck[NB] = {}, all = 1, turned = 0;   // metres dragged through the snow; the part's luck, the whole crash's; how far it rolled (rad)
  vec3 at[NB]{}, down{0};            // where the parts were a frame ago; the way down, seen from the chest
  float far = 0, next_ = 0; int packs_ = 0;   // the chest's way through the snow in this crash (m): the further, the more places pack in
  int seed = 0, falls_ = 0; bool falling_ = false, has_ = false; int lost_ = 0;
  unsigned rnd_ = 1;
  float rnd() { rnd_ = rnd_ * 1664525u + 1013904223u; return float(rnd_ >> 8) / float(1u << 24); }
  static inline float falling = 0;   // (the snowfall now, 0 .. 1: set by the game each frame)

  bool any() const {
    float m = top;
    for (int i = 0; i < NB; i++) m = std::max({m, dust[i], clod[i]});
    return m > 0.012f;
  }
  void clear() { for (int i = 0; i < NB; i++) dust[i] = clod[i] = 0; top = 0; falling_ = false; }
  void add(int b, float rate, float cap) { if (dust[b] < cap) dust[b] = std::min(cap, dust[b] + rate); }

  /// skiing: v m/s, soft 0 a groomed run .. 1 deep snow, spray 0 .. 1 (braking, a hard edge)
  void ski(double dt, double v, float soft, float spray) {
    const float k = float(dt / 45.0 * std::min(1.6, v / 11.0)) * (0.55f + 1.9f * soft + 2.2f * spray);
    if (k <= 0) return;
    const float deep = soft * std::min(1.f, float(v) / 9);
    for (int s = 0; s < 2; s++) {
      add(s ? rFoot : lFoot, k * 2.4f, 0.52f + 0.26f * deep);
      add(s ? rLeg : lLeg, k * 1.2f, 0.27f + 0.27f * deep + 0.10f * spray);
      add(s ? rUp : lUp, k * 0.6f, 0.12f + 0.24f * deep + 0.09f * spray);
      add(s ? rHand : lHand, k * 0.6f, 0.15f + 0.20f * deep);
      add(s ? rFore : lFore, k * 0.3f, 0.07f + 0.18f * deep);
      add(s ? rArm : lArm, k * 0.2f, 0.03f + 0.13f * deep);
    }
    add(hips, k * 0.3f, 0.06f + 0.20f * deep);
    for (int b : {spine0, spine1, spine2}) add(b, k * 0.2f, 0.02f + 0.15f * deep);
  }
  /// walking in it: the boots, and in deep snow up to the shins
  void walk(double dt, double v, float soft) {
    const float k = float(dt / 14.0 * std::min(1.5, v / 1.5)) * std::max(0.f, soft);
    for (int b : {lFoot, rFoot}) add(b, k * 1.4f, 0.30f + 0.45f * soft);
    for (int b : {lLeg, rLeg}) add(b, k * 0.7f, 0.42f * soft);
  }
  void sky(double dt, float snowing) { if (snowing > 0.02f && top < 0.46f * std::min(1.f, 0.35f + snowing)) top = std::min(0.46f, top + float(dt / 110.0) * snowing); }
  /// a new crash: its own chances
  void crash(unsigned s) {
    rnd_ = s * 2654435761u + 977u; rnd(); rnd();
    seed = int(rnd() * 29.99f);
    all = 0.60f + 0.75f * rnd();
    for (int b = 0; b < NB; b++) { const float r = rnd(); luck[b] = 0.10f + 1.05f * r * r; press[b] = 0; }
    for (int n = 2 + int(rnd() * 3); n > 0; n--) luck[int(rnd() * (NB - 0.01f))] = 1.05f + 0.75f * rnd();   // (where it really packed in)
    turned = 0; has_ = false; lost_ = 0; falling_ = true; far = 0; packs_ = 0; next_ = 4.f + 3.f * rnd();
  }
  /// a ski that came off in it: a harder one
  void lost(int n) { while (lost_ < n) { lost_++; all += 0.22f; } }
  /// a part of the body in this crash: where it is, h its height over the snow (m), soft 0 .. 1
  void lie(int b, double dt, const vec3& p, double h, float soft) {
    const float way = has_ && dt > 0 ? std::min(glm::length(p - at[b]), float(16 * dt)) : 0.f;
    at[b] = p;
    if (b == spine1) {
      far += way;
      if (far > next_ && packs_ < 6) { packs_++; next_ += 3.f + 4.f * rnd(); luck[int(rnd() * (NB - 0.01f))] = 1.0f + 0.8f * rnd(); }
    }
    if (h > 0.36) return;
    const float near = 1.f - 0.75f * float(std::max(0.0, h) / 0.36);
    press[b] += (way + 0.10f * float(dt)) * near * (0.35f + 0.65f * soft);
    const bool hat = b == head || b == neck;
    const float got = std::min(hat ? 0.42f : 0.95f, all * (luck[b] + 0.22f * (1.f - std::exp(-far / 14.f))) * (1.f - std::exp(-press[b] / 4.5f)) * (hat ? 0.7f : 1.15f));
    clod[b] += std::max(0.f, got - clod[b]) * float(std::min(1.0, dt * 9));
    const float d = std::min(0.55f, 0.10f * std::min(1.f, press[b]) + 0.50f * got);
    dust[b] += std::max(0.f, d - dust[b]) * float(std::min(1.0, dt * 9));
  }
  void lay() { has_ = true; }   // (all its parts told, this frame)
  /// the way down in the chest's own frame, while it rolls
  void roll(const vec3& dn) { if (has_) turned += std::acos(std::clamp(glm::dot(dn, down), -1.f, 1.f)); down = dn; }
  int round() const { return std::clamp(int(turned / 1.5f), 0, 3); }
  void side(double dt, double x, double z) { const float k = float(std::min(1.0, dt * 3)); sx += (float(x) - sx) * k; sz += (float(z) - sz) * k; }
  /// it drops off with the wind and the moving, and melts (warm: indoors, in a car)
  void melt(double dt, double v, bool warm, bool wet) {
    const float d = float(std::pow(0.5, dt / (warm ? 9.0 : 55.0))), c = float(std::pow(0.5, dt / (warm ? 7.0 : 48.0 / (1 + 1.4 * std::min(1.0, v / 10))))), t = float(std::pow(0.5, dt / (warm ? 8.0 : wet ? 240.0 : 30.0)));
    for (int i = 0; i < NB; i++) { dust[i] *= d; clod[i] *= c; }
    top *= t;
  }
  /// somebody else on the run, all at once: seed 0 .. 1 how long they have been out, fallen: lying in it or just up again
  void skier(float seed01, int fallen, float fallSide) {
    for (int s = 0; s < 2; s++) {
      dust[s ? rFoot : lFoot] = 0.40f + 0.22f * seed01; dust[s ? rLeg : lLeg] = 0.14f + 0.22f * seed01; dust[s ? rUp : lUp] = 0.05f + 0.16f * seed01 * seed01;
      dust[s ? rHand : lHand] = 0.06f + 0.14f * seed01; dust[s ? rFore : lFore] = 0.10f * seed01;
    }
    dust[hips] = 0.08f * seed01;
    top = std::min(0.46f, falling * (0.25f + 0.25f * seed01));
    if (fallen) {   // (each their own places and amounts)
      if (!falling_) { crash(unsigned(seed01 * 65521.f) + 31u * unsigned(++falls_)); turned = 4.5f * rnd(); }
      sx = fallSide; sz = -0.25f;
      for (int b = 0; b < NB; b++) clod[b] = std::max(clod[b], std::min(b == head || b == neck ? 0.3f : 0.8f, 0.75f * all * luck[b]));
    } else falling_ = false;
    if (!fallen) for (float& c : clod) c *= 0.9965f;
  }
  /// into the joints' free row (region: per joint of the skin, which of the body's parts it moves)
  void write(const std::vector<uint8_t>& region, std::vector<mat4>& joints) const {
    // (with the side it lay on: which crash it was and how far round it rolled, in whole turns. The shader takes them apart)
    const float a = std::clamp(std::atan2(sx, sz), -3.05f, 3.05f) + 6.2831853f * float(seed * 4 + round());
    for (size_t j = 0; j < joints.size() && j < region.size(); j++) {
      const int b = region[j];
      const bool hat = b == head || b == neck;
      joints[j][0].w = dust[b] * (hat ? 0.3f : 1.f); joints[j][1].w = clod[b];
      joints[j][2].w = top * (hat ? 1.1f : b >= lUp ? 0.45f : 1.f); joints[j][3].w = a;
    }
  }
};

} // namespace sl

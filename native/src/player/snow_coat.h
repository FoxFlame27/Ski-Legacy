// Snow on the clothes (Dec 26 2026, "you should also have some snow on your clothes if you have gone skiing"): how much
// lies on each part of the body, carried in the free last row of the skin's joint matrices (engine/shaders.h SKINNED:
// vSnowOn) and drawn there in the garment's own space, so it moves with the body. Dust from skiing (the shins, the knees,
// the gloves; more in deep snow), what falls from the sky on the shoulders and the hat, clods on the side you fell on;
// it drops off and melts within a minute or so, indoors at once almost. (Dec 27, "a bit too much snow": a light dusting,
// a little more round the boots and knees; a fall leaves crumbs, not a white crust)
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
  static inline float falling = 0;   // (the snowfall now, 0 .. 1: set by the game each frame)

  bool any() const {
    float m = top;
    for (int i = 0; i < NB; i++) m = std::max({m, dust[i], clod[i]});
    return m > 0.012f;
  }
  void clear() { for (int i = 0; i < NB; i++) dust[i] = clod[i] = 0; top = 0; }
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
  /// a part of the body in the snow: h its height over it (m), v how fast it goes through it
  void lie(int b, double dt, double h, double v, float soft) {
    if (h > 0.34) return;
    const float k = float(dt) * (0.5f + 0.35f * float(std::min(8.0, v))) * (0.35f + 0.65f * soft) * float(1.0 - std::max(0.0, h) / 0.45);
    const float c = 0.24f + 0.16f * soft, d = 0.22f + 0.16f * soft;   // (crumbs and a dusting)
    if (clod[b] < c) clod[b] = std::min(c, clod[b] + k * 0.6f);
    if (dust[b] < d) dust[b] = std::min(d, dust[b] + k * 0.5f);
  }
  void side(double dt, double x, double z) { const float k = float(std::min(1.0, dt * 3)); sx += (float(x) - sx) * k; sz += (float(z) - sz) * k; }
  /// it drops off with the wind and the moving, and melts (warm: indoors, in a car)
  void melt(double dt, double v, bool warm, bool wet) {
    const float d = float(std::pow(0.5, dt / (warm ? 9.0 : 55.0))), c = float(std::pow(0.5, dt / (warm ? 7.0 : 26.0 / (1 + 1.6 * std::min(1.0, v / 10))))), t = float(std::pow(0.5, dt / (warm ? 8.0 : wet ? 240.0 : 30.0)));
    for (int i = 0; i < NB; i++) { dust[i] *= d; clod[i] *= c; }
    top *= t;
  }
  /// somebody else on the run, all at once: seed 0 .. 1 how long they have been out, fallen: lying in it or just up again
  void skier(float seed, int fallen, float fallSide) {
    for (int s = 0; s < 2; s++) {
      dust[s ? rFoot : lFoot] = 0.40f + 0.22f * seed; dust[s ? rLeg : lLeg] = 0.14f + 0.22f * seed; dust[s ? rUp : lUp] = 0.05f + 0.16f * seed * seed;
      dust[s ? rHand : lHand] = 0.06f + 0.14f * seed; dust[s ? rFore : lFore] = 0.10f * seed;
    }
    dust[hips] = 0.08f * seed;
    top = std::min(0.46f, falling * (0.25f + 0.25f * seed));
    if (fallen) { sx = fallSide; sz = -0.25f; for (int b = 0; b < NB; b++) clod[b] = std::max(clod[b], b == head || b == neck ? 0.16f : 0.36f); }
    else for (float& c : clod) c *= 0.995f;
  }
  /// into the joints' free row (region: per joint of the skin, which of the body's parts it moves)
  void write(const std::vector<uint8_t>& region, std::vector<mat4>& joints) const {
    const float a = std::atan2(sx, sz);
    for (size_t j = 0; j < joints.size() && j < region.size(); j++) {
      const int b = region[j];
      const bool hat = b == head || b == neck;
      joints[j][0].w = dust[b] * (hat ? 0.3f : 1.f); joints[j][1].w = clod[b];
      joints[j][2].w = top * (hat ? 1.1f : b >= lUp ? 0.45f : 1.f); joints[j][3].w = a;
    }
  }
};

} // namespace sl
